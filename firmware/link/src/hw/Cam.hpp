#pragma once

#include <esp_http_server.h>

// Camera (esp32-camera from the Arduino core, Apache-2.0; pins and tunables in BridgeConfig.hpp). One task owns the
// sensor: init (at boot, then only on request), settings, frame grabs and the MJPEG live view server. The
// HTTP handlers only read its published state and leave requests for it, so a slow viewer or a long frame never holds
// up the main httpd or the loop. With no camera, or a failed init, everything else keeps working (ok:false).
//
// - Live view: GET http://<bridge>:cfg::kCamStreamPort/stream -> multipart/x-mixed-replace MJPEG (boundary oaeframe),
//   own raw-socket server. One viewer; another connection gets 503, as does any while the camera is not ready. 403 for
//   a Host that does not name the bridge on that port, 404 for another path, 400 for another method.
// - GET /api/cam -> core/CamApi.hpp camStatusJson.
// - POST /api/cam, a flat JSON object: {"framesize":"SVGA","quality":10,"aec":false,"exposure":800,"agc":false,
//   "gain":8,"vflip":true,"hmirror":false} (any subset) or {"init":true} (retry a failed init; no-op when ready).
//   202 {"ok":true}: applied by the camera task within about a frame, read back with GET. 400 invalid, 403 origin,
//   503 {"error":"nocam"} for a setting while the camera is not ready, 409 {"error":"session"} while a session job holds
//   the camera, 409 {"error":"guiding"} while it is the finder's automatic guide loop: that request claims the camera
//   for live view (liveHeld), so the page retries once its stream is up.
// No capture route: a single shot is an imaging session of one frame (hw/Session, POST /api/cam/session count 1).
namespace bridge::cam
{
bool begin();  // setup(): starts the camera task (it inits the camera itself); false when the task could not start
esp_err_t getCam(httpd_req_t *req);         // GET /api/cam (registered by http::begin())
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/cam's body, its status line (nullptr: none)
esp_err_t postCam(httpd_req_t *req);        // POST /api/cam

// For autofocus only (one caller, its own task; blocks up to timeoutMs: never from the loop or the httpd task). A copy
// of a live view frame (JPEG, the current frame size and settings) the camera task took after dropping
// cfg::kAfDropFrames, so it began after the call; in PSRAM, the caller frees it with heap_caps_free. nullptr when the
// camera is not ready, no frame came or PSRAM ran out.
uint8_t *grabJpeg(size_t &len, uint32_t timeoutMs);
bool ready();  // the camera is initialised (any task)
// Any task: ready(), or the live view coming back after a RAW run (a session, the Frame or guide loop, a solve
// exposure). For starts that only queue a job for the camera task: it takes the job once the live view is back, or
// refuses it "nocam" when that init failed. The Frame loop reports "off" before the re-init (bench m30: a session or
// dark run started right after the page's stopLoop got "nocam").
bool readySoon();
bool liveBack();  // any task: ready() and no RAW run or restore under way (ready() is a stale Ready meanwhile)
// Any task: live view holds the camera (a viewer streams) or asked for it within cfg::kCamLiveClaimMs while a RAW run
// held it (refused 503): the finder's automatic guide loop steps aside for it (hw/Guide), so the page's next try gets in.
bool liveHeld();
// Any task: control moved (net/Prime handover or claim): the camera task closes a live view whose phone lost control.
void recheckViewer();
void wake();   // any task: the camera task looks at its requests now (a queued session)
// The USB console's `cam off` / `cam on` (network diagnosis; any task). Off: the camera task deinitialises the sensor
// (state "failed", error "off") and nothing starts it again but requestOn() or POST /api/cam {"init":true}. Returns
// nullptr when asked, else why not (a session, solve, autofocus, dark frames or guiding runs; fixed text).
const char *requestOff();
void requestOn();  // the same as POST {"init":true}
// An outbound HTTPS session (hw/Mem reserveLend, any task but the camera task) needs the RAW DMA reserve's block the live
// view holds in place: the camera task ends a viewer's stream (the page's next try gets 503 until the restore, as during
// a RAW run), deinitialises the live view and hands the block back, keeps it down while any session has the block out
// and a few seconds more, takes the block back and only then inits the live view (none back within
// kMemReserveRetakeWaitMs: Failed "reserve" until the loop's retry takes it). Not while autofocus runs (its sweep's
// frames are the live view's). Waits up to waitMs; true when the live view is down.
bool tlsPause(uint32_t waitMs);
}  // namespace bridge::cam
