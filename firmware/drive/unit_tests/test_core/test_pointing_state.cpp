// m25 pointing model on the Drive (core/PointingState): staging and the epoch, the side helper, and a GoTo end to end
// through a mirror of Mount::calculateRAandDECSteppers (as test_goto_ra_wrap.cpp) and Mount's readings: the steps a
// corrected GoTo gives, read back through the model, land on the sky target, on both sides and in both hemispheres.
#include <gtest/gtest.h>
#include <cmath>

#include "core/CoordinateMath.hpp"
#include "core/PointingState.hpp"
#include "core/types/DayTime.hpp"
#include "core/types/Declination.hpp"

using core::PointingState;
using oafe_pointing::Term;

namespace
{
PointingState withModel(const long (&t)[oafe_pointing::kTerms], uint8_t sides = 3)
{
    PointingState p;
    for (int k = 0; k < oafe_pointing::kTerms; ++k)
        EXPECT_TRUE(p.stage(k, t[k]));
    EXPECT_TRUE(p.activate(p.epoch(), sides));
    return p;
}

}  // namespace

TEST(PointingState, StageThenActivateWithTheCurrentEpoch)
{
    PointingState p;
    EXPECT_FALSE(p.on());
    EXPECT_EQ(0u, p.epoch());
    EXPECT_TRUE(p.stage(Term::IH, 120));
    EXPECT_TRUE(p.stage(Term::ME, -7200));
    EXPECT_FALSE(p.on());  // staged terms never apply before :XPA
    EXPECT_TRUE(p.activate(0, 3));
    EXPECT_TRUE(p.on());
    EXPECT_EQ(120.0f, p.terms().v[Term::IH]);
    EXPECT_EQ(-7200.0f, p.terms().v[Term::ME]);
    for (int k : {Term::ID, Term::CH, Term::NP, Term::MA})
        EXPECT_EQ(0.0f, p.terms().v[k]) << k;  // unstaged terms are zero
    // Staging was reset: a second activate makes the identity
    EXPECT_TRUE(p.activate(0, 3));
    EXPECT_EQ(0.0f, p.terms().v[Term::IH]);
}

TEST(PointingState, StaleEpochRefusedAndStagingDropped)
{
    PointingState p;
    p.geometryChanged();
    EXPECT_TRUE(p.stage(Term::ID, 300));
    EXPECT_FALSE(p.activate(0, 3));
    EXPECT_FALSE(p.on());
    EXPECT_TRUE(p.activate(1, 3));  // the staging went with the refusal
    EXPECT_EQ(0.0f, p.terms().v[Term::ID]);
}

TEST(PointingState, SidesMaskChecked)
{
    PointingState p;
    EXPECT_FALSE(p.activate(0, 0));
    EXPECT_FALSE(p.activate(0, 4));
    EXPECT_FALSE(p.on());
    EXPECT_TRUE(p.activate(0, 2));
    EXPECT_FALSE(p.covers(false));
    EXPECT_TRUE(p.covers(true));
    p.clear();
    EXPECT_FALSE(p.covers(true));
}

TEST(PointingState, StageBounds)
{
    PointingState p;
    EXPECT_TRUE(p.stage(0, 7200));
    EXPECT_TRUE(p.stage(5, -7200));
    EXPECT_FALSE(p.stage(0, 7201));
    EXPECT_FALSE(p.stage(0, -7201));
    EXPECT_FALSE(p.stage(6, 1));
    EXPECT_FALSE(p.stage(-1, 1));
}

TEST(PointingState, ClearKeepsTheEpochGeometryBumpsIt)
{
    PointingState p = withModel({60, 60, 60, 60, 60, 60});
    p.geometryChanged();
    p.geometryChanged();
    EXPECT_TRUE(p.stage(Term::IH, 1));
    EXPECT_TRUE(p.activate(2, 3));
    p.clear();
    EXPECT_FALSE(p.on());
    EXPECT_EQ(2u, p.epoch());
    EXPECT_TRUE(p.stage(Term::IH, 5));
    p.geometryChanged();  // drops the model and the staging
    EXPECT_EQ(3u, p.epoch());
    EXPECT_TRUE(p.activate(3, 3));
    EXPECT_EQ(0.0f, p.terms().v[Term::IH]);
    for (int i = 0; i < 65533; ++i)
        p.geometryChanged();
    EXPECT_EQ(0u, p.epoch());  // 16 bits, wraps
}

// ---- the side helper ----

constexpr float kLimL = -5.0f, kLimR = 7.0f,
                kPhysH = 7.0f;  // core::gotoFlipLimit of the OAE defaults (5 / 7 h, ring 7 h): no southern swap (m24)

