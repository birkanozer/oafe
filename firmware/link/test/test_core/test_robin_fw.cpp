// core/RobinFw: the controller update's :XNV# parse, offer, refusals, settings backup and comparison, GET body.
#include <gtest/gtest.h>

#include <cstring>

#include "core/RobinFw.hpp"

using namespace bridge::robinfw;

namespace
{
bool parse(const char *s, FwInfo &f)
{
    return parseXnv(s, std::strlen(s), f);
}
FwInfo fw(const char *v, bool official = true, bool loader = true, uint16_t board = 3001)
{
    FwInfo f{};
    std::strncpy(f.version, v, sizeof f.version - 1);
    f.board    = board;
    f.official = official;
    f.loader   = loader;
    return f;
}
StartCheck ok(const FwInfo *robin)
{
    StartCheck c{};
    c.robin        = robin;
    c.imageBoard   = 3001;
    c.imageVersion = "0.16.0";
    c.official     = true;
    c.quiet        = true;
    return c;
}
}  // namespace

TEST(RobinFw, ParseXnv)
{
    FwInfo f;
    ASSERT_TRUE(parse("0.16.0,3001,O,1#", f));
    EXPECT_STREQ(f.version, "0.16.0");
    EXPECT_EQ(f.board, 3001);
    EXPECT_TRUE(f.official);
    EXPECT_TRUE(f.loader);
    ASSERT_TRUE(parse("1.2.3,3004,C,0#", f));
    EXPECT_FALSE(f.official);
    EXPECT_FALSE(f.loader);
    for (const char *bad : {"#", "", "0.16.0,3001,O,1", "v0.16.0,3001,O,1#", "0.16,3001,O,1#", "0.16.0,,O,1#", "0.16.0,3001,X,1#",
                            "0.16.0,3001,O,2#", "0.16.0,3001,O,1,9#", "0.16.0,99999999,O,1#"})
        EXPECT_FALSE(parse(bad, f)) << bad;
}

TEST(RobinFw, AssetNames)
{
    char b[48];
    ASSERT_GT(assetName(3001, b, sizeof b), 0u);
    EXPECT_STREQ(b, "robin-robin_e3-firmware.bin");
    EXPECT_EQ(assetName(3004, b, sizeof b), 0u);  // the Nano V3 keeps its vendor bootloader
    EXPECT_EQ(assetName(3001, b, 10), 0u);
}

TEST(RobinFw, Offer)
{
    EXPECT_EQ(offer(nullptr, "0.16.0"), Offer::Unknown);
    FwInfo noLoader = fw("0.15.0", true, false), custom = fw("0.15.0", false), r = fw("0.15.0");
    EXPECT_EQ(offer(&noLoader, "0.16.0"), Offer::NoLoader);
    EXPECT_EQ(offer(&custom, "0.16.0"), Offer::Custom);
    EXPECT_EQ(offer(&r, ""), Offer::None);
    EXPECT_EQ(offer(&r, "0.16.0"), Offer::Newer);
    EXPECT_EQ(offer(&r, "0.15.0"), Offer::Same);
    EXPECT_EQ(offer(&r, "0.14.9"), Offer::Older);
}

