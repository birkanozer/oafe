#include <gtest/gtest.h>
#include "core/RaStepLimit.hpp"

using core::raStepMoveAllowed;

namespace {

// Ends at -1000 (East) and +800 (West), as Mount::raStepMoveAllowed passes them.
TEST(RaStepLimit, InsideTheEndsIsAllowed)
{
    EXPECT_TRUE(raStepMoveAllowed(0, 800, -1000, 800));
    EXPECT_TRUE(raStepMoveAllowed(0, -1000, -1000, 800));
    EXPECT_TRUE(raStepMoveAllowed(200, -300, 800, -1000));  // ends in either order
    EXPECT_TRUE(raStepMoveAllowed(0, 0, -1000, 800));
}

TEST(RaStepLimit, PastAnEndIsRefused)
{
    EXPECT_FALSE(raStepMoveAllowed(0, 801, -1000, 800));
    EXPECT_FALSE(raStepMoveAllowed(500, 400, -1000, 800));
    EXPECT_FALSE(raStepMoveAllowed(0, -1001, -1000, 800));
    EXPECT_FALSE(raStepMoveAllowed(0, 2147483647L, -1000, 800));  // no overflow into the range
}

TEST(RaStepLimit, BackInsideFromBeyondIsAllowed)
{
    EXPECT_TRUE(raStepMoveAllowed(1200, -100, -1000, 800));   // still past West, but closer
    EXPECT_TRUE(raStepMoveAllowed(1200, -2000, -1000, 800));  // back inside
    EXPECT_FALSE(raStepMoveAllowed(1200, 10, -1000, 800));    // further out
    EXPECT_TRUE(raStepMoveAllowed(-1500, 100, -1000, 800));
    EXPECT_FALSE(raStepMoveAllowed(-1500, -1, -1000, 800));
}

}  // namespace

namespace {

// Mount's side as a fake: a manual slew moves the axis until endManual() stops it.
struct FakeAxis
{
    bool manual = true;
    long pos = 700;        // moving West under the manual slew
    long stoppedAt = 790;  // where the ramp ends
    int order = 0, endedAt = -1, baseAt = -1;
    void endManual()
    {
        endedAt = order++;
        if (manual)
            pos = stoppedAt;
        manual = false;
    }
    long base()
    {
        baseAt = order++;
        return pos;
    }
    void ends(long &east, long &west)
    {
        east = -1000;
        west = 800;
    }
};

TEST(RaStepLimit, NoMoveIsAllowedInsideOnly)  // how the load check asks whether its way back would be refused
{
    EXPECT_TRUE(core::raStepMoveAllowed(800, 0, -1000, 800));
    EXPECT_FALSE(core::raStepMoveAllowed(801, 0, -1000, 800));
    EXPECT_FALSE(core::raStepMoveAllowed(-1001, 0, -1000, 800));
}

TEST(RaStepLimit, ARefusedMoveStillEndsTheManualSlewAndUsesTheStoppedPosition)
{
    FakeAxis a;
    EXPECT_FALSE(core::raStepMoveAllowedNow(a, 50));  // 700 + 50 would fit, but the axis stopped at 790
    EXPECT_FALSE(a.manual);                            // ended, refused or not
    EXPECT_LT(a.endedAt, a.baseAt);                    // the base read after the stop
    FakeAxis b;
    EXPECT_TRUE(core::raStepMoveAllowedNow(b, 10));
    EXPECT_FALSE(b.manual);
}

}  // namespace
