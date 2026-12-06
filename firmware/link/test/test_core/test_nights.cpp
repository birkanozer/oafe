#include <gtest/gtest.h>

#include <string>

#include "core/Nights.hpp"

using namespace bridge::nights;

namespace
{
uint32_t utc(const char *compact) { return utcOfCompact(compact); }

std::string night(uint32_t t, uint32_t seq = 0)
{
    Stamp s{};
    return stampOf(t, seq, s) ? std::string(s.night) + "|" + s.head : "<fail>";
}
}  // namespace

TEST(NightsTest, CompactTimes)
{
    EXPECT_EQ(utc("19700101T000000Z"), 0u);
    EXPECT_EQ(utc("20200101T000000Z"), kClockFrom);
    EXPECT_EQ(utc("20261205T213000Z"), 1796506200u);
    EXPECT_EQ(utc("20240229T120000Z"), 1709208000u);  // leap day
    for (const char *bad : {"", "20261205T213000", "2026120ST213000Z", "20261305T213000Z", "20261232T213000Z",
                            "20261205T243000Z", "20261205T216000Z", "20261205 213000Z", "20261205T2130000Z"})
        EXPECT_EQ(utc(bad), 0u) << bad;
    EXPECT_EQ(utcOfCompact(nullptr), 0u);
    char c[17];
    ASSERT_TRUE(compactOf(1796506200u, c, sizeof(c)));
    EXPECT_STREQ(c, "20261205T213000Z");
    EXPECT_FALSE(compactOf(kClockFrom - 1, c, sizeof(c)));  // no clock
    EXPECT_FALSE(compactOf(1796506200u, c, 16));
    char iso[21];
    ASSERT_TRUE(isoOf(1796506200u, iso, sizeof(iso)));
    EXPECT_STREQ(iso, "2026-12-05T21:30:00Z");
}

// Noon to noon UTC: the evening's date; 12:00:00 starts the next night.
TEST(NightsTest, NightIsNoonToNoonUtc)
{
    EXPECT_EQ(night(utc("20261206T031000Z")), "2026-12-05|031000");  // the brief's example
    EXPECT_EQ(night(utc("20261206T115959Z")), "2026-12-05|115959");
    EXPECT_EQ(night(utc("20261206T120000Z")), "2026-12-06|120000");
    EXPECT_EQ(night(utc("20261205T235959Z")), "2026-12-05|235959");
    EXPECT_EQ(night(utc("20261206T000000Z")), "2026-12-05|000000");  // midnight stays in the evening's folder
    EXPECT_EQ(night(utc("20270101T050000Z")), "2026-12-31|050000");  // year change
    EXPECT_EQ(night(utc("20270101T120000Z")), "2027-01-01|120000");
    EXPECT_EQ(night(utc("20240301T010000Z")), "2024-02-29|010000");  // leap day
}

TEST(NightsTest, NoClockIsNodateWithTheSeq)
{
    EXPECT_EQ(night(0, 1), "NODATE|S0001");
    EXPECT_EQ(night(kClockFrom - 1, 42), "NODATE|S0042");  // a clock before 2020 was never set
    EXPECT_EQ(night(0, 9999), "NODATE|S9999");
    EXPECT_EQ(night(0, 0), "<fail>");
    EXPECT_EQ(night(0, 10000), "<fail>");
    EXPECT_EQ(night(kClockFrom, 0), "2019-12-31|000000");  // a clock needs no seq
}

TEST(NightsTest, TargetTextIsFatSafe)
{
    char t[17];
    nameTarget("M42", t, sizeof(t));
    EXPECT_STREQ(t, "M42");
    nameTarget("NGC 7000/x:y", t, sizeof(t));
    EXPECT_STREQ(t, "NGC-7000-x-y");
    nameTarget("ABCDEFGHIJKLMNOPQRST", t, sizeof(t));
    EXPECT_STREQ(t, "ABCDEFGHIJKLMNOP");  // 16 at most
    nameTarget("", t, sizeof(t));
    EXPECT_STREQ(t, "");
    nameTarget(nullptr, t, sizeof(t));
    EXPECT_STREQ(t, "");
    nameTarget("a\"b\\c*d?e<f>g|h.", t, sizeof(t));
    EXPECT_STREQ(t, "a-b-c-d-e-f-g-h-");
}

