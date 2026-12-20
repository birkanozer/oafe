#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Bench.hpp"
#include "core/CamTemp.hpp"
#include "core/Nights.hpp"
#include "core/Optics.hpp"

// The pure half of the camera's imaging sessions (hw/Session): the POST /api/cam/session body, session ids and
// folders, the OV5640 RAW timing for an exposure and the GET body (the file routes' path check: core/Files).
namespace bridge
{
constexpr double kSessionExpMin    = 0.01;  // s
constexpr double kSessionExpMax    = 26;    // s: 26.8 s (32759 lines x HTS 8191) is the maximum at the current 10 MHz sensor clock
constexpr int kSessionCountMax     = 999;
constexpr int kSessionGainMax      = 8;     // the OV5640's analog gain stops at x8 (bench 2026-12-08: register 0x100, x16, gives the x8 image)
constexpr size_t kSessionTargetMax = 16;    // [A-Za-z0-9-]
constexpr uint32_t kSessionSeqMax  = 9999;  // S0001..S9999 when the phone sent no time
constexpr int kSessionTzNone       = -10000;  // no UTC offset from the page (dark runs, the guide loop, an older page)
constexpr int kSessionTzMax        = 840;     // minutes, UTC-14..+14
constexpr size_t kSessionNameMax   = 40;      // the target's common name, printable ASCII

// How the session was set up (decisions 0001/0002): a Frame preset (exposure and gain from the list, shots 10 or 20), Auto
// (gain x1/x2/x4, shots 10 or 20, the exposure metered once and locked) or custom (today's typed form; dark runs too).
// A single shot (the camera button) is any of them with count 1: a whole session of one frame, named "..._n1_<ts>".
enum class SessionMode : uint8_t
{
    Custom,  // zero: every SessionStart{} (dark runs, the guide loop) is custom
    Preset,
    Auto,
    Moon,  // m23: gain x1, the exposure metered on the lunar disc (1..256 lines), no dark, sky meter, guiding or dither
};
const char *sessionModeName(SessionMode m);  // "custom", "preset", "auto", "moon"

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
    int tzMin = kSessionTzNone;  // the page's UTC offset, minutes east: the session text's local times
    char name[kSessionNameMax + 1] = "";  // the target's common name ("Orion Nebula"), "" = none
    bool dither = false;  // v0.22: the guider dithers between frames (cfg::kGuideDitherEvery; light runs only)
    // A sky test session (m21; set only by hw/Bench, never from a session POST body): no guiding, no dither, its own
    // location (kLocUnset: the global setting; core/Bench benchShotLoc, a re-stack benchLoc) and a `bench:` line in its text.
    bool bench  = false;
    uint8_t loc = kLocUnset;
    BenchInfo benchAt{};  // its test, try and pair i/n (hw/Bench); the line's loc, campos and end are hw/Session's
};

enum class SessionPost
{
    Start,       // `start` holds the request
    Stop,        // `stack` says whether the frames so far are stacked
    BadRequest,  // 400
};

// Custom: {"exp":0.5,"count":20,"gain":1,"target":"M42","time":"20261129T210304Z","dark":false} (gain, target, time and
// dark optional; time: nights phoneUtc, a time before 2020 or after 2099 is refused; a dark session with no target gets
// "DARK"). Every start may add "tz" (the phone's UTC offset in minutes east, -840..840) and "name" (the target's common
// name, 1..40 printable ASCII characters without '"' or '\\'), both for the session text only, and "dither":true|false
// (v0.22; never with "dark": a dark run has no stars to move). Preset: {"preset":true,"exp":20,"gain":2,"count":1|10|20[,"target","time"]} (exp and gain in the custom ranges;
// whether they are in the Frame presets list is not checked here: it only decides the page's dark box). Auto:
// {"auto":true,"gain":1|2|4,"count":1|10|20[,"target","time"]}, no exp (count 1: a single shot). A present
// "preset"/"auto" must be true; neither takes "dark" or "stack". Moon (m23): {"moon":true,"count":1|50|100[,"time","tz","name"]},
// nothing else: the Link sets gain 1, target "MOON" and the exposure (0 until the meter locks it); "moon" must be true.
// Or {"stop":true} / {"stop":true,"stack":false}. Anything else, another key mix or a value out
// of range: BadRequest.
SessionPost sessionPostVerdict(const char *body, size_t n, SessionStart &start, bool &stack);

