#include "net/Log.hpp"
#include "hw/Cam.hpp"

#include <Arduino.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <lwip/sockets.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "BridgeConfig.hpp"
#include "core/CamApi.hpp"
#include "core/Solve.hpp"
#include "hw/Autofocus.hpp"
#include "hw/Darks.hpp"
#include "hw/Guide.hpp"
#include "hw/Mem.hpp"
#include "hw/Sd.hpp"
#include "hw/Session.hpp"
#include "hw/Solve.hpp"
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/TlsMem.hpp"

namespace bridge::cam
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
constexpr size_t kReqCap    = 1024;  // live view request head; longer is refused (400)

// Shared with the httpd task.
portMUX_TYPE lock  = portMUX_INITIALIZER_UNLOCKED;
CamStatus shared{};  // state Starting until the boot init ends; capture/file are filled per GET from hw/Sd
CamSettings pending{};
bool offReq        = false;  // `cam off` (net/Console): the camera task deinitialises the sensor and stays stopped
bool captureQueued = false;  // a capture is reserved on the card and waits for its frame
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
int listenFd = -1;
int viewerFd = -1;
std::atomic<uint32_t> liveWantMs{0};  // a live view request refused during a RAW run (liveHeld); 0 none
struct Incoming
{
    int fd         = -1;  // a connection whose request head is being read (one at a time, others wait in the backlog)
    uint32_t since = 0;
    size_t len     = 0;
    char buf[kReqCap];
} incoming;
uint32_t fpsMs   = 0;
uint8_t fpsCount = 0;
bool inSession   = false;  // an imaging session holds the sensor (hw/Session): the live view refuses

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
// (VTS, register 0x380E, changes with the frame size) and gain to 0..64; OV2640 clamps exposure to 0..1200 lines and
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
    return s->id.PID == OV5640_PID || s->id.PID == OV3660_PID ? 64 : 30;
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
    // 5MP, about 1 MB each, PSRAM), so a full-resolution capture always fits. Without this the driver sizes them from
    // frame_size; starting at 5MP instead would lean on its clamp to the sensor's maximum, which the prebuilt core
    // cannot be checked for (its warning strings are compiled out).
    const int boot     = camFramesizeIndex(cfg::kCamStreamSize);
    c.frame_size       = static_cast<framesize_t>(boot < 0 ? FRAMESIZE_VGA : boot);
    c.jpeg_quality     = cfg::kCamJpegQuality;
    c.fb_count         = 2;
    c.fb_location      = CAMERA_FB_IN_PSRAM;
    c.grab_mode        = CAMERA_GRAB_LATEST;
    c.jpeg_buffer_size = static_cast<size_t>(kCamFramesize[FRAMESIZE_5MP].width) * kCamFramesize[FRAMESIZE_5MP].height / 5;
    // Its 16 KB DMA buffer from the RAW DMA reserve only when no block of its own is free (an aged heap after a session,
    // whose card buffer the stack still holds): a live view left Failed refuses every camera job until POST init.
    const bool lent    = mem::reserveIfShort(kMemLiveDmaNeed, DmaReserve::Live);
    const esp_err_t e  = esp_camera_init(&c);  // releases everything itself when it fails
    if (lent)
        mem::reserveBack(DmaReserve::Live);  // best effort: FAILED when the live view sits in the hole
    if (e != ESP_OK)
    {
        blog::printf("cam: init: %s\n", esp_err_to_name(e));
        setState(CamState::Failed, esp_err_to_name(e));
        return;
    }
    sensor_t *s                      = esp_camera_sensor_get();
    const camera_sensor_info_t *info = s ? esp_camera_sensor_get_info(&s->id) : nullptr;
    if (info == nullptr || !info->support_jpeg)
    {
        esp_camera_deinit();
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
    blog::printf("cam: %s ready, max %s, live view on :%u/stream, PSRAM free %u\n", info->name,
                  kCamFramesize[max].name, static_cast<unsigned>(cfg::kCamStreamPort),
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

// One full-resolution frame for the reserved file: switch to the largest size, drop the frames still in flight at the
// old size, copy the next one to PSRAM for the SD task (coarser quality while none fits the JPEG buffer), switch back.
// Every failure ends the reservation. Bench (self-test): the saved frame is full size (OV5640 2560x1920).
// ponytail: kCamCaptureDrop (3) is not measured; fb->width comes from the sensor status, not the frame, so nothing here
// proves the saved frame is full size (bench: check the file's pixel size). After the switch back the viewer may get
// one full-size frame. Upgrade path: drop by the JPEG's own SOF size.
void capture()
{
    sensor_t *s = esp_camera_sensor_get();
    portENTER_CRITICAL(&lock);
    const int max = shared.maxFramesize;
    portEXIT_CRITICAL(&lock);
    const framesize_t was = s->status.framesize;
    const int quality     = s->status.quality;
    const bool switched   = was != static_cast<framesize_t>(max);
    if (switched)
        s->set_framesize(s, static_cast<framesize_t>(max));
    size_t len     = 0;
    bool frame     = false;
    uint8_t *copy  = nullptr;
    int q          = kCamQualityMin;
    // Captures start at the finest quality (rule: photos at the sensor's best). No frame at all = it overflowed the
    // JPEG buffer (or the sensor hiccuped): coarser, up to kCamCaptureTries.
    for (int attempt = 0; !frame && (q = camCaptureQuality(kCamQualityMin, attempt)) >= 0; ++attempt)
    {
        s->set_quality(s, q);
        copy = copyFrame(cfg::kCamCaptureDrop, len, frame);
    }
    if (s->status.quality != quality)
        s->set_quality(s, quality);
    if (switched)
        s->set_framesize(s, was);
    if (copy)
    {
        if (q != kCamQualityMin)
            blog::printf("cam: capture at quality %d (finer did not fit the frame buffer)\n", q);
        // shots.txt: the live view's exposure and gain the frame was taken with ("auto" while the sensor sets them).
        char exposure[16], gain[16];
        std::snprintf(exposure, sizeof(exposure), s->status.aec ? "auto" : "%u", static_cast<unsigned>(s->status.aec_value));
        std::snprintf(gain, sizeof(gain), s->status.agc ? "auto" : "%u", static_cast<unsigned>(s->status.agc_gain));
        sd::submitCapture(copy, len, exposure, gain);  // the SD task writes and frees it
    }
    else
    {
        blog::printf("cam: capture failed: %s\n", frame ? "no PSRAM" : "no frame");
        sd::abortCapture();
    }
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

// ---- Live view server (raw sockets, like net/Tcp4030) ----

bool openListener()
{
    listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenFd < 0)
        return false;
    int one = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(cfg::kCamStreamPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 || listen(listenFd, 1) != 0 ||
        fcntl(listenFd, F_SETFL, fcntl(listenFd, F_GETFL, 0) | O_NONBLOCK) != 0)
    {
        ::close(listenFd);
        listenFd = -1;
        return false;
    }
    return true;
}

// Sends all of p by `deadline` (millis()). Each send may block only for the time left (SO_SNDTIMEO set per call), so a
// slow viewer costs the camera task at most cfg::kCamFrameMs per frame, however it trickles.
bool sendAll(int fd, const void *p, size_t n, uint32_t deadline)
{
    const char *c = static_cast<const char *>(p);
    while (n > 0)
    {
        const int32_t left = static_cast<int32_t>(deadline - millis());
        if (left <= 0)
            return false;
        timeval tv{};
        tv.tv_sec  = left / 1000;
        tv.tv_usec = (left % 1000) * 1000;
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        const int r = send(fd, c, n, 0);
        if (r <= 0)
            return false;
        c += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}

// A short status reply, then close. Everything the peer sent has been read, so the close sends FIN, not RST.
void refuse(int fd, const char *status)
{
    char head[192];
    const int n = std::snprintf(head, sizeof(head),
                                "HTTP/1.1 %s\r\nContent-Type: text/plain\r\nContent-Length: %u\r\n"
                                "Cache-Control: no-store\r\nConnection: close\r\n\r\n%s",
                                status, static_cast<unsigned>(std::strlen(status)), status);
    if (n > 0)
        send(fd, head, static_cast<size_t>(n), MSG_DONTWAIT);
    ::close(fd);
}

void setViewer(bool on, uint8_t fps)
{
    portENTER_CRITICAL(&lock);
    shared.viewer = on;
    shared.fps    = fps;
    portEXIT_CRITICAL(&lock);
}

void dropViewer()
{
    ::close(viewerFd);
    viewerFd = -1;
    fpsCount = 0;
    setViewer(false, 0);
}

void startViewer(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
    int v = 1;
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &v, sizeof(v));
    v = cfg::kKeepIdleS;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &v, sizeof(v));
    v = cfg::kKeepIntervalS;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &v, sizeof(v));
    v = cfg::kKeepCount;
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &v, sizeof(v));
    static const char kHead[] = "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace;boundary=oaeframe\r\n"
                                "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    if (!sendAll(fd, kHead, sizeof(kHead) - 1, millis() + cfg::kCamFrameMs))
    {
        ::close(fd);
        return;
    }
    viewerFd = fd;
    fpsMs    = millis();
    fpsCount = 0;
    setViewer(true, 0);
}