TEST(NightsTest, RunNames)
{
    Stamp d{}, n{};
    ASSERT_TRUE(stampOf(utc("20261205T213000Z"), 0, d));
    ASSERT_TRUE(stampOf(0, 1, n));
    char out[kLeafMax];
    ASSERT_TRUE(runLeaf(d, false, "M42", 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_M42_20s_x2_n20");
    ASSERT_TRUE(runLeaf(d, false, "", 0.5, 1, 3, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_0.5s_x1_n3");  // no target: the part is left out
    ASSERT_TRUE(runLeaf(n, false, "M42", 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "S0001_M42_20s_x2_n20");  // the brief's NODATE example
    ASSERT_TRUE(runLeaf(d, true, "DARK", 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_20s_x2_n20");  // a dark run never names a target
    ASSERT_TRUE(runLeaf(d, false, "M 42", 0.01, 16, 999, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_M-42_0.01s_x16_n999");
    ASSERT_TRUE(runLeaf(d, false, "ABCDEFGHIJKLMNOP", 12.345, 16, 999, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_ABCDEFGHIJKLMNOP_12.345s_x16_n999");  // the longest one fits kLeafMax
    EXPECT_FALSE(runLeaf(d, false, "M42", 20, 2, 20, out, 10));
    EXPECT_FALSE(runLeaf(d, false, "M42", 0, 2, 20, out, sizeof(out)));

    char dir[kRunDirMax];
    ASSERT_TRUE(runDir("2026-12-05", Group::Sessions, "213000_M42_20s_x2_n20", dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/2026-12-05/SESSIONS/213000_M42_20s_x2_n20");
    ASSERT_TRUE(runDir("NODATE", Group::DarkRuns, "S0003_20s_x2_n20", dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/NODATE/DARKRUNS/S0003_20s_x2_n20");
    EXPECT_FALSE(runDir("2026-12-05", Group::Sessions, "x", dir, 20));

    char shot[48];
    ASSERT_TRUE(shotName(d, "MOON", "jpg", shot, sizeof(shot)));
    EXPECT_STREQ(shot, "213000_MOON.jpg");
    ASSERT_TRUE(shotName(d, "", "fits", shot, sizeof(shot)));
    EXPECT_STREQ(shot, "213000_SHOT.fits");  // no target: SHOT
    ASSERT_TRUE(shotName(n, nullptr, "jpg", shot, sizeof(shot)));
    EXPECT_STREQ(shot, "S0001_SHOT.jpg");
}

TEST(NightsTest, LeafReadBack)
{
    Leaf l{};
    ASSERT_TRUE(parseLeaf("213000_M42_20s_x2_n20", l));
    EXPECT_STREQ(l.head, "213000");
    EXPECT_STREQ(l.target, "M42");
    EXPECT_STREQ(l.exp, "20");
    EXPECT_DOUBLE_EQ(l.expS, 20);
    EXPECT_EQ(l.gain, 2);
    EXPECT_EQ(l.count, 20);
    ASSERT_TRUE(parseLeaf("S0007_0.5s_x16_n999", l));
    EXPECT_STREQ(l.head, "S0007");
    EXPECT_STREQ(l.target, "");
    EXPECT_DOUBLE_EQ(l.expS, 0.5);
    EXPECT_EQ(l.gain, 16);
    EXPECT_EQ(l.count, 999);
    ASSERT_TRUE(parseLeaf("213000_M-42_0.01s_x1_n3-2", l));  // a clash suffix from the migration
    EXPECT_EQ(l.count, 3);
    for (const char *bad : {"", "213000", "213000_M42_20s_x2", "213000_M42_20_x2_n20", "21300_M42_20s_x2_n20",
                            "213000_M42_20s_g2_n20", "213000_M42_20s_x2_n", "213000_M4.2_20s_x2_n20",
                            "S000_20s_x2_n20", "213000_a_b_20s_x2_n20", "213000_M42_05s_x2_n20",
                            "20261129-210304_M42_0.5s_x20", "213000_M42_20s_x2_n20-", "213000_M42_20s_x2_n20-x"})
        EXPECT_FALSE(parseLeaf(bad, l)) << bad;
    EXPECT_FALSE(parseLeaf(nullptr, l));
}

// Inside a night newest first: 02:30 is after 21:30 of the same night; S numbers by number; other names last.
TEST(NightsTest, OrderInsideANight)
{
    EXPECT_GT(orderKey("023000_M42_20s_x2_n20"), orderKey("213000_M42_20s_x2_n20"));
    EXPECT_GT(orderKey("115959_SHOT.jpg"), orderKey("000000_SHOT.jpg"));
    EXPECT_GT(orderKey("000000_SHOT.jpg"), orderKey("235959_SHOT.jpg"));
    EXPECT_GT(orderKey("120001_x.jpg"), orderKey("120000_x.jpg"));
    EXPECT_GT(orderKey("120000_x.jpg"), 0u);
    EXPECT_GT(orderKey("S0010_SHOT.jpg"), orderKey("S0009_M42_1s_x1_n1"));
    EXPECT_EQ(orderKey("shots.txt"), 0u);
    EXPECT_EQ(orderKey("246000_x"), 0u);
    EXPECT_EQ(orderKey("12345_x"), 0u);
    EXPECT_EQ(orderKey(nullptr), 0u);
}

TEST(NightsTest, NightsNewestFirstNodateOnTop)
{
    EXPECT_GT(nightKey("2026-12-05"), nightKey("2026-12-04"));
    EXPECT_GT(nightKey("2027-01-01"), nightKey("2026-12-31"));
    EXPECT_GT(nightKey("NODATE"), nightKey("2099-12-31"));
    for (const char *bad : {"", "2026-12-5", "2026-13-01", "2026-12-32", "2026_12_05", "nodate", "2026-12-05x"})
        EXPECT_EQ(nightKey(bad), 0u) << bad;
    EXPECT_TRUE(nightOk("2026-12-05", 10));
    EXPECT_TRUE(nightOk("NODATE", 6));
    EXPECT_FALSE(nightOk("2026-00-05", 10));
}

TEST(NightsTest, RunDateCrossesMidnight)
{
    char d[16];
    ASSERT_TRUE(runDate("2026-12-05", "213000", d, sizeof(d)));
    EXPECT_STREQ(d, "20261205-213000");
    ASSERT_TRUE(runDate("2026-12-05", "023000", d, sizeof(d)));
    EXPECT_STREQ(d, "20261206-023000");  // after midnight: the next day's date
    ASSERT_TRUE(runDate("2026-12-31", "050000", d, sizeof(d)));
    EXPECT_STREQ(d, "20270101-050000");
    EXPECT_FALSE(runDate("NODATE", "S0001", d, sizeof(d)));
    EXPECT_STREQ(d, "");
    EXPECT_FALSE(runDate("2026-12-05", "S0001", d, sizeof(d)));
}

TEST(NightsTest, RunDirParse)
{
    RunDir r{};
    ASSERT_TRUE(parseRunDir("OAFE/NIGHTS/2026-12-05/SESSIONS/213000_M42_20s_x2_n20", r));
    EXPECT_STREQ(r.night, "2026-12-05");
    EXPECT_EQ(r.group, Group::Sessions);
    EXPECT_STREQ(r.leaf, "213000_M42_20s_x2_n20");
    ASSERT_TRUE(parseRunDir("OAFE/NIGHTS/NODATE/DARKRUNS/S0001_1s_x1_n1", r));
    EXPECT_EQ(r.group, Group::DarkRuns);
    for (const char *bad : {"", "OAFE/NIGHTS/2026-12-05/SESSIONS", "OAFE/NIGHTS/2026-12-05/SESSIONS/",
                            "OAFE/NIGHTS/2026-12-05/SHOTS/x", "OAFE/NIGHTS/2026-13-05/SESSIONS/x",
                            "OAFE/NIGHTS/2026-12-05/SESSIONS/a/b", "OAFE/NIGHTS/2026-12-05/SESSIONS/..",
                            "OAFE/NIGHTS/2026-12-05/SESSIONS/a b", "OAFE/RAW/x", "oafe/nights/2026-12-05/SESSIONS/x",
                            "/OAFE/NIGHTS/2026-12-05/SESSIONS/x"})
        EXPECT_FALSE(parseRunDir(bad, r)) << bad;
    EXPECT_FALSE(parseRunDir(nullptr, r));
}

// A phone's "YYYYMMDDTHHMMSSZ" as every POST body takes it (sessions, captures, dark runs): the form and a set clock.
TEST(NightsTest, PhoneTime)
{
    EXPECT_EQ(phoneUtc("20261205T213000Z"), 1796506200u);
    EXPECT_EQ(phoneUtc("20200101T000000Z"), kClockFrom);
    EXPECT_EQ(phoneUtc("20191231T235959Z"), 0u);  // before 2020: a clock that was never set
    EXPECT_NE(phoneUtc("20991231T235959Z"), 0u);
    EXPECT_EQ(phoneUtc("21000101T000000Z"), 0u);  // after 2099: no phone clock says that
    EXPECT_EQ(phoneUtc("99991231T235959Z"), 0u);
    EXPECT_EQ(phoneUtc("21600101T000000Z"), 0u);  // its seconds wrap 32 bits into 2023: the year itself is checked
    EXPECT_EQ(phoneUtc("22000101T000000Z"), 0u);
    EXPECT_EQ(phoneUtc("20261305T213000Z"), 0u);
    EXPECT_EQ(phoneUtc(""), 0u);
    EXPECT_EQ(phoneUtc(nullptr), 0u);
}
