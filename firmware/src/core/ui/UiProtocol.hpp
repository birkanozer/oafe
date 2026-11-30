#pragma once

// The LCD's state, settings table and checks as LX200 sees them (:XU, :XC, :MS). Pure: the adapter fills the snapshot,
// the Meade handlers frame the bodies with '#'. Wire formats: docs/lx200-extensions.md (keep the two in step).

#include <cstddef>
#include <cstdint>
#include "core/ui/SkyMath.hpp"
#include "core/ui/UiController.hpp"

namespace core {

// The GoTo check of the LCD's Point screen (Sun distance, minimum altitude) against the snapshot's clock and site; LX200
// :MS runs the same one. Date and time being set is the caller's lock.
TargetCheck gotoTargetCheck(const MountSnapshot &m, int32_t raSec, int32_t decArcSec, int minAltDeg);

enum class GotoVerdict : uint8_t
{
    Ok,
    BelowMinAlt,
    NearSun,
    Invalid,
    NoClock,  // date or time not set since boot
    Fault     // a driver or mount fault
};

// :MS: the LCD's Point locks first (no fault, date and time set since boot), then gotoTargetCheck.
GotoVerdict gotoVerdict(const MountSnapshot &m, int32_t raSec, int32_t decArcSec, int minAltDeg);

// Reply bodies without the '#'. Each returns the length written, 0 when the input names nothing (or it would not fit n).
// :XU   "<state>,<date>,<time>,<synced>,<rebooted>,<low>,<fault>,<axisFaults>,<fitted>,<target>,<tgtRa>,<tgtDec>"
size_t formatUiState(char *out, size_t n, const MountSnapshot &m, bool haveTarget, int32_t tgtRa, int32_t tgtDec, bool belowMinAlt);
// :XCL  "<id>,<type>,<min>,<max>,<def>,<value>,<group>,<key>,<unit>|<label EN>|<label TR>|<choices EN>|<choices TR>|<decimals>"
size_t formatSettingRow(char *out, size_t n, uint8_t id, const UiSettings &s);
// :XCA  "<letter>,<fitted>,<stepsPerDeg>,<default index>|<s0>,<s1>,<s2>,<s3>,<s4>"
size_t formatAdjustSteps(char *out, size_t n, uint8_t axis, const MountSnapshot &m);

}  // namespace core
