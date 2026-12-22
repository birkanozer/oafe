#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>

#include "core/Prime.hpp"

// HTTPS server (ESP-IDF esp_http_server behind net/FrontDoor, port cfg::kHttpsPort): the phone page from the firmware
// image (gzip table generated from app/ by tools/embed_app.py), the built-in firmware uploader GET /update,
// GET /api/info, GET /api/mount (the mount state from Iris's own polls), GET + POST /api/wifi (saved hotspots, access
// point password), GET + POST /api/update (net/Update.hpp), /api/sd (hw/Sd.hpp), /api/cam (hw/Cam.hpp), /api/focus
// (hw/Focus.hpp), /api/optics (hw/Optics.hpp), /api/guide (hw/Guide.hpp) and the WebSocket /ws (net/Ws.hpp). The camera's
// live view is GET /stream (hw/Cam.hpp).
namespace iris::assets
{
struct Asset;  // generated: app_assets.hpp
}
namespace iris::http
{
bool begin();  // starts the server task; false when it could not start or a handler did not register
void poll();   // loop task, every pass: carries out a pending POST /api/wifi (WiFi glue is loop-only)

// Server task, for /api/* handlers: Host names Iris (anti DNS rebinding) and, for a state change, Origin passes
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
// Then the prime gate: a body from a phone without control is answered 409 {"error":"notprime"} (controlAllowed).
int readPost(httpd_req_t *req, char *buf, size_t cap);
// One controlling phone (net/Prime, plans/m12-prime-phone/design.md): a state change may go when the request has no
// Origin (not a browser page), is open to every phone (/api/prime, /api/stop, the signed /api/update upload), comes
// from a control id (header X-OAC-Id), or is the docked STOP's {"stop":true} on its routes (body: nullptr for none).
// A new state-changing route that skips readPost calls it. Server task.
bool controlAllowed(httpd_req_t *req, const char *body, size_t n);
// The X-OAC-Id header's phone id, "" when there is none or it is not valid. Server task.
void phoneId(httpd_req_t *req, char out[prime::kIdLen + 1]);
// A GET that starts work, takes a resource or renews a lease (design P20): the X-OAC-Id header names a control phone;
// a tool (no Origin) controls with the header X-OAC-Tool: 1, as its POSTs do in controlAllowed (a tool's POST may
// start the Frame loop, its GET ?run= must renew the lease). Server task.
bool controlGet(httpd_req_t *req);
// Loop task: a POST /api/stop came since the last call (the loop submits :Q# as Arbiter::kHttpStop).
bool takeStop();


// For a scope: a send on req's session may stall for `seconds` (the server's own is 1 s, which cuts a body at the first
// stall),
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
    uint32_t old_ = 0;
};

// Any task: hands an async request (httpd_req_async_handler_begin) back to the server. A session whose last send stalled
// half-way is ended first: nothing else could be sent on it.
void asyncDone(httpd_req_t *req);
}  // namespace iris::http
