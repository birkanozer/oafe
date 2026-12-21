#include "net/Log.hpp"
#include "hw/Autofocus.hpp"

#include <Arduino.h>
#include <esp32s3/rom/tjpgd.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/Autofocus.hpp"
#include "core/FocusApi.hpp"
#include "core/Lease.hpp"
#include "core/Optics.hpp"
#include "hw/Cam.hpp"
#include "hw/Focus.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Optics.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"

namespace bridge::autofocus
{
namespace
{
// Gray from JPEG: the ROM's TJpgDec (the core's own esp_jpeg decoder links the same ROM functions, CONFIG_JD_USE_ROM),
// fed the camera task's copy of a live view frame. Its output callback keeps only the centre crop, at full resolution,
// and stops the decoder below it, so no frame-sized buffer is needed at any frame size. The sensor stays in JPEG at the
// user's frame size, exposure and gain: no re-init, the live view keeps running during the sweep.
// measureStar's three 1 KB histograms + the ROM decoder's frames. In PSRAM: the task never writes flash or NVS (the
// focus position is stored by hw/Focus's own task, frames come from the camera task).
constexpr uint32_t kStack   = 8192;
constexpr UBaseType_t kPrio = 1;     // below the camera task (2) and httpd (5): a 5MP frame decodes for about a second
constexpr BaseType_t kCore  = 0;     // the loop runs on core 1
constexpr size_t kWork      = 4096;  // TJpgDec work area (about 3100 bytes with the ROM's 512-byte stream buffer)
constexpr size_t kMaxBody   = 96;
// The longest the run waits for the finder's automatic guide loop to give the camera back: its longest frame, the RAW
// teardown and the live view setup.
constexpr uint32_t kCamWaitMs = static_cast<uint32_t>(cfg::kGuideExpMax * 1000) + 15000;

SemaphoreHandle_t mtx = nullptr;
TaskHandle_t task     = nullptr;
bool started          = false;

// Under mtx. abortReq and every motor command the task gives are ordered by it: see command().
AfState st      = AfState::Idle;
bool abortReq   = false;
AfSample samples[cfg::kAfMaxSamples];
int count       = 0;
bool hasBest    = false;
int32_t best    = 0;
const char *err = nullptr;
AfPlan plan{};
int32_t startPos = 0;
RunLease lease;     // "lease":true: renewed by its phone's GET (?run=<leaseRun>), checked by tick()
uint32_t leaseRun = 0;

// Task only (allocated once in begin()).
uint8_t *work = nullptr;  // TJpgDec work area, internal RAM
uint8_t *gray = nullptr;  // kAfCrop^2 bytes, PSRAM

struct Lock
{
    Lock() { xSemaphoreTake(mtx, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mtx); }
};

// ---- Motor ----

// The task's only way to move the motor: refused once a stop came, and under mtx, so a stop() landing after the check
// finds the move already commanded and halts it.
bool command(int32_t pos)
{
    Lock l;
    if (abortReq)
        return false;
    focus::moveTo(pos);
    return true;
}

bool aborted()
{
    Lock l;
    return abortReq;
}

enum class Go : uint8_t
{
    Ok,
    Stopped,      // a stop came
    Interrupted,  // the motor is not where it was sent (another focus command), or the move did not end in time
};

// The slowest focus rate (:F1#, 5 % of kFocusSpeed) plus a margin.
uint32_t timeoutFor(int32_t from, int32_t to)
{
    const int32_t steps = std::abs(to - from) + focus::port().state().backlash;  // a reversal turns through the slack first
    return static_cast<uint32_t>(static_cast<float>(steps) * 1000.0f / (cfg::kFocusSpeed * 0.05f)) + 5000;
}

Go goTo(int32_t pos)
{
    const int32_t from = focus::position();
    if (!command(pos))
        return Go::Stopped;
    const bool rested = focus::waitStopped(timeoutFor(from, pos));
    if (aborted())
        return Go::Stopped;
    if (!rested)
    {
        focus::port().stop();
        return Go::Interrupted;
    }
    return focus::position() == pos ? Go::Ok : Go::Interrupted;
}

// Upward onto pos from kAfBacklash (or the focus backlash, when larger) below it (straight up when it starts below that
// point).
Go approach(int32_t pos)
{
    const int32_t a = afApproach(pos, focus::port().state().backlash);
    if (focus::position() > a)
    {
        const Go g = goTo(a);
        if (g != Go::Ok)
            return g;
    }
    return goTo(pos);
}

// ---- Frame ----

struct Src
{
    const uint8_t *jpg;
    size_t len;
    size_t at;
    int x0, y0, w, h;  // the crop, frame pixels
};

UINT readJpeg(JDEC *jd, BYTE *buf, UINT n)
{
    Src *s         = static_cast<Src *>(jd->device);
    const size_t k = std::min<size_t>(n, s->len - s->at);
    if (buf)  // nullptr: skip
        std::memcpy(buf, s->jpg + s->at, k);
    s->at += k;
    return static_cast<UINT>(k);
}

// One decoded block (RGB888) -> the crop's gray, (R + 2G + B) / 4 (the same whichever way round R and B come).
UINT writeGray(JDEC *jd, void *bitmap, JRECT *r)
{
    const Src *s = static_cast<const Src *>(jd->device);
    if (r->top >= s->y0 + s->h)
        return 0;  // below the crop: stop the decoder (JDR_INTR)
    if (r->left == 0)
        vTaskDelay(1);  // once per MCU row: a big frame decodes for seconds, and core 0's idle task feeds the 5 s task WDT
    const BYTE *rgb = static_cast<const BYTE *>(bitmap);
    const int rw    = r->right - r->left + 1;
    const int ys = std::max<int>(r->top, s->y0), ye = std::min<int>(r->bottom, s->y0 + s->h - 1);
    const int xs = std::max<int>(r->left, s->x0), xe = std::min<int>(r->right, s->x0 + s->w - 1);
    for (int y = ys; y <= ye; ++y)
        for (int x = xs; x <= xe; ++x)
        {
            const BYTE *p = rgb + ((y - r->top) * rw + (x - r->left)) * 3;
            gray[(y - s->y0) * s->w + (x - s->x0)] = static_cast<uint8_t>((p[0] + 2 * p[1] + p[2] + 2) >> 2);
        }
    return 1;
}

bool decodeCrop(const uint8_t *jpg, size_t len, Src &s, int &fw, int &fh)
{
    JDEC jd;
    s = Src{jpg, len, 0, 0, 0, 0, 0};
    if (jd_prepare(&jd, readJpeg, work, kWork, &s) != JDR_OK)
        return false;
    fw   = static_cast<int>(jd.width);
    fh   = static_cast<int>(jd.height);
    s.w  = std::min(cfg::kAfCrop, fw);
    s.h  = std::min(cfg::kAfCrop, fh);
    s.x0 = (fw - s.w) / 2;
    s.y0 = (fh - s.h) / 2;
    const JRESULT r = jd_decomp(&jd, writeGray, 0);
    return r == JDR_OK || r == JDR_INTR;
}

enum class Shot : uint8_t
{
    Ok,
    Frame,  // no frame, a broken one, or the frame size changed since the first
    Stopped,
    Interrupted,
};

// The star at `pos` (the motor at rest there): settle, a frame that began after the request, its crop measured.
Shot shoot(int32_t pos, StarMeasure &m, int &fw0, int &fh0)
{
    vTaskDelay(pdMS_TO_TICKS(cfg::kAfSettleMs));
    if (aborted())
        return Shot::Stopped;
    size_t len   = 0;
    uint8_t *jpg = cam::grabJpeg(len, cfg::kAfFrameTimeoutMs);
    if (aborted())
    {
        heap_caps_free(jpg);
        return Shot::Stopped;
    }
    if (jpg == nullptr)
        return Shot::Frame;
    Src s{};
    int fw = 0, fh = 0;
    const bool ok = decodeCrop(jpg, len, s, fw, fh);
    heap_caps_free(jpg);
    if (!ok)
        return Shot::Frame;
    if (fw0 == 0)
    {
        fw0 = fw;
        fh0 = fh;
    }
    else if (fw != fw0 || fh != fh0)
        return Shot::Frame;
    const FocusState f = focus::port().state();
    if (f.moving || f.pos != pos)  // moved by someone else while the frame was taken
        return Shot::Interrupted;
    m = measureStar(gray, s.w, s.h);
    return Shot::Ok;
}

// ---- Run ----

void finish(AfState state, const char *e, bool withBest = false, int32_t b = 0)
{
    Lock l;
    st      = state;
    err     = e;
    hasBest = withBest;
    best    = b;
}

void finish(Go g)
{
    finish(AfState::Failed, g == Go::Stopped ? "stopped" : "interrupted");
}

// ponytail: kAfSettleMs, kAfDropFrames and kAfBacklash are guesses, not bench numbers; one frame per sample (no
// averaging), so seeing shows as HFD noise the fit has to absorb. A sweep starting within kAfBacklash of 0 cannot back
// off below its first sample. A frame size change from the phone mid-run ends it as "frame" (or worse, one
// odd sample). Upgrade path: average 2-3 frames per sample, measure the drop count from frame timestamps.
void sweep()
{
    AfPlan p{};
    int32_t start = 0;
    {
        Lock l;
        p     = plan;
        start = startPos;
    }
    blog::printf("af: %ld..%ld step %ld from %ld\n", static_cast<long>(p.first),
                  static_cast<long>(p.first + (p.count - 1) * p.step), static_cast<long>(p.step), static_cast<long>(start));
    AfSample got[cfg::kAfMaxSamples];
    int n             = 0;
    int fw0 = 0, fh0  = 0;
    const char *fail  = nullptr;  // a clean failure: back to the start position
    for (int i = 0; i < p.count; ++i)
    {
        const int32_t pos = p.first + i * p.step;
        const Go g        = i == 0 ? approach(pos) : goTo(pos);  // upward from the first sample on
        if (g != Go::Ok)
            return finish(g);
        StarMeasure m{};
        const Shot s = shoot(pos, m, fw0, fh0);
        if (s == Shot::Stopped)
            return finish(Go::Stopped);
        if (s == Shot::Interrupted)
            return finish(Go::Interrupted);
        if (s == Shot::Frame)
        {
            fail = "frame";
            break;
        }
        blog::printf("af: %ld %s %.2f%s\n", static_cast<long>(pos), m.found ? "hfd" : "no star", static_cast<double>(m.hfd),
                      m.saturated ? " saturated" : "");
        if (m.found)
        {
            got[n] = {pos, m.hfd, m.saturated};
            Lock l;
            samples[count++] = got[n++];
        }
    }
    if (fail == nullptr)
    {
        const AfResult r = afFit(got, n);
        if (r.fit == AfFit::Ok)
        {
            blog::printf("af: best %ld\n", static_cast<long>(r.best));
            const Go g = approach(r.best);
            return g == Go::Ok ? finish(AfState::Done, nullptr, true, r.best) : finish(g);
        }
        fail = afFitError(r.fit);
    }
    blog::printf("af: failed (%s), back to %ld\n", fail, static_cast<long>(start));
    const Go g = approach(start);
    if (g != Go::Ok)
        return finish(g);
    finish(AfState::Failed, fail);
}

void run(void *)
{
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        // The finder's automatic guide loop may still hold the camera: it ends within one loop frame and the RAW
        // teardown once hw/Guide sees this run (cam::grabJpeg refuses while a session job runs).
        const uint32_t t0 = millis();
        // ... and the live view coming back after it (cam::readySoon): the sweep's frames are the live view's.
        while ((session::active() || (cam::readySoon() && !cam::liveBack())) && !aborted() && millis() - t0 < kCamWaitMs)
            vTaskDelay(pdMS_TO_TICKS(50));
        if (!aborted() && !cam::liveBack())
            finish(AfState::Failed, "nocam");  // no focuser move without the camera (a failed restore, the wait's end)
        else
            sweep();
        mem::log("autofocus end");
    }
}
}  // namespace

