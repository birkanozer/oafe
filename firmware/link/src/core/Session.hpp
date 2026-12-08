#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Nights.hpp"

// The pure half of the camera's imaging sessions (hw/Session): the POST /api/cam/session body, session ids and
// folders, the OV5640 RAW timing for an exposure and the GET body (the file routes' path check: core/Files).
namespace bridge
{
constexpr double kSessionExpMin    = 0.01;  // s
constexpr double kSessionExpMax    = 50;    // s: 65500 lines at the longest line (HTS 8191, 819 us)
constexpr int kSessionCountMax     = 999;
constexpr int kSessionGainMax      = 8;     // the OV5640's analog gain stops at x8 (bench 2026-12-08: register 0x100, x16, gives the x8 image)
constexpr size_t kSessionTargetMax = 16;    // [A-Za-z0-9-]
constexpr uint32_t kSessionSeqMax  = 9999;  // S0001..S9999 when the phone sent no time

// How the session was set up (decisions 0001/0002): a Frame preset (exposure and gain from the list, shots 10 or 20), Auto
// (gain x1/x2/x4, shots 10 or 20, the exposure metered once and locked) or custom (today's typed form; dark runs too).
// A single shot (the camera button) is any of them with count 1: a whole session of one frame, named "..._n1_<ts>".
enum class SessionMode : uint8_t
{
    Custom,  // zero: every SessionStart{} (dark runs, the guide loop) is custom
    Preset,
    Auto,
};
const char *sessionModeName(SessionMode m);  // "custom", "preset", "auto"

struct SessionStart
{
    double exp;          // s, kSessionExpMin..kSessionExpMax; Auto: 0 until sessionAutoLock
    int count;           // 1..kSessionCountMax
    int gain;            // x1..kSessionGainMax (0 is taken as 1)
    char target[17];     // "" = none
    char time[17];       // phone UTC "YYYYMMDDTHHMMSSZ", "" = none
    bool dark;           // a dark session (cap on): its stack is the master dark for this exposure and gain
    SessionMode mode = SessionMode::Custom;
    nights::Site site{};  // the site longitude at the start (hw/Session): the night, decided once (never from the body)
    // A dark batch's: the UTC moment its night comes from (its first pair), with `site` as the batch took it, so the
    // batch never splits across two nights; 0 = the night of `time` at the site hw/Session reads at the start.
    uint32_t nightUtc = 0;
};

enum class SessionPost
{
    Start,       // `start` holds the request
    Stop,        // `stack` says whether the frames so far are stacked
    BadRequest,  // 400
};

// Custom: {"exp":0.5,"count":20,"gain":1,"target":"M42","time":"20261129T210304Z","dark":false} (gain, target, time and
// dark optional; time: nights phoneUtc, a time before 2020 or after 2099 is refused; a dark session with no target gets
// "DARK"). Preset: {"preset":true,"exp":20,"gain":2,"count":1|10|20[,"target","time"]} (exp and gain in the custom ranges;
// whether they are in the Frame presets list is not checked here: it only decides the page's dark box). Auto:
// {"auto":true,"gain":1|2|4,"count":1|10|20[,"target","time"]}, no exp (count 1: a single shot). A present
// "preset"/"auto" must be true; neither takes "dark" or "stack". Or {"stop":true} / {"stop":true,"stack":false}. Anything else, another key mix or a value out
// of range: BadRequest.
SessionPost sessionPostVerdict(const char *body, size_t n, SessionStart &start, bool &stack);

// The exposure as the id writes it: "0.5", "4", "30", "0.01", "2.25" (up to 3 decimals, trailing zeros dropped).
bool sessionExpText(double exp, char *out, size_t cap);

// The session's run folder name, the <base> (core/Nights runLeaf): "M42_0.5s_x4_n20_20261129210304" from the UTC time
// in `time`, else "M42_0.5s_x4_n20_S0007" (seq 1..kSessionSeqMax, night NODATE); "NT" without a target, "DARK" for a
// dark run, "auto50s" for an Auto session (its locked exposure: the name fails while that is still 0, so no folder
// exists before the lock). The files inside are core/Nights runFile. False when it does not fit `cap` or seq/time is
// invalid.
bool sessionId(const SessionStart &s, uint32_t seq, char *out, size_t cap);
// Its folder on the card: "OAFE/NIGHTS/<night>/RAWS/<id>" (a dark session: DARKRUNS), the night of `time` at
// `site` (core/Nights nightOf: from 10:00 local solar time, noon UTC with no site).
bool sessionDir(const SessionStart &s, uint32_t seq, char *out, size_t cap);

// The seq of a run folder's name "..._S0007" (new form) or "S0007_..." (old form): 1..kSessionSeqMax, 0 for
// any other name (a target called S0007 is not a seq).
uint32_t sessionSeqOf(const char *name);

// Auto metering (decision 0001): after cfg::kSessionSettleMs one probe frame of kAutoProbeExp at the session's gain; its
// median (stars and hot pixels do not move it) above the raw black scales linearly to kAutoTargetAdu, rounded DOWN to
// kAutoLadder (the default darks' exposures; 50 s is the sensor's ceiling). A median at kAutoSatAdu or more (saturated)
// gives the shortest rung, one at or below the black the longest.
// - Target 170 of 255 (8-bit RAW, black included): the top of the wiki Onboarding's 130-170 for imaging, since the
//   round-down only lowers it (to 2/5 of the signal at worst, between 2 and 5 s). The stack itself needs no level (its
//   stretch is percentile-based); 170 leaves 85 ADU above the background before the 250 ADU clip the "over" warning
//   counts.
// - Probe 5 s: the slowest sky that still fits 50 s at the target (103 ADU above black in 50 s) gives 10 ADU in the
//   probe, so a whole-ADU median still places it on the ladder; a darker sky only ever asks for 50 s. Bright skies
//   saturate it and take the shortest rung (the page's over warning still shows).
// - Black 67 ADU: the raw black with the sensor's black level calibration off (hw/Session, bench, every gain).
constexpr double kAutoProbeExp = 5;    // s
constexpr int kAutoTargetAdu   = 170;  // 8-bit RAW median, black included
constexpr int kAutoBlackAdu    = 67;
constexpr int kAutoSatAdu      = 250;  // as the frame's "sat" count
constexpr double kAutoLadder[] = {1, 2, 5, 10, 20, 30, 40, 50};  // s
double sessionAutoExposure(double probeExp, int median);
// The lock: an Auto start with no exposure yet gets sessionAutoExposure and keeps it (true). Any other start, or an
// Auto one already locked, is left as it is (false): the exposure never changes during a run. sessionId and sessionDir
// fail while it is 0, so no folder or frame exists before the lock.
bool sessionAutoLock(SessionStart &s, double probeExp, int median);

// session.txt starts with what is known at the start as key=value lines (the rest of the file is the run's log, end
// keys appended): mode (custom|preset|auto), type light|dark, target, exposure as asked (Auto: the locked one) and as
// set, for Auto probe_exposure, probe_median and exposure_locked, gain, count, start_utc, night_noon_utc (the UTC
// time of the night's local solar noon, noon UTC with no site; none for NODATE), site_lon (degrees east, the
// longitude the night came from; none without one), mount_ra/mount_dec (the Link's last :GR#/:GD#, '#' left out), optics (opticsText
// without its "optics: " and newline), link (version). A null field leaves its line out. A re-stack appends another end
// block (restack=<UTC> first): a reader takes the last value of a key.
struct SessionLog
{
    const SessionStart *s;
    double exposureSet;  // s, whole sensor lines
    const char *start;   // "2026-12-05T21:30:00Z"
    const char *ra;
    const char *dec;
    const char *optics;
    const char *link;
    double probeExp = 0;   // Auto: the probe's exposure (s) and its median (ADU)
    int probeMedian = -1;
};
bool sessionLogHead(const SessionLog &l, char *out, size_t cap);
// session.txt's end_reason: the error token, else the stop's reason ("cancel" from the page, "nudge" from the guide's
// halt), else "done".
const char *sessionEndReason(const char *error, const char *stopReason);

// OV5640 RAW timing with the esp32-camera driver's QSXGA PLL: SYSCLK 10 MHz, so a line lasts HTS / 10 us (bench:
// 2844 -> 284.6 us, VTS 1968 -> 560.1 ms between VSYNCs). The exposure (register 0x3500-0x3502, 1/16 lines, up to
// 65535 lines) is set in whole lines, VTS (0x380E/F) 8 lines longer and at least the driver's 1968; HTS (0x380C/D) is
// stretched from 2844 (up to 8191) only when the lines would not fit.
struct SessionTiming
{
    int hts;
    int vts;
    int lines;        // exposure
    double exposure;  // s, the real one (whole lines)
    double frame;     // s, VSYNC to VSYNC
};
constexpr int kOvHtsMin   = 2844;
constexpr int kOvHtsMax   = 8191;
constexpr int kOvVtsMin   = 1968;
constexpr int kOvLinesMax = 65500;
SessionTiming sessionTiming(double exp);

int sessionGainReg(int gain);  // 0x350A/B value: 16 per x1, 16..1023

enum class SessionState : uint8_t
{
    Idle,      // none since boot
    Metering,  // Auto: settle and the probe frame, the exposure not chosen yet
    Exposing,  // waiting for a frame
    Saving,    // writing a frame to the card
    Stacking,
    Done,
    Failed,
};
const char *sessionStateName(SessionState s);  // "idle", "metering", "exposing", "saving", "stacking", "done", "failed"

struct SessionStatus
{
    SessionState state;
    const char *id;     // the run folder's name, "" before the first
    double exp;         // s, as requested
    int count;
    int done;           // frames on the card
    int stacked;        // frames in the stack
    const char *error;  // nullptr, or a fixed token
    const char *stack;  // "<dir>/<name>.jpg" once written, else ""
    const char *fits;   // the stack FITS once written ("<dir>/<name>.fits", a dark's master "OAFE/DARKS/..."), else ""
    float sat;          // the last frame's pixels at 250 ADU or more, percent (0 before the first)
    int pair  = 0;      // a dark run (hw/Darks) is on: this is its pair k of `pairs` (1-based) at `gain`; pairs 0 = none
    int pairs = 0;
    int gain  = 0;
    const char *dir = nullptr;  // the run folder (card-relative, sessionDir), "" before the first
    SessionMode mode = SessionMode::Custom;  // the last run's (a re-stack: custom)
    bool darkAdvice  = false;                // sessionDarkAdvice: advise the master dark of `exp` x adviceGain
    int adviceGain   = 0;
};

// The dark advice after a run (decision 0001): an Auto or custom light session whose every frame was taken and stacked
// (state done) and whose master dark (OAFE/DARKS, darkName) is not on the card. A preset counts as custom unless its pair
// is in the Frame presets list (`listed`, core/Darks darkPlanHas: those get the page's box before the start, decision
// 0002). Never for a dark run, a Cancel (frames kept, fewer than asked) or a re-stack (count 0).
bool sessionDarkAdvice(SessionMode mode, bool listed, bool dark, SessionState state, int count, int done, int stacked,
                       bool masterThere);

// Over this share of pixels at 250 ADU or more (percent) a frame counts as overexposed ("over":true).
constexpr float kSessionOverPct = 1.0f;
// {"state":"exposing","mode":"custom","id":"...","dir":"OAFE/NIGHTS/...","exp":0.5,"count":20,"done":3,"stacked":0[,"error":"..."],
// "stack":"","fits":"","sat":0.12,"over":false[,"pair":2,"pairs":9,"gain":4][,"darkAdvice":{"exp":30,"gain":4}]}
// (pair/pairs/gain only during a dark run; darkAdvice only when set). exp: as requested; Auto: 0 while metering, then the
// locked exposure.
bool sessionStatusJson(const SessionStatus &s, char *out, size_t cap);

// DATE-OBS of a frame: the phone's "YYYYMMDDTHHMMSSZ" plus `seconds`, as "2026-11-29T21:03:04" (UTC, across days,
// months and leap years). False when the time is not that form.
bool sessionTimeAfter(const char *compact, uint32_t seconds, char *out, size_t cap);

// Room on the card for a session: `count` frame files of `frameBytes` each, the stack (`stackBytes`: its FITS and preview)
// and kSessionMarginMB on top (session.txt, FAT growth, the card's own estimate). Sums in 64 bits: 999 RAW frames are
// about 9.8 GB. False when it does not fit `freeMB` (POST /api/cam/session answers 507 "space").
constexpr uint32_t kSessionMarginMB = 32;
bool sessionFitsCard(int count, uint64_t frameBytes, uint64_t stackBytes, uint32_t freeMB);

// Master darks: /OAFE/DARKS/<darkName>, e.g. "5s_x1.fits" (the exposure as the frames really had it, through
// sessionExpText, so a light and a dark of the same request always meet). False when it does not fit `cap`.
bool darkName(double exposure, int gain, char *out, size_t cap);

// Whether a master dark's header fits a light stack: BITPIX -32, NAXIS1/2 = w/h, IMAGETYP DARK, the same GAIN and
// EXPTIME within 0.5 % (at least 1 ms).
bool darkMatches(const char *hdr, size_t n, double exposure, int gain, int w, int h);

}  // namespace bridge
