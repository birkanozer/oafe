#include <gtest/gtest.h>
#include <cstdint>
#include "core/storage/FlashCommit.hpp"

using core::FlashCommit;

namespace {

TEST(FlashCommit, NothingPendingNeverFlushes)
{
    FlashCommit c;
    EXPECT_FALSE(c.pending());
    EXPECT_FALSE(c.due(100000, true));
}

TEST(FlashCommit, WaitsForWritesToSettle)
{
    FlashCommit c;
    c.noteWrite(1000);
    EXPECT_TRUE(c.pending());
    EXPECT_FALSE(c.due(1000, true));
    EXPECT_FALSE(c.due(1000 + FlashCommit::kSettleMs - 1, true));
    EXPECT_TRUE(c.due(1000 + FlashCommit::kSettleMs, true));
}

TEST(FlashCommit, ALaterWriteRestartsTheWaitSoOneSaveIsOneErase)
{
    FlashCommit c;
    c.noteWrite(1000);
    c.noteWrite(1200);  // the next store call of the same settings save
    EXPECT_FALSE(c.due(1000 + FlashCommit::kSettleMs, true));
    EXPECT_TRUE(c.due(1200 + FlashCommit::kSettleMs, true));
}

TEST(FlashCommit, NeverWhileTheMountMovesOrTracks)
{
    FlashCommit c;
    c.noteWrite(0);
    for (uint32_t t = FlashCommit::kSettleMs; t < 3600000u; t += 60000u)
        EXPECT_FALSE(c.due(t, false));  // tracking all night: stays pending
    EXPECT_TRUE(c.pending());
    EXPECT_TRUE(c.due(3600000u, true));  // stopped: written
}

TEST(FlashCommit, FlushedClearsUntilTheNextWrite)
{
    FlashCommit c;
    c.noteWrite(0);
    ASSERT_TRUE(c.due(FlashCommit::kSettleMs, true));
    c.flushed();
    EXPECT_FALSE(c.pending());
    EXPECT_FALSE(c.due(10 * FlashCommit::kSettleMs, true));
    c.noteWrite(5000);
    EXPECT_TRUE(c.due(5000 + FlashCommit::kSettleMs, true));
}

TEST(FlashCommit, MillisWrapAround)
{
    FlashCommit c;
    c.noteWrite(0xFFFFFF00u);
    EXPECT_FALSE(c.due(0xFFFFFFF0u, true));  // 240 ms later
    EXPECT_TRUE(c.due(0x00000010u, true));   // 272 ms later, across the wrap
}

}  // namespace
