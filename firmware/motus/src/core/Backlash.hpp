#pragma once

#include <cstdint>

namespace core {

// Gear backlash of one motor (RA, DEC, AZ, ALT): a dead band of steps() slew microsteps between the two gear flanks
// (the Motors rows rabl/decbl/azbl/altbl, docs/lx200-extensions.md). The mount feeds it every step the motor takes and
// keeps its counted position true with it:
// - observe(): a counted step that only crossed the dead band (the axis did not turn) becomes debt. Once the motor
//   stands still the mount takes settle() off its counter, so a jog, a manual slew, a STOP in the middle of the take-up
//   or any other run ends with the counter on the axis' real position. Steps the position never counts (DEC guide
//   pulses) move the slack only.
// - aim(): a positional move is sent past its target by the debt not yet settled and the take-up it will cross, so it
//   ends on the target once settled.
// The side is unknown at boot and after forget(): the first motion is taken as already against its flank (no take-up).
// Pure logic: the mount calls it from loop() only.
class Backlash
{
  public:
    void setSteps(int32_t n);  // n <= 0: off. A slack against the + flank stays against it.
    int32_t steps() const { return _steps; }
    void forget();  // side unknown again (the counter's direction sense changed)

    // delta motor steps (signed, slew microsteps). counted: the mount's position counter moved with them.
    void observe(int32_t delta, bool counted);

    // Steps a motion in dir (+1 / -1) takes before the axis turns; 0 while the side is unknown or backlash is off.
    int32_t need(int8_t dir) const;
    bool known() const { return _known; }

    int32_t debt() const { return _debt; }
    // Where to send the counter (now `from`) for a positional move to `target`. Remembered until settle() for base().
    int32_t aim(int32_t from, int32_t target);
    // The target a running positional move was given before aim(): its stepper target minus the extra.
    int32_t base(int32_t stepperTarget) const { return stepperTarget - _extra; }
    // The motor stands still: returns the debt (take it off the counter) and clears it and the aim's extra.
    int32_t settle();

  private:
    int32_t _steps = 0;
    int32_t _slack = 0;  // where the motor sits in the dead band: 0 against the - flank, _steps against the + flank
    int32_t _debt  = 0;
    int32_t _extra  = 0;
    int8_t _lastDir = 0;
    bool _known     = false;
};

}  // namespace core
