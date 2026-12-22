#include "net/Log.hpp"
#include "hw/Cam.hpp"

#include <Arduino.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "IrisConfig.hpp"
#include "core/CamApi.hpp"
#include "core/Session.hpp"
#include "core/Solve.hpp"
#include "hw/Autofocus.hpp"
#include "hw/CamTemp.hpp"
#include "hw/Darks.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Files.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Outbound.hpp"
#include "net/Prime.hpp"
#include "net/Tls.hpp"
#include "net/TlsMem.hpp"

namespace iris::cam
{
namespace
{
static_assert(FRAMESIZE_96X96 == 0 && FRAMESIZE_VGA == 10 && FRAMESIZE_UXGA == 15 && FRAMESIZE_QXGA == 19 &&
                  FRAMESIZE_5MP == 24 && FRAMESIZE_INVALID == kCamFramesizes,
              "core/CamApi kCamFramesize must follow esp32-camera's framesize_t");

// 8 KB: esp_camera_init (sensor probe, driver logging) runs on it. Priority above the SD task (idle) and below httpd
// (5); it blocks on frames and sockets most of the time. Core 0: the loop runs on core 1.
constexpr uint32_t kStack   = 8192;
constexpr UBaseType_t kPrio = 2;
constexpr BaseType_t kCore  = 0;
constexpr size_t kMaxBody   = 256;   // POST /api/cam
// A failed boot probe is tried again (bench t11: "Detected camera not supported" after a software reset stayed nocam
// until `cam on`); still failed after these, only POST {"init":true} or `cam on` tries again.
constexpr int kBootRetries      = 3;
constexpr uint32_t kBootRetryMs = 2000;

// Shared with the httpd task.
portMUX_TYPE lock  = portMUX_INITIALIZER_UNLOCKED;
CamStatus shared{};  // state Starting until the boot init ends
CamSettings pending{};
bool offReq        = false;  // `cam off` (net/Console): the camera task deinitialises the sensor and stays stopped
TaskHandle_t task  = nullptr;
// Autofocus frame hand-over (grabJpeg): Wanted by the caller, Ready (grabBuf may be nullptr: failed) by the camera task,
// back to Idle by the caller, who frees grabBuf. A copy taken after the caller gave up is freed by the camera task.
enum class Grab : uint8_t
{
    Idle,
    Wanted,
    Ready
};
Grab grab         = Grab::Idle;
uint8_t *grabBuf  = nullptr;
size_t grabLen    = 0;
SemaphoreHandle_t grabDone = nullptr;

// Camera task only.
httpd_req_t *viewer = nullptr;  // GET /stream's async request while its frames go out
char viewerId[prime::kIdLen + 1] = "";  // the viewer's phone id (?id=): a handover closes a viewer that lost control
std::atomic<bool> recheck{false};       // recheckViewer(): the camera task looks at it next pass
std::atomic<uint32_t> liveWantMs{0};  // a live view request refused during a RAW run (liveHeld); 0 none
std::atomic<bool> restoring{false};   // a RAW run or its live view restore (readySoon, liveBack): cleared after the restore
// getStream() -> the camera task: one live view request at a time; its phone id is written before the request is.
std::atomic<httpd_req_t *> offered{nullptr};
char offeredId[prime::kIdLen + 1] = "";
uint32_t fpsMs   = 0;
uint8_t fpsCount = 0;
bool inSession   = false;  // an imaging session holds the sensor (hw/Session): the live view refuses
std::atomic<bool> stackWait{false};  // runSession waits for the session's stack: no live view, settings or grabs yet
void notify()
{
    if (task)
        xTaskNotifyGive(task);
}

CamState state()
{
    portENTER_CRITICAL(&lock);
    const CamState s = shared.state;
    portEXIT_CRITICAL(&lock);
    return s;
}

void setState(CamState s, const char *error)
{
    portENTER_CRITICAL(&lock);
    shared.state = s;
    shared.error = error;
    portEXIT_CRITICAL(&lock);
}

// The driver's own ceilings (esp32-camera sensors/*.c): OV5640 and OV3660 clamp exposure to the frame length in lines
// (VTS, register 0x380E, changes with the frame size) and gain to 0..64 (the OV5640 stops at x8, so the page gets kSessionGainMax); OV2640 clamps exposure to 0..1200 lines and
// gain to 0..30, as sensor.h states for the rest.
int exposureMaxOf(sensor_t *s)
{
    if (s->id.PID == OV5640_PID || s->id.PID == OV3660_PID)
    {
        const int vts = s->get_reg ? s->get_reg(s, 0x380E, 0xFFFF) : -1;
        return vts > 0 ? vts : kCamExposureMax;
    }
    return 1200;
}

int gainMaxOf(const sensor_t *s)
{
    return s->id.PID == OV5640_PID || s->id.PID == OV3660_PID ? kSessionGainMax : 30;
}

void publishSensor()
{
    sensor_t *s = esp_camera_sensor_get();
    if (s == nullptr)
        return;
    const camera_status_t st = s->status;
    const int exposureMax    = exposureMaxOf(s);
    portENTER_CRITICAL(&lock);
    shared.framesize   = st.framesize;
    shared.quality     = st.quality;
    shared.aec         = st.aec;
    shared.exposure    = st.aec_value;
    shared.exposureMax = exposureMax;
    shared.agc         = st.agc;
    shared.gain        = st.agc_gain;
    shared.vflip       = st.vflip;
    shared.hmirror     = st.hmirror;
    portEXIT_CRITICAL(&lock);
}

void startCamera()
{
    setState(CamState::Starting, nullptr);
    camera_config_t c{};
    c.pin_pwdn     = cfg::kCamPwdnPin;
    c.pin_reset    = cfg::kCamResetPin;
    c.pin_xclk     = cfg::kCamXclkPin;
    c.pin_sccb_sda = cfg::kCamSiodPin;
    c.pin_sccb_scl = cfg::kCamSiocPin;
    c.pin_d7       = cfg::kCamD7Pin;
    c.pin_d6       = cfg::kCamD6Pin;
    c.pin_d5       = cfg::kCamD5Pin;
    c.pin_d4       = cfg::kCamD4Pin;
    c.pin_d3       = cfg::kCamD3Pin;
    c.pin_d2       = cfg::kCamD2Pin;
    c.pin_d1       = cfg::kCamD1Pin;
    c.pin_d0       = cfg::kCamD0Pin;
    c.pin_vsync    = cfg::kCamVsyncPin;
    c.pin_href     = cfg::kCamHrefPin;
    c.pin_pclk     = cfg::kCamPclkPin;
    c.xclk_freq_hz = static_cast<int>(cfg::kCamXclkHz);
    c.ledc_timer   = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_JPEG;
    // Buffers sized for the largest frame any supported sensor makes (the driver's own width * height / 5 rule at
    // 5MP, about 1 MB each, PSRAM), so the live view's largest size always fits. Without this the driver sizes them from
    // frame_size; starting at 5MP instead would lean on its clamp to the sensor's maximum, which the prebuilt core
    // cannot be checked for (its warning strings are compiled out).
    const int boot     = camFramesizeIndex(cfg::kCamStreamSize);
    c.frame_size       = static_cast<framesize_t>(boot < 0 ? FRAMESIZE_VGA : boot);
    c.jpeg_quality     = cfg::kCamJpegQuality;
    c.fb_count         = 2;
    c.fb_location      = CAMERA_FB_IN_PSRAM;
    // Once both buffers wait unread the driver starts no frame (no DMA into PSRAM) until one comes back: no capture
    // with no viewer (bench m30: an idle LATEST live view cost WiFi 59-557 ms pings after boot). startViewer drops the
    // stale pair; autofocus already drops two (kAfDropFrames).
    c.grab_mode        = CAMERA_GRAB_WHEN_EMPTY;
    c.jpeg_buffer_size = static_cast<size_t>(kCamFramesize[FRAMESIZE_5MP].width) * kCamFramesize[FRAMESIZE_5MP].height / 5;
    // Its 16 KB DMA buffer is the RAW DMA reserve's block, until its deinit: the camera on costs no DMA-capable RAM.
    mem::reserveCamera();
    const esp_err_t e  = esp_camera_init(&c);  // releases everything itself when it fails (never the reserve's block)
    if (e != ESP_OK)
    {
        mem::reserveCameraBack();
        blog::printf("cam: init: %s\n", esp_err_to_name(e));
        setState(CamState::Failed, esp_err_to_name(e));
        return;
    }
    sensor_t *s                      = esp_camera_sensor_get();
    const camera_sensor_info_t *info = s ? esp_camera_sensor_get_info(&s->id) : nullptr;
    if (info == nullptr || !info->support_jpeg)
    {
        esp_camera_deinit();
        mem::reserveCameraBack();
        blog::printf("cam: init: sensor without JPEG\n");
        setState(CamState::Failed, "nojpeg");
        return;
    }
    const int max = info->max_size;
    if (s->status.framesize > static_cast<framesize_t>(max))  // a boot size over a small sensor's maximum
        s->set_framesize(s, static_cast<framesize_t>(max));
    portENTER_CRITICAL(&lock);
    shared.sensor       = info->name;
    shared.maxFramesize = max;
    shared.gainMax      = gainMaxOf(s);
    portEXIT_CRITICAL(&lock);
    publishSensor();
    setState(CamState::Ready, nullptr);
    blog::printf("cam: %s ready, max %s, PSRAM free %u\n", info->name, kCamFramesize[max].name,
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    tlsmem::log("cam ready");  // after the driver's DMA buffers: what is left for HTTPS
}

void applySettings()
{
    portENTER_CRITICAL(&lock);
    const CamSettings p = pending;
    pending             = CamSettings{};
    portEXIT_CRITICAL(&lock);
    sensor_t *s = esp_camera_sensor_get();
    if (s == nullptr)
        return;
    const bool any = p.hasFramesize || p.hasQuality || p.hasAec || p.hasExposure || p.hasAgc || p.hasGain ||
                     p.hasVflip || p.hasHmirror;
    if (!any)
        return;
    // Frame size first: OV5640/OV3660 exposure is clamped to the new size's frame length.
    if (p.hasFramesize && s->set_framesize)
        s->set_framesize(s, static_cast<framesize_t>(p.framesize));
    if (p.hasQuality && s->set_quality)
        s->set_quality(s, p.quality);
    if (p.hasAec && s->set_exposure_ctrl)
        s->set_exposure_ctrl(s, p.aec);
    if (p.hasExposure && s->set_aec_value)
        s->set_aec_value(s, p.exposure);
    if (p.hasAgc && s->set_gain_ctrl)
        s->set_gain_ctrl(s, p.agc);
    if (p.hasGain && s->set_agc_gain)
        s->set_agc_gain(s, p.gain);
    if (p.hasVflip && s->set_vflip)
        s->set_vflip(s, p.vflip);
    if (p.hasHmirror && s->set_hmirror)
        s->set_hmirror(s, p.hmirror);
    publishSensor();
}

// Drops `drop` frames, then copies the next to PSRAM (the caller frees it). nullptr when there is no frame (`frame` false)
// or no PSRAM for it.
uint8_t *copyFrame(uint8_t drop, size_t &len, bool &frame)
{
    camera_fb_t *fb = nullptr;
    for (uint8_t i = 0; i <= drop; ++i)
    {
        if (fb)
            esp_camera_fb_return(fb);
        fb = esp_camera_fb_get();  // the driver's own timeout bounds it
        if (fb == nullptr)
            break;
    }
    frame = fb != nullptr;
    len   = 0;
    if (!fb)
        return nullptr;
    auto *copy = static_cast<uint8_t *>(heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM));
    if (copy)
    {
        std::memcpy(copy, fb->buf, fb->len);
        len = fb->len;
    }
    esp_camera_fb_return(fb);
    return copy;
}

// A frame for autofocus: drop the ones that may have begun before the request (the focus motor was moving), copy the
// next to PSRAM and hand it over, or nullptr when there is none.
void serveGrab()
{
    size_t len    = 0;
    bool frame    = false;
    uint8_t *copy = state() == CamState::Ready ? copyFrame(cfg::kAfDropFrames, len, frame) : nullptr;
    portENTER_CRITICAL(&lock);
    const bool wanted = grab == Grab::Wanted;
    if (wanted)
    {
        grab    = Grab::Ready;
        grabBuf = copy;
        grabLen = len;
    }
    portEXIT_CRITICAL(&lock);
    if (wanted)
        xSemaphoreGive(grabDone);
    else
        heap_caps_free(copy);  // the caller timed out
}

// ---- Live view: the frames of GET /stream, sent from this task on its HTTPS session (net/Tls) ----

void setViewer(bool on, uint8_t fps)
{
    portENTER_CRITICAL(&lock);
    shared.viewer = on;
    shared.fps    = fps;
    portEXIT_CRITICAL(&lock);
}

void dropViewer()
{
    tls::end(httpd_req_to_sockfd(viewer));  // the server reads the end and closes the session
    http::asyncDone(viewer);
    viewer   = nullptr;
    fpsCount = 0;
    setViewer(false, 0);
}

void startViewer(httpd_req_t *req)
{
    static const char kHead[] = "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace;boundary=oacframe\r\n"
                                "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    viewer   = req;
    fpsMs    = millis();
    fpsCount = 0;
    if (!tls::sendBy(httpd_req_to_sockfd(req), kHead, sizeof(kHead) - 1, millis() + cfg::kCamFrameMs))
        return dropViewer();
    while (esp_camera_available_frames())  // frames left from before this viewer (GRAB_WHEN_EMPTY): maybe minutes old
        if (camera_fb_t *fb = esp_camera_fb_get())
            esp_camera_fb_return(fb);
    setViewer(true, 0);
}

// Takes the live view request getStream() left: the viewer, or 503 while a viewer streams or the camera is not ready.
void serviceOffer()
{
    httpd_req_t *req = offered;
    if (!req)
        return;
    char id[prime::kIdLen + 1];
    std::memcpy(id, offeredId, sizeof(id));
    offered = nullptr;
    if (!viewer && state() == CamState::Ready && !inSession && prime::control(id))  // it may have lost control meanwhile
    {
        std::memcpy(viewerId, id, sizeof(viewerId));
        return startViewer(req);
    }
    if (inSession)
        liveWantMs = millis() | 1;  // the finder's automatic guide loop steps aside (hw/Guide)
    http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"busy\"}");
    http::asyncDone(req);
}

void streamFrame(uint32_t now)
{
    const int fd = httpd_req_to_sockfd(viewer);
    if (tls::gone(fd))
    {
        dropViewer();
        return;
    }
    // The picture stands still during a download, Iris's own or one from the card: the WiFi send buffers of two streams
    // leave 8 to 19 KB of internal RAM.
    if (outbound::held || files::busy())
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg::kCamIdlePollMs));
        return;
    }
    camera_fb_t *fb = esp_camera_fb_get();  // about one frame time
    if (fb == nullptr)
        return;
    char head[96];
    const int n = std::snprintf(head, sizeof(head), "--oacframe\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                                static_cast<unsigned>(fb->len));
    const uint32_t deadline = millis() + cfg::kCamFrameMs;  // one deadline for the whole frame
    const bool ok = tls::sendBy(fd, head, static_cast<size_t>(n), deadline) &&
                    tls::sendBy(fd, fb->buf, fb->len, deadline) && tls::sendBy(fd, "\r\n", 2, deadline);
    esp_camera_fb_return(fb);
    if (!ok)
    {
        dropViewer();
        return;
    }
    ++fpsCount;
    if (now - fpsMs >= 1000)
    {
        setViewer(true, fpsCount);
        fpsCount = 0;
        fpsMs    = now;
    }
}

