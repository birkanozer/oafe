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
// - GET /api/cam/session -> core/Session sessionStatusJson ("pair", "pairs", "gain" too while a dark run (hw/Darks) holds
//   the camera). A dark session that ends early (an error, a stop) makes no master dark.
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

// Why start() refused (POST /api/cam/session: 409 busy, 503 nocam, 503 nocard, 507 space, 503 lowmem, 409 full).
enum class StartResult
{
    Ok,
    Busy,
    NoCam,
    NoCard,
    Space,
    LowMem,
    Full,
};

bool begin();  // setup(): starts the stack task
bool active();  // any task: the camera is busy with a session (queued or exposing)
bool busy();    // any task: active, or its frames are being stacked
bool imaging(); // any task: an imaging session (not the guide loop) is queued or exposing
// httpd task (hw/Guide): queues the autoguider's exposure loop as a session job (same interlocks: live view, captures,
// autofocus, settings and sessions wait; POST /api/cam/session {"stop":true} ends it). False while busy().
bool startLoop(double exp, int gain);
// Any task: POST /api/cam/session {"stop":true[,"stack":false]}'s stop (the exposures end after the current frame, the
// frames taken are stacked unless stack is false; while stacking it cancels the stack). Also hw/Guide after a nudge that
// never ended (tracking off: the frames would trail).
void stop(bool stack);
// Any task: queues a session (the work of POST /api/cam/session after its body check): every refusal above, else the id
// of the new session in `id`. `chain`: the dark run (hold below) starts it; any other start is Busy while a run holds.
StartResult start(const SessionStart &q, bool chain, char *id, size_t idCap);
// Any task: whether `frames` frames, a stack and the margin fit the card's free space.
bool roomFor(int frames);
// The dark run (hw/Darks) claims the camera for all its pairs: holdBegin() false while a session or stack runs or a run
// holds; then busy() stays true until holdEnd(), also between one pair's end and the next one's start(chain = true).
// holdAt() says which pair (1-based of `pairs`, at `gain`) the status shows. Any stop (POST /api/cam/session {"stop"},
// the page's Cancel) ends the running pair and sets holdCancelled(), which the run reads between pairs.
bool holdBegin();
void holdAt(int pair, int pairs, int gain);
void holdEnd();
bool holdCancelled();
bool pairBusy();  // any task: a session or its stack is queued or running (a hold alone does not count)
// Any task, once busy() is false for the pair: whether the last session made all its frames and its stack; else false
// with `error` (a fixed token).
bool lastDone(const char **error);
bool fileBusy();  // any task: net/Files is sending, listing or deleting (a format and a Link reboot wait)
// Any task: true while an imaging session exposes (not the guide loop) or a stack runs, with its id in `id` ("" else).
bool writingTo(char *id, size_t cap, bool &exposing, bool &stacking);
// Camera task only: a queued session, or false. Then capture(): the whole exposure run, between esp_camera_deinit of
// the live view setup and back (the caller re-inits it). idle() is called while waiting for a frame (live view
// refusals). Each frame's star-field offset goes to the autoguider (hw/Guide onFrame); a loop job runs the guide
// exposures instead (until hw/Guide loopContinue says no, or a stop).
bool take(Job &job);
// Camera task only, while the camera is not Ready (cam off, a failed init): a queued run (session, guide loop, dark
// pair) that start() queued just before can never be taken, so it ends here with `error` ("nocam") like any run that
// fails: its claim is released and the guide loop / dark run hear of it. false when none was queued.
bool refuseQueued(const char *error);
void capture(const Job &job, void (*idle)());

// For the plate solver (hw/Solve). Camera task only: one RAW exposure with the session setup (the caller deinits
// nothing: the live view setup is deinit here and the caller re-inits it, as after capture()), then the stars of its
// 4x4 binned luminance (core/Stack), brightest first. Returns the count, or -1 with `error` ("lowmem", "frame",
// "stopped"). stopped() is polled while waiting for frames. satPct: the frame's pixels at 250 ADU or more, percent (Auto
// exposure lowers the exposure on it).
int snapStars(double exp, int gain, Star *out, int max, void (*idle)(), bool (*stopped)(), const char **error,
              double *satPct);
// Any task: the stars of the last frame of the running or last session (binned, brightest first) and how many ms
// ago that frame came (0xFFFFFFFF and 0 stars: none since boot).
int lastStars(Star *out, int max, uint32_t &ageMs);

esp_err_t getSession(httpd_req_t *req);
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/cam/session's body, its status line
esp_err_t postSession(httpd_req_t *req);
esp_err_t postStack(httpd_req_t *req);
}  // namespace bridge::session
