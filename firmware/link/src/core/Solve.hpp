#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "core/Pointing.hpp"

// The pure half of plate solving and polar alignment (hw/Solve): sky math (precession as app/astro.js, gnomonic
// projection, sidereal time), the LX200 text the bridge reads and writes, the star catalog file
// (firmware/link/tools/make_catalog.py), the matcher, the polar axis from two solves and the /api/cam/solve bodies.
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
double gmstDeg(double jd);  // Greenwich mean sidereal time (app/astro.js gmst)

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
// Set home from the solve (the Drive's :XHS, docs/lx200-extensions.md): ":XHS<raSec>,<decArcSec>#" from JNow degrees.
size_t lxBuildHomeFix(double raDeg, double decDeg, char *out, size_t cap);
// Its reply "<result>,<raShift>,<decShift>#": nullptr when taken, else the error token: "homerefused" (not idle or
// tracking, no clock, a fault), "homefar" (not near home), "homepole" (near the pole), "homebig" (correction over
// 5 deg), "homeside" (DEC turned the other way from home), "hometrack" (the mount does not track),
// "nohome" (no or another reply: a Drive before v0.19).
const char *homeFixVerdict(const char *reply, size_t n);
// A taken one's shifts: "1,<raShift>,<decShift>#" -> axis arc-minutes. False for any other reply.
bool homeFixShifts(const char *reply, size_t n, double &raArcmin, double &decArcmin);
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
// -RA_PHYSICAL_LIMIT, west at +RA_PHYSICAL_LIMIT, core::raRingEnds, the same in both hemispheres since m24): raSteps /
// (stepsPerDeg * 15) + tracked hours (trkSteps / trkSpeed / 3600). stepsPerDeg as :XCA0# (the RA stepper's own units).
// latDeg is unused (kept for the callers).
double raAxisHours(long raSteps, double stepsPerDeg, long trkSteps, double trkSpeed, double latDeg);
// The turn by angleDeg (as :MXr, positive = raSteps up) moves the axis by angle / 15 hours (both hemispheres). False when neither
// that turn nor the opposite one (toward home) stays within limitH; else `use` is the angle to send (the asked one
// when it fits).
bool polarTurnFits(double axisH, double angleDeg, double latDeg, double limitH, double &use);

// ---- Sync to a solve: was the mount moved since? ----
// atSolve: the mount's :GR/:GD at the solve; now: re-read before the sync; elapsedS between them. Not moved when the
// position is within maxArcmin either as it was (tracking) or with RA advanced by the sidereal rate (tracking off).
bool syncMountMoved(RaDec atSolve, RaDec now, double elapsedS, double maxArcmin);

// ---- Correct ALT: once per polar result ----
// polarRun: the bridge's count of polar results; run: the one the phone saw; done: Correct ALT (az false) or Correct AZ
// (az true) already sent for the current one. nullptr = go, "nopolar" (no result), "altused" / "azused" (sent
// already, or an older result).
const char *polarAltVerdict(bool polarKnown, uint32_t polarRun, bool done, long run, bool az);
// ":MAL<arcmin>#" from the measured ALT error (polarAlt > 0: too high, so the motor lowers it), clamped to maxArcmin.
size_t lxBuildMal(double polarAltArcmin, double maxArcmin, char *out, size_t cap);

