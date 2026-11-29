#pragma once

#include <esp_http_server.h>

// HTTP server (ESP-IDF esp_http_server) on cfg::kHttpPort: static app files from LittleFS (gzip when present),
// GET /api/info, POST /api/wifi, POST /api/update (net/Update.hpp) and the WebSocket /ws (net/Ws.hpp).
namespace bridge::http
{
bool begin(bool fsMounted);  // starts the server task; false when it could not start or a handler did not register
void poll();                 // loop task, every pass: carries out a pending POST /api/wifi (WiFi glue is loop-only)

// Server task, for /api/* handlers: Host names the bridge (anti DNS rebinding) and, for a state change, Origin passes
// originAllowed. A header present but unreadable (too long) is refused. False: answer 403.
bool requestAllowed(httpd_req_t *req, bool stateChange);
}  // namespace bridge::http
