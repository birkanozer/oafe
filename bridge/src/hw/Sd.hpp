#pragma once

#include <esp_http_server.h>

// microSD on SDMMC 1-bit (cfg::kSd*Pin), mounted at /sd, never formatted on its own. One low-priority task owns the
// card: probe every cfg::kSdProbeMs (no card-detect line), mount, free-space count and format. The HTTP handlers only
// read its cached status and queue a format:
// - GET /api/sd -> {"present":bool,"sizeMB":n,"freeMB":n,"busy":bool,"error":"..."?} (error: "unformatted" = the card
//   answers but has no FAT it can read, e.g. exFAT, after 3 failed mounts in a row; "mount failed" = a failed mount
//   (read glitch, card or driver error), retried every probe;
//   "format failed", with present false until the next probe finds the card again).
// - POST /api/sd/format, body {"confirm":"format"} -> 202 (busy until done: poll GET /api/sd), 400, 403 (origin),
//   409 (busy or a capture runs), 503 (no card). Format: MBR with one FAT32 partition, cfg::kSdAllocUnit clusters
//   (smaller on cards under about 2.3 GB, so FAT32 still has enough clusters); it TRIMs the whole card, so it may
//   take a while on a big card.
namespace bridge::sd
{
bool begin();                        // setup(): starts the SD task; false when it could not start
esp_err_t getSd(httpd_req_t *req);       // GET /api/sd handler (registered by http::begin())
esp_err_t postFormat(httpd_req_t *req);  // POST /api/sd/format handler
}  // namespace bridge::sd
