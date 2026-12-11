#pragma once

#include <esp_http_server.h>

// The card's files for the phone (core/Files has the rules): downloads, folder listings, the session list and deletes.
// One worker task (6 KB stack in PSRAM; two download buffers per download, the second in PSRAM) does them all, one at a time (a second request may wait behind it), off the httpd task
// (httpd_req_async_handler_begin): the httpd task never touches the card, so WebSocket STOPs never wait for it. The
// card is read only in SD jobs (hw/Sd), a block or a file each, so a session's frame writes go on in between; a
// download's next block is read (sd::post) while the current one is sent in cfg::kFileSendSlice slices.
// - GET /api/cam/file?path=<core/Files fileOk> -> the file at full size, chunked, always as a download
//   (Content-Disposition: attachment); 400 path, 404 gone, 409 writing (the folder is being written: a session's own
//   run folder and STACKED JPEG while it exposes or stacks, OAFE/DARKS while it stacks, FIRMWARE and
//   BACKUP during a controller update, anything during a format), 503 nocard | busy | lowmem.
// - GET /api/files?dir=<core/Files dirOk>[&after=<name>][&n=1..50] -> core/Files listJson: one page, names largest
//   first; the next page starts after the last name. Same refusals.
// - GET /api/images (the Images page's paged listing; the shapes at getImages in Files.cpp, core/Files imagesQuery).
// - The bundled page and assets (net/Http getStatic) go out from two page tasks of their own (sendAsset), each within
//   2 KB/s plus 10 s (one only beside a download or a Frame preview): never on the httpd task, never behind a download, not counted in busy(); a third at once gets 503 (an asset of 2 KB or less goes out from the httpd task instead).
// - GET /api/files (no dir) -> {"busy":bool,"deleting":bool,"last":"ok"|"failed"|""}: the worker's state, from the
//   httpd task without touching the card; "last" is the result of the last delete ("" while one runs).
// - POST /api/files {"delete":"<file, or a run folder>"} or {"session":"<run folder>"} (its frames, stack files and
//   text, then a RAWS run's STACKED JPEG; a dark run's master in OAFE/DARKS stays) -> 202 {"ok":true}, done in the background, a file per SD job
//   (a 999-frame folder takes a while; the routes answer 503 busy until it is done); 400 path, 403 origin, 409 writing,
//   503 nocard | busy (only when nothing else runs). {"delete":"<dark run folder>","raw":true} (the page's Delete RAW) is
//   answered by the worker: 202 and the delete only while that run's master dark is on the card (the stack's own
//   lookup), else 409 {"error":"nomaster"} and nothing goes, so a page that missed a master delete never takes the last
//   copy of a pair's darks.
// - GET /api/objects?q=<text>&limit=<n> (q %-encoded as encodeURIComponent does; '+' is a plus) -> core/Objects Scan
//   json from OAFE/CATALOG/objects.bin (hw/Catalog queryObjects): the `limit` (1..50, default 20) best matches of q on
//   the id ("NGC 224", "ngc0224", "M31") and the common names, without case: exact, then prefix, then substring, each
//   by brightness (no magnitude last), plus "total" matches. 400 query (q: 1..32 of letters, digits, space ' - . & +),
//   403 host, 404 noobjects, 409 writing (a format), 503 nocard | busy | lowmem, 500 catalog | card | size.
// - GET /api/stars?ra=<deg>&dec=<deg>&r=<deg> (J2000 / ICRS, plain decimals) -> core/Stars json: the stars of stars.bin
//   within r (capped at the active optics preset's frame diagonal, at most 5 deg; the body's "r" is the one used) to mag 11, the 300 brightest, bright first, each with "tyc" when stars.ids belongs to
//   that stars.bin and "name" when an IAU proper name lies within 120" and 1.5 mag (the names at stars.bin's epoch, the
//   fast movers by their proper motion). One SD job (hw/Catalog queryStars). 400 query,
//   403 host, 404 nocatalog, 409 writing (a format), 503 nocard | busy | lowmem, 500 catalog | tiles | card | size.
namespace bridge::assets
{
struct Asset;  // generated: app_assets.hpp
}
namespace bridge::files
{
bool begin();  // setup() (through session::begin): starts the worker task
bool busy();   // any task: a download, listing or delete runs or waits (a format and a Link reboot wait for it)
bool deleting();  // any task: a delete is admitted or running (sessions and re-stacks are refused meanwhile)
// httpd task (net/Http getStatic): the 200 reply of a bundled page or asset (its head with Content-Length, then the
// flash body, within 2 KB/s plus 10 s) done by one of the page tasks. Returns the handler's result: handed over, or,
// with the page tasks busy (one only beside a download or a Frame preview), a 503 (Retry-After; index.html a page that reloads itself) and the session closed;
// an asset of 2 KB or less (manifest.json, the icon) is sent at once from the httpd task instead (the browser never asks again).
esp_err_t sendAsset(httpd_req_t *req, const assets::Asset &a);
// httpd task (net/Update refusals): the reply and its FIN are out; a page task reads up to `left` more body bytes
// (at most updapi::kLingerMs), then closes the session. True: handed over (the handler returns ESP_OK); false (both
// page tasks busy): nothing touched.
bool lingerClose(httpd_req_t *req, size_t left);
esp_err_t getFile(httpd_req_t *req);
esp_err_t getList(httpd_req_t *req);
esp_err_t getImages(httpd_req_t *req);
esp_err_t postFiles(httpd_req_t *req);
esp_err_t getObjects(httpd_req_t *req);
esp_err_t getStars(httpd_req_t *req);
#ifdef OAFE_FILES_PROF
// Bench builds only (-DOAFE_FILES_PROF): GET /api/prof/blast?mb=N[&chunk=KB][&slice=KB][&buf=i|p][&nodelay=0|1] -> N
// MB (1..64, default 4) from one RAM buffer through the download loop, no card: the network's ceiling. chunk is the
// read block (1..64), slice the send slice (1..16, default cfg::kFileSendSlice); the same keys work on /api/cam/file.
// Every download logs one "files prof:" line (reads' own time and the worker's wait for them, sends per slice, KB/s).
esp_err_t getBlast(httpd_req_t *req);
#endif
}  // namespace bridge::files
