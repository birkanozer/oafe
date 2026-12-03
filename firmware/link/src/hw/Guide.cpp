#include "hw/Guide.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"
#include "net/Planes.hpp"

namespace bridge::guide
{
namespace
{
constexpr uint32_t kStack   = 6144;  // Preferences (NVS) and the calibration math; focus's NVS task has 4096
constexpr UBaseType_t kPrio = 1;  // below the camera task (2) and httpd (5)
constexpr BaseType_t kCore  = 0;  // the loop runs on core 1
constexpr size_t kMaxBody   = 192;
constexpr const char *kKey  = "guide";
constexpr const char *kFixKey = "gdPfix";  // Guider::polarFix, its own key: Stored's layout stays readable
constexpr uint32_t kMagic   = 0x31454447;  // "GDE1": layout of Stored

struct Stored
{
    uint32_t magic;
    GuideCal cal;
    GuideSettings set;
};

SemaphoreHandle_t mtx = nullptr;
TaskHandle_t task     = nullptr;
// Under mtx.
Guider g;
bool loopOn       = false;  // a loop job runs (or is queued) for the guider
bool settingsNew  = false;
bool boxFull      = false;  // the latest frame, for the task (latest wins)
GuideFrame box{};
GuidePulse asked{};

// The loop task never waits for mtx (the guide task holding it can be preempted by the camera task for long): it reads
// runFlag, tries the mutex without waiting, and leaves a stop or a pulse answer it could not hand over in a slot that
// the next holder (or a later loop pass) applies.
std::atomic<bool> runFlag{false};  // g.running() at the last unlock
// A polar nudge queued with hw/Solve and not over yet (nudgeHold waits for it, nudgeDone clears it).
std::atomic<bool> nudgeBusy{false};
char nudgeText[200];  // under mtx: the last nudge's session.txt / log line
portMUX_TYPE owedMux = portMUX_INITIALIZER_UNLOCKED;
bool stopOwed        = false;  // under owedMux: a stop() not applied to g yet
const char *owedWhy  = nullptr;
struct Answer  // loop task only: a confirm() not applied to g yet
{
    bool on;
    uint32_t id;
    bool answered;
    bool tracking;
} answer{};

bool owed()
{
    portENTER_CRITICAL(&owedMux);
    const bool o = stopOwed;
    portEXIT_CRITICAL(&owedMux);
    return o;
}

struct Lock
{
    bool held;
    explicit Lock(TickType_t wait = portMAX_DELAY) : held(xSemaphoreTake(mtx, wait) == pdTRUE)
    {
        if (!held)
            return;
        portENTER_CRITICAL(&owedMux);
        const bool o       = stopOwed;
        const char *why    = owedWhy;
        stopOwed           = false;
        portEXIT_CRITICAL(&owedMux);
        if (o)
            g.stop(why);
    }
    ~Lock()
    {
        if (!held)
            return;
        runFlag = g.running();
        xSemaphoreGive(mtx);
    }
};

bool wantsLoop()
{
    return g.running() && (g.state() == GuideState::Calibrating || g.source() == GuideSource::Loop);
}

bool wantsSession()
{
    return g.running() && g.state() != GuideState::Calibrating && g.source() == GuideSource::Session;
}

// NVS writes stall the flash for a few ms: only here.
void run(void *)
{
    Preferences prefs;
    const bool ok = prefs.begin(cfg::kNvsNamespace, false);
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        bool save = false;
        bool fix  = false;
        Stored s{kMagic, {}, {}};
        {
            Lock l;
            if (boxFull)
            {
                boxFull       = false;
                g.arcsecPerPx = static_cast<float>(optics::scale());  // px -> arcsec of the graph and RMS
                g.onFrame(box);
            }
            save        = g.takeNewCal() || settingsNew;
            settingsNew = false;
            s.cal       = g.cal;
            s.set       = g.set;
            fix         = g.polarFix;
        }
        if (save && ok)
        {
            prefs.putBytes(kKey, &s, sizeof(s));
            prefs.putBool(kFixKey, fix);
        }
    }
}
}  // namespace

