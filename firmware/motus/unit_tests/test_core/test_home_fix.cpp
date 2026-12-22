// Set home from a plate solve (core/HomeFix): the step counters move so the mount's own model (Mount::currentRA,
// currentDEC, with the sync offsets back at their home reference) shows the solved position, and only a small
// correction near home is taken.
#include <gtest/gtest.h>
#include <cmath>

#include "core/CoordinateMath.hpp"
#include "core/HomeFix.hpp"

using core::HomeFixIn;
using core::HomeFixOut;
using core::HomeFixResult;

namespace {

constexpr float kStepsPerRaDeg = 881.24f;
constexpr float kSph = kStepsPerRaDeg * 14.95904348958f;  // Mount: stepsPerSiderealHour
constexpr float kStepsPerDecDeg = 2000.0f;

float norm24(float h)
{
    while (h < 0)
        h += 24;
    while (h >= 24)
        h -= 24;
    return h;
}

// Mount::currentRA / currentDEC with _zeroPosDEC = 0: hours and the DEC axis degrees.
float modelRa(float zero, long raSteps, long decSteps)
{
    float h = zero - raSteps / kSph;
    if (decSteps / kStepsPerDecDeg < 0)
        h += 12;
    return norm24(h);
}
float modelDecAxis(long decSteps) { return decSteps / kStepsPerDecDeg; }
// The celestial Dec of a DEC axis angle (Declination::axisToCelestialSeconds).
float decOf(float axis, bool north) { return north ? 90 - std::fabs(axis) : std::fabs(axis) - 90; }

HomeFixIn at(long raSteps, long decSteps, float zero, float solvedRa, float solvedDec, bool north = true, float tracked = 0)
{
    HomeFixIn in{};
    in.raSteps = raSteps;
    in.decSteps = decSteps;
    in.trackedHours = tracked;
    in.stepsPerRaDeg = kStepsPerRaDeg;
    in.stepsPerSiderealHour = kSph;
    in.stepsPerDecDeg = kStepsPerDecDeg;
    in.zeroRaHours = zero;
    in.solvedRaHours = solvedRa;
    in.solvedDecDeg = solvedDec;
    in.north = north;
    in.tracking = true;
    return in;
}

}  // namespace

TEST(HomeFixTest, NoErrorMovesNothing)
{
    const long ra = 2000, dec = 40000;  // RA 2.3 deg, DEC 20 deg from home
    const float zero = 10.5f;
    const HomeFixOut o = core::homeFix(at(ra, dec, zero, modelRa(zero, ra, dec), decOf(modelDecAxis(dec), true)));
    EXPECT_EQ(HomeFixResult::Done, o.result);
    EXPECT_NEAR(ra, o.raSteps, 1);
    EXPECT_NEAR(dec, o.decSteps, 1);
    EXPECT_NEAR(0, o.raShiftDeg, 0.01);
    EXPECT_NEAR(0, o.decShiftDeg, 0.01);
}

// Home set 2 deg off on RA and 1.5 deg on DEC: the counters move by that, and the model then shows the solve.
TEST(HomeFixTest, HomeOffByAFewDegreesIsCorrected)
{
    const float zero = 3.25f;
    const long ra = -4000, dec = 36000;  // DEC 18 deg from home, the side GoTos use
    const long trueRa = ra + std::lround(2.0f * kStepsPerRaDeg);
    const long trueDec = dec + std::lround(1.5f * kStepsPerDecDeg);
    const float sRa = modelRa(zero, trueRa, trueDec), sDec = decOf(modelDecAxis(trueDec), true);
    const HomeFixOut o = core::homeFix(at(ra, dec, zero, sRa, sDec));
    ASSERT_EQ(HomeFixResult::Done, o.result);
    EXPECT_NEAR(trueRa, o.raSteps, 2);
    EXPECT_NEAR(trueDec, o.decSteps, 2);
    EXPECT_NEAR(sRa, modelRa(zero, o.raSteps, o.decSteps), 1e-3);
    EXPECT_NEAR(sDec, decOf(modelDecAxis(o.decSteps), true), 1e-3);
    EXPECT_NEAR(2.0, o.raShiftDeg, 0.01);
    EXPECT_NEAR(1.5, o.decShiftDeg, 0.01);
}

