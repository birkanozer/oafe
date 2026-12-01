#pragma once

#include <cstdint>

namespace core {

// OAE (MKS Robin E3): RA_STEPPER_SPR went from 400 * 9 to 200 * 9 for the fitted 1.8 deg motor, which halved the
// default RA steps/deg. A stored value equal to the old default is that default written back (an :XSR bench test),
// not a calibration of the fitted motor, and would keep RA tracking at 2x: EEPROMStore drops it so the new default
// applies. Any other stored value is a user calibration and stays.
// stored: the EEPROM int (steps/deg * factor, truncated); factor: SteppingStorageNormalized / RA_SLEW_MICROSTEPPING.
// "Equal" allows one :XSR wire LSB (0.1 step/deg): :XGR prints one decimal, so a value read back and written again
// differs from the compile-time default by up to that much.
inline bool isOldRaStepsDefault(int32_t stored, float oldDefault, float factor)
{
    const float d = static_cast<float>(stored) - oldDefault * factor;
    const float tol = 0.1f * factor;
    return d <= tol && d >= -tol;
}

}  // namespace core
