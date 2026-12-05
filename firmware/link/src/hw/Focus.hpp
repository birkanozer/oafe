#pragma once

#include <esp_http_server.h>

#include "core/FocusApi.hpp"

// The camera module's focus motor: a stock 28BYJ-48 on a ULN2003, IN1..IN4 on cfg::kFocusIn*Pin (docs/wiring.md).
// An esp_timer steps it (half steps, core/FocusStepper ramp), never the loop; a mutex guards the state, so port() may be
// used from any task (loop: LX200 responder and :XNF orders; httpd: /api/focus; autofocus). The position goes to NVS
// when a move ends or the counter is set (a low-priority task writes it, with the last direction and the backlash), not
// per step; the coils go low
// cfg::kFocusHoldMs after a move.
// - GET /api/focus -> {"pos":n,"moving":bool,"target":n,"max":n,"backlash":n,"turnSteps":n,"gear":x,"mmTurn":x,"perMm":x}
//   (half steps; moves stay within 0..max; the mm settings and half steps per mm, v0.20)
// - POST /api/focus, one of {"move":n} {"to":n} {"stop":true} {"zero":true} {"backlash":n}, or the mm settings
//   {"turnSteps":n,"gear":x,"mmTurn":x} (any of them, stored in NVS) -> 200 {"ok":true}, else
//   {"ok":false,"error":...}: 400 invalid, 403 host/origin, 503 off (cfg::kFocusOnBridge false or begin() failed).
namespace bridge::focus
{
bool begin();       // setup(): pins low, position from NVS, timer and NVS task; false = not started (port() does nothing)
FocusPort &port();  // thread-safe
// How many times the counter was set to 0 since boot (POST /api/focus {"zero":true}, :FP0#, the LCD's Set Focus home):
// the loop reports a client's zero to the Drive with :XNZ# (its Focus home flag, v0.20). Any task.
uint32_t zeroCount();

// For autofocus (its own task). moveTo/position: any task. waitStopped blocks (polls every 10 ms): never call it from
// the loop or the httpd task. True once the motor is at rest, false on timeout or when focus is off.
void moveTo(int32_t pos);  // absolute half steps, clamped to 0..cfg::kFocusMaxSteps
int32_t position();
bool waitStopped(uint32_t timeoutMs);
esp_err_t getFocus(httpd_req_t *req);   // GET /api/focus (registered by http::begin())
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/focus's body, its status line
esp_err_t postFocus(httpd_req_t *req);  // POST /api/focus
}  // namespace bridge::focus
