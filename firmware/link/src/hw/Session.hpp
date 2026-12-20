#pragma once

#include <esp_http_server.h>

#include "core/Nights.hpp"
#include "core/Session.hpp"
#include "core/Stack.hpp"

// Imaging sessions: long RAW exposures saved to the card as FITS, then stacked (core/Session, core/Stack, core/Fits).
// - POST /api/cam/session core/Session sessionPostVerdict body (custom, {"preset":true,...} or {"auto":true,...}) -> 202
//   {"ok":true,"id":"..."} ("id":"" for Auto: named once its exposure is locked; count 1 is the camera button's single
//   shot, a whole session of one frame); 409 {"error":"busy"}
//   (a session or its stacking, a format or autofocus runs), 503 {"error":"nocam"|"nocard"}, 400 invalid,
//   403 origin, 507 {"error":"space"} (count frames, the stack and a margin do not fit the card's free space), 503
//   {"error":"lowmem"} (core/MemBudget memNeedRaw: not enough memory on the Link; a RAW setup or session buffer that
//   finds no memory later ends the session with error "lowmem" too, as a stack does).
//   {"stop":true[,"stack":false]} -> 200 {"ok":true}: ends the exposures after the current frame is dropped; frames
//   on the card stay and are stacked unless "stack":false. While stacking, a stop ends the stack at its next strip or
//   frame: state "failed", error "stopped", no stack files (session.txt says so); POST /api/cam/stack redoes it.
// - GET /api/cam/session -> core/Session sessionStatusJson ("pair", "pairs", "gain" too while a dark run (hw/Darks) holds
//   the camera). A dark session that ends early (an error, a stop) makes no master dark. "mode" is the run's; Auto
//   shows state "metering" (settle and the probe frame), then "exp" turns to the locked exposure and "id"/"dir" appear.
//   "darkAdvice":{"exp","gain"} after an Auto, custom or unlisted preset light session that ended complete with no master dark on the
//   card (core/Session sessionDarkAdvice; the stack's own lookup, never a card read here).
// - Auto: after cfg::kSessionSettleMs at kAutoProbeExp, one probe frame (its median only: never a star list, the guider,
//   the stack's reference or a file), then core/Session sessionAutoLock, the locked setup, two frames dropped, the folder
//   and session.txt (mode, probe_exposure, probe_median, exposure_locked); a Cancel while metering leaves no folder.
//   A mount STOP does not end a session (any mode); Cancel keeps the frames taken.
// - POST /api/cam/stack {"dir":"OAFE/NIGHTS/<night>/<RAWS|DARKRUNS>/<run>" or "OAFE/DARKS/RUNS/<run>"} -> 202: stacks
//   that run's frames again (a binned run: pass 1 refits k, sigma, stars and alignment from the files; a full-resolution
//   run fails "oldrun"; a dark run makes the master, as its session would, when its text has the run's bias= line);
//   503 {"error":"lowmem"} (memNeedStack).
// Each run has its folder in the nights tree, a dark run in OAFE/DARKS/RUNS (core/Nights, core/Session sessionDir), named <base>: frames <base>_001.fits...,
// <base>.fits (a dark run: the master OAFE/DARKS/<exp>s_x<gain>_b2ispB_notemp.fits and its .txt), the stacked JPEG in the night's
// STACKED/<base>.jpg (a dark run: <base>.jpg in its folder; nights::stackJpg), <base>.txt (key=value head, the
// log, end keys); an old-form folder keeps 0001.fits, stack.*, session.txt (nights::runFile). Its UTC time: the phone's, else the Link's clock (SNTP), else NODATE with an S number.
// - The files (GET /api/cam/file, /api/files, /api/images): net/Files, whose worker starts with begin() here.
// The camera task runs the exposures (it owns the sensor: cam::run calls capture()); the frames go to the card as SD
// jobs (hw/Sd); a low-priority task stacks them afterwards. Live view and autofocus wait meanwhile.
namespace bridge::session
{
struct Job
{
    SessionStart req;
    char id[nights::kLeafMax];      // the run folder's name
    char dir[nights::kRunDirMax];   // the run folder (card-relative)
    bool loop = false;  // the autoguider's exposure loop (req.exp, req.gain): nothing saved, frames to hw/Guide
    bool frame = false; // loop in its Frame loop form (hw/Frame): previews, the plate solver's stars
    uint32_t seq = 0;   // the S number of a run with no clock (NODATE); an Auto run is named with it after its lock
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
bool active();  // any task: the camera is busy with a session (queued or exposing), or a dark run holds it between pairs
bool busy();    // any task: active, or its frames are being stacked
bool stacking();  // any task: a stack is queued or running (a session's or a re-stack)
// Any task: an imaging session (not a loop), a dark run (between its pairs too) or a stack. It has the RAW DMA reserve
// and most of the heap: no outbound HTTPS beside it (bench t10: an update check during a dark run cost the reserve until
// a reboot); net/Update and hw/RobinUpdate refuse their checks ("session") or defer the background one.
bool imagingRun();
bool imaging(); // any task: an imaging session (not the guide loop) is queued or exposing
bool lightImaging();  // any task: imaging() and not a dark session (the frames automatic guiding guides from)
// any task: a sky test session (SessionStart::bench, m21) or a Moon run (m23) is queued or exposing: no automatic
// guiding or dither (GuideAutoIn::bench); still a light session for lightImaging()
bool unguidedImaging();
// Any task (hw/Guide: the httpd task for a calibration, the guide task for the finder's automatic loop): queues the
// autoguider's exposure loop as a session job (same interlocks: live view, autofocus, settings and sessions
// wait; POST /api/cam/session {"stop":true} ends it). False while busy().
bool startLoop(double exp, int gain, bool frame = false);
// Any task: the camera's job is the Frame loop (hw/Frame; queued or running).
bool frameLoop();
// Any task: another job holds the camera for a new user-started camera job (a solve or Centre exposure, the Frame
// loop): an imaging session, a dark run, a stack, or a guide loop that is not the finder's automatic one (that one
// yields: guide::autoLoop), or autofocus. The one rule every camera job's refusal reads.
bool cameraTaken();
// Any task: the stars of the Frame loop's last frame when that frame's exposure began at or after startedAfterMs
// (millis), else -1 (Centre on target waits for a frame exposed after its move and settle).
int frameStars(uint32_t startedAfterMs, Star *out, int max);
// Any task: POST /api/cam/session {"stop":true[,"stack":false]}'s stop (the exposures end after the current frame, the
// frames taken are stacked unless stack is false; while stacking it cancels the stack). Also hw/Guide after a nudge that
// never ended (tracking off: the frames would trail). `reason` is session.txt's end_reason: "cancel" (the page),
// "nudge" (the guide's halt); a static string.
void stop(bool stack, const char *reason);
// Any task: queues a session (the work of POST /api/cam/session after its body check): every refusal above, else the id
// of the new session in `id`. `chain`: the dark run (hold below) starts it; any other start is Busy while a run holds.
StartResult start(const SessionStart &q, bool chain, char *id, size_t idCap);
// Any task: whether `frames` frames, a stack and the margin fit the card's free space.
bool roomFor(int frames);
// A task that may wait on the card (sd::job; never the httpd task or the loop): whether a light session of `exp`
// (requested) x `gain` started now finds a master dark, as its own pick would (pickMaster with the step read now).
bool masterFor(double exp, int gain);
// Any task: the last session's run folder and name (as the camera task made them, a clash suffix included) and its
// stack's SKYERR ("" none, or not measured yet: a fresh start clears it). hw/Bench's end line and repeat read them.
struct LastRun
{
    char id[nights::kLeafMax];
    char dir[nights::kRunDirMax];
    char skyErr[12];
};
void lastRun(LastRun &out);
// The dark run (hw/Darks) claims the camera for all its pairs: holdBegin() false while a session or stack runs or a run
// holds (the finder's automatic guide loop does not count: it steps aside, the first pair's start waits for it); then busy() stays true until holdEnd(), also between one pair's end and the next one's start(chain = true).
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
void noteDie(float c);  // loop task only: the ESP32 die temperature (temperatureRead()) the masters record as OAFEDIE
bool fileBusy();  // any task: net/Files is sending, listing or deleting (a format and a Link reboot wait)
// Any task: true while an imaging session exposes (not the guide loop) or a stack runs, with its folder in `dir` ("" else).
// `dark` (optional): an exposing light session's master dark, "OAFE/DARKS/<exp>s_x<gain>_b2ispB_notemp.fits" ("" none), which its stack
// will read: net/Files refuses deleting it meanwhile.
bool writingTo(char *dir, size_t cap, bool &exposing, bool &stacking, char *dark = nullptr, size_t darkCap = 0);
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
// For Measure sky (hw/Solve's zenith run, m27). Camera task only, as snapStars: one light frame of exp x gain in the
// session mode (binned set B) with the light session's master pick, prep and k fit, calibrated as the sky meter
// calibrates a stored frame, into kSkyLumW x kSkyLumH luminance cells; nothing goes to the card (no file, no pointing,
// no time). Returns the star count (star-image px, brightest first) with `lum` (PSRAM, heap_caps_malloc: the caller
// frees it), or -1 with `error`: "nodark" (no master dark that matches: no frame taken), "lowmem", "card", "frame",
// "stopped" (stopped() is polled while waiting for frames and during the prep).
constexpr int kSkyLumW = 640, kSkyLumH = 474;
int skyShot(double exp, int gain, float *&lum, Star *out, int max, void (*idle)(), bool (*stopped)(), const char **error);
// Any task: the stars of the last frame of the running or last session (binned, brightest first), how many ms ago
// that frame came (0xFFFFFFFF and 0 stars: none since boot) and its size in sensor pixels (a binned session's
// 2560x1896, a Frame loop's 2556x1920), the frame core/Solve solveStarsFromBinned centres on.
int lastStars(Star *out, int max, uint32_t &ageMs, int &sensorW, int &sensorH);

esp_err_t getSession(httpd_req_t *req);
const char *statusBody(char *out, size_t cap);  // httpd task: GET /api/cam/session's body, its status line
esp_err_t postSession(httpd_req_t *req);
esp_err_t postStack(httpd_req_t *req);
}  // namespace bridge::session