TEST(RobinFw, Refusals)
{
    FwInfo r = fw("0.15.0");
    EXPECT_EQ(startRefusal(ok(&r)), nullptr);
    StartCheck c = ok(&r);
    c.quiet      = false;
    EXPECT_STREQ(startRefusal(c), "mount busy");
    c          = ok(&r);
    c.camBusy  = true;
    EXPECT_STREQ(startRefusal(c), "mount busy");
    c             = ok(&r);
    c.focusMoving = true;
    EXPECT_STREQ(startRefusal(c), "mount busy");
    c          = ok(&r);
    c.otherJob = true;
    EXPECT_STREQ(startRefusal(c), "busy");
    c            = ok(&r);
    c.imageBoard = 3002;
    EXPECT_STREQ(startRefusal(c), "board");
    c              = ok(&r);
    c.imageVersion = "0.15.0";
    EXPECT_STREQ(startRefusal(c), "older");  // a reinstall needs the confirm
    c.downgrade = true;
    EXPECT_EQ(startRefusal(c), nullptr);
    c          = ok(&r);
    c.official = false;
    EXPECT_STREQ(startRefusal(c), "custom");  // a custom image never goes over the bridge
    FwInfo custom = fw("0.15.0", false);
    EXPECT_STREQ(startRefusal(ok(&custom)), "custom");  // no official update over a custom build
    FwInfo noLoader = fw("0.15.0", true, false);
    EXPECT_STREQ(startRefusal(ok(&noLoader)), "noloader");
    // The Robin does not answer (it waits in the loader): an install from the card may still go, for a known board.
    EXPECT_EQ(startRefusal(ok(nullptr)), nullptr);
    c            = ok(nullptr);
    c.imageBoard = 3004;
    EXPECT_STREQ(startRefusal(c), "board");
}

TEST(RobinFw, RecoveryOnlyWhenTheRobinIsSilent)
{
    // Silent to both probes: it waits in its loader (or is off), the recovery may go.
    EXPECT_EQ(recoveryRefusal(Probe::Silent, Probe::Silent, "", "0.16.0", false), nullptr);
    // Anything that answers runs an app without the loader: never take its UART.
    EXPECT_STREQ(recoveryRefusal(Probe::Reply, Probe::Silent, "", "0.16.0", false), "noloader");  // :XNV# unparsed
    EXPECT_STREQ(recoveryRefusal(Probe::Silent, Probe::Reply, "", "0.16.0", false), "noloader");  // :GVP# answered
    // A probe that never went out proves nothing.
    EXPECT_STREQ(recoveryRefusal(Probe::NotSent, Probe::Silent, "", "0.16.0", false), "mount busy");
    EXPECT_STREQ(recoveryRefusal(Probe::Silent, Probe::NotSent, "", "0.16.0", false), "mount busy");
    // The downgrade check against the version the Robin reported earlier.
    EXPECT_STREQ(recoveryRefusal(Probe::Silent, Probe::Silent, "0.16.1", "0.16.0", false), "older");
    EXPECT_EQ(recoveryRefusal(Probe::Silent, Probe::Silent, "0.16.1", "0.16.0", true), nullptr);
    EXPECT_EQ(recoveryRefusal(Probe::Silent, Probe::Silent, "0.15.0", "0.16.0", false), nullptr);
}

TEST(RobinFw, RowsBackupAndDiff)
{
    const char *row = "8,I,1000,9999,8812,8800,M,rasteps,st/deg|RA Steps|RA Adim|||1#";
    Row r;
    ASSERT_TRUE(parseRow(row, std::strlen(row), r));
    EXPECT_EQ(r.id, 8);
    EXPECT_EQ(r.value, 8800);
    EXPECT_EQ(r.key, "rasteps");
    EXPECT_FALSE(parseRow("#", 1, r));
    EXPECT_FALSE(parseRow("8,I,1#", 6, r));
    const char *quote = "0,E,0,1,0,0,S,lang,|Dil \"x\"|||0#";
    ASSERT_TRUE(parseRow(quote, std::strlen(quote), r));
    FwInfo f = fw("0.15.0");
    std::vector<Row> before{{0, 0, "lang", "0,..."}, {8, 8812, "rasteps", "8,..."}, {9, 707, "racur", "9,..."}};
    const std::string j = backupJson(&f, "20261201-213000", before);
    EXPECT_NE(j.find("\"version\":\"0.15.0\""), std::string::npos);
    EXPECT_NE(j.find("\"key\":\"rasteps\""), std::string::npos);
    std::vector<Row> q{r};
    EXPECT_NE(backupJson(nullptr, "", q).find("\\\"x\\\""), std::string::npos);  // escaped
    std::vector<Row> after{{0, 0, "lang", ""}, {8, 8800, "rasteps", ""}, {40, 5, "newkey", ""}};
    const auto d = diff(before, after, 10);
    ASSERT_EQ(d.size(), 3u);
    EXPECT_EQ(d[0], "rasteps 8812->8800");
    EXPECT_EQ(d[1], "racur 707->-");
    EXPECT_EQ(d[2], "newkey -->5");
    EXPECT_EQ(diff(before, after, 1).size(), 1u);
}

