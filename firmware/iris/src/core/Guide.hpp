#pragma once

#include <cstddef>
#include <cstdint>

#include "IrisConfig.hpp"
#include "core/Solve.hpp"

// Autoguiding, the pure half (hw/Guide runs it): calibration of the camera against the RA/DEC axes, the correction for a
// star offset, the guider's state machine, the LX200 pulse commands, which client commands pause or stop guiding, the
// automatic guiding supervisor (GuideAuto), one calibration per camera position and its NVS record, and the /api/guide
// bodies. Offsets are full-resolution pixels (star now minus reference), pulses milliseconds: raMs > 0 is
// a West pulse (:Mgw), < 0 East; decMs > 0 North, < 0 South.
namespace iris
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

// The calibration steps, in order: West, East, North, North, South, South, each cfg::kGuideCalMs but the first South,
// cfg::kGuideCalSouthMs (v0.22: was kGuideCalMs, so a backlash past it read as the ceiling). The first North takes up any
// DEC backlash; the first South reverses through it.
constexpr int kGuideCalSteps = 6;
struct GuidePulse
{
    int raMs  = 0;
    int decMs = 0;
};
GuidePulse guideCalPulse(int step);

// From the star's offsets before the steps and after each (pos[0] .. pos[6], x and y): RA from (West - East) / 2 and DEC
// from the second North and the second South (tracking drift cancels), the backlash from how far the first South
// (cfg::kGuideCalSouthMs) fell short, the tracking drift taken off it per step (tMs, the frames' times, ms: by the
// time between them, the long step's longer; nullptr: equal steps). nullptr on success, else "nora" / "nodec" (an axis moved less than cfg::kGuideCalMinPx per step: tracking off,
// pulses refused, RA near the pole) or "axes" (the two directions are more than 30 degrees off square).
const char *guideCalibrate(const float pos[kGuideCalSteps + 1][2], int ms, GuideCal &out, const uint32_t *tMs = nullptr);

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

// DEC backlash on guide pulses (Iris is its one owner: Motus never lengthens a pulse, it only books the DEC
// guide steps for its own slack model). A DEC pulse that reverses the last one (lastDir: -1 South, +1 North, 0 unknown,
// updated) gets the calibration's backlash added, at most capMs, so it starts by taking up the slack the last
// direction left. The first pulse of a run (unknown) gets none. Returns the pulse to send (kGuidePulseMax at most).
int guideDecTakeUp(int decMs, int8_t &lastDir, float backlashMs, int capMs);

// ":Mgw0500#" for a pulse of `ms` on an axis (ra true: w/e by sign, else n/s); 0 when ms is 0 or cap is short.
size_t guidePulseCmd(bool ra, int ms, char *out, size_t cap);

// What a client command means for guiding (v0.21; was guideStopReason). Every class but None and TrackOn ends a run at
// submit (and drops Iris's queued pulses); then automatic guiding (GuideAuto) resumes by itself after a Pause once
// the mount has settled, and after a stop class only once tracking is on again.
// - Stop: :Q# (stops every axis and tracking), and any other :Q... spelling but the directional ones (conservative);
// - Park :hP#; Home :hF#, :MHR..., :MHD... (homing by the hall sensors);
// - TrackOff :MT0#; TrackOn :MT1# (no stop: it lets a stop wait end);
// - Pause: every other command that moves the mount (GoTo, jog, its end :Qa# :Qe# :Qw# :Qn# :Qs#, which leave tracking
//   on, manual slew, step moves, move by angle, AZ/ALT moves and hold runs, drift alignment), an isMotion row;
// - None: guide pulses (another guider's too), the focuser (:F..., :XCM3,...), anything that does not move.
enum class GuideCmd : uint8_t
{
    None,
    Pause,
    Stop,
    Park,
    Home,
    TrackOff,
    TrackOn
};
GuideCmd guideCmdOf(const char *cmd, size_t len);
// The error a calibration run it interrupts ends with (as before v0.21): "stopped" (Stop), "tracking" (TrackOff),
// "moved" (Pause, Park, Home); nullptr for None and TrackOn.
const char *guideCmdError(GuideCmd c);

