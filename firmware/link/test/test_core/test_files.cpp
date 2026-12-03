#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <string>

#include "core/Files.hpp"

using namespace bridge::files;

TEST(FilesTest, Folders)
{
    for (const char *d : {"OAFE/RAW", "OAFE/STACK", "OAFE/DARK", "DCIM", "OAFE/BACKUP", "OAFE/FIRMWARE",
                          "OAFE/RAW/20261129-210304_M42_0.5s_x20", "OAFE/RAW/S0001_4s_x10"})
        EXPECT_TRUE(dirOk(d)) << d;
    for (const char *d : {"", "/", "OAFE", "OAFE/CATALOG", "/DCIM", "DCIM/", "DCIM/x", "OAFE/STACK/x", "OAFE/RAW/",
                          "OAFE/RAW/a/b", "OAFE/RAW/..", "OAFE/RAW/.", "OAFE/RAW/.x", "OAFE/RAW/x.", "../DCIM",
                          "OAFE//RAW", "oafe/raw", "OAFE/RAW/a b", "OAFE/RAW/a\\b", "OAFE/RAW/%2e%2e"})
        EXPECT_FALSE(dirOk(d)) << d;
    EXPECT_FALSE(dirOk(nullptr));
    EXPECT_TRUE(sessionDirOk("OAFE/RAW/x"));
    EXPECT_FALSE(sessionDirOk("OAFE/RAW"));
    EXPECT_FALSE(sessionDirOk("DCIM"));
    EXPECT_FALSE(sessionDirOk("OAFE/STACK/x"));
}

TEST(FilesTest, Files)
{
    // Everything the v0.17 page links to still passes.
    for (const char *p : {"OAFE/STACK/S0001_M42_4s_x10_stack.jpg", "DCIM/OAE_0007.JPG", "OAFE/STACK/x_stack.fits",
                          "OAFE/DARK/20s_g4_dark.fits", "OAFE/RAW/S0001_M42_4s_x10/S0001_M42_4s_x10_0001.fits",
                          "OAFE/RAW/S0001_M42_4s_x10/session.txt", "OAFE/BACKUP/robin-settings-20261201-213000.json",
                          "OAFE/FIRMWARE/robin-robin_e3-firmware.bin", "OAFE/FIRMWARE/robin-robin_e3-firmware.bin.sig"})
        EXPECT_TRUE(fileOk(p)) << p;
    for (const char *p : {"OAFE/STACK/../RAW/x.jpg", "OAFE/STACK/a/b.jpg", "OAFE/RAW/a/b/c.fits",
                          "OAFE/RAW/../STACK/x.fits", "/OAFE/STACK/x.jpg", "DCIM/.jpg", "DCIM/a b.jpg", "DCIM/x..jpg",
                          "DCIM/x.", "DCIM/", "DCIM", "x.jpg", "OAFE/CATALOG/stars.bin", "OAFE/boot-check.txt",
                          "OAFE/RAW/x/..", "DCIM/a/../../x", "", "DCIM/x\\y.jpg"})
        EXPECT_FALSE(fileOk(p)) << p;
    EXPECT_FALSE(fileOk(nullptr));
    const std::string longName(kNameMax + 1, 'a');
    EXPECT_FALSE(fileOk(("DCIM/" + longName).c_str()));
    EXPECT_TRUE(fileOk(("DCIM/" + longName.substr(1)).c_str()));
    EXPECT_STREQ(baseName("OAFE/RAW/x/session.txt"), "session.txt");
    EXPECT_STREQ(baseName("x"), "x");
}

TEST(FilesTest, TypesAndDisposition)
{
    EXPECT_STREQ(contentType("a.JPG"), "image/jpeg");
    EXPECT_STREQ(contentType("a.fits"), "application/fits");
    EXPECT_STREQ(contentType("session.txt"), "text/plain");
    EXPECT_STREQ(contentType("b.json"), "application/json");
    EXPECT_STREQ(contentType("f.bin"), "application/octet-stream");
    EXPECT_STREQ(contentType("f.bin.sig"), "application/octet-stream");
    char d[64];
    ASSERT_TRUE(disposition("x_stack.jpg", d, sizeof(d)));
    EXPECT_STREQ(d, "attachment; filename=\"x_stack.jpg\"");  // JPEGs too: saved, never opened in place of the page
    EXPECT_FALSE(disposition("x_stack.jpg", d, 20));
    EXPECT_TRUE(isFits("A.FITS"));
    EXPECT_FALSE(isFits("fits"));
    EXPECT_FALSE(isFits("a.fit"));
}

