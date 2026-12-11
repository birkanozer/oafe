#include <gtest/gtest.h>

#include "core/BayerWalk.hpp"
#include "core/Fits.hpp"

using bridge::kFitsBlock;
using bridge::bayerwalk::Counts;
using bridge::bayerwalk::Level;
using bridge::bayerwalk::Outcome;
using bridge::bayerwalk::outcome;
using bridge::bayerwalk::walkName;

TEST(BayerWalkTest, WalksOnlyTheLayoutScansNames)
{
    EXPECT_TRUE(walkName(Level::Night, "2026-12-05", true));
    EXPECT_TRUE(walkName(Level::Night, "NODATE", true));
    EXPECT_FALSE(walkName(Level::Night, "2026-12-05", false));  // a file of that name
    EXPECT_FALSE(walkName(Level::Night, "Holiday", true));      // a stranger on a "Use anyway" card
    EXPECT_FALSE(walkName(Level::Night, "2026-13-05", true));

    EXPECT_TRUE(walkName(Level::Run, "M42_20s_x2_n20_20261205213000", true));
    EXPECT_TRUE(walkName(Level::Run, "213000_M42_20s_x2_n20", true));  // old form
    EXPECT_TRUE(walkName(Level::Run, "DARK_10s_x4_n10_S0007", true));
    EXPECT_FALSE(walkName(Level::Run, "M42_20s_x2_n20_20261205213000", false));
    EXPECT_FALSE(walkName(Level::Run, "my photos", true));

    EXPECT_TRUE(walkName(Level::File, "M42_20s_x2_n20_20261205213000_001.fits", false));
    EXPECT_TRUE(walkName(Level::File, "0001.FITS", false));  // FAT finds either case
    EXPECT_TRUE(walkName(Level::File, "10s_x4_b2ispB_notemp.fits", false));
    EXPECT_FALSE(walkName(Level::File, "a.fits", true));  // a folder
    EXPECT_FALSE(walkName(Level::File, "stack.fits.part", false));
    EXPECT_FALSE(walkName(Level::File, "session.txt", false));
    EXPECT_FALSE(walkName(Level::File, ".fits", false));
    EXPECT_FALSE(walkName(Level::File, "._x.fits", false));  // a macOS resource file
}

TEST(BayerWalkTest, OneFilesOutcome)
{
    const long big = static_cast<long>(kFitsBlock) * 3;
    EXPECT_EQ(outcome(100, false, 0, -1, false, true), Outcome::NotOurs);  // shorter than a block: skipped
    EXPECT_EQ(outcome(static_cast<long>(kFitsBlock) - 1, false, 0, -1, false, true), Outcome::NotOurs);
    EXPECT_EQ(outcome(-1, true, 0, -1, false, false), Outcome::NotOurs);  // gone since the listing
    EXPECT_EQ(outcome(-1, false, 0, -1, false, false), Outcome::Failed);  // could not be opened
    EXPECT_EQ(outcome(big, false, 100, -1, false, true), Outcome::Failed);  // short read of a big file
    EXPECT_EQ(outcome(big, false, kFitsBlock, -1, false, true), Outcome::Kept);
    EXPECT_EQ(outcome(big, false, kFitsBlock, 64, true, true), Outcome::Rewritten);
    EXPECT_EQ(outcome(big, false, kFitsBlock, 64, false, true), Outcome::Failed);
    EXPECT_EQ(outcome(big, false, kFitsBlock, 64, true, false), Outcome::Failed);  // fclose failed: failed only

    Counts c;
    for (Outcome o : {Outcome::NotOurs, Outcome::Kept, Outcome::Rewritten, Outcome::Failed, Outcome::Rewritten})
        c.add(o);
    EXPECT_EQ(c.checked, 3u);
    EXPECT_EQ(c.rewritten, 2u);
    EXPECT_EQ(c.failed, 1u);
}
