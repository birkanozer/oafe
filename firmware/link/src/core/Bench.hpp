// The sky test (m21): its fixed pairs, the location a test run may let out, and the session text's `bench:` line.
// Pure C++17, host-tested (test/test_core/test_bench.cpp).
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Nights.hpp"
#include "core/Optics.hpp"
#include "core/Solve.hpp"

namespace bridge
{
enum class BenchTest : uint8_t
{
    Short,  // 10 x 10 s at x2 (the standard)
    Long    // the six pairs below, 10 frames each
};
// How a test run ended: `run` while it shoots, then ok, tracking (tracking lost mid-batch), cancel, error, or retried
// (a short test's first run that had too few stars; the repeat is the result).
enum class BenchEnd : uint8_t
{
    Run,
    Ok,
    Tracking,
    Cancel,
    Error,
    Retried
};

// The test's own pairs (user ruling 4: equal to m22's default Frame presets, never the user's edited list).
struct BenchPair
{
    double exp;  // s
    int gain;
};
constexpr int kBenchCount    = 10;  // frames per pair
constexpr int kBenchPairsMax = 6;
// The test's pairs in their order; returns how many.
int benchPairs(BenchTest t, const BenchPair *&p);

// The location a test run's images carry: the narrower of the run's own choice and the global setting (kLocUnset: the
// global). Narrower by what each mode lets out: off with anything is off, exact with x is x; fuzzy (whole-degree
// latitude and longitude) and lat (the exact latitude) are not ordered, so together they give off. A run value out of
// range (an untrusted card) is off.
uint8_t benchLoc(uint8_t runLoc, uint8_t global);
// The location a test run is shot with (user 2026-12-20): its own choice replaces the global setting for that run
// (kLocUnset: the global). A re-stack narrows with benchLoc instead.
constexpr uint8_t benchShotLoc(uint8_t runLoc, uint8_t global) { return runLoc != kLocUnset ? runLoc : global; }
// "off" "fuzzy" "lat" "exact" (as the page sends them) -> core/Optics kLoc*; false for anything else.
bool benchLocOf(const char *name, uint8_t &loc);
// A test run made with location off carries no altitude (at this field it is the latitude): NaN then, else altDeg.
// effLoc: benchShotLoc's (a re-stack: benchLoc's) result. A normal session (bench false) keeps its altitude band as before.
double benchAlt(bool bench, uint8_t effLoc, double altDeg);

// The sky test's method version (user ruling 6): the BENCHVER card of a test run's frames and stacks, the EXIF UserComment
// and the `bench:` line's `meth=`. Version 1 = field NPS1, the design's sequences, guiding off, the 5' pointing rule.
// ANY change to these (field, pairs, gains, exposures, rule, the way the images are made) bumps both lines below.
// Not part of version 1: the masters' frame count (the user's Frame presets `frames`), and the page's darks check takes
// the exact temperature step while the start takes pickMaster's (nearest within 10 C): the page may ask for darks the
// Link would have accepted (the safe side).
constexpr uint8_t kBenchVerNum    = 1;
constexpr const char *kBenchVer   = "oafe-bench 1";

// One test run as its `bench:` line says.
struct BenchInfo
{
    BenchTest test = BenchTest::Short;
    uint8_t tryN   = 1;  // 1, or 2 for a short test's repeat
    uint8_t pair   = 1;  // 1..n
    uint8_t n      = 1;  // the test's pairs
    uint8_t loc    = kLocOff;  // the run's own choice (core/Optics kLoc*)
    uint8_t ver    = kBenchVerNum;  // the line's `meth=oafe-bench <ver>`; 0 = the line had none (written back without one)
    bool finder    = false;    // the camera position (campos)
    BenchEnd end   = BenchEnd::Run;
};
constexpr const char *kBenchField = "NPS1";
// "bench: test=short|long try=1|2 pair=<i>/<n> loc=off|fuzzy|lat|exact field=NPS1 campos=eyepiece|finder
// end=run|ok|tracking|cancel|error|retried meth=oafe-bench <ver>\n" (no meth when ver is 0). Returns its length, 0 when it does not fit or a value is out of range.
size_t benchLine(const BenchInfo &b, char *out, size_t cap);
// The last valid `bench:` line of a session text (a card: untrusted; every value checked). Only lines that start
// with "bench: " count ("bench result: ..." never does); text may be one line. False: none.
bool parseBenchLine(const char *text, BenchInfo &out);
// The BENCHVER text of version ver ("oafe-bench <ver>") in buf, or nullptr for 0 (a run whose `bench:` line had no
// meth=: its re-stack gets no BENCHVER) or when it does not fit. A re-stack passes the run's own line's ver, never
// kBenchVerNum.
const char *benchVerText(uint8_t ver, char *buf, size_t cap);
// The names the line writes ("short", "ok", ...), for the Images listing's JSON.
const char *benchTestName(BenchTest t);
const char *benchEndName(BenchEnd e);

// ---- The batch (hw/Bench, t03) ----
// The field NPS1 in J2000, deg: RA 12h40m, Dec +89 00' (design "Field and sequence"), and the run folders' target.
constexpr double kBenchRa            = 190.0;
constexpr double kBenchDec           = 89.0;
constexpr const char *kBenchTarget   = "BENCH-NPS1";
constexpr uint32_t kBenchFixMaxMs    = 120000;  // the last solve's most age at the start
constexpr double kBenchFixMaxArcmin  = 5.0;     // its frame centre's most distance from NPS1

// The Link's last plate solve (hw/Solve lastFix): a solve's or a Centre round's. A Link move after it (a Centre GoTo,
// the polar turn, a nudge) drops it (have false).
struct LastFix
{
    bool have = false;
    RaDec centre{};                  // the frame centre, J2000 deg (NPS1 is J2000 too: no precession on the Link)
    uint32_t ageMs = 0;
    bool moved     = false;          // a client move or STOP since (Arbiter::interventions)
    const char *centreEnd = nullptr; // a Centre round's fix: "run" while it runs, then "done" or its error; nullptr: a solve's
    bool tgtKnown = false;           // the Drive's last GoTo/Sync target (:XU# fields 10-12) when the fix was made
    RaDec tgt{};
};
// Whether a test may start: a fix under kBenchFixMaxMs old, no move since, within kBenchFixMaxArcmin of NPS1, and, a
// Centre's, one that ended done, "rounds" or "diverging" (near the pole centreAim's linear step may converge slowly).
bool benchPointed(const LastFix &f);

// The mount sent elsewhere since the fix (an LCD GoTo is no client intervention): the Drive's target then and now
// (core/Frame xuTarget) differ by more than an arcsecond. Either unknown (no :XU# reply, an older Drive): false. The
// target is in the mount's own frame, so it is compared only with itself, never with the J2000 field.
bool benchTargetMoved(const LastFix &f, bool knownNow, RaDec now);

// Tracking lost mid-batch: a client move or STOP since the batch began, or an :XU# poll after it (known) that shows the
// mount not tracking (idle, parked, a fault: an LCD STOP or the tracking limit; or moving). No reply says nothing.
constexpr bool benchTrackingLost(bool known, bool tracking, bool moved) { return moved || (known && !tracking); }
// How one test run ended: tracking lost first (hw/Bench's own stop also sets the hold's cancel), then a Cancel, then the
// session's own result (all frames and the stack: ok, else error).
BenchEnd benchRunEnd(bool trackingLost, bool cancelled, bool done);
// Whether a finished run is shot once more (user 2026-12-20): a short test's first try that ended ok with SKYERR
// fewstars. The first run's line then says end=retried.
bool benchRepeat(BenchTest t, uint8_t tryN, BenchEnd end, const char *skyErr);
// The first try's end once its repeat has ended: replaced (retried, never listed) only by a whole repeat; a repeat
// cancelled, stopped or failed leaves the first, complete run as the result (without magnitudes).
constexpr BenchEnd benchFirstTryEnd(BenchEnd repeatEnd)
{
    return repeatEnd == BenchEnd::Ok ? BenchEnd::Retried : BenchEnd::Ok;
}

// The measures a phone saves (POST /api/cam/bench "result"), m17's `meas` keys in this order; NaN = null.
enum BenchMeas : uint8_t
{
    kMeasStars,
    kMeasFwhm,    // arcsec
    kMeasFwhmPx,
    kMeasBg,      // ADU
    kMeasNoise,
    kMeasSnr,
    kMeasLim,     // ADU/s at SNR 5
    kMeasLimMag,  // null without a zero point ("no magnitude this time")
    kMeasSqm,     // the stack's SKYMAG (m18), mag/arcsec^2
    kMeasLimZ,    // limmag and sqm brought to the zenith (amendment 2026-12-20): null when the run carries no altitude
    kMeasSqmZ,    // (loc off) or the raw value is null
    kMeasAm,      // the airmass they used: the altitude as the run's location mode lets it out
    kBenchMeasN
};
enum class BenchPost : uint8_t
{
    Start,
    Result,
    BadRequest,
};
struct BenchReq
{
    // Start
    BenchTest test = BenchTest::Short;
    uint8_t loc    = kLocOff;
    char time[17]  = "";            // the phone's UTC "YYYYMMDDTHHMMSSZ" (nights phoneUtc), "" = none
    int tzMin      = -10000;        // core/Session kSessionTzNone
    // Result
    char night[nights::kNightMax] = "";
    char id[nights::kLeafMax]     = "";  // a run folder's name (one path part), target BENCH-...
    double meas[kBenchMeasN]{};
};
// {"test":"short"|"long","loc":"off"|"fuzzy"|"lat"|"exact"[,"time":"YYYYMMDDTHHMMSSZ"][,"tz":-840..840]} -> Start;
// {"result":{"night":"<nightOk>","id":"<BENCH- run>","meas":{"stars":n,"fwhm":x,"fwhmpx":x,"bg":x,"noise":x,"snr":x,
// "lim":x,"limmag":x,"sqm":x,"limz":x,"sqmz":x,"am":x}}} -> Result: exactly these keys, each once, every measure a
// finite plain number in its range or null (stars a whole number), no escapes, nothing after it. Anything else -> BadRequest (an untrusted body).
BenchPost benchPostVerdict(const char *body, size_t n, BenchReq &req);
// "bench result: stars=<n> fwhm= fwhmpx= bg= noise= snr= lim= limmag= sqm= limz= sqmz= am= meas=oafe-measure 1\n"
// (%.6g, null as "-"); its length, 0 when it does not fit (at most ~280 characters).
size_t benchResultLine(const double *meas, char *out, size_t cap);

// GET /api/cam/bench: {"state":"idle|checking|shooting|done|failed","test":"short","try":1,"pair":1,"n":1,
// "sessions":["<id>",...],"end":"run|ok|tracking|cancel|error"[,"err":"<token>"][,"missing":"25x2,25x4"]}.
struct BenchStatus
{
    const char *state = "idle";
    BenchTest test    = BenchTest::Short;
    uint8_t tryN = 1, pair = 0, n = 1;
    const char *const *sessions = nullptr;  // the batch's run ids, in order (our own leaf names)
    int nSessions   = 0;
    BenchEnd end    = BenchEnd::Run;
    const char *err = nullptr;      // a fixed token: "nodark", "space", a session refusal or error
    const char *missing = nullptr;  // nodark's pairs, "" or nullptr = none
};
bool benchStatusJson(const BenchStatus &s, char *out, size_t cap);
}  // namespace bridge
