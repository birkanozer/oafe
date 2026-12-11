#pragma once

#include <esp_http_server.h>

#include <cstddef>
#include <cstdint>

#include "core/Stack.hpp"

// Framing (v0.21; the pure half is core/Frame): the Camera page's Frame view, Centre on target, the nudges, Keep centred
// and the automatic Centre after a GoTo.
// - The Frame loop is the guide loop job of hw/Session (session::startLoop with `frame`): short RAW exposures in the
//   camera task, each binned 4x4 (639x480), stretched (core/Stack's automatic stretch) and encoded as a grey JPEG into
//   one of two PSRAM buffers (kFrameJpegCap each, only while the loop runs; latest wins, a frame is skipped while the
//   page still reads the other buffer). It owns the camera like the guide loop: sessions, autofocus, solves,
//   dark frames and the Live view wait; a Live view request (a :81 stream request refused while the loop holds the camera
//   stamps cam::liveHeld) ends it ("live"; the page's next try gets the stream); at the finder it replaces
//   automatic guiding's own loop (the guider guides from its frames) and, when it ends, automatic guiding starts its loop
//   again. Its lease: no GET /api/cam/frame?run=<n> for cfg::kRunLeaseMs ends it ("lease").
// - Keep centred (default on with the loop): automatic guiding (hw/Guide) guides from the loop's frames at the eyepiece
//   too while no session runs (core/Guide GuideAutoIn::keep: the guider's corrections are guide pulses with the
//   eyepiece's calibration; none: off "nocal"), paused by every move as guiding is; every cfg::kKeepSolveMs a Centre of
//   one round from the loop's own stars (slow drift), on the mount's target.
// - Centre on target and the nudges are hw/Solve job kinds (solve::centre, solve::step): its LX200 commands one at a time
//   (Poll::Solve), every STOP ends them, a fresh :XU# gate before every move.
// - Automatic Centre after a GoTo: each :XU# reply (onXu) through core GotoWatch; at a GoTo's end (Slewing -> Tracking,
//   from any client or the LCD, or a client's GoTo shorter than one poll: the last target changed, a client :MS# accepted)
//   with "Centre after every GoTo" on and the camera on an eyepiece preset, a Centre with no lease (after the settle
//   time, solve task); skips with core autoCentreSkip's reason, then the solve task's ("solar",
//   "typed": the page's mark; "notarget", "nocatalog", the optics' scale tokens). A GoTo of the Link's own (a Centre
//   round) never counts; another GoTo ending while a Centre runs ends it, the automatic Centre follows (tick).
// GET /api/cam/frame[?run=n][&centre=m] -> core/Frame frameStatusJson (run renews the loop's lease, centre the leased
// Centre's; "star": the latest frame's brightest star and its SNR, "dist": the target's distance from centre on it); GET /api/cam/frame?img=1 -> the latest preview (image/jpeg, header X-Frame: <frame counter>), sent by a
// small task of its own off the httpd task (httpd_req_async_handler_begin, as net/Files; the request's own socket);
// 204 none yet or one is being sent; 503 busy when no async slot is free. Status "preview":"big" while the latest frame's
// JPEG did not fit cfg::kFrameJpegCap.
// POST /api/cam/frame core/Frame parseFramePost:
//   {"start":true[,"exp","gain","keep"]} -> 202 {"ok":true,"run":n} (a running loop takes the values the body names); 409 busy (a
//     session, its stack, dark frames, a solve, autofocus or a calibration), 409 live (a Live viewer holds the
//     camera), 503 nocam, 503 lowmem;
//   {"stop":true} -> 200; {"keep":bool} -> 200;
//   {"nudge":"ra+|ra-|dec+|dec-"} -> 202 (core frameNudgeCmd; the result in "nudge"); 409 rate (within cfg::kNudgeMinMs),
//     409 busy (a solve or Centre runs);
//   {"centre":true[,"ra","dec"][,"time"][,"lease":true]} -> 202 {"ok":true[,"run":m]}; the refusals of POST
//     /api/cam/solve (409 busy, 409 the optics' scale token, 503 nocam/nocard/nocatalog/lowmem);
//   {"centre":false} -> 200 (ends a Centre run); {"mark":"object|solar|typed","ra","dec"} -> 200 (the page's GoTo target).
//   400 invalid, 403 origin.
namespace bridge::frame
{
bool begin();  // setup(): the preview's send task

// Camera task (the loop job):
bool open();                           // the preview buffers; false: lowmem
void close(const char *error);         // the loop ended (nullptr: asked to); frees the buffers once no GET reads them
bool keepGoing();                      // the loop keeps exposing
void setup(double &exp, int &gain);    // the exposure and gain asked now
void preview(const uint16_t *bin);     // one binned frame (639x480): levels, JPEG

// Any task:
bool running();  // the Frame loop is asked for or runs
// Solve task (a page or automatic Centre's solve): the solved frame's stars (binned px) and the target on it (full-
// resolution px from the centre, core/Solve solvePixelOf) at scale "/px: each later frame's distance (core frameAimDist).
// Dropped by another GoTo or Sync (the :XU# last target changed, not by a Centre's own GoTo) and by an optics scale change.
// epoch: aimEpoch() when that solve started; a drop since (core AimEpoch) leaves the reference off.
uint32_t aimEpoch();
void aim(const Star *ref, int n, double x, double y, double scale, uint32_t epoch);
bool keep();     // Keep centred is on, the loop runs and the camera sits on an eyepiece (hw/Guide)

// Loop task:
// every :XU# poll reply (nullptr: lost), Arbiter::interventions and Arbiter::gotos (accepted client :MS#) now
void onXu(const char *p, size_t n, uint32_t iv, uint32_t gotos);
void tick(uint32_t now);
void leaseLapse();  // loop task: a handover (net/Prime): the loop's lease runs out at the next tick, as if its phone left

esp_err_t getFrame(httpd_req_t *req);
esp_err_t postFrame(httpd_req_t *req);
}  // namespace bridge::frame
