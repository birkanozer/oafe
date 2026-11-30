#pragma once

#include <esp_http_server.h>

#include "core/Session.hpp"

// Imaging sessions: long RAW exposures saved to the card as FITS, then stacked (core/Session, core/Stack, core/Fits).
// - POST /api/cam/session core/Session sessionPostVerdict body -> 202 {"ok":true,"id":"..."}; 409 {"error":"busy"}
//   (a session or its stacking, a capture, a format or autofocus runs), 503 {"error":"nocam"|"nocard"}, 400 invalid,
//   403 origin, 507 {"error":"space"} (count frames, the stack and a margin do not fit the card's free space).
//   {"stop":true[,"stack":false]} -> 200 {"ok":true}: ends the exposures after the current frame is dropped; frames
//   on the card stay and are stacked unless "stack":false. While stacking, a stop ends the stack at its next strip or
//   frame: state "failed", error "stopped", no stack files (session.txt says so); POST /api/cam/stack redoes it.
// - GET /api/cam/session -> core/Session sessionStatusJson.
// - POST /api/cam/stack {"id":"<id>"} -> 202: stacks that session's frames again (alignment from the files).
// - GET /api/cam/file?path=OAE/STACK/<id>_stack.jpg (or DCIM/...jpg) -> the JPEG; 400 path, 404, 409 while a session,
//   stacking, a capture write or a format runs, 413 over cfg::kCamFileMaxBytes (full-size DCIM captures: read the card).
// The camera task runs the exposures (it owns the sensor: cam::run calls capture()); the frames go to the card as SD
// jobs (hw/Sd); a low-priority task stacks them afterwards. Live view, captures and autofocus wait meanwhile.
namespace bridge::session
{
struct Job
{
    SessionStart req;
    char id[48];
};

bool begin();  // setup(): starts the stack task
bool active();  // any task: the camera is busy with a session (queued or exposing)
bool busy();    // any task: active, or its frames are being stacked
// Camera task only: a queued session, or false. Then capture(): the whole exposure run, between esp_camera_deinit of
// the live view setup and back (the caller re-inits it). idle() is called while waiting for a frame (live view
// refusals).
bool take(Job &job);
void capture(const Job &job, void (*idle)());

esp_err_t getSession(httpd_req_t *req);
esp_err_t postSession(httpd_req_t *req);
esp_err_t postStack(httpd_req_t *req);
esp_err_t getFile(httpd_req_t *req);
}  // namespace bridge::session
