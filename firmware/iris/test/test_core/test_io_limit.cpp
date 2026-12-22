#include <gtest/gtest.h>

#include "core/IoLimit.hpp"

using iris::IoLimit;

TEST(IoLimitTest, AFloodThatNeverPausesEndsTheCall)
{
    for (const uint32_t start : {1000u, 0xFFFFFFF0u})  // and across the clock's wrap
        for (const uint32_t total : {0u, 3000u})
        {
            const IoLimit l{start + total, 1000, 50};
            uint32_t now = start, records = 0;
            while (l.open(now))  // mbedTLS's loop: every record is there at once and is dropped
                now += ++records % 2;
            EXPECT_EQ(now - start, total + 51);
        }
}

TEST(IoLimitTest, WhatIsThereIsTakenWithoutTimeToWait)
{
    const IoLimit l{5000, 1000, 50};
    EXPECT_TRUE(l.open(5000));
    EXPECT_TRUE(l.open(5050));
    EXPECT_EQ(l.waitMs(5000, 5000), 0u);
}

TEST(IoLimitTest, AWaitEndsAtTheStallOrTheDeadline)
{
    const IoLimit l{5000, 1000, 50};
    EXPECT_EQ(l.waitMs(2000, 2000), 1000u);
    EXPECT_EQ(l.waitMs(2600, 2000), 400u);
    EXPECT_EQ(l.waitMs(3000, 2000), 0u);
    EXPECT_EQ(l.waitMs(4700, 4500), 300u);
    EXPECT_EQ((IoLimit{0x7FFFFFFFu, 0x7FFFFFFFu, 50}.waitMs(0, 0)), 0x7FFFFFFFu);
}
