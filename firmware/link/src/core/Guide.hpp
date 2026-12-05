#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"
#include "core/Solve.hpp"

// Autoguiding, the pure half (hw/Guide runs it): calibration of the camera against the RA/DEC axes, the correction for a
// star offset, the guider's state machine, the LX200 pulse commands, which client commands end guiding, and the
// /api/guide bodies. Offsets are full-resolution pixels (star now minus reference), pulses milliseconds: raMs > 0 is
// a West pulse (:Mgw), < 0 East; decMs > 0 North, < 0 South.
namespace bridge
{
constexpr float kSiderealArcsecPerS = 15.0411f;
constexpr double kSiderealRad       = 7.2921158553e-5;  // the sidereal rate, rad/s
constexpr int kGuidePulseMax        = 9999;  // :Mg takes four digits

enum class DecMode : uint8_t
{
    Auto,
    North,  // only North pulses
    South
};

struct GuideSettings
{
    float aggrRa    = cfg::kGuideAggrRa;   // 0..1
    float aggrDec   = cfg::kGuideAggrDec;  // 0..1
    float minPx     = cfg::kGuideMinPx;    // 0..10
    int maxMs       = cfg::kGuideMaxMs;    // kGuideMinPulseMs..kGuidePulseMax
    DecMode decMode = DecMode::Auto;
};

// Pixels the star moves per millisecond of a West pulse (ra) and of a North pulse (dec), and the DEC backlash.
struct GuideCal
{
    bool valid = false;
    float raX = 0, raY = 0;
    float decX = 0, decY = 0;
    float backlashMs = 0;
};
float guideAngle(const GuideCal &c);    // degrees, the RA axis on the frame (atan2 of the West direction)
float guideRateRa(const GuideCal &c);   // px/s
float guideRateDec(const GuideCal &c);  // px/s
float guideScale(const GuideCal &c);    // arcsec per px measured by a calibration: the DEC guide rate over rateDec; 0 without one

// The calibration steps, in order: West, East, North, North, South, South, each cfg::kGuideCalMs. The first North takes
// up any DEC backlash; the first South reverses through it.
constexpr int kGuideCalSteps = 6;
struct GuidePulse
{
    int raMs  = 0;
    int decMs = 0;
};
GuidePulse guideCalPulse(int step);

// From the star's offsets before the steps and after each (pos[0] .. pos[6], x and y): RA from (West - East) / 2 and DEC
// from the second North and the second South (tracking drift cancels), the backlash from how far the first South fell
// short. nullptr on success, else "nora" / "nodec" (an axis moved less than cfg::kGuideCalMinPx per step: tracking off,
// pulses refused, RA near the pole) or "axes" (the two directions are more than 30 degrees off square).
const char *guideCalibrate(const float pos[kGuideCalSteps + 1][2], int ms, GuideCal &out);

// An offset split along the axes: the West / North pulse (ms) that would move the star by it. False when the
// calibration is not usable (axes parallel).
struct GuideAxes
{
    float ra;
    float dec;
};
bool guideAxes(const GuideCal &c, float dx, float dy, GuideAxes &out);

// The correction for an offset: minus aggressiveness times the axis error (RA blended with `raMemory`, the previous
// blended error, by cfg::kGuideHysteresis; updated), nothing inside the deadband (minPx along that axis) or under
// cfg::kGuideMinPulseMs, at most maxMs, DEC limited to one direction by decMode.
GuidePulse guideCorrect(const GuideCal &c, const GuideSettings &s, const GuideAxes &a, float &raMemory);

// DEC backlash on guide pulses (the bridge is its one owner: the Robin never lengthens a pulse, it only books the DEC
// guide steps for its own slack model). A DEC pulse that reverses the last one (lastDir: -1 South, +1 North, 0 unknown,
// updated) gets the calibration's backlash added, at most capMs, so it starts by taking up the slack the last
// direction left. The first pulse of a run (unknown) gets none. Returns the pulse to send (kGuidePulseMax at most).
int guideDecTakeUp(int decMs, int8_t &lastDir, float backlashMs, int capMs);

// ":Mgw0500#" for a pulse of `ms` on an axis (ra true: w/e by sign, else n/s); 0 when ms is 0 or cap is short.
size_t guidePulseCmd(bool ra, int ms, char *out, size_t cap);

// Why a client command ends guiding, or nullptr: "stopped" any :Q..., "tracking" :MT0#, "moved" any other command that
// moves the mount (GoTo, park, home, jog, manual slew, step moves) except guide pulses, tracking on and focus.
const char *guideStopReason(const char *cmd, size_t len);

// :XU# state field 1 = Tracking (docs/lx200-extensions.md): the only state guide pulses are sent in.
bool guideMountTracking(const char *reply, size_t n);

// ---- Polar correction from the DEC drift (opt-in "polarFix"; host-tested only, not bench-verified) ----
// The drift method. With the polar axis off by E (ALT, > 0 too high) and A (AZ, > 0 right of the pole facing it, an
// angle on the sky), as core/Solve PolarError, a star at hour angle H drifts in declination against the mount
// (north positive) at
//     dDec/dt = -w * (s * E * sin(H) + A * cos(H))
// with w the sidereal rate (rad/s) and s = +1 north of the equator, -1 south (small angles; the star's declination
// drops out). Near the meridian (H ~ 0) the drift is the AZ error, near the east or west horizon (H ~ +-90 deg) the ALT
// error. One rate measured at one H gives the error's component along the unit vector u = (s sin H, cos H):
// e.u = -rate / w. driftPolarError returns that component as an error (E, A) = (e.u) u, the smallest error that
// explains the drift: taking it out never overshoots the true error, and later windows at other hour angles see the
// rest. decRate in arcsec/s, the result in arcmin.
PolarError driftPolarError(double decRateArcsecPerS, double haDeg, double latDeg);
// A least-squares line through (t, y), kept as running sums (no sample buffer).
struct DriftFit
{
    int n     = 0;
    double st = 0, sy = 0, stt = 0, sty = 0, syy = 0;
    void add(double t, double y);
    bool slope(double &b, double &sigma) const;  // slope and its standard error; false under 3 samples or no spread
};
// The nudge for an estimated error: at most perNudge (both axes scaled together, as the length hypot(alt, az)) and at
// most what is left of the night's total.
PolarError driftNudgeCap(PolarError e, double perNudge, double left);
// A nudge the guider wants: the window's DEC rate (arcsec/s), the most it may move (arcmin, the caps applied) and the
// window's middle (millis). Its size |rate| / w is the same at any hour angle; the split into ALT and AZ needs the hour
// angle, which the Link reads from the Drive when the nudge goes (hw/Solve: :XGL# LST, :GR# RA, :Gt# latitude).
struct DriftNudge
{
    double rate;
    double cap;
    uint32_t midMs;
};
// The move for a nudge: the hour angle at the window's middle (LST - RA now, back-dated from nowMs to midMs at the
// sidereal rate, -180..180, west positive) into haMid, then driftPolarError capped at n.cap.
PolarError driftNudge(const DriftNudge &n, double lstDeg, double raDeg, uint32_t nowMs, double latDeg, double &haMid);

enum class GuideState : uint8_t
{
    Idle,
    Calibrating,
    Guiding,
    Lost,  // the last frames had no usable star (still guiding)
    Failed
};
enum class GuideSource : uint8_t
{
    Session,  // the imaging session's frames against its reference frame
    Loop      // the bridge's own short exposures (also every calibration)
};
const char *guideStateName(GuideState s);

// One measured frame: the star field's offset to the reference (ok false: no match), the matched pairs and stars found,
// and when its exposure began and ended (millis; begin may be early, end late: the settle rule stays safe).
struct GuideFrame
{
    bool ok;
    float dx;
    float dy;
    int matches;
    int stars;
    uint32_t startMs;
    uint32_t endMs;
};

// The guider. Single-threaded: hw/Guide calls it under its mutex.
class Guider
{
  public:
    GuideCal cal{};
    GuideSettings set{};
    float arcsecPerPx = 0;  // the optics' pixel scale (hw/Guide sets it from hw/Optics); 0: the calibration's
    float scale() const { return arcsecPerPx > 0 ? arcsecPerPx : guideScale(cal); }  // px -> arcsec of the graph and RMS

