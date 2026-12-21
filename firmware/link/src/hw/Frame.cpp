#include "hw/Frame.hpp"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "BridgeConfig.hpp"
#include "core/Frame.hpp"
#include "core/Lease.hpp"
#include "core/Nights.hpp"
#include "core/SdApi.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Cam.hpp"
#include "hw/Catalog.hpp"
#include "hw/Darks.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"
#include "net/Log.hpp"

namespace bridge::frame
{
namespace
{
// The encoder's scratch (PSRAM, only while the loop runs): the writer, the 4096-bin histogram, the stretch table, an
// 8-row RGB strip and the writer's output stage.
struct Work
{
    JpegWriter jw;
    uint32_t hist[kFrameBinMax + 1];
    uint8_t lut[kFrameBinMax + 1];
    uint8_t strip[kFrameW * 8 * 3];
    uint8_t stage[1024];
    Star cur[kSolveMaxImg];  // the frame's stars (session::lastStars)
    FrameAim aim;            // a copy of the target's reference, read outside the lock
};
constexpr uint32_t kStartWaitMs = 20000;  // the finder's guide loop hands the camera over within one frame and its teardown

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
// Under lock.
FrameLoopState state = FrameLoopState::Off;
const char *err      = nullptr;
bool asked           = false;  // the page wants the loop (POST start until stop, lease, live, a failure)
uint32_t askedMs     = 0;      // when the start came (the hand-over wait)
uint32_t run         = 0;      // the loop's lease number
RunLease lease;
double askExp        = cfg::kFrameExpDefault;
int askGain          = cfg::kFrameGainDefault;
bool keepOn          = true;
uint32_t frameN      = 0;
bool hasLv           = false;
FrameLevels lv{};
Work *work           = nullptr;
uint8_t *jpg[2]      = {nullptr, nullptr};
size_t jpgLen[2]     = {0, 0};
uint32_t jpgId[2]    = {0, 0};
int front            = -1;  // the buffer GET sends (-1: none yet)
int reading          = -1;  // the buffer a GET sends right now (kHanded: a closed loop's, see close())
constexpr int kHanded = 2;
// close() hands the buffers a send still reads to the sender, which frees them when the send ends.
Work *heldWork       = nullptr;
uint8_t *heldJpg[2]  = {nullptr, nullptr};
bool tooBig          = false;  // the latest frame's JPEG did not fit (the preview shown is older)
FrameMark mark{};
uint32_t nudgeMs     = 0;
// The latest frame's brightest star and its SNR (the finder's Guide view), the target's distance from centre on it.
bool hasStar         = false;
Star star{};
float starSnr        = 0;
bool hasDist         = false;
double dist          = 0;
// The target on the last Centre solve's frame (core FrameAim, PSRAM, made at the first one); aimScale: the optics'
// scale then (a change drops it: the stars no longer match the frame).
FrameAim *aimRef     = nullptr;
double aimScale      = 0;
AimEpoch aimEpochs;  // under lock: bumped by every drop
// The preview's sender: GET ?img=1 hands its request over (httpd_req_async_handler_begin, as net/Files does) so the
// httpd task, which also reads every WebSocket STOP, never sends 40-190 KB itself. One at a time (`reading` stays set
// until the send ended; a second GET meanwhile gets 204). Its stack in PSRAM: it never writes flash or NVS.
constexpr uint32_t kTxStack = 6144;  // httpd_resp_send + snprintf, as net/Files' worker
struct Tx
{
    httpd_req_t *req;
    const uint8_t *p;  // taken with `reading`: close() may clear jpg[] before the sender wakes
    size_t n;
    uint32_t id;
};
QueueHandle_t txQueue = nullptr;

// A send's end (or a GET that never queued one): the next GET may send; previews close() handed over are freed.
void sendEnded()
{
    portENTER_CRITICAL(&lock);
    reading = -1;
    Work *w = heldWork;
    uint8_t *a = heldJpg[0], *b = heldJpg[1];
    heldWork   = nullptr;
    heldJpg[0] = heldJpg[1] = nullptr;
    portEXIT_CRITICAL(&lock);
    heap_caps_free(a);
    heap_caps_free(b);
    if (w)
    {
        w->~Work();
        heap_caps_free(w);
    }
}

void txRun(void *)
{
    for (;;)
    {
        Tx t{};
        xQueueReceive(txQueue, &t, portMAX_DELAY);
        char hdr[12];
        std::snprintf(hdr, sizeof(hdr), "%lu", static_cast<unsigned long>(t.id));
        httpd_resp_set_type(t.req, "image/jpeg");
        httpd_resp_set_hdr(t.req, "Cache-Control", "no-store");
        httpd_resp_set_hdr(t.req, "X-Frame", hdr);
        {
            http::SendTimeout slow(t.req, cfg::kFileSendTimeoutS);  // 40-190 KB: not the server's 1 s
            httpd_resp_send(t.req, reinterpret_cast<const char *>(t.p), static_cast<ssize_t>(t.n));
        }
        httpd_req_async_handler_complete(t.req);
        sendEnded();
    }
}

void dropAim()
{
    portENTER_CRITICAL(&lock);
    if (aimRef)
        aimRef->on = false;
    aimEpochs.drop();
    hasDist = false;
    portEXIT_CRITICAL(&lock);
}

// Loop task only.
bool lastTgtOk = false;  // the Drive's last target as the previous :XU# showed it
RaDec lastTgt{};
GotoWatch gotoWatch;
KeepTimer keepTimer;
ArrivalWait arrival;  // a foreign GoTo end while a Centre ran: the automatic Centre once the solve task is free
constexpr uint32_t kArrivalWaitMs = 15000;  // a stopped Centre ends at its next check (a solve cancels between patches)

const char *keepNow(const char *&why)
{
    const bool finder = optics::finder();  // Keep centred is the eyepiece's (the finder guides by itself)
    portENTER_CRITICAL(&lock);
    const bool on   = keepOn && !finder;
    const bool loop = state == FrameLoopState::Running;
    portEXIT_CRITICAL(&lock);
    GuideAutoState st;
    const char *reason = "";
    guide::autoState(st, reason);
    const char *s = nullptr;
    keepStatus(on, loop, session::imaging(), st, reason, s, why);
    return s;
}
}  // namespace

bool begin()
{
    txQueue = xQueueCreate(1, sizeof(Tx));
    if (txQueue && xTaskCreatePinnedToCoreWithCaps(txRun, "frame_tx", kTxStack, nullptr, tskIDLE_PRIORITY + 1, nullptr, 0,
                                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS)
        return true;
    if (txQueue)
        vQueueDelete(txQueue);
    txQueue = nullptr;  // no consumer: a GET must never park its request on a queue nobody reads
    return false;
}

// ---- Camera task ----

bool open()
{
    tooBig = false;  // a new loop starts with no oversized frame (close() left no buffers behind)
    Work *w = static_cast<Work *>(heap_caps_malloc(sizeof(Work), MALLOC_CAP_SPIRAM));
    uint8_t *a = static_cast<uint8_t *>(heap_caps_malloc(cfg::kFrameJpegCap, MALLOC_CAP_SPIRAM));
    uint8_t *b = static_cast<uint8_t *>(heap_caps_malloc(cfg::kFrameJpegCap, MALLOC_CAP_SPIRAM));
    if (!w || !a || !b)
    {
        heap_caps_free(w);
        heap_caps_free(a);
        heap_caps_free(b);
        blog::printf("frame: no memory for the previews\n");
        return false;
    }
    new (w) Work();
    portENTER_CRITICAL(&lock);
    work   = w;
    jpg[0] = a;
    jpg[1] = b;
    front  = -1;
    hasLv  = false;
    hasStar = hasDist = false;
    state  = FrameLoopState::Running;
    portEXIT_CRITICAL(&lock);
    mem::log("frame previews");
    return true;
}

void close(const char *error)
{
    portENTER_CRITICAL(&lock);
    const bool wasAsked = asked;
    asked               = false;
    lease.end();
    // Asked off (stop, lease, live: err set there) ends it as off; its own error (no frames, no memory) as failed.
    state = wasAsked && error ? FrameLoopState::Failed : FrameLoopState::Off;
    if (wasAsked)
        err = error;
    portEXIT_CRITICAL(&lock);
    // A healthy preview download (190 KB at ~90 KB/s) ends within this; a slower one (10 s per stall, txRun) gets the
    // buffers and frees them itself, so a session start never waits on a phone.
    constexpr int kSendWaitTicks = 100;  // x 20 ms
    for (int i = 0; i < kSendWaitTicks; ++i)
    {
        portENTER_CRITICAL(&lock);
        const bool busy = reading == 0 || reading == 1;  // kHanded reads a closed loop's buffers, not these
        portEXIT_CRITICAL(&lock);
        if (!busy)
            break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    portENTER_CRITICAL(&lock);
    Work *w = work;
    uint8_t *a = jpg[0], *b = jpg[1];
    const bool sending = reading == 0 || reading == 1;
    Work *oldW = nullptr;
    uint8_t *oldA = nullptr, *oldB = nullptr;
    if (sending)  // the held slots are empty (sendEnded() clears them before a new send); freed below if not
    {
        oldW       = heldWork;
        oldA       = heldJpg[0];
        oldB       = heldJpg[1];
        heldWork   = w;
        heldJpg[0] = a;
        heldJpg[1] = b;
        reading    = kHanded;
    }
    work   = nullptr;
    jpg[0] = jpg[1] = nullptr;
    front  = -1;
    portEXIT_CRITICAL(&lock);
    heap_caps_free(oldA);
    heap_caps_free(oldB);
    if (oldW)
    {
        oldW->~Work();
        heap_caps_free(oldW);
    }
    if (sending)
    {
        blog::printf("frame loop ended%s%s (a preview download still runs: it frees the previews)\n", error ? ": " : "",
                     error ? error : "");
        return;
    }
    heap_caps_free(a);
    heap_caps_free(b);
    if (w)
    {
        w->~Work();
        heap_caps_free(w);
    }
    blog::printf("frame loop ended%s%s\n", error ? ": " : "", error ? error : "");
}

bool keepGoing()
{
    const bool live = cam::liveHeld();
    portENTER_CRITICAL(&lock);
    if (asked && live)  // the Live view asked for the camera: the loop gives it up
    {
        asked = false;
        err   = "live";
    }
    const bool go = asked;
    portEXIT_CRITICAL(&lock);
    return go;
}

void setup(double &exp, int &gain)
{
    portENTER_CRITICAL(&lock);
    exp  = askExp;
    gain = askGain;
    portEXIT_CRITICAL(&lock);
}

void preview(const uint16_t *bin)
{
    if (!work)
        return;
    // This frame's stars (stored just before this call, the same camera task): the brightest boxed with its SNR, and
    // the target carried from the last Centre solve by the field's shift.
    uint32_t age = 0;
    int sw = 0, sh = 0;
    const int ns  = session::lastStars(work->cur, kSolveMaxImg, age, sw, sh);
    const float q = ns > 0 ? frameStarSnr(bin, kFrameW, kFrameH, work->cur[0].x, work->cur[0].y) : 0;
    const double optScale = optics::scale();
    portENTER_CRITICAL(&lock);
    if (aimRef && aimRef->on && std::fabs(optScale - aimScale) > 1e-6 * aimScale)
    {
        aimRef->on = false;  // other optics: another pixel scale
        aimEpochs.drop();
    }
    work->aim.on = aimRef && aimRef->on;
    if (work->aim.on)
        work->aim = *aimRef;
    portEXIT_CRITICAL(&lock);
    double d      = 0;
    const bool hd = frameAimDist(work->aim, work->cur, ns, d);
    portENTER_CRITICAL(&lock);
    hasStar = ns > 0;
    if (hasStar)
        star = work->cur[0];
    starSnr = q;
    hasDist = hd;
    dist    = d;
    portEXIT_CRITICAL(&lock);
    const FrameLevels l = frameLevels(bin, static_cast<size_t>(kFrameW) * kFrameH, work->hist);
    frameStretchLut(l.stretch, work->lut);
    portENTER_CRITICAL(&lock);
    const int b     = front == 0 ? 1 : 0;
    const bool free = reading != b;  // the page still reads that one: this frame gets no JPEG (latest wins)
    uint8_t *dst    = jpg[b];
    portEXIT_CRITICAL(&lock);
    const size_t n = free && dst ? frameJpeg(bin, kFrameW, kFrameH, work->lut, cfg::kFrameJpegQuality, work->strip,
                                             work->stage, sizeof(work->stage), work->jw, dst, cfg::kFrameJpegCap)
                                 : 0;
    portENTER_CRITICAL(&lock);
    lv    = l;
    hasLv = true;
    if (free && dst)
        tooBig = n == 0;  // over cfg::kFrameJpegCap: counted in the status, the next frame tries again
    if (n)
    {
        jpgLen[b] = n;
        jpgId[b]  = ++frameN;
        front     = b;
    }
    portEXIT_CRITICAL(&lock);
}

// ---- Any task ----

bool running()
{
    portENTER_CRITICAL(&lock);
    const bool r = asked || state == FrameLoopState::Running;
    portEXIT_CRITICAL(&lock);
    return r;
}

bool keep()
{
    const bool finder = optics::finder();
    portENTER_CRITICAL(&lock);
    const bool k = keepOn && !finder && state == FrameLoopState::Running;
    portEXIT_CRITICAL(&lock);
    return k;
}

uint32_t aimEpoch()
{
    portENTER_CRITICAL(&lock);
    const uint32_t e = aimEpochs.n;
    portEXIT_CRITICAL(&lock);
    return e;
}

void aim(const Star *ref, int n, double x, double y, double scale, uint32_t epoch)
{
    if (!aimRef)  // the first Centre solve (solve task only): never freed
    {
        void *m = heap_caps_malloc(sizeof(FrameAim), MALLOC_CAP_SPIRAM);
        if (!m)
            return;
        FrameAim *a = new (m) FrameAim();
        portENTER_CRITICAL(&lock);
        aimRef = a;
        portEXIT_CRITICAL(&lock);
    }
    n = n < kSolveMaxImg ? n : kSolveMaxImg;
    const double opt = optics::scale();
    portENTER_CRITICAL(&lock);
    if (!aimEpochs.fresh(epoch))  // dropped while that solve ran (another GoTo or Sync, other optics)
    {
        portEXIT_CRITICAL(&lock);
        return;
    }
    std::memcpy(aimRef->ref, ref, sizeof(Star) * n);
    aimRef->n     = n;
    aimRef->x     = x;
    aimRef->y     = y;
    aimRef->scale = scale;
    aimRef->on    = n > 0;
    aimScale      = opt;
    portEXIT_CRITICAL(&lock);
}

// ---- Loop task ----

namespace
{
// A GoTo ended (not the Link's own): the automatic Centre, or the reason it skips. iv: Arbiter::interventions at the
// arrival (the Centre's move gate counts client moves from there).
void arrived(uint32_t iv)
{
    AutoCentreIn in{};
    in.on      = guide::centreGoto();
    in.finder  = optics::finder();
    in.camera  = cam::ready() || session::frameLoop();
    in.session = session::imaging();
    in.busy    = solve::busy() || autofocus::running() || darks::running() || guide::calibrating() ||
              catalog::uploading() || sd::formatting();
    const char *why = autoCentreSkip(in);
    if (!why)
    {
        portENTER_CRITICAL(&lock);
        const FrameMark m = mark;
        portEXIT_CRITICAL(&lock);
        why = solve::centreAuto("goto", m, &iv);
    }
    if (why)
        solve::centreSkip("goto", why);
}
}  // namespace

void onXu(const char *p, size_t n, uint32_t iv, uint32_t gotos)
{
    int st = -1;
    if (!p || !lxParseUiState(p, n, st))
        st = -1;
    RaDec tgt{};
    const RaDec *t = p && xuTarget(p, n, tgt) ? &tgt : nullptr;
    // Another GoTo or Sync (the Drive's last target changed, not by a Centre's own GoTo): the target the distance on
    // every frame is measured to is no longer the mount's.
    if (t && (!lastTgtOk || tgt.ra != lastTgt.ra || tgt.dec != lastTgt.dec) && !solve::ownArrival(t))
        dropAim();
    if (t)
    {
        lastTgtOk = true;
        lastTgt   = tgt;
    }
    if (!gotoWatch.onState(st, iv, t, gotos))
        return;
    // A GoTo ended, tracking. The Link's own (a Centre round) never counts; another one during a Centre makes that
    // Centre stale: it ends, and the automatic Centre follows once the solve task is free (tick).
    if (solve::ownArrival(t))
        return;
    if (solve::centring())
    {
        blog::printf("centre: a GoTo ended during a Centre: it stops, the automatic Centre follows\n");
        solve::centreDrop();
        dropAim();  // its solve, if it still ends, must not arm the old target (AimEpoch)
        arrival.start(millis(), iv);
        return;
    }
    arrived(iv);
}

void leaseLapse()
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock);
    lease.lapse(now, cfg::kRunLeaseMs);
    portEXIT_CRITICAL(&lock);
}

void tick(uint32_t now)
{
    switch (arrival.tick(solve::busy(), now, kArrivalWaitMs))
    {
        case ArrivalWait::Step::Go:
            arrived(arrival.iv);
            break;
        case ArrivalWait::Step::Skip:
            solve::centreSkip("goto", "busy");
            break;
        case ArrivalWait::Step::None:
            break;
    }
    bool start = false, gone = false;
    double e   = 0;
    int g      = 0;
    portENTER_CRITICAL(&lock);
    if (asked && lease.expired(now, cfg::kRunLeaseMs))
    {
        asked = false;
        err   = "lease";
        gone  = true;
        if (state == FrameLoopState::Starting)
            state = FrameLoopState::Off;
    }
    if (asked && state == FrameLoopState::Starting)
    {
        if (static_cast<int32_t>(now - askedMs) > static_cast<int32_t>(kStartWaitMs))  // askedMs may be newer than now
        {
            asked = false;
            state = FrameLoopState::Failed;
            err   = "busy";
        }
        else
        {
            start = true;
            e     = askExp;
            g     = askGain;
        }
    }
    portEXIT_CRITICAL(&lock);
    if (gone)
        blog::printf("frame: nobody read the status for %lu s: the loop stops\n",
                     static_cast<unsigned long>(cfg::kRunLeaseMs / 1000));
    // The finder's automatic guide loop gives the camera up at its next frame (hw/Guide loopContinue): queue it then.
    if (start && !session::frameLoop() && !session::busy())
        session::startLoop(e, g, true);
    // Keep centred's drift solve: every cfg::kKeepSolveMs while it guides; the first one anchors the spot it holds, the
    // later ones bring the field back to it (one move). A pause (a nudge, a move) or off starts again (a new spot).
    const char *why = "";
    const char *ks  = keepNow(why);
    const bool on   = ks && std::strcmp(ks, "on") == 0;
    if (!on)
        solve::keepReset();
    if (keepTimer.due(on, now, cfg::kKeepSolveMs))
        solve::centreAuto("keep", FrameMark{});  // busy: the next period
}

// ---- HTTP ----

esp_err_t getFrame(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char query[64], val[12];
    bool img = false;
    const bool ctl = http::controlGet(req);  // a watcher reads the status only: no lease renewal, no preview slot (P20)
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK && ctl)
    {
        if (httpd_query_key_value(query, "run", val, sizeof(val)) == ESP_OK)
        {
            const uint32_t r = static_cast<uint32_t>(std::strtoul(val, nullptr, 10));
            portENTER_CRITICAL(&lock);
            if (r == run)
                lease.renew(millis());
            portEXIT_CRITICAL(&lock);
        }
        if (httpd_query_key_value(query, "centre", val, sizeof(val)) == ESP_OK)
            solve::renew(static_cast<uint32_t>(std::strtoul(val, nullptr, 10)));
        img = httpd_query_key_value(query, "img", val, sizeof(val)) == ESP_OK;
    }
    else if (!ctl && httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
             httpd_query_key_value(query, "img", val, sizeof(val)) == ESP_OK)
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"notprime\"}");
    if (img)
    {
        portENTER_CRITICAL(&lock);
        const int b = txQueue && reading < 0 && front >= 0 && jpg[front] ? front : -1;  // one send at a time
        Tx t{nullptr, nullptr, 0, 0};
        if (b >= 0)
        {
            reading = b;
            t       = Tx{nullptr, jpg[b], jpgLen[b], jpgId[b]};
        }
        portEXIT_CRITICAL(&lock);
        if (b >= 0 && httpd_req_async_handler_begin(req, &t.req) == ESP_OK)
        {
            if (xQueueSend(txQueue, &t, 0) == pdTRUE)
                return ESP_OK;
            httpd_req_async_handler_complete(t.req);  // never: `reading` admits one at a time
            t.req = nullptr;
        }
        if (b >= 0)
            sendEnded();  // close() may have handed this GET the previews meanwhile
        if (b >= 0 && !t.req)  // the async copy could not be made (no session slot): nothing was answered
            return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"busy\"}");
        httpd_resp_set_status(req, "204 No Content");  // none yet, or one is being sent: the page asks again
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, nullptr, 0);
    }
    FrameStatus s{};
    portENTER_CRITICAL(&lock);
    s.loop   = state == FrameLoopState::Off && asked ? FrameLoopState::Starting : state;
    s.error  = err;
    s.run    = run;
    s.frame  = frameN;
    s.exp    = askExp;
    s.gain   = askGain;
    s.levels = hasLv && state == FrameLoopState::Running;
    s.tooBig = tooBig && state == FrameLoopState::Running;
    s.lv     = lv;
    s.keepOn = keepOn;
    s.hasStar = hasStar && state == FrameLoopState::Running;
    s.starX   = star.x;
    s.starY   = star.y;
    s.starSnr = starSnr;
    s.hasDist = hasDist && state == FrameLoopState::Running;
    s.dist    = dist;
    portEXIT_CRITICAL(&lock);
    s.keepState = keepNow(s.keepWhy);
    solve::centreStatus(s.centre, s.centreRun);
    s.nudgeError = solve::stepError();
    char body[1100];
    return http::sendBody(req, frameStatusJson(s, body, sizeof(body)) ? "200 OK" : nullptr, body);
}

