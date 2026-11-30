#pragma once

#include <esp_http_server.h>

// Bridge updates (docs/architecture.md section 6 "Phone updates"). Runs in the httpd task; GitHub jobs in their own.
// Every image must carry the release signature (core/ImageSig): nothing is selected for boot otherwise.
//
// POST /api/update?target=app&sig=<version>:<128 hex>[&downgrade=1]: the request body is the new bridge firmware
// (.bin; the phone page is inside it), `sig` the release's .sig file (the version is signed with the image). An image
// not newer than this bridge needs downgrade=1 (the page asks the user first). Replies {"ok":true} (then reboots
// about 1 s later, once the mount is quiet) or {"ok":false,"error":"..."}: 400 target, nosig, size, type, signature;
// 403 origin; 409 mount busy, busy, older; 500 partition, write, end; 503 busy (rebooting). Same Origin rule as
// POST /api/wifi.
// POST /api/update with a JSON body (no query): {"check":true} looks up the latest GitHub release, {"github":"latest"}
// or {"github":"vX.Y.Z"} (optionally with "downgrade":true) downloads that release's .sig and image over the joined
// hotspot and installs it. 202 {"ok":true} when started; 400 invalid, 409 offline (no hotspot joined), mount busy
// (install only), busy, 503 busy. The job's own errors (GET "error"): net, notfound, ratelimit, github, nosig,
// older, signature, size, type, write, end, partition.
// GET /api/update: {"phase","current","latest","newer","got","total","internet","quiet","rebooting","error"?}
// (core/UpdateApi.hpp statusJson).
namespace bridge::update
{
esp_err_t handle(httpd_req_t *req);  // POST /api/update
esp_err_t get(httpd_req_t *req);     // GET /api/update
}  // namespace bridge::update