TEST(FilesTest, BeingWritten)
{
    Writers none{"", false, false, false, false, false};
    EXPECT_FALSE(beingWritten("DCIM", none));
    Writers w = none;
    w.formatting = true;
    EXPECT_TRUE(beingWritten("OAFE/DARK/x.fits", w));
    w            = none;
    w.capture    = true;
    EXPECT_TRUE(beingWritten("DCIM", w));
    EXPECT_TRUE(beingWritten("DCIM/OAE_0001.jpg", w));
    EXPECT_TRUE(beingWritten("dcim/oae_0001.jpg", w));
    EXPECT_FALSE(beingWritten("OAFE/RAW", w));
    w          = none;
    w.firmware = true;
    EXPECT_TRUE(beingWritten("OAFE/FIRMWARE/a.bin", w));
    EXPECT_TRUE(beingWritten("OAFE/BACKUP", w));
    EXPECT_FALSE(beingWritten("OAFE/STACK", w));
    // Exposing: only the session's own folder; the stacks and other sessions stay reachable.
    w           = none;
    w.sessionId = "S0002_4s_x10";
    w.exposing  = true;
    EXPECT_TRUE(beingWritten("OAFE/RAW/S0002_4s_x10", w));
    EXPECT_TRUE(beingWritten("OAFE/RAW/S0002_4s_x10/session.txt", w));
    EXPECT_FALSE(beingWritten("OAFE/RAW/S0002_4s_x10b", w));  // a longer name is another folder
    EXPECT_TRUE(beingWritten("OAFE/RAW/s0002_4S_X10", w));     // FAT ignores case: so does the rule
    EXPECT_TRUE(beingWritten("oafe/raw/S0002_4s_x10/S0002_4s_x10_0001.FITS", w));
    EXPECT_FALSE(beingWritten("OAFE/RAW", w));
    EXPECT_FALSE(beingWritten("OAFE/RAW/S0001_4s_x10", w));
    EXPECT_FALSE(beingWritten("OAFE/STACK/x_stack.jpg", w));
    // Stacking: its folder, the stacks and the darks.
    w.exposing = false;
    w.stacking = true;
    EXPECT_TRUE(beingWritten("OAFE/RAW/S0002_4s_x10", w));
    EXPECT_TRUE(beingWritten("OAFE/STACK", w));
    EXPECT_TRUE(beingWritten("OAFE/DARK/4s_g1_dark.fits", w));
    EXPECT_FALSE(beingWritten("OAFE/STACKS", w));
    EXPECT_FALSE(beingWritten("DCIM", w));
    // A guide loop is neither: nothing refused.
    w          = none;
    w.sessionId = "S0002_4s_x10";
    EXPECT_FALSE(beingWritten("OAFE/RAW/S0002_4s_x10", w));
}

TEST(FilesTest, FatTime)
{
    // 2026-11-29 21:03:04: date (46<<9)|(11<<5)|29, time (21<<11)|(3<<5)|2.
    EXPECT_EQ(fatTime((46 << 9) | (11 << 5) | 29, (21 << 11) | (3 << 5) | 2), 1795986184u);
    EXPECT_EQ(fatTime((44 << 9) | (2 << 5) | 29, 0), 1709164800u);  // 2024-02-29
    EXPECT_EQ(fatTime((40 << 9) | (1 << 5) | 1, 0), 1577836800u);   // 2020-01-01
    EXPECT_EQ(fatTime((0 << 9) | (1 << 5) | 1, 0), 0u);             // 1980: no clock
    EXPECT_EQ(fatTime((39 << 9) | (12 << 5) | 31, 0), 0u);          // 2019
    EXPECT_EQ(fatTime((46 << 9) | (13 << 5) | 1, 0), 0u);           // month 13
}