// Live view requests while a session waits for a frame: answered (503) instead of left waiting.
void sessionIdle() { serviceOffer(); }

// Why `cam off` must wait: something that needs the sensor runs. nullptr: nothing does.
const char *busyReason()
{
    if (session::busy())
        return "a session runs";
    if (solve::busy())
        return "a plate solve runs";
    if (autofocus::running())
        return "autofocus runs";
    if (darks::running())
        return "dark frames are being made";
    if (guide::running())
        return "guiding runs";
    return nullptr;
}

// `cam off`: the sensor deinitialised, state Failed "off" until `cam on` or POST {"init":true} (nothing else re-inits it).
// Asked again here, in the camera task, because a run may have started since the console asked.
void stopCamera()
{
    if (const char *why = busyReason())
    {
        blog::printf("cam: off refused: %s\n", why);
        return;
    }
    if (state() != CamState::Ready)
    {
        blog::printf("cam: off: the camera is not running (already off or failed)\n");
        return;
    }
    const esp_err_t e = esp_camera_deinit();
    if (e != ESP_OK)
    {
        blog::printf("cam: off failed: deinit %s\n", esp_err_to_name(e));  // still initialised: the state stays Ready
        return;
    }
    mem::reserveCameraBack();  // its block, if the live view had the reserve's
    if (viewer)
        dropViewer();
    setState(CamState::Failed, "off");
    blog::printf("cam: off by console\n");
}

