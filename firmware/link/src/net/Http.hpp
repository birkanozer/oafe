#pragma once

#include <esp_http_server.h>
#include <sys/time.h>

#include <cstddef>
#include <cstdint>

// HTTP server (ESP-IDF esp_http_server) on cfg::kHttpPort: the phone page from the firmware image (gzip table generated
// from app/ by tools/embed_app.py), the built-in firmware uploader GET /update, GET /api/info, GET /api/mount (the
// mount state from the Link's own polls), GET + POST /api/wifi
// (saved hotspots, access point password),
// GET + POST /api/update (net/Update.hpp), /api/sd (hw/Sd.hpp), /api/cam (hw/Cam.hpp), /api/focus (hw/Focus.hpp), /api/optics (hw/Optics.hpp), /api/guide
// (hw/Guide.hpp), /api/planes (net/Planes.hpp) and the
// WebSocket /ws (net/Ws.hpp). The camera's MJPEG live view is not here: it has its own server on cfg::kCamStreamPort
// (hw/Cam.hpp).
namespace bridge::assets
{
struct Asset;  // generated: app_assets.hpp
}
namespace bridge::http
{
bool begin();  // starts the server task; false when it could not start or a handler did not register
void poll();   // loop task, every pass: carries out a pending POST /api/wifi (WiFi glue is loop-only)

// Server task, for /api/* handlers: Host names the bridge (anti DNS rebinding) and, for a state change, Origin passes
// originAllowed. A header present but unreadable (too long) is refused. False: answer 403.
bool requestAllowed(httpd_req_t *req, bool stateChange);
esp_err_t sendJson(httpd_req_t *req, const char *status, const char *body);  // JSON reply, Cache-Control no-store
// sendJson with a module's statusBody() result: status nullptr (the body could not be built) answers 500 internal.
esp_err_t sendBody(httpd_req_t *req, const char *status, const char *body);
// Server task (net/Ws's push work): the GET body of push topic `topic` (core/Push) into out; its length, 0 when there
// is none this round (not built, or the module's state is busy this moment).
size_t pushBody(uint8_t topic, char *out, size_t cap);
// A state-changing POST's small body: requestAllowed (403), size 1..cap (400), then all of it read into buf. -1: refused
// or unreadable, already answered: return ESP_FAIL so the session closes. Else the body length.
int readPost(httpd_req_t *req, char *buf, size_t cap);

// The 200 reply's headers of a bundled page or asset (type, ETag, Cache-Control, gzip); the body is httpd_resp_send's.
void assetHeaders(httpd_req_t *req, const assets::Asset &a);

// For a scope: SO_SNDTIMEO of req's socket is `seconds` (the server's own is 1 s, which cuts a body at the first stall),
// the old value back at the end, on every path. restore() does it early (and once): before a socket close or
// httpd_req_async_handler_complete, so the value never lands on a closed or reused fd.
class SendTimeout
{
public:
    SendTimeout(httpd_req_t *req, uint32_t seconds);
    ~SendTimeout() { restore(); }
    void restore();
    SendTimeout(const SendTimeout &)            = delete;
    SendTimeout &operator=(const SendTimeout &) = delete;

private:
    int fd_;
    timeval old_{};
    bool set_ = false;
};
}  // namespace bridge::http