TEST(RobinFw, BackupNames)
{
    EXPECT_EQ(stampOf(0), "");
    EXPECT_EQ(stampOf(1796160600000ULL), "20261201-213000");
    EXPECT_EQ(backupName(1796160600000ULL, 3), "robin-settings-20261201-213000.json");
    EXPECT_EQ(backupName(0, 3), "robin-settings-nodate-3.json");
    oafe::Target tg{};
    ASSERT_TRUE(target(3001, tg));
    EXPECT_EQ(tg.appBase, 0x08004000u);
    EXPECT_FALSE(target(3002, tg));
}

TEST(RobinFw, StatusBody)
{
    FwInfo f = fw("0.15.0");
    std::vector<std::string> d{"rasteps 8812->8800"};
    Status s{"done", 100, &f, "0.16.0", "0.16.0", true, nullptr, "/OAFE/BACKUP/x.json", &d, true, false};
    const std::string j = statusJson(s);
    EXPECT_NE(j.find("\"offer\":\"newer\""), std::string::npos);
    EXPECT_NE(j.find("\"robin\":{\"version\":\"0.15.0\",\"board\":3001,\"official\":true,\"loader\":true}"), std::string::npos);
    EXPECT_NE(j.find("\"diff\":[\"rasteps 8812->8800\"]"), std::string::npos);
    Status n{"failed", 0, nullptr, "", "", false, "noloader", "", nullptr, false, false};
    EXPECT_NE(statusJson(n).find("\"robin\":null"), std::string::npos);
    EXPECT_NE(statusJson(n).find("\"error\":\"noloader\""), std::string::npos);
}

TEST(RobinFw, BackupList)
{
    EXPECT_TRUE(validBackupName("robin-settings-20261201-213000.json"));
    EXPECT_TRUE(validBackupName("robin-settings-nodate-123.json"));
    for (const char *bad : {"robin-settings-.json", "robin-settings-../x.json", "robin-settings-a/b.json", "x.json",
                            "robin-settings-2026.txt", "robin-settings-a b.json", ""})
        EXPECT_FALSE(validBackupName(bad)) << bad;
    EXPECT_FALSE(validBackupName(nullptr));
    const std::string j = backupListJson({"robin-settings-nodate-5.json", "robin-settings-20261101-100000.json", "notes.txt",
                                          "robin-settings-20261201-213000.json"});
    EXPECT_EQ(j, "{\"files\":[\"robin-settings-20261201-213000.json\",\"robin-settings-20261101-100000.json\","
                 "\"robin-settings-nodate-5.json\"]}");
}