// :XU# state field 1 = Tracking (docs/lx200-extensions.md): the only state guide pulses are sent in.
bool guideMountTracking(const char *reply, size_t n);
// The mount as one :XU# reply shows it: Unknown (no reply, "#" or malformed), Tracking (1), Moving (2 Slewing, 3 Jogging,
// 4 Parking, 5 Homing, as MotusMotion), Idle (0, 6 Parked, 7 Fault: not tracking, not moving), Lcd (field 21: a move
// started from Motus's LCD runs, whatever the state says: guiding pauses as for Moving, and a calibration ends "lcd").
enum class XuMount : uint8_t
{
    Unknown,
    Idle,
    Tracking,
    Moving,
    Lcd
};
XuMount guideXuMount(const char *reply, size_t n);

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
// A least-squares line through (t, y), kept as running sums (no sample buffer). cut() (v0.22, a dither) starts a new
// segment with its own offset and the same slope: the step between segments never reads as drift.
struct DriftFit
{
    int n     = 0;  // samples, all segments
    double st = 0, sy = 0, stt = 0, sty = 0, syy = 0;  // the open segment's sums
    int m     = 0;  // the open segment's samples
    int segs  = 0;  // closed segments with samples
    double cxx = 0, cxy = 0, cyy = 0;  // the closed segments' centred sums
    void add(double t, double y);
    void cut();
    bool slope(double &b, double &sigma) const;  // slope and its standard error; false without 1 degree of freedom left
                                                 // (3 samples in one segment) or no spread
};
// The nudge for an estimated error: at most perNudge (both axes scaled together, as the length hypot(alt, az)) and at
// most what is left of the night's total.
PolarError driftNudgeCap(PolarError e, double perNudge, double left);
// A nudge the guider wants: the window's DEC rate (arcsec/s), the most it may move (arcmin, the caps applied) and the
// window's middle (millis). Its size |rate| / w is the same at any hour angle; the split into ALT and AZ needs the hour
// angle, which Iris reads from Motus when the nudge goes (hw/Solve: :XGL# LST, :GR# RA, :Gt# latitude).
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
    Loop      // Iris's own short exposures (also every calibration)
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
    // False while running or without a calibration. nowMs (0: none) is when the run starts: frames that began before it
    // (exposed during the move or settle before a resume) are ignored. The session source measures from the first frame
    // it accepts (its offset to the session's reference becomes the origin), so a run started mid-session never pulls the
    // mount back to where the session began (a nudge or a jog moved the field on purpose).
    bool start(GuideSource src, uint32_t nowMs = 0);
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
    // over this Guider's life: one Iris boot). A due nudge holds new pulses back; the camera task takes it between frames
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

    // Dithering (v0.22, session source only). Asks for dither n (1, 2, ...: guideDitherOffset) with the next frame
    // (hw/Session asks just before it hands that frame over): that frame's pulse also carries the move to the
    // pattern's point n (its DEC part with the usual take-up; the RA part alone with a one-way decMode), and the first
    // settled frame after it becomes the reference as measured (the drift fit gets a new segment: core DriftFit cut).
    // False when it does not guide the session's frames now (idle, calibrating, lost, the loop source, a polar nudge due
    // or running, re-centring after one). A frame that is not used (no match, not settled, ...) drops it.
    bool ditherNext(int n);
    // A dither waits for its frame, its pulse, or the pulse's end plus cfg::kGuideDitherSettleMs; false once the run
    // stopped (a refused pulse, a STOP).
    bool dithering(uint32_t nowMs) const;
    int dithers() const { return dithers_; }  // moves made this Guider's life
    uint32_t ditherEndMs() const { return pulseEnd_ + cfg::kGuideDitherSettleMs; }  // the last move settled (millis)

    // The pulse waiting for the loop task, once (it then asks the mount and calls sent() or refused()).
    bool ask(GuidePulse &p, uint32_t &id);
    void sent(uint32_t id, uint32_t nowMs);
    void refused(uint32_t id, const char *error);  // e.g. "notracking", "nomotus": stops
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
    // The mean time between the history's samples (their frames' ends), seconds; 0 with fewer than two. The page
    // labels the graph's time marks from it.
    float historyPeriodS() const;
    // The newest sample's frame end (millis; 0 without one): core/MountWatch tells a new one by it.
    uint32_t historyEndMs() const
    {
        return histN_ ? histMs_[(histHead_ + cfg::kGuideHistory - 1) % cfg::kGuideHistory] : 0;
    }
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
    uint32_t posMs_[kGuideCalSteps + 1]{};  // each position's frame middle
    uint8_t fails_    = 0;
    float raMem_      = 0;
    int8_t decDir_    = 0;  // the last DEC pulse sent while guiding: -1 South, +1 North, 0 none yet
    uint32_t startMs_ = 0;  // start()'s nowMs: earlier frames do not count (0: all count)
    bool originSet_   = false;  // session source: the origin is taken
    float ox_ = 0, oy_ = 0;     // session source: the first accepted frame's offset, subtracted from later ones
    // dither
    enum class Dither : uint8_t
    {
        None,
        Asked,  // waits for its frame
        Moving  // its pulse is pending, or sent and settling
    };
    Dither dither_    = Dither::None;
    bool reref_       = false;  // the first settled frame after a dither becomes the reference (session source)
    float ditherPx_   = 0;      // the planned step of the dither(s) since the last reference, px
    int ditherN_      = 0;
    int dithers_      = 0;
    float curX_ = 0, curY_ = 0;  // the setpoint's offset from the run's origin, px (the dither point reached)
    int raEff_        = 0;    // the pending pulse's RA ms without a dither's move
    // drift
    void driftSample(const GuideFrame &f, float aDec);
    int decEff_       = 0;    // the pending pulse's DEC ms without the backlash take-up or a dither's move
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
    double used_      = 0;    // arcmin moved (or owed) this Iris boot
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
    uint32_t histMs_[cfg::kGuideHistory]{};  // each sample's frame end (millis)
    int histHead_     = 0;
    int histN_        = 0;
};

