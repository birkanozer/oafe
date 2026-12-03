#pragma once

#include <esp_http_server.h>

// The card's files for the phone (core/Files has the rules): downloads, folder listings, the session list and deletes.
// One worker task (6 KB stack in PSRAM; download chunks in PSRAM, per download) does them all, one at a time (a second request may wait behind it), off the httpd task
// (httpd_req_async_handler_begin): the httpd task never touches the card, so WebSocket STOPs never wait for it. The
// card is read only in SD jobs (hw/Sd), a chunk or a file each, so a session's frame writes go on in between.
// - GET /api/cam/file?path=<core/Files fileOk> -> the file at full size, chunked, always as a download
//   (Content-Disposition: attachment); 400 path, 404 gone, 409 writing (the folder is being written: a session's own
//   folder while it exposes, STACK and DARK while it stacks, DCIM during a capture, FIRMWARE and BACKUP during a
//   controller update, anything during a format), 503 nocard | busy | lowmem.
// - GET /api/files?dir=<core/Files dirOk>[&after=<name>][&n=1..50] -> core/Files listJson: one page, names largest
//   first (newest first for the Link's own names); the next page starts after the last name. Same refusals.
// - GET /api/sessions[?after=<id>][&n=1..20] -> core/Files sessionsJson: the session folders in OAFE/RAW, newest
//   first, with the frame count, gain (session.txt) and stack files; the running one only as "running":true.
// - GET /api/files (no dir) -> {"busy":bool,"deleting":bool,"last":"ok"|"failed"|""}: the worker's state, from the
//   httpd task without touching the card; "last" is the result of the last delete ("" while one runs).
// - POST /api/files {"delete":"<file, or OAFE/RAW/<folder> = that session>"} or {"session":"<id>"} (its folder and its
//   OAFE/STACK/<id>_stack.jpg/.fits; a dark's master in OAFE/DARK stays) -> 202 {"ok":true}, done in the background,
//   a file per SD job (a 999-frame folder takes a while; the routes answer 503 busy until it is done); 400 path,
//   403 origin, 409 writing, 503 nocard | busy (only when nothing else runs).
namespace bridge::files
{
bool begin();  // setup() (through session::begin): starts the worker task
bool busy();   // any task: a download, listing or delete runs or waits (a format and a Link reboot wait for it)
bool deleting();  // any task: a delete is admitted or running (sessions and re-stacks are refused meanwhile)
esp_err_t getFile(httpd_req_t *req);
esp_err_t getList(httpd_req_t *req);
esp_err_t getSessions(httpd_req_t *req);
esp_err_t postFiles(httpd_req_t *req);
}  // namespace bridge::files