// ---- Correct AZ: once per polar result, as Correct ALT (polarAltVerdict with azDone) ----
// The sign of :MAZ: +1 = a positive :MAZ turns the polar axis right, seen from behind the mount facing the pole (the
// firmware's doc says only "left or right"; its AZ motor direction setting decides). NOT bench-verified: if Correct AZ
// makes the AZ error grow (the automatic loop then stops with "diverging"), flip it here.
constexpr int kMazRightSign = 1;
// ":MAZ<arcmin>#" from the measured AZ error (polarAz > 0: the axis points right of the pole, so it turns left). The
// error is an angle on the sky (polarError scales by cos(alt)); :MAZ turns the AZ axis, the whole mount about the
// vertical, which moves the polar axis by that turn times cos(alt): sent as polarAz / cos(|lat|) AZ-axis arcmin,
// clamped to maxArcmin. 0 when cap is short or |lat| is within 1 deg of 90 (the AZ axis no longer moves the axis).
size_t lxBuildMaz(double polarAzArcmin, double latDeg, double maxArcmin, char *out, size_t cap);
// :XU# "<state>,<date>,<time>,...,<fault>,<axisFaults>,<fitted>,..." -> the state, whether the AZ and ALT motors are
// usable (fitted and no driver fault: axis-id order RA, DEC, AZ, Focus, ALT) and whether date and time are set. False
// when malformed or too short (a Drive without the LCD UI answers "#").
// refused: field 14, how many AZ/ALT moves the Drive's software limit refused (0..9 wrapping; -1: an older Drive sends none).
// lock: field 17, the Drive's setup lock (v0.20): '0' ready, 'c' date/time, 's' site, 'h' home; '\0' = none sent (an older
// Drive): no lock info, never a refusal.
struct XuMotors
{
    int state;
    bool azOk;
    bool altOk;
    bool clock;
    int refused = -1;
    char lock   = '\0';
    int siteSet = -1;  // field 16: 1 a site set (or confirmed) since the Drive's boot, 0 not, -1 no such field
    long pmEpoch = -1; // field 18 (v0.22): the pointing model's geometry epoch 0..65535; -1 none sent (an older Drive: no
                       // :XP at all, no points)
    int stops = -1;    // field 19: the Drive's STOPs since boot, 0..255 wrapping; -1 no such field (an older Drive)
    int nets  = -2;    // field 20: the saved-network list the Drive holds (0..999), -1 none; -2 no such field (it takes
                       // no :XNS / :XNC: core/XnPoller kNoNetsField)
    bool lcd = false;  // field 21: a move started from the Drive's LCD runs (it refuses every other mover meanwhile,
                       // docs/lx200-extensions.md); false with no such field (an older Drive)
    int lcdn = -1;     // field 22: the Drive's LCD-move starts, 0..255 wrapping (as field 19); -1 no such field (core LcdStarts)
};
bool lxParseXuMotors(const char *reply, size_t n, XuMotors &out);
// Field 21 of one :XU# reply alone (false: no such field, malformed or a Drive without the LCD UI).
bool lxXuLcd(const char *reply, size_t n);
// The Drive's refusal of the Link's own :MS# while its LCD runs a move; a run that meets it (or the lcd flag above) ends
// with the reason "lcd" ("The mount's LCD is in use"); no STOP follows: the move is the LCD's.
constexpr const char *kLcdInUseReply = "1LCD in use#";
// The Drive's LCD-move starts from :XU# field 22 (lcdn, 0..255 wrapping): count() only grows, one per start; a run
// snapshots it and every :XU# it reads compares (hw/Solve, as DriveStops for the STOPs), so an LCD step that began and
// ended between two polls (its lcd flag never read as 1) still shows. onXu(-1) (an older Drive, a garbled reply): nothing
// counted and the baseline kept, so a start between a bad reply and the next good one still counts (an older Drive never
// sets a baseline); a Drive reset (the count back down) counts as starts, the safe side. Returns whether this reply
// showed new starts.
class LcdStarts
{
  public:
    bool onXu(int lcdn)
    {
        if (lcdn < 0 || lcdn > 255)
            return false;
        const uint32_t d = last_ < 0 ? 0 : static_cast<uint32_t>((lcdn - last_) & 0xFF);
        last_            = lcdn;
        count_ += d;
        return d != 0;
    }
    uint32_t count() const { return count_; }

