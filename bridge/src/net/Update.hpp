#pragma once

#include <esp_http_server.h>

// POST /api/update?target=app|fs: the request body is the new bridge firmware (.bin) or LittleFS image, written with
// Arduino's Update. Same Origin rule as POST /api/wifi. Replies {"ok":true} (then reboots about 1 s later, from a
// timer, so the reply leaves first) or {"ok":false,"error":"..."} with 400/403/500/503. Runs in the httpd task.
namespace bridge::update
{
esp_err_t handle(httpd_req_t *req);
}  // namespace bridge::update
