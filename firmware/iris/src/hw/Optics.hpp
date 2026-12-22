#pragma once

#include <esp_http_server.h>

#include "core/Optics.hpp"

// The optics settings (core/Optics) in NVS, shared by the httpd, solve, guide, camera and stack tasks.
// - GET /api/optics -> core/Optics opticsJson (telescope, lists, presets with their camera position, the active one's
//   scale, field, exit pupil, warnings, "position"; "busy" while the scale is in use).
// - POST /api/optics core/Optics opticsApply body -> 200 the same body as GET; 400 {"error":"invalid"}, 409
//   {"error":"full"|"notel"|"dup"|"prime"|"nopreset"|"inuse"}, 403 origin. "inuse": the change would move the pixel
//   scale or the camera position while an imaging session, a solve or a guide calibration runs (automatic guiding just
//   stops for it and starts again with the new position's calibration). The NVS write runs in a short task of its own
//   (never httpd's or the loop's). NVS layout "OPT7"; an "OPT6" copy (up to v0.24.0-beta.2) gets no finder aperture, an "OPT5" copy (up to v0.24.0-beta.1) gets the telescope type mirror, an "OPT4" copy (v0.21, v0.22 betas) gets the location setting Off, an "OPT3" copy (presets without a position, v0.20) gets every
//   preset on the eyepiece, an "OPT2" copy (one eyepiece / Barlow selection) becomes the first preset; both are stored
//   again in the new layout at boot.
namespace iris::optics
{
bool begin();      // setup(): loads the NVS copy (defaults when none or invalid)
// Optics is ~560 bytes: tasks with small stacks use scale() / whiteBalance() or the copy into their own (static) one.
Optics get();               // any task: a copy
void get(Optics &out);      // any task: a copy into out
double scale();             // any task: the active preset's pixel scale, arcsec/px (0 with none); no copy
bool finder();              // any task: the camera position is the finder (core/Optics opticsFinder); no copy
void whiteBalance(float &r, float &b);  // any task: the stack JPEG gains (both 0 = automatic)
uint8_t location();         // any task: the location setting (core/Optics kLocOff..kLocExact); no copy
esp_err_t getOptics(httpd_req_t *req);
esp_err_t postOptics(httpd_req_t *req);
}  // namespace iris::optics