// ---- Recalibrate hint (v0.22) ----
// The camera's turn against a calibration, from a plate solve (its J2000 centre in degrees, rotDeg, scale and parity as
// core/Solve SolveResult): the frame direction a West pulse moves the star (guideAngle) minus the frame direction of
// sky east on the solved frame (solvePixelOf), degrees -180..180. The same camera keeps it; a camera turned by x
// changes it by x (one way or the other with the parity). kGuideAngleNone without a calibration or a projection, or
// for a solve more than cfg::kGuideDecCompMaxDeg from the equator (near the pole the RA axis on the frame carries the
// polar error: no hint and no baseline from it).
double guideRotation(const GuideCal &c, RaDec centre, double rotDeg, double scale, int parity);
// Whether a solve's turn d says "recalibrate" for a position whose baseline is `base` (GuidePosMeta::rot). The first
// solve after a calibration (base not known) checks d against the RA axis only up to 180 degrees (a West pulse moves the
// star east or west by Motus's sign; both guide well) and becomes the baseline when within cfg::kGuideRotateDeg;
// every later one compares with the baseline over the full circle (a camera turned upside down, a pier flip). A hint
// only: the calibration stays usable.
bool guideRotated(double d, float &base);

// Dither point n (1, 2, ...) as the setpoint's offset from the run's origin, px: the Halton (2, 3) sequence over
// +-cfg::kGuideDitherPx, so points spread over the square and never repeat; n <= 0: (0, 0).
void guideDitherOffset(int n, float &dx, float &dy);

// ---- One calibration per camera position (v0.21) ----
constexpr float kGuideAngleNone = 1000;  // a DEC or rotation not known (any value over 360)
inline bool guideAngleKnown(double a) { return a > -360 && a < 360; }
// The calibration of one camera position (core/Optics opticsFinder: eyepiece or finder), the pixel scale (arcsec/px, the
// optics', 0 when none was known) it was made at and when (UTC seconds, 0 unknown).
struct GuidePosCal
{
    GuideCal cal;
    float scale;
    uint32_t utc;
};
static_assert(sizeof(GuidePosCal) == 32, "GuidePosCal is stored (GDE2)");
constexpr int kGuidePosEyepiece = 0;
constexpr int kGuidePosFinder   = 1;
// The calibration to guide with at the pixel scale and the mount's DEC now: the stored px/ms rates times madeAt / now
// (the star moves fewer pixels per ms at a coarser scale; angle and backlash stay), and the RA rates times
// cos(decNow) / cos(decMade) (an RA pulse moves the star cos(dec) times as far on the sky), each |DEC| taken as at most
// cfg::kGuideDecCompMaxDeg. Invalid when there is none or the scales differ by the solve's offer rule (core/Optics
// opticsScaleNear: 30 % or more): "needs a new calibration". No scale rescale when either scale is unknown (0), no DEC
// rescale when either DEC is (kGuideAngleNone). The stored record is never rewritten by this.
GuideCal guideCalAt(const GuidePosCal &p, double scaleNow, double decMade = kGuideAngleNone,
                    double decNow = kGuideAngleNone);

