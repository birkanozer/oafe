#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

enum class DriverHealth : uint8_t
{
    Unknown,
    NotFitted,
    Testing,
    NoUart,
    Ok,
    NoSample,
    Hot,
    OpenA,
    OpenB,
    OpenAB,
    Reset,
    DrvErr,
    Overtemp,
    ShortA,
    ShortB
};

// DRV_STATUS samples of one axis during a test move.
struct DriverAccum
{
    uint16_t n = 0, olaN = 0, olbN = 0;  // valid open-load samples (stst = 0 and stealth = 0) and how many had ola / olb
    uint32_t orBits = 0;  // OR of every sample (short / overtemp bits count from any sample)
    void add(uint32_t drvStatus);
};

// Priority: NoUart, ShortA/ShortB, Overtemp, DrvErr, Reset, Open*, Hot, NoSample, Ok (docs: plans/driver-check/design.md).
DriverHealth decodeDriver(bool uartOk, uint8_t gstat, const DriverAccum &a);

// What the sequencer needs from the mount (Mount implements it; the tests use a fake). Axis ids as the UI:
// 0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT.
class DriverPort
{
  public:
    virtual bool readGstat(uint8_t axis, uint8_t &v) = 0;  // false = no reply / CRC error
    virtual bool readIfcnt(uint8_t axis, uint8_t &v) = 0;
    virtual bool readDrvStatus(uint8_t axis, uint32_t &v) = 0;
    virtual void setTestChopper(uint8_t axis, bool test) = 0;  // true: spreadCycle; false: restore the configured mode
    // testSteps() out, then -testSteps() back (the port returns to where the out leg started). false = refused.
    virtual bool startMove(uint8_t axis, int32_t steps) = 0;
    virtual bool moving(uint8_t axis) = 0;
    virtual int32_t testSteps(uint8_t axis) = 0;  // 0 = not fitted: skip, report NotFitted

  protected:
    ~DriverPort() = default;
};

// Checks RA, DEC, AZ and ALT one after the other: GSTAT, IFCNT proof of the spreadCycle write, an out-and-back move
// sampled through DRV_STATUS, then decodeDriver. A GSTAT reset ends the axis before any write or move. step() does at
// most one UART transaction per call.
class DriverCheck
{
  public:
    static constexpr uint8_t kAxes = 5;  // axis ids as the UI: 0 RA, 1 DEC, 2 AZ, 3 Focus (never checked), 4 ALT
    static constexpr uint32_t kLegTimeoutMs = 15000;
    DriverCheck();
    void start();  // all axes: Unknown -> checked in order RA, DEC, AZ, ALT
    void cancel(DriverPort &p);  // stop: restores the chopper of the axis under test, its result -> Unknown
    void step(DriverPort &p, uint32_t nowMs);  // at most ONE port read/write call per invocation
    bool running() const { return _running; }
    uint8_t axis() const { return kOrder[_idx]; }  // axis under test (valid while running)
    DriverHealth result(uint8_t axis) const { return _res[axis]; }
    // Open-load counts of the last check: valid samples, and how many of them flagged coil A / coil B (0 before a check)
    uint16_t validSamples(uint8_t axis) const { return _last[axis].n; }
    uint16_t flaggedA(uint8_t axis) const { return _last[axis].olaN; }
    uint16_t flaggedB(uint8_t axis) const { return _last[axis].olbN; }
    uint8_t rawGstat(uint8_t axis) const { return _gstat[axis]; }

  private:
    enum class Phase : uint8_t
    {
        Begin,
        Gstat,
        Ifcnt0,
        Chopper,
        Ifcnt1,
        Out,
        Sample,  // a leg: sampling while the axis moves
        Finish
    };
    static constexpr uint8_t kOrder[4] = {0, 1, 2, 4};
    void reset();
    void next()  // the following axis, or done
    {
        if (_idx < 3)
            ++_idx, _phase = Phase::Begin;
        else
            _running = false;
    }

    DriverHealth _res[kAxes];
    DriverAccum _last[kAxes];  // the accumulator of the last finished check, per axis
    uint8_t _gstat[kAxes];
    bool _running = false;
    Phase _phase = Phase::Begin;
    uint8_t _idx = 0;  // index into kOrder
    DriverAccum _acc;
    int32_t _steps = 0;
    uint8_t _leg = 0;  // 0 out, 1 back
    uint8_t _n0 = 0;  // IFCNT before the chopper write
    uint32_t _legFrom = 0;
    bool _chopper = false;  // the test chopper is on
    bool _noUart = false, _refused = false;
    bool _noProof = false;  // IFCNT unreadable: the spreadCycle write is not proven
};

// Share of flagged samples in %: never 0 for a flagged one, never 100 unless all are (the LCD footer's rule).
unsigned flaggedPercent(uint16_t flagged, uint16_t valid);

// :XCD reply body (no '#'): "<health>,<A%>,<B%>,<n>,<gstat>" of the last check of one axis id 0..4, the DriverHealth
// number, flagged-coil percentages, valid samples, raw GSTAT. Returns the length, 0 (out untouched) past axis id 4.
size_t formatDriverResult(char *out, size_t cap, const DriverCheck &c, uint8_t axis);

}  // namespace core
