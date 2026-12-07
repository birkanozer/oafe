#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdio>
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
// reserves the next OAFE/NIGHTS/<night>/SHOTS/<yyyymmddhhmmss>_SHOT.jpg (core/Nights: the Link's UTC clock from SNTP; with no
// clock NODATE/SHOTS/S nnnn_SHOT.jpg, the S number shared with NODATE sessions and dark runs, scanned at each mount,
// 1 after a format), the camera task hands the frame over, this task writes it (a taken name gets "-<n>", never
// overwritten), appends its shots.txt line and frees the frame.
namespace bridge::sd
{
bool begin();                        // setup(): starts the SD task; false when it could not start
esp_err_t getSd(httpd_req_t *req);       // GET /api/sd handler (registered by http::begin())
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/sd's body, its status line
esp_err_t postFormat(httpd_req_t *req);  // POST /api/sd/format handler
// POST /api/sd/layout {"confirm":"use"} (Use anyway for a card whose layout is unknown, core/SdCheck): 202, the SD task
// writes the marker and checks the card again; 400 invalid, 403 origin, 409 busy | notpending, 503 nocard.
esp_err_t postLayout(httpd_req_t *req);

// httpd task: Start = file holds the reserved card path (kShotPathMax), the capture is now active. phoneUtc: the
// phone's time (0 = none: the Link's SNTP clock, else NODATE).
// ext: "jpg" (a Live capture) or "fits" (the Frame loop's Save image, written with writeShot).
CaptureVerdict reserveCapture(char *file, size_t cap, uint32_t phoneUtc, const char *ext = "jpg", const char *target = "");
// camera task: the reserved frame, heap_caps_malloc'd (the SD task frees it); exposure and gain as shots.txt writes them
// (the live view's settings: "auto" or the sensor's value).
void submitCapture(uint8_t *jpeg, size_t len, const char *exposure, const char *gain);
void abortCapture();                            // camera task: no frame for the reservation (state "failed")
// Camera task (the Frame loop's Save image): the reserved shot written by `write` as an SD job (blocks like job()), the
// same rules as a capture (its folder, "-<n>" for a taken name, shots.txt, the state saved or failed). False: failed.
bool writeShot(bool (*write)(FILE *f, void *ctx), void *ctx, const char *exposure, const char *gain);
bool captureActive();                           // any task: from reserveCapture until the write ends (format refused)
CaptureState captureStatus(char *file, size_t cap);  // any task: the last capture and its file ("" before the first)
bool captureWriting(char *dir, size_t cap);          // any task: a capture is active, `dir` its SHOTS folder

// Imaging sessions (hw/Session) do their card I/O as jobs this task runs between probes, so the card has one owner.
// job(): runs fn(ctx) in the SD task and blocks the caller (camera or stack task, never the loop or httpd while a
// session may write) until it returned; false when no FAT is mounted or fn failed. One job at a time.
bool job(bool (*fn)(void *), void *ctx);
// net/Files' worker only (one caller): post() hands fn(ctx) to this task and returns at once (a download's next block
// is read while the current one is sent; no mutex held meanwhile, so session jobs go on in between); posted() waits for
// it and gives its result as job() does. Every post() needs its posted() before the next one or before ctx goes away.
void post(bool (*fn)(void *), void *ctx);
bool posted();
bool mounted();               // any task: a card with a mounted FAT and no format running (every reader asks this)
// Any task: mounted() and a layout that is the Link's (core/SdCheck). Every writer of the card asks this first: while
// the layout is unknown (layoutUnknown, until Format or Use anyway) the Link writes nothing; reading goes on.
bool writable();
bool layoutUnknown();          // any task: the card's layout is unknown, waiting for Format or Use anyway
const char *cardError();       // a writer's refusal when !writable(): "layout" (layoutUnknown) or "nocard"
const char *cardErrorJson();   // the same as {"ok":false,"error":"..."}
bool formatting();             // any task: a format is queued or running
uint32_t freeSpaceMB();        // any task: the cached free space (GET /api/sd freeMB), 0 = none or unknown
void refreshFreeSpace();       // camera or stack task (blocks like job()): count the free space again after a session
// Any task: the next free S nnnn number (1..9999) for a NODATE session or dark run (no clock), 0 = none (no FAT, full).
uint32_t reserveSessionSeq();
}  // namespace bridge::sd
