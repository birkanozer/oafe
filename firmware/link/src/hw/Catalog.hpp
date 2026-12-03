#pragma once

#include <esp_http_server.h>

#include <cstdint>

// The plate solver's star catalog, OAFE/CATALOG/stars.bin on the bridge's card (never on the Robin). Three ways in: the
// bridge builds it itself from the original Tycho-2 files at CDS (core/Tycho, byte for byte what
// firmware/link/tools/make_catalog.py writes), a WiFi upload of a PC-built file, or a card reader. The project never ships
// the data (Tycho-2: CC BY-NC 3.0 IGO, credit Hog et al. 2000, CDS); the user's own bridge downloads it.
// Every card access is an sd::job (the SD task owns the card). A new stars.bin is written as stars.bin.part, its
// header and size checked against each other, hashed (SHA-256) on the way in, then swapped in (stars.bin -> .old,
// .part -> stars.bin, .old removed; the SD check at mount finishes or undoes a swap cut by a power loss) with a
// sidecar stars.bin.sha256 (hash, size, date).
// - GET /api/catalog -> core/Catalog statusJson (the build's file k of 21, MB downloaded, stars, ETA).
// - POST /api/catalog/upload?offset=<o>&total=<t>: the body is one piece (at most cfg::kCatPieceBytes) of the file,
//   in order; offset 0 starts a new upload (the first piece must hold the header, which must add up to `total`). The
//   httpd task receives one piece and writes it, so a WebSocket STOP waits at most one piece. 200 {"ok":true,"got":n},
//   the last piece {"ok":true,"done":true,"stars":n} once the file is in place; 400 invalid, size, type (not a
//   stars.bin of that size); 403 origin; 409 offset (start over from 0), busy (format, capture, solve, firmware update,
//   a build), session, space; 500 card, memory; 503 nocard. An upload with no piece for cfg::kCatUploadIdleMs is
//   dropped (its .part goes at the next start or mount).
// - POST /api/catalog {"build":true}: builds (or rebuilds) stars.bin from Tycho-2 over the joined hotspot: 202
//   {"ok":true}, or 202 {"ok":true,"waiting":"<why>"} when it starts later on its own (mount busy, session, offline,
//   busy); 409/503 for nocard, space, memory. {"cancel":true} -> 200: stops a build and removes its temp files.
//   Build errors (GET "error"): net, notfound, server, ratelimit, type (not gzip), data (a source that does not add
//   up), count (too few stars in all: every temp file goes), card, memory, cancelled; while "waiting": session, busy, mount busy, offline.
// - The build runs in its own low-priority task, one source file at a time through the one outbound HTTPS socket
//   (net/Outbound), only while the mount does not move and no session, solve or format runs (it stops at the next
//   piece otherwise and resumes later at the first unfinished file: the finished OAFE/CATALOG/tycNN.bin files are its
//   progress record, kept across reboots). Only the user starts it (it is ~160 MB of their mobile data): while the card
//   has no good stars.bin, GET /api/info says "catMissing" and the page offers the build. A started build that stopped
//   for now is tried again by tick after cfg::kCatRetryMs (soft failure) or cfg::kCatBusyMs (waiting); after a reboot
//   the user taps Build again and it resumes at the first unfinished file.
// Interlocks: uploads and builds start only with no session, solve, format, capture or firmware update going. While an
// upload runs, sessions, re-stacks, solves and firmware installs are refused (uploading()); a build steps aside for
// them instead. Formats are refused during either (busy()).
namespace bridge::catalog
{
esp_err_t getCatalog(httpd_req_t *req);   // GET /api/catalog
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/catalog's body, its status line
esp_err_t postCatalog(httpd_req_t *req);  // POST /api/catalog
esp_err_t postUpload(httpd_req_t *req);   // POST /api/catalog/upload
void tick(uint32_t nowMs, bool online);   // loop task, every pass: starts (again) a build the user asked for
bool offerBuild();                        // any task: the card has no catalog and no build or upload is going
bool busy();                              // any task: an upload (a piece within cfg::kCatUploadIdleMs) or a build runs
bool uploading();                         // any task: an upload runs
void onMount();                           // SD task only, after the folder check: reads stars.bin's header and sidecar
void onUnmount();                         // SD task only: no card, nothing known
}  // namespace bridge::catalog
