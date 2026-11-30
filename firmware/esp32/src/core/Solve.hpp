#pragma once

#include <cstddef>
#include <cstdint>

// The pure half of plate solving and polar alignment (hw/Solve): sky math (precession as app/astro.js, gnomonic
// projection, sidereal time), the LX200 text the bridge reads and writes, the star catalog file
// (firmware/esp32/tools/make_catalog.py), the matcher, the polar axis from two solves and the /api/cam/solve bodies.
// Own code from the published ideas (triangle similarity matching as in Groth 1986 / Valdes et al. 1995, a
// least-squares similarity fit); nothing copied from astrometry.net or other solvers.
namespace bridge
{
// ---- Sky math (degrees; RA 0..360) ----
struct RaDec
{
    double ra;
    double dec;
};
// "YYYYMMDDTHHMMSSZ" (the phone's UTC, as sessions) -> Julian date (UT). False when malformed.
bool solveJd(const char *compact, double &jd);
RaDec precessFromJ2000(RaDec p, double jd);  // J2000 mean -> mean of date (app/astro.js precess, Meeus 21.2/21.3)
RaDec precessToJ2000(RaDec p, double jd);    // the inverse rotation (the mount's JNow -> catalog)
double skySeparation(RaDec a, RaDec b);
double gmstDeg(double jd);  // Greenwich mean sidereal time (app/astro.js gmst); one definition, in core/Planes.cpp

// ---- LX200 text ----
// :GR# / :Gr# replies "HH:MM:SS#" (or the low-precision "HH:MM.T#"); :GD# / :Gd# "sDD*MM'SS#" (or "sDD*MM#").
bool lxParseRa(const char *reply, size_t n, double &raDeg);
bool lxParseDec(const char *reply, size_t n, double &decDeg);
// "HH:MM:SS" and "+DD:MM:SS" (sep ':' or '*' after the degrees), rounded to the second then carried, as astro.js
// fmtRa/fmtDec. out needs 9 / 10 bytes.
void fmtRaText(double raDeg, char *out);
void fmtDecText(double decDeg, char sep, char *out);
size_t lxBuildSr(double raDeg, char *out, size_t cap);   // ":SrHH:MM:SS#"
size_t lxBuildSd(double decDeg, char *out, size_t cap);  // ":SdsDD*MM:SS#"
// :XCA0# "r,1,1422.2,2|..." -> slew microsteps per degree of RA (non-zero), false when unknown.
bool lxParseStepsPerDeg(const char *reply, size_t n, double &stepsPerDeg);
// :XU# "<state>,..." -> the state field (0 idle .. 7 fault), false when malformed.
bool lxParseUiState(const char *reply, size_t n, int &state);
// :GX# "<state>,<motion>,<raSteps>,<decSteps>,<trkSteps>,..." -> the RA and tracking stepper positions.
bool lxParseGx(const char *reply, size_t n, long &raSteps, long &trkSteps);
// :XGT# "<float>#" -> the tracking speed, steps per second (0 allowed), false when malformed.
bool lxParseTrackingSpeed(const char *reply, size_t n, double &stepsPerS);

// ---- The polar run's RA turn against the RA limits ----
// The RA axis hours from home as the firmware's own slew limits count them (Mount.cpp startSlewing: east stops at
// -RA_PHYSICAL_LIMIT, west at +RA_PHYSICAL_LIMIT): sign * raSteps / (stepsPerDeg * 15) + tracked hours (trkSteps /
// trkSpeed / 3600), sign +1 north, -1 south. stepsPerDeg as :XCA0# (the RA stepper's own units).
double raAxisHours(long raSteps, double stepsPerDeg, long trkSteps, double trkSpeed, double latDeg);
// The turn by angleDeg (as :MXr, positive = raSteps up) moves the axis by sign * angle / 15 hours. False when neither
// that turn nor the opposite one (toward home) stays within limitH; else `use` is the angle to send (the asked one
// when it fits).
bool polarTurnFits(double axisH, double angleDeg, double latDeg, double limitH, double &use);

// ---- Sync to a solve: was the mount moved since? ----
// atSolve: the mount's :GR/:GD at the solve; now: re-read before the sync; elapsedS between them. Not moved when the
// position is within maxArcmin either as it was (tracking) or with RA advanced by the sidereal rate (tracking off).
bool syncMountMoved(RaDec atSolve, RaDec now, double elapsedS, double maxArcmin);

// ---- Correct ALT: once per polar result ----
// polarRun: the bridge's count of polar results; run: the one the phone saw; altDone: Correct ALT already sent for the
// current one. nullptr = go, "nopolar" (no result), "altused" (sent already, or an older result).
const char *polarAltVerdict(bool polarKnown, uint32_t polarRun, bool altDone, long run);
// ":MAL<arcmin>#" from the measured ALT error (polarAlt > 0: too high, so the motor lowers it), clamped to maxArcmin.
size_t lxBuildMal(double polarAltArcmin, double maxArcmin, char *out, size_t cap);

// ---- Catalog file (firmware/esp32/tools/make_catalog.py writes it; keep both in step) ----
constexpr size_t kCatHeaderBytes = 64;
constexpr size_t kCatStarBytes   = 8;
struct CatFile
{
    uint32_t stars;
    uint32_t bands;
    uint32_t tiles;
    float bandDeg;
    float magMax;
};
struct CatBand
{
    uint32_t first;  // first tile of the band
    uint32_t cells;  // RA cells in the band
};
struct CatTile
{
    uint32_t tile;
    uint16_t band;
    uint16_t cell;
};
struct CatStar
{
    float ra;  // degrees, ICRS (J2000)
    float dec;
    float mag;
};
bool catParseHeader(const uint8_t *p, size_t n, CatFile &out);  // false: not a stars.bin v1 or inconsistent
// Offsets in the file: the band table after the header, then (tiles + 1) u32 star starts, then the stars.
size_t catBandsOffset();
size_t catStartsOffset(const CatFile &f);
size_t catStarsOffset(const CatFile &f);
// The tiles that may hold stars within radiusDeg of c (whole bands near a pole). Returns the count, or -1 when more
// than max.
int catConeTiles(const CatFile &f, const CatBand *bands, RaDec c, double radiusDeg, CatTile *out, int max);
CatStar catDecode(const CatFile &f, const CatBand *bands, const CatTile &t, const uint8_t *rec);

// ---- Solver ----
struct SolveStar
{
    float x;  // full-resolution pixels from the frame centre, x right, y down
    float y;
};
struct SolveParams
{
    double scaleMin;   // arcsec per pixel searched
    double scaleMax;
    int parity;        // 0 both, +1 normal (a sky view, east left with north up), -1 mirrored
    double radiusDeg;  // the field centre lies within this of the hint
    double fieldPx;    // radius of the image area the stars come from (the vignetting mask)
    int minMatch;      // accepted only with this many stars matched at the final tolerance
};
struct SolveResult
{
    bool ok;
    RaDec centre;      // of the frame centre, J2000
    double rotDeg;     // position angle of the image's up (-y) direction, north through east, 0..360
    double scale;      // arcsec per pixel
    int parity;
    int matched;
    double rmsArcsec;
    long hypotheses;   // triangle matches tried
    long tiles;        // catalog patches searched
};
struct Star;  // core/Stack.hpp
// Binned star centroids (core/Stack: 4x4 bins of a w x h frame) as solver stars, full-resolution pixels from the
// frame centre; stars farther than maskPx from the centre (the vignetted edge) are dropped. Order kept; returns the
// count.
int solveStarsFromBinned(const Star *in, int n, int w, int h, float maskPx, SolveStar *out);
// img: stars brightest first (at most kSolveMaxImg used); cat: the catalog around the hint (any order). cancel(ctx)
// is called between patches; true ends the search (ok false). Uses heap scratch proportional to nCat.
constexpr int kSolveMaxImg = 40;
SolveResult plateSolve(const SolveStar *img, int nImg, const CatStar *cat, int nCat, RaDec hint, const SolveParams &p,
                       bool (*cancel)(void *), void *ctx);

// The image's position angle (north through east) of date, from a J2000 solve: the up direction precessed with the
// centre (the pole moved about 0.15 deg since 2000, which would bias a polar alignment).
double rotOfDate(RaDec centreJ2000, double rotJ2000, double jd);

// ---- The solver's LX200 commands (hw/Solve holds a lock around every call) ----
// One command at a time: the solve task wants it, the loop takes it for the arbiter, its reply (or none: the reply
// cap) comes back. After stop() nothing but a STOP-class command is wanted or handed out: a STOP between two steps of
// a run (e.g. after :XCA0# and before :MXr) never lets the next one move the mount. A wanted command dropped by
// stop() ends as Lost at once.
class SolveLink
{
  public:
    enum class State : uint8_t
    {
        Free,
        Want,
        Sent,
        Replied,
        Lost,
    };
    bool want(const char *cmd);              // task: false (nothing queued) when stopped, unless it is a STOP
    size_t take(char *out, size_t cap);      // loop: the wanted command, now Sent; 0 when none
    void reply(const char *p, size_t n);     // loop: the Sent command's reply
    void lost();                             // loop: the Sent command got no reply
    void stop();                             // any: a wanted command (not a STOP) becomes Lost; a turn going halts
    void clearStop() { stopped_ = turning_ = false; }  // task: a new run
    // The RA turn's halt, one-shot: turnStarted() before its :MXr, turnEnded() when it is over; haltTurn() (any end but
    // the normal one, and stop()) owes one halt while it turns and ends the turn, so the bridge's own :Q# coming back
    // as a STOP (Arbiter::stops -> stop()) owes none. takeHalt(): the loop writes :Q# at once, once.
    void turnStarted() { turning_ = true; }
    void turnEnded() { turning_ = false; }
    void haltTurn();
    bool takeHalt();
    void release() { state_ = State::Free; } // task: done with the result (a late reply is dropped)
    State state() const { return state_; }
    bool stopped() const { return stopped_; }
    const char *replyText() const { return reply_; }  // NUL-terminated, valid in Replied

