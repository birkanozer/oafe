#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>

#include "core/UpdateApi.hpp"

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
// (install only), busy, 503 busy. The job's own errors (GET "error"): net, tlsmem (the HTTPS session ran out of
// memory, net/TlsMem), notfound, ratelimit, github, nosig, older, signature, size, type, write, end, partition.
// GET /api/update: {"phase","current","latest","newer","got","total","internet","quiet","rebooting","error"?}
// (core/UpdateApi.hpp statusJson).
// The latest release is the redirect of /releases/latest when it names a vX.Y.Z tag; otherwise (any other tag that
// may appear one day) the newest vX.Y.Z in the releases Atom feed: only vX.Y.Z tags are firmware versions.
// Background check: tick() from the loop starts one on each new hotspot connection and then every
// cfg::kUpdateCheckMs (failed: cfg::kUpdateRetryMs, outbound slot busy: cfg::kUpdateBusyMs); it only sets "latest" and
// "newer", never installs, never changes the page's phase or error. An install (upload or GitHub) is refused (409 busy)
// while a catalog upload or download runs.
namespace bridge::update
{
esp_err_t handle(httpd_req_t *req);  // POST /api/update
esp_err_t get(httpd_req_t *req);     // GET /api/update
void tick(uint32_t nowMs, bool online);  // loop task, every pass: the background release check
bool running();                          // any task: an image upload or a GitHub job runs
bool newerRelease(char *tag, size_t cap);  // any task: the latest known release is newer than this bridge (tag, else "")

// The update channel (core/UpdateApi Channel): read from NVS at begin() (setup), set by POST {"channel":...}, the USB
// console or setChannel (any task; the NVS write is short). The release check and both installs (this bridge and the
// Robin's, hw/RobinUpdate) follow it. A switch forgets the latest release found on the other channel.
void begin();
updapi::Channel channel();
void setChannel(updapi::Channel c);
// The USB console (loop task): a GitHub check, or an install of the channel's latest. nullptr when started, else the
// refusal (custom, offline, mount busy, busy, memory).
const char *consoleStart(bool install, bool down);
// The GET /api/update body (the console prints it).
void statusText(char *out, size_t cap);

// Any HTTPS file (hw/Catalog's Tycho-2 source files from CDS), streamed in the caller's own task, which holds
// outbound::take(); redirects followed, the IDF certificate bundle. size() once with the Content-Length (0 = not sent,
// chunked: read to the end), then data() per read of at most `cap` bytes into `buf`; a non-null return aborts with
// that code. nullptr on success, else "net", "tlsmem" (out of memory for the session), "notfound", "ratelimit"
// (403/429), "github" (another HTTP status) or the sink's code.
struct Sink
{
    virtual const char *size(uint64_t total)              = 0;
    virtual const char *data(const uint8_t *p, size_t n) = 0;
};
const char *fetchUrl(const char *url, uint8_t *buf, size_t cap, Sink &sink);
// The latest firmware release's tag ("v0.16.0"), as the bridge's own check finds it, in the caller's task, which holds
// outbound::take() (hw/RobinUpdate: the controller image of the same release). nullptr on success, else as fetchUrl.
const char *lookupLatestTag(char *tag, size_t cap);
}  // namespace bridge::update