// The settings that drive automatic guiding, stored with the calibrations: the guide loop's exposure (s) and gain (the
// finder loop and a calibration that names none), the settle time after a move (s), "Guide automatically" and "Centre
// after every GoTo" (stored only: the framing slice uses it).
struct GuidePrefs
{
    float loopExp      = static_cast<float>(cfg::kGuideLoopExp);
    uint8_t loopGain   = cfg::kGuideLoopGain;
    uint8_t settleS    = cfg::kGuideAutoSettleS;
    bool autoOn        = true;
    bool centreGoto    = true;
};
static_assert(sizeof(GuidePrefs) == 8, "GuidePrefs is stored (GDE2)");
bool guidePrefsValid(const GuidePrefs &p);  // every field in its POST range

// The NVS record "guide". GDE1 (v0.20 and earlier): one calibration and the settings, frozen here; GDE2: the settings,
// the prefs and one calibration per position (the v0.22 DEC and hint baseline: GuideMeta, its own key).
constexpr uint32_t kGuideStoreV1 = 0x31454447;  // "GDE1"
constexpr uint32_t kGuideStoreV2 = 0x32454447;  // "GDE2"
struct GuideStoreV1
{
    uint32_t magic;
    GuideCal cal;
    GuideSettings set;
};
static_assert(sizeof(GuideStoreV1) == 48, "GDE1 layout changed");
struct GuideStore
{
    uint32_t magic = kGuideStoreV2;
    GuideSettings set{};
    GuidePrefs prefs{};
    GuidePosCal pos[2]{};  // kGuidePosEyepiece, kGuidePosFinder
};
static_assert(sizeof(GuideStore) == 96, "GDE2 layout changed");
enum class GuideLoad : uint8_t
{
    None,     // nothing usable: out is the defaults
    Current,  // a GDE2 record (prefs out of range: their defaults)
    Migrated  // a GDE1 record: its calibration became the eyepiece's, made at scaleNow (the optics at the upgrade's
              // boot: unchanged optics keep it usable), date unknown; store it again in the new layout
};
GuideLoad guideStoreLoad(const void *blob, size_t len, double scaleNow, GuideStore &out);

// v0.22, its own NVS key beside "guide" (as the polar fix's), so the GDE2 record stays as v0.21 reads it (a downgrade
// keeps the calibrations): per position the mount's DEC a calibration was made at and the recalibrate hint's baseline
// (guideRotated), with the calibration's date and RA rate to tell it belongs to the calibration stored now.
struct GuidePosMeta
{
    float dec    = kGuideAngleNone;
    float rot    = kGuideAngleNone;
    uint32_t utc = 0;
    float raX    = 0;
};
constexpr uint32_t kGuideMetaMagic = 0x31584447;  // "GDX1"
struct GuideMeta
{
    uint32_t magic = kGuideMetaMagic;
    GuidePosMeta pos[2]{};
};
static_assert(sizeof(GuideMeta) == 36, "GuideMeta is stored");
// The meta for this calibration (its utc and raX, taken when it is made).
GuidePosMeta guideMetaOf(const GuidePosCal &p, double decMade);
// The stored record (any blob: none, short, another magic: all unknown); an entry that does not match its position's
// calibration in `store` (none stored, or one made since, e.g. by a v0.21 Iris after a downgrade) is unknown, keyed to
// the calibration there now (so a baseline taken later sticks).
GuideMeta guideMetaLoad(const void *blob, size_t len, const GuideStore &store);