// The live view setup back with the user's settings after a RAW run (session or solve exposure); a failed init is
// tried once more (left Failed, every camera job is refused until POST init: bench t10's nocam).
void restoreLiveView(const CamStatus &was)
{
    startCamera();
    if (state() != CamState::Ready)
    {
        mem::recover("live view");
        startCamera();
    }
    restoring = false;
    inSession = false;
    CamSettings c{};
    c.hasFramesize = true;
    c.framesize    = was.framesize;
    c.hasQuality   = true;
    c.quality      = was.quality;
    c.hasAec       = true;
    c.aec          = was.aec;
    c.hasExposure  = true;
    c.exposure     = was.exposure;
    c.hasAgc       = true;
    c.agc          = was.agc;
    c.hasGain      = true;
    c.gain         = was.gain;
    c.hasVflip     = true;
    c.vflip        = was.vflip;
    c.hasHmirror   = true;
    c.hmirror      = was.hmirror;
    portENTER_CRITICAL(&lock);
    camMerge(c, pending);  // a setting POSTed meanwhile wins over the one before
    pending = c;           // applied below in the same pass
    portEXIT_CRITICAL(&lock);
}

// An imaging session: the live view stops, hw/Session runs the exposures with the sensor in RAW, then the live view
// setup comes back with the user's settings.
void runSession(const session::Job &job)
{
    portENTER_CRITICAL(&lock);
    const CamStatus was = shared;
    portEXIT_CRITICAL(&lock);
    restoring = true;  // the state stays a stale Ready until the restore
    if (viewer)
        dropViewer();
    inSession = true;
    session::capture(job, sessionIdle);
    // Its stack holds megabytes of PSRAM the live view's init needs (~2 MB; bench t10: beside a 20-frame stack the init
    // failed and stayed failed, every session "nocam"): the live view comes back once the stack ends.
    stackWait = true;
    while (session::stacking())
    {
        sessionIdle();
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    restoreLiveView(was);
    stackWait = false;  // after the restore's settings merge: a later POST's settings win
    mem::log("live view back after the session");
}

// A plate solver exposure (hw/Solve): one RAW frame's stars (or Measure sky's binned frame, session::skyShot), then the
// live view as before, on every path.
void runSolveExposure(const solve::Exposure &e)
{
    portENTER_CRITICAL(&lock);
    const CamStatus was = shared;
    portEXIT_CRITICAL(&lock);
    restoring = true;
    if (viewer)
        dropViewer();
    inSession = true;
    Star stars[kSolveMaxImg];
    const char *error = nullptr;
    double sat        = 0;
    float *lum  = nullptr;  // Measure sky's frame (m27): handed to the solve task, which frees it
    const int n = e.sky ? session::skyShot(e.exp, e.gain, lum, stars, kSolveMaxImg, sessionIdle, solve::stopRequested, &error)
                        : session::snapStars(e.exp, e.gain, stars, kSolveMaxImg, sessionIdle, solve::stopRequested, &error,
                                             &sat);
    restoreLiveView(was);
    mem::log("live view back after the solve exposure");
    solve::exposureDone(e.seq, stars, n, error, sat, lum);
}

// With no viewer the sensor stays powered and clocked but nothing is captured (GRAB_WHEN_EMPTY: both buffers full);
// a slow viewer delays settings and autofocus frames by up to kCamFrameMs once, then it is dropped.
void run(void *)
{
    startCamera();  // the boot try and its retries; after that only on POST {"init":true}
    for (int i = 1; i <= kBootRetries && state() != CamState::Ready; ++i)
    {
        blog::printf("cam: boot init failed, retry %d of %d in %u ms\n", i, kBootRetries,
                     static_cast<unsigned>(kBootRetryMs));
        vTaskDelay(pdMS_TO_TICKS(kBootRetryMs));
        portENTER_CRITICAL(&lock);
        const bool off = offReq;  // `cam off` meanwhile: no more tries, the camera stays off
        offReq         = false;
        portEXIT_CRITICAL(&lock);
        if (off)
        {
            setState(CamState::Failed, "off");
            blog::printf("cam: off by console (boot retries stopped)\n");
            break;
        }
        startCamera();
    }
    for (;;)
    {
        portENTER_CRITICAL(&lock);
        const bool off     = offReq;
        offReq             = false;
        const bool init    = pending.init;
        pending.init       = false;
        const bool doGrab  = grab == Grab::Wanted;
        portEXIT_CRITICAL(&lock);
        if (off)
            stopCamera();
        if (init && state() != CamState::Ready)
            startCamera();
        session::Job job;
        if (state() != CamState::Ready)
            session::refuseQueued("nocam");  // queued by start() just before the camera went away: it can never run
        else if (session::take(job))
            runSession(job);
        solve::Exposure se;
        if (state() == CamState::Ready && solve::takeExposure(se))
            runSolveExposure(se);
        if (state() == CamState::Ready)
            applySettings();
        if (doGrab)
            serveGrab();  // nullptr to the caller while not ready
        if (recheck.exchange(false) && viewer && !prime::control(viewerId))
        {
            blog::printf("cam: live view closed, its phone lost control\n");
            dropViewer();  // the camera and the one viewer socket go to the new controlling phone
        }
        serviceOffer();
        if (viewer)
            streamFrame(millis());
        else
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(cfg::kCamIdlePollMs));  // requests wake it
    }
}
}  // namespace