// Takes one new connection at a time, reads its request head (non-blocking, between frames) and answers it: the viewer,
// or a refusal (503 while a viewer streams or the camera is not ready).
void serviceIncoming(uint32_t now)
{
    if (incoming.fd < 0)
    {
        const int fd = accept(listenFd, nullptr, nullptr);
        if (fd < 0)
            return;
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        incoming.fd    = fd;
        incoming.since = now;
        incoming.len   = 0;
    }
    while (incoming.len < sizeof(incoming.buf))
    {
        const int r = recv(incoming.fd, incoming.buf + incoming.len, sizeof(incoming.buf) - incoming.len, MSG_DONTWAIT);
        if (r > 0)
        {
            incoming.len += static_cast<size_t>(r);
            continue;
        }
        if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
        {
            ::close(incoming.fd);  // gone before its request ended
            incoming.fd = -1;
            return;
        }
        break;
    }
    const netview::View v = netview::read();
    StreamRequest verdict = streamRequestVerdict(incoming.buf, incoming.len, v.staIp, v.apIp, cfg::kCamStreamPort);
    if (verdict == StreamRequest::Incomplete)
    {
        if (incoming.len < sizeof(incoming.buf) && now - incoming.since < cfg::kCamRequestMs)
            return;
        verdict = StreamRequest::BadRequest;  // too long or too slow
    }
    const int fd = incoming.fd;
    incoming.fd  = -1;
    if (verdict == StreamRequest::Ok && viewerFd < 0 && state() == CamState::Ready && !inSession)
        startViewer(fd);
    else
    {
        if (verdict == StreamRequest::Ok && inSession)
            liveWantMs = millis() | 1;  // the finder's automatic guide loop steps aside (hw/Guide)
        refuse(fd, verdict == StreamRequest::Ok          ? "503 Service Unavailable"
                   : verdict == StreamRequest::Forbidden ? "403 Forbidden"
                   : verdict == StreamRequest::NotFound  ? "404 Not Found"
                                                         : "400 Bad Request");
    }
}