  private:
    uint32_t count_ = 0;
    int last_       = -1;
};
// The Drive's LCD took the mount since a run's snapshot of LcdStarts::count(): lcd=1 at this read (field 21), or a start
// counted meanwhile (field 22). shortcut: a step that starts and ends inside one poll AND whose count the Drive does not
// carry (an older Drive) is never seen; upgrade: none needed, the older Drive has no LCD priority either.
inline bool lcdTaken(bool lcd, uint32_t starts, uint32_t runStarts)
{
    return lcd || starts != runStarts;
}
// A read during the Link's own move (hw waitStill): the LCD first ("lcd", no :Q#: an LCD STOP followed by a new LCD move
// within one poll shows both, and a :Q# would stop that move), then a Drive STOP since the run began ("stopped"), else
// nullptr.
inline const char *moveWaitInterrupt(bool lcdTakenNow, bool driveStopped)
{
    return lcdTakenNow ? "lcd" : driveStopped ? "stopped" : nullptr;
}
// A move of the Link's own the Drive refused with a plain "0" (:MX*) or "0#" (:XCM): `why` is the reason it would end with
// ("move", "refused"); `taken`: lcdTaken() at the :XU# read right after. Taken: the refusal was the LCD's priority, "lcd".
const char *lxRefusalReason(const char *why, bool taken);
// Whether a run ending with `why` owes the Drive a :Q#: never for "lcd", the LCD's move is not ours to stop.
bool lxHaltOwed(const char *why);
// The setup lock's error token: "noclock" (as altAzGate), "locksite", "lockhome", nullptr for '0', '\0' (no info) or anything else.
// The polar loop and Set home from solve / Sync refuse to start with it (the Drive would refuse their commands anyway).
const char *lxLockVerdict(char lock);
// The refusals between two reads of :XU# field 14 (the wrap included), -1 when either is unknown. :MAL and :MAZ get no
// reply, so this is the only way to learn the Drive's limit refused one.
int lxLimitRefusals(int before, int after);
// A move that saw `refused` refusals (lxLimitRefusals): "altazlimit" when any (the run ends: the correction would pass
// the mount's AZ/ALT limit), nullptr otherwise or when unknown (< 0). The count is the Drive's, global (any client's), so
// it says that a refusal happened, not which command it was: never read "nothing moved" from it.
// (The token is not "limit": that is the RA turn's, hw/Solve turnRa.)
const char *altAzLimitVerdict(int refused);
// :XGL# "HHMMSS#" (the Drive's local sidereal time) -> degrees. False when malformed.
bool lxParseCompactHms(const char *reply, size_t n, double &deg);

// ---- The Link's ALT/AZ moves (hw/Solve moveAltAz: Correct ALT/AZ, the automatic loop, the guider's nudge) ----
// The gate before every :MAL/:MAZ, from a fresh :XU#. moved: a client's move or STOP since the caller's snapshot
// (Arbiter::interventions). nullptr = go, else in this order "moved", "lcd" (xu.lcd: the Drive's LCD runs a move),
// "nomotor" (a motor asked for is not fitted or its
// driver failed), "noclock" (clock asked for: date or time not set), then with `tracking` the mount must track:
// "stopped" when it is idle after it was seen tracking (`wasTracking`: the LCD's STOP is stopAll, tracking off),
// "notracking" when idle otherwise; "busy" for any state but idle or tracking.
struct AltAzAsk
{
    bool alt;
    bool az;
    bool tracking;
    bool wasTracking;
    bool clock;
};
const char *altAzGate(const XuMotors &xu, const AltAzAsk &ask, bool moved);
// The automatic run's gate before each of its own moves (the first RA turn, both Go homes, the DEC turn) and before
// :XHS, from a fresh :XU# (read false: no reply): nullptr = go, else "moved" (a client's move or STOP since the run
// began), "nomount" (no reply), "lcd" (the Drive's LCD runs a move, :XU# field 21), "trackoff" (idle: the LCD's STOP, which the Link sees only as tracking off, or tracking
// turned off), "busy" (any other state). The mount must track: every step of the run keeps tracking on.
const char *alignMoveGate(bool read, int state, bool moved, bool lcd = false);
// The wait after a move the Link started (:XU# state 3 while the motors run), one :XU# read at a time (read false: no
// reply). Done once the state from before the move (-1: idle or tracking) reads twice after 1.5 s; Stopped when it
// went from tracking to idle, read twice in a row (the LCD's STOP; from idle it cannot be told from the end); Timeout
// after timeoutMs.
enum class MoveWaitStep : uint8_t
{
    Wait,
    Done,
    Stopped,
    Timeout,
};
struct MoveWait
{
    int before;
    uint32_t timeoutMs;
    int off   = 0;
    int still = 0;
    MoveWaitStep step(bool read, int state, uint32_t elapsedMs);
};

