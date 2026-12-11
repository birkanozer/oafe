#pragma once

#include <esp_http_server.h>

#include <cstdint>

// Autofocus (the math is core/Autofocus). Its own task sweeps the focus motor (hw/Focus) from pos-range/2 to
// pos+range/2 (clamped to 0..max) every `step`, takes one live view frame per position from the camera task
// (cam::grabJpeg), decodes its centre crop (cfg::kAfCrop, full resolution) to gray with the ROM JPEG decoder, measures
// the brightest star's HFD, fits the V-curve and moves to its vertex. Every sample and every final move are approached
// upward from cfg::kAfBacklash (or the focus backlash setting, when larger) below, so the gear backlash is always taken
// up the same way.
// - Ends: done (at the best position), or failed with "nostar" / "saturated" / "nominimum" / "frame" (no frame, or the
//   frame size changed mid-run): back to the start position; "stopped" (:Q#, :FQ#, the LCD's focus STOP,
//   POST /api/focus {"stop":true} or {"stop":true} here) or "interrupted" (another focus move, or a move that did not
//   end): no more moves.
// - POST /api/focus/auto {"start":true,"range":n,"step":n} -> 202 {"ok":true}; range and/or step left out: Auto (core
//   afAutoFill: from the focal ratio at the focuser, core/Optics opticsFocusRatio, and the focus mm settings); "lease":true:
//   the 202 carries "run":n and the run stops when no GET /api/focus/auto?run=n came for cfg::kRunLeaseMs (tick); {"stop":true} -> 200 {"ok":true} (no
//   run: nothing to do). Else {"ok":false,"error":...}: 400 "invalid" (body, or fewer than cfg::kAfMinSamples / more
//   than cfg::kAfMaxSamples positions after the clamp), 403 host/origin, 409 "busy" (a run, or the focus moving),
//   503 "off" (focus not on the bridge) / "nocam" (camera not ready).
// - GET /api/focus/auto -> core/Autofocus afStatusJson: {"state":"idle|running|done|failed","samples":[[pos,hfd],...],
//   "best":n|null[,"error":"..."]}, samples being the positions where a star was measured.
namespace bridge::autofocus
{
bool begin();   // setup(), only when focus::begin() succeeded; false = not started (the routes answer 503 off)
void stop();    // any task: ends a run with "stopped" and halts the motor; nothing when no run
bool running();  // any task: a run is in progress (main's update-quiet check)
void tick(uint32_t now);  // loop task, every pass: a "lease":true run nobody read for cfg::kRunLeaseMs stops
void leaseLapse();        // loop task: a handover (net/Prime): a leased run stops at the next tick
esp_err_t getAuto(httpd_req_t *req);   // GET /api/focus/auto (registered by http::begin())
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/focus/auto's body, its status line
esp_err_t postAuto(httpd_req_t *req);  // POST /api/focus/auto
}  // namespace bridge::autofocus