namespace
{
std::unique_ptr<Page> page(int cap, const char *after = "", bool dirsOnly = false)
{
    auto p = std::make_unique<Page>();
    p->reset(cap, after, dirsOnly);
    return p;
}
std::string names(const Page &p)
{
    std::string s;
    for (int i = 0; i < p.n; ++i)
        s += (i ? "," : "") + std::string(p.e[i].name);
    return s;
}
}  // namespace

TEST(FilesTest, Paging)
{
    const char *dir[] = {"OAE_0003.jpg", "OAE_0001.jpg", "bad name.jpg", "OAE_0005.jpg", "OAE_0002.jpg",
                         "OAE_0004.jpg", ".hidden", "OAE_0006.jpg"};
    auto p = page(2);
    for (const char *n : dir)
        p->add(n, false, 10, 0);
    EXPECT_EQ(names(*p), "OAE_0006.jpg,OAE_0005.jpg");
    EXPECT_TRUE(p->more);
    // Next pages: below the last name seen.
    p = page(2, "OAE_0005.jpg");
    for (const char *n : dir)
        p->add(n, false, 10, 0);
    EXPECT_EQ(names(*p), "OAE_0004.jpg,OAE_0003.jpg");
    EXPECT_TRUE(p->more);
    p = page(2, "OAE_0003.jpg");
    for (const char *n : dir)
        p->add(n, false, 10, 0);
    EXPECT_EQ(names(*p), "OAE_0002.jpg,OAE_0001.jpg");
    EXPECT_FALSE(p->more);
    p = page(2, "OAE_0001.jpg");
    for (const char *n : dir)
        p->add(n, false, 10, 0);
    EXPECT_EQ(p->n, 0);
    EXPECT_FALSE(p->more);
    // Exactly a page: no more.
    p = page(6);
    for (const char *n : dir)
        p->add(n, false, 10, 0);
    EXPECT_EQ(p->n, 6);
    EXPECT_FALSE(p->more);
    // Caps and folders only.
    EXPECT_EQ(page(0)->cap, 1);
    EXPECT_EQ(page(500)->cap, kPageMax);
    p = page(10, "", true);
    p->add("a", true, 0, 0);
    p->add("b.fits", false, 5, 0);
    p->add("c", true, 99, 7);
    EXPECT_EQ(names(*p), "c,a");
    EXPECT_EQ(p->e[0].size, 0u);  // a folder has no size
    EXPECT_EQ(p->e[0].time, 7u);
}