// ---- Catalog file (firmware/link/tools/make_catalog.py writes it; keep both in step) ----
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
    float bv = NAN;  // BT-VT (the record's col), NaN when unknown: the sky meter's colour term (m18)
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
// The one stars.bin tile walk (the plate solver's catalog load, hw/Solve; the star chart's cone, core/Stars). Files are
// read through a port: n bytes at `off`, false on a short read.
using CatRead = bool (*)(void *ctx, uint64_t off, uint8_t *buf, size_t n);
struct CatVisit
{
    // The records of tile t read at most (brightest first; the rest are never read). All by default.
    virtual uint32_t cap(const CatTile &) { return UINT32_MAX; }
    // A decoded record (index: its place in stars.bin): 1 next, 0 the rest of this tile is skipped, -1 the walk ends
    // ("stop", the visitor keeps its own reason).
    virtual int star(const CatTile &t, const CatStar &s, uint32_t index) = 0;
    virtual ~CatVisit() = default;
};
// After the header (cf, checked by the caller): the band table into bands (each band's tiles inside the file), the tiles
// within r deg of c (catConeTiles) into tiles (nTiles of them), then each tile's records in file order (brightest
// first) through io (ioBytes, at least 8) to v. nullptr; "catalog" (a read failed, more than maxBands bands, a band or a
// tile's star range that does not add up), "tiles" (more than maxTiles) or "stop" (v ended it).
const char *catWalk(const CatFile &cf, CatRead read, void *ctx, CatBand *bands, uint32_t maxBands, CatTile *tiles,
                    int maxTiles, int &nTiles, uint8_t *io, size_t ioBytes, RaDec c, double r, CatVisit &v);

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
// The inverse: full-resolution pixels from the centre (a solve's, solvePixelOf's) -> star-image pixels of the binned
// w x h frame (cell centres at integers; a binned session's star image is its luminance grid, core/Photometry).
void solveBinnedOf(double x, double y, int w, int h, float &bx, float &by);
// img: stars brightest first (at most kSolveMaxImg used); cat: the catalog around the hint (any order). cancel(ctx)
// is called between patches; true ends the search (ok false). Uses heap scratch proportional to nCat.
// pairs (optional): the final fit's matched pairs, min(matched, pairCap) of them (a pair per image star at most, so
// kMaxPhotPairs holds them all): the image star's x/y as given and the index of its star in `cat`.
constexpr int kSolveMaxImg = 40;
struct SolvePair
{
    float x, y;  // img's
    int cat;     // index into cat
};
constexpr int kMaxPhotPairs = kSolveMaxImg;
SolveResult plateSolve(const SolveStar *img, int nImg, const CatStar *cat, int nCat, RaDec hint, const SolveParams &p,
                       bool (*cancel)(void *), void *ctx, SolvePair *pairs = nullptr, int pairCap = 0);

// Where `sky` falls on a solved frame: full-resolution pixels from the frame centre (solveStarsFromBinned's), from the
// solve's centre, rotation (rotDeg), scale ("/px) and parity (-1 mirrored, else normal), the solver's linear model (its
// small radial term left out). Centre, rotation and sky in one frame (JNow with rotOfDate, or all J2000). False when
// sky is too far from the centre to project or scale is not positive.
bool solvePixelOf(RaDec centre, double rotDeg, double scale, int parity, RaDec sky, double &x, double &y);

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
// pole as seen from behind the mount facing the pole (turn AZ left). The geometric (true) pole.
struct PolarError
{
    double alt;
    double az;
};
PolarError polarError(const double axis[3], double latDeg);
// Refraction (ruling 2026-12-11): a solve reports where its stars truly are, but the camera points where they appear,
// lifted by refraction (about 1' at 45 deg, 2' at 25). The polar run lifts each solved frame (refractOrient: the whole
// orientation turned about the horizontal axis through its centre, so its up direction goes along) before polarAxis,
// which then gives the axis the mount really has, and measures it against the refracted pole, where the sky near the
// pole appears to turn (polarErrorRefracted: alt minus refraction at |lat|; az as polarError).
double refractionArcmin(double trueAltDeg);  // Saemundsson, 10 C and 1010 hPa; 0 below -1 deg
Orient refractOrient(const Orient &o, double latDeg);  // a solveOrient frame lifted to where the camera points
PolarError polarErrorRefracted(const double axis[3], double latDeg);

