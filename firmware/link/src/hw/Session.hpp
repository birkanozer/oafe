#pragma once

#include <esp_http_server.h>

#include "core/Session.hpp"
#include "core/Stack.hpp"

// Imaging sessions: long RAW exposures saved to the card as FITS, then stacked (core/Session, core/Stack, core/Fits).
// - POST /api/cam/session core/Session sessionPostVerdict body -> 202 {"ok":true,"id":"..."}; 409 {"error":"busy"}
//   (a session or its stacking, a capture, a format or autofocus runs), 503 {"error":"nocam"|"nocard"}, 400 invalid,
//   403 origin, 507 {"error":"space"} (count frames, the stack and a margin do not fit the card's free space), 503
//   {"error":"lowmem"} (core/MemBudget memNeedRaw: not enough memory on the Link; a RAW setup or session buffer that
//   finds no memory later ends the session with error "lowmem" too, as a stack does).
//   {"stop":true[,"stack":false]} -> 200 {"ok":true}: ends the exposures after the current frame is dropped; frames
//   on the card stay and are stacked unless "stack":false. While stacking, a stop ends the stack at its next strip or
//   frame: state "failed", error "stopped", no stack files (session.txt says so); POST /api/cam/stack redoes it.
// - GET /api/cam/session -> core/Session sessionStatusJson.
// - POST /api/cam/stack {"id":"<id>"} -> 202: stacks that session's frames again (alignment from the files); 503
//   {"error":"lowmem"} (memNeedStack).
// - The files (GET /api/cam/file, /api/files, /api/sessions): net/Files, whose worker starts with begin() here.
// The camera task runs the exposures (it owns the sensor: cam::run calls capture()); the frames go to the card as SD
// jobs (hw/Sd); a low-priority task stacks them afterwards. Live view, captures and autofocus wait meanwhile.
namespace bridge::session
{
struct Job
{
    SessionStart req;
    char id[48];
    bool loop = false;  // the autoguider's exposure loop (req.exp, req.gain): nothing saved, frames to hw/Guide
};

bool begin();  // setup(): starts the stack task
bool active();  // any task: the camera is busy with a session (queued or exposing)
bool busy();    // any task: active, or its frames are being stacked
bool imaging(); // any task: an imaging session (not the guide loop) is queued or exposing
// httpd task (hw/Guide): queues the autoguider's exposure loop as a session job (same interlocks: live view, captures,
// autofocus, settings and sessions wait; POST /api/cam/session {"stop":true} ends it). False while busy().
bool startLoop(double exp, int gain);
bool fileBusy();  // any task: net/Files is sending, listing or deleting (a format and a Link reboot wait)
// Any task: true while an imaging session exposes (not the guide loop) or a stack runs, with its id in `id` ("" else).
bool writingTo(char *id, size_t cap, bool &exposing, bool &stacking);
// Camera task only: a queued session, or false. Then capture(): the whole exposure run, between esp_camera_deinit of
// the live view setup and back (the caller re-inits it). idle() is called while waiting for a frame (live view
// refusals). Each frame's star-field offset goes to the autoguider (hw/Guide onFrame); a loop job runs the guide
// exposures instead (until hw/Guide loopContinue says no, or a stop).
bool take(Job &job);
void capture(const Job &job, void (*idle)());

// For the plate solver (hw/Solve). Camera task only: one RAW exposure with the session setup (the caller deinits
// nothing: the live view setup is deinit here and the caller re-inits it, as after capture()), then the stars of its
// 4x4 binned luminance (core/Stack), brightest first. Returns the count, or -1 with `error` ("lowmem", "frame",
// "stopped"). stopped() is polled while waiting for frames.
int snapStars(double exp, int gain, Star *out, int max, void (*idle)(), bool (*stopped)(), const char **error);
// Any task: the stars of the last frame of the running or last session (binned, brightest first) and how many ms
// ago that frame came (0xFFFFFFFF and 0 stars: none since boot).
int lastStars(Star *out, int max, uint32_t &ageMs);

esp_err_t getSession(httpd_req_t *req);
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/cam/session's body, its status line
esp_err_t postSession(httpd_req_t *req);
esp_err_t postStack(httpd_req_t *req);
}  // namespace bridge::session
