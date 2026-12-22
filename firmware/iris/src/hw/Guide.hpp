#pragma once

#include <esp_http_server.h>

#include "core/Guide.hpp"

// Autoguiding (the math and the state machines are core/Guide). One guider; its own low-priority task runs it on the
// frames the camera task hands over (it never touches the sensor):
// - source "session": each light imaging session frame's star-field offset, measured from the first frame the run
//   accepts (hw/Session);
// - source "loop" (and every calibration): Iris's own RAW exposures in a loop, run by the camera task as a
//   session job (hw/Session startLoop), so autofocus, camera settings and sessions are refused while it runs,
//   a live view request is refused but claims the camera (cam::liveHeld), and POST /api/cam/session {"stop":true}
//   ends it.
// Automatic guiding (v0.21, core/Guide GuideAuto, run by the guide task every cfg::kGuideAutoTickMs and on each event;
// no phone needed): with "Guide automatically" on and the camera position's calibration usable, the eyepiece guides
// during every light session (session source), the finder whenever the mount tracks (loop source, the loop kept
// exposing while paused; a solve, autofocus or update preempts it: paused:busy, then the settle). Every client STOP (:Q#), GoTo, park, home, jog, manual slew, step move and :MT0# ends a run at
// submit (core/Guide guideCmdOf through Arbiter::setWatch -> command()); a move pauses it until the mount has settled,
// a STOP, park, home or tracking off makes it wait until tracking is on again (each :XU# reply comes in through
// mountState(), with the LCD's moves and STOP). Pulses go to Motus as Iris's own commands between client
// commands: the loop task asks the mount :XU# first and sends :Mg only while its state is Tracking (main.cpp).
// NVS "guide": core/Guide GuideStore (GDE2: settings, prefs, one calibration per position; a GDE1 record from v0.20 is
// migrated at boot, its calibration becoming the eyepiece's), and "gdCalX" (v0.22, core GuideMeta: each calibration's
// DEC and recalibrate baseline, its own key so v0.21 still reads "guide"). A calibration goes to the camera position it
// was started at, with the pixel scale, UTC date and mount DEC it was made at; a preset switch within
// a position rescales it at use, and its RA rates follow cos(DEC) to the mount's DEC now (core guideCalAt; the DEC from
// Iris's :GD# reply, netview::readMount, fresh within 10 s, else no DEC rescale).
// - POST /api/guide core/Guide parseGuidePost: {"calibrate":true[,"exp","gain","time"]} -> 202 {"ok":true} (the finder's
//   automatic loop is taken over); {"start":true,...} -> 409 {"error":"auto"} (guiding is automatic); {"stop":true}
//   -> 200 (a STOP: automatic guiding waits until tracking is on again); settings (with "polarFix", "exp", "gain",
//   "auto", "settle", "centreGoto") -> 200. 400 invalid, 403 origin, 409 {"error":"busy"} (calibrating already,
//   guiding a session or a solve, or for the loop a session, its stacking or autofocus holds
//   the camera), 503 {"error":"nocam"}, {"error":"lowmem"}, {"error":"off"} (the guide task did not start: also for GET).
// - GET /api/guide -> core/Guide guideStatusJson with the automatic state, the position and both calibrations, and
//   "mountHint" (core/MountWatch, fed here: "raPeriod" suggests the mount check; it moves nothing).
// Polar correction from the DEC drift (opt-in "polarFix", default off, kept in NVS; core/Guide Guider::takeNudge). A
// nudge due is taken by the camera task between frames (nudgeHold): hw/Solve reads the hour angle and latitude from
// Motus (:XGL# LST, :GR# RA, :Gt#; "nosite" when they do not come), splits the nudge into ALT and AZ (core driftNudge)
// and sends :MAL/:MAZ only while guiding runs, the mount tracks, its clock is set and no client moved it since; it waits
// for the motors and a settle. The camera waits for it (no exposure during the move), then one frame period, and drops
// the frame held in the buffer; the guider then re-centres the star with RA/DEC pulses. Each nudge is logged (USB log;
// the imaging session's session.txt with the session source). Any STOP ends it (a client's STOP ends guiding and the
// nudge's move with the halt; the LCD's STOP shows as tracking off). POST {"stop":true} lets a move already going end.
// A nudge that never ends within cfg::kGuideNudgeHoldMs halts the motors (:Q#, tracking off), stops guiding (error
// "nudge", kept when the solve task's own end comes later) and stops the imaging session through its stop path
// (session::stop: the frames taken are stacked), with the reason in its session.txt.
namespace iris::guide
{
bool begin();  // setup(): loads NVS, starts the task

// Camera task. A measured frame from `src`; returns at once (dropped unless the guider runs on that source).
void onFrame(const GuideFrame &f, GuideSource src);
bool loopContinue();  // the loop source keeps exposing; false once: it ends (a new POST starts another)
uint32_t epoch();     // changes at each calibrate/start: the loop source takes its next frame as the reference
void loopEnded(const char *error);  // the loop source stopped; nullptr when loopContinue() ended it
// The guider's RMS (arcsec) over its last n corrections (at most cfg::kGuideHistory; a run's start clears them), for the
// session text: false with fewer than 2. Takes the mutex (never from the loop).
bool rms(float &ra, float &dec, float &total, int &n);
// The guiding watch's line for the session text (core/MountWatch); false without a suggestion. Takes the mutex.
bool mountLine(char *out, size_t cap);
void sessionEnded();                // an imaging session's exposures ended: session-source guiding ends
// Camera task, a session with "dither" (core/Guide Guider::ditherNext): asks for dither n with the frame it hands over
// next (false: not guiding the session now, no dither); then dithering() until its pulse ended and settled (false at
// once when the frame was not used or the run stopped; endMs: when the last move settled, millis); dithers() counts the
// moves made.
bool ditherNext(int n);
bool dithering(uint32_t &endMs);
int dithers();
void frameEnded();                  // the Frame loop (hw/Frame) ended: a run on its frames ends idle (a calibration fails)
// Any task, never waits (published at each tick): "Centre after every GoTo", the settle time (ms), automatic guiding's
// state and reason (a static token).
bool centreGoto();
uint32_t settleMs();
void autoState(GuideAutoState &st, const char *&why);

// Loop task; none of these waits for the guider's mutex (a busy one: false now, a later pass). The pulse to send,
// once; then confirm() with the :XU# answer (answered false: none came). True: send `p` now (it counts as sent now);
// false: nothing to send yet (the guider stopped, the mount is not tracking: it stops, or the mutex was busy: the
// answer waits and settle() hands the pulse over on a later pass; call it every pass).
bool ask(GuidePulse &p, uint32_t &id);
bool confirm(uint32_t id, bool answered, bool tracking, uint32_t nowMs, GuidePulse &p);
bool settle(GuidePulse &p);

// Camera task, between two frames (after the last buffer went back): a polar nudge that is due goes now. Returns false at
// once when none is due (or it could not be queued); else true after the move, its settle and one frame period
// (bounded by cfg::kGuideNudgeHoldMs; `stopped` ends the wait early, e.g. a session stop): the caller drops the next
// frame (exposed during the move). `line` (cap bytes, may be nullptr) gets the session.txt line.
bool nudgeHold(void (*idle)(), bool (*stopped)(), uint32_t frameMs, char *line, size_t cap);
// hw/Solve's task: the nudge is over (nullptr, or its error token: "nomotor", "noclock", "nosite", "altazlimit" turn the correction
// off for this run, others end guiding); moved false: nothing was sent (refunded); applied / haDeg: the move and the
// hour angle it was split at.
void nudgeDone(const char *error, bool moved, PolarError applied, double haDeg);

void stop(const char *error);  // any task, never waits: nullptr = idle (the user's stop), else failed with that token
bool running();                // any task, never waits (a flag kept at each unlock, false once stop() was called)
bool calibrating();            // any task, never waits: a calibration runs (hw/Optics refuses an optics change then)
// Any task, never waits: the camera's session job is automatic guiding's finder loop (queued, exposing or winding
// down; not while a calibration holds it). It never blocks the user's other work: a solve (Align, polar),
// autofocus or update does not count it as busy, and the guide task pauses it ("paused:busy") while that runs, so the
// loop ends and the job gets the camera (the job waits up to one loop frame and the RAW teardown for it).
bool autoLoop();
// Any task, never waits: a job that moves the mount at once (the ALT/AZ and polar solve kinds, Centre on target, a nudge)
// ends a guiding run before it is accepted: as a client's move (a Pause, posted also when no run is going: the hold starts
// again from it), and the loop task drops Iris's queued pulses (takeDrop, every pass, before the arbiter's tick).
void yieldNow();
bool takeDrop();
// Loop task (watchClient) and httpd (POST stop), never waits: a client command at submit for automatic guiding. Every
// class but None and TrackOn ends the run now (an owed stop: a calibration fails with core guideCmdError's token).
void command(GuideCmd c);
// Loop task, never waits: an :XU# reply as core guideXuMount reads it (Unknown: none came) and when its poll went out.
void mountState(XuMount m, uint32_t sentMs);

// hw/Solve's task, after every good plate solve (SolveResult's J2000 centre, rotDeg, scale, parity): the recalibrate
// hint of the camera position now (core guideRotated; the first solve after a calibration stores its baseline in NVS).
void solved(RaDec centre, double rotDeg, double scale, int parity);

esp_err_t getGuide(httpd_req_t *req);   // GET /api/guide (registered by http::begin())
// httpd task: GET /api/guide's body and its status line; nullptr when it could not be built, or (wait false) the
// guide task holds the state this moment (the push asks again next round).
const char *statusBody(char *out, size_t cap, bool wait = true);
esp_err_t postGuide(httpd_req_t *req);  // POST /api/guide
}  // namespace iris::guide
