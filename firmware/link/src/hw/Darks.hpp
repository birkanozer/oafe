#pragma once

#include <esp_http_server.h>

#include "core/Darks.hpp"
#include "core/Nights.hpp"

// "Create dark frames": a dark session (cap on, plan.frames frames) for every exposure/gain pair of a list whose master
// dark is not on the card yet, back to back, on the Link (the phone may lock meanwhile). One master dark per pair
// and camera temperature step (OAFE/DARKS/<exp>s_x<gain>_b2ispB_<notemp|t<C>>.fits, core/Session darkName; the step read at
// the batch's start, hw/CamTemp); a pair that has that step's master is skipped (delete the file under Files to make it
// again). The run (PSRAM stack: it never writes flash), a check and the NVS save (4 KB internal stack, only while
// they exist) are on-demand tasks; 503 lowmem when one cannot be created. The list and the frames per pair are in NVS ("darkpairs2", "darkfrm2"; the first-round keys are left in NVS unread), default core/Darks
// darkPlanDefault. The run is the session code's (hw/Session::start with chain = true; session::holdBegin keeps the
// camera claimed between pairs). Cancel is the session's stop: it ends the pair that runs without a master dark and the
// run; the pairs made before it stay. Nothing here moves the mount, so a mount STOP does not touch it.
// - GET /api/cam/darks[?chk=<seq>] -> core/Darks darksStatusJson; "chk" is that check's answer once it is there (else
//   the newest).
// - POST /api/cam/darks core/Darks darksPostVerdict body: {"start":true[,"exp":..,"gain":..]} -> 202 (the whole list, or
//   the one pair) | 409 {"error":"busy"} (a run, a check, a session, a stack) | 503 nocam | nocard;
//   {"check":true[,"exp":..,"gain":..]} -> 202 {"ok":true,"seq":<n>} (409 busy during a run or with four checks
//   waiting; each phone's check waits its turn, core/Darks DarkChecks), then "chk" of GET ?chk=<n> carries its answer: the pairs
//   without a master, the estimated seconds and "have" (core/Darks darkHaveText of the last whole-list check: one
//   '1'/'0' per pair, list order; the Frame presets' "no dark yet" marks; a one-pair check leaves it; a master written by a
//   session or a dark run sets its pair's '1'; "" again after the pair list changes; a file deleted under Files shows only
//   at the next check) (the card is read by the task of this module, never the httpd task);
//   {"stop":true} -> 200; {"pairs":"10x1,20x4","frames":10} (either) -> 200 + status | 409 busy while a run goes.
namespace bridge::darks
{
bool begin();  // setup(): the list from NVS
bool running();  // any task: a run is going
bool listed(double exp, int gain);  // any task: core/Darks darkPlanHas on the Frame presets list (session dark advice)
void presets(DarkPlan &out);  // any task: the Frame presets list (Measure sky's exposure, core/Zenith zenithPreset)
// hw/Session's stack task, after it wrote the master dark of `exposure` (real) x `gain`: its pair's "have" mark turns '1'.
void masterMade(double exposure, int gain);
esp_err_t getDarks(httpd_req_t *req);
esp_err_t postDarks(httpd_req_t *req);
}  // namespace bridge::darks
