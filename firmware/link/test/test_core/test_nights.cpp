#include <gtest/gtest.h>

#include <cstring>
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
    EXPECT_EQ(night(utc("20261206T031000Z")), "2026-12-05|20261206031000");  // the brief's example
    EXPECT_EQ(night(utc("20261206T115959Z")), "2026-12-05|20261206115959");
    EXPECT_EQ(night(utc("20261206T120000Z")), "2026-12-06|20261206120000");
    EXPECT_EQ(night(utc("20261205T235959Z")), "2026-12-05|20261205235959");
    EXPECT_EQ(night(utc("20261206T000000Z")), "2026-12-05|20261206000000");  // midnight stays in the evening's folder
    EXPECT_EQ(night(utc("20270101T050000Z")), "2026-12-31|20270101050000");  // year change
    EXPECT_EQ(night(utc("20270101T120000Z")), "2027-01-01|20270101120000");
    EXPECT_EQ(night(utc("20240301T010000Z")), "2024-02-29|20240301010000");  // leap day
}

TEST(NightsTest, NoClockIsNodateWithTheSeq)
{
    EXPECT_EQ(night(0, 1), "NODATE|S0001");
    EXPECT_EQ(night(kClockFrom - 1, 42), "NODATE|S0042");  // a clock before 2020 was never set
    EXPECT_EQ(night(0, 9999), "NODATE|S9999");
    EXPECT_EQ(night(0, 0), "<fail>");
    EXPECT_EQ(night(0, 10000), "<fail>");
    EXPECT_EQ(night(kClockFrom, 0), "2019-12-31|20200101000000");  // a clock needs no seq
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
    ASSERT_TRUE(runLeaf(d, false, "M42", false, 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "M42_20s_x2_n20_20261205213000");
    ASSERT_TRUE(runLeaf(d, false, "", false, 0.5, 1, 3, out, sizeof(out)));
    EXPECT_STREQ(out, "NT_0.5s_x1_n3_20261205213000");  // no target: NT
    ASSERT_TRUE(runLeaf(d, false, "UMA", true, 50, 1, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "UMA_auto50s_x1_n20_20261205213000");  // Auto says so
    ASSERT_TRUE(runLeaf(d, false, nullptr, true, 5, 4, 10, out, sizeof(out)));
    EXPECT_STREQ(out, "NT_auto5s_x4_n10_20261205213000");
    ASSERT_TRUE(runLeaf(n, false, "M42", false, 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "M42_20s_x2_n20_S0001");  // no clock: S nnnn in the time's place
    ASSERT_TRUE(runLeaf(d, true, "M42", false, 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "DARK_20s_x2_n20_20261205213000");  // a dark run's target is always DARK
    ASSERT_TRUE(runLeaf(n, true, "", false, 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "DARK_20s_x2_n20_S0001");
    ASSERT_TRUE(runLeaf(d, false, "M 42", false, 0.01, 16, 999, out, sizeof(out)));
    EXPECT_STREQ(out, "M-42_0.01s_x16_n999_20261205213000");
    ASSERT_TRUE(runLeaf(d, false, "ABCDEFGHIJKLMNOP", true, 12.345, 16, 999, out, sizeof(out)));
    EXPECT_STREQ(out, "ABCDEFGHIJKLMNOP_auto12.345s_x16_n999_20261205213000");  // the longest one fits kLeafMax
    EXPECT_LT(std::strlen(out) + 3, kLeafMax);                                  // and a "-99" clash suffix
    EXPECT_FALSE(runLeaf(d, false, "M42", false, 20, 2, 20, out, 10));
    EXPECT_FALSE(runLeaf(d, false, "M42", false, 0, 2, 20, out, sizeof(out)));
    EXPECT_FALSE(runLeaf(d, false, "M42", true, 0, 2, 20, out, sizeof(out)));  // Auto before its lock: no name

    // The form before v0.21.1, for core/SdCheck's old-card move only.
    ASSERT_TRUE(legacyRunLeaf(d, false, "M42", 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_M42_20s_x2_n20");
    ASSERT_TRUE(legacyRunLeaf(d, false, "", 0.5, 1, 3, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_0.5s_x1_n3");
    ASSERT_TRUE(legacyRunLeaf(n, true, "DARK", 20, 2, 20, out, sizeof(out)));
    EXPECT_STREQ(out, "S0001_20s_x2_n20");

    char dir[kRunDirMax];
    ASSERT_TRUE(runDir("2026-12-05", Group::Sessions, "M42_20s_x2_n20_20261205213000", dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/2026-12-05/SESSIONS/M42_20s_x2_n20_20261205213000");
    ASSERT_TRUE(runDir("NODATE", Group::DarkRuns, "DARK_20s_x2_n20_S0003", dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/NODATE/DARKRUNS/DARK_20s_x2_n20_S0003");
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
    EXPECT_FALSE(l.legacy);
}

// The new form, told by its end; the old one by its start (a target that looks like a head is no trouble).
TEST(NightsTest, NewLeafReadBack)
{
    Leaf l{};
    ASSERT_TRUE(parseLeaf("M42_20s_x2_n20_20261205213000", l));
    EXPECT_FALSE(l.legacy);
    EXPECT_FALSE(l.autoExp);
    EXPECT_STREQ(l.head, "20261205213000");
    EXPECT_STREQ(l.target, "M42");
    EXPECT_STREQ(l.exp, "20");
    EXPECT_EQ(l.gain, 2);
    EXPECT_EQ(l.count, 20);
    ASSERT_TRUE(parseLeaf("UMA_auto50s_x1_n20_20261207031233", l));
    EXPECT_TRUE(l.autoExp);
    EXPECT_STREQ(l.target, "UMA");
    EXPECT_STREQ(l.exp, "50");
    EXPECT_DOUBLE_EQ(l.expS, 50);
    ASSERT_TRUE(parseLeaf("NT_0.5s_x16_n999_S0007", l));  // no target, no clock
    EXPECT_STREQ(l.target, "");
    EXPECT_STREQ(l.head, "S0007");
    EXPECT_DOUBLE_EQ(l.expS, 0.5);
    ASSERT_TRUE(parseLeaf("DARK_20s_x2_n20_20261205213000-2", l));  // a clash suffix
    EXPECT_STREQ(l.target, "DARK");
    EXPECT_STREQ(l.head, "20261205213000");
    ASSERT_TRUE(parseLeaf("213000_20s_x2_n20_20261205213000", l));  // target 213000, not an old head
    EXPECT_FALSE(l.legacy);
    EXPECT_STREQ(l.target, "213000");
    ASSERT_TRUE(parseLeaf("S0007_20s_x2_n20_S0009", l));  // target S0007
    EXPECT_FALSE(l.legacy);
    EXPECT_STREQ(l.target, "S0007");
    EXPECT_STREQ(l.head, "S0009");
    ASSERT_TRUE(parseLeaf("NTX_20s_x2_n20_20261205213000", l));
    EXPECT_STREQ(l.target, "NTX");
    ASSERT_TRUE(parseLeaf("213000_M42_20s_x2_n20", l));  // old, still read
    EXPECT_TRUE(l.legacy);
    EXPECT_STREQ(l.head, "213000");
    for (const char *bad : {"M42_20s_x2_n20_20261305213000", "M42_20s_x2_n20_20261205253000", "M42_20s_x2_n20_2026120521300",
                            "M42_20s_x2_n20_S0000", "M42_20s_x2_n20_S007", "_20s_x2_n20_20261205213000",
                            "M42_auto_x2_n20_20261205213000", "M42_auto20_x2_n20_20261205213000",
                            "M42_aut20s_x2_n20_20261205213000", "M42_20s_x2_n20_20261205213000-", "M42_20s_x2_n20_20261205213000-123"})
        EXPECT_FALSE(parseLeaf(bad, l)) << bad;
    EXPECT_STREQ(l.head, "");  // cleared on failure
}

TEST(NightsTest, RunFileNames)
{
    char f[96];
    const char *fresh = "M42_20s_x2_n20_20261205213000";
    ASSERT_TRUE(runFile(RunFile::Frame, fresh, 1, f, sizeof(f)));
    EXPECT_STREQ(f, "M42_20s_x2_n20_20261205213000_001.fits");
    ASSERT_TRUE(runFile(RunFile::Frame, fresh, 999, f, sizeof(f)));
    EXPECT_STREQ(f, "M42_20s_x2_n20_20261205213000_999.fits");
    EXPECT_FALSE(runFile(RunFile::Frame, fresh, 1000, f, sizeof(f)));  // three digits: 999 frames at most
    EXPECT_FALSE(runFile(RunFile::Frame, fresh, 0, f, sizeof(f)));
    ASSERT_TRUE(runFile(RunFile::StackFits, fresh, 0, f, sizeof(f)));
    EXPECT_STREQ(f, "M42_20s_x2_n20_20261205213000.fits");
    ASSERT_TRUE(runFile(RunFile::StackJpg, fresh, 0, f, sizeof(f)));
    EXPECT_STREQ(f, "M42_20s_x2_n20_20261205213000.jpg");
    ASSERT_TRUE(runFile(RunFile::Text, fresh, 0, f, sizeof(f)));
    EXPECT_STREQ(f, "M42_20s_x2_n20_20261205213000.txt");
    EXPECT_FALSE(runFile(RunFile::Text, fresh, 0, f, 10));
    // A folder in the old form (or a name that is not ours) keeps the old names.
    for (const char *old : {"213000_M42_20s_x2_n20", "S0005_20s_x1_n3", "my folder", ""})
    {
        EXPECT_TRUE(legacyLeaf(old)) << old;
        ASSERT_TRUE(runFile(RunFile::Frame, old, 7, f, sizeof(f)));
        EXPECT_STREQ(f, "0007.fits");
        ASSERT_TRUE(runFile(RunFile::StackFits, old, 0, f, sizeof(f)));
        EXPECT_STREQ(f, "stack.fits");
        ASSERT_TRUE(runFile(RunFile::StackJpg, old, 0, f, sizeof(f)));
        EXPECT_STREQ(f, "stack.jpg");
        ASSERT_TRUE(runFile(RunFile::Text, old, 0, f, sizeof(f)));
        EXPECT_STREQ(f, "session.txt");
    }
    EXPECT_FALSE(legacyLeaf(fresh));
    // The longest folder keeps every file name below the path part limit (core/Files kNameMax, 96).
    char leaf[kLeafMax];
    Stamp d{};
    ASSERT_TRUE(stampOf(utcOfCompact("20261205T213000Z"), 0, d));
    ASSERT_TRUE(runLeaf(d, false, "ABCDEFGHIJKLMNOP", true, 12.345, 16, 999, leaf, sizeof(leaf)));
    ASSERT_TRUE(runFile(RunFile::Frame, leaf, 999, f, sizeof(f)));
    EXPECT_LT(std::strlen(f), 96u);
}

TEST(NightsTest, NtIsNotAUserTarget)
{
    EXPECT_TRUE(targetOk(""));
    EXPECT_TRUE(targetOk("M42"));
    EXPECT_TRUE(targetOk("NTX"));
    EXPECT_TRUE(targetOk("N"));
    EXPECT_FALSE(targetOk("NT"));  // the name's "no target"
    EXPECT_FALSE(targetOk("nt"));
    EXPECT_FALSE(targetOk("Nt"));
    EXPECT_FALSE(targetOk("M 42"));
}

// Inside a night newest first: 02:30 is after 21:30 of the same night; S numbers by number; other names last.
TEST(NightsTest, OrderInsideANight)
{
    // New names: their UTC time, above every old key (a new name is always newer than an old one).
    EXPECT_GT(orderKey("M42_20s_x2_n20_20261206023000"), orderKey("M42_20s_x2_n20_20261205213000"));
    EXPECT_GT(orderKey("NT_20s_x2_n20_20261205213001"), orderKey("ZZ_20s_x2_n20_20261205213000"));
    EXPECT_GT(orderKey("M42_20s_x2_n20_20261205213000"), orderKey("023000_M42_20s_x2_n20"));
    EXPECT_GT(orderKey("M42_20s_x2_n20_S0010"), orderKey("M42_20s_x2_n20_S0009"));
    EXPECT_GT(orderKey("S0010_20s_x2_n20_S0003"), 0u);  // target S0010: the end counts
    EXPECT_EQ(orderKey("S0010_20s_x2_n20_S0003"), orderKey("M42_20s_x2_n20_S0003"));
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
    ASSERT_TRUE(runDate("2026-12-05", "20261206023000", d, sizeof(d)));  // the new form carries its own date
    EXPECT_STREQ(d, "20261206-023000");
    EXPECT_FALSE(runDate("2026-12-05", "20261306023000", d, sizeof(d)));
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
