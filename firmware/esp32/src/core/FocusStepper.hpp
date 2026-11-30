#pragma once

#include <cstdint>

// Half-step logic for the focus 28BYJ-48 on a ULN2003 (docs/wiring.md), host-tested. The glue (hw/Focus) calls
// onTimer() from its esp_timer and writes the coil pattern; every other call comes from the loop or httpd task, all
// under the glue's lock. Position is in half steps, kept within 0..max. Speed ramps at constant acceleration: v^2
// changes by at most 2a per step, so a move ends on its target at rest (a target moved closer than the braking distance
// is overshot and approached again). Gear backlash (setBacklash, half steps): on a reversal the motor first turns that
// far through the gearbox's slack without counting it (the coils still step), so the counter stays on the real
// position; a stop in the middle keeps the part taken. The side is unknown until the first motion (restore can give it).
namespace bridge
{
class FocusStepper
{
  public:
    struct Tick
    {
        uint32_t waitUs;  // call onTimer() again after this long; 0 = leave the timer off
        int8_t coils;     // IN1..IN4 in bits 0..3 to write now, or kKeep
    };
    static constexpr int8_t kKeep = -1;

    // speed: half steps/s at rate 4; accel: half steps/s^2; holdUs: coils kept on after a move, then off.
    FocusStepper(int32_t maxSteps, float speed, float accel, uint32_t holdUs, bool invert);

    void restore(int32_t pos, uint8_t phase, int8_t lastDir = 0);  // at boot, from NVS; the coils are off
    void setBacklash(int32_t halfSteps);  // < 0 reads as 0 (off); against a flank stays against it
    int32_t backlash() const { return bl_; }
    int8_t lastDir() const { return lastDir_; }  // -1 / +1 the last motion (stored with the position), 0 none yet
    // Commands. Each returns true when the glue must start the timer now (it was off or holding the coils).
    bool moveTo(int32_t target);  // clamped to 0..max
    bool moveBy(int32_t steps);   // from the current target while a move runs, else from the position
    bool run(int8_t dir);         // continuous: -1 in (toward 0), +1 out, until stop() or the limit
    void stop();                  // ramp down and stay where it comes to rest
    void setPosition(int32_t p);  // halts at once (as AccelStepper::setCurrentPosition) and sets the counter; phase kept
    void setRate(int rate);       // 1..4 (clamped): 5, 20, 50, 100 % of speed, as the firmware's :Fn#

    Tick onTimer();

    int32_t position() const { return pos_; }
    int32_t target() const;  // where it is heading: a move's target, a run's limit, else the position
    bool moving() const { return mode_ != Mode::Idle; }
    uint8_t phase() const { return phase_; }  // 0..7, the half step the coils hold (stored with the position)
    int32_t maxSteps() const { return max_; }
    bool takeStopped();  // a move ended or the counter was set since the last call: time to store the position

  private:
    enum class Mode : uint8_t
    {
        Idle,
        Target,
        Run
    };
    enum class Timer : uint8_t
    {
        Off,
        Step,
        Hold
    };

    bool kick();
    int32_t goal() const;
    int32_t clamp(int64_t v) const;
    int8_t coils() const;
    int32_t need(int8_t dir) const;  // slack still to cross before a motion in dir turns the shaft

    const int32_t max_;
    const float speed_;
    const float accel_;
    const uint32_t holdUs_;
    const bool invert_;
    float vmax_;
    float v2_      = 0;  // speed squared, (half steps/s)^2
    int32_t pos_   = 0;
    int32_t target_ = 0;
    int8_t dir_    = 1;   // direction of the current motion
    int8_t runDir_ = 1;
    uint8_t phase_ = 0;
    Mode mode_     = Mode::Idle;
    Timer timer_   = Timer::Off;
    bool energized_ = false;
    bool stopped_   = false;
    int32_t bl_     = 0;
    int32_t slack_  = 0;  // 0 against the inward (-) flank .. bl_ against the outward (+) flank
    int8_t lastDir_ = 0;  // 0: side unknown
};
}  // namespace bridge