    bool calibrate();             // false while running
    bool start(GuideSource src);  // false while running or without a calibration
    void stop(const char *error); // nullptr: idle, else failed with that token; drops a pulse not yet sent
    bool running() const { return st_ == GuideState::Calibrating || st_ == GuideState::Guiding || st_ == GuideState::Lost; }
    GuideState state() const { return st_; }
    GuideSource source() const { return src_; }
    const char *error() const { return err_; }
    // Bumped by calibrate() and start(): the loop source takes its next frame as the new reference.
    uint32_t epoch() const { return epoch_; }
    // A new calibration since the last call (hw/Guide stores it).
    bool takeNewCal();

    // Polar correction from the DEC drift (driftPolarError). Opt-in; the setting is kept in its own NVS key (GuideSettings
    // and the stored layout stay as they are). While guiding (not lost) each counted frame adds the star's DEC position
    // without the guider's corrections (the offset minus the DEC pulses sent, the backlash take-up left out) to a fit;
    // a window of cfg::kGuideDriftWindowMs and cfg::kGuideDriftMinSamples whose slope stands cfg::kGuideDriftSigmas
    // standard errors clear of zero, worth at least cfg::kGuideDriftMinArcmin, makes a nudge due (capped:
    // cfg::kGuideNudgeMaxArcmin, a field shift of half kGuideMaxPx, and the night's cfg::kGuideNudgeNightArcmin, counted
    // over this Guider's life: one Link boot). A due nudge holds new pulses back; the camera task takes it between frames
    // (takeNudge: never with a pulse pending or settling), frames are ignored until nudgeEnd; the guider re-centres the
    // star with RA/DEC pulses as usual (the calibration stays valid; a lone star must follow the pulses as the
    // calibration predicts, within cfg::kGuideRecentreFrames frames) and a new window starts once
    // it is back near the reference (the re-centring reverses DEC: its backlash stays out of the fit). The first window
    // after a nudge must show a smaller drift along the same direction, else the correction turns off ("diverging").
    bool polarFix = false;
    bool nudgeDue() const { return nudgeDue_; }
    bool nudging() const { return nudging_; }
    // Camera task, between frames: the nudge due, once; it counts against the night from here.
    bool takeNudge(uint32_t nowMs, DriftNudge &out);
    // The nudge is over: error nullptr = done (a new window, then the check); moved false = nothing moved (refunded);
    // "nomotor" / "noclock" / "nosite" / "altazlimit" turn the correction off for this run (guiding goes on); any other error ends
    // guiding with it. applied / haDeg: the move made and the hour angle it was split at (status).
    void nudgeEnd(const char *error, bool moved, PolarError applied, double haDeg);
    // off idle nomotor noclock nosite altazlimit diverging budget nudging due collecting
    const char *driftState() const;
    double nightUsed() const { return used_; }
    int nudges() const { return nudges_; }
    PolarError lastNudge() const { return lastNudge_; }
    double lastRate() const { return rate_; }  // arcsec/s, the last window's fit
    double lastHa() const { return rateHa_; }  // deg, the hour angle the last nudge was split at
    const DriftFit &fit() const { return fit_; }
    uint32_t windowMs() const { return fit_.n ? lastMs_ - winMs_ : 0; }  // the current window's span so far

