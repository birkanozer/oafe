#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/Nights.hpp"

using namespace iris::nights;

namespace
{
uint32_t utc(const char *compact) { return utcOfCompact(compact); }

std::string night(uint32_t t, uint32_t seq = 0, Site site = {})
{
    Stamp s{};
    return stampOf(t, seq, site, s) ? std::string(s.night) + "|" + s.head : "<fail>";
}

Site at(double lonEast) { return Site{lonEast, true}; }

// The night (YYYY-MM-DD) of a UTC time at a site.
std::string nightAt(const char *compact, Site site)
{
    const std::string s = night(utc(compact), 0, site);
    return s.substr(0, s.find('|'));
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

// No site known: noon to noon UTC, the evening's date; 12:00:00 starts the next night.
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

// A site known: the night starts at 10:00 local solar time (2 h before solar noon, kNightSwitchBeforeNoonH), dated by
// the evening's local date. Each switch minute: one second before stays in the night before.
TEST(NightsTest, NightSwitchesAtTenLocalSolarTime)
{
    // Greenwich, known: 10:00 UTC (not noon, as with no site).
    EXPECT_EQ(nightAt("20261206T095959Z", at(0)), "2026-12-05");
    EXPECT_EQ(nightAt("20261206T100000Z", at(0)), "2026-12-06");
    EXPECT_EQ(nightAt("20261206T100000Z", Site{}), "2026-12-05");  // no site: noon UTC
    // Japan, 135 E: solar time = UTC + 9 h, so 01:00 UTC; an evening at 20:00 local (11:00 UTC) and the small hours
    // after it share one night (noon UTC used to split them).
    EXPECT_EQ(nightAt("20261206T005959Z", at(135)), "2026-12-05");
    EXPECT_EQ(nightAt("20261206T010000Z", at(135)), "2026-12-06");
    EXPECT_EQ(nightAt("20261206T110000Z", at(135)), "2026-12-06");
    EXPECT_EQ(nightAt("20261206T190000Z", at(135)), "2026-12-06");  // 04:00 local on the 7th
    // 105 W (UTC-7): 17:00 UTC.
    EXPECT_EQ(nightAt("20261206T165959Z", at(-105)), "2026-12-05");
    EXPECT_EQ(nightAt("20261206T170000Z", at(-105)), "2026-12-06");
    EXPECT_EQ(nightAt("20261207T120000Z", at(-105)), "2026-12-06");  // 05:00 local on the 7th
    // The date line: 180 E switches at 22:00 UTC the day before, 180 W at 22:00 UTC the same day; one instant, dates a
    // day apart.
    EXPECT_EQ(nightAt("20261205T215959Z", at(180)), "2026-12-05");
    EXPECT_EQ(nightAt("20261205T220000Z", at(180)), "2026-12-06");
    EXPECT_EQ(nightAt("20261206T215959Z", at(-180)), "2026-12-05");
    EXPECT_EQ(nightAt("20261206T220000Z", at(-180)), "2026-12-06");
    EXPECT_EQ(nightAt("20261206T120000Z", at(180)), "2026-12-06");
    EXPECT_EQ(nightAt("20261206T120000Z", at(-180)), "2026-12-05");
    // A minute of longitude is 4 s of time.
    EXPECT_EQ(nightAt("20261206T005956Z", at(135 + 1 / 60.0)), "2026-12-06");
    EXPECT_EQ(nightAt("20261206T005955Z", at(135 + 1 / 60.0)), "2026-12-05");
    // The name keeps the UTC time; no clock is NODATE whatever the site.
    EXPECT_EQ(night(utc("20261206T110000Z"), 0, at(135)), "2026-12-06|20261206110000");
    EXPECT_EQ(night(0, 3, at(135)), "NODATE|S0003");
    EXPECT_EQ(nightOf(utc("20261206T010000Z"), 135, true), daysFromCivil(2026, 12, 6));
}

// A known site across a month end, a year end and a leap day (stampOf and nightOf agree).
TEST(NightsTest, LocalNightAcrossCalendarEdges)
{
    // 135 E switches at 01:00 UTC: the small hours of the 1st belong to the last evening of the month before.
    EXPECT_EQ(nightAt("20261201T005959Z", at(135)), "2026-11-30");
    EXPECT_EQ(nightAt("20261201T010000Z", at(135)), "2026-12-01");
    EXPECT_EQ(nightAt("20270101T005959Z", at(135)), "2026-12-31");  // year end
    EXPECT_EQ(nightAt("20270101T010000Z", at(135)), "2027-01-01");
    EXPECT_EQ(nightAt("20240301T005959Z", at(135)), "2024-02-29");  // leap day
    EXPECT_EQ(nightAt("20240229T010000Z", at(135)), "2024-02-29");
    EXPECT_EQ(nightAt("20230301T005959Z", at(135)), "2023-02-28");  // no leap day
    // 105 W switches at 17:00 UTC: an evening's 23:00 local on the 31st (06:00 UTC on the 1st) stays on the 31st.
    EXPECT_EQ(nightAt("20270101T060000Z", at(-105)), "2026-12-31");
    EXPECT_EQ(nightAt("20270101T170000Z", at(-105)), "2027-01-01");
    EXPECT_EQ(nightAt("20240301T165959Z", at(-105)), "2024-02-29");
    EXPECT_EQ(nightAt("20241231T165959Z", at(-105)), "2024-12-30");
    EXPECT_EQ(nightOf(utc("20240301T005959Z"), 135, true), daysFromCivil(2024, 2, 29));
    EXPECT_EQ(nightOf(utc("20270101T060000Z"), -105, true), daysFromCivil(2026, 12, 31));
}

// night_noon_utc: the night's local solar noon in UTC.
TEST(NightsTest, NightNoonUtc)
{
    const long d = daysFromCivil(2026, 12, 6);
    char iso[24];
    ASSERT_TRUE(isoOf(nightNoonUtc(d, Site{}), iso, sizeof(iso)));
    EXPECT_STREQ(iso, "2026-12-06T12:00:00Z");
    ASSERT_TRUE(isoOf(nightNoonUtc(d, at(135)), iso, sizeof(iso)));
    EXPECT_STREQ(iso, "2026-12-06T03:00:00Z");
    ASSERT_TRUE(isoOf(nightNoonUtc(d, at(-105)), iso, sizeof(iso)));
    EXPECT_STREQ(iso, "2026-12-06T19:00:00Z");
    ASSERT_TRUE(isoOf(nightNoonUtc(d, at(28.975)), iso, sizeof(iso)));
    EXPECT_STREQ(iso, "2026-12-06T10:04:06Z");  // 28 58.5' E: 1 h 55 min 54 s ahead of UTC
}

// :Gg# replies: OAT writes "sDDD*MM#", east negative (as :Sg); the result is degrees east.
TEST(NightsTest, SiteLongitudeReply)
{
    double lon = 99;
    auto lonOf = [&](const char *r) { return parseSiteLon(r, std::strlen(r), lon) ? lon : 999.0; };
    EXPECT_DOUBLE_EQ(lonOf("-135*00#"), 135);     // east is negative on the wire
    EXPECT_DOUBLE_EQ(lonOf("+105*00#"), -105);    // west positive
    EXPECT_DOUBLE_EQ(lonOf("-028*59#"), 28 + 59 / 60.0);
    EXPECT_DOUBLE_EQ(lonOf("+000*00#"), 0);       // Greenwich goes out positive
    EXPECT_FALSE(std::signbit(lonOf("+000*00#")));
    EXPECT_DOUBLE_EQ(lonOf("-000*30#"), 0.5);
    EXPECT_DOUBLE_EQ(lonOf("+180*00#"), -180 + 360);  // 180 W is 180 E
    EXPECT_DOUBLE_EQ(lonOf("-180*00#"), 180);
    EXPECT_DOUBLE_EQ(lonOf("121*53#"), -(121 + 53 / 60.0));  // no sign: west (the legacy count)
    EXPECT_DOUBLE_EQ(lonOf("+300*00#"), 60);                 // a west count past 180 wraps
    EXPECT_DOUBLE_EQ(lonOf("-200*00#"), -160);
    EXPECT_DOUBLE_EQ(lonOf("-135:00#"), 135);
    EXPECT_DOUBLE_EQ(lonOf("-135*00"), 135);  // the '#' may be gone already
    for (const char *bad : {"", "#", "0#", "-13*00#", "-1350*00#", "-135*0#", "-135*60#", "+360*00#", "-135 00#",
                            "x135*00#", "--135*00#", "-135*00##", "-135*00:00#", "1#"})
        EXPECT_EQ(lonOf(bad), 999.0) << bad;
    EXPECT_FALSE(parseSiteLon(nullptr, 0, lon));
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
    ASSERT_TRUE(stampOf(utc("20261205T213000Z"), 0, Site{}, d));
    ASSERT_TRUE(stampOf(0, 1, Site{}, n));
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

    char dir[kRunDirMax];
    ASSERT_TRUE(runDir("2026-12-05", Group::Sessions, "M42_20s_x2_n20_20261205213000", dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAC/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n20_20261205213000");
    ASSERT_TRUE(runDir("NODATE", Group::DarkRuns, "DARK_20s_x2_n20_S0003", dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAC/NIGHTS/NODATE/DARKRUNS/DARK_20s_x2_n20_S0003");
    EXPECT_FALSE(runDir("2026-12-05", Group::Sessions, "x", dir, 20));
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
    ASSERT_TRUE(parseLeaf("213000_M-42_0.01s_x1_n3-2", l));  // a clash suffix (older Iris versions)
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
    ASSERT_TRUE(stampOf(utcOfCompact("20261205T213000Z"), 0, Site{}, d));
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
    EXPECT_FALSE(targetOk("FIELD"));  // the OBJECT card's "no target" (m26)
    EXPECT_FALSE(targetOk("Field"));
    EXPECT_TRUE(targetOk("FIELDS"));
    char t[kTargetMax + 1];
    nameTarget("FIELD", t, sizeof(t));  // a re-stack reads the card back as no target
    EXPECT_STREQ(t, "");
    nameTarget("field", t, sizeof(t));
    EXPECT_STREQ(t, "");
    nameTarget("FIELD-2", t, sizeof(t));
    EXPECT_STREQ(t, "FIELD-2");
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
    ASSERT_TRUE(parseRunDir("OAC/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20", r));
    EXPECT_STREQ(r.night, "2026-12-05");
    EXPECT_EQ(r.group, Group::Sessions);
    EXPECT_STREQ(r.leaf, "213000_M42_20s_x2_n20");
    ASSERT_TRUE(parseRunDir("OAC/NIGHTS/NODATE/DARKRUNS/S0001_1s_x1_n1", r));
    EXPECT_EQ(r.group, Group::DarkRuns);
    for (const char *bad : {"", "OAC/NIGHTS/2026-12-05/RAWS", "OAC/NIGHTS/2026-12-05/RAWS/",
                            "OAC/NIGHTS/2026-12-05/SHOTS/x", "OAC/NIGHTS/2026-13-05/RAWS/x",
                            "OAC/NIGHTS/2026-12-05/RAWS/a/b", "OAC/NIGHTS/2026-12-05/RAWS/..",
                            "OAC/NIGHTS/2026-12-05/RAWS/a b", "OAC/RAW/x", "oac/nights/2026-12-05/RAWS/x",
                            "/OAC/NIGHTS/2026-12-05/RAWS/x", "OAC/NIGHTS/2026-12-05/SESSIONS/x",
                            "OAC/NIGHTS/2026-12-05/STACKED/x"})
        EXPECT_FALSE(parseRunDir(bad, r)) << bad;
    EXPECT_FALSE(parseRunDir(nullptr, r));
}

// A RAWS run's JPEG is in STACKED under the folder's name; a dark run's stays in its folder.
TEST(NightsTest, StackJpgPath)
{
    char p[kRunDirMax + 16];
    ASSERT_TRUE(stackJpg("OAC/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n20_20261205213000", p, sizeof(p)));
    EXPECT_STREQ(p, "OAC/NIGHTS/2026-12-05/STACKED/M42_20s_x2_n20_20261205213000.jpg");
    ASSERT_TRUE(stackJpg("/sd/OAC/NIGHTS/NODATE/RAWS/NT_1s_x1_n3_S0004-2", p, sizeof(p)));  // a root before is fine
    EXPECT_STREQ(p, "OAC/NIGHTS/NODATE/STACKED/NT_1s_x1_n3_S0004-2.jpg");
    ASSERT_TRUE(stackJpg("OAC/NIGHTS/NODATE/DARKRUNS/DARK_1s_x1_n3_S0004", p, sizeof(p)));
    EXPECT_STREQ(p, "OAC/NIGHTS/NODATE/DARKRUNS/DARK_1s_x1_n3_S0004/DARK_1s_x1_n3_S0004.jpg");
    ASSERT_TRUE(stackJpg("OAC/NIGHTS/2026-12-05/DARKRUNS/213000_1s_x1_n3", p, sizeof(p)));  // old form
    EXPECT_STREQ(p, "OAC/NIGHTS/2026-12-05/DARKRUNS/213000_1s_x1_n3/stack.jpg");
    EXPECT_FALSE(stackJpg("OAC/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n20_20261205213000", p, 20));
    EXPECT_FALSE(stackJpg(nullptr, p, sizeof(p)));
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

// A repeated run name (skewed phone clocks, a clock stepping back) never reuses an earlier run's folder: the next free
// "-<n>" is made, and a STACKED JPEG left by a raws-only delete counts as taken too. The suffixed name reads back.
TEST(NightsTest, NewRunDirTakesTheNextClashSuffix)
{
    struct Card
    {
        std::vector<std::string> there;
        std::vector<std::string> made;
        bool fail = false;
    } card;
    auto make = [](void *c, const char *dir, const char *jpg) {
        auto &k = *static_cast<Card *>(c);
        if (k.fail)
            return -1;
        for (const std::string &t : k.there)
            if (t == dir || t == jpg)
                return 0;
        k.made.push_back(dir);
        k.there.push_back(dir);
        return 1;
    };
    const std::string base = "OAC/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n20_20261205213000";
    char dir[kRunDirMax];
    std::snprintf(dir, sizeof(dir), "%s", base.c_str());
    ASSERT_TRUE(newRunDir(dir, sizeof(dir), make, &card));
    EXPECT_EQ(base, dir);  // new: as it is
    ASSERT_TRUE(newRunDir(dir, sizeof(dir), make, &card));
    EXPECT_EQ(base + "-2", dir);  // the first run's folder is there
    card.there.push_back("OAC/NIGHTS/2026-12-05/STACKED/M42_20s_x2_n20_20261205213000-3.jpg");
    std::snprintf(dir, sizeof(dir), "%s", base.c_str());
    ASSERT_TRUE(newRunDir(dir, sizeof(dir), make, &card));
    EXPECT_EQ(base + "-4", dir);  // -3's folder went, its JPEG stayed
    Leaf l{};
    ASSERT_TRUE(parseLeaf(std::strrchr(dir, '/') + 1, l));
    EXPECT_FALSE(l.legacy);
    EXPECT_EQ(l.count, 20);
    char f[kLeafMax + 16];
    ASSERT_TRUE(runFile(RunFile::Frame, std::strrchr(dir, '/') + 1, 1, f, sizeof(f)));
    EXPECT_STREQ(f, "M42_20s_x2_n20_20261205213000-4_001.fits");
    for (int n = 5; n <= 99; ++n)
        card.there.push_back(base + "-" + std::to_string(n));
    std::snprintf(dir, sizeof(dir), "%s", base.c_str());
    EXPECT_FALSE(newRunDir(dir, sizeof(dir), make, &card));  // all taken
    EXPECT_EQ(base, dir);
    card.fail = true;
    std::snprintf(dir, sizeof(dir), "OAC/NIGHTS/NODATE/DARKRUNS/DARK_1s_x1_n3_S0004");
    EXPECT_FALSE(newRunDir(dir, sizeof(dir), make, &card));  // a card failure
    EXPECT_STREQ(dir, "OAC/NIGHTS/NODATE/DARKRUNS/DARK_1s_x1_n3_S0004");
}

// A new dark run's folder is OAC/DARKS/RUNS/<leaf>, beside the masters (DarkRuns with no night); an older Iris's
// NIGHTS/<night>/DARKRUNS/<leaf> is still read. Nothing above or below a run folder parses as one.
TEST(NightsTest, DarkRunsBesideTheMasters)
{
    char dir[kRunDirMax];
    ASSERT_TRUE(runDir("", Group::DarkRuns, "DARK_20s_x2_n20_20261206023000", dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAC/DARKS/RUNS/DARK_20s_x2_n20_20261206023000");
    ASSERT_TRUE(groupDir("", Group::DarkRuns, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAC/DARKS/RUNS");
    ASSERT_TRUE(groupDir("2026-12-05", Group::DarkRuns, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAC/NIGHTS/2026-12-05/DARKRUNS");
    ASSERT_TRUE(groupDir("", Group::Darks, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAC/DARKS");
    EXPECT_FALSE(groupDir("", Group::Sessions, dir, sizeof(dir)));  // a night's group needs its night
    EXPECT_FALSE(runDir("", Group::Sessions, "NT_1s_x1_n1_S0001", dir, sizeof(dir)));
    EXPECT_FALSE(runDir("", Group::DarkRuns, "DARK_20s_x2_n20_20261206023000", dir, 20));

    RunDir r{};
    ASSERT_TRUE(parseRunDir("OAC/DARKS/RUNS/DARK_20s_x2_n20_S0003", r));
    EXPECT_EQ(r.group, Group::DarkRuns);
    EXPECT_STREQ(r.night, "");
    EXPECT_STREQ(r.leaf, "DARK_20s_x2_n20_S0003");
    for (const char *bad : {"OAC/DARKS", "OAC/DARKS/", "OAC/DARKS/RUNS", "OAC/DARKS/RUNS/", "OAC/DARKS/RUNS/a/b",
                            "OAC/DARKS/RUNS/..", "OAC/DARKS/RUNSX/a", "OAC/DARKS/20s_x2.fits", "oac/darks/runs/a",
                            "/OAC/DARKS/RUNS/a", "OAC/DARKS/RUNS/a b"})
        EXPECT_FALSE(parseRunDir(bad, r)) << bad;

    char p[kRunDirMax + 16];  // its JPEG stays in its folder
    ASSERT_TRUE(stackJpg("OAC/DARKS/RUNS/DARK_1s_x1_n3_S0004", p, sizeof(p)));
    EXPECT_STREQ(p, "OAC/DARKS/RUNS/DARK_1s_x1_n3_S0004/DARK_1s_x1_n3_S0004.jpg");
}