TEST(PointingSide, OffIsTheChainUnchanged)
{
    PointingState p;
    for (float delta : {-11.0f, -5.01f, -4.99f, 0.0f, 6.99f, 7.01f, 11.9f})
    {
        float ra = std::fmod(3.0f + delta + 24.0f, 24.0f), dec = 40.0f;
        const float ra0 = ra;
        EXPECT_EQ(core::gotoSolution(delta, kLimL, kLimR), p.gotoTarget(5.0f, 3.0f, kLimL, kLimR, kPhysH, ra, dec)) << delta;
        EXPECT_EQ(ra0, ra);
        EXPECT_EQ(40.0f, dec);
    }
    EXPECT_EQ(1, core::gotoSolution(7.01f, kLimL, kLimR));
    EXPECT_EQ(2, core::gotoSolution(-5.01f, kLimL, kLimR));
    EXPECT_EQ(0, core::gotoSolution(7.0f, kLimL, kLimR));
}

// A target just inside a limit whose corrected (raw) position lies past it takes the flip side; IH shifts RA alike on
// both sides, so the flip side keeps it.
TEST(PointingSide, CorrectedPastALimitFlips)
{
    const float home = 3.0f, lst = 9.0f;
    PointingState p = withModel({7200, 0, 0, 0, 0, 0});  // RA_raw = RA_sky + 8 min
    float ra = home + kLimR - 0.05f, dec = 0.0f;
    EXPECT_EQ(1, p.gotoTarget(lst, home, kLimL, kLimR, kPhysH, ra, dec));
    EXPECT_GT(core::wrapHours12(ra - home), kLimR);
    p   = withModel({-7200, 0, 0, 0, 0, 0});
    ra  = home + kLimL + 0.05f;
    dec = 0.0f;
    EXPECT_EQ(2, p.gotoTarget(lst, home, kLimL, kLimR, kPhysH, ra, dec));
    EXPECT_LT(core::wrapHours12(ra - home), kLimL);
}

// CH turns RA one way on the home side and the other way flipped: the switch happens once and is never undone, even
// though the flipped raw position lies back inside the limit.
TEST(PointingSide, SwitchesOnceNeverBack)
{
    const float home = 3.0f, lst = 9.0f;
    PointingState p = withModel({0, 0, 7200, 0, 0, 0});
    float ra = home + kLimR - 0.05f, dec = 0.0f;
    EXPECT_EQ(1, p.gotoTarget(lst, home, kLimL, kLimR, kPhysH, ra, dec));
    EXPECT_LT(core::wrapHours12(ra - home), kLimR);  // flipped raw: inside the limit, still the flip side
    EXPECT_NEAR(core::wrapHours12(ra - home), kLimR - 0.05f - 2.0f / 15.0f, 1e-3f);
}

// A fit from home-side points only (sides 1): a GoTo that takes the flip side goes to the sky target uncorrected and its
// reading is raw; the home side is corrected.
TEST(PointingSide, OnlyTheCoveredSideIsCorrected)
{
    const float home = 3.0f, lst = 9.0f;
    const PointingState p = withModel({600, 300, 900, 0, 0, 0}, 1);
    float ra = home + 2.0f, dec = 30.0f;  // home side
    EXPECT_EQ(0, p.gotoTarget(lst, home, kLimL, kLimR, kPhysH, ra, dec));
    EXPECT_GT(std::fabs(ra - (home + 2.0f)) * 15.0f * 60.0f, 5.0f);  // arcminutes
    ra = home + 9.0f, dec = 30.0f;                                   // the flip side
    EXPECT_EQ(1, p.gotoTarget(lst, home, kLimL, kLimR, kPhysH, ra, dec));
    EXPECT_EQ(home + 9.0f, ra);
    EXPECT_EQ(30.0f, dec);
    p.reading(lst, true, ra, dec);
    EXPECT_EQ(home + 9.0f, ra);
    EXPECT_EQ(30.0f, dec);
    p.reading(lst, false, ra, dec);
    EXPECT_NE(30.0f, dec);
}

// At the left edge the home side's limit (5 h) is a flip limit short of the ring end (7 h): a raw position past it whose
// flip side would land past the ring end stays on the home side (inside the ring), as the GoTo without the model does.
TEST(PointingSide, NoSwitchToASideThatDoesNotFit)
{
    const float home = 3.0f, lst = 9.0f;
    const PointingState p = withModel({0, 0, -7200, 0, 0, 0});
    float ra = home + kLimL + 0.05f, dec = 0.0f;
    EXPECT_EQ(0, p.gotoTarget(lst, home, kLimL, kLimR, kPhysH, ra, dec));
    EXPECT_LT(core::wrapHours12(ra - home), kLimL);    // past the flip limit
    EXPECT_GT(core::wrapHours12(ra - home), -kPhysH);  // inside the ring
}

// ---- a GoTo end to end, both hemispheres ----