void streamFrame(uint32_t now)
{
    char tmp[64];
    const int r = recv(viewerFd, tmp, sizeof(tmp), MSG_DONTWAIT);  // a viewer that closed shows here
    if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK))
    {
        dropViewer();
        return;
    }
    camera_fb_t *fb = esp_camera_fb_get();  // about one frame time
    if (fb == nullptr)
        return;
    char head[96];
    const int n = std::snprintf(head, sizeof(head), "--oaeframe\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                                static_cast<unsigned>(fb->len));
    const uint32_t deadline = millis() + cfg::kCamFrameMs;  // one deadline for the whole frame
    const bool ok = sendAll(viewerFd, head, static_cast<size_t>(n), deadline) &&
                    sendAll(viewerFd, fb->buf, fb->len, deadline) && sendAll(viewerFd, "\r\n", 2, deadline);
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

// Live view connections while a session waits for a frame: answered (503) instead of left in the backlog.
void sessionIdle()
{
    if (listenFd >= 0)
        serviceIncoming(millis());
}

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
    if (sd::captureActive())
        return "a capture runs";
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
    if (viewerFd >= 0)
        dropViewer();
    setState(CamState::Failed, "off");
    blog::printf("cam: off by console\n");
}

// The live view setup back with the user's settings after a RAW run (session or solve exposure).
void restoreLiveView(const CamStatus &was)
{
    startCamera();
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
    camMerge(pending, c);  // applied below in the same pass
    portEXIT_CRITICAL(&lock);
}

// An imaging session: the live view stops, hw/Session runs the exposures with the sensor in RAW, then the live view
// setup comes back with the user's settings.
void runSession(const session::Job &job)
{
    portENTER_CRITICAL(&lock);
    const CamStatus was = shared;
    portEXIT_CRITICAL(&lock);
    if (viewerFd >= 0)
        dropViewer();
    inSession = true;
    session::capture(job, sessionIdle);
    restoreLiveView(was);
    mem::log("live view back after the session");
}

// A plate solver exposure (hw/Solve): one RAW frame's stars, then the live view as before, on every path.
void runSolveExposure(const solve::Exposure &e)
{
    portENTER_CRITICAL(&lock);
    const CamStatus was = shared;
    portEXIT_CRITICAL(&lock);
    if (viewerFd >= 0)
        dropViewer();
    inSession = true;
    Star stars[kSolveMaxImg];
    const char *error = nullptr;
    double sat        = 0;
    const int n = session::snapStars(e.exp, e.gain, stars, kSolveMaxImg, sessionIdle, solve::stopRequested, &error, &sat);
    restoreLiveView(was);
    mem::log("live view back after the solve exposure");
    solve::exposureDone(e.seq, stars, n, error, sat);
}