// A re-stack's exposure and gain come from a card frame's header (a card is untrusted): in (0, kSessionExpMax] and
// 1..kSessionGainMax, NaN refused.
bool sessionRestackOk(double exp, int gain);
// A re-stack's start time from its frame 1's DATE-OBS ("2026-11-29T21:03:04", a fraction after it ignored) as the phone's
// "20261129T210304Z" (nights phoneUtc's range), so the stack FITS, a master and its .txt keep the run's date. False, out
// "", for anything else (a card is untrusted).
bool sessionTimeOfFits(const char *dateObs, char *out, size_t cap);
// One line of a run's session text: 1 a "bias=<ADU>" line with a finite value in [0, 255] (the dark run's bias
// measurement; a re-stack of a dark run reads the last one back to make the master), -1 a bias line without one ("none",
// garbage: a card is untrusted), 0 any other line. A key=value reader takes the last value of a key.
int sessionBiasLine(const char *line, double &bias);

// The exposure as the id writes it: "0.5", "4", "30", "0.01", "2.25" (up to 3 decimals, trailing zeros dropped). Under
// 10 ms (lround(exp * 1000) < 10: the Moon's 1..256 sensor lines) up to 5 decimals: "0.00028", "0.00455", "0.0091".
bool sessionExpText(double exp, char *out, size_t cap);

// The session's run folder name, the <base> (core/Nights runLeaf): "M42_0.5s_x4_n20_20261129210304" from the UTC time
// in `time`, else "M42_0.5s_x4_n20_S0007" (seq 1..kSessionSeqMax, night NODATE); "NT" without a target, "DARK" for a
// dark run, "auto50s" for an Auto session (its locked exposure: the name fails while that is still 0, so no folder
// exists before the lock). The files inside are core/Nights runFile. False when it does not fit `cap` or seq/time is
// invalid.
bool sessionId(const SessionStart &s, uint32_t seq, char *out, size_t cap);
// Its folder on the card: "OAFE/NIGHTS/<night>/RAWS/<id>" (a dark session: "OAFE/DARKS/RUNS/<id>", no night), the night of `time` at
// `site` (core/Nights nightOf: from 10:00 local solar time, noon UTC with no site).
bool sessionDir(const SessionStart &s, uint32_t seq, char *out, size_t cap);

// The seq of a run folder's name "..._S0007" (new form) or "S0007_..." (old form): 1..kSessionSeqMax, 0 for
// any other name (a target called S0007 is not a seq).
uint32_t sessionSeqOf(const char *name);

// Auto metering (decision 0001): after cfg::kSessionSettleMs one probe frame of kAutoProbeExp at the session's gain; its
// median (stars and hot pixels do not move it) above the raw black scales linearly to kAutoTargetAdu, rounded DOWN to
// kAutoLadder (the default darks' exposures; the top rung, 20 s, is below the 26 s cap). A median at kAutoSatAdu or more (saturated)
// gives the shortest rung, one at or below the black the longest.
// - Target 170 of 255 (8-bit RAW, black included): the top of the wiki Onboarding's 130-170 for imaging, since the
//   round-down only lowers it (to 2/5 of the signal at worst, between 2 and 5 s). The stack itself needs no level (its
//   stretch is percentile-based); 170 leaves 85 ADU above the background before the 250 ADU clip the "over" warning
//   counts.
// - Probe 5 s: the slowest sky that still fits 20 s at the target (103 ADU above black in 20 s) gives 26 ADU in the
//   probe, so a whole-ADU median still places it on the ladder; a darker sky only ever asks for 20 s. Bright skies
//   saturate it and take the shortest rung (the page's over warning still shows).
// - Black 67 ADU: the raw black with the sensor's black level calibration off (hw/Session, bench, every gain).
constexpr double kAutoProbeExp = 5;    // s
constexpr int kAutoTargetAdu   = 170;  // 8-bit RAW median, black included
constexpr int kAutoBlackAdu    = 67;
constexpr int kAutoSatAdu      = 250;  // as the frame's "sat" count
constexpr double kAutoLadder[] = {1, 2, 5, 10, 20};  // s
double sessionAutoExposure(double probeExp, int median);
// The lock: an Auto start with no exposure yet gets sessionAutoExposure and keeps it (true). Any other start, or an
// Auto one already locked, is left as it is (false): the exposure never changes during a run. sessionId and sessionDir
// fail while it is 0, so no folder or frame exists before the lock.
bool sessionAutoLock(SessionStart &s, double probeExp, int median);

