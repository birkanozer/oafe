#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>

// Planes from free ADS-B data, fetched by the bridge (the phone usually sits on the bridge's own WiFi with no internet;
// the bridge reaches the internet through a joined hotspot). The logic is core/Planes and core/PlaneTrack.
// - Fetch task (low priority, started by the first GET): once per GET, no closer than cfg::kPlanesListGapMs, and while
//   a plane is tracked every cfg::kPlanesGapMs: HTTPS GET https://<host>/v2/point/<lat>/<lon>/<nm> from
//   cfg::kPlanesHosts (esp_http_client, the IDF certificate bundle), read in 1 KB chunks and cut into aircraft objects
//   as they come (no reply buffer); keeps the cfg::kPlanesMax highest, and the tracked plane's fix. Not while an imaging
//   session runs (busy), without a joined hotspot (offline) or short of internal heap (memory). A host answering 403
//   is backed off an hour, 429 a minute, 5xx 10 s. One TCP socket while it fetches (cfg::kHttpMaxSockets gave it).
//   Every request counts against a per-UTC-day budget (core DailyQuota: cfg::kPlanesDayLimit, or kPlanesDayLimitKey
//   with an API key; the day from SNTP, else counted per boot); above it nothing is fetched ("quota"). An adsb.lol API
//   key, when stored, goes to api.adsb.lol only, as the documented `x-api-key` header.
// - GET /api/planes?lat=&lon=&r=<km>[&h=<m>] -> 200 {"ok":true,"age":ms,"src":"<host>"[,"error":".."],"track":{..},
//   "planes":[..]} (core PlaneList::json, highest first) when a list for this query is under cfg::kPlanesKeepMs old;
//   else 503 {"ok":false,"error":"pending|offline|upstream|busy|memory|quota","track":{..}}; 400 invalid, 403 host.
//   Both carry "quota":<requests left today>,"key":<an API key is stored> before "track".
//   "track" is core PlaneTrack::json. Each GET also asks for the next fetch (the query is the site for the look angles).
// - POST /api/planes/track {"hex":"3c4a8c","lat":41.012345,"lon":28.9,"h":120,"utc":"1796015670501","minAlt":10}
//   -> 202 {"ok":true}: the loop starts tracking that plane (core/PlaneTrack; utc: the phone's clock in ms, as a string;
//   h and minAlt optional). {"stop":true} -> 200 {"ok":true}. 400 invalid, 403 origin, 404 unknown (not in the current
//   list), 409 busy (imaging session), 409 quota (no requests left today), 503 offline.
// - POST /api/planes {"key":"<adsb.lol API key>"} ("" removes it) -> 200 {"ok":true}: stored in NVS, never sent back.
//   400 invalid (1..64 of [A-Za-z0-9._-]), 403 origin, 500 store. In use at once; a short task writes NVS.
// A track outlives the phone (the screen may lock mid-pass): it ends on its own (core/PlaneTrack) within
// cfg::kTrackMaxMs, and on any STOP.
namespace bridge::planes
{
bool begin();  // setup(): the lock only; the task and its PSRAM buffers come with the first GET /api/planes
esp_err_t getPlanes(httpd_req_t *req);  // registered by http::begin()
esp_err_t postTrack(httpd_req_t *req);
esp_err_t postPlanes(httpd_req_t *req);  // the API key

// Loop task only (the tracker sends through the arbiter as client 0, main.cpp):
void loop(uint32_t nowMs, uint32_t epoch);  // every pass: start/stop requests, the newest fix, the status for GET
size_t next(uint32_t nowMs, uint32_t epoch, char *out, size_t cap);  // only while the arbiter is idle; 0 = nothing
void reply(const char *p, size_t n);  // the reply to the command next() gave
void unanswered();                    // the arbiter gave that reply up
bool takeStop();                      // the track ended for a reason that stops the mount: write :Q#
bool wantsXu();                       // the tracker waits for a fresh :XU# reply (main.cpp's one poll)
void xuReply(const char *p, size_t n);  // that reply
void xuUnanswered();                    // the arbiter gave it up
bool tracking();  // any task: a track runs (the update gate; guiding and plate solving refuse to start meanwhile)
}  // namespace bridge::planes