const char *statusBody(char *out, size_t cap)
{
    portENTER_CRITICAL(&lock);
    CamStatus s = shared;
    portEXIT_CRITICAL(&lock);
    const camtemp::Reading t = camtemp::read();
    s.ntcOn   = t.on;
    s.ntc     = t.ntc;
    s.ntcHave = t.have;
    s.ntcC    = t.celsius;
    return camStatusJson(s, out, cap) ? "200 OK" : nullptr;
}

// GET /stream?id=<phone id>. The httpd task only checks it and leaves it for the camera task, which answers it.
esp_err_t getStream(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    // The viewer claims the camera and holds the one viewer place: control only (design P4), named by ?id= (an <img>
    // sends no header of ours).
    char query[96] = "", v[prime::kIdLen + 2] = "", id[prime::kIdLen + 1];
    httpd_req_get_url_query_str(req, query, sizeof(query));
    httpd_query_key_value(query, "id", v, sizeof(v));
    prime::idFrom(v, id);
    if (!prime::control(id))
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"notprime\"}");
    httpd_req_t *async = nullptr;
    if (!task || offered || httpd_req_async_handler_begin(req, &async) != ESP_OK)
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"busy\"}");
    std::memcpy(offeredId, id, sizeof(offeredId));
    offered = async;
    notify();
    return ESP_OK;
}