// ---- The automatic polar loop (hw/Solve): measure, Correct ALT + AZ, refresh, until good enough ----
// Called after each measurement (the first one, then each refresh after a correction). Done: both errors under
// targetArcmin; Diverging: the total error (hypot of both) grew in two rounds in a row (the :MAZ or :MAL sign may be
// wrong; also for a non-finite error, never a move from it); Rounds: maxRounds corrections and still not there; else
// Correct (round counts up: the correction about to go). Host-tested only, not bench-verified.
struct PolarLoop
{
    int round   = 0;   // corrections made (the one in progress included)
    int grew    = 0;   // rounds in a row in which the total grew
    double last = -1;  // the last total, arcmin (-1: none yet)
};
enum class PolarLoopStep : uint8_t
{
    Done,
    Correct,
    Rounds,
    Diverging,
};
PolarLoopStep polarLoopNext(PolarLoop &s, PolarError e, double targetArcmin, int maxRounds);

// ---- Auto exposure (a solve without "exp" or "gain"; cfg::kAutoExp...) ----
// One frame's verdict: Again with the next exposure/gain to try, or Use (this frame is the one to solve). Clipped (more
// than kAutoExpSatPct % of the pixels): the exposure halves (not under kAutoExpMin), else the gain; the exposure never goes
// back above half of one that clipped. Too few stars (under kAutoExpStars): the exposure doubles (up to kAutoExpMax, or
// that ceiling), else the gain (up to kSessionGainMax). Only the auto ones change; Use once neither can, or after kAutoExpTries frames.
struct AutoExposure
{
    double exp;
    int gain;
    bool autoExp;
    bool autoGain;
    int tries   = 0;   // frames judged so far
    double ceil = 0;   // the exposure may not exceed this (0: kAutoExpMax)
};
enum class AutoExpStep : uint8_t
{
    Use,
    Again,
};
AutoExpStep autoExposureNext(AutoExposure &a, int stars, double satPct);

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
    PolarAuto,   // polar alignment, then Correct ALT + AZ and refresh until good enough (the automatic loop)
    Align,       // the automatic alignment: PolarAuto, then Go home, DEC off the pole, solve, :XHS, Go home
    Alt,         // Correct ALT by the polar result "run"
    Az,          // Correct AZ by the polar result "run"
    Sync,
    Stop,
    Pm,          // the pointing model (m25): {"pm":"on"|"off"|"clear"} alone, in SolveRequest pm
    BadRequest,
};
struct SolveRequest
{
    double exp;        // s; 0 = Auto (no "exp": core autoExposureNext)
    int gain;          // 1..kSessionGainMax; 0 = Auto (no "gain", or 0)
    double radius;     // deg
    bool hasHint;      // ra/dec given (JNow, deg): used instead of the mount's position
    double ra;
    double dec;
    char time[17];     // phone UTC "YYYYMMDDTHHMMSSZ", "" = none
    double angle;      // polar: RA turn, deg
    bool hasSite;      // polar: lat/lon given
    double lat;
    double lon;        // east positive
    long run;          // alt / az: the polar result (SolveStatus polarRun) the phone saw
    bool home;         // sync: set home from the solve (:XHS) instead of a Sync
    bool lease;        // the run ends when its status is not read for cfg::kRunLeaseMs (core/Lease)
    bool hasSince;     // align: "since", the page's snapshot of the status "iv" before its autofocus
    long since;
    char pm;           // Pm: 'n' on, 'f' off, 'c' clear
};
// {"exp":2,"gain":4,"radius":5,"time":"...","ra":..,"dec":..} (gain, radius, time, ra+dec optional);
// {"source":"session",...radius/time/ra/dec}; {"polar":true,"exp":..,"lat":..,"lon":..,"time":..,"angle":60,...};
// {"polar":true,"refresh":true,"exp":..,...}; {"polar":true,"auto":true,"exp":..,... as polar}; {"alt":true,"run":n};
// {"az":true,"run":n}; {"sync":true} (with "home":true: set home from the solve); {"stop":true};
// {"polar":true,"auto":true,"align":true,... as polar} the automatic alignment; {"pm":"on"|"off"|"clear"} (no other key)
// the pointing model's Off, On and Clear. "exp" and "gain" are optional (absent:
// Auto); "lease":true on any run that exposes. Anything else: BadRequest.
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
    int polarStep;      // 0 none, 1 first frame, 2 moving, 3 second frame, 4 done, 5 failed, 6 refreshing,
                        // 7 correcting (the automatic loop's ALT/AZ move); the automatic alignment after the loop:
                        // 8 homing (Go home), 9 decturn (DEC off the pole), 10 homesolve, 11 return (Go home)
    int failStep;       // the step a failed polar run was in ("polarAt"), 0 none
    bool polarKnown;
    double polarAlt;    // arcmin
    double polarAz;
    double polarAngle;  // deg turned (measured)
    uint32_t polarRun;  // counts polar results (a new axis or a refresh): Correct ALT goes once per value
    bool altDone;       // Correct ALT sent for this polarRun
    bool azDone;        // Correct AZ sent for this polarRun
    int autoRound;      // the automatic loop: the correction in progress (0: the first measurement)
    int autoRounds;     // its most corrections; 0 = not the automatic loop (no round fields)
    double exp;         // the last frame's exposure, s ("exp"); 0 = none yet (no field)
    int gain;           // and gain ("gain")
    bool homeFixed;     // the automatic alignment's :XHS was taken: "homeRa"/"homeDec", the shifts in axis arcmin
    double homeRa;
    double homeDec;
    uint32_t iv;        // Arbiter::interventions (client STOPs and moves) now ("iv", only when non-zero); the page
                        // sends it back as the align POST's "since"
};
bool solveStatusJson(const SolveStatus &s, char *out, size_t cap);
// The same with ,"pm":<core/Pointing pmBody> before its closing brace (pm nullptr: none, a Drive without the model).
// False only when the status itself does not fit; a pm object that does not fit is left out (the card hides).
bool solveStatusPmJson(const SolveStatus &s, const PmStatus *pm, char *out, size_t cap);

