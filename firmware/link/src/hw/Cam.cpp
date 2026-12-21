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
#include "net/Http.hpp"
#include "net/NetView.hpp"
#include "net/Prime.hpp"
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
int listenFd = -1;
int viewerFd = -1;
char viewerId[prime::kIdLen + 1] = "";  // the viewer's phone id (?id=): a handover closes a viewer that lost control
std::atomic<bool> recheck{false};       // recheckViewer(): the camera task looks at it next pass
std::atomic<uint32_t> liveWantMs{0};  // a live view request refused during a RAW run (liveHeld); 0 none
std::atomic<bool> restoring{false};   // a RAW run or its live view restore (readySoon, liveBack): cleared after the restore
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
std::atomic<bool> stackWait{false};  // runSession waits for the session's stack: no live view, settings or grabs yet
// tlsPause: 0 none, 1 asked, 2 the live view is down for an HTTPS session, 3 refused (autofocus, not ready)
enum : uint8_t
{
    kTlsNone,
    kTlsAsked,
    kTlsDown,
    kTlsRefused
};
std::atomic<uint8_t> tlsLive{kTlsNone};
// One job opens several sessions in a row (Link lookup, Drive lookup, signature, image; a catalog file each): the live
// view stays down this long after the last one, so it does not come up (and back down) between them.
constexpr uint32_t kTlsLingerMs = 3000;
// The reserve's block was not back after an HTTPS pause: the camera stays Failed "reserve" until the loop's retry takes
// it (then the live view comes back with these settings), never with a 16 KB buffer of its own in the old hole.
bool reserveLost = false;  // camera task only
CamStatus lostWas{};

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
    // Its 16 KB DMA buffer is the RAW DMA reserve's block itself whenever that block is idle (a malloc of its own only
    // when the block is out or lost): kept until its deinit, so the camera on costs no 16 KB of DMA-capable RAM.
    const bool lent    = mem::reserveLive();
    const esp_err_t e  = esp_camera_init(&c);  // releases everything itself when it fails (never the reserve's block)
    if (!lent || e != ESP_OK)
        mem::reserveLiveBack();  // its own DMA buffer is placed (the init window's claim ends), or the init failed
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
        mem::reserveLiveBack();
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
    while (esp_camera_available_frames())  // frames left from before this viewer (GRAB_WHEN_EMPTY): maybe minutes old
        if (camera_fb_t *fb = esp_camera_fb_get())
            esp_camera_fb_return(fb);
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
    char id[prime::kIdLen + 1] = "";
    if (verdict == StreamRequest::Ok)
    {
        // The viewer claims the camera and holds the one viewer socket: control only (design P4), named by ?id=.
        prime::queryId(incoming.buf, incoming.len, id);
        if (!prime::control(id))
            return refuse(fd, "409 Conflict");
    }
    if (verdict == StreamRequest::Ok && viewerFd < 0 && state() == CamState::Ready && !inSession)
    {
        std::memcpy(viewerId, id, sizeof(viewerId));
        startViewer(fd);
    }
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
    reserveLost = false;  // `cam off` sticks: the reserve's take-back no longer brings the live view back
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
    mem::reserveLiveBack();  // its block, if the live view had the reserve's
    if (viewerFd >= 0)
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
    camMerge(c, pending);  // a setting POSTed meanwhile (during an HTTPS pause: not refused) wins over the one before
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
    if (viewerFd >= 0)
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
    if (viewerFd >= 0)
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

