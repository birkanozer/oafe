#pragma once

namespace core
{

// OAFE (fix/goto-ra-wrap). Mount::calculateRAandDECSteppers' moveRA (target - home reference, hours), wrapped the same
// way as the flip test's homeTargetDeltaRA (target - tracked home, -12..12): the two then differ by exactly the tracked
// hours. Upstream wraps each on its own, so near HA 6 h + tracked hours they wrap on opposite sides and the flip adds a
// whole turn (a GoTo 24 h past the RA ring end). With them equal the ring angle is -delta, or 12 - delta / -12 - delta
// after a flip.
inline float gotoMoveRaHours(float moveRA, float homeTargetDeltaRA, float trackedHours)
{
    while (moveRA - trackedHours - homeTargetDeltaRA > 12.0f)
        moveRA -= 24.0f;
    while (moveRA - trackedHours - homeTargetDeltaRA < -12.0f)
        moveRA += 24.0f;
    return moveRA;
}

// A flip threshold (raliml / ralimr, hours from the tracked home) within [12 h - raphys, raphys]: no flip lands RA within
// raphys of home up to the threshold, a flip lands it at 12 h - delta, so with the threshold there the GoTo takes a side
// that fits whenever one does (raphys under 6 h leaves a band no side reaches). Settings may hold any 1..9 h.
inline float gotoFlipLimit(float limitHours, float physLimitHours)
{
    const float lo = 12.0f - physLimitHours;
    const float l = limitHours < lo ? lo : limitHours;
    return l > physLimitHours ? physLimitHours : l;
}

// Hours wrapped to -12..12 as Mount::calculateRAandDECSteppers wraps homeTargetDeltaRA.
inline float wrapHours12(float h)
{
    while (h > 12.0f)
        h -= 24.0f;
    while (h < -12.0f)
        h += 24.0f;
    return h;
}

// OAFE (m25). The flip solution Mount::calculateRAandDECSteppers takes for a target delta (hours from the tracked home,
// wrapped): 0 the home side (DEC counter >= 0), 1 past limR (moveRA - 12, DEC flipped), 2 past limL (moveRA + 12).
inline int gotoSolution(float delta, float limL, float limR)
{
    return delta > limR ? 1 : (delta < limL ? 2 : 0);
}

// A GoTo's RA counter target (slew microsteps) within the RA ring ends: home is RA counter + tracked hours = 0 (Mount::
// startSlewingToHome), the ends physLimitHours each side of it, in both hemispheres (TRK and RA turn one motor).
inline bool gotoRaInRing(long targetRaSteps, float trackedHours, float stepsPerRaDeg, float physLimitHours)
{
    const float ringHours = targetRaSteps / (stepsPerRaDeg * 15.0f) + trackedHours;
    return ringHours >= -physLimitHours && ringHours <= physLimitHours;
}

/// Input geometry for the slew calculation (pure, no Arduino deps).
struct SlewGeometry {
    float moveRA;                /// Target RA in hours, normalized to [-12, 12]
    float moveDEC;               /// Target DEC in degrees (already hemisphere-corrected)
    float homeTargetDeltaRA;     /// Delta between target RA and tracked home position (hours)
    float stepsPerSiderealHour;  /// u-steps per sidereal hour
    float stepsPerDECDegree;     /// u-steps per DEC degree
    float zeroPosDEC;            /// Accumulated DEC offset from sync (degrees)
    float raLimitL;              /// Lower RA limit (hours, negative)
    float raLimitR;              /// Upper RA limit (hours, positive)
};

/// Result of the slew calculation.
struct SlewResult {
    long targetRASteps;
    long targetDECSteps;

    /// Three candidate solutions (6 values: RA,DEC, RA,DEC, RA,DEC)
    long solutions[6];
};

/// Calculate RA and DEC stepper target positions given the geometry.
/// Implements the meridian-flip solution selector:
/// - Solution 1: direct (no flip)
/// - Solution 2: flip when past upper limit (moveRA -= 12, moveDEC = -moveDEC)
/// - Solution 3: flip when past lower limit (moveRA += 12, moveDEC = -moveDEC)
SlewResult calculateStepperPositions(const SlewGeometry &geo);

// OAFE (m24, unit_tests/test_core/test_south_sim.cpp). The OAE's home reference: at home with the DEC counter up the tube
// faces RA = LST + this. DEC turns one mechanical way and the southern body faces the other pole, so -6 h there (H1).
inline float homeRaOffsetHours(bool north)
{
    return north ? 6.0f : -6.0f;
}

// Mount::checkRALimit's RA (hours, 0..24) with currentRA's +12 h (DEC below home) taken off again. Hemisphere-free: TRK
// and the RA counter drive one motor with one inversion, so the counter bookkeeping is the same in the south (H4).
inline float raLimitHourPos(float hourPos, float degreePos)
{
    if (degreePos < 0)
    {
        hourPos -= 12;
        if (hourPos < 0)
            hourPos += 24;
    }
    return hourPos;
}

// The RA counter at the two ring ends (physLimitHours each side of home), shifted by the tracked hours: TRK moves the
// counter's zero the same way in both hemispheres (H5).
inline void raRingEnds(float stepsPerRaDeg, float physLimitHours, float trackedHours, long &east, long &west)
{
    east = -static_cast<long>(stepsPerRaDeg * 15.0f * (physLimitHours + trackedHours));
    west = static_cast<long>(stepsPerRaDeg * 15.0f * (physLimitHours - trackedHours));
}

}  // namespace core