// ---- Automatic guiding (v0.21: no Start button; Iris decides, with no phone connected too) ----
// The supervisor (pure; hw/Guide runs it in the guide task). It decides whether the guider should run and says why or
// why not. Eyepiece: guides during every light imaging session (the session's frames). Finder: whenever the mount
// tracks (Iris's own guide loop), paused while live view holds the camera. Both need the position's calibration.
// Keep centred (GuideAutoIn::keep) makes the eyepiece guide as the finder does, from the Frame loop's frames.
// - Pause (a client move, or an :XU# that shows the mount moving: the LCD's moves too): paused:moving until an :XU#
//   whose poll went out after the last move shows Tracking and not moving, then paused:settling for the settle time.
// - Stop class (STOP, park, home, tracking off; an :XU# that shows tracking off: the LCD's STOP; a lost :XU# reply):
//   waiting:<reason> until tracking is on again: an :XU# (poll after the event) that shows not tracking, or a client
//   :MT1#, then one that shows Tracking; then the settle time. A STOP that left tracking on waits.
// - The guider's own polar nudge moves ALT/AZ (Motus reports Jogging): :XU# polls sent while it runs or before it
//   ended do not count as a move.
// - Live view at the finder and another run (a solve, autofocus, update: "busy") hold it as live and
//   paused:busy; once they end it settles again (paused:settling) before it resumes, and only while the mount tracks.
// - A run that failed on its own (lost, nostar, a loop error) stays failed:<error> until something else interrupts it
//   (a move, a stop, the session's end, ...): never restarted every tick (each loop start re-inits the sensor).
struct GuideAutoIn
{
    bool on;           // "Guide automatically"
    bool camera;       // the camera is ready
    bool finder;       // the camera position (core/Optics opticsFinder)
    bool cal;          // the position's calibration is usable (guideCalAt valid)
    bool calStale;     // there is one, but made at a pixel scale too far from today's (nocal reason "scale")
    bool session;      // a light imaging session is queued or exposing (darks and the guide loop do not count)
    bool live;         // live view holds or asks for the camera
    bool busy;         // another run holds the camera or the mount (solve, autofocus, dark frames,
                       // a session at the finder)
    bool calibrating;  // the guider calibrates (the user's run)
    bool keep = false; // Keep centred (v0.21): the Frame loop runs at the eyepiece with Keep centred on and no session:
                       // the eyepiece guides from the loop's frames whenever the mount tracks, as the finder does
    bool bench = false; // a sky test session (m21) or a Moon run (m23) is queued or exposing: guiding and dither are
                        // off for it (Busy)
};
enum class GuideAutoState : uint8_t
{
    Off,
    Calibrating,
    NoCamera,
    NoCal,
    Waiting,
    Paused,
    NoSession,
    Live,
    Busy,
    Failed,
    Guiding
};
// "off" "calibrating" "nocamera" "nocal" "waiting" "paused" "nosession" "live" "paused" (Busy) "failed" "guiding"
const char *guideAutoName(GuideAutoState s);
class GuideAuto
{
  public:
    void command(GuideCmd c, uint32_t nowMs);  // a client command at submit (also POST /api/guide {"stop":true}: Stop)
    // An :XU# reply (Unknown: none came); sentMs: when its poll went out; nudging: the poll went out while the guider's
    // polar nudge ran (or before it ended).
    void mount(XuMount m, uint32_t sentMs, uint32_t nowMs, bool nudging);
    void failed(const char *error);  // the run it started ended on its own with this error
    // True: the guider should run now (finder: the loop source, else the session's). Then state() and reason().
    bool decide(const GuideAutoIn &in, uint32_t nowMs, uint32_t settleMs);
    GuideAutoState state() const { return st_; }
    // waiting: stop park home tracking-off nomount; paused: moving settling busy; failed: the error; nocal: "" or scale;
    // "" otherwise.
    const char *reason() const;

  private:
    enum class Hold : uint8_t
    {
        None,
        Pause,
        Stop
    };
    Hold hold_          = Hold::Stop;  // nothing known of the mount at boot: wait for a reply that shows Tracking
    const char *why_    = "nomount";
    uint32_t eventMs_   = 0;  // the hold's last event: only :XU# polls sent after it count
    bool offSeen_       = true;
    bool settling_      = false;
    uint32_t settleFrom_ = 0;
    const char *fail_   = nullptr;
    bool calStale_      = false;
    bool held_          = false;  // the last decide saw live (finder) or busy: their end starts the settle
    GuideAutoState st_  = GuideAutoState::Waiting;
};

