#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>

#include "core/SdApi.hpp"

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
// Camera captures (hw/Cam) are written by this task too, so a file never races a probe or a format: the httpd task
// reserves the next DCIM/OAE_nnnn.jpg (index scanned at each mount, 1 after a format), the camera task hands the frame
// over, this task writes it and frees it.
namespace bridge::sd
{
bool begin();                        // setup(): starts the SD task; false when it could not start
esp_err_t getSd(httpd_req_t *req);       // GET /api/sd handler (registered by http::begin())
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/sd's body, its status line
esp_err_t postFormat(httpd_req_t *req);  // POST /api/sd/format handler

CaptureVerdict reserveCapture(char *file, size_t cap);  // httpd task: Start = file holds "DCIM/OAE_nnnn.jpg", now active
void submitCapture(uint8_t *jpeg, size_t len);  // camera task: the reserved frame, heap_caps_malloc'd; the SD task frees it
void abortCapture();                            // camera task: no frame for the reservation (state "failed")
bool captureActive();                           // any task: from reserveCapture until the write ends (format refused)
CaptureState captureStatus(char *file, size_t cap);  // any task: the last capture and its file ("" before the first)

// Imaging sessions (hw/Session) do their card I/O as jobs this task runs between probes, so the card has one owner.
// job(): runs fn(ctx) in the SD task and blocks the caller (camera or stack task, never the loop or httpd while a
// session may write) until it returned; false when no FAT is mounted or fn failed. One job at a time.
bool job(bool (*fn)(void *), void *ctx);
bool mounted();                // any task: a card with a mounted FAT and no format running
bool formatting();             // any task: a format is queued or running
uint32_t freeSpaceMB();        // any task: the cached free space (GET /api/sd freeMB), 0 = none or unknown
void refreshFreeSpace();       // camera or stack task (blocks like job()): count the free space again after a session
uint32_t reserveSessionSeq();  // httpd task: the next free S nnnn session number (1..9999), 0 = none (no FAT, full)
}  // namespace bridge::sd
