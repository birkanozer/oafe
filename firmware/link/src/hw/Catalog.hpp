#pragma once

#include <esp_http_server.h>

#include <cstdint>

#include "core/Jobs.hpp"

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
//   stars.bin of that size); 403 origin; 409 offset (start over from 0), busy (format, solve, firmware update,
//   a build), session, space; 500 card, memory; 503 nocard. An upload with no piece for cfg::kCatUploadIdleMs is
//   dropped (its .part goes at the next start or mount).
// - POST /api/catalog {"build":true}: builds (or rebuilds) stars.bin from Tycho-2 over the joined hotspot: 202
//   {"ok":true}, or 202 {"ok":true,"waiting":"<why>"} when it starts later on its own (mount busy, session, offline,
//   busy); 409/503 for nocard, space, memory. {"cancel":true} -> 200: stops a build and removes its temp files.
//   Build errors (GET "error"): net, notfound, server, ratelimit, type (not gzip), data (a source that does not add
//   up), count (too few stars in all: every temp file goes), card, memory, cancelled; while "waiting": session, busy, mount busy, offline.
// - The build runs in its own low-priority task, one source file at a time through the one outbound HTTPS socket
//   (net/Outbound), only while the mount does not move and no session, solve or format runs (it stops at the next
//   piece otherwise and resumes later at the first unfinished file: the finished OAFE/CATALOG/tidNN.bin files are its
//   progress record, kept across reboots). Only the user starts it (it is ~160 MB of their mobile data): while the card
//   has no good stars.bin, GET /api/info says "catMissing" and the page offers the build. A started build that stopped
//   for now is tried again by tick after cfg::kCatRetryMs (soft failure) or cfg::kCatBusyMs (waiting); after a reboot
//   the user taps Build again and it resumes at the first unfinished file.
// Interlocks: uploads and builds start only with no session, solve, format or firmware update going. While an
// upload runs, sessions, re-stacks, solves and firmware installs are refused (uploading()); a build steps aside for
// them instead. Formats are refused during either (busy()).
// The object catalog, OAFE/CATALOG/objects.bin (core/Objects; OpenNGC, CC BY-SA 4.0, credit Mattia Verga; never
// shipped, built by the user's Link or tools/make_objects.py): the same paths with "file":"objects".
// - POST /api/catalog {"build":true,"file":"objects"}: builds it from the pinned OpenNGC release (cfg::kOpenNgcFiles, two
//   files, ~3.9 MB over the joined hotspot, one HTTPS at a time through net/Outbound), streamed line by line into
//   objects.bin.part, read back and checked record by record, hashed, swapped in with objects.bin.sha256. Same 202 /
//   waiting / errors as the stars build ("count": fewer than cfg::kObjMinCount objects); one build at a time (a build
//   of the other file wanted or running: 409 busy). {"build":true} alone (or "file":"stars") is the stars build as
//   before; {"cancel":true} cancels whichever runs or waits.
// - POST /api/catalog/upload?offset=<o>&total=<t>&file=objects: a PC-built objects.bin, pieces as for stars.bin; every
//   record is checked as it arrives, the last piece answers {"ok":true,"done":true,"objects":n}. No `file` = stars.bin.
// - GET /api/catalog: "what" names the file of the job the phase/got/file/found/error fields describe, and
//   "objects":{"present","count","bytes","source","sha","time","ver"} the object catalog on the card (core/Catalog statusJson).
// - GET /api/objects (net/Files, queryObjects): the search, from the card in pieces.
// The Tycho IDs, OAFE/CATALOG/stars.ids (core/Tycho; a u32 per stars.bin record, same order, ~8.0 MB for 2.0 million
// stars): written by the stars build with stars.bin (stars.ids.part, swapped in by the same card job after the new
// stars.bin) and by tools/make_catalog.py; any other stars.bin swap (an upload) removes the old one first. Upload a
// PC-built one after its stars.bin: POST /api/catalog/upload?...&file=ids (409 count: its header does not count the
// stars of the stars.bin on the card; the last piece answers {"ok":true,"done":true,"ids":n}). GET /api/catalog
// "ids":{"present","stars"}: present only while its count is stars.bin's. The build's temp files are now
// OAFE/CATALOG/tidNN.bin (16-byte records); old tycNN.bin ones are never resumed, only removed.
// - GET /api/stars (net/Files, queryStars): the star chart's cone (core/Stars), r capped by stars::coneCap(optics::scale()), or not with wide=1 (10 deg).
namespace bridge::catalog
{
// net/Files worker: GET /api/stars's body (core/Stars json) for a validated centre and radius (wide: no field cap; a cone
// over kMaxTiles shrinks, and the body's "r" is the radius used): the cone from stars.bin
// and the IDs from stars.ids in one SD job, then the proper names. nullptr = 200; else "nocatalog" (no stars.bin),
// "catalog" (not a good one), "tiles", "lowmem", "card", "size".
const char *queryStars(double ra, double dec, double r, bool wide, char *out, size_t cap);
// httpd task: an objects.bin with a good header is on the card (true); `sha` gets its SHA-256 as 64 hex digits, "" when
// the Link does not know it (GET /api/objects?raw=1's ETag).
bool objectsSha(char sha[65]);
// net/Files worker (never the httpd task): GET /api/objects's body (core/Objects Scan json) for a validated query and
// limit into out, objects.bin read in SD jobs piece by piece, every record checked. nullptr = 200; else "noobjects" (no
// good objects.bin), "busy" (replaced meanwhile), "catalog" (a record that does not add up), "lowmem", "card", "size".
const char *queryObjects(const char *q, int limit, char *out, size_t cap);
// The activity banner (core/Jobs): jobsFill() sets Inputs' catalog fields (any task); cancel() ends a build that downloads or
// waits (as POST {"cancel":true}: the finished tidNN.bin files go too), NotNow while the stars build assembles or once its
// last file is in, NoJob with no build.
void jobsFill(jobs::Inputs &in);
jobs::Verdict cancel();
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
