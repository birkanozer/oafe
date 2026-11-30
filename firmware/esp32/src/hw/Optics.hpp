#pragma once

#include <esp_http_server.h>

#include "core/Optics.hpp"

// The optics settings (core/Optics) in NVS, shared by the httpd, solve, guide, camera and stack tasks.
// - GET /api/optics -> core/Optics opticsJson (telescope, lists, presets, the active one's scale, field, exit pupil,
//   warnings; "busy" while the scale is in use).
// - POST /api/optics core/Optics opticsApply body -> 200 the same body as GET; 400 {"error":"invalid"}, 409
//   {"error":"full"|"notel"|"dup"|"prime"|"nopreset"|"inuse"}, 403 origin. "inuse": the change would move the pixel
//   scale while a session (or the guide loop), a solve or guiding runs. The NVS write runs in a short task of its own
//   (never httpd's or the loop's). NVS layout "OPT3"; an "OPT2" copy (one eyepiece / Barlow selection) becomes the
//   first preset at boot and is stored again in the new layout.
namespace bridge::optics
{
bool begin();      // setup(): loads the NVS copy (defaults when none or invalid)
// Optics is ~560 bytes: tasks with small stacks use scale() / whiteBalance() or the copy into their own (static) one.
Optics get();               // any task: a copy
void get(Optics &out);      // any task: a copy into out
double scale();             // any task: the active preset's pixel scale, arcsec/px (0 with none); no copy
void whiteBalance(float &r, float &b);  // any task: the stack JPEG gains (both 0 = automatic)
esp_err_t getOptics(httpd_req_t *req);
esp_err_t postOptics(httpd_req_t *req);
}  // namespace bridge::optics
