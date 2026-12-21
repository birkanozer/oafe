#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/TempLog.hpp"

using namespace bridge;
using namespace bridge::templog;

namespace
{
Sample smp(uint32_t utc, uint32_t up, int16_t chip, int16_t cam) { return Sample{utc, up, chip, cam}; }
}  // namespace

TEST(TempLogTest, TenthsRoundsHalfAwayAndRejectsNaN)
{
    EXPECT_EQ(tenths(45.24f), 452);
    EXPECT_EQ(tenths(-0.55f), -6);
    EXPECT_EQ(tenths(0.04f), 0);
    EXPECT_EQ(tenths(NAN), kNone);
    EXPECT_EQ(tenths(INFINITY), kNone);
    EXPECT_EQ(tenths(1e9f), 3000);
}

TEST(TempLogTest, RingKeepsTheNewestOldestFirst)
{
    Sample store[4];
    Ring r(store, 4);
    Sample out[4];
    EXPECT_EQ(r.copyTo(out), 0u);
    for (uint32_t i = 1; i <= 3; ++i)
        r.push(smp(0, i, 0, kNone));
    ASSERT_EQ(r.copyTo(out), 3u);
    EXPECT_EQ(out[0].up, 1u);
    EXPECT_EQ(out[2].up, 3u);
    for (uint32_t i = 4; i <= 9; ++i)  // wraps twice
        r.push(smp(0, i, 0, kNone));
    ASSERT_EQ(r.size(), 4u);
    ASSERT_EQ(r.copyTo(out), 4u);
    for (uint32_t i = 0; i < 4; ++i)
        EXPECT_EQ(out[i].up, 6 + i);
}

TEST(TempLogTest, CsvNameFollowsTheUtcDate)
{
    char n[40];
    ASSERT_TRUE(csvName(1797840430, n, sizeof(n)));  // 2026-12-21T08:07:10Z
    EXPECT_STREQ(n, "TEMP_20261221.csv");
    ASSERT_TRUE(csvName(0, n, sizeof(n)));
    EXPECT_STREQ(n, "TEMP_NODATE.csv");
    ASSERT_TRUE(csvName(1000, n, sizeof(n)));  // before kClockFrom: no clock
    EXPECT_STREQ(n, "TEMP_NODATE.csv");
    EXPECT_FALSE(csvName(1797840430, n, 10));
}

TEST(TempLogTest, CsvLineWithAndWithoutClockAndCamera)
{
    char l[64];
    ASSERT_GT(csvLine(smp(1797840430, 1234, 452, 234), l, sizeof(l)), 0u);
    EXPECT_STREQ(l, "2026-12-21T08:07:10Z,1234,45.2,23.4\n");
    ASSERT_GT(csvLine(smp(1797840430, 5, -5, kNone), l, sizeof(l)), 0u);
    EXPECT_STREQ(l, "2026-12-21T08:07:10Z,5,-0.5,\n");
    ASSERT_GT(csvLine(smp(0, 10, 300, -123), l, sizeof(l)), 0u);
    EXPECT_STREQ(l, ",10,30.0,-12.3\n");
    EXPECT_EQ(csvLine(smp(0, 10, 300, -123), l, 8), 0u);
}

// What the handler does: head, chip series in slices of `cap`, the glue, cam series, the tail.
static std::string render(const std::vector<Sample> &s, size_t cap, uint32_t now, uint32_t up)
{
    std::string body;
    char b[1024];
    size_t n = jsonHead(b, sizeof(b), now, up);
    body.append(b, n);
    for (const bool cam : {false, true})
    {
        for (size_t from = 0; from < s.size();)
        {
            size_t next = 0;
            n           = jsonSeries(s.data(), s.size(), from, cam, b, cap, next);
            EXPECT_GT(next, from) << "no progress";
            if (next == from)
                break;
            body.append(b, n);
            from = next;
        }
        body += cam ? kJsonTail : kJsonMid;
    }
    return body;
}

TEST(TempLogTest, JsonHasNullForNoCameraAndIsTheSameInAnySlice)
{
    const std::vector<Sample> s = {smp(0, 1, 452, kNone), smp(0, 2, -5, 230), smp(0, 3, 1000, 231)};
    const std::string want =
        "{\"step\":60,\"now\":1797840430,\"up\":77,\"chip\":[45.2,-0.5,100.0],\"cam\":[null,23.0,23.1]}";
    EXPECT_EQ(render(s, 64, 1797840430, 77), want);
    EXPECT_EQ(render(s, 6, 1797840430, 77), want);  // a slice that holds one element at a time
    EXPECT_EQ(render({}, 64, 0, 3), "{\"step\":60,\"now\":0,\"up\":3,\"chip\":[],\"cam\":[]}");
}

TEST(TempLogTest, FullRingIsAboutTwentyFiveKB)
{
    std::vector<Sample> s(kRingCap, smp(0, 1, -123, 345));
    const std::string b = render(s, 512, 0, 1);
    EXPECT_LT(b.size(), 26000u);
    EXPECT_EQ(std::count(b.begin(), b.end(), ','), static_cast<long>(2 * (kRingCap - 1) + 4));
}

TEST(TempLogTest, MinuteMeansGroupBackFromTheNewest)
{
    std::vector<Sample> s;
    for (int i = 0; i < 14; ++i)  // 14 = a short oldest group of 2, then two of 6
        s.push_back(smp(1000 + i * 10, 5 + i * 10, static_cast<int16_t>(100 + i), i < 8 ? kNone : static_cast<int16_t>(-10 * i)));
    std::vector<Sample> m(3);
    ASSERT_EQ(minuteMeans(s.data(), s.size(), m.data()), 3u);
    EXPECT_EQ(m[0].chip, 101);  // (100 + 101) / 2 = 100.5, half away
    EXPECT_EQ(m[0].cam, kNone);
    EXPECT_EQ(m[0].utc, 1010u);
    EXPECT_EQ(m[1].chip, 105);  // i = 2..7: 102..107 -> 104.5
    EXPECT_EQ(m[1].cam, kNone);
    EXPECT_EQ(m[2].utc, 1130u);
    EXPECT_EQ(m[2].up, 135u);
    EXPECT_EQ(m[2].chip, 111);  // i = 8..13: 108..113 -> 110.5
    EXPECT_EQ(m[2].cam, -105);  // -80..-130
}

TEST(TempLogTest, MinuteMeansInPlaceAndSizes)
{
    std::vector<Sample> s(kRingCap, smp(0, 1, 300, kNone));
    EXPECT_EQ(minuteMeans(s.data(), s.size(), s.data()), 360u);  // a full ring: 360 points
    EXPECT_EQ(s[359].chip, 300);
    EXPECT_EQ(s[359].cam, kNone);
    Sample one[1] = {smp(0, 1, -5, 7)};
    EXPECT_EQ(minuteMeans(one, 1, one), 1u);
    EXPECT_EQ(one[0].chip, -5);
    EXPECT_EQ(minuteMeans(one, 0, one), 0u);
}
