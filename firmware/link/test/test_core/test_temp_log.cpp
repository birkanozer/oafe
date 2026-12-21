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
static std::string render(const std::vector<Slot> &s, size_t cap, uint32_t now)
{
    std::string body;
    char b[1024];
    size_t n = jsonHead(b, sizeof(b), now);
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

static Slot slot(int16_t chip, int16_t cam) { return Slot{chip, cam, {0, 0}, {0, 0}}; }

TEST(TempLogTest, JsonHasNullForNoReadingAndIsTheSameInAnySlice)
{
    const std::vector<Slot> s = {slot(452, kNone), slot(kNone, 230), slot(1000, -5)};
    const std::string want    = "{\"step\":60,\"now\":1797840480,\"chip\":[45.2,null,100.0],\"cam\":[null,23.0,-0.5]}";
    EXPECT_EQ(render(s, 64, 1797840480), want);
    EXPECT_EQ(render(s, 6, 1797840480), want);  // a slice that holds one element at a time
    EXPECT_EQ(render({}, 64, 0), "{\"step\":60,\"now\":0,\"chip\":[],\"cam\":[]}");
}

TEST(TempLogTest, FullReplyIsAboutFiveKB)
{
    std::vector<Slot> s(kSlots, slot(-123, 345));
    const std::string b = render(s, 512, 1797840480);
    EXPECT_LT(b.size(), 5000u);
    EXPECT_EQ(std::count(b.begin(), b.end(), ','), static_cast<long>(2 * (kSlots - 1) + 3));
}

TEST(TempLogTest, SlotMeansPlaceByTimeWithGapsAndNulls)
{
    const uint32_t now = 1797840480;  // a minute end
    const uint32_t t0  = now - kSlots * kSlotS;
    std::vector<Slot> o(kSlots);
    const std::vector<Sample> s = {
        smp(0, 1, 999, 999),                    // no clock: left out
        smp(t0 - 1, 2, 999, 999),               // before the window
        smp(t0, 3, 100, kNone),                 // slot 0
        smp(t0 + 59, 4, 101, kNone),            // slot 0: mean 100.5 -> 101
        smp(now - 61, 5, -5, 230),              // slot 358
        smp(now - 60, 6, -6, kNone),            // slot 359: -6; cam none
        smp(now - 1, 7, -7, 232),               // slot 359: chip -6.5 -> -7, cam 232
        smp(now, 8, 999, 999),                  // after the window
    };
    slotMeans(s.data(), s.size(), now, o.data());
    EXPECT_EQ(o[0].chip, 101);
    EXPECT_EQ(o[0].cam, kNone);
    EXPECT_EQ(o[1].chip, kNone);  // a gap (power off)
    EXPECT_EQ(o[357].chip, kNone);
    EXPECT_EQ(o[358].chip, -5);
    EXPECT_EQ(o[358].cam, 230);
    EXPECT_EQ(o[359].chip, -7);
    EXPECT_EQ(o[359].cam, 232);
    slotMeans(nullptr, 0, now, o.data());  // empty: all null
    EXPECT_EQ(o[359].chip, kNone);
    EXPECT_EQ(o[0].cam, kNone);
}

TEST(TempLogTest, StampClockFillsUnclockedSamples)
{
    Sample store[8];
    Ring r(store, 8);
    r.push(smp(0, 100, 1, kNone));
    r.push(smp(0, 110, 1, kNone));
    EXPECT_EQ(r.oldestUtc(), 0u);
    r.stampClock(1797840000, 130);
    Sample out[8];
    ASSERT_EQ(r.copyTo(out), 2u);
    EXPECT_EQ(out[0].utc, 1797840000u - 30);
    EXPECT_EQ(out[1].utc, 1797840000u - 20);
    r.push(smp(5000, 140, 1, kNone));
    r.stampClock(1797840100, 150);  // clocked ones stay
    r.copyTo(out);
    EXPECT_EQ(out[0].utc, 1797840000u - 30);
    EXPECT_EQ(out[2].utc, 5000u);
}

TEST(TempLogTest, PrependPutsOlderBeforeAndDropsTheOldestOnOverflow)
{
    Sample store[5];
    Ring r(store, 5);
    for (uint32_t i = 10; i < 12; ++i)
        r.push(smp(i, i, 0, kNone));
    r.push(smp(12, 12, 0, kNone));  // wrap state: head not at 0 after more pushes
    const Sample older[4] = {smp(1, 1, 0, kNone), smp(2, 2, 0, kNone), smp(3, 3, 0, kNone), smp(4, 4, 0, kNone)};
    r.prepend(older, 4);  // 2 free: the newest two of them fit
    Sample out[5];
    ASSERT_EQ(r.copyTo(out), 5u);
    const uint32_t want[5] = {3, 4, 10, 11, 12};
    for (int i = 0; i < 5; ++i)
        EXPECT_EQ(out[i].utc, want[i]);
    r.push(smp(13, 13, 0, kNone));  // now full: the oldest (3) goes as usual
    r.prepend(older, 4);            // no room: nothing
    ASSERT_EQ(r.copyTo(out), 5u);
    EXPECT_EQ(out[0].utc, 4u);
}

TEST(TempLogTest, ParseCsvRowReadsOurLinesAndRefusesTheRest)
{
    Sample s;
    ASSERT_TRUE(parseCsvRow("2026-12-21T08:07:10Z,1234,45.2,23.4\n", 36, s));
    EXPECT_EQ(s.utc, 1797840430u);
    EXPECT_EQ(s.up, 1234u);
    EXPECT_EQ(s.chip, 452);
    EXPECT_EQ(s.cam, 234);
    const char *noCam = "2026-12-21T08:07:10Z,5,-0.5,";
    ASSERT_TRUE(parseCsvRow(noCam, strlen(noCam), s));
    EXPECT_EQ(s.chip, -5);
    EXPECT_EQ(s.cam, kNone);
    for (const char *bad : {"utc,uptime_s,chip_c,camera_c", ",10,30.0,-12.3", "2026-12-21T08:07:10Z,12,4", "2026-12-21T08:07:1",
                            "2026-12-21T08:07:10Z,x,4.0,", "2026-12-21T08:07:10Z,12,4,5", "", "2026-12-21 08:07:10Z,1,4.0,"})
        EXPECT_FALSE(parseCsvRow(bad, strlen(bad), s)) << bad;
}

TEST(TempLogTest, CsvRowsKeepTheWindowSkipTornLinesAndTheCutFirstLine)
{
    const std::string f = "cut off,1,2.0,\n"                       // the tail started mid-line
                          "2026-12-21T08:00:00Z,1,40.0,\n"          // before `from`
                          "2026-12-21T08:10:00Z,2,41.0,10.0\n"
                          "garbage line\n"
                          "2026-12-21T08:10:10Z,3,42.0,\n"
                          "2026-12-21T08:30:00Z,4,43.0,\n"          // at `before`: out
                          "2026-12-21T08:20:00Z,5,4";                // torn, no newline
    Sample out[8];
    const uint32_t t0 = 1797840000;  // 08:00:00
    const size_t n    = csvRows(f.data(), f.size(), true, t0 + 300, t0 + 1800, out, 0, 8);
    ASSERT_EQ(n, 2u);
    EXPECT_EQ(out[0].chip, 410);
    EXPECT_EQ(out[0].cam, 100);
    EXPECT_EQ(out[1].chip, 420);
    EXPECT_EQ(csvRows(f.data(), f.size(), true, 0, 0xFFFFFFFFu, out, 0, 1), 1u);  // capacity: the newest row stays
    EXPECT_EQ(out[0].chip, 430);  // the 08:30 row; the torn 08:20 one is not a row
    EXPECT_EQ(csvRows(f.data(), 0, false, 0, 0xFFFFFFFFu, out, 0, 8), 0u);
}
