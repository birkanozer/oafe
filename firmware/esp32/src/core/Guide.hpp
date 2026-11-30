#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"

// Autoguiding, the pure half (hw/Guide runs it): calibration of the camera against the RA/DEC axes, the correction for a
// star offset, the guider's state machine, the LX200 pulse commands, which client commands end guiding, and the
// /api/guide bodies. Offsets are full-resolution pixels (star now minus reference), pulses milliseconds: raMs > 0 is
// a West pulse (:Mgw), < 0 East; decMs > 0 North, < 0 South.
namespace bridge
{
constexpr float kSiderealArcsecPerS = 15.0411f;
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
// moves the mount (GoTo, park, home, jog, manual slew, step moves, level runs) except guide pulses, tracking on and focus.
const char *guideStopReason(const char *cmd, size_t len);

// :XU# state field 1 = Tracking (docs/lx200-extensions.md): the only state guide pulses are sent in.
bool guideMountTracking(const char *reply, size_t n);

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
};
// POST /api/guide: {"calibrate":true[,"exp":s,"gain":n]}, {"start":true[,"source":"loop|session","exp":s,"gain":n]},
// {"stop":true}, or settings alone {"aggrRa":0.7,"aggrDec":0.7,"minPx":0.5,"maxMs":2000,"decMode":"auto|north|south"}
// (any subset). exp cfg::kGuideExpMin..kGuideExpMax, gain 1..16. Anything else or out of range: Bad.
GuideRequest parseGuidePost(const char *body, size_t n);
void guideApply(const GuideRequest &r, GuideSettings &s);  // the Set keys present

// GET /api/guide: {"state":"...","source":"loop|session","calibrated":bool,"angle":deg,"rateRa":px/s,"rateDec":px/s,
// "backlash":ms,"scale":"/px (the optics', else the calibration's),"calScale":"/px (the calibration's, 0 without),"step":n,"last":{"dx","dy","raMs","decMs","stars"}|null,"rms":{"ra","dec","total"},
// "history":[[ra,dec],...],"set":{...}[,"error":"..."]} (rms and history in arcsec). False when it does not fit cap.
bool guideStatusJson(const Guider &g, char *out, size_t cap);
}  // namespace bridge