    void onFrame(const GuideFrame &f);

    // The pulse waiting for the loop task, once (it then asks the mount and calls sent() or refused()).
    bool ask(GuidePulse &p, uint32_t &id);
    void sent(uint32_t id, uint32_t nowMs);
    void refused(uint32_t id, const char *error);  // e.g. "notracking", "norobin": stops
    bool pulsePending() const { return pending_; }
    bool asked(uint32_t id) const { return pending_ && asked_ && id == id_; }  // that pulse waits for sent()/refused()

    // Status
    bool hasLast() const { return hasLast_; }
    float lastDx() const { return lastDx_; }
    float lastDy() const { return lastDy_; }
    GuidePulse lastPulse() const { return lastPulse_; }
    int lastStars() const { return lastStars_; }
    int historyCount() const { return histN_; }
    void history(int i, float &ra, float &dec) const;  // oldest first, arcsec
    void rms(float &ra, float &dec, float &total) const;
    int calStep() const { return step_; }

  private:
    void request(const GuidePulse &p);
    bool settled(const GuideFrame &f, float maxOverlap) const;
    void fail(const char *e) { stop(e); }

    GuideState st_    = GuideState::Idle;
    GuideSource src_  = GuideSource::Loop;
    const char *err_  = nullptr;
    uint32_t epoch_   = 0;
    bool newCal_      = false;
    int step_         = 0;  // calibration: positions taken
    float pos_[kGuideCalSteps + 1][2]{};
    uint8_t fails_    = 0;
    float raMem_      = 0;
    int8_t decDir_    = 0;  // the last DEC pulse sent while guiding: -1 South, +1 North, 0 none yet
    // drift
    void driftSample(const GuideFrame &f, float aDec);
    int decEff_       = 0;    // the pending pulse's DEC ms without the backlash take-up
    double decSum_    = 0;    // DEC ms sent since start(), take-up left out (North positive)
    DriftFit fit_{};
    uint32_t winMs_   = 0;    // the window's first sample (frame middle)
    uint32_t lastMs_  = 0;    // the last sample
    bool nudgeDue_    = false;
    bool nudging_     = false;
    const char *off_  = nullptr;  // the correction is off for this run: nomotor, noclock, nosite, altazlimit, diverging
    bool recentre_    = false;  // after a nudge: no samples until the star is back within kGuideJumpPx / 2
    bool recFirst_    = false;  // the first frame after a nudge: taken where it is
    int recFrames_    = 0;      // frames since the nudge while re-centring (cfg::kGuideRecentreFrames)
    float predX_ = 0, predY_ = 0;  // the move the pulses sent since the last counted frame should make, px
    DriftNudge due_{};
    double charge_    = 0;    // arcmin the due nudge counts against the night
    bool check_       = false;  // the first window after a nudge checks it
    double checkRate_ = 0;      // that nudge's DEC rate
    PolarError lastNudge_{};
    double used_      = 0;    // arcmin moved (or owed) this Link boot
    int nudges_       = 0;
    double rate_ = 0, rateHa_ = 0;
    bool haveOk_      = false;
    float okX_ = 0, okY_ = 0;  // last accepted offset
    // pulses
    bool pending_     = false;
    bool asked_       = false;
    uint32_t id_      = 0;
    GuidePulse pulse_{};
    bool everSent_    = false;
    uint32_t pulseStart_ = 0;
    uint32_t pulseEnd_   = 0;  // settle included
    // status
    bool hasLast_     = false;
    float lastDx_ = 0, lastDy_ = 0;
    GuidePulse lastPulse_{};
    int lastStars_    = 0;
    float hist_[cfg::kGuideHistory][2]{};
    int histHead_     = 0;
    int histN_        = 0;
};

// ---- API ----
enum class GuideOp : uint8_t
{
    Bad,
    Calibrate,
    Start,
    Stop,
    Set
};
struct GuideRequest
{
    GuideOp op = GuideOp::Bad;
    GuideSource source = GuideSource::Loop;
    double exp = cfg::kGuideLoopExp;  // loop source and calibration
    int gain   = cfg::kGuideLoopGain;
    // Set: any subset
    bool hasAggrRa = false, hasAggrDec = false, hasMinPx = false, hasMaxMs = false, hasDecMode = false;
    GuideSettings set{};
    bool hasPolarFix = false;  // Set: the polar correction on or off (Guider::polarFix, its own NVS key)
    bool polarFix    = false;
};
// POST /api/guide: {"calibrate":true[,"exp":s,"gain":n]}, {"start":true[,"source":"loop|session","exp":s,"gain":n]},
// {"stop":true}, or settings
// alone {"aggrRa":0.7,"aggrDec":0.7,"minPx":0.5,"maxMs":2000,"decMode":"auto|north|south","polarFix":false} (any
// subset). exp cfg::kGuideExpMin..kGuideExpMax, gain 1..16. Anything else or out of range: Bad.
GuideRequest parseGuidePost(const char *body, size_t n);
void guideApply(const GuideRequest &r, GuideSettings &s);  // the Set keys present

// GET /api/guide: {"state":"...","source":"loop|session","calibrated":bool,"angle":deg,"rateRa":px/s,"rateDec":px/s,
// "backlash":ms,"scale":"/px (the optics', else the calibration's),"calScale":"/px (the calibration's, 0 without),"step":n,"last":{"dx","dy","raMs","decMs","stars"}|null,"rms":{"ra","dec","total"},
// "history":[[ra,dec],...],"set":{...,"polarFix":bool},"drift":{"state":"...","samples":n,"windowS":s,"rate":"/min,
// "ha":deg,"nudges":n,"used":',"lastAlt":',"lastAz":'}[,"error":"..."]} (rms and history in arcsec; drift:
// Guider::driftState, the current window, the last fit's DEC rate, the hour angle of the last nudge, the nudges and
// arcmin of this Link boot, the last nudge). False when it does not fit cap.
bool guideStatusJson(const Guider &g, char *out, size_t cap);
}  // namespace bridge
