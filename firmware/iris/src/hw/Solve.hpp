#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>

#include "core/Bench.hpp"
#include "core/Frame.hpp"
#include "core/Guide.hpp"
#include "core/Photometry.hpp"
#include "core/Solve.hpp"
#include "core/Stack.hpp"

// Plate solving and polar alignment (the math is core/Solve). Its own low-priority task: the mount's position as the
// hint (:GR#/:GD# as Iris's own commands through the arbiter, one at a time), one RAW exposure taken by the
// camera task (session::snapStars) or the last session frame's stars, the catalog around the hint from the card
// (cfg::kSolveCatalogPath), the search (core plateSolve), the result in JNow. The scale window comes from the optics
// (hw/Optics, core/Optics opticsSolveWindow); the scale and parity of a good solve
// are kept in NVS (with the optics scale of that time) and tried first while the optics stay the same.
// - POST /api/cam/solve (core/Solve solvePostVerdict):
//   {"exp":s,"gain":g,"radius":deg,"time":"YYYYMMDDTHHMMSSZ"[,"ra":deg,"dec":deg]} -> 202 {"ok":true};
//   {"source":"session",...} the last session frame (allowed while a session runs);
//   {"polar":true,"exp":..,"lat":..,"lon":..,"time":..[,"angle":deg]} polar alignment: solve, turn RA by angle
//   (:MXr through the arbiter), wait for the move (Iris's :XU# poll), solve again, the RA axis against the pole;
//   {"polar":true,"refresh":true,...} one more solve after turning the knobs (the axis follows the frame; DEC must not
//   have moved); {"alt":true,"run":n} -> 202: Correct ALT (:MAL by the polar result's ALT error, at most
//   cfg::kPolarAltMaxArcmin) once per polar result n (status "polarRun", "altDone"); {"az":true,"run":n} -> 202:
//   Correct AZ the same way (:MAZ by the AZ error as AZ-axis arcmin, core/Solve lxBuildMaz and its kMazRightSign, at
//   most cfg::kPolarAzMaxArcmin; "azDone"); both read :XU# first and wait until the motor stopped (state "moving",
//   then "done" or "failed" with "nomotor": not fitted or its driver failed, "altazlimit": Motus refused a move
//   (its AZ/ALT software limit, read from :XU# field 14 after the move: :MAL/:MAZ are silent), "busy": the mount moves, "lcd":
//   Motus's LCD runs a move (:XU# field 21; the same reason ends a polar, align or Centre run, also from a refused ":MS#" reply
//   "1LCD in use#"; no :Q# follows, the move is the LCD's), "moved": a client
//   moved or stopped the mount since the POST, "stopped", "move": timeout, "nomount": no parsable :XU# reply, also every
//   time with a Motus built with USE_LCD_UI 0, whose :XU# is "#"); a refusal that sent nothing leaves altDone / azDone
//   false (the button may go again); {"polar":true,"auto":true,... as polar} the automatic loop (the mount must track:
//   "notracking" at the start; an LCD STOP, tracking off, ends it "stopped" at the next move; a client's move or STOP
//   since the start ends it "moved"): the polar run, then up to
//   cfg::kPolarLoopRounds rounds of Correct ALT + AZ (status "polar":"correcting") and a refresh ("refresh"), "done"
//   once both errors are under cfg::kPolarLoopTargetArcmin, else "failed" with "rounds" (not there after the last
//   round) or "diverging" (the total error grew twice in a row: a motor sign may be wrong), plus "polarRound" (the
//   correction in progress, 0 = the first measurement) and "polarRounds"; {"sync":true} -> 202: syncs Motus to
//   the last solve (:Sr, :Sd, :CM#, each after the previous reply) unless the mount moved since (a client's move or
//   STOP, or :GR/:GD off by more than cfg::kSolveSyncMoveArcmin: "sync":"failed","syncError":"moved");
//   {"sync":true,"home":true}: the same, but sets home from the solve (Motus's :XHS: its step counters move; the
//   refusals "homerefused", "homefar", "homepole", "homebig", "homeside", "hometrack", "nohome" in
//   syncError); {"stop":true}
//   -> 200. 400 invalid, 403 origin, 409 {"error":"busy"} (a solve, session, format or autofocus) /
//   {"error":"nosolve"} (sync with nothing solved) / {"error":"nopolar"} (refresh or alt before a polar result) /
//   {"error":"altused"} / {"error":"azused"} (alt / az already sent for that result, or an older one), 503
//   {"error":"nocam"|"nocard"|
//   "nocatalog"}. The polar RA turn first reads the RA axis (:GX#, :XGT#) and turns the other way, or fails with
//   "limit", when the turn would pass cfg::kRaPhysicalLimitH - cfg::kPolarLimitGuardH from home.
//   {"polar":true,"auto":true,"align":true,... as polar} the automatic alignment (v0.20): the automatic loop, then
//   "polar":"homing" (Go home, :hF#, the mount tracking again at home), then "decturn" (:XCA1#, :MXd: DEC
//   cfg::kAlignDecTurnDeg off the pole, the way :XHS counts it), "homesolve" (a solve, then :XHS: "homeRa"/"homeDec",
//   the shifts in axis arcmin; its refusals as the Sync's), then "return" (Go home); a failure keeps its step in
//   "polarAt". Before its first RA turn, both Go homes, the DEC turn and :XHS it reads :XU# and needs Tracking with no
//   client move or STOP since the run began (core alignMoveGate: "trackoff" for the LCD's STOP, "moved"). "since":n (the
//   status "iv" the page read before its autofocus) refuses the POST with 409 "moved" when Arbiter::interventions moved
//   on, and the run counts from it. "exp"/"gain" left out: Auto exposure (core autoExposureNext; the status shows
//   "exp"/"gain" of the last frame). "lease":true: the 202 carries "run":n, and the run stops ("lease") when no
//   GET /api/cam/solve?run=n came for cfg::kRunLeaseMs (tick); other GETs and pushes do not renew it.
// - GET /api/cam/solve[?run=n] -> core/Solve solveStatusJson ("iv": the interventions count; ?run=n renews that run's
//   lease).
// A STOP from any client (main.cpp: Arbiter::stops) ends a run: state failed, error "stopped"; so does the LCD's STOP
// during a move Iris started while the mount tracked (:XU# state from tracking to idle; from idle it cannot be told
// from a normal end). A client's move or STOP (Arbiter::interventions) drops the last solve (no Sync to it).
namespace iris::solve
{
bool begin();  // setup(): loads the NVS hints, starts the task
bool busy();   // any task: a run is going (exposing, solving or moving)
void stop();   // any task: ends a run at its next check; nothing when idle

// Camera task: a wanted exposure (then the camera task runs session::snapStars and calls exposureDone).
struct Exposure
{
    double exp;
    int gain;
    uint32_t seq;  // handed back to exposureDone (a frame for a stopped solve is never taken by the next one)
    bool sky = false;  // Measure sky's frame (session::skyShot) instead of a RAW solve frame
};
bool takeExposure(Exposure &e);
// lum: a sky frame's luminance cells (PSRAM), owned by the solve task from here (freed here when nobody waits for it).
void exposureDone(uint32_t seq, const Star *stars, int n, const char *error, double satPct, float *lum = nullptr);
bool stopRequested();  // any task (the camera task polls it while waiting for frames)

// The sky meter (m18; hw/Session's stack task, before a light session's stack): one session frame solved and measured
// in the solve task (core/Photometry), quietly: the solve status and its last solve stay as they are. The hint is the
// frame's pointing, else the mount's (:GR#/:GD#). Blocks until the run ends; cancel() (polled) stops it. Returns
// nullptr with `out` filled, or the solver's error: "busy" (a run is going; a run asked meanwhile is refused "busy"),
// "stars", "nomount", "nocatalog", "catalog", "catstars", "lowmem", "nomatch", "stopped".
struct SkyAsk
{
    const Star *stars;  // the frame's stars, star-image px of the binned frame (its luminance grid)
    int nStars;
    const float *lum;  // lumW x lumH luminance cells (core/Photometry PhotIn.lum)
    int lumW, lumH;
    float expS;
    bool darkSubtracted;
    bool hasHint;
    RaDec hint;    // J2000
    double jd;     // the frame's time (UT), <= 0 none
    bool hasSite;  // lat / lon (east positive) known: the altitude, the Moon and twilight flags
    double lat, lon;
};
struct SkyGot
{
    PhotResult phot;
    double altDeg;       // NaN without site or clock
    int pairs;           // the solve's matched pairs
    float pairRmsCells;  // their distance to the projected catalog star, luminance cells (rms)
    int catStars;        // catalog stars handed to the photometry
    unsigned stackLeft;  // the solve task's stack high-water mark after it, bytes
};
// untilMs: a millis() deadline; past it the run is stopped as well ("stopped").
const char *sky(const SkyAsk &a, SkyGot &out, bool (*cancel)(), uint32_t untilMs);
const char *skyCheck();  // nullptr, or why sky() would refuse at once: "noscale" (no pixel scale), "nocatalog"
// Any task (hw/Guide, from the camera task between frames): the guider's polar nudge (core/Guide DriftNudge, its cap
// clamped to cfg::kGuideNudgeMaxArcmin here too). The task reads :XGL#, :GR#, :Gt# for the hour angle and latitude and
// moves only while guiding runs, the mount tracks with its clock set and no client moved it since this call. False
// when a run is going (nothing queued). The result goes to guide::nudgeDone.
bool nudge(const DriftNudge &n);
// Loop task, every pass: true once when the RA turn must halt now (panel Stop, timeout, a failed step): the caller
// writes :Q# at once (Arbiter::submit, outside the idle gate).
bool takeStop();
void noteInterventions(uint32_t n);  // loop task, every pass: Arbiter::interventions()
// Loop task, at every :XU# reply before onXu(): core MotusStops::count(). Every :XU# a job reads after its start that
// shows a higher count ends its next gate or move wait "stopped" / "trackoff" (an LCD STOP the tracking state may hide).
void noteMotusStops(uint32_t n);
// Loop task, at every :XU# reply before onXu(): core LcdStarts::count() (Motus's LCD-move starts, field 22). A job
// snapshots it at its start; a read that shows lcd=1 or a higher count ends its next gate or wait "lcd" (no :Q#).
void noteLcdStarts(uint32_t n);
// Any task: the last solve's or Centre round's frame centre (J2000), its age, whether a client moved or stopped the mount
// since (Arbiter::interventions) and a Centre's end (core/Bench LastFix, benchPointed). An Iris move after it (a Centre
// GoTo, the polar turn, a nudge: any motion command of this task) drops it; the sky meter never sets it.
void lastFix(LastFix &out);
uint32_t interventions();  // any task: Arbiter::interventions as the loop last noted it
void tick(uint32_t now);  // loop task, every pass: a "lease":true run nobody read for cfg::kRunLeaseMs stops ("lease")
void leaseLapse();        // loop task: a handover (net/Prime): a leased run stops at the next tick, as if its phone left

// Loop task: Iris's own command this module wants sent (one at a time), and its reply. noReply(): the arbiter
// went idle without delivering one (reply cap).
size_t nextCommand(char *out, size_t cap);
void onReply(const char *p, size_t n);
void noReply();
// The polar run's "stopped yet?" reads Iris's one :XU# poll (main.cpp), never an :XU# of its own: wantsXu() while
// the task waits, onXu() with that poll's reply (nullptr: lost).
bool wantsXu();
void onXu(const char *p, size_t n);

// ---- Framing (hw/Frame; core/Frame) ----
// Centre on target runs here (core/Frame centreRun): the target (given, else the mount's :Gr#/:Gd#, Iris's own last
// Centre aim read back as its target: core centreTargetOf), then rounds of a solve (the Frame loop's next frame exposed
// after the last move and settle while it runs, else a RAW exposure with Auto exposure), and when off by more than
// cfg::kCentreTolArcmin a GoTo in the mount's own coordinates by the offset (:Sr, :Sd, :MS#: no Sync, Motus's GoTo
// handles the hemisphere and the pier side), at most cfg::kCentreRounds, "diverging" when the offset grew, "far" over
// cfg::kCentreMaxDeg. Before every move a fresh :XU# must show it tracking with no client move or STOP since the POST
// (core alignMoveGate: "trackoff", "moved"); guiding pauses (guide::yieldNow); after :MS# the wait as after the polar
// turn (waitStill; the LCD's STOP: "stopped"; any other end but the normal one halts it with :Q#) and the settle time
// (hw/Guide settleMs). Every STOP ends it (stop()). Status: centreStatus.
// httpd task: a Centre from the page; nullptr when queued (run: its lease number when `lease`, else 0), else the refusal
// token with its HTTP status (409 busy and the optics' scale tokens, 503 nocam, nocard, nocatalog, lowmem).
const char *centrePage(bool hasTarget, double ra, double dec, const char *time, bool lease, uint32_t &run, int &status);
// Loop task, never waits: Iris's own Centre, source "goto" (after a GoTo: the settle first; the page's mark skips it
// "solar"/"typed"; "notarget", "nocatalog", the optics' scale tokens skip it in the task) or "keep" (Keep centred's drift
// solve: one move at most). No lease (no phone needs to be there). nullptr queued, else "busy".
// iv (optional): Arbiter::interventions at the GoTo's end; its moves need no client move since (default: now).
const char *centreAuto(const char *source, const FrameMark &mark, const uint32_t *iv = nullptr);
void centreSkip(const char *source, const char *why);  // any task: an automatic Centre skipped (the status says why)
// Any task: Keep centred is not guiding (off, paused by a move or a nudge): its next drift solve takes a new spot (the
// first "keep" Centre only solves and keeps the field's centre; later ones centre on it, one move at most).
void keepReset();
bool centring();     // any task: the running job is a Centre
// Any task: a GoTo end with Motus's target `tgt` (nullptr: unknown) is the running Centre's own (core centreOwnArrival).
bool ownArrival(const RaDec *tgt);
void centreStop();   // any task: ends a running Centre (nothing else)
// Any task: another GoTo ended while a Centre ran: that Centre ends without the halt its own move would owe (the
// mount already tracks at the other target; a :Q# would stop it and end guiding).
void centreDrop();
void centreStatus(CentreStatus &out, uint32_t &leasedRun);  // any task: the last Centre; leasedRun 0 unless a leased one runs
void renew(uint32_t run);  // httpd task: GET /api/cam/frame?centre=<run> renews that Centre's lease
// httpd task: a nudge (core frameNudgeCmd :XCM after a fresh :XU# shows idle or tracking; guiding pauses): nullptr
// queued, "busy" while a solve, a Centre or a guide calibration runs. stepError(): the last nudge's refusal (nullptr: none).
const char *step(int axis, int sign);
const char *stepError();

// ---- Measure sky (m27, plans/m27-sky-zenith/design.md; core/Zenith) ----
// A solve-task job (Kind::Zenith) run by the controlling phone with a lease: the mount goes near the zenith (hour angle
// -0.3 h, DEC = latitude; :XGL#, :Gt#, checked against the RA ring first: "limit" before any move), one light frame in
// the session mode at the longest Frame preset of x4 or less (session::skyShot through the camera task: the light
// session's master pick and k fit, nothing kept on the card; no master dark: "nodark", refused before any move), m18's photometry run
// inline in this task (runSky, the same 30 s budget; never through sky(), which would answer busy to its own job), its
// line appended to /OAC/NIGHTS/<night>/SKY.txt (core/Zenith zenithSkyLine; altitude by the location mode, no pointing,
// on the SD task), then back: a GoTo to the target the mount tracked at the start (:XU# fields 10-12) and Iris's
// Centre (skipped as the automatic one: "Centre after every GoTo" off, or at the finder), else Go home (:hF#). Its GoTos are Iris's own (ownArrival: no automatic Centre). The zenith GoTo may start from idle (zenithGate);
// the frame and every later move need the mount tracking with no client move or STOP since the POST (alignGate), except
// an idle arrival within 1 deg of the zenith (core/Zenith zenithIdleArrival: no frame, "notrack"; the return with
// zenithGate, no Centre while idle; farther: "trackoff", a STOP). Both GoTos wait up to cfg::kAlignHomeMs. Any STOP, a
// client's move or the lapsed lease ends it where the mount is (no return).
// - POST /api/sky/zenith {"lease":true,"time":"YYYYMMDDTHHMMSSZ"} -> 202 {"ok":true,"run":n} | 409 {"error":
//   "nolink"|"session"|"busy"|"parked"|"noclock"|"nosite"|"nohome"|"nocat"|optics scale tokens} | 503 nocard|nocam|lowmem |
//   400 invalid | 403 (a watcher). "noclock" also when neither the phone's time nor Iris's SNTP clock is there.
// - GET /api/sky/zenith[?run=n] -> core/Zenith zenithStatusJson (?run=n renews that run's lease).
esp_err_t getZenith(httpd_req_t *req);
esp_err_t postZenith(httpd_req_t *req);

// ---- The mount's load check (m20, plans/m20-mount-check/; core/MountCheck) ----
// Motus turns RA and DEC a few degrees and back and judges the motor load (:XKS / :XKR# / :XKP / :XKB#). Kind::Check starts
// it for the controlling phone, always leased (its GETs renew it), from idle or tracking with no client move or STOP
// since the POST (zenithGate); any STOP ends it. With the setting on, Align runs it as its last step, at home, and never
// fails by it. Every new result (:XKR# seq: ours, the LCD's after an :XU# state 3 ended, a tool's) is read between jobs, judged with
// the guider's DEC backlash and appended to /OAC/NIGHTS/<night>/MOUNT.txt; the list starts from the card's at boot. A Motus
// without :XK ("#", or silent twice) is not asked again until it restarts. The baseline's means are Motus's rows (:XCL50-53),
// read after each run and save and, while a page looks, every 10 s.
// - GET /api/mount/check -> core/MountCheck loadJson; push topic mchk the same without "runs".
//   "motus" null: not known yet. "baseErr":"refused": the last save was refused: by Motus, or it has a
//   newer run than at the POST, or a run or move was going.
// - POST {"start":1|2|3} | {"base":true} | {"auto":true|false}, each with "time":"YYYYMMDDTHHMMSSZ" if the phone likes (the
//   clock when Iris has no SNTP: without one a run gets no MOUNT.txt line) -> 202 {"ok":true} | 409 {"error":"busy"|
//   "moving"|"nocheck"|"refused"|"norun"|"notprime"} | 400 invalid. A start Motus refuses later shows in "last" ("why").
//   "norun": Motus's last run is no baseline (core loadSavable), or it is from before this boot and the page never got it.
bool loadChecking();   // any task: a check of ours is queued or runs (the job's, or Align's)
void loadCheckStop();  // any task: ends it (nothing else)
const char *checkBody(bool runs, char *out, size_t cap);  // httpd task: the GET body, its status line
esp_err_t getCheck(httpd_req_t *req);
esp_err_t postCheck(httpd_req_t *req);

// ---- The pointing model (m25, plans/archive/m25-pointing-model/design.md; core/Pointing) ----
// Points: every good solve but a session frame's, the mount tracking at the read (a fresh :XU#) and unmoved until the
// solve's end (no client move, a second :XPR# alike): Motus's raw position (:XPR#, read right after :GR/:GD) and the
// solved centre, for the active camera position. The task refits between jobs and sends the fit by itself (six :XPT,
// :XPA<epoch>,<sides>) when a term moved more than kPmPushArcsec or the sides changed, only with the mount idle or
// tracking and never during a job; Off and Clear send :XPC#, re-sent each pass until "1#". The points go with
// Motus's epoch change, a Motus reset, a refused :XPA, a camera position change, Clear and Iris's boot (which also
// sends :XPC# once Motus answers). A Motus whose :XU# has no pmEpoch (older) gets no :XP at all.
// - POST /api/cam/solve {"pm":"off"|"on"|"clear"} -> 200 (the controlling phone, as every POST here; any time, acted on
//   between jobs). Off lasts until Iris reboots.
// - GET /api/cam/solve: "pm" (core/Pointing pmBody) while Motus has the model.
void pointingXu(long epoch, int state);  // loop task, every :XU# reply: field 18 (-1 none) and the state
                                              // (the load check watches it too: a state 3 that ended)
void pointingMotusReset();               // loop task: Motus restarted (ClockSync::observeXu)
void pointingClear();                    // any task: the points go and Motus's model is cleared (Clear, position change)

esp_err_t getSolve(httpd_req_t *req);
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/cam/solve's body, its status line
esp_err_t postSolve(httpd_req_t *req);
}  // namespace iris::solve