esp_err_t postFrame(httpd_req_t *req)
{
    char body[200];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    const FrameRequest r = parseFramePost(body, static_cast<size_t>(got));
    char reply[112];
    const auto refuse = [&](const char *status, const char *why) {
        std::snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", why);
        return http::sendJson(req, status, reply);
    };
    switch (r.op)
    {
        case FrameOp::Bad:
            return refuse("400 Bad Request", "invalid");
        case FrameOp::Start:
        {
            portENTER_CRITICAL(&lock);
            const bool on = asked;
            if (on)  // a running loop takes the new exposure, gain and Keep centred (those the body names)
            {
                if (r.hasExp)
                    askExp = r.exp;
                if (r.hasGain)
                    askGain = r.gain;
                if (r.hasKeep)
                    keepOn = r.keep;
                lease.renew(millis());
            }
            const uint32_t n = run;
            portEXIT_CRITICAL(&lock);
            if (on)
            {
                std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"run\":%lu}", static_cast<unsigned long>(n));
                return http::sendJson(req, "202 Accepted", reply);
            }
            if (!cam::readySoon())
                return refuse("503 Service Unavailable", "nocam");
            if (cam::liveHeld())
                return refuse("409 Conflict", "live");
            const bool autoLoop = guide::autoLoop();  // the finder's automatic guide loop hands the camera over
            // Autofocus decodes the live view's JPEG frames: a RAW loop under it would end its sweep.
            if (session::cameraTaken() || solve::busy() || darks::running() || guide::calibrating() ||
                autofocus::running())
                return refuse("409 Conflict", "busy");
            if (!autoLoop && mem::refusal("frame loop", memNeedRaw(kMemBinned + 2 * cfg::kFrameJpegCap + sizeof(Work))))
                return refuse("503 Service Unavailable", "lowmem");
            portENTER_CRITICAL(&lock);
            asked   = true;
            askedMs = millis();
            askExp  = r.exp;
            askGain = r.gain;
            keepOn  = r.keep;
            state   = FrameLoopState::Starting;
            err     = nullptr;
            hasLv   = false;
            const uint32_t id = ++run;
            lease.start(true, millis());
            portEXIT_CRITICAL(&lock);
            if (!autoLoop && !session::startLoop(r.exp, r.gain, true))
            {
                portENTER_CRITICAL(&lock);
                asked = false;
                state = FrameLoopState::Off;
                portEXIT_CRITICAL(&lock);
                return refuse("409 Conflict", "busy");
            }
            std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"run\":%lu}", static_cast<unsigned long>(id));
            return http::sendJson(req, "202 Accepted", reply);
        }
        case FrameOp::Stop:
            portENTER_CRITICAL(&lock);
            if (asked)
                err = nullptr;
            asked = false;
            if (state == FrameLoopState::Starting)
                state = FrameLoopState::Off;
            portEXIT_CRITICAL(&lock);
            return http::sendJson(req, "200 OK", "{\"ok\":true}");
        case FrameOp::Keep:
            portENTER_CRITICAL(&lock);
            keepOn = r.keep;
            portEXIT_CRITICAL(&lock);
            return http::sendJson(req, "200 OK", "{\"ok\":true}");
        case FrameOp::Nudge:
        {
            const uint32_t now = millis();
            portENTER_CRITICAL(&lock);
            const bool early = nudgeMs && now - nudgeMs < cfg::kNudgeMinMs;
            portEXIT_CRITICAL(&lock);
            if (early)
                return refuse("409 Conflict", "rate");
            if (const char *why = solve::step(r.axis, r.sign))
                return refuse("409 Conflict", why);
            portENTER_CRITICAL(&lock);
            nudgeMs = now;
            portEXIT_CRITICAL(&lock);
            return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
        }
        case FrameOp::Centre:
        {
            uint32_t id = 0;
            int status  = 409;
            if (const char *why = solve::centrePage(r.hasTarget, r.ra, r.dec, r.time, r.lease, id, status))
                return refuse(status == 503 ? "503 Service Unavailable" : "409 Conflict", why);
            if (id)
                std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"run\":%lu}", static_cast<unsigned long>(id));
            else
                std::snprintf(reply, sizeof(reply), "{\"ok\":true}");
            return http::sendJson(req, "202 Accepted", reply);
        }
        case FrameOp::CentreStop:
            solve::centreStop();
            return http::sendJson(req, "200 OK", "{\"ok\":true}");
        case FrameOp::Mark:
            portENTER_CRITICAL(&lock);
            mark = FrameMark{r.mark, RaDec{r.ra, r.dec}, millis()};
            portEXIT_CRITICAL(&lock);
            return http::sendJson(req, "200 OK", "{\"ok\":true}");
    }
    return refuse("400 Bad Request", "invalid");
}
}  // namespace bridge::frame
