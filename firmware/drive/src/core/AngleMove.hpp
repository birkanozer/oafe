#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

// Move by an angle (v0.20, :XCI / :XCM, the LCD's Adjust page): the step sizes and the conversions, pure. Axis ids as
// everywhere: 0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT. Sizes are arc-seconds, Focus micrometres. The old step lists (:XCA,
// kAdjustSteps) stay as they are for the v0.19 page and the Link's solver.
constexpr uint8_t kAngleAxes        = 5;
constexpr uint8_t kAngleSizes       = 6;
constexpr uint8_t kAngleDefaultSize = 2;  // the index the LCD starts on: RA/DEC 2', AZ/ALT 1', Focus 1 mm
constexpr int32_t kAngleTable[kAngleAxes][kAngleSizes] = {{5, 30, 120, 600, 3600, 36000},
                                                         {5, 30, 120, 600, 3600, 36000},
                                                         {1, 10, 60, 600, 3600, 7200},
                                                         {100, 500, 1000, 2000, 5000, 0},  // five sizes
                                                         {1, 10, 60, 600, 3600, 7200}};
uint8_t angleCount(uint8_t axis);  // sizes of the axis (6, Focus 5); 0 for an unknown axis

constexpr int32_t kAngleMoveMax      = 999999;  // :XCM's |size| (six digits): about 278 degrees, 1 m of focus
constexpr int32_t kFineMaxArcSec     = 120;     // an RA/DEC move up to 2' runs at the fine microstepping
constexpr int32_t kFocusPerMmX10Def  = 8192;    // 4096 half steps per motor turn * 4 (gear) / 20 mm per knob turn, * 10
constexpr int32_t kFocusPerMmX10Max  = 9999999;  // :XNP's seven digits
constexpr float kFineMaxSpeed        = 5000.0f;  // fine steps per second at Max: the 5 kHz step ISR's ceiling

// Rate 0..3 = Guide / Centre / Find / Max, the factors of :RG / :RC / :RM / :RS on the axis's max speed; 0 otherwise.
float rateFactor(uint8_t rate);

// RA + is the direction RA increases, east, as :Me# (and the phone's pad): Mount::startSlewing(EAST) aims the RA counter
// at -sign * ..., sign +1 north, -1 south. So an RA + move takes the counter by raCounterSign(north) times its steps, and
// the LCD's RA Pos (and the phone's) is the counter times the same sign, rising while RA + runs.
constexpr int raCounterSign(bool north) { return north ? -1 : 1; }

// Motor steps of a signed angle on an axis of stepsPerDeg, rounded; a non-zero angle moves at least one step.
long angleToSteps(long arcSec, float stepsPerDeg);
// Half steps of a signed focus move of um micrometres at perMmX10 (half steps per mm, times 10), rounded; at least one.
long focusToSteps(long um, int32_t perMmX10);

// An RA/DEC move of arcSec runs at the fine microstepping (RA tracking, DEC guide; ratio fine per slew microstep): up to
// kFineMaxArcSec, when the axis has a finer mode (ratio > 1) and its slew-microstep move is not running (a move then
// joins that one at slew microsteps, as a step move always did).
bool useFine(long arcSec, long ratio, bool slewRunning);

// Fine steps taken into whole slew microsteps (truncated toward zero); the rest stays in rem (|rem| < ratio) and counts
// with the next fold, so many small moves never drift.
long foldFine(long fine, long &rem, long ratio);

// The AZ/ALT hold run (v0.20, :XCR): the step count from base (the counter) to the limit in direction dir (+1 / -1),
// limitDeg each way from home. False (refused): at or beyond that limit already, or dir not +-1.
bool holdRunSteps(long base, int dir, int limitDeg, float stepsPerDeg, long &steps);

// :XCI body: "<fitted>,<defaultIdx>|<s0>,...,<sN>" (the axis's sizes). 0 for an unknown axis or when it does not fit.
size_t formatAngleList(char *out, size_t n, uint8_t axis, bool fitted);
// One size as the LCD shows it: 5" 30" 2' 10' 1° 10° (the degree sign in UTF-8), Focus 0.1 mm 0.5 mm 1 mm.
void angleText(char *out, size_t n, uint8_t axis, int32_t size);

}  // namespace core
