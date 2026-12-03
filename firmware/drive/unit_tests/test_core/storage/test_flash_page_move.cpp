#include <gtest/gtest.h>
#include <cstdint>
#include <cstring>
#include "core/storage/FlashPageMove.hpp"

using core::FlashPageMove;

namespace {

constexpr uint8_t kErased = 0xFF;
constexpr uint8_t kStamped = FlashPageMove::kSentinel;

struct Page
{
    uint8_t b[FlashPageMove::kBytesUsed];
    explicit Page(uint8_t fill) { std::memset(b, fill, sizeof b); }
};

Page oldWithSettings()
{
    Page p(0xFF);
    p.b[5] = 0xCF;
    return p;
}

TEST(FlashPageMove, SettingsInTheOldPageMoveIntoANeverWrittenNewPage)
{
    Page blank(0xFF), old = oldWithSettings();
    EXPECT_TRUE(FlashPageMove::shouldMove(blank.b, kErased, old.b));
    Page oldUi(0xFF);
    oldUi.b[74] = 0xA7;  // only the LCD block was ever saved
    EXPECT_TRUE(FlashPageMove::shouldMove(blank.b, kErased, oldUi.b));
    oldUi.b[74] = 0xA1;  // an old layout still loads
    EXPECT_TRUE(FlashPageMove::shouldMove(blank.b, kErased, oldUi.b));
}

TEST(FlashPageMove, LeftoverBytesInTheNewPageDoNotBlockTheMove)
{
    Page junk(0x5A), old = oldWithSettings();  // whatever an earlier firmware left in that page
    EXPECT_TRUE(FlashPageMove::shouldMove(junk.b, 0x12, old.b));
    junk.b[5] = 0xCE;  // even a byte that reads as a marker
    EXPECT_TRUE(FlashPageMove::shouldMove(junk.b, 0x12, old.b));
}

// A power cut during the move's flush: the page is erased, then programmed upwards; the sentinel (the last byte) is
// still erased, the first bytes (markers included) may already be there. The next boot moves again.
TEST(FlashPageMove, ACutMoveRunsAgain)
{
    Page half = oldWithSettings(), old = oldWithSettings();
    EXPECT_TRUE(FlashPageMove::shouldMove(half.b, kErased, old.b));
}

TEST(FlashPageMove, OnlyOnceAfterACompleteFlush)
{
    Page moved = oldWithSettings(), old = oldWithSettings();
    EXPECT_FALSE(FlashPageMove::shouldMove(moved.b, kStamped, old.b));
    Page saved(0xFF);  // a later settings save stamps it too, whatever it holds
    EXPECT_FALSE(FlashPageMove::shouldMove(saved.b, kStamped, old.b));
}

TEST(FlashPageMove, AFactoryResetIsNotUndone)
{
    Page cleared(0x00), old = oldWithSettings();
    EXPECT_FALSE(FlashPageMove::shouldMove(cleared.b, kStamped, old.b));
    EXPECT_FALSE(FlashPageMove::shouldMove(cleared.b, kErased, old.b));  // a reset whose flush was cut after the markers
}

TEST(FlashPageMove, NothingToTakeFromAnOldPageWithoutSettings)
{
    Page blank(0xFF), oldBlank(0xFF), oldJunk(0x00);
    EXPECT_FALSE(FlashPageMove::shouldMove(blank.b, kErased, oldBlank.b));
    EXPECT_FALSE(FlashPageMove::shouldMove(blank.b, kErased, oldJunk.b));
    oldJunk.b[74] = 0xA8;  // not a marker
    EXPECT_FALSE(FlashPageMove::shouldMove(blank.b, kErased, oldJunk.b));
    EXPECT_FALSE(FlashPageMove::shouldMove(blank.b, kErased, nullptr));  // the old page could not be read
}

TEST(FlashPageMove, SentinelIsTheLastByteOfThePage)
{
    EXPECT_EQ(FlashPageMove::kSentinelAt, 2047);  // F103RC page: 2 KB
    EXPECT_NE(FlashPageMove::kSentinel, 0xFF);
    EXPECT_NE(FlashPageMove::kSentinel, 0x00);
}

}  // namespace
