#include "hw/Guide.hpp"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/MountWatch.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "hw/Darks.hpp"
#include "hw/Frame.hpp"
#include "hw/MotusUpdate.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"
#include "net/NetView.hpp"
#include "net/Sntp.hpp"
#include "net/Update.hpp"
#include "core/Nights.hpp"
#include "core/Solve.hpp"

namespace iris::guide
{
namespace
{
constexpr uint32_t kStack   = 6144;  // Preferences (NVS) and the calibration math; focus's NVS task has 4096
constexpr UBaseType_t kPrio = 1;  // below the camera task (2) and httpd (5)
constexpr BaseType_t kCore  = 0;  // the loop runs on core 1
constexpr size_t kMaxBody   = 192;
constexpr const char *kKey  = "guide";     // core/Guide GuideStore ("GDE2"; a "GDE1" record is migrated at boot)
constexpr const char *kMetaKey = "gdCalX";  // core/Guide GuideMeta (v0.22): each calibration's DEC and hint baseline
constexpr const char *kFixKey = "gdPfix";  // Guider::polarFix, its own key

SemaphoreHandle_t mtx = nullptr;
TaskHandle_t task     = nullptr;
// Under mtx.
Guider g;                 // g.set is the live copy of store.set; g.cal the active position's calibration (rescaled)
GuideStore store{};       // the settings, the prefs, one calibration per camera position (NVS)
GuideMeta meta{};         // per position: the DEC its calibration was made at, the hint's baseline (NVS, own key)
GuideAuto sup;            // automatic guiding (core/Guide)
WatchSample (&watchRing)[kWatchRing] = mem::psramArray<WatchSample, kWatchRing>();
MountWatch watch{watchRing};  // the guiding watch (core/MountWatch): reads the guider, suggests the mount check
bool watchSession = false;    // an imaging session ran at the last pass (its start: a new hint allowed)
bool ran          = false;  // the guider's run was started by sup (a calibration is the user's)
bool runFinder    = false;  // what that run started with: a change of position or scale restarts it
double runScale   = 0;
bool runLoop      = false;  // ...and its source (a loop: the finder, Keep centred)
bool curFinder    = false;  // the camera position at the last tick (status)
bool keepLoop     = false;  // finder: the loop keeps exposing while paused (no sensor re-init per move)
bool calFinder    = false;  // the calibration running: the position it goes to and its date (UTC s, 0 unknown)
uint32_t calUtc   = 0;
bool loopOn       = false;  // a loop job runs (or is queued) for the guider
bool settingsNew  = false;
double runDec     = kGuideAngleNone;  // the mount's DEC as last read, kept while a run goes (a phone locked: none read)
bool rotated[2]   = {};     // the last solve at each position says the camera turned (RAM: the next solve says again)
bool boxFull      = false;  // the latest frame, for the task (latest wins)
GuideFrame box{};
GuidePulse asked{};

// The loop task never waits for mtx (the guide task holding it can be preempted by the camera task for long): it reads
// runFlag, tries the mutex without waiting, and leaves a stop or a pulse answer it could not hand over in a slot that
// the next holder (or a later loop pass) applies.
std::atomic<bool> runFlag{false};  // g.running() at the last unlock
std::atomic<bool> calFlag{false};  // g calibrates, at the last unlock
// The loop job is automatic guiding's (from its start until it ends; not while a calibration holds it): the camera
// and the update gates do not count it, the job that wants them preempts it (autoLoop()).
std::atomic<bool> autoLoopFlag{false};
std::atomic<bool> dropOwed{false};  // yieldNow(): the loop drops Iris's queued pulses (takeDrop)
// Published at each tick for other tasks (never the mutex): "Centre after every GoTo", the settle time, the automatic
// state and its reason (a static token).
std::atomic<bool> centreFlag{true};
std::atomic<uint32_t> settleFlagMs{cfg::kGuideAutoSettleS * 1000u};
std::atomic<uint8_t> autoStFlag{static_cast<uint8_t>(GuideAutoState::Waiting)};
std::atomic<const char *> autoWhyFlag{""};
// A polar nudge queued with hw/Solve and not over yet (nudgeHold waits for it, nudgeDone clears it), and when the last
// one ended: an :XU# poll sent before that shows the nudge's own ALT/AZ jogging, not a move.
std::atomic<bool> nudgeBusy{false};
std::atomic<uint32_t> nudgeEndMs{0};
char nudgeText[200];  // under mtx: the last nudge's session.txt / log line
portMUX_TYPE owedMux = portMUX_INITIALIZER_UNLOCKED;
bool stopOwed        = false;  // under owedMux: a stop() not applied to g yet
const char *owedWhy  = nullptr;
// Under owedMux: what the loop task (and POST stop) saw for automatic guiding since the guide task last looked, in order:
// client commands at submit and :XU# replies. A full queue (the guide task held up) counts as a STOP (the safe side).
struct Ev
{
    bool xu;        // an :XU# reply (v: XuMount), else a client command (v: GuideCmd)
    bool nudging;   // xu: its poll went out while the guider's polar nudge ran or before it ended
    uint8_t v;
    uint32_t sent;  // xu: when its poll went out
    uint32_t at;
};
constexpr uint8_t kEvMax = 8;
Ev evq[kEvMax];
uint8_t evN = 0;
bool evLost = false;

void post(const Ev &e)
{
    if (evN < kEvMax)
        evq[evN++] = e;
    else
        evLost = true;
}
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
        calFlag = g.state() == GuideState::Calibrating;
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

// What automatic guiding reads of the other modules (their own locks only), outside guide's mutex.
struct World
{
    bool camera, finder, session, live, busy;
    bool bench;  // a sky test session (m21) or a Moon run (m23) runs: shot unguided
    bool frame;  // the camera's job is the Frame loop (hw/Frame): the guider guides from its frames when it guides
    bool keep;   // Keep centred is on with it
    double scale;
    double dec;  // the mount's DEC (deg) from Iris's last :GD#, kGuideAngleNone when none is fresh
};
World look()
{
    World w{};
    w.camera  = cam::ready();
    w.finder  = optics::finder();
    w.scale   = optics::scale();
    w.session = session::lightImaging();
    w.bench   = session::unguidedImaging();
    w.live    = cam::liveHeld();
    w.frame   = session::frameLoop() || frame::running();  // asked counts: its own loop is not started again meanwhile
    w.keep    = frame::keep();
    // :GD# goes out after each :XU# while a page shows the mount or guiding runs or calibrates (main.cpp); as hw/Session's
    // rule, fresh within 10 s
    const netview::Mount m = netview::readMount();
    w.dec = kGuideAngleNone;
    double d;
    if (m.xuMs && millis() - m.xuMs < 10000 && m.dec[0] && lxParseDec(m.dec, std::strcspn(m.dec, "#"), d))
        w.dec = d;
    // Another run holds the camera or the mount, or an update installs: automatic guiding pauses for it (the finder's
    // loop ends, so the camera is free) and comes back after it and the settle. The guider's own polar nudge runs as a
    // solve job: not another run. A session job at the finder that is not this loop (a session, its stack, dark
    // frames) holds the camera.
    // The nudge's solve job clears its running flag a moment after nudgeDone: the exclusion holds 500 ms longer.
    const bool nudge = nudgeBusy || millis() - nudgeEndMs.load() < 500;
    // A solve while the Frame loop runs reads its frames (the camera stays with the loop): only its moves pause guiding
    // (Centre and the nudges call yieldNow).
    w.busy = (solve::busy() && !nudge && !w.frame) || autofocus::running() || darks::running() ||
             update::installing() || motusfw::installing();
    return w;
}

// Under mtx (guide task): the events since the last pass, then the decision, then the run started or stopped to match.
void tick(const World &w, bool sessionBusy, uint32_t now)
{
    Ev evs[kEvMax];
    portENTER_CRITICAL(&owedMux);
    const uint8_t n    = evN;
    const bool lost    = evLost;
    evN                = 0;
    evLost             = false;
    std::memcpy(evs, evq, sizeof(Ev) * n);
    portEXIT_CRITICAL(&owedMux);
    for (uint8_t i = 0; i < n; ++i)
        evs[i].xu ? sup.mount(static_cast<XuMount>(evs[i].v), evs[i].sent, evs[i].at, evs[i].nudging)
                  : sup.command(static_cast<GuideCmd>(evs[i].v), evs[i].at);
    if (lost)
        sup.command(GuideCmd::Stop, now);  // some went missing: wait for tracking on again
    if (ran && !g.running())
    {
        ran = false;
        if (g.state() == GuideState::Failed && g.error())
            sup.failed(g.error());  // ended on its own (lost, a loop error, a refused pulse): not again until interrupted
    }
    curFinder               = w.finder;
    const GuidePosCal &here = store.pos[w.finder ? kGuidePosFinder : kGuidePosEyepiece];
    if (guideAngleKnown(w.dec))
        runDec = w.dec;
    else if (!g.running())
        runDec = kGuideAngleNone;  // DEC changes between runs (a GoTo): only a fresh reading counts for the next
    const GuideCal eff      = guideCalAt(here, w.scale, meta.pos[w.finder ? kGuidePosFinder : kGuidePosEyepiece].dec, runDec);
    // Keep centred: the eyepiece guides from the Frame loop's frames, whether "Guide automatically" is on or not (its own
    // switch). The finder guides from them too while the Frame loop replaces its own loop.
    const bool keepHere = w.keep && !w.finder;
    const bool loopSrc  = w.finder || keepHere;
    GuideAutoIn in{};
    in.on          = store.prefs.autoOn || keepHere;
    in.keep        = keepHere;
    in.bench       = w.bench;
    in.camera      = w.camera;
    in.finder      = w.finder;
    in.cal         = eff.valid;
    in.calStale    = here.cal.valid && !eff.valid;
    in.session     = w.session;
    in.live        = w.live;
    in.busy        = w.busy || (w.finder && sessionBusy && !loopOn && !w.frame);
    in.calibrating = g.state() == GuideState::Calibrating;
    const bool want = sup.decide(in, now, static_cast<uint32_t>(store.prefs.settleS) * 1000);
    if (ran && g.running() && (!want || runFinder != w.finder || runScale != w.scale || runLoop != loopSrc))
    {
        g.stop(nullptr);  // paused, waiting, or the optics changed under it (it starts again with the new calibration)
        ran = false;
    }
    // What GET shows and the next run guides with; an automatic run takes the DEC rescale as the DEC comes (never a
    // restart for it: the pulses move DEC a little; a GoTo pauses the run anyway). A calibration keeps its own.
    if (!g.running() || (ran && g.state() != GuideState::Calibrating))
        g.cal = eff;
    if (want && !g.running())
    {
        bool go = true;
        if (w.finder && !loopOn && !w.frame)  // the Frame loop's frames come in place of its own loop
        {
            if (mem::refusal("guide loop", memNeedRaw(kMemBinned)))  // loose: the RAW init is the check
            {
                sup.failed("lowmem");
                go = false;
            }
            else if (!session::startLoop(store.prefs.loopExp, store.prefs.loopGain))
                go = false;  // the camera was taken meanwhile: a later pass
            else
                loopOn = true;
        }
        if (go && g.start(loopSrc ? GuideSource::Loop : GuideSource::Session, now))
        {
            ran       = true;
            runFinder = w.finder;
            runScale  = w.scale;
            runLoop   = loopSrc;
            if (w.finder && !w.frame)
                autoLoopFlag = true;  // also the loop a calibration left running, now guiding again
        }
    }
    keepLoop = guideKeepLoop(loopOn, w.finder, in.busy, w.live, sup.state());
    centreFlag   = store.prefs.centreGoto;
    settleFlagMs = static_cast<uint32_t>(store.prefs.settleS) * 1000;
    autoStFlag   = static_cast<uint8_t>(sup.state());
    autoWhyFlag  = sup.reason();
}

// NVS writes stall the flash for a few ms: only here.
void run(void *)
{
    Preferences prefs;
    const bool ok = prefs.begin(cfg::kNvsNamespace, false);
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg::kGuideAutoTickMs));
        bool save = false;
        bool fix  = false;
        static GuideStore s;  // this task only
        static GuideMeta sm;
        const World w        = look();
        const bool sesBusy   = session::busy();
        {
            Lock l;
            if (boxFull)
            {
                boxFull       = false;
                g.arcsecPerPx = static_cast<float>(w.scale);  // px -> arcsec of the graph and RMS
                g.onFrame(box);
                watch.feed(g, guideAngleKnown(runDec) && std::fabs(runDec) > cfg::kGuideDecCompMaxDeg);
            }
            if (g.takeNewCal())  // into the position it was made at, with the scale it was made at
            {
                const int p = calFinder ? kGuidePosFinder : kGuidePosEyepiece;
                store.pos[p] = GuidePosCal{g.cal, static_cast<float>(w.scale), calUtc};
                meta.pos[p]  = guideMetaOf(store.pos[p], runDec);
                rotated[p]   = false;  // its baseline: the next solve
                save = true;
            }
            tick(w, sesBusy, millis());
            if (w.session && !watchSession)
                watch.newSession();
            watchSession = w.session;
            watch.step();  // one trial period a pass (core/MountWatch: its cost)
            save        = save || settingsNew;
            settingsNew = false;
            if (save)
            {
                store.set = g.set;
                s         = store;
                sm        = meta;
                fix       = g.polarFix;
            }
        }
        if (save && ok)
        {
            prefs.putBytes(kKey, &s, sizeof(s));
            prefs.putBytes(kMetaKey, &sm, sizeof(sm));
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
        static uint8_t blob[sizeof(GuideStore)];  // setup() only
        const size_t len = prefs.getBytesLength(kKey);
        // A GDE1 record (one calibration) becomes the eyepiece's, made at today's optics (optics::begin ran first);
        // the guide task stores it again in the new layout.
        if (len <= sizeof(blob) && prefs.getBytes(kKey, blob, len) == len &&
            guideStoreLoad(blob, len, optics::scale(), store) == GuideLoad::Migrated)
            settingsNew = true;
        static GuideMeta m;  // setup() only
        const size_t mlen = prefs.getBytesLength(kMetaKey);
        meta = guideMetaLoad(&m, mlen == sizeof(m) && prefs.getBytes(kMetaKey, &m, mlen) == mlen ? mlen : 0, store);
        g.set      = store.set;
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
    // The Frame loop was asked for: automatic guiding's own loop gives it the camera (its run ends idle, never failed, so
    // it guides from the Frame loop's frames after the settle). A calibration keeps its loop (the Frame POST refuses then).
    if (frame::running() && g.state() != GuideState::Calibrating)
    {
        if (wantsLoop())
            g.stop(nullptr);
        loopOn = false;
        return false;
    }
    const bool c = wantsLoop() || keepLoop;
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
    loopOn       = false;
    autoLoopFlag = false;
    if (wantsLoop())
        g.stop(error ? error : "stopped");
}

void frameEnded()
{
    if (!mtx)
        return;
    Lock l;
    if (wantsLoop())  // idle: automatic guiding starts its own loop again (the finder); a calibration fails
        g.stop(g.state() == GuideState::Calibrating ? "stopped" : nullptr);
}

bool centreGoto()
{
    return centreFlag;
}

uint32_t settleMs()
{
    return settleFlagMs;
}

void autoState(GuideAutoState &st, const char *&why)
{
    st  = static_cast<GuideAutoState>(autoStFlag.load());
    why = autoWhyFlag.load();
}

bool rms(float &ra, float &dec, float &total, int &n)
{
    if (!mtx)
        return false;
    Lock l;
    n = g.historyCount();
    if (n < 2)
        return false;
    g.rms(ra, dec, total);
    return true;
}

bool mountLine(char *out, size_t cap)
{
    if (!mtx)
        return false;
    Lock l;
    return watch.line(out, cap);
}

bool ditherNext(int n)
{
    if (!mtx)
        return false;
    Lock l;
    return g.ditherNext(n);
}

bool dithering(uint32_t &endMs)
{
    if (!mtx)
        return false;
    Lock l;
    endMs = g.ditherEndMs();
    return g.dithering(millis());
}

int dithers()
{
    if (!mtx)
        return 0;
    Lock l;
    return g.dithers();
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
        g.refused(answer.id, answer.answered ? "notracking" : "nomotus");
        return false;
    }
    g.sent(answer.id, millis());  // it goes now
    watch.sent(asked);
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

bool calibrating()
{
    return mtx && calFlag && !owed();
}

bool autoLoop()
{
    return autoLoopFlag;
}

void yieldNow()
{
    if (!mtx)
        return;
    const bool ran = running();
    command(GuideCmd::Pause);  // the run ends now (owed stop); it resumes after the settle once the job is over; when
                               // paused already, the hold starts again from here (the move is still to come)
    if (ran)
        dropOwed = true;
}

bool takeDrop()
{
    return dropOwed.exchange(false);
}

void command(GuideCmd c)
{
    if (!mtx || c == GuideCmd::None)
        return;
    const bool end = c != GuideCmd::TrackOn && running();
    // A calibration it interrupts fails with the reason (as before); an automatic run just ends (GuideAuto says why).
    const char *why = calFlag ? guideCmdError(c) : nullptr;
    portENTER_CRITICAL(&owedMux);
    post(Ev{false, false, static_cast<uint8_t>(c), 0, millis()});
    if (end)
    {
        stopOwed = true;
        owedWhy  = why;
    }
    portEXIT_CRITICAL(&owedMux);
    if (end)
        Lock l(0);  // applied now when free, else by the next holder; running() is false from here either way
    xTaskNotifyGive(task);
}

void mountState(XuMount m, uint32_t sentMs)
{
    if (!mtx)
        return;
    if (m == XuMount::Lcd && calibrating())
        stop("lcd");  // Motus's LCD moves the mount: a calibration measures nothing now (an automatic run just pauses)
    const bool nudging = nudgeBusy || static_cast<int32_t>(sentMs - nudgeEndMs.load()) <= 0;
    portENTER_CRITICAL(&owedMux);
    post(Ev{true, nudging, static_cast<uint8_t>(m), sentMs, millis()});
    portEXIT_CRITICAL(&owedMux);
    xTaskNotifyGive(task);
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
        nudgeEndMs = millis();
        nudgeBusy  = false;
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
        nudgeEndMs = millis();
        solve::stop();
        stop("nudge");
        session::stop(true, "nudge");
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
    nudgeEndMs = millis();
    nudgeBusy  = false;
    blog::printf("guide: %s", text);  // after the lock: the USB log may stall
}

void solved(RaDec centre, double rotDeg, double scale, int parity)
{
    if (!mtx)
        return;
    const int pos = optics::finder() ? kGuidePosFinder : kGuidePosEyepiece;  // the camera that took the solved frame
    bool save     = false, turned = false;
    double d = 0, base = 0;
    {
        Lock l;
        const GuidePosCal &pc = store.pos[pos];
        GuidePosMeta &pm      = meta.pos[pos];
        if (!pc.cal.valid)
            return;
        const bool had = guideAngleKnown(pm.rot);
        d              = guideRotation(pc.cal, centre, rotDeg, scale, parity);
        if (!guideAngleKnown(d))
            return;  // near the pole: says nothing, the last hint stands
        turned = rotated[pos] = guideRotated(d, pm.rot);
        base           = pm.rot;
        save           = !had && guideAngleKnown(pm.rot);
        settingsNew    = settingsNew || save;
    }
    if (save)
        xTaskNotifyGive(task);  // the guide task stores the baseline
    // After the lock (the USB log may stall); the sky check reads the sign convention from it (bench-test.md).
    blog::printf("guide: solve at the %s: camera at %.1f deg to its calibration (baseline %s%.1f)%s\n",
                 pos == kGuidePosFinder ? "finder" : "eyepiece", d, guideAngleKnown(base) ? "" : "none, ",
                 guideAngleKnown(base) ? base : 0.0, turned ? ": turned, calibrate again" : "");
}

const char *statusBody(char *out, size_t cap, bool wait)
{
    if (!mtx)
    {
        std::snprintf(out, cap, "{\"ok\":false,\"error\":\"off\"}");
        return "503 Service Unavailable";
    }
    static Guider copy;     // httpd task only; too big for comfort on its stack next to the body
    static GuideInfo info;  // httpd task only
    {
        Lock l(wait ? portMAX_DELAY : pdMS_TO_TICKS(2));
        if (!l.held)
            return nullptr;  // the guide task holds it: the push asks again next round
        copy        = g;
        info.state  = sup.state();
        info.reason = sup.reason();  // a static token
        info.finder = curFinder;
        info.cal[0] = store.pos[0];
        info.cal[1] = store.pos[1];
        info.prefs  = store.prefs;
        info.rotated[0] = rotated[0];
        info.rotated[1] = rotated[1];
        info.meta[0]    = meta.pos[0];
        info.meta[1]    = meta.pos[1];
        info.mountHint  = watch.hint();  // a static token
    }
    copy.arcsecPerPx = static_cast<float>(optics::scale());
    return guideStatusJson(copy, out, cap, &info) ? "200 OK" : nullptr;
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
        case GuideOp::Stop:  // a STOP for automatic guiding too: it waits until tracking is on again (the old page's STOP)
            command(GuideCmd::Stop);
            return http::sendJson(req, "200 OK", "{\"ok\":true}");
        case GuideOp::Start:  // guiding is automatic (v0.21): "Guide automatically" in the settings
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"auto\"}");
        case GuideOp::Set:
        {
            Lock l;
            guideApply(r, g.set);
            guideApplyPrefs(r, store.prefs);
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
    const bool finder = optics::finder();
    const int64_t ms  = sntp::utcMs();  // not under the mutex
    const char *err   = nullptr;
    {
        Lock l;
        const double exp = r.hasExp ? r.exp : store.prefs.loopExp;
        const int gain   = r.hasGain ? r.gain : store.prefs.loopGain;
        // Iris's other runs move the mount; a calibration runs already, or a session's frames are being guided
        // (the session holds the camera the calibration needs).
        if (solve::busy() ||
            (g.running() && (g.state() == GuideState::Calibrating || g.source() == GuideSource::Session)))
            err = "busy";
        else if (autofocus::running() || darks::running())  // the camera's: they go first
            err = "busy";
        else if (session::frameLoop() && !frame::running())  // a Frame loop that is ending: the page asks again
            err = "busy";
        else
        {
            if (g.running())  // the finder's automatic loop: the calibration takes it over (same loop, new reference)
            {
                g.stop(nullptr);
                ran = false;
            }
            // The loop: the one still running keeps going (its exposure stays), else a new one is queued; the Frame loop's
            // frames serve as well.
            if (!loopOn && !session::frameLoop())
            {
                if (session::busy())
                    err = "busy";
                else if (mem::refusal("guide loop", memNeedRaw(kMemBinned)))  // loose: the RAW init is the check
                    err = "lowmem";
                else if (!session::startLoop(exp, gain))
                    err = "busy";
                else
                    loopOn = true;
            }
            if (!err)
            {
                autoLoopFlag = false;  // the user's run now
                g.calibrate();
                calFinder = finder;  // stored into this position when it ends (the optics refuse a change meanwhile)
                calUtc    = r.utc ? r.utc
                            : ms / 1000 >= nights::kClockFrom ? static_cast<uint32_t>(ms / 1000)
                                                              : 0;
            }
        }
    }
    if (err)
    {
        char reply[48];
        std::snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", err);
        // lowmem: 503 like the session, stack and solve refusals (the page shows the same text); the rest 409
        return http::sendJson(req, std::strcmp(err, "lowmem") == 0 ? "503 Service Unavailable" : "409 Conflict", reply);
    }
    xTaskNotifyGive(task);
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}
}  // namespace iris::guide
