#pragma once

#include <cmath>
#include "core/RaStepLimit.hpp"

namespace core {

constexpr int kAzAltLimitDefaultDeg = 5;  // the OAE's AZ and ALT turn about this far each way from their home marks

// An AZ or ALT move (:MAZ/:MAL, :MXz/:MXl, the LCD's Adjust page) against the software limit: the target must lie within
// +-limitDeg of home (the stepper counter's zero), or the move must head back toward home from beyond the limit (the user
// lowered it), as the RA step check (raStepMoveAllowed, which this is, with the window as its two ends). base: where the
// move starts (Mount::stepMoveBase), steps: the move, stepsPerDeg: of that axis (the counter's own unit).
inline bool azAltMoveAllowed(long base, long steps, int limitDeg, float stepsPerDeg)
{
    const long end = std::lround(limitDeg * stepsPerDeg);
    return raStepMoveAllowed(base, steps, -end, end);
}

}  // namespace core