// DEC turned the other way from home: the mount's position model and its GoTo maths disagree there (upstream), so the
// fix is refused rather than put the counters where no GoTo would go. The same in both hemispheres.
TEST(HomeFixTest, RefusedOnTheOtherSide)
{
    const float zero = 3.25f;
    for (bool north : {true, false})
    {
        const long dec = -36000;
        const float sRa = modelRa(zero, 0, dec), sDec = decOf(modelDecAxis(dec), north);
        EXPECT_EQ(HomeFixResult::Side, core::homeFix(at(0, dec, zero, sRa, sDec, north)).result) << north;
    }
}

// South, DEC counter up (the side a GoTo from home takes, :MXd +): taken like the north, Dec -72 deg.
TEST(HomeFixTest, SouthHomeSideIsTaken)
{
    const float zero = 3.25f;
    const long ra = -4000, dec = 36000;
    const long trueRa = ra + std::lround(2.0f * kStepsPerRaDeg);
    const long trueDec = dec + std::lround(1.5f * kStepsPerDecDeg);
    const float sRa = modelRa(zero, trueRa, trueDec), sDec = decOf(modelDecAxis(trueDec), false);
    ASSERT_NEAR(-70.5f, sDec, 1e-3);
    const HomeFixOut o = core::homeFix(at(ra, dec, zero, sRa, sDec, false));
    ASSERT_EQ(HomeFixResult::Done, o.result);
    EXPECT_NEAR(trueRa, o.raSteps, 2);
    EXPECT_NEAR(trueDec, o.decSteps, 2);
    EXPECT_NEAR(2.0, o.raShiftDeg, 0.01);
    EXPECT_NEAR(1.5, o.decShiftDeg, 0.01);
}

// The RA difference is taken the short way round 0/24 h.
TEST(HomeFixTest, RaWrapsAtMidnight)
{
    const long ra = 0, dec = 40000;
    const float zero = 0.02f;  // the model reads 0.02 h
    const float solved = 23.98f;  // 0.04 h less: about 0.6 deg
    const HomeFixOut o = core::homeFix(at(ra, dec, zero, solved, decOf(modelDecAxis(dec), true)));
    ASSERT_EQ(HomeFixResult::Done, o.result);
    EXPECT_NEAR(0.04f * kSph, o.raSteps, 2);  // steps up = RA down
    EXPECT_NEAR(solved, modelRa(zero, o.raSteps, o.decSteps), 1e-3);
}

TEST(HomeFixTest, RefusedAwayFromHome)
{
    const float zero = 6;
    auto run = [&](long ra, long dec, float tracked) {
        return core::homeFix(at(ra, dec, zero, modelRa(zero, ra, dec), decOf(modelDecAxis(dec), true), true, tracked)).result;
    };
    EXPECT_EQ(HomeFixResult::Done, run(std::lround(29.0f * kStepsPerRaDeg), 40000, 0));
    EXPECT_EQ(HomeFixResult::Far, run(std::lround(31.0f * kStepsPerRaDeg), 40000, 0));  // RA past 30 deg
    EXPECT_EQ(HomeFixResult::Far, run(0, std::lround(31.0f * kStepsPerDecDeg), 0));     // DEC past 30 deg
    EXPECT_EQ(HomeFixResult::Far, run(0, 40000, 2.5f));  // tracked 2.5 h: the RA axis is 37 deg from home
}

// Near the pole the RA angle cannot be read from the frame's centre (either pole).
TEST(HomeFixTest, RefusedNearThePole)
{
    const float zero = 6;
    for (bool north : {true, false})
    {
        const long dec = std::lround(10.0f * kStepsPerDecDeg);
        const HomeFixOut o = core::homeFix(at(0, dec, zero, modelRa(zero, 0, dec), decOf(modelDecAxis(dec), north), north));
        EXPECT_EQ(HomeFixResult::Pole, o.result) << north;
        const long ok = std::lround(16.0f * kStepsPerDecDeg);
        EXPECT_EQ(HomeFixResult::Done, core::homeFix(at(0, ok, zero, modelRa(zero, 0, ok), decOf(modelDecAxis(ok), north), north)).result)
            << north;
    }
}

// More than 5 deg on either axis: not a home set by eye at the marks (a bad solve, or the other side of the pole).
TEST(HomeFixTest, RefusedWhenTheCorrectionIsBig)
{
    const float zero = 6;
    const long ra = 0, dec = 40000;
    const float sDec = decOf(modelDecAxis(dec), true);
    EXPECT_EQ(HomeFixResult::Big, core::homeFix(at(ra, dec, zero, modelRa(zero, ra, dec) + 0.4f, sDec)).result);  // 6 deg
    EXPECT_EQ(HomeFixResult::Done, core::homeFix(at(ra, dec, zero, modelRa(zero, ra, dec) + 0.3f, sDec)).result);
    EXPECT_EQ(HomeFixResult::Big, core::homeFix(at(ra, dec, zero, modelRa(zero, ra, dec), sDec - 6)).result);
    const HomeFixOut o = core::homeFix(at(ra, dec, zero, modelRa(zero, ra, dec) + 12, sDec));  // the other side
    EXPECT_EQ(HomeFixResult::Big, o.result);
}

