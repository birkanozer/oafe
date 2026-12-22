#pragma once

#include <cstddef>
#include <cstdint>
#include "core/AngleMove.hpp"

namespace core {

// The load check (m20, :XK in docs/lx200-extensions.md): RA and DEC turn 256 full steps out and back while the TMC2209's
// SG_RESULT is read. A lower count is more load. Every limit below is provisional until the belt hand test.
constexpr int kLoadFullStepsPerSec = 60;  // SG_RESULT rises with speed: a baseline holds for this one only
constexpr uint8_t kLoadBins = 32, kLoadBinSteps = 8;  // full steps per bin
constexpr int32_t kLoadLegSteps = kLoadBins * kLoadBinSteps;
constexpr uint8_t kLoadMeanFrom = 3, kLoadMeanTo = 27;  // full steps 24..223: one motor turn, without the ramps
constexpr uint8_t kLoadMeanMinBins = 20;  // fewer bins with a reading: no usable leg
constexpr int kLoadLimitPct = 20;     // verdict high / low, and "lighter" for the slack
constexpr int kLoadBalancePct = 25;   // the two directions apart, of their mean
constexpr int kLoadNearStall = 10;    // SG counts
constexpr float kLoadHomeDeg = 5.0f;  // tension is judged only this near home
constexpr float kLoadBalanceRaMin = 60.0f, kLoadBalanceRaMax = 120.0f, kLoadBalanceTubeAlt = 30.0f;  // the balance pose, deg

enum class LoadState : uint8_t
{
    None,
    Ra,
    Dec,
    Done,
    Cancelled
};

// Numbers on the wire (:XKR)
enum class LoadVerdict : uint8_t
{
    NotMeasured,
    Normal,
    High,
    Low,
    NearStall,
    NoBaseline,
    ProfileOnly,  // not at home
    OtherSupply   // the baseline was taken at another supply voltage
};
enum class LoadBalance : uint8_t
{
    NotInPose,
    Balanced,
    HeavyPlus,  // the + direction carries more
    HeavyMinus
};

// Where a run starts and what it is judged by. Legs and directions everywhere: 0 RA +, 1 RA -, 2 DEC +, 3 DEC - (RA + east).
struct LoadStart
{
    bool home = false;  // RA and DEC home set since boot: pos counts
    bool atHome = false;
    bool pose[2] = {};  // in the balance pose, RA / DEC
    int16_t pos[2] = {};   // 0.1 deg from home
    uint16_t fpd[2] = {};  // full steps per degree, x10
    uint8_t supply = 0;    // V
};
// raDeg (the tracked angle included), decDeg: from home. The tube's altitude follows from them and the latitude.
constexpr float raFromHomeDeg(bool north, float counterDeg, float trackedHours)  // both turn the ring one way: one sign
{
    return raCounterSign(north) * (counterDeg + trackedHours * 15.0f);
}
LoadStart loadStart(bool homeSet, float raDeg, float decDeg, float latDeg, bool north);

// The last run (in the UI's snapshot).
struct LoadRun
{
    LoadState state = LoadState::None;
    char why = 0;  // cancelled: s STOP, m other motion, t leg timeout, l limit, f driver fault, no usable reading or restore
    uint8_t legs = 0;  // bit per measured leg
    uint16_t seq = 0;  // +1 at each end
    uint16_t mean[4] = {};  // SG counts x10
    LoadStart at;
    bool measured(uint8_t axis) const { return (legs >> (2 * axis) & 3) == 3; }
};

// The saved baseline (the load rows of the settings table): SG counts, 0 = none.
struct LoadBase
{
    int16_t sg[4] = {};
    int16_t supply = 0;  // V; 0 = not known (values typed in): judged at any
};

struct LoadReport
{
    LoadVerdict verdict[2];
    LoadBalance balance[2];
    int16_t pct[4];  // more (+) or less (-) load than the baseline, per leg; 0 unless the verdict is Normal, High or Low
};
LoadReport loadReport(const LoadRun &r, const LoadBase &b);

// What the sequencer needs from the mount (axis 0 RA, 1 DEC). One UART transaction per call at most.
class LoadPort
{
  public:
    virtual bool readGstat(uint8_t axis, uint8_t &v) = 0;  // false = no reply / CRC error
    virtual bool readIfcnt(uint8_t axis, uint8_t &v) = 0;  // the driver's count of the writes it took
    virtual bool readDrvStatus(uint8_t axis, uint32_t &v) = 0;
    virtual bool readLoad(uint8_t axis, uint16_t &sg) = 0;
    virtual void setLoadChopper(uint8_t axis, bool test) = 0;    // true: stealthChop; false: the configured mode, the old speed
    virtual void setLoadThreshold(uint8_t axis, bool test) = 0;  // true: stealthChop at every speed; false: as configured
    virtual void restoreFailed(uint8_t axis) = 0;  // the driver may be in the test setup, or lost its own: a driver fault
    // dir +1: kLoadLegSteps in the + direction; -1: back to where that leg started. False: a limit is in the way, nothing moved.
    virtual bool startLeg(uint8_t axis, int dir) = 0;
    virtual void stopLeg(uint8_t axis) = 0;  // ends the check's own move; one someone else started keeps going
    virtual bool moving(uint8_t axis) = 0;
    virtual int32_t legSteps(uint8_t axis) = 0;  // full steps since the leg started

