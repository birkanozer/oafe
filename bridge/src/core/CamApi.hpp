#pragma once

#include <cstddef>
#include <cstdint>

#include "core/SdApi.hpp"

// The pure half of the camera API (hw/Cam.cpp): frame size names, the GET /api/cam body, the POST /api/cam verdict and
// the live view's request check.
namespace bridge
{
// esp32-camera's framesize_t, in its order (hw/Cam.cpp checks the order at compile time). The API names sizes by these
// names, never by index.
constexpr int kCamFramesizes = 25;
struct CamFramesize
{
    const char *name;
    uint16_t width;
    uint16_t height;
};
extern const CamFramesize kCamFramesize[kCamFramesizes];
int camFramesizeIndex(const char *name);  // -1: not a name in the table

constexpr int kCamQualityMin  = 4;      // JPEG quality, lower = better and bigger; under ~4 frames overflow the buffers
constexpr int kCamQualityMax  = 63;
constexpr int kCamExposureMax = 65535;  // accepted; the driver clamps to the sensor's own ceiling (exposureMax)

// A full-resolution capture whose JPEG does not fit the driver's frame buffer (about 1 MB; a bright, detailed scene at
// quality 12 on the OV5640's 5 MP already overflows it, bench self-test) never arrives. The capture then retries at a
// coarser quality: attempt 0 is `quality` (hw/Cam passes the finest, kCamQualityMin: photos at the sensor's best),
// each next one doubles the number (at least +8), capped
// at kCamQualityMax; -1 = give up (kCamCaptureTries attempts in all, or nothing coarser left). Each missed attempt costs
// the driver's 4 s frame timeout.
constexpr int kCamCaptureTries = 4;
int camCaptureQuality(int quality, int attempt);

enum class CamState : uint8_t
{
    Starting,  // esp_camera_init running (boot, or a retry)
    Ready,
    Failed,  // no camera, or its init failed: retried only on POST {"init":true}
};

struct CamStatus
{
    CamState state;
    const char *sensor;  // Ready: "OV5640", "OV2640", ...
    const char *error;   // Failed: a fixed token (esp_err name), no JSON escaping needed
    int framesize;       // index into kCamFramesize
    int maxFramesize;
    int quality;
    bool aec;         // automatic exposure
    int exposure;     // manual exposure (sensor lines) last set; used while aec is false
    int exposureMax;  // the driver's ceiling for exposure at the current frame size
    bool agc;         // automatic gain
    int gain;         // manual gain last set; used while agc is false
    int gainMax;
    bool vflip;
    bool hmirror;
    bool viewer;  // a live view client is connected
    uint8_t fps;  // live view frames sent in the last second
    CaptureState capture;
    const char *file;  // the last capture's path on the card, "" before the first
};

// Ready: {"ok":true,"state":"ready","sensor":"OV5640","framesize":"VGA","width":640,"height":480,"maxFramesize":"5MP",
// "sizes":["96X96",...,"5MP"],"quality":12,"aec":true,"exposure":0,"exposureMax":984,"agc":true,"gain":0,
// "gainMax":64,"vflip":false,"hmirror":false,"streamPort":81,"viewer":false,"fps":0,"capture":"idle","file":""}
// Else: {"ok":false,"state":"starting"|"failed"[,"error":"..."],"streamPort":81,"capture":"idle","file":""}
// False when it does not fit `cap` (with NUL).
bool camStatusJson(const CamStatus &s, uint16_t streamPort, char *out, size_t cap);

// One POST /api/cam body; has* says which keys it carried.
struct CamSettings
{
    bool init;  // retry the camera's init (the only key then)
    bool hasFramesize;
    int framesize;
    bool hasQuality;
    int quality;
    bool hasAec;
    bool aec;
    bool hasExposure;
    int exposure;
    bool hasAgc;
    bool agc;
    bool hasGain;
    int gain;
    bool hasVflip;
    bool vflip;
    bool hasHmirror;
    bool hmirror;
};
void camMerge(CamSettings &into, const CamSettings &from);  // `from`'s keys win

enum class CamPostVerdict
{
    Apply,      // 202: `out` holds the change
    BadRequest,  // 400: not a flat object, no known key, a wrong type or range, or init with other keys
    NoCamera,   // 503: a setting while the camera is not ready (init is always taken)
};

struct CamLimits
{
    bool ready;
    int maxFramesize;  // index into kCamFramesize
    int gainMax;
};

// Keys: "framesize" (name, up to maxFramesize), "quality" (kCamQualityMin..Max), "aec", "agc", "vflip", "hmirror"
// (true/false), "exposure" (0..kCamExposureMax), "gain" (0..gainMax); or {"init":true} alone.
CamPostVerdict camPostVerdict(const char *body, size_t n, const CamLimits &lim, CamSettings &out);

enum class StreamRequest
{
    Incomplete,  // no blank line yet: read more
    Ok,          // GET /stream (query ignored) with an allowed Host
    BadRequest,  // not a GET
    NotFound,    // another path
    Forbidden,   // Host names something else (anti DNS rebinding) or is unreadable
};

// The live view server's check of the request head received so far (req need not be NUL-terminated). `port`: the
// server's port, which the Host header must carry.
StreamRequest streamRequestVerdict(const char *req, size_t n, uint32_t staIp, uint32_t apIp, uint16_t port);
}  // namespace bridge