TEST(HomeFixTest, ReplyBody)
{
    char b[32];
    HomeFixOut o{};
    o.result = HomeFixResult::Done;
    o.raShiftDeg = 2.0f;
    o.decShiftDeg = -1.51f;
    EXPECT_EQ(9u, core::formatHomeFix(b, sizeof b, o));
    EXPECT_STREQ("1,120,-91", b);
    o.result = HomeFixResult::Refused;
    core::formatHomeFix(b, sizeof b, o);
    EXPECT_STREQ("0,0,0", b);
    o.result = HomeFixResult::Pole;
    o.raShiftDeg = -0.004f;
    o.decShiftDeg = 0;
    core::formatHomeFix(b, sizeof b, o);
    EXPECT_STREQ("3,0,0", b);
}

// Not the model's own formulas: after the fix a GoTo to the solved position (the mount's GoTo maths,
// core::calculateStepperPositions, fed as Mount::calculateRAandDECSteppers feeds it, with the new sky reference and
// zeroPosDEC 0) asks for exactly the new counters: the mount already stands there. Home set off either way, both
// hemispheres.
TEST(HomeFixTest, GotoToTheSolveStaysPut)
{
    const float zero = 3.25f, tracked = 0.5f;
    for (bool north : {true, false})
        for (long dec : {40000L, 50000L})
            for (float raOff : {2.0f, -2.0f})
            {
                const long ra = -4000;
                const long trueRa = ra + std::lround(raOff * kStepsPerRaDeg);
                const long trueDec = dec - std::lround(1.5f * kStepsPerDecDeg);
                const float sRa = modelRa(zero, trueRa, trueDec), sDec = decOf(modelDecAxis(trueDec), north);
                const HomeFixOut o = core::homeFix(at(ra, dec, zero, sRa, sDec, north, tracked));
                ASSERT_EQ(HomeFixResult::Done, o.result) << north << " " << dec << " " << raOff;
                core::SlewGeometry g{};
                float moveRA = norm24(sRa - o.zeroRaHours);
                if (moveRA > 12)
                    moveRA -= 24;
                float delta = norm24(sRa - (o.zeroRaHours + tracked));
                if (delta > 12)
                    delta -= 24;
                // :Sd's axis value (Declination::celestialToAxisSeconds: south -(90 + dec), not above 0), negated in the south
                // as Mount::calculateRAandDECSteppers does.
                const float axis = north ? 90 - sDec : -(90 + sDec);
                g.moveRA = moveRA;
                g.moveDEC = north ? axis : -axis;
                g.homeTargetDeltaRA = delta;
                g.stepsPerSiderealHour = kSph;
                g.stepsPerDECDegree = kStepsPerDecDeg;
                g.zeroPosDEC = 0;
                g.raLimitL = -core::gotoFlipLimit(5.0f, 7.0f);  // RA_LIMIT_LEFT / RIGHT and RA_PHYSICAL_LIMIT, as Mount
                g.raLimitR = core::gotoFlipLimit(7.0f, 7.0f);
                const core::SlewResult r = core::calculateStepperPositions(g);
                EXPECT_NEAR(o.raSteps, r.targetRASteps, 2) << north << " " << dec << " " << raOff;
                EXPECT_NEAR(o.decSteps, r.targetDECSteps, 2) << north << " " << dec << " " << raOff;
            }
}

// Idle, the sky turns between the exposure and :XHS and nothing cancels it: refused until the mount tracks.
TEST(HomeFixTest, RefusedWhileIdle)
{
    const float zero = 6;
    const long dec = 40000;
    HomeFixIn in = at(0, dec, zero, modelRa(zero, 0, dec), decOf(modelDecAxis(dec), true));
    EXPECT_EQ(HomeFixResult::Done, core::homeFix(in).result);
    in.tracking = false;
    EXPECT_EQ(HomeFixResult::Idle, core::homeFix(in).result);
    char b[16];
    core::formatHomeFix(b, sizeof b, core::homeFix(in));
    EXPECT_STREQ("6,0,0", b);
}
