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
//   409 (busy, or a session, stack, catalog or Drive update writes), 503 (no card). Format: MBR with one FAT32 partition, cfg::kSdAllocUnit clusters
//   (smaller on cards under about 2.3 GB, so FAT32 still has enough clusters); it TRIMs the whole card, so it may
//   take a while on a big card.
namespace bridge::sd
{
bool begin();                        // setup(): starts the SD task; false when it could not start
esp_err_t getSd(httpd_req_t *req);       // GET /api/sd handler (registered by http::begin())
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/sd's body, its status line
esp_err_t postFormat(httpd_req_t *req);  // POST /api/sd/format handler
// POST /api/sd/layout {"confirm":"use"} (Use anyway for a card whose layout is unknown, core/SdCheck): 202, the SD task
// writes the marker and checks the card again; 400 invalid, 403 origin, 409 busy | notpending, 503 nocard.
esp_err_t postLayout(httpd_req_t *req);

// Imaging sessions (hw/Session) do their card I/O as jobs this task runs between probes, so the card has one owner.
// job(): runs fn(ctx) in the SD task and blocks the caller (camera or stack task, never the loop or httpd while a
// session may write) until it returned; false when no FAT is mounted or fn failed. One job at a time. fn runs with no
// card too (its file calls fail then), so a close job still frees its FILE after the card was pulled.
bool job(bool (*fn)(void *), void *ctx);
// Inside a job (the SD task): a FAT is mounted. A job that calls FatFs directly (f_readdir on a folder opened before
// the card went) checks it first: FatFs' own objects point into the freed volume then.
bool cardUp();
// Inside a job: counts the mounts (a format's remount too). A FatFs object kept across jobs records it at its open and is
// left alone once it changed: the card was pulled and mounted again in between (cardUp() is true again).
uint32_t mountGen();
// A FILE kept open across jobs (inside jobs only). The unmount does not drop every fd (IDF 5.5 esp_vfs_unregister_with_id
// clears only fds below VFS_MAX_COUNT), so after a quick pull and remount a kept FILE's fd can reach a file of the new
// volume. open() is fopen that records the mount (nullptr also when kMaxKept are open); live(f) is false once the card
// went or was mounted again (a FILE not from open(): cardUp()), and each read or write job asks it first; close(f) frees
// it without touching the fd when it is stale (false then, or when fclose failed).
FILE *open(const char *path, const char *mode);
bool live(FILE *f);
bool close(FILE *f);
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
unsigned stackLeft();          // any task: the SD task's stack high-water mark, bytes (B4/B7 read it in session.txt)
// Any task: the next free S nnnn number (1..9999) for a NODATE session or dark run (no clock), 0 = none (no FAT, full).
uint32_t reserveSessionSeq();
}  // namespace bridge::sd