// The FITS pointing (OBJCTRA 'HH MM SS.s', OBJCTDEC '+DD MM SS', J2000) from the mount's :GR#/:GD# replies ('#' optional;
// JNow, as OAT works) at the UTC time `utc` (precessed with core/Solve). False when a reply does not parse or utc is 0
// (no date: the epoch is not known, no pointing cards).
constexpr size_t kSessionPointingMax = 16;  // "23 59 59.9" / "-89 59 59" with the NUL, and room for the compiler's worst case
bool sessionPointing(const char *ra, const char *dec, uint32_t utc, char *raOut, char *decOut);

// A local time for the session text: "2026-12-05T22:30:00+01:00" from a UTC time and the page's offset (minutes east).
// False with no time or no offset (kSessionTzNone).
bool sessionLocalIso(uint32_t utc, int tzMin, char *out, size_t cap);

// A Moon meter probe: its exposure lines and its statistic (ADU).
constexpr int kSessionMoonProbesMax = 4;
struct SessionMoonProbe
{
    int lines;
    int stat;
};

// session.txt starts with what is known at the start as key=value lines (the rest of the file is the run's log, end
// keys appended): mode (custom|preset|auto|moon), type light|dark, target, exposure as asked (Auto: the locked one) and as
// set, for Auto probe_exposure, probe_median and exposure_locked, for the Moon exposure_locked, exposure_lines,
// moon_probes=<lines>:<stat>/... and disc=<cx>,<cy>,<n> (no probe_median), gain, count, start_utc, night_noon_utc (the UTC
// time of the night's local solar noon, noon UTC with no site; none for NODATE; with a site only when the location
// setting lets the longitude out, from that longitude: it is 12:00 UTC minus the longitude), start_local (with the page's
// offset), target_name (the common name), site_lat / site_lon (degrees north / east, only as the location setting lets
// them out: `site`), mount_ra/mount_dec (the Link's last :GR#/:GD#, '#' left out), camera (eyepiece|finder: the active
// preset's position), optics (opticsText without its "optics: " and newline), link (version), drive (the Drive's
// :XNV# version). A null field leaves its line out. A re-stack appends another end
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
    const OpticsSite *site = nullptr;  // as the location setting allows (core/Optics opticsSite); nullptr: none
    const char *camera     = nullptr;  // "eyepiece" | "finder"
    const char *drive      = nullptr;
    // A Moon run (m23): the locked exposure in sensor lines, the meter's probes (lines and the 2000th-brightest pixel's
    // ADU, in order) and the disc the check passed (centroid in stored-frame px, lit binned pixels). 0 / false: no line.
    int lines                              = 0;
    int nProbes                            = 0;
    SessionMoonProbe probes[kSessionMoonProbesMax]{};
    bool disc                              = false;
    float discCx = 0, discCy = 0;
    int discN                              = 0;
};
bool sessionLogHead(const SessionLog &l, char *out, size_t cap);
// The end keys a run adds beside frames_saved / end_utc / end_reason: end_local (sessionLocalIso), guide_rms
// ("<ra>/<dec>/<total>" arcsec, the guider's RMS over its last guide_rms_n corrections, at most cfg::kGuideHistory;
// "none" when it did not guide), sat_max_pct (the most saturated frame's share of pixels at 250 ADU or more, %) and
// sat_frames (frames over 1 %, the page's warning).
struct SessionTail
{
    uint32_t endUtc;  // 0: no clock
    int tzMin;
    int guideN;       // corrections behind the RMS, 0: no guiding
    float rmsRa, rmsDec, rmsTotal;
    float satMaxPct;
    int satFrames;
};
bool sessionLogTail(const SessionTail &t, char *out, size_t cap);
// A Moon run's tail line, in place of the sky meter's: "moon: frames=47 skipped=3 sharp=<min>/<median>/<max> disc_n=<n>\n"
// (sharpness 5 decimals, disc_n the median of the saved frames' lit binned pixels). False when it does not fit `cap`.
bool sessionMoonLine(char *out, size_t cap, int saved, int skipped, float sMin, float sMed, float sMax, int nMed);
// The mode of a run's session text (`n` bytes of its head, a re-stack's reader): the value of the last whole "mode=" line
// (at a line start, newline-ended). False for none or a value that is not a mode (the card is untrusted).
bool sessionModeOfText(const char *head, size_t n, SessionMode &m);

