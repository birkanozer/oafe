#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>

#include "core/Stack.hpp"

// Plate solving and polar alignment (the math is core/Solve). Its own low-priority task: the mount's position as the
// hint (:GR#/:GD# as the bridge's own commands through the arbiter, one at a time), one RAW exposure taken by the
// camera task (session::snapStars) or the last session frame's stars, the catalog around the hint from the card
// (cfg::kSolveCatalogPath), the search (core plateSolve), the result in JNow. The scale window comes from the optics
// (hw/Optics, core/Optics opticsSolveWindow); the scale and parity of a good solve
// are kept in NVS (with the optics scale of that time) and tried first while the optics stay the same.
// - POST /api/cam/solve (core/Solve solvePostVerdict):
//   {"exp":s,"gain":g,"radius":deg,"time":"YYYYMMDDTHHMMSSZ"[,"ra":deg,"dec":deg]} -> 202 {"ok":true};
//   {"source":"session",...} the last session frame (allowed while a session runs);
//   {"polar":true,"exp":..,"lat":..,"lon":..,"time":..[,"angle":deg]} polar alignment: solve, turn RA by angle
//   (:MXr through the arbiter), wait for the move (the bridge's :XU# poll), solve again, the RA axis against the pole;
//   {"polar":true,"refresh":true,...} one more solve after turning the knobs (the axis follows the frame; DEC must not
//   have moved); {"alt":true,"run":n} -> 202: Correct ALT (:MAL by the polar result's ALT error, at most
//   cfg::kPolarAltMaxArcmin) once per polar result n (status "polarRun"); {"sync":true} -> 202: syncs the Robin to
//   the last solve (:Sr, :Sd, :CM#, each after the previous reply) unless the mount moved since (a client's move or
//   STOP, or :GR/:GD off by more than cfg::kSolveSyncMoveArcmin: "sync":"failed","syncError":"moved"); {"stop":true}
//   -> 200. 400 invalid, 403 origin, 409 {"error":"busy"} (a solve, session, capture, format or autofocus) /
//   {"error":"nosolve"} (sync with nothing solved) / {"error":"nopolar"} (refresh or alt before a polar result) /
//   {"error":"altused"} (alt already sent for that result, or an older one), 503 {"error":"nocam"|"nocard"|
//   "nocatalog"}. The polar RA turn first reads the RA axis (:GX#, :XGT#) and turns the other way, or fails with
//   "limit", when the turn would pass cfg::kRaPhysicalLimitH - cfg::kPolarLimitGuardH from home.
// - GET /api/cam/solve -> core/Solve solveStatusJson.
// A STOP from any client (main.cpp: Arbiter::stops) ends a run: state failed, error "stopped". A client's move or STOP
// (Arbiter::interventions) drops the last solve (no Sync to it).
namespace bridge::solve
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
};
bool takeExposure(Exposure &e);
void exposureDone(uint32_t seq, const Star *stars, int n, const char *error);
bool stopRequested();  // any task (the camera task polls it while waiting for frames)
// Loop task, every pass: true once when the RA turn must halt now (panel Stop, timeout, a failed step): the caller
// writes :Q# at once (Arbiter::submit, outside the idle gate).
bool takeStop();
void noteInterventions(uint32_t n);  // loop task, every pass: Arbiter::interventions()

// Loop task: the bridge's own command this module wants sent (one at a time), and its reply. noReply(): the arbiter
// went idle without delivering one (reply cap).
size_t nextCommand(char *out, size_t cap);
void onReply(const char *p, size_t n);
void noReply();
// The polar run's "stopped yet?" reads the bridge's one :XU# poll (main.cpp), never an :XU# of its own: wantsXu() while
// the task waits, onXu() with that poll's reply (nullptr: lost).
bool wantsXu();
void onXu(const char *p, size_t n);

esp_err_t getSolve(httpd_req_t *req);
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/cam/solve's body, its status line
esp_err_t postSolve(httpd_req_t *req);
}  // namespace bridge::solve