bool begin()
{
    mtx  = xSemaphoreCreateMutex();
    work = static_cast<uint8_t *>(heap_caps_malloc(kWork, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    gray = static_cast<uint8_t *>(heap_caps_malloc(static_cast<size_t>(cfg::kAfCrop) * cfg::kAfCrop, MALLOC_CAP_SPIRAM));
    if (!mtx || !work || !gray)
        return false;
    if (xTaskCreatePinnedToCoreWithCaps(run, "af", kStack, nullptr, kPrio, &task, kCore,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)
        return false;
    started = true;
    return true;
}

void stop()
{
    if (!started)
        return;
    Lock l;
    if (st != AfState::Running)
        return;
    abortReq = true;
    focus::port().stop();
}

bool running()
{
    if (!started)
        return false;
    Lock l;
    return st == AfState::Running;
}

void tick(uint32_t now)
{
    if (!started)
        return;
    bool gone = false;
    {
        Lock l;
        gone = st == AfState::Running && !abortReq && lease.expired(now, cfg::kRunLeaseMs);
        if (gone)
            lease.end();
    }
    if (gone)
    {
        blog::printf("af: nobody read the status for %lu s: the run stops\n",
                      static_cast<unsigned long>(cfg::kRunLeaseMs / 1000));
        stop();
    }
}

void leaseLapse()
{
    if (!started)
        return;
    Lock l;
    lease.lapse(millis(), cfg::kRunLeaseMs);
}

const char *statusBody(char *out, size_t cap)
{
    if (!started)
    {
        std::snprintf(out, cap, "{\"ok\":false,\"error\":\"off\"}");
        return "503 Service Unavailable";
    }
    AfSample copy[cfg::kAfMaxSamples];
    AfStatus s{};
    {
        Lock l;
        std::memcpy(copy, samples, sizeof(AfSample) * static_cast<size_t>(count));
        s = AfStatus{st, copy, count, hasBest, best, err};
    }
    return afStatusJson(s, out, cap) ? "200 OK" : nullptr;
}

esp_err_t getAuto(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    // Only the phone that started a leased run renews it (?run=<n> from the POST reply); pushes and other phones do not.
    char query[32], val[12];
    if (started && httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "run", val, sizeof(val)) == ESP_OK && http::controlGet(req))  // never a watcher's (P20)
    {
        const uint32_t run = static_cast<uint32_t>(std::strtoul(val, nullptr, 10));
        Lock l;
        if (run == leaseRun)
            lease.renew(millis());
    }
    char body[1024];  // the largest sweep fits (core test StatusJsonFitsTheLargestSweep)
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

esp_err_t postAuto(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    if (!started)
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"off\"}");
    const AfRequest r = parseAfPost(body, static_cast<size_t>(got));
    if (r.op == AfOp::Bad)
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (r.op == AfOp::Stop)
    {
        stop();
        return http::sendJson(req, "200 OK", "{\"ok\":true}");
    }
    // An imaging session or a plate solve holds the camera; the finder's automatic guide loop yields (hw/Guide pauses it
    // while autofocus runs; run() waits for the camera).
    if ((session::busy() && !guide::autoLoop()) || solve::busy())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (!cam::readySoon())
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
    const FocusState f = focus::port().state();
    // Auto (range or step left out): from the focal ratio at the focuser and the focus mm settings (core afAutoFill).
    int32_t range = r.range, step = r.step;
    afAutoFill(opticsFocusRatio(optics::get()), focusPerMmX10(f.scale) / 10.0, f.max, range, step);
    enum class V : uint8_t
    {
        Start,
        Busy,
        Bad
    } v;
    {
        Lock l;
        AfPlan p{};
        if (st == AfState::Running || f.moving)
            v = V::Busy;
        else if (!afPlan(f.pos, range, step, f.max, p))
            v = V::Bad;
        else
        {
            v        = V::Start;
            st       = AfState::Running;
            abortReq = false;
            count    = 0;
            hasBest  = false;
            best     = 0;
            err      = nullptr;
            plan     = p;
            startPos = f.pos;
            lease.start(r.lease, millis());
            if (r.lease)
                ++leaseRun;
        }
    }
    if (v == V::Busy)
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    if (v == V::Bad)
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    xTaskNotifyGive(task);
    if (!r.lease)
        return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
    char reply[48];
    {
        Lock l;
        std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"run\":%lu}", static_cast<unsigned long>(leaseRun));
    }
    return http::sendJson(req, "202 Accepted", reply);
}
}  // namespace bridge::autofocus