// A light frame's calibration on its session.txt line: " k=<k|fallback> sigma=<ADU> die=<C>" (k only with a matching
// master, die only when read: >= 0). False when it does not fit `cap` (kSessionCalibTextMax holds the widest).
constexpr size_t kSessionCalibTextMax = 48;
bool sessionCalibText(bool master, float k, bool fallback, float sigma, float die, char *out, size_t cap);
// A stack's two processing HISTORY cards (design §6; the FITS header has room for them and the white balance card),
// '\n'-separated, each at most kFitsHistoryMax characters:
//   "20s_x4_b2ispB_notemp bias 67.1 k 0.91/0.98/1.05 list 412/frame" (the master, its bias, k min/median/max, list
//   repairs per frame, median; a matching master not applied: "20s_x4_b2ispB_notemp not applied: drift 70 rows"; no
//   master: "no matching master dark: no bias, dark or list repair"; a dark run's master: no such line),
//   "sigma-clip kappa 3, 1.23 % rejected; repairs hot 123 cold 45" (or "mean, N <= 4", "mean, no temporal sigma"; the
//   stack rule's repairs; a master: no repairs).
// False when it does not fit `cap` or a line is longer than a card.
constexpr size_t kFitsHistoryMax = 72;
enum class StackComb : uint8_t
{
    Clip,     // the sigma clip (N >= 5 with a temporal sigma)
    Small,    // plain mean, N <= 4
    NoSigma,  // plain mean, the temporal sigma not measured
};
struct StackHistory
{
    bool dark;          // a dark run's master: the combiner line only
    const char *master; // the master's file name (".fits" left out), nullptr: none matched
    double bias;
    float kMin, kMed, kMax;
    int listMed;        // list repairs per frame, median
    StackComb comb;
    double rejectedPct;
    int hot, cold;      // the stack rule's repairs
    const char *off = nullptr;  // why a matching master was not applied ("drift 70 rows"), nullptr: it was
    // A Moon run (m23): "moon: disc centroid alignment, <frames> frames, <skipped> skipped" (skipped < 0: not known, a
    // re-stack: left out) in place of the master line, then "plain mean; repairs off (moon)" (no clip, no stack rule).
    bool moon       = false;
    int moonFrames  = 0;
    int moonSkipped = -1;
};
bool sessionStackHistory(const StackHistory &h, char *out, size_t cap);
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
constexpr int kOvLinesMax = 32759;  // VTS = lines + 8 must stay <= 0x7FFF (the sensor saturates there)
// A master dark of more than this was cut by the old 65500-line plan (VTS saturated): the exposure it names is not the one it has.
constexpr double kExpCutBeforeFix = 32759.0 * kOvHtsMin / 1e7;  // 9.3167 s
SessionTiming sessionTiming(double exp);
// Exposure slots of frameMs between two kept frames that started at prevUs and curUs (us) that no frame came from
// (rounded: a gap under 1.5 periods is 0), when the camera task's own work does not explain them: busyMs, from taking
// the first frame to asking for the next, under one period (short exposures skip slots by design while a frame is
// calibrated and saved). 0 when curUs is not later or frameMs is 0.
int sessionLostSlots(int64_t prevUs, int64_t curUs, uint32_t frameMs, uint32_t busyMs);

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
    const char *adviceKey  = nullptr;  // the run's temperature step (nullptr or kTempKeyNone: none, as before)
    const char *adviceUsed = nullptr;  // the master's step the run used instead of its own ("" / nullptr: none)
    int adviceGap          = 0;        // C between the two
    int skipped            = 0;        // a Moon run: frames dropped before their save (written for the Moon only)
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
// "stack":"","fits":"","sat":0.12,"over":false[,"skipped":2][,"pair":2,"pairs":9,"gain":4][,"darkAdvice":{"exp":30,"gain":4}]}
// (skipped only for a Moon run; pair/pairs/gain only during a dark run; darkAdvice only when set; with a temperature step it also has
// "temp":"t5" and, when another step's master was subtracted, "used":"t10","gap":5; "used":"notemp" has "gap":0). exp: as requested; Auto: 0 while metering, then the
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

