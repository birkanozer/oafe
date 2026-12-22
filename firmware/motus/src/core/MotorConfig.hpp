#pragma once

#include <cstdint>

namespace core {

// The runtime motor settings of the four TMC2209 motors (RA, DEC, AZ, ALT): the settings table's Motors rows (group M,
// docs/lx200-extensions.md). Defaults = the compile-time values, so a board at defaults writes exactly what it always
// wrote at boot. The mount applies a change per motor, only while that motor stands still (Mount::applyMotorConfig).
constexpr uint8_t kMotors = 4;
constexpr uint8_t kMotorAxisId[kMotors] = {0, 1, 2, 4};  // the UI axis id of each motor (Focus, id 3, has no Motors rows)

struct MotorAxisConfig
{
    int16_t currentMa = 0;  // run current, mA RMS requested from the TMC2209 (it rounds to its 1/32 steps)
    int16_t holdPct = 0;    // standstill current, % of the run current
    bool spread = false;    // spreadCycle always; false: stealthChop (RA and DEC switch to spreadCycle above TMC_TPWMTHRS)
    bool invert = false;    // TMC2209 shaft bit, on top of the configured direction
    int16_t speed = 0;      // slew max speed, microsteps/s (RA and DEC: before the supply-voltage factor)
    int16_t accel = 0;      // microsteps/s^2
    int16_t backlash = 0;   // gear backlash, slew microsteps (core/Backlash): no driver write, applied at once
};

struct MotorConfig
{
    MotorAxisConfig m[kMotors];
};

// Which parts of one motor's settings differ: each is one kind of write.
struct MotorChange
{
    bool current = false;  // rms_current (run and hold), and the stealthChop PWM_OFS start value
    bool spread = false;   // en_spreadCycle
    bool invert = false;   // shaft
    bool motion = false;   // max speed and acceleration (taken by the next move)
    bool any() const { return current || spread || invert || motion; }
};

inline MotorChange motorChange(const MotorAxisConfig &applied, const MotorAxisConfig &wanted)
{
    MotorChange c;
    c.current = applied.currentMa != wanted.currentMa || applied.holdPct != wanted.holdPct;
    c.spread = applied.spread != wanted.spread;
    c.invert = applied.invert != wanted.invert;
    c.motion = applied.speed != wanted.speed || applied.accel != wanted.accel;
    return c;
}

}  // namespace core