esp_err_t getCam(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[896];  // 768 + the "ntc" object
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

esp_err_t postCam(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    const camtemp::Cfg t = camtemp::cfg();
    portENTER_CRITICAL(&lock);
    const CamLimits lim{shared.state == CamState::Ready, shared.maxFramesize, shared.gainMax, t.on, t.ntc};
    portEXIT_CRITICAL(&lock);
    CamSettings c{};
    switch (camPostVerdict(body, static_cast<size_t>(got), lim, c))
    {
    case CamPostVerdict::BadRequest:
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    case CamPostVerdict::NoCamera:
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
    case CamPostVerdict::Apply:
        break;
    }
    if (c.hasNtc && !camTouchesCamera(c))  // the NTC setting alone touches no camera state: never busy, never a claim
    {
        camtemp::set(c.ntcOn, c.ntc);
        return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
    }
    if (session::active() || stackWait)
    {
        // The finder's automatic guide loop: it yields as to a live view request (the settings would be lost under the
        // RAW run's restore); "guiding" tells the page to retry once its stream is up.
        if (guide::autoLoop())
        {
            liveWantMs = millis() | 1;
            return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"guiding\"}");
        }
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"session\"}");
    }
    if (c.hasNtc)
        camtemp::set(c.ntcOn, c.ntc);  // live at once; its NVS write runs in a task of its own
    portENTER_CRITICAL(&lock);
    camMerge(pending, c);  // the camera task applies it between frames
    portEXIT_CRITICAL(&lock);
    notify();
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

