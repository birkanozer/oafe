#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Guide.hpp"
#include "core/Jpeg.hpp"
#include "core/Solve.hpp"
#include "core/Stack.hpp"

// Framing on the Link (v0.21), the pure half (hw/Frame, hw/Solve run it): the Frame loop's preview (histogram, the
// automatic stretch, the binned grey JPEG), Centre on target (its rounds, the aim of each move, the offset for the
// overlay), the nudges, Keep centred's state and drift-solve timer, the automatic Centre after a GoTo (the GoTo end in
// :XU#, its skip rules, the page's target mark) and the /api/cam/frame bodies.
namespace bridge
{
// ---- The preview: the 4x4 binned luminance of the 2556x1920 RAW frame (core/Stack), one value = the sum of 16 ADU ----
constexpr int kFrameW        = 2556 / kStackBin;  // 639
constexpr int kFrameH        = 1920 / kStackBin;  // 480
constexpr int kFrameHistBins = 64;
constexpr int kFrameBinMax   = 4095;  // 16 x 255 = 4080 fits: one histogram bin per value
struct FrameLevels
{
    Stretch stretch;               // core/Stack's automatic stretch (ADU * 256 = binned value * 16)
    uint16_t hist[kFrameHistBins]; // 64 bins over 0..255 ADU (the mean of a 4x4 block), scaled so the fullest is 1000
    float black;                   // the stretch's black and white points, ADU (0..255)
    float white;
};
// scratch: 4096 counters (the caller's buffer: PSRAM on the Link, never a 16 KB internal block per frame).
FrameLevels frameLevels(const uint16_t *bin, size_t n, uint32_t *scratch);
void frameStretchLut(const Stretch &s, uint8_t *lut);  // 4096 entries: lut[b] = the stretched 8-bit grey of binned b
// The preview JPEG of a w x h binned image through lut (grey, as RGB rows into JpegWriter): `strip` holds 8 RGB rows
// (w * 24 bytes), `stage` the writer's output buffer (stageCap >= 64). The JPEG goes to out; its length, or 0 when it
// does not fit `cap` (the frame is skipped, the next one tries again).
size_t frameJpeg(const uint16_t *bin, int w, int h, const uint8_t *lut, int quality, uint8_t *strip, uint8_t *stage,
                 size_t stageCap, JpegWriter &jw, uint8_t *out, size_t cap);

// ---- Guide view (the finder): the frame's brightest star boxed with its SNR ----
// The star's 5x5 sum above the local background over that background's noise in the same aperture: (sum - 25 median) /
// (5 sigma), median and sigma (1.4826 MAD, at least 1) of the ring between the 7x7 and 11x11 boxes around it. 0 when the
// 11x11 box leaves the image. bin: the 4x4 binned frame (w x h); x, y binned pixels (core/Stack Star).
float frameStarSnr(const uint16_t *bin, int w, int h, float x, float y);

// ---- The target's distance from centre on every frame ----
// A Centre's solve (the page's or the automatic one after a GoTo, not Keep centred's: its target is the spot it holds)
// puts the target on that frame: its pixel there (core/Solve solvePixelOf) and that frame's stars. Each later frame's
// stars move it by the field's shift (core/Stack stackOffset, tolerance 1.5 binned px), measured on the sky, so nudges,
// guiding, drift and Keep centred's moves all count; a shift counts only when at least 3 pairs, and half the smaller
// list, agree (else no distance for that frame).
struct FrameAim
{
    bool on = false;
    Star ref[kSolveMaxImg]{};  // the solved frame's stars, binned px
    int n        = 0;
    double x     = 0;  // the target on the solved frame, full-resolution px from the frame centre (solveStarsFromBinned's)
    double y     = 0;
    double scale = 0;  // arcsec per full-resolution px
};
// The target's distance from the frame centre on the frame with stars cur, arcmin; false: none (see above).
bool frameAimDist(const FrameAim &a, const Star *cur, int n, double &arcmin);

// The target reference's epoch: every drop (another GoTo or Sync, other optics) bumps it; a Centre takes it when its
// solve starts and arms the reference only if it is unchanged, so a drop during the solve is never undone by it.
struct AimEpoch
{
    uint32_t n = 0;
    void drop() { ++n; }
    bool fresh(uint32_t taken) const { return taken == n; }
};

// ---- Centre on target ----
// After each solve: Done (within tolArcmin), Move (round counts up: the move about to go), Rounds (maxRounds moves made
// and still off), Diverging (the offset grew by more than kCentreGrowArcmin since the last move, the solver's noise
// allowed: a wrong match or target never gets more rounds), Far
// (over maxArcmin, or not finite: no move).
constexpr double kCentreGrowArcmin = 0.2;
enum class CentreStep : uint8_t
{
    Done,
    Move,
    Rounds,
    Diverging,
    Far,
};
struct CentreLoop
{
    int round   = 0;   // moves made (the one about to go included)
    double last = -1;  // the offset before the last move, arcmin (-1: none yet)
};
CentreStep centreNext(CentreLoop &s, double offArcmin, double tolArcmin, int maxRounds, double maxArcmin);
const char *centreStepError(CentreStep s);  // "rounds" "diverging" "far"; nullptr for Done and Move
// Where the frame centre is against the target: the separation (arcmin) and the target's position angle seen from the
// centre (deg, north through east, 0..360). The page turns it onto the image with the solve's "rot".
void centreOffset(RaDec centre, RaDec target, double &arcmin, double &paDeg);
// The GoTo that puts the target in the middle, in the mount's own coordinates: where the mount says it points plus the
// target's offset from the solved centre (no Sync: the Drive's model is left alone; its GoTo handles the hemisphere and
// the side of the pier). RA 0..360, DEC clamped to +-90.
RaDec centreAim(RaDec mount, RaDec solved, RaDec target);
// The Link's own Centre GoTos change the Drive's target (:Gr/:Gd) to the aim: a later Centre that reads the target back
// gets the true one. read: :Gr/:Gd now; sent: the last aim the Link sent, target: the target it centred on.
struct CentreMemo
{
    bool on = false;
    RaDec sent{};
    RaDec target{};
};
RaDec centreTargetOf(RaDec read, const CentreMemo &m);  // m.target when read is within 20" of m.sent (:Gr is 1 s of RA)

// The status of the last Centre (manual, automatic, Keep centred's drift solve) or automatic skip.
struct CentreStatus
{
    const char *state = "idle";  // idle exposing solving moving settling done failed skipped
    const char *error = nullptr; // a token (failed, skipped)
    const char *source = "page"; // "page" (POST), "goto" (the automatic Centre after a GoTo), "keep" (Keep centred's drift solve)
    int round         = 0;       // moves made
    int rounds        = 0;       // its most moves
    uint32_t seq      = 0;       // counts runs and skips: a new value is a new event (the page's Arrived card)
    bool hasOff       = false;   // the last solve's offset from the target
    double off        = 0;       // arcmin
    double pa         = 0;       // deg
    double rot        = 0;       // the solve's image rotation, deg (core/Solve SolveResult rotDeg, of date)
};

// One Centre run (hw/Solve implements the port in its task): solve, compare, gate, move, until centreNext says Done or
// stop. Every move needs gate() first (core/Solve alignMoveGate on a fresh :XU#: tracking, no client move or STOP since
// the run began); a stop ends it before the next solve or move. Returns nullptr (centred) or the error token; `st` keeps
// the round and the last offset (status() is called at each stage).
struct CentrePort
{
    // A solve of a frame exposed after the last move and its settle: the frame centre (JNow), where the mount said it
    // pointed then (:GR/:GD), the image rotation. nullptr or the solve's error token.
    virtual const char *solve(RaDec &centre, RaDec &mount, double &rot) = 0;
    virtual const char *gate() = 0;           // before each move: nullptr = go
    virtual const char *move(RaDec aim) = 0;  // the GoTo to `aim`, its end and the settle; nullptr or a token
    virtual bool stopped() = 0;
    virtual void status(const CentreStatus &) {}
    virtual ~CentrePort() = default;
};
const char *centreRun(CentrePort &p, RaDec target, int maxRounds, CentreStatus &st);

// ---- Nudges ----
// "ra+" "ra-" "dec+" "dec-": axis 0 RA, 1 DEC; sign +1/-1. False otherwise.
bool frameNudgeParse(const char *s, int &axis, int &sign);
// ":XCM<axis>,<+-arcsec>,0#" (move by an angle at the Guide rate, docs/lx200-extensions.md): the pad's signs, RA + = the
// direction RA increases = east = :Me# (root CLAUDE.md 2026-12-05), DEC + = :Mn#. 0 when cap is short.
size_t frameNudgeCmd(int axis, int sign, int arcsec, char *out, size_t cap);
// The gate before a nudge, from a fresh :XU# (read false: none): nullptr = go, "nomount", "busy" (anything but idle or
// tracking: a GoTo, a jog, homing, parked, a fault), "lcd" (the Drive's LCD runs a move: :XU# field 21).
const char *frameNudgeGate(bool read, int state, bool lcd = false);
// Its reply: "1#" taken; "0#" refused (a limit, the axis not fitted) -> "refused"; anything else (a v0.19 Drive's "#")
// -> "nodrive".
const char *frameNudgeVerdict(const char *reply);

// ---- The automatic Centre after a GoTo ----
// :XU# fields 10-12: the Drive's last target (the last accepted GoTo or Sync from anyone: a client, the LCD, the Link).
// False when there is none, or the reply is short or malformed. RA deg (tgtRa s / 240), DEC deg (tgtDec " / 3600).
bool xuTarget(const char *p, size_t n, RaDec &t);
// A GoTo's end in the :XU# poll's state: true once when Slewing (2) turns to Tracking (1). Any other state clears it (a
// STOP that leaves it idle is no arrival; a jog or a step move is 3, so the Link's own nudges never count); a lost reply
// (-1) keeps it. iv: Arbiter::interventions with each reply; a client's STOP (a directional :Qe#/:Qn#... too, which leaves
// the mount tracking mid-slew) or move after Slewing was first seen cancels that GoTo's arrival.
// tgt (xuTarget, nullptr: none or unknown), gotos (Arbiter::gotos: accepted client :MS#): a GoTo shorter than one poll
// never shows Slewing; it counts when the target changed between two polls that both show Tracking, exactly one
// accepted client GoTo came between them and it was the only intervention. A Sync changes the target with no GoTo (a
// guide pulse, :XCM or :MT1 beside it is no GoTo either), a GoTo plus a STOP or a jog brings two interventions: none
// counts. An LCD GoTo that short cannot be told from an LCD SYNC and stays unseen.
class GotoWatch
{
  public:
    bool onState(int state, uint32_t iv, const RaDec *tgt = nullptr, uint32_t gotos = 0);