bool begin()
{
    mtx = xSemaphoreCreateMutex();
    if (!mtx)
        return false;
    Preferences prefs;
    if (prefs.begin(cfg::kNvsNamespace, true))
    {
        Stored s{};
        if (prefs.getBytesLength(kKey) == sizeof(s) && prefs.getBytes(kKey, &s, sizeof(s)) == sizeof(s) &&
            s.magic == kMagic)
        {
            g.cal = s.cal;
            g.set = s.set;
        }
        g.polarFix = prefs.getBool(kFixKey, false);  // opt-in: off unless the user turned it on
        prefs.end();
    }
    if (xTaskCreatePinnedToCore(run, "guide", kStack, nullptr, kPrio, &task, kCore) == pdPASS)
        return true;
    mtx = nullptr;  // no task: every entry point answers "off" / does nothing (the mutex is left, a few bytes)
    return false;
}

void onFrame(const GuideFrame &f, GuideSource src)
{
    if (!mtx)
        return;
    {
        Lock l;
        if (!(src == GuideSource::Loop ? wantsLoop() : wantsSession()))
            return;
        box     = f;
        boxFull = true;
    }
    xTaskNotifyGive(task);
}

bool loopContinue()
{
    Lock l;
    const bool c = wantsLoop();
    if (!c)
        loopOn = false;
    return c;
}

uint32_t epoch()
{
    Lock l;
    return g.epoch();
}

void loopEnded(const char *error)
{
    Lock l;
    loopOn = false;
    if (wantsLoop())
        g.stop(error ? error : "stopped");
}

void sessionEnded()
{
    if (!mtx)
        return;
    Lock l;
    if (wantsSession())
        g.stop(nullptr);
}

bool ask(GuidePulse &p, uint32_t &id)
{
    if (!mtx || answer.on)  // the last answer goes first (settle)
        return false;
    Lock l(0);  // busy: the next pass asks
    if (!l.held || !g.ask(p, id))
        return false;
    asked = p;
    return true;
}

bool settle(GuidePulse &p)
{
    if (!mtx || !answer.on)
        return false;
    Lock l(0);
    if (!l.held)
        return false;  // a later pass
    answer.on = false;
    if (!g.asked(answer.id))
        return false;  // stopped meanwhile (an owed stop was just applied)
    if (!answer.answered || !answer.tracking)
    {
        g.refused(answer.id, answer.answered ? "notracking" : "norobin");
        return false;
    }
    g.sent(answer.id, millis());  // it goes now
    p = asked;
    return true;
}

bool confirm(uint32_t id, bool answered, bool tracking, uint32_t, GuidePulse &p)
{
    if (!mtx)
        return false;
    answer = {true, id, answered, tracking};
    return settle(p);
}

void stop(const char *error)
{
    if (!mtx)
        return;
    portENTER_CRITICAL(&owedMux);
    stopOwed = true;
    owedWhy  = error;
    portEXIT_CRITICAL(&owedMux);
    Lock l(0);  // applied now when free, else by the next holder; running() is false from here either way
}

bool running()
{
    return mtx && runFlag && !owed();
}