TEST(RobinFw, RestorePlan)
{
    // A backup as backupJson writes it, read back.
    std::vector<Row> before;
    Row r;
    ASSERT_TRUE(parseRow("8,I,1000,9999,8812,8800,M,rasteps,st/deg|RA Steps|||1#", std::strlen("8,I,1000,9999,8812,8800,M,rasteps,st/deg|RA Steps|||1#"), r));
    before.push_back(r);
    ASSERT_TRUE(parseRow("1,I,-10,30,0,12,S,minalt,deg|Min alt|||0#", std::strlen("1,I,-10,30,0,12,S,minalt,deg|Min alt|||0#"), r));
    before.push_back(r);
    ASSERT_TRUE(parseRow("2,B,0,1,1,1,S,beep,|Beep||Off/On||0#", std::strlen("2,B,0,1,1,1,S,beep,|Beep||Off/On||0#"), r));
    before.push_back(r);
    ASSERT_TRUE(parseRow("40,I,0,99,0,7,S,oldrow,|Old|||0#", std::strlen("40,I,0,99,0,7,S,oldrow,|Old|||0#"), r));
    before.push_back(r);
    FwInfo f = fw("0.15.0");
    const std::string json = backupJson(&f, "20261201-213000", before);
    std::vector<Row> back;
    ASSERT_TRUE(parseBackup(json.data(), json.size(), back));
    ASSERT_EQ(back.size(), 4u);
    EXPECT_EQ(back[0].key, "rasteps");
    EXPECT_EQ(back[0].value, 8800);
    EXPECT_EQ(back[1].value, 12);
    std::vector<Row> junk;
    EXPECT_FALSE(parseBackup("{\"rows\":[]}", 11, junk));
    EXPECT_FALSE(parseBackup("nope", 4, junk));

    // The controller now: rasteps at its default, minalt range narrowed to -10..10, beep equal, no oldrow, a new row.
    std::vector<Row> now;
    ASSERT_TRUE(parseRow("8,I,1000,9999,8812,8812,M,rasteps,st/deg|RA Steps|||1#", std::strlen("8,I,1000,9999,8812,8812,M,rasteps,st/deg|RA Steps|||1#"), r));
    now.push_back(r);
    ASSERT_TRUE(parseRow("1,I,-10,10,0,0,S,minalt,deg|Min alt|||0#", std::strlen("1,I,-10,10,0,0,S,minalt,deg|Min alt|||0#"), r));
    now.push_back(r);
    ASSERT_TRUE(parseRow("2,B,0,1,1,1,S,beep,|Beep||Off/On||0#", std::strlen("2,B,0,1,1,1,S,beep,|Beep||Off/On||0#"), r));
    now.push_back(r);
    ASSERT_TRUE(parseRow("43,I,100,900,500,500,M,raliml,h|RA limit W|||2#", std::strlen("43,I,100,900,500,500,M,raliml,h|RA limit W|||2#"), r));
    now.push_back(r);
    const RestorePlan p = restorePlan(back, now);
    ASSERT_EQ(p.sets.size(), 1u);
    EXPECT_EQ(p.sets[0].first, 8);
    EXPECT_EQ(p.sets[0].second, 8800);
    EXPECT_EQ(p.same, 1u);  // beep
    ASSERT_EQ(p.skipped.size(), 2u);
    EXPECT_EQ(p.skipped[0], "minalt=12");  // out of today's range
    EXPECT_EQ(p.skipped[1], "oldrow");     // unknown here
    char cmd[24];
    ASSERT_GT(setCommand(8, 8800, cmd, sizeof cmd), 0u);
    EXPECT_STREQ(cmd, ":XCS8,8800#");
    ASSERT_GT(setCommand(1, -5, cmd, sizeof cmd), 0u);
    EXPECT_STREQ(cmd, ":XCS1,-5#");
    EXPECT_EQ(setCommand(1, 10000, cmd, sizeof cmd), 0u);
    EXPECT_EQ(setCommand(1, 5, cmd, 6), 0u);
}

TEST(RobinFw, RingEndFromTheRobin)
{
    double h = 0;
    const char *row = "42,I,100,900,650,650,M,raphys,h|RA Ring end|RA Halka uc|||2#";
    ASSERT_TRUE(ringEndHours(row, std::strlen(row), h));
    EXPECT_DOUBLE_EQ(h, 6.5);
    ASSERT_TRUE(ringEndHours(row, std::strlen(row) - 1, h));  // without the '#'
    const char *other = "42,I,0,9999,0,0,M,somekey,|X|||0#";   // an older or different table: not the ring end
    EXPECT_FALSE(ringEndHours(other, std::strlen(other), h));
    EXPECT_FALSE(ringEndHours("#", 1, h));
    EXPECT_FALSE(ringEndHours("", 0, h));
}