// The register-set key of every master's name and FITS (OAFEMODE): ISP RAW set B, binned 2x2 (task 4 introduces the mode).
constexpr const char *kModeKey = "b2ispB";
// The temperature key (OAFETEMP): without a camera temperature sensor reading, kTempKeyNone; with one t<C>, C = 5 x
// round(T / 5), e.g. t-5, t0, t10 (core/CamTemp tempKey). The ESP32 die temperature is never the key (it goes to OAFEDIE,
// information only).
constexpr const char *kTempKeyNone = "notemp";

// Master darks: /OAFE/DARKS/<darkName>, e.g. "5s_x1_b2ispB_notemp.fits" or "5s_x1_b2ispB_t-5.fits" (the exposure as the
// frames really had it, through sessionExpText, so a light and a dark of the same request always meet). False when it
// does not fit `cap`.
bool darkName(double exposure, int gain, const char *tempKey, char *out, size_t cap);

// The master dark a light of `wantKey` uses: its own step's, else the nearest t-step on the card within 10 C (wantKey
// +-5, then +-10; a tie takes the colder, less dark signal to over-subtract), else the kTempKeyNone one, else
// found = false. wantKey kTempKeyNone: only the notemp master. `key` is the master's key, `gapC` its distance from the
// wanted step (0 for an exact or notemp pick). Asks `have(ctx, name)` for at most 6 names; no directory listing.
struct MasterPick
{
    char key[12];
    int gapC;
    bool found;
};
MasterPick pickMaster(double exposure, int gain, const char *wantKey, bool (*have)(void *ctx, const char *name), void *ctx);
// session.txt's camera temperature lines at the stack's end (key=value): nothing (out "") when the run has no reading
// and `key` is kTempKeyNone (the sensor Off: the text as before); else "ccd_temp=<min>/<median>/<max>\n" (C, one
// decimal; "none" without a reading on any frame), "temp_key=<key>\n" (a light: its step at the start; a dark run: its
// master's, from the median) and, for a light that subtracted another step's master (gapC >= 0; never its own step's
// nor the notemp one), "dark_gap_c=<C>\n" (the dark= line names
// the master). False when it does not fit `cap` (kSessionTempTextMax holds the widest).
constexpr size_t kSessionTempTextMax = 80;
bool sessionTempText(const TempStats &st, const char *key, int gapC, char *out, size_t cap);

// The key of a dark run's master from its session text's tail (`n` bytes, the file's end): the last whole line
// "master=[kept:]OAFE/DARKS/<name>" (after a newline) whose name is darkName(exposure, gain, key), key kTempKeyNone or
// "t<C>". False for none, another name or junk (the card is untrusted: the caller then takes the notemp name).
bool sessionMasterKey(const char *tail, size_t n, double exposure, int gain, char *key, size_t cap);

// Whether a stack must not start because one of its run's parts is the only copy (a failed swap removed the file and
// kept <file>.part; the mount check puts it back): the stack would write over it ("wb") or remove it. From stat():
// sizes (-1 when it failed) and the part's errno. A part whose stat failed with anything but ENOENT may be there; a file
// whose stat failed counts as gone. Refused with "kept".
bool stackPartWaits(long partSize, int partErr, long fileSize);

// False for a master made before the exposure fix: EXPTIME over kExpCutBeforeFix and no OAFEVTS card (the frames
// carry it since). Such a master counts as missing everywhere. True for any other header, also one with no EXPTIME
// (darkMatches refuses that).
bool darkCurrent(const char *hdr, size_t n);

// A frame's EXPTIME is the exposure asked, not the one it got: it has no OAFEVTS card (made before the fix) and
// names more than kExpCutBeforeFix. No master dark of the true exposure fits such frames.
inline bool exposureWasCut(int vts, double exposure)
{
    return vts <= 0 && exposure > kExpCutBeforeFix + 1e-4;  // 1e-4: a FITS EXPTIME has 6 digits, 9.3169 at the limit
}

// Whether a master dark's header fits a light stack: BITPIX -32, NAXIS1/2 = w/h, IMAGETYP DARK, the same GAIN and
// EXPTIME within 0.5 % (at least 1 ms), OAFEMODE == kModeKey, OAFETEMP == tempKey, and darkCurrent.
bool darkMatches(const char *hdr, size_t n, double exposure, int gain, int w, int h, const char *tempKey);

}  // namespace bridge