// Whether the finder's loop keeps exposing for automatic guiding (hw/Guide loopContinue): while it guides or is paused
// (no sensor re-init per move), but never while another job (busy) or live view wants the camera, whatever the pause:
// they get it at once, not after a slew and its settle.
bool guideKeepLoop(bool loopOn, bool finder, bool busy, bool live, GuideAutoState st);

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
    // Set (v0.21, GuidePrefs): "exp"/"gain" alone are the guide loop's; "auto", "settle", "centreGoto". hasExp/hasGain
    // also tell Calibrate whether the POST named them (else the stored loop exposure and gain).
    bool hasExp = false, hasGain = false, hasAuto = false, hasSettle = false, hasCentre = false;
    bool autoOn = true, centreGoto = true;
    int settleS = cfg::kGuideAutoSettleS;
    uint32_t utc = 0;  // Calibrate: the phone's UTC ("time", core/Nights phoneUtc), 0 = none
};
// POST /api/guide: {"calibrate":true[,"exp":s,"gain":n,"time":"YYYYMMDDTHHMMSSZ"]}, {"start":true[,"source":"loop|session",
// "exp":s,"gain":n]} (parsed; hw/Guide refuses it: guiding is automatic), {"stop":true}, or settings
// alone {"aggrRa":0.7,"aggrDec":0.7,"minPx":0.5,"maxMs":2000,"decMode":"auto|north|south","polarFix":false,"exp":2,
// "gain":8,"auto":true,"settle":5,"centreGoto":true} (any subset). exp cfg::kGuideExpMin..kGuideExpMax, gain 1..kSessionGainMax,
// settle cfg::kGuideAutoSettleMinS..kGuideAutoSettleMaxS (whole seconds). Anything else or out of range: Bad.
GuideRequest parseGuidePost(const char *body, size_t n);
void guideApply(const GuideRequest &r, GuideSettings &s);  // the Set keys present
void guideApplyPrefs(const GuideRequest &r, GuidePrefs &p);  // the Set keys present

// GET /api/guide: {"state":"...","source":"loop|session","calibrated":bool,"angle":deg,"rateRa":px/s,"rateDec":px/s,
// "backlash":ms,"scale":"/px (the optics', else the calibration's),"calScale":"/px (the calibration's, 0 without),"step":n,"last":{"dx","dy","raMs","decMs","stars"}|null,"rms":{"ra","dec","total"},
// "history":[[ra,dec],...],"period":s (the samples' mean spacing, 0 with fewer than two),"set":{...,"polarFix":bool},"drift":{"state":"...","samples":n,"windowS":s,"rate":"/min,
// "ha":deg,"nudges":n,"used":',"lastAlt":',"lastAz":'}[,"error":"..."]} (rms and history in arcsec; drift:
// Guider::driftState, the current window, the last fit's DEC rate, the hour angle of the last nudge, the nudges and
// arcmin of this Iris boot, the last nudge). False when it does not fit cap.
// With info (v0.21) also "auto":{"state","reason"} (GuideAuto), "position":"eyepiece|finder", "cals":{"eyepiece":{"present",
// "date" (ISO UTC, "" unknown),"scale" (made at),"dec" (the mount's DEC made at, null unknown),"rotated" (v0.22: recalibrate)},"finder":{...}} and in "set" the prefs: "exp","gain","auto","settle",
// "centreGoto", and "mountHint": "" | "raPeriod" (core/MountWatch). "calibrated" and the rates are the guider's calibration: the active position's, rescaled.
struct GuideInfo
{
    GuideAutoState state;
    const char *reason;
    bool finder;
    GuidePosCal cal[2];
    GuidePrefs prefs;
    bool rotated[2];       // v0.22: the last solve at that position says the camera turned (guideRotated)
    GuidePosMeta meta[2];  // v0.22: the DEC each was made at ("dec")
    const char *mountHint = "";  // m20: core/MountWatch hint()
};
bool guideStatusJson(const Guider &g, char *out, size_t cap, const GuideInfo *info = nullptr);
}  // namespace iris