namespace
{
constexpr float kStepsPerRaDeg  = 881.21f;
constexpr float kSph            = kStepsPerRaDeg * 14.95904348958f;  // Mount: stepsPerSiderealHour
constexpr float kStepsPerDecDeg = 2000.0f;
constexpr float kPhys           = 7.0f;

struct Steps {
    long ra, dec;
};

// Mount::calculateRAandDECSteppers (OAFE_STM32, _zeroPosDEC 0) with the m25 hook: the sky target's RA through DayTime,
// the model's RA shift added in float hours to moveRA and the delta, DEC from the raw target, the helper's solution.
Steps calc(const PointingState &p, float lst, float raH, float decDeg, float zeroRa, float trk, bool north)
{
    core::DayTime raTarget(raH);
    raTarget.subtractTime(core::DayTime(zeroRa));
    float moveRA       = raTarget.getTotalHours();
    const float homeRA = zeroRa + trk;
    float rawRa = raH, rawDec = decDeg;
    const int solution = p.gotoTarget(lst, homeRA, kLimL, kLimR, kPhys, rawRa, rawDec);
    const float shift  = core::wrapHours12(rawRa - raH);
    moveRA += shift;
    float delta = raH + shift - homeRA;
    while (delta > 12)
        delta -= 24;
    while (delta < -12)
        delta += 24;
    while (moveRA > 12)
        moveRA -= 24;
    moveRA             = core::gotoMoveRaHours(moveRA, delta, trk);
    const long axisSec = core::Declination::celestialToAxisSeconds(std::lround(rawDec * 3600.0f), north);
    float moveDEC      = axisSec / 3600.0f;
    if (!north)
        moveDEC = -moveDEC;
    if (solution == 1)
    {
        moveRA -= 12.0f;
        moveDEC = -moveDEC;
    }
    else if (solution == 2)
    {
        moveRA += 12.0f;
        moveDEC = -moveDEC;
    }
    return {static_cast<long>(-moveRA * kSph), static_cast<long>(moveDEC * kStepsPerDecDeg)};
}

// Mount::rawPosition + skyPosition at these counters: what :GR/:GD and the LCD show.
void reading(const PointingState &p, float lst, const Steps &s, float zeroRa, bool north, float &raH, float &decDeg)
{
    const float degreePos = s.dec / kStepsPerDecDeg;
    raH                   = std::fmod(-s.ra / kSph + zeroRa + (degreePos < 0 ? 12.0f : 0.0f) + 48.0f, 24.0f);
    decDeg                = north ? 90.0f - std::fabs(degreePos) : std::fabs(degreePos) - 90.0f;
    p.reading(lst, degreePos < 0, raH, decDeg);
}

float skyErrDeg(float ra1, float dec1, float ra2, float dec2)
{
    const float dRa = core::wrapHours12(ra1 - ra2) * 15.0f * std::cos(dec2 * 3.14159265f / 180.0f);
    return std::hypot(dRa, dec1 - dec2);
}

}  // namespace

TEST(PointingGoto, ReadsBackOnTargetBothSidesBothHemispheres)
{
    const PointingState off;
    int flipped = 0, home = 0, refused = 0;
    float maxShift = 0.0f;
    for (uint8_t sides : {3, 1, 2})  // both pier sides covered, or one (the other then goes uncorrected)
        for (float lat : {41.0f, -33.9f})
        {
            const PointingState p = withModel({900, -1200, 1500, -600, 1800, -1500}, sides);  // 10-30'
            const bool north      = lat > 0;
            for (float trk : {0.0f, 3.0f})
            {
                const float zeroRa = 5.5f;
                const float lst    = std::fmod(zeroRa - (north ? 6.0f : -6.0f) + trk * 1.0027379f + 24.0f, 24.0f);
                for (int haQ = -22; haQ <= 22; ++haQ)  // HA -11..11 h in 30 min
                {
                    const float raH = std::round(std::fmod(lst - haQ * 0.5f + 48.0f, 24.0f) * 3600.0f) / 3600.0f;  // whole seconds
                    for (int decQ = -4; decQ <= 4; ++decQ)
                    {
                        const float decDeg = decQ * 20.0f;
                        SCOPED_TRACE(::testing::Message() << "sides " << int(sides) << " lat " << lat << " trk " << trk << " ha "
                                                          << haQ * 0.5f << " dec " << decDeg);
                        const Steps s = calc(p, lst, raH, decDeg, zeroRa, trk, north);
                        if (!core::gotoRaInRing(s.ra, trk, kStepsPerRaDeg, kPhys))
                        {
                            ++refused;  // the ring guard refuses it whole: nothing moves
                            continue;
                        }
                        (s.dec < 0 ? flipped : home)++;
                        float ra, dec;
                        reading(p, lst, s, zeroRa, north, ra, dec);
                        ASSERT_LT(skyErrDeg(ra, dec, raH, decDeg), 0.005f) << "ra " << ra << " dec " << dec;
                        // The same counters read without the model are where the mount points mechanically: off by the shift
                        reading(off, lst, s, zeroRa, north, ra, dec);
                        maxShift = std::fmax(maxShift, skyErrDeg(ra, dec, raH, decDeg));
                    }
                }
            }
        }
    EXPECT_GT(flipped, 300);
    EXPECT_GT(home, 300);
    EXPECT_EQ(0, refused);      // a side always fits with 5 / 7 h limits and a 7 h ring (as test_goto_ra_wrap)
    EXPECT_GT(maxShift, 0.3f);  // the model really moved the GoTos
}
