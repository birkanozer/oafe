#pragma once

#include <esp_http_server.h>

#include "core/Guide.hpp"

// Autoguiding (the math and the state machine are core/Guide). One guider; its own low-priority task runs it on the
// frames the camera task hands over (it never touches the sensor):
// - source "session": each imaging session frame's star-field offset to the session's reference frame (hw/Session);
// - source "loop" (and every calibration): the bridge's own RAW exposures in a loop, run by the camera task as a
//   session job (hw/Session startLoop), so live view, captures, autofocus, camera settings and sessions are refused
//   while it runs, and POST /api/cam/session {"stop":true} ends it.
// Pulses go to the Robin as the bridge's own commands between client commands: the loop task asks the mount :XU# first
// and sends :Mg only while its state is Tracking (main.cpp). Every client STOP (:Q...), GoTo, park, home, jog, manual
// slew, step move, level run and :MT0# ends guiding (core/Guide guideStopReason through Arbiter::setWatch). The
// calibration and the settings are kept in NVS.
// - POST /api/guide core/Guide parseGuidePost: {"calibrate":true[,"exp","gain"]} / {"start":true[,"source","exp",
//   "gain"]} -> 202 {"ok":true}; {"stop":true} -> 200; settings -> 200. 400 invalid, 403 origin, 409 {"error":"busy"}
//   (guiding or calibrating already, or for the loop a session, its stacking, a capture or autofocus holds the camera),
//   {"error":"uncalibrated"}, {"error":"nosession"} (source session without an imaging session exposing),
//   503 {"error":"nocam"}, {"error":"off"} (the guide task did not start: also for GET).
// - GET /api/guide -> core/Guide guideStatusJson.
namespace bridge::guide
{
bool begin();  // setup(): loads NVS, starts the task

// Camera task. A measured frame from `src`; returns at once (dropped unless the guider runs on that source).
void onFrame(const GuideFrame &f, GuideSource src);
bool loopContinue();  // the loop source keeps exposing; false once: it ends (a new POST starts another)
uint32_t epoch();     // changes at each calibrate/start: the loop source takes its next frame as the reference
void loopEnded(const char *error);  // the loop source stopped; nullptr when loopContinue() ended it
void sessionEnded();                // an imaging session's exposures ended: session-source guiding ends

// Loop task; none of these waits for the guider's mutex (a busy one: false now, a later pass). The pulse to send,
// once; then confirm() with the :XU# answer (answered false: none came). True: send `p` now (it counts as sent now);
// false: nothing to send yet (the guider stopped, the mount is not tracking: it stops, or the mutex was busy: the
// answer waits and settle() hands the pulse over on a later pass; call it every pass).
bool ask(GuidePulse &p, uint32_t &id);
bool confirm(uint32_t id, bool answered, bool tracking, uint32_t nowMs, GuidePulse &p);
bool settle(GuidePulse &p);

void stop(const char *error);  // any task, never waits: nullptr = idle (the user's stop), else failed with that token
bool running();                // any task, never waits (a flag kept at each unlock, false once stop() was called)

esp_err_t getGuide(httpd_req_t *req);   // GET /api/guide (registered by http::begin())
// httpd task: GET /api/guide's body and its status line; nullptr when it could not be built, or (wait false) the
// guide task holds the state this moment (the push asks again next round).
const char *statusBody(char *out, size_t cap, bool wait = true);
esp_err_t postGuide(httpd_req_t *req);  // POST /api/guide
}  // namespace bridge::guide