bool nudgeHold(void (*idle)(), bool (*stopped)(), uint32_t frameMs, char *line, size_t cap)
{
    if (!mtx)
        return false;
    DriftNudge n{};
    {
        Lock l;
        if (!g.takeNudge(millis(), n))
            return false;
        nudgeText[0] = '\0';  // nudgeDone writes this nudge's line
    }
    nudgeBusy = true;
    if (!solve::nudge(n))  // a solve runs: this window's nudge is dropped, the next window tries again
    {
        nudgeBusy = false;
        Lock l;
        g.nudgeEnd(nullptr, false, {}, 0);
        return false;
    }
    const auto wait = [&](uint32_t ms, bool untilDone) {
        const uint32_t t0 = millis();
        while (millis() - t0 < ms && (!untilDone || nudgeBusy) && !(stopped && stopped()))
        {
            if (idle)
                idle();
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    };
    wait(cfg::kGuideNudgeHoldMs, true);
    // Never came back: halt the motors (solve's stop owes the :Q#, which also stops tracking), end guiding and the
    // imaging session (its frames would trail; those taken are stacked); its session.txt says why.
    const bool lost = nudgeBusy && !(stopped && stopped());
    if (lost)
    {
        solve::stop();
        stop("nudge");
        session::stop(true);
        Lock l;
        std::snprintf(nudgeText, sizeof(nudgeText),
                      "polar nudge: no end within %lu s: ALT/AZ halted (tracking off), guiding and the session stopped\n",
                      static_cast<unsigned long>(cfg::kGuideNudgeHoldMs / 1000));
    }
    if (line && cap)
    {
        Lock l;
        std::snprintf(line, cap, "%s", nudgeText);
    }
    if (lost)
        blog::printf("guide: %s", line && cap ? line : "polar nudge: no end, halted\n");
    wait(frameMs, false);  // the next exposure begins after the move (the caller drops the frame held in the buffer)
    return true;
}

void nudgeDone(const char *error, bool moved, PolarError applied, double haDeg)
{
    if (!mtx)
        return;
    char text[sizeof(nudgeText)];
    {
        Lock l;
        g.nudgeEnd(error, moved, applied, haDeg);
        std::snprintf(nudgeText, sizeof(nudgeText),
                      "polar nudge: ALT %+.2f' AZ %+.2f' from a DEC drift of %+.2f\"/min at HA %+.1f deg: %s%s (night %.1f "
                      "of %.0f')\n",
                      applied.alt, applied.az, g.lastRate() * 60, haDeg, error ? error : "done",
                      moved ? "" : ", nothing moved", g.nightUsed(), cfg::kGuideNudgeNightArcmin);
        std::memcpy(text, nudgeText, sizeof(text));
    }
    nudgeBusy = false;
    blog::printf("guide: %s", text);  // after the lock: the USB log may stall
}

const char *statusBody(char *out, size_t cap, bool wait)
{
    if (!mtx)
    {
        std::snprintf(out, cap, "{\"ok\":false,\"error\":\"off\"}");
        return "503 Service Unavailable";
    }
    static Guider copy;  // httpd task only; too big for comfort on its stack next to the body
    {
        Lock l(wait ? portMAX_DELAY : pdMS_TO_TICKS(2));
        if (!l.held)
            return nullptr;  // the guide task holds it: the push asks again next round
        copy = g;
    }
    copy.arcsecPerPx = static_cast<float>(optics::scale());
    return guideStatusJson(copy, out, cap) ? "200 OK" : nullptr;
}

esp_err_t getGuide(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[2048];  // a full history fits (core test StatusJsonFitsAFullHistory)
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

esp_err_t postGuide(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    if (!mtx)
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"off\"}");
    const GuideRequest r = parseGuidePost(body, static_cast<size_t>(got));
    switch (r.op)
    {
        case GuideOp::Bad:
            return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
        case GuideOp::Stop:
            stop(nullptr);
            return http::sendJson(req, "200 OK", "{\"ok\":true}");
        case GuideOp::Set:
        {
            Lock l;
            guideApply(r, g.set);
            if (r.hasPolarFix)
                g.polarFix = r.polarFix;
            settingsNew = true;
        }
            xTaskNotifyGive(task);
            return http::sendJson(req, "200 OK", "{\"ok\":true}");
        default:
            break;
    }
    if (!cam::ready())
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
    const bool calib = r.op == GuideOp::Calibrate;
    const char *err  = nullptr;
    {
        Lock l;
        if (g.running() || planes::tracking() || solve::busy())  // the bridge's other runs move the mount
            err = "busy";
        else if (!calib && !g.cal.valid)
            err = "uncalibrated";
        else if (!calib && r.source == GuideSource::Session)
        {
            if (!session::imaging())
                err = "nosession";
            else
                g.start(GuideSource::Session);
        }
        else
        {
            // The loop source: the one still running keeps going (its exposure stays), else a new one is queued.
            if (!loopOn)
            {
                if (session::busy() || sd::captureActive() || autofocus::running())
                    err = "busy";
                else if (mem::refusal("guide loop", memNeedRaw(kMemBinned)))  // loose: the RAW init is the check
                    err = "lowmem";
                else if (!session::startLoop(r.exp, r.gain))
                    err = "busy";
                else
                    loopOn = true;
            }
            if (!err)
                calib ? g.calibrate() : g.start(GuideSource::Loop);
        }
    }
    if (err)
    {
        char reply[48];
        std::snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", err);
        // lowmem: 503 like the session, stack and solve refusals (the page shows the same text); the rest 409
        return http::sendJson(req, std::strcmp(err, "lowmem") == 0 ? "503 Service Unavailable" : "409 Conflict", reply);
    }
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}
}  // namespace bridge::guide
