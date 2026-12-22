#pragma once

#include <esp_http_server.h>

#include <cstdint>

#include "core/Jobs.hpp"

// The catalogs on Iris's card (never on Motus): stars.bin with stars.ids (Tycho-2: CC BY-NC 3.0 IGO, credit Hog et al.
// 2000, CDS) and objects.bin (OpenNGC, CC BY-SA 4.0, credit Mattia Verga). The project never ships the data and Iris never
// builds it: the phone page (app/catwork.js) or a PC (firmware/iris/tools/make_catalog.py, make_objects.py) does and uploads
// the finished files, or a card reader copies them.
// Every card access is an sd::job (the SD task owns the card). A new stars.bin is written as stars.bin.part, its
// header and size checked against each other, hashed (SHA-256) on the way in, then swapped in (stars.bin -> .old,
// .part -> stars.bin, .old removed; the SD check at mount finishes or undoes a swap cut by a power loss) with a
// sidecar stars.bin.sha256 (hash, size, date).
// - GET /api/catalog -> core/Catalog statusJson: what is on the card and the upload's progress ("what" names its file).
// - POST /api/catalog/upload?offset=<o>&total=<t>[&file=stars|ids|objects]: the body is one piece (at most
//   cfg::kCatPieceBytes) of the file, in order; offset 0 starts a new upload (the first piece must hold the header, which
//   must add up to `total`). The httpd task receives one piece and writes it, so a WebSocket STOP waits at most one piece.
//   200 {"ok":true,"got":n}, the last piece {"ok":true,"done":true,"stars":n} (or "ids", "objects") once the file is in
//   place; 400 invalid, size, type (not such a file of that size); 403 origin, notprime; 409 offset (start over from 0),
//   busy (format, solve, firmware update), session, space, count (stars.ids: its header does not count the stars of the
//   stars.bin on the card); 500 card, memory; 503 nocard. A piece whose connection breaks drops the upload; one with no
//   piece for cfg::kCatUploadIdleMs is dropped too (its .part goes at the next start or mount).
// Interlocks: an upload starts only with no session, solve, format or firmware update going (the finder's automatic guide
// loop is none of them: it uses no card and keeps running). While it runs, sessions,
// re-stacks, solves, formats and firmware installs are refused (uploading()).
// stars.ids (core/Tycho; a u32 per stars.bin record, same order, ~8.0 MB for 2.0 million stars): a stars.bin swap removes
// the old one first, so it is uploaded after its stars.bin. "ids":{"present"}: only while its count is stars.bin's.
// objects.bin (core/Objects): every record is checked as it arrives.
// - GET /api/objects (net/Files, queryObjects): the search, from the card in pieces.
// - GET /api/stars (net/Files, queryStars): the star chart's cone (core/Stars), r capped by stars::coneCap(optics::scale()), or not with wide=1 (10 deg).
namespace iris::catalog
{
// net/Files worker: GET /api/stars's body (core/Stars json) for a validated centre and radius (wide: no field cap; a cone
// over kMaxTiles shrinks, and the body's "r" is the radius used): the cone from stars.bin
// and the IDs from stars.ids in one SD job, then the proper names. nullptr = 200; else "nocatalog" (no stars.bin),
// "catalog" (not a good one), "tiles", "lowmem", "card", "size".
const char *queryStars(double ra, double dec, double r, bool wide, char *out, size_t cap);
// httpd task: an objects.bin with a good header is on the card (true); `sha` gets its SHA-256 as 64 hex digits, "" when
// Iris does not know it (GET /api/objects?raw=1's ETag).
bool objectsSha(char sha[65]);
// net/Files worker (never the httpd task): GET /api/objects's body (core/Objects Scan json) for a validated query and
// limit into out, objects.bin read in SD jobs piece by piece, every record checked. nullptr = 200; else "noobjects" (no
// good objects.bin), "busy" (replaced meanwhile), "catalog" (a record that does not add up), "lowmem", "card", "size".
const char *queryObjects(const char *q, int limit, char *out, size_t cap);
void jobsFill(jobs::Inputs &in);          // any task: the activity banner's (core/Jobs) catalog field
esp_err_t getCatalog(httpd_req_t *req);   // GET /api/catalog
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/catalog's body, its status line
esp_err_t postUpload(httpd_req_t *req);   // POST /api/catalog/upload
bool missing();                           // any task: a card without a star catalog, and no upload is going
bool uploading();                         // any task: an upload runs
void onMount();                           // SD task only, after the folder check: reads stars.bin's header and sidecar
void onUnmount();                         // SD task only: no card, nothing known
}  // namespace iris::catalog
