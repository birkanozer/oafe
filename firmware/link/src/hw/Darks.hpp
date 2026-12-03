#pragma once

#include <esp_http_server.h>

#include "core/Darks.hpp"

// "Create dark frames": a dark session (cap on, plan.frames frames) for every exposure/gain pair of a list whose master
// dark is not on the card yet, back to back, on the Link (the phone may lock meanwhile). One master dark per pair
// (OAFE/DARK/<exp>s_g<gain>_dark.fits, core/Session darkName); a pair that has one is skipped (delete the file under
// Files to make it again). The run (PSRAM stack: it never writes flash), a check and the NVS save (4 KB internal stack, only while
// they exist) are on-demand tasks; 503 lowmem when one cannot be created. The list and the frames per pair are in NVS ("darkpairs", "darkfrm"), default core/Darks
// darkPlanDefault. The run is the session code's (hw/Session::start with chain = true; session::holdBegin keeps the
// camera claimed between pairs). Cancel is the session's stop: it ends the pair that runs without a master dark and the
// run; the pairs made before it stay. Nothing here moves the mount, so a mount STOP does not touch it.
// - GET /api/cam/darks -> core/Darks darksStatusJson.
// - POST /api/cam/darks core/Darks darksPostVerdict body: {"start":true[,"exp":..,"gain":..]} -> 202 (the whole list, or
//   the one pair) | 409 {"error":"busy"} (a run, a check, a session, a stack) | 503 nocam | nocard;
//   {"check":true[,"exp":..,"gain":..]} -> 202, then "chk" in the status carries the answer (a new "seq"): the pairs
//   without a master and the estimated seconds (the card is read by the task of this module, never the httpd task);
//   {"stop":true} -> 200; {"pairs":"10x1,20x4","frames":10} (either) -> 200 + status | 409 busy while a run goes.
namespace bridge::darks
{
bool begin();  // setup(): the list from NVS
bool running();  // any task: a run is going
esp_err_t getDarks(httpd_req_t *req);
esp_err_t postDarks(httpd_req_t *req);
}  // namespace bridge::darks