  protected:
    ~LoadPort() = default;
};

// The speed and target of the motor under test (Mount's side, here for the host tests; S: AccelStepper's calls).
class LoadMotor
{
  public:
    template <class S> void take(S &s)  // before the legs
    {
        _leg = false;
        _old = s.maxSpeed();
    }
    template <class S> void slow(S &s, float speed)  // then aim the leg, then aimed()
    {
        _speed = speed;
        s.setMaxSpeed(speed);
    }
    template <class S> void aimed(S &s)
    {
        _leg = true;
        _target = s.targetPosition();
    }
    // Someone else moved it, or gave it another speed: :RS# and the like (SG_RESULT rises with speed), or Go home, whose
    // target can be the back leg's. Before the first leg and after release() any speed is right.
    template <class S> bool foreign(S &s) const
    {
        return _leg ? s.maxSpeed() != _speed || (s.isRunning() && s.targetPosition() != _target) : s.isRunning();
    }
    template <class S> bool aims(S &s) const { return _leg && s.targetPosition() == _target; }
    // Gives the old speed back, unless someone set another. xcmSpeed: what an :XCM will restore at its arrival (0: none),
    // which is the test speed when it took over a leg.
    template <class S> void release(S &s, float &xcmSpeed)
    {
        _leg = false;
        if (xcmSpeed == _speed)
            xcmSpeed = _old;
        if (s.maxSpeed() == _speed)
            s.setMaxSpeed(_old);
    }

  private:
    bool _leg = false;  // the first leg was aimed: _speed and _target hold
    long _target = 0;
    float _speed = -1.0f, _old = 0.0f;  // -1: no speed yet
};

class LoadCheck
{
  public:
    static constexpr uint32_t kLegTimeoutMs = 15000;
    static constexpr uint32_t kSettleMs = 200;  // between the legs
    static constexpr uint32_t kRestoreWaitMs = 500;  // a cancelled axis still moving after this follows someone else's move
    static constexpr uint8_t kRestoreTries = 5;

    bool start(uint8_t mask, const LoadStart &at);  // 1 RA, 2 DEC, 3 both; false: running, or another mask
    void cancel(char why, LoadPort &p, uint32_t nowMs);  // stops the leg now; step() restores the driver
    void step(LoadPort &p, uint32_t nowMs);
    bool running() const { return _running; }  // until the driver is restored
    uint8_t axis() const { return _axis; }     // under test, while running
    const LoadRun &run() const { return _run; }

    struct Leg
    {
        uint8_t bin[kLoadBins];  // SG / 2, kEmpty
        uint8_t slack;  // full steps after the reversal
        uint16_t n;  // readings used
    };
    static constexpr uint8_t kEmpty = 0xFF;
    LoadCheck() { clearLegs(); }
    const Leg &leg(uint8_t i) const { return _legs[i]; }

  private:
    enum class Phase : uint8_t
    {
        Gstat,
        Chopper,
        Threshold,
        Move,
        Sample,
        Settle,
        RestoreCount,  // from here on the legs are over
        RestoreThreshold,
        RestoreChopper,
        RestoreProof,
        EndGstat
    };
    void clearLegs();
    void beginAxis(uint8_t axis);
    void sample(int32_t at, uint16_t sg);
    void closeBin();
    void closeLeg();
    void endAxis();
    void failAxis();
    void retryRestore(LoadPort &p);
    void end();

    LoadRun _run;
    Leg _legs[4];
    bool _running = false;
    bool _touched = false;  // the chopper was changed
    bool _counted = false;  // _n0 was read
    uint8_t _n0 = 0, _tries = 0;
    bool _bad = false;  // a leg of this axis has no usable reading
    uint8_t _mask = 0, _axis = 0, _back = 0;
    Phase _phase = Phase::Gstat;
    uint8_t _reads = 0;
    uint8_t _bin = 0, _meanBins = 0;
    uint16_t _binN = 0;
    uint32_t _binSum = 0, _meanSum = 0;
    uint32_t _from = 0;
};

// Reply bodies without the '#'; the length, 0 when it does not fit (or an unknown leg).
size_t formatLoadRun(char *out, size_t cap, const LoadRun &r, const LoadReport &rep);  // :XKR, always 15 fields
size_t formatLoadProfile(char *out, size_t cap, const LoadCheck &c, uint8_t leg);      // :XKP

}  // namespace core