  private:
    bool slewing_ = false;
    uint32_t iv_  = 0;
    int lastState_  = -1;  // the last answered poll
    uint32_t lastIv_ = 0;
    uint32_t lastGotos_ = 0;
    bool lastTgt_   = false;
    RaDec tgt_{};
};
// A GoTo end the Link made itself (a Centre round): a Centre runs (centring) and the arrival's target is the aim it sent
// last (within 20", :Gr is 1 s of RA). With no target known (an older Drive) every arrival during a Centre is taken as
// its own, as before. Anything else is another client's or the LCD's GoTo: the running Centre is stale.
bool centreOwnArrival(bool centring, const CentreMemo &m, const RaDec *tgt);
// A foreign GoTo end while a Centre runs: that Centre is ended and the automatic Centre waits for the solve task. tick:
// Go once it is free, Skip ("busy") after maxMs, else None.
// iv: Arbiter::interventions at the arrival, handed to the automatic Centre (its move gate), so a client's move after
// the arrival (a jog or step while the old Centre ended) is never undone by that Centre's GoTo.
struct ArrivalWait
{
    enum class Step : uint8_t
    {
        None,
        Go,
        Skip,
    };
    bool on       = false;
    uint32_t from = 0;
    uint32_t iv   = 0;
    void start(uint32_t nowMs, uint32_t ivNow)
    {
        on   = true;
        from = nowMs;
        iv   = ivNow;
    }
    Step tick(bool busy, uint32_t nowMs, uint32_t maxMs);
};
struct AutoCentreIn
{
    bool on;       // "Centre after every GoTo" (core/Guide GuidePrefs centreGoto)
    bool finder;   // the camera sits on the finder
    bool camera;   // the camera is ready
    bool session;  // an imaging session (or dark run) holds the camera
    bool busy;     // another run moves the mount or holds the camera (a solve, autofocus, darks)
};
// nullptr = go; else "off" "finder" "nocam" "session" "busy" (checked in that order). The solve task adds "solar",
// "typed" (the page's mark), "notarget", "nocatalog" and the optics' scale tokens.
const char *autoCentreSkip(const AutoCentreIn &in);
enum class TargetMark : uint8_t
{
    None,
    Object,  // a catalog object: centred
    Solar,   // the Sun, the Moon, a planet: skipped
    Typed,   // a typed position: skipped
};
struct FrameMark
{
    TargetMark kind = TargetMark::None;
    RaDec at{};
    uint32_t ms = 0;
};
// The mark's skip for a GoTo end whose target is `target`: "solar" / "typed" when the mark is within tolArcmin of it
// and no older than maxMs; nullptr otherwise (another client's GoTo, an object).
const char *markSkip(const FrameMark &m, RaDec target, uint32_t nowMs, double tolArcmin, uint32_t maxMs);

// ---- Keep centred ----
// Its drift solve: due every periodMs while active (from the moment it became active); inactive resets it.
struct KeepTimer
{
    bool on       = false;
    uint32_t from = 0;
    bool due(bool active, uint32_t nowMs, uint32_t periodMs);
};
// The state the page shows, from automatic guiding's state (Keep centred is the guider on the Frame loop's frames).
// on: the switch; loop: the Frame loop runs; session: an imaging session runs. state "off" "on" "paused" "waiting"
// "failed"; why: "" or a token ("nocal" when the eyepiece has no usable calibration, "nocam", "session", "calibrating",
// or the guider's reason).
void keepStatus(bool on, bool loop, bool session, GuideAutoState st, const char *reason, const char *&state,
                const char *&why);

// ---- /api/cam/frame ----
enum class FrameOp : uint8_t
{
    Bad,
    Start,       // {"start":true[,"exp":s,"gain":n,"keep":bool]}
    Stop,        // {"stop":true}
    Keep,        // {"keep":bool}
    Nudge,       // {"nudge":"ra+|ra-|dec+|dec-"}
    Centre,      // {"centre":true[,"ra":deg,"dec":deg][,"time":"..."][,"lease":true]}
    CentreStop,  // {"centre":false}
    Mark,        // {"mark":"object|solar|typed","ra":deg,"dec":deg}
};
struct FrameRequest
{
    FrameOp op   = FrameOp::Bad;
    double exp   = 0;
    int gain     = 0;
    bool hasExp  = false;
    bool hasGain = false;
    bool hasKeep = false;
    bool keep    = true;
    char time[17] = "";
    int axis     = 0;
    int sign     = 0;
    bool hasTarget = false;
    double ra    = 0;  // deg, the Drive's frame (what :Sr/:Sd take)
    double dec   = 0;
    bool lease   = false;
    TargetMark mark = TargetMark::None;
};
// One op per body; exp kFrameExpMin..kFrameExpMax, gain 1..kSessionGainMax (8), ra 0..360 with dec -90..90 (both or none), a time the
// phone's UTC form. Anything else: Bad.
FrameRequest parseFramePost(const char *body, size_t n);

enum class FrameLoopState : uint8_t
{
    Off,
    Starting,  // asked, waiting for the camera (the finder's automatic guide loop hands it over)
    Running,
    Failed,
};
const char *frameLoopName(FrameLoopState s);  // off starting running failed
struct FrameStatus
{
    FrameLoopState loop;
    const char *error;  // the loop's end reason, nullptr
    uint32_t run;       // the loop's lease number (GET ?run=)
    uint32_t frame;     // previews made (GET ?img= fetches the latest)
    double exp;
    int gain;
    bool levels;        // hist, black, white follow
    bool tooBig;        // the latest frame's JPEG did not fit cfg::kFrameJpegCap: the preview shown is older ("preview":"big")
    FrameLevels lv;
    bool keepOn;
    const char *keepState;
    const char *keepWhy;
    CentreStatus centre;
    uint32_t centreRun;  // the leased Centre's number (GET ?centre=), 0 none
    const char *nudgeError;  // the last nudge's refusal, nullptr
    bool hasStar;            // the latest frame's brightest star (binned px) and its SNR (frameStarSnr)
    float starX;
    float starY;
    float starSnr;
    bool hasDist;            // the target's distance from the frame centre on the latest frame (frameAimDist), arcmin
    double dist;
};
// {"loop":"...","error":"...","run":n,"frame":n,"exp":s,"gain":n,"w":639,"h":480[,"black":adu,"white":adu,
// "hist":[64]],"preview":"ok|big","keep":{"on":bool,"state":"...","reason":"..."},"centre":{"state":"...","error":"...","source":"...",
// "round":n,"rounds":n,"seq":n[,"run":n][,"off":arcmin,"pa":deg,"rot":deg]},"nudge":{"error":"..."}
// [,"star":{"x":px,"y":px,"snr":n}][,"dist":arcmin]}.
// False when it does not fit cap.
bool frameStatusJson(const FrameStatus &s, char *out, size_t cap);
}  // namespace bridge
