#include <gtest/gtest.h>
#include <cstring>
#include "core/AngleMove.hpp"
#include "core/AzAltLimit.hpp"

namespace {

// Bench values (:XCA, 2026-12-04): RA 881 steps/deg at slew microsteps (8), DEC 2000 (16); fine is 256 on both.
constexpr float kRaPerDeg  = 881.0f;
constexpr float kDecPerDeg = 2000.0f;
constexpr long kRaRatio    = 256 / 8;
constexpr long kDecRatio   = 256 / 16;

TEST(AngleMove, TheListsAreTheBacklogOnes)
{
    const int32_t ra[] = {5, 30, 120, 600, 3600, 36000}, az[] = {1, 10, 60, 600, 3600, 7200}, fo[] = {100, 500, 1000, 2000, 5000};
    for (int i = 0; i < 6; ++i)
    {
        EXPECT_EQ(core::kAngleTable[0][i], ra[i]);
        EXPECT_EQ(core::kAngleTable[1][i], ra[i]);
        EXPECT_EQ(core::kAngleTable[2][i], az[i]);
        EXPECT_EQ(core::kAngleTable[4][i], az[i]);
    }
    for (int i = 0; i < 5; ++i)
        EXPECT_EQ(core::kAngleTable[3][i], fo[i]);
    EXPECT_EQ(core::angleCount(0), 6);
    EXPECT_EQ(core::angleCount(3), 5);
    EXPECT_EQ(core::angleCount(5), 0);
}

TEST(AngleMove, ListFormat)
{
    char b[64];
    EXPECT_EQ(core::formatAngleList(b, sizeof b, 0, true), std::strlen("1,2|5,30,120,600,3600,36000"));
    EXPECT_STREQ(b, "1,2|5,30,120,600,3600,36000");
    core::formatAngleList(b, sizeof b, 4, false);
    EXPECT_STREQ(b, "0,2|1,10,60,600,3600,7200");
    core::formatAngleList(b, sizeof b, 3, true);
    EXPECT_STREQ(b, "1,2|100,500,1000,2000,5000");
    EXPECT_EQ(core::formatAngleList(b, sizeof b, 5, true), 0u);
    EXPECT_EQ(core::formatAngleList(b, 10, 0, true), 0u);  // does not fit
}

TEST(AngleMove, RateFactorsAreTheLx200Ones)
{
    EXPECT_FLOAT_EQ(core::rateFactor(0), 0.05f);
    EXPECT_FLOAT_EQ(core::rateFactor(1), 0.2f);
    EXPECT_FLOAT_EQ(core::rateFactor(2), 0.5f);
    EXPECT_FLOAT_EQ(core::rateFactor(3), 1.0f);
    EXPECT_FLOAT_EQ(core::rateFactor(4), 0.0f);
}

TEST(AngleMove, ArcSecondsToSteps)
{
    EXPECT_EQ(core::angleToSteps(3600, kRaPerDeg), 881);
    EXPECT_EQ(core::angleToSteps(-36000, kRaPerDeg), -8810);
    EXPECT_EQ(core::angleToSteps(5, kRaPerDeg), 1);                       // 1.2 steps at slew microsteps
    EXPECT_EQ(core::angleToSteps(5, kRaPerDeg * kRaRatio), 39);           // fine: 39 instead of 1
    EXPECT_EQ(core::angleToSteps(5, kDecPerDeg * kDecRatio), 44);         // DEC fine: 44
    EXPECT_EQ(core::angleToSteps(1, 10.0f), 1);                          // 0.003 steps: still one
    EXPECT_EQ(core::angleToSteps(-1, 10.0f), -1);
    EXPECT_EQ(core::angleToSteps(0, kRaPerDeg), 0);
}

TEST(AngleMove, MicrometresToHalfSteps)
{
    EXPECT_EQ(core::focusToSteps(1000, core::kFocusPerMmX10Def), 819);  // 819.2 per mm
    EXPECT_EQ(core::focusToSteps(5000, core::kFocusPerMmX10Def), 4096);
    EXPECT_EQ(core::focusToSteps(-100, core::kFocusPerMmX10Def), -82);
    EXPECT_EQ(core::focusToSteps(1, 10), 1);  // 0.001 half steps: still one
    EXPECT_EQ(core::focusToSteps(0, 8192), 0);
    EXPECT_EQ(core::focusToSteps(999999, core::kFocusPerMmX10Max), 999998900L);  // no overflow
}

TEST(AngleMove, FineUpToTwoArcMinutes)
{
    EXPECT_TRUE(core::useFine(5, kRaRatio, false));
    EXPECT_TRUE(core::useFine(120, kRaRatio, false));  // the boundary is fine
    EXPECT_TRUE(core::useFine(-120, kDecRatio, false));
    EXPECT_FALSE(core::useFine(121, kRaRatio, false));
    EXPECT_FALSE(core::useFine(-600, kDecRatio, false));
    EXPECT_FALSE(core::useFine(5, kRaRatio, true));  // a slew-microstep move still runs: join it
    EXPECT_FALSE(core::useFine(5, 1, false));        // no finer mode (A4988, standalone TMC)
    EXPECT_FALSE(core::useFine(0, kRaRatio, false));
}

TEST(AngleMove, FoldKeepsTheRest)
{
    long rem = 0;
    EXPECT_EQ(core::foldFine(39, rem, kRaRatio), 1);  // 39 / 32
    EXPECT_EQ(rem, 7);
    EXPECT_EQ(core::foldFine(39, rem, kRaRatio), 1);  // 46
    EXPECT_EQ(rem, 14);
    EXPECT_EQ(core::foldFine(39, rem, kRaRatio), 1);  // 53
    EXPECT_EQ(rem, 21);
    EXPECT_EQ(core::foldFine(39, rem, kRaRatio), 1);  // 60
    EXPECT_EQ(rem, 28);
    EXPECT_EQ(core::foldFine(39, rem, kRaRatio), 2);  // 67: the rest adds up, no drift
    EXPECT_EQ(rem, 3);
    EXPECT_EQ(core::foldFine(-40, rem, kRaRatio), -1);  // -37
    EXPECT_EQ(rem, -5);
    long total = 0;
    rem        = 0;
    for (int i = 0; i < 100; ++i)
        total += core::foldFine(39, rem, kRaRatio);
    EXPECT_EQ(total * kRaRatio + rem, 3900);
}

TEST(AngleMove, HoldRunGoesToTheLimitNeverPast)
{
    long steps = 0;
    const float spd = 1000.0f;  // 5 deg = 5000 steps
    ASSERT_TRUE(core::holdRunSteps(0, 1, 5, spd, steps));
    EXPECT_EQ(steps, 5000);
    ASSERT_TRUE(core::holdRunSteps(1200, -1, 5, spd, steps));
    EXPECT_EQ(steps, -6200);
    EXPECT_TRUE(core::azAltMoveAllowed(1200, steps, 5, spd));  // the shared check takes it
    EXPECT_FALSE(core::holdRunSteps(5000, 1, 5, spd, steps));   // at the limit: refused
    EXPECT_FALSE(core::holdRunSteps(6000, 1, 5, spd, steps));   // beyond it (limit lowered)
    ASSERT_TRUE(core::holdRunSteps(6000, -1, 5, spd, steps));  // back toward home from beyond
    EXPECT_EQ(steps, -11000);
    EXPECT_FALSE(core::holdRunSteps(-5000, -1, 5, spd, steps));
    EXPECT_FALSE(core::holdRunSteps(0, 0, 5, spd, steps));
}

TEST(AngleMove, AnAzAltAngleMovePastTheLimitIsRefused)
{
    const float spd = 1000.0f;  // steps per degree; the window is 5 deg = 5000 steps
    EXPECT_TRUE(core::azAltMoveAllowed(0, core::angleToSteps(7200, spd), 5, spd));        // 2 deg
    EXPECT_FALSE(core::azAltMoveAllowed(4000, core::angleToSteps(7200, spd), 5, spd));    // 4 + 2 > 5
    EXPECT_TRUE(core::azAltMoveAllowed(4000, core::angleToSteps(-7200, spd), 5, spd));    // back toward home
    EXPECT_TRUE(core::azAltMoveAllowed(4999, core::angleToSteps(1, spd), 5, spd));         // 1": one step, to the limit
    EXPECT_FALSE(core::azAltMoveAllowed(5000, core::angleToSteps(1, spd), 5, spd));        // past it by one step
}

// RA + is the direction RA increases, east, as :Me#: Mount::startSlewing(EAST) aims the RA counter at -sign * ... (sign
// +1 north, -1 south), so :XCM0 and the LCD's RA + take the RA counter that way, and the RA Pos shows it the same way.
TEST(AngleMove, RaPlusIsEastLikeMe)
{
    EXPECT_EQ(core::raCounterSign(true), -1);
    EXPECT_EQ(core::raCounterSign(false), 1);
    const float spd = 881.0f;  // :XCA0's sign of steps per degree does not matter: the counter is in the same steps
    EXPECT_LT(core::angleToSteps(core::raCounterSign(true) * 3600L, spd), 0);   // north: east lowers the counter
    EXPECT_GT(core::angleToSteps(core::raCounterSign(false) * 3600L, spd), 0);  // south: raises it
    // The Pos (counter times the same sign) rises while RA + runs, in both hemispheres
    for (bool north : {true, false})
        EXPECT_GT(core::raCounterSign(north) * core::angleToSteps(core::raCounterSign(north) * 5L, spd), 0);
}

TEST(AngleMove, LcdText)
{
    char b[16];
    core::angleText(b, sizeof b, 0, 5);
    EXPECT_STREQ(b, "5\"");
    core::angleText(b, sizeof b, 1, 120);
    EXPECT_STREQ(b, "2'");
    core::angleText(b, sizeof b, 0, 600);
    EXPECT_STREQ(b, "10'");
    core::angleText(b, sizeof b, 0, 36000);
    EXPECT_STREQ(b, "10\xC2\xB0");
    core::angleText(b, sizeof b, 2, 1);
    EXPECT_STREQ(b, "1\"");
    core::angleText(b, sizeof b, 4, 7200);
    EXPECT_STREQ(b, "2\xC2\xB0");
    core::angleText(b, sizeof b, 3, 100);
    EXPECT_STREQ(b, "0.1 mm");
    core::angleText(b, sizeof b, 3, 500);
    EXPECT_STREQ(b, "0.5 mm");
    core::angleText(b, sizeof b, 3, 2000);
    EXPECT_STREQ(b, "2 mm");
}

}  // namespace
