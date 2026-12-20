// GoTo after tracking (fix/goto-ra-wrap): Mount::calculateRAandDECSteppers mirrored step by step, with and without
// core::gotoMoveRaHours. Upstream wrapped the flip test's delta (tracked home) and the step target (home) to +-12 h each
// on its own, so a target near HA 6 h + tracked hours got a flip on the wrong turn: the RA counter aimed ~24 h past the
// ring end. Fixed: every target lands inside the ring and the mount's own model (currentRA, currentDEC) reads it back.
#include <gtest/gtest.h>
#include <cmath>

#include "core/CoordinateMath.hpp"
#include "core/types/DayTime.hpp"
#include "core/types/Declination.hpp"

namespace {

constexpr float kStepsPerRaDeg = 881.21f;                     // OAE defaults (TMC2209, 8 slew microsteps)
constexpr float kSph = kStepsPerRaDeg * 14.95904348958f;      // Mount: stepsPerSiderealHour
constexpr float kStepsPerDecDeg = 2000.0f;
constexpr float kPhys = 7.0f;                                 // RA_PHYSICAL_LIMIT
constexpr float kLimLeft = 5.0f, kLimRight = 7.0f;            // RA_LIMIT_LEFT, RA_LIMIT_RIGHT

struct Steps
{
    long ra, dec;
};

// Mount::calculateRAandDECSteppers with _zeroPosDEC 0. decDeg celestial; zeroRa = the home reference (LST at home + 6 h north, - 6 h south).
Steps calc(float raH, float decDeg, float zeroRa, float trk, bool north, bool fixed, float limLeft = kLimLeft,
           float limRight = kLimRight, float phys = kPhys)
{
    core::DayTime raTarget(raH);
    raTarget.subtractTime(core::DayTime(zeroRa));
    float moveRA = raTarget.getTotalHours();
    float delta = raH - (zeroRa + trk);
    while (delta > 12)
        delta -= 24;
    while (delta < -12)
        delta += 24;
    while (moveRA > 12)
        moveRA -= 24;
    if (fixed)
        moveRA = core::gotoMoveRaHours(moveRA, delta, trk);
    const long axisSec = core::Declination::celestialToAxisSeconds(std::lround(decDeg * 3600.0f), north);
    float moveDEC = axisSec / 3600.0f;
    if (!north)
        moveDEC = -moveDEC;
    // Upstream swaps the limits in the south; ours (m24: TRK and RA turn one motor in both hemispheres) does not and clamps to the ring.
    float limL = north ? -limLeft : -limRight, limR = north ? limRight : limLeft;
    if (fixed)
        limL = -core::gotoFlipLimit(limLeft, phys), limR = core::gotoFlipLimit(limRight, phys);
    if (delta > limR)
    {
        moveRA -= 12.0f;
        moveDEC = -moveDEC;
    }
    else if (delta < limL)
    {
        moveRA += 12.0f;
        moveDEC = -moveDEC;
    }
    return {static_cast<long>(-moveRA * kSph), static_cast<long>(moveDEC * kStepsPerDecDeg)};
}

float ringHours(long raSteps, float trk)
{
    return raSteps / (kStepsPerRaDeg * 15.0f) + trk;
}

// Mount::currentRA / currentDEC (+ Declination's axis to sky) at these counters: where the mount says it points.
void model(const Steps &s, float zeroRa, bool north, float &raH, float &decDeg)
{
    const float degreePos = s.dec / kStepsPerDecDeg;
    raH = std::fmod(-s.ra / kSph + zeroRa + (degreePos < 0 ? 12.0f : 0.0f) + 48.0f, 24.0f);
    decDeg = core::Declination::axisToCelestialSeconds(std::lround(degreePos * 3600.0f), north) / 3600.0f;
}

float raDiffDeg(float a, float b)
{
    float d = std::fmod(a - b + 36.0f, 24.0f) - 12.0f;
    return std::fabs(d) * 15.0f;
}

}  // namespace

// The bench case: home at LST 18:00 (reference 0 h), 3 h tracked, then M101 (RA 14.054 h, Dec +54.35, HA 6.95 h).
TEST(GotoRaWrap, M101AfterThreeHoursTracked)
{
    const Steps up = calc(14.054f, 54.35f, 0.0f, 3.0f, true, false);
    EXPECT_GT(ringHours(up.ra, 3.0f), 24.0f);  // upstream: a whole turn past the west end
    const Steps s = calc(14.054f, 54.35f, 0.0f, 3.0f, true, true);
    EXPECT_NEAR(ringHours(s.ra, 3.0f), 0.96f, 0.05f);
    EXPECT_TRUE(core::gotoRaInRing(s.ra, 3.0f, kStepsPerRaDeg, kPhys));
    EXPECT_FALSE(core::gotoRaInRing(up.ra, 3.0f, kStepsPerRaDeg, kPhys));
    EXPECT_EQ(up.dec, s.dec);
    float ra, dec;
    model(s, 0.0f, true, ra, dec);
    EXPECT_LT(raDiffDeg(ra, 14.054f), 0.01f);
    EXPECT_NEAR(dec, 54.35f, 0.01f);
}