TEST(FilesTest, ListJson)
{
    auto p = page(5);
    p->add("OAE_0001.jpg", false, 123456, 1764450184);
    p->add("x", true, 0, 0);
    char out[256];
    ASSERT_TRUE(listJson("DCIM", *p, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"dir":"DCIM","entries":[{"name":"x","dir":true,"size":0,"time":0},)"
                      R"({"name":"OAE_0001.jpg","dir":false,"size":123456,"time":1764450184}],"more":false})");
    EXPECT_FALSE(listJson("DCIM", *p, out, 40));
    p = page(5);
    ASSERT_TRUE(listJson("OAFE/RAW", *p, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"dir":"OAFE/RAW","entries":[],"more":false})");
    // A full page of the longest names fits the route's buffer (net/Files: 8 KB).
    p = page(kPageMax);
    for (int i = 0; i < kPageMax; ++i)
    {
        std::string n(kNameMax, 'a');
        n.replace(0, 3, std::to_string(100 + i));
        p->add(n.c_str(), false, 4000000000u, 4000000000u);
    }
    std::string big(8192, '\0');
    EXPECT_TRUE(listJson("OAFE/RAW/20261129-210304_M42_0.5s_x20", *p, big.data(), big.size()));
}

TEST(FilesTest, SessionIds)
{
    SessionName s;
    ASSERT_TRUE(parseSessionId("20261129-210304_M42_0.5s_x20", s));
    EXPECT_STREQ(s.date, "20261129-210304");
    EXPECT_STREQ(s.target, "M42");
    EXPECT_STREQ(s.exp, "0.5");
    EXPECT_DOUBLE_EQ(s.expS, 0.5);
    EXPECT_EQ(s.count, 20);
    ASSERT_TRUE(parseSessionId("S0002_0s_x1", s));  // a lone 0 is a number
    ASSERT_TRUE(parseSessionId("S0002_10.25s_x1", s));
    EXPECT_DOUBLE_EQ(s.expS, 10.25);
    ASSERT_TRUE(parseSessionId("S0007_30s_x999", s));
    EXPECT_STREQ(s.date, "");
    EXPECT_STREQ(s.target, "");
    EXPECT_STREQ(s.exp, "30");
    EXPECT_EQ(s.count, 999);
    ASSERT_TRUE(parseSessionId("20261129-210304_NGC-7000_0.01s_x1", s));
    EXPECT_STREQ(s.target, "NGC-7000");
    for (const char *id : {"", "x", "M42", "20261129-210304", "20261129-210304_M42_0.5_x20", "20261129-210304_M42_0.5s_20",
                           "20261129-210304_M42_.5s_x20", "20261129-210304_M42_5.s_x20", "20261129-210304_M42_0..5s_x20",
                           "20261129-210304_M42_0.5s_x", "20261129-210304_M42_0.5s_x1000", "2026112-210304_0.5s_x2",
                           "S07_0.5s_x2", "20261129-210304_a_b_0.5s_x2", "20261129-210304_M_42_0.5s_x2",
                           "20261129-210304_M.42_0.5s_x2", "20261129-210304_ABCDEFGHIJKLMNOPQ_1s_x2", "S0001__1s_x2",
                           "20261129-210304_M42_1e3s_x2", "20261129-210304_M42_05s_x2", "S0001_00.5s_x2"})
        EXPECT_FALSE(parseSessionId(id, s)) << id;
    EXPECT_FALSE(parseSessionId(nullptr, s));
    EXPECT_STREQ(s.exp, "");
}

TEST(FilesTest, GainFromLog)
{
    const char log[] = "OAFE imaging session x\nexposure: 2 s\nframes: 20, gain: x4 (0x350A/B = 0x040), black\n";
    EXPECT_EQ(gainFromLog(log, sizeof(log) - 1), 4);
    const char log16[] = "frames: 3, gain: x16 (";
    EXPECT_EQ(gainFromLog(log16, sizeof(log16) - 1), 16);
    EXPECT_EQ(gainFromLog("no gain here", 12), 0);
    EXPECT_EQ(gainFromLog("gain: x", 7), 0);  // cut off at the head's end
}

TEST(FilesTest, SessionsJson)
{
    const SessionRow rows[] = {{"20261129-210304_M42_0.5s_x20", false, 18, 4, true, true},
                               {"S0001_1s_x5", true, 0, 0, false, false},
                               {"oddname", false, 2, 0, false, false}};
    char out[1024];
    ASSERT_TRUE(sessionsJson(rows, 3, true, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"sessions":[)"
                      R"({"id":"20261129-210304_M42_0.5s_x20","date":"20261129-210304","target":"M42","exp":0.5,"count":20,)"
                      R"("frames":18,"gain":4,"stack":"OAFE/STACK/20261129-210304_M42_0.5s_x20_stack.jpg",)"
                      R"("fits":"OAFE/STACK/20261129-210304_M42_0.5s_x20_stack.fits","running":false},)"
                      R"({"id":"S0001_1s_x5","date":"","target":"","exp":1,"count":5,"frames":0,"gain":0,"stack":"","fits":"","running":true},)"
                      R"({"id":"oddname","date":"","target":"","exp":0,"count":0,"frames":2,"gain":0,"stack":"","fits":"","running":false})"
                      R"(],"more":true})");
    EXPECT_FALSE(sessionsJson(rows, 3, true, out, 100));
    ASSERT_TRUE(sessionsJson(rows, 0, false, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"sessions":[],"more":false})");
}