// ---- The pointing model's wire (m25, docs/lx200-extensions.md ":XP") ----
// :XPR# "<raArcsec>,<decArcSec>,<side>,<epoch>,<lstSec>#" -> the Drive's raw position (never the model) in degrees, its
// geometry epoch and LST; side +1 home side (the wire's 0), -1 flipped (the wire's 1). False when malformed or out of range.
struct XprRead
{
    double raDeg, decDeg;
    int side;
    uint16_t epoch;
    double lstDeg;
};
bool lxParseXpr(const char *reply, size_t n, XprRead &out);
// A solve's point (core/Pointing): H = LST - RA_raw, the offsets solved (JNow, as the Drive's) minus raw, each in
// [-180, 180).
PmPoint pmPointOf(const XprRead &raw, RaDec solved, uint32_t ms);
// ":XPT<k>,<arcsec>#", the term rounded to whole arcseconds; 0 when k is not 0..5, the term past 7200 or cap is short.
size_t lxBuildXpt(int k, double arcsec, char *out, size_t cap);
// ":XPA<epoch>,<sides>#"; 0 when sides is not 1..3 (the Drive refuses it: keep collecting) or cap is short.
size_t lxBuildXpa(uint16_t epoch, int sides, char *out, size_t cap);
// Whether the fit goes to the Drive: a fit with a side, not switched Off, and the Drive holds none of ours (`held`
// false), or another side mask, or a term more than kPmPushArcsec from what the Drive took (`sent`, `sentSides`).
constexpr double kPmPushArcsec = 5;
bool pmPushDue(const Pointing::Fit &f, bool off, bool held, const oafe_pointing::Terms &sent, int sentSides);
}  // namespace bridge