uint8_t *grabJpeg(size_t &len, uint32_t timeoutMs)
{
    len = 0;
    if (grabDone == nullptr || state() != CamState::Ready || session::active() || stackWait)
        return nullptr;
    xSemaphoreTake(grabDone, 0);  // a give left by a request that timed out
    portENTER_CRITICAL(&lock);
    grab = Grab::Wanted;
    portEXIT_CRITICAL(&lock);
    notify();
    xSemaphoreTake(grabDone, pdMS_TO_TICKS(timeoutMs));
    portENTER_CRITICAL(&lock);
    uint8_t *p = grab == Grab::Ready ? grabBuf : nullptr;
    len        = p ? grabLen : 0;
    grab       = Grab::Idle;
    grabBuf    = nullptr;
    portEXIT_CRITICAL(&lock);
    return p;
}

void wake()
{
    notify();
}

const char *requestOff()
{
    if (const char *why = busyReason())
        return why;
    portENTER_CRITICAL(&lock);
    offReq       = true;
    pending.init = false;
    portEXIT_CRITICAL(&lock);
    notify();
    return nullptr;
}

void requestOn()
{
    portENTER_CRITICAL(&lock);
    pending.init = true;  // as POST {"init":true}; a no-op while the camera is ready
    offReq       = false;
    portEXIT_CRITICAL(&lock);
    notify();
}

bool ready()
{
    return state() == CamState::Ready;
}

bool readySoon()
{
    return restoring || ready() || restoring;  // set before its Starting, cleared after its end: no gap between the reads
}

bool liveBack()
{
    return !restoring && ready();
}

void recheckViewer()
{
    recheck = true;
    notify();
}

bool liveHeld()
{
    portENTER_CRITICAL(&lock);
    const bool viewer = shared.viewer;
    portEXIT_CRITICAL(&lock);
    const uint32_t w = liveWantMs;
    return viewer || (w && millis() - w < cfg::kCamLiveClaimMs);
}

bool begin()
{
    grabDone = xSemaphoreCreateBinary();
    if (grabDone == nullptr)
        return false;
    return xTaskCreatePinnedToCore(run, "cam", kStack, nullptr, kPrio, &task, kCore) == pdPASS;
}
}  // namespace iris::cam
