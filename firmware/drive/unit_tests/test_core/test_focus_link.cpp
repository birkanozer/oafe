#include <gtest/gtest.h>
#include <string>
#include "core/FocusLink.hpp"

using core::FocusLink;

namespace {

std::string take(FocusLink &f, uint32_t nowMs = 0)
{
    char out[12];
    f.take(out, sizeof out, nowMs);
    return out;
}

}  // namespace

TEST(FocusLinkTest, StaleUntilReported)
{
    FocusLink f;
    EXPECT_FALSE(f.fresh(1000));
    EXPECT_FALSE(f.moving(1000));
    f.report(4096, true, 1000);
    EXPECT_TRUE(f.fresh(1000));
    EXPECT_TRUE(f.moving(5999));
    EXPECT_EQ(4096, f.position());
    EXPECT_FALSE(f.fresh(6000));  // 5 s without a poll: no bridge focus
    EXPECT_FALSE(f.moving(6000));
}

TEST(FocusLinkTest, MovesAddUpAndTakeClears)
{
    FocusLink f;
    f.report(0, false, 0);
    EXPECT_EQ("0", take(f));
    f.pushMove(100, 10);
    f.pushMove(-30, 20);
    EXPECT_EQ("70", take(f, 20));
    EXPECT_EQ("0", take(f, 20));
}

TEST(FocusLinkTest, HandedOutMoveCountsAsMovingUntilNextReport)
{
    FocusLink f;
    f.report(0, false, 0);
    f.pushMove(8, 0);
    EXPECT_FALSE(f.moving(10));
    EXPECT_EQ("8", take(f, 10));
    EXPECT_TRUE(f.moving(10));  // the bridge starts it now; its next report is 250 ms away
    f.report(8, false, 260);
    EXPECT_FALSE(f.moving(260));
    EXPECT_EQ("0", take(f, 260));
    EXPECT_FALSE(f.moving(270));
}

TEST(FocusLinkTest, StopIsRepeatedUntilTheBridgeIsAtRestAfterTwoReplies)
{
    FocusLink f;
    f.report(100, true, 0);
    f.pushMove(500, 0);
    f.pushStop(0);  // drops the move queued before it
    EXPECT_EQ("S0", take(f, 0));
    f.report(120, false, 250);  // at rest after one S: maybe it was at rest anyway and the reply got lost
    EXPECT_EQ("S0", take(f, 250));
    f.report(120, false, 500);  // at rest after two: delivered
    EXPECT_EQ("0", take(f, 500));
}

TEST(FocusLinkTest, ALostStopReplyIsSentAgain)
{
    FocusLink f;
    f.report(100, true, 0);
    f.pushStop(0);
    EXPECT_EQ("S0", take(f, 0));  // lost: the bridge keeps moving
    f.report(150, true, 250);
    EXPECT_EQ("S0", take(f, 250));
    f.report(200, true, 500);  // two replies out, still moving: keep it
    EXPECT_EQ("S0", take(f, 500));
    f.report(210, false, 750);
    EXPECT_EQ("0", take(f, 750));
}

TEST(FocusLinkTest, ZeroAndMovesAfterAStopWaitForIt)
{
    FocusLink f;
    f.report(0, true, 0);
    f.pushStop(0);
    f.pushZero(0);
    f.pushMove(-40, 0);
    EXPECT_EQ("S0", take(f, 0));
    f.report(0, false, 250);
    EXPECT_EQ("S0", take(f, 250));
    f.report(0, false, 500);
    EXPECT_EQ("Z-40", take(f, 500));
    EXPECT_EQ("0", take(f, 500));
}

TEST(FocusLinkTest, AStopExpiresTwoSecondsAfterThePress)
{
    FocusLink f;
    f.report(0, true, 0);
    f.pushStop(0);
    f.pushMove(30, 100);
    uint32_t t = 0;
    for (; t < FocusLink::kStopMs; t += 250)
    {
        EXPECT_EQ("S0", take(f, t)) << t;
        f.report(0, true, t + 250);  // never at rest
    }
    EXPECT_EQ("0", take(f, t));  // expired, and the move that waited for it is gone too
}

TEST(FocusLinkTest, StaleDropsEveryOrderStopIncluded)
{
    FocusLink f;
    f.pushMove(100, 0);  // never reported
    f.pushZero(0);
    f.pushStop(0);
    f.report(0, false, 10);
    EXPECT_EQ("0", take(f, 10));
    f.pushMove(10, 7000);  // stale again
    f.pushStop(7000);
    f.report(0, false, 7010);
    EXPECT_EQ("0", take(f, 7010));
}

TEST(FocusLinkTest, OrdersQueuedBeforeAStaleGapAreDropped)
{
    FocusLink f;
    f.report(0, true, 0);
    f.pushStop(100);
    f.pushZero(100);
    f.report(0, false, 6000);  // the next poll after a 6 s gap
    EXPECT_EQ("0", take(f, 6000));
}

TEST(FocusLinkTest, ClampsAndSmallBufferKeepsOrders)
{
    FocusLink f;
    f.report(0, false, 0);
    f.pushMove(FocusLink::kMaxMove, 0);
    f.pushMove(FocusLink::kMaxMove, 0);
    EXPECT_EQ(std::to_string(FocusLink::kMaxMove), take(f));
    f.pushZero(0);
    f.pushMove(-2000000000, 0);
    f.pushMove(-2000000000, 0);
    char small[4] = "xx";
    f.take(small, sizeof small, 0);
    EXPECT_STREQ("", small);
    EXPECT_EQ("Z-99999999", take(f));  // 10 characters, the longest move reply
}

// v0.20: the Link's focus half steps per mm (times 10, :XNP) for the LCD's Focus sizes in mm; 819.2 until told.
TEST(FocusLinkTest, StepsPerMmDefaultsUntilTheLinkTellsIt)
{
    FocusLink f;
    EXPECT_EQ(8192, f.perMmX10());
    f.setPerMm(10240);
    EXPECT_EQ(10240, f.perMmX10());
    f.setPerMm(0);  // never zero or negative: kept
    f.setPerMm(-5);
    EXPECT_EQ(10240, f.perMmX10());
}