  private:
    State state_  = State::Free;
    bool stopped_ = false;
    bool turning_ = false;
    bool halt_    = false;
    char cmd_[32] = {};
    char reply_[96] = {};  // :GX# is the longest (~75)
};

// ---- Polar alignment from solves ----
// The camera frame of a solve in Earth-fixed equatorial axes (x to the meridian at the equator, z to the north
// celestial pole): columns = the frame centre direction, the image's up direction, their cross product. centre is
// of date (JNow), lstDeg the local sidereal time of the exposure.
struct Orient
{
    double m[3][3];
};
Orient solveOrient(RaDec centreNow, double rotDeg, double lstDeg);
// The mount's RA axis from two frames taken with only RA turned between them (any amount of tracking too): the axis
// of the rotation b * a^T, pointing into the site's hemisphere (latDeg's sign). angleDeg: that rotation. False when
// it is under 5 deg (too little to tell).
bool polarAxis(const Orient &a, const Orient &b, double latDeg, double axis[3], double &angleDeg);
// After the mount was moved (ALT/AZ knobs, ALT motor; RA may turn too, DEC must not): the axis moves with the frame.
void polarFollow(const Orient &before, const Orient &after, double axis[3]);
// The axis against the pole, arcmin: alt > 0 = the axis points too high (lower ALT), az > 0 = it points right of the
// pole as seen from behind the mount facing the pole (turn AZ left). Refraction is not modelled.
struct PolarError
{
    double alt;
    double az;
};
PolarError polarError(const double axis[3], double latDeg);

// ---- /api/cam/solve bodies ----
constexpr double kSolveRadiusMax  = 10;  // deg
constexpr double kSolveRadiusMin  = 0.5;
constexpr double kPolarAngleMin   = 15;  // deg of RA between the two polar frames (either sign)
constexpr double kPolarAngleMax   = 90;
enum class SolvePost
{
    Start,       // a fresh exposure (exp, gain)
    Session,     // the last imaging session frame's stars
    Polar,       // polar alignment: solve, turn RA by angle, solve again
    PolarAgain,  // polar alignment: one more solve, the axis follows the knobs
    Alt,         // Correct ALT by the polar result "run"
    Sync,
    Stop,
    BadRequest,
};
struct SolveRequest
{
    double exp;        // s
    int gain;
    double radius;     // deg
    bool hasHint;      // ra/dec given (JNow, deg): used instead of the mount's position
    double ra;
    double dec;
    char time[17];     // phone UTC "YYYYMMDDTHHMMSSZ", "" = none
    double angle;      // polar: RA turn, deg
    bool hasSite;      // polar: lat/lon given
    double lat;
    double lon;        // east positive
    long run;          // alt: the polar result (SolveStatus polarRun) the phone saw
};
// {"exp":2,"gain":4,"radius":5,"time":"...","ra":..,"dec":..} (gain, radius, time, ra+dec optional);
// {"source":"session",...radius/time/ra/dec}; {"polar":true,"exp":..,"lat":..,"lon":..,"time":..,"angle":60,...};
// {"polar":true,"refresh":true,"exp":..,...}; {"alt":true,"run":n}; {"sync":true}; {"stop":true}. Anything else:
// BadRequest.
SolvePost solvePostVerdict(const char *body, size_t n, double defaultRadius, SolveRequest &out);

enum class SolveState : uint8_t
{
    Idle,
    Exposing,
    Solving,
    Moving,  // polar: RA turning between the frames
    Done,
    Failed,
};
const char *solveStateName(SolveState s);  // idle exposing solving moving done failed
enum class SyncState : uint8_t
{
    Idle,
    Busy,
    Ok,
    Failed,
};
struct SolveStatus
{
    SolveState state;
    const char *error;  // nullptr or a token
    bool solved;        // the fields below hold the last good solve
    RaDec now;          // JNow
    double rot;
    double scale;
    bool mirror;
    int stars;          // detected (also on failure)
    int matched;
    double rms;         // arcsec
    bool hasMount;      // mount position known: dRa/dDec
    double dRa;         // arcmin on the sky (RA difference times cos Dec), solved minus mount
    double dDec;
    double seconds;     // solve time
    SyncState sync;
    const char *syncError;  // nullptr or a token ("moved", "nomount") when sync is Failed
    bool polar;         // polar fields follow
    int polarStep;      // 0 none, 1 first frame, 2 moving, 3 second frame, 4 done, 5 failed, 6 refreshing
    bool polarKnown;
    double polarAlt;    // arcmin
    double polarAz;
    double polarAngle;  // deg turned (measured)
    uint32_t polarRun;  // counts polar results (a new axis or a refresh): Correct ALT goes once per value
    bool altDone;       // Correct ALT sent for this polarRun
};
bool solveStatusJson(const SolveStatus &s, char *out, size_t cap);
}  // namespace bridge