// ponytail: the sensor free-runs into its buffers with no viewer too (the driver has no pause short of deinit); a slow
// viewer delays settings, captures and autofocus frames by up to kCamFrameMs once, then it is dropped. Upgrade path:
// esp_camera_deinit after a while without a viewer if the heat or current shows on the bench.
void run(void *)
{
    if (!openListener())
        blog::printf("cam: live view port %u FAILED\n", static_cast<unsigned>(cfg::kCamStreamPort));
    startCamera();  // the boot try; after that only on POST {"init":true}
    for (;;)
    {
        portENTER_CRITICAL(&lock);
        const bool off     = offReq;
        offReq             = false;
        const bool init    = pending.init;
        pending.init       = false;
        const bool doCapture = captureQueued;
        captureQueued      = false;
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
        {
            applySettings();
            if (doCapture)
                capture();
        }
        else if (doCapture)
            sd::abortCapture();  // never: a capture is queued only while ready, which then stays
        if (doGrab)
            serveGrab();  // nullptr to the caller while not ready
        if (listenFd >= 0)
            serviceIncoming(millis());
        if (viewerFd >= 0)
            streamFrame(millis());
        else
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(incoming.fd >= 0 ? 10 : cfg::kCamIdlePollMs));  // requests wake it
    }
}
}  // namespace

const char *statusBody(char *out, size_t cap)
{
    portENTER_CRITICAL(&lock);
    CamStatus s = shared;
    portEXIT_CRITICAL(&lock);
    char file[kShotPathMax];
    s.capture = sd::captureStatus(file, sizeof(file));
    s.file    = file;
    return camStatusJson(s, cfg::kCamStreamPort, out, cap) ? "200 OK" : nullptr;
}

esp_err_t getCam(httpd_req_t *req)
{
    if (!http::requestAllowed(req, false))
        return http::sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"host\"}");
    char body[768];
    return http::sendBody(req, statusBody(body, sizeof(body)), body);
}

esp_err_t postCam(httpd_req_t *req)
{
    char body[kMaxBody];
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    portENTER_CRITICAL(&lock);
    const CamLimits lim{shared.state == CamState::Ready, shared.maxFramesize, shared.gainMax};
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
    if (session::active())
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
    portENTER_CRITICAL(&lock);
    camMerge(pending, c);  // the camera task applies it between frames
    portEXIT_CRITICAL(&lock);
    notify();
    return http::sendJson(req, "202 Accepted", "{\"ok\":true}");
}

esp_err_t postCapture(httpd_req_t *req)
{
    char body[96];  // {} or {"time":"YYYYMMDDTHHMMSSZ","target":"M42"}, anything else is 400 (core/SdApi captureBody)
    const int got = http::readPost(req, body, sizeof(body));
    if (got < 0)
        return ESP_FAIL;
    char time[17], target[nights::kTargetMax + 1];
    if (!captureBody(body, static_cast<size_t>(got), time, sizeof(time), target, sizeof(target)))
        return http::sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"invalid\"}");
    if (state() != CamState::Ready)
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocam\"}");
    // The finder's automatic guide loop yields: hw/Guide pauses it while the capture is active, the camera task takes
    // the shot once the loop has ended.
    if (session::cameraTaken())
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    char file[kShotPathMax];
    switch (sd::reserveCapture(file, sizeof(file), nights::phoneUtc(time), "jpg", target))
    {
    case CaptureVerdict::Busy:
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"busy\"}");
    case CaptureVerdict::Full:
        return http::sendJson(req, "409 Conflict", "{\"ok\":false,\"error\":\"full\"}");
    case CaptureVerdict::NoCard:
        return http::sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"nocard\"}");
    case CaptureVerdict::Start:
        break;
    }
    portENTER_CRITICAL(&lock);
    captureQueued = true;
    portEXIT_CRITICAL(&lock);
    notify();
    char reply[kShotPathMax + 32];
    std::snprintf(reply, sizeof(reply), "{\"ok\":true,\"file\":\"%s\"}", file);
    return http::sendJson(req, "202 Accepted", reply);
}

uint8_t *grabJpeg(size_t &len, uint32_t timeoutMs)
{
    len = 0;
    if (grabDone == nullptr || state() != CamState::Ready || session::active())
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
}  // namespace bridge::cam
