#include <gtest/gtest.h>
#include "core/AzAltLimit.hpp"

using core::azAltMoveAllowed;

namespace {

// AZ and ALT count microsteps from home (0); the two axes have their own steps per degree, as Mount passes them.
constexpr float kAzPerDeg  = 25600.0f;
constexpr float kAltPerDeg = 12800.0f;

TEST(AzAltLimit, InsideTheWindowIsAllowed)
{
    EXPECT_TRUE(azAltMoveAllowed(0, static_cast<long>(4.9f * kAzPerDeg), 5, kAzPerDeg));
    EXPECT_TRUE(azAltMoveAllowed(0, -static_cast<long>(4.9f * kAzPerDeg), 5, kAzPerDeg));
    EXPECT_TRUE(azAltMoveAllowed(0, static_cast<long>(5 * kAzPerDeg), 5, kAzPerDeg));  // exactly the limit
    EXPECT_TRUE(azAltMoveAllowed(0, 0, 5, kAzPerDeg));
}

TEST(AzAltLimit, ATargetPastTheLimitIsRefusedWhole)
{
    EXPECT_FALSE(azAltMoveAllowed(0, static_cast<long>(5.1f * kAzPerDeg), 5, kAzPerDeg));
    EXPECT_FALSE(azAltMoveAllowed(0, -static_cast<long>(5.1f * kAzPerDeg), 5, kAzPerDeg));
    EXPECT_FALSE(azAltMoveAllowed(static_cast<long>(3 * kAzPerDeg), static_cast<long>(2.5f * kAzPerDeg), 5, kAzPerDeg));  // from inside, ends outside
    EXPECT_FALSE(azAltMoveAllowed(0, 2147483647L, 5, kAzPerDeg));  // no overflow into the window
}

TEST(AzAltLimit, ComingBackTowardHomeFromOutsideIsAllowed)
{
    const long out = static_cast<long>(6 * kAzPerDeg);  // the user lowered the limit to 5
    EXPECT_TRUE(azAltMoveAllowed(out, -static_cast<long>(0.5f * kAzPerDeg), 5, kAzPerDeg));  // still outside, closer
    EXPECT_TRUE(azAltMoveAllowed(out, -static_cast<long>(7 * kAzPerDeg), 5, kAzPerDeg));     // back inside
    EXPECT_FALSE(azAltMoveAllowed(out, 100, 5, kAzPerDeg));                                  // further out
    EXPECT_TRUE(azAltMoveAllowed(-out, static_cast<long>(0.5f * kAzPerDeg), 5, kAzPerDeg));
    EXPECT_FALSE(azAltMoveAllowed(-out, -1, 5, kAzPerDeg));
}

TEST(AzAltLimit, EachAxisUsesItsOwnStepsPerDegreeAndLimit)
{
    EXPECT_TRUE(azAltMoveAllowed(0, static_cast<long>(3 * kAltPerDeg), 3, kAltPerDeg));
    EXPECT_FALSE(azAltMoveAllowed(0, static_cast<long>(3.2f * kAltPerDeg), 3, kAltPerDeg));
    EXPECT_TRUE(azAltMoveAllowed(0, static_cast<long>(3.2f * kAltPerDeg), 5, kAltPerDeg));  // another limit
    EXPECT_FALSE(azAltMoveAllowed(0, static_cast<long>(3.2f * kAzPerDeg), 3, kAzPerDeg));
}

TEST(AzAltLimit, AnArcminuteMoveIsCheckedByItsTarget)  // :MAZ / :MAL: steps = arcmin * steps per arcmin
{
    const float perArcmin = kAzPerDeg / 60.0f;
    EXPECT_TRUE(azAltMoveAllowed(0, static_cast<long>(290.0f * perArcmin), 5, kAzPerDeg));
    EXPECT_FALSE(azAltMoveAllowed(0, static_cast<long>(310.0f * perArcmin), 5, kAzPerDeg));
    EXPECT_FALSE(azAltMoveAllowed(static_cast<long>(250.0f * perArcmin), static_cast<long>(60.0f * perArcmin), 5, kAzPerDeg));
}

}  // namespace