// An HTTPS session's lend (tlsPause): the live view down and its block idle for the lend to free, back after the session.
void runTlsPause()
{
    uint8_t asked = kTlsAsked;
    if (state() != CamState::Ready || autofocus::running())
    {
        tlsLive.compare_exchange_strong(asked, kTlsRefused);
        return;
    }
    portENTER_CRITICAL(&lock);
    const CamStatus was = shared;
    portEXIT_CRITICAL(&lock);
    restoring = true;  // a stale Ready meanwhile, as in a RAW run: jobs queue, autofocus waits for liveBack()
    if (viewerFd >= 0)
        dropViewer();
    inSession = true;  // a live view request meanwhile gets 503
    const esp_err_t e = esp_camera_deinit();
    if (e != ESP_OK)  // still initialised, its block in use: the session goes without it
    {
        blog::printf("cam: live view kept for HTTPS: deinit %s\n", esp_err_to_name(e));
        restoring = false;
        inSession = false;
        tlsLive.compare_exchange_strong(asked, kTlsRefused);
        return;
    }
    mem::reserveLiveBack();  // the block is idle: the session's lend frees it
    blog::printf("cam: live view down for an HTTPS session\n");
    tlsLive.compare_exchange_strong(asked, kTlsDown);
    // The lend first (the HTTPS task may be held off a while after tlsPause returned; a linger counted from here could
    // end before it, the live view taking the block in place again and the lend freeing nothing), at most
    // kMemLiveInitWaitMs.
    for (const uint32_t t0 = millis(); !mem::tlsOut() && millis() - t0 < kMemLiveInitWaitMs;)
    {
        sessionIdle();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
    }
    // Down while any session has the block out (a lend during the linger frees it at once: the live view is not in
    // place), then kTlsLingerMs more; and while a re-stack started meanwhile runs (its PSRAM: the init would fail
    // beside it, bench t10), as after a session.
    for (uint32_t quiet = millis(); millis() - quiet < kTlsLingerMs || mem::tlsOut() || session::stacking();)
    {
        if (mem::tlsOut())
            quiet = millis();
        sessionIdle();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
    }
    tlsLive = kTlsNone;
    // The block first, then the live view's init: an init into a lost block's hole would keep it split (bench t02b:
    // every RAW job "lowmem" after the boot update check).
    if (!mem::reserveWaitHeld(kMemReserveRetakeWaitMs))
    {
        restoring   = false;
        inSession   = false;
        reserveLost = true;
        lostWas     = was;
        setState(CamState::Failed, "reserve");
        mem::log("live view off: the RAW DMA reserve is not back after the HTTPS session (the loop tries again; a reboot frees it)");
        return;
    }
    restoreLiveView(was);
    mem::log("live view back after the HTTPS session");
}

// With no viewer the sensor stays powered and clocked but nothing is captured (GRAB_WHEN_EMPTY: both buffers full);
// a slow viewer delays settings and autofocus frames by up to kCamFrameMs once, then it is dropped.
void run(void *)
{
    if (!openListener())
        blog::printf("cam: live view port %u FAILED\n", static_cast<unsigned>(cfg::kCamStreamPort));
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
        if (tlsLive.load() == kTlsAsked)
            runTlsPause();
        if (reserveLost && (state() == CamState::Ready || mem::reserved() > 0))  // the loop's retry took it (or POST init)
        {
            reserveLost = false;
            if (state() != CamState::Ready)
            {
                restoreLiveView(lostWas);
                mem::log("live view back: the RAW DMA reserve was taken again");
            }
        }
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
        if (recheck.exchange(false) && viewerFd >= 0 && !prime::control(viewerId))
        {
            blog::printf("cam: live view closed, its phone lost control\n");
            dropViewer();  // the camera and the one viewer socket go to the new controlling phone
        }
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
    const camtemp::Reading t = camtemp::read();
    s.ntcOn   = t.on;
    s.ntc     = t.ntc;
    s.ntcHave = t.have;
    s.ntcC    = t.celsius;
    return camStatusJson(s, cfg::kCamStreamPort, out, cap) ? "200 OK" : nullptr;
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

bool tlsPause(uint32_t waitMs)
{
    tlsLive = kTlsAsked;
    notify();
    for (uint32_t ms = 0; tlsLive.load() == kTlsAsked && ms < waitMs; ms += 50)
        vTaskDelay(pdMS_TO_TICKS(50));
    uint8_t asked = kTlsAsked;  // not taken up in time (a RAW run): withdrawn, no pause later with no session
    tlsLive.compare_exchange_strong(asked, kTlsNone);
    return tlsLive.load() == kTlsDown;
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