// Every hour angle, tracked hours 0..12 h (a night from a dusk home), both hemispheres: inside the ring and pointing at
// the target, never refused (with 5 / 7 h flip limits and a 7 h ring a side always fits); in the north, where upstream's
// target was already inside the ring the numbers are unchanged (the south differs from upstream by m24's missing swap).
TEST(GotoRaWrap, SweepInsideTheRingAndOnTarget)
{
    const float lats[] = {40.0f, -33.9f};
    int changed = 0;
    for (float lat : lats)
    {
        const bool north = lat > 0;
        for (int trkQ = 0; trkQ <= 48; ++trkQ)  // 0..12 h in 15 min
        {
            const float trk = trkQ * 0.25f;
            const float zeroRa = 5.5f;  // home at LST 23:30
            const float lst = zeroRa - (north ? 6.0f : -6.0f) + trk * 1.0027379f;
            for (int haQ = -240; haQ <= 240; ++haQ)  // HA -12..12 h in 3 min
            {
                const float ha = haQ * 0.05f;
                const float raH = std::fmod(lst - ha + 48.0f, 24.0f);
                for (int decQ = -4; decQ <= 4; ++decQ)
                {
                    const float decDeg = decQ * 20.0f;
                    const Steps s = calc(raH, decDeg, zeroRa, trk, north, true);
                    const Steps up = calc(raH, decDeg, zeroRa, trk, north, false);
                    SCOPED_TRACE(::testing::Message() << "lat " << lat << " trk " << trk << " ha " << ha << " dec " << decDeg);
                    ASSERT_TRUE(core::gotoRaInRing(s.ra, trk, kStepsPerRaDeg, kPhys)) << "ring " << ringHours(s.ra, trk);
                    float ra, dec;
                    model(s, zeroRa, north, ra, dec);
                    ASSERT_LT(raDiffDeg(ra, raH), 0.01f);
                    ASSERT_NEAR(dec, decDeg, 0.01f);
                    if (!north)
                        continue;  // m24: no southern swap, so upstream's southern numbers are no baseline (the checks above hold)
                    if (core::gotoRaInRing(up.ra, trk, kStepsPerRaDeg, kPhys))
                    {
                        ASSERT_EQ(up.ra, s.ra);
                        ASSERT_EQ(up.dec, s.dec);
                    }
                    else
                        ++changed;
                }
            }
        }
    }
    EXPECT_GT(changed, 0);  // the sweep crosses upstream's bad band
}

// The ring window: home is counter + tracked hours = 0, the ends raphys each side.
TEST(GotoRaWrap, RingWindowFollowsTrackedHours)
{
    const float h = kStepsPerRaDeg * 15.0f;  // counter steps per ring hour
    EXPECT_TRUE(core::gotoRaInRing(static_cast<long>(-9.9f * h), 3.0f, kStepsPerRaDeg, kPhys));
    EXPECT_FALSE(core::gotoRaInRing(static_cast<long>(-10.1f * h), 3.0f, kStepsPerRaDeg, kPhys));
    EXPECT_TRUE(core::gotoRaInRing(static_cast<long>(3.9f * h), 3.0f, kStepsPerRaDeg, kPhys));
    EXPECT_FALSE(core::gotoRaInRing(static_cast<long>(4.1f * h), 3.0f, kStepsPerRaDeg, kPhys));
    EXPECT_TRUE(core::gotoRaInRing(0, 0.0f, kStepsPerRaDeg, kPhys));
}

// Flip limits outside [12 h - raphys, raphys] (rows allow 1..9 h each) are clamped: the GoTo takes the side that fits.
TEST(GotoRaWrap, FlipLimitsClampedToTheRing)
{
    EXPECT_FLOAT_EQ(6.0f, core::gotoFlipLimit(7.0f, 6.0f));
    EXPECT_FLOAT_EQ(5.0f, core::gotoFlipLimit(3.0f, 7.0f));
    EXPECT_FLOAT_EQ(6.5f, core::gotoFlipLimit(6.5f, 7.0f));
    const float trk = 2.0f;
    for (float delta : {6.2f, 6.5f, 6.9f})  // ring end 6 h, ralimr left at 7 h: past the end unflipped, flipped fits
    {
        const float raH = std::fmod(trk + delta + 24.0f, 24.0f);  // home reference 0 h
        const Steps s = calc(raH, 50.0f, 0.0f, trk, true, true, kLimLeft, 7.0f, 6.0f);
        EXPECT_TRUE(core::gotoRaInRing(s.ra, trk, kStepsPerRaDeg, 6.0f)) << delta;
        EXPECT_NEAR(ringHours(s.ra, trk), 12.0f - delta, 0.05f) << delta;
    }
    // 3 h limits, ring end 7 h: delta -4 h stays unflipped (was a flip to ring -8 h)
    const Steps s = calc(20.0f, 50.0f, 0.0f, 0.0f, true, true, 3.0f, 3.0f);
    EXPECT_NEAR(ringHours(s.ra, 0.0f), 4.0f, 0.05f);
    EXPECT_TRUE(core::gotoRaInRing(s.ra, 0.0f, kStepsPerRaDeg, kPhys));
}

// A ring end under 6 h leaves a band neither side reaches: Mount::startSlewingToTarget refuses it (core::gotoRaInRing)
// instead of driving there.
TEST(GotoRaWrap, UnreachableTargetIsRefused)
{
    const Steps s = calc(6.0f, 50.0f, 0.0f, 0.0f, true, true, kLimLeft, kLimRight, 5.0f);  // delta 6 h, ring end 5 h
    EXPECT_FALSE(core::gotoRaInRing(s.ra, 0.0f, kStepsPerRaDeg, 5.0f));
}
