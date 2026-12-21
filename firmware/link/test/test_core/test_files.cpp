#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/Files.hpp"

using namespace bridge::files;
using bridge::BenchEnd;
using bridge::BenchTest;
using bridge::kLocExact;
using bridge::nights::Group;

namespace
{
const char *kRun = "OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20";
}

TEST(FilesTest, Folders)
{
    for (const char *d : {"OAFE/NIGHTS", "OAFE/DARKS", "OAFE/BACKUP", "OAFE/FIRMWARE", "OAFE/LOGS", "OAFE/NIGHTS/2026-12-05",
                          "OAFE/NIGHTS/NODATE", "OAFE/NIGHTS/2026-12-05/RAWS",
                          "OAFE/NIGHTS/2026-12-05/DARKRUNS", kRun, "OAFE/NIGHTS/NODATE/DARKRUNS/S0001_1s_x1_n1",
                          "OAFE/NIGHTS/2026-12-05/RAWS/oddname"})
        EXPECT_TRUE(dirOk(d)) << d;
    for (const char *d : {"", "/", "OAFE", "OAFE/CATALOG", "OAFE/RAW", "OAFE/STACK", "OAFE/DARK", "DCIM",
                          "OAFE/NIGHTS/", "OAFE/NIGHTS/x", "OAFE/NIGHTS/2026-13-05", "OAFE/NIGHTS/2026-12-05/",
                          "OAFE/NIGHTS/2026-12-05/SHUTTER", "OAFE/NIGHTS/2026-12-05/SHOTS",  // single shots are sessions
                          "OAFE/NIGHTS/2026-12-05/RAWS/", "OAFE/NIGHTS/2026-12-05/RAWS/a/b",
                          "OAFE/NIGHTS/2026-12-05/RAWS/..", "OAFE/NIGHTS/2026-12-05/RAWS/.x",
                          "OAFE/NIGHTS/2026-12-05/RAWS/a b", "OAFE/DARKS/x", "../OAFE/DARKS", "OAFE//DARKS",
                          "oafe/darks", "OAFE/NIGHTS/2026-12-05/RAWS/%2e%2e", "/OAFE/DARKS"})
        EXPECT_FALSE(dirOk(d)) << d;
    EXPECT_FALSE(dirOk(nullptr));
    EXPECT_TRUE(sessionDirOk(kRun));
    EXPECT_TRUE(sessionDirOk("OAFE/NIGHTS/NODATE/DARKRUNS/S0001_1s_x1_n1"));
    EXPECT_FALSE(sessionDirOk("OAFE/NIGHTS/2026-12-05/RAWS"));
    EXPECT_FALSE(sessionDirOk("OAFE/NIGHTS/2026-12-05/SHOTS/213012_SHOT.jpg"));
    EXPECT_FALSE(sessionDirOk("OAFE/RAW/x"));
}

TEST(FilesTest, Files)
{
    for (const char *p : {"OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20/stack.jpg",
                          "OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20/0001.fits",
                          "OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20/session.txt",
                          "OAFE/NIGHTS/NODATE/DARKRUNS/S0001_1s_x1_n1/0001.fits", "OAFE/DARKS/20s_x2.fits",
                          "OAFE/DARKS/20s_x2.txt", "OAFE/BACKUP/robin-settings-20261201-213000.json",
                          "OAFE/FIRMWARE/robin-robin_e3-firmware.bin", "OAFE/FIRMWARE/robin-robin_e3-firmware.bin.sig",
                          "OAFE/NIGHTS/2026-12-05/SKY.txt", "OAFE/NIGHTS/NODATE/SKY.txt"})
        EXPECT_TRUE(fileOk(p)) << p;
    for (const char *p : {"OAFE/DARKS/../NIGHTS/x.jpg", "OAFE/DARKS/a/b.fits", "/OAFE/DARKS/x.fits", "OAFE/DARKS/.jpg",
                          "OAFE/DARKS/a b.fits", "OAFE/DARKS/x..fits", "OAFE/DARKS/x.", "OAFE/DARKS/", "OAFE/DARKS",
                          "x.jpg", "OAFE/CATALOG/stars.bin", "OAFE/boot-check.txt", "DCIM/OAE_0001.jpg",
                          "OAFE/STACK/x_stack.jpg", "OAFE/NIGHTS/2026-12-05/x.jpg", "OAFE/NIGHTS/x.jpg",
                          "OAFE/NIGHTS/SKY.txt", "OAFE/NIGHTS/2026-12-05/sky.txt",
                          "OAFE/NIGHTS/2026-12-05/SHOTS/213012_SHOT.jpg", "OAFE/NIGHTS/2026-12-05/SHOTS/shots.txt",
                          "OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20/a/b.fits", "", "OAFE/DARKS/x\\y.fits"})
        EXPECT_FALSE(fileOk(p)) << p;
    EXPECT_FALSE(fileOk(nullptr));
    // The deepest path: a run folder and a file of the longest names.
    const std::string longName(kNameMax, 'a');
    const std::string deep = "OAFE/NIGHTS/2026-12-05/DARKRUNS/" + longName + "/" + longName;
    EXPECT_LE(deep.size(), kPathMax);
    EXPECT_TRUE(fileOk(deep.c_str()));
    EXPECT_FALSE(fileOk(("OAFE/DARKS/" + longName + "a").c_str()));
    EXPECT_STREQ(baseName("OAFE/DARKS/x.txt"), "x.txt");
    EXPECT_STREQ(baseName("x"), "x");
}

TEST(FilesTest, MasterDarkSidecar)
{
    char out[kPathMax + 1];
    ASSERT_TRUE(masterSidecar("OAFE/DARKS/20s_x2.fits", out, sizeof(out)));
    EXPECT_STREQ(out, "OAFE/DARKS/20s_x2.txt");
    ASSERT_TRUE(masterSidecar("OAFE/DARKS/0.5s_x1.FITS", out, sizeof(out)));
    EXPECT_STREQ(out, "OAFE/DARKS/0.5s_x1.txt");
    for (const char *p : {"OAFE/DARKS/20s_x2.txt", "OAFE/NIGHTS/2026-12-05/SHOTS/213012_M42.fits",
                          "OAFE/NIGHTS/2026-12-05/DARKRUNS/023000_20s_x2_n20/0001.fits", "OAFE/DARKS/../x.fits", "OAFE/DARKS"})
        EXPECT_FALSE(masterSidecar(p, out, sizeof(out))) << p;
    EXPECT_FALSE(masterSidecar("OAFE/DARKS/20s_x2.fits", out, 10));  // does not fit
    EXPECT_FALSE(masterSidecar(nullptr, out, sizeof(out)));
}

TEST(FilesTest, TypesAndDisposition)
{
    EXPECT_STREQ(contentType("a.JPG"), "image/jpeg");
    EXPECT_STREQ(contentType("a.fits"), "application/fits");
    EXPECT_STREQ(contentType("session.txt"), "text/plain");
    EXPECT_STREQ(contentType("TEMP_20261221.csv"), "text/csv");
    EXPECT_TRUE(fileOk("OAFE/LOGS/TEMP_20261221.csv"));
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
    Writers none{"", false, false, false, false};
    EXPECT_FALSE(beingWritten("OAFE/NIGHTS", none));
    // An exposing light session: the master dark its stack will read stays, the other masters may go.
    Writers d   = none;
    d.darkFile  = "OAFE/DARKS/20s_x2.fits";
    EXPECT_TRUE(beingWritten("OAFE/DARKS/20s_x2.fits", d));
    EXPECT_TRUE(beingWritten("oafe/darks/20S_X2.FITS", d));  // FAT ignores case
    EXPECT_FALSE(beingWritten("OAFE/DARKS/10s_x2.fits", d));
    EXPECT_FALSE(beingWritten("OAFE/DARKS", d));
    Writers w = none;
    w.formatting = true;
    EXPECT_TRUE(beingWritten("OAFE/DARKS/x.fits", w));
    w          = none;
    w.firmware = true;
    EXPECT_TRUE(beingWritten("OAFE/FIRMWARE/a.bin", w));
    EXPECT_TRUE(beingWritten("OAFE/BACKUP", w));
    EXPECT_FALSE(beingWritten("OAFE/DARKS", w));
    // Exposing: only the session's own folder; its night and the other runs stay reachable.
    w          = none;
    w.runDir   = kRun;
    w.exposing = true;
    EXPECT_TRUE(beingWritten(kRun, w));
    EXPECT_TRUE(beingWritten((std::string(kRun) + "/session.txt").c_str(), w));
    EXPECT_FALSE(beingWritten((std::string(kRun) + "b").c_str(), w));  // a longer name is another folder
    EXPECT_TRUE(beingWritten("oafe/nights/2026-12-05/raws/213000_m42_20S_X2_N20/0001.FITS", w));  // FAT ignores case
    EXPECT_FALSE(beingWritten("OAFE/NIGHTS/2026-12-05/RAWS", w));
    EXPECT_FALSE(beingWritten("OAFE/NIGHTS/2026-12-05", w));
    EXPECT_FALSE(beingWritten("OAFE/NIGHTS", w));
    EXPECT_FALSE(beingWritten("OAFE/DARKS/20s_x2.fits", w));
    // Its stacked JPEG in STACKED counts as its folder; the other JPEGs there do not.
    EXPECT_TRUE(beingWritten("OAFE/NIGHTS/2026-12-05/STACKED/213000_M42_20s_x2_n20.jpg", w));
    EXPECT_FALSE(beingWritten("OAFE/NIGHTS/2026-12-05/STACKED/213001_M42_20s_x2_n20.jpg", w));
    EXPECT_FALSE(beingWritten("OAFE/NIGHTS/2026-12-05/STACKED", w));
    // Stacking: its folder and the master darks.
    w.exposing = false;
    w.stacking = true;
    EXPECT_TRUE(beingWritten(kRun, w));
    EXPECT_TRUE(beingWritten("OAFE/DARKS", w));
    EXPECT_TRUE(beingWritten("OAFE/DARKS/20s_x2.fits", w));
    EXPECT_FALSE(beingWritten("OAFE/DARKSX", w));
    // A guide loop is neither: nothing refused.
    w        = none;
    w.runDir = kRun;
    EXPECT_FALSE(beingWritten(kRun, w));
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

namespace
{
struct Win
{
    std::vector<Ranked> store;
    Window w;
    explicit Win(int want) : store(static_cast<size_t>(want)) { w.reset(store.data(), want); }
    void add(Group g, const char *name, bool dir = true)
    {
        uint32_t key = 0;
        if (listItem(g, name, dir, key))
            w.add(key, name, dir, 0, 0);
    }
    std::string names()
    {
        w.sort();
        std::string s;
        for (int i = 0; i < w.n; ++i)
            s += (i ? "," : "") + std::string(w.e[i].name);
        return s;
    }
};
}  // namespace

// One pass in FAT's order keeps the first `want` in list order and counts them all.
TEST(FilesTest, WindowKeepsTheFirstInListOrder)
{
    const char *night[] = {"213000_M42_20s_x2_n20", "220000_M31_10s_x1_n5", "oddname", "023000_M42_20s_x2_n20",
                           "120000_M1_1s_x1_n1", "115959_M2_1s_x1_n1", "000000_M3_1s_x1_n1"};
    Win all(10);
    for (const char *n : night)
        all.add(Group::Sessions, n);
    EXPECT_EQ(all.names(), "115959_M2_1s_x1_n1,023000_M42_20s_x2_n20,000000_M3_1s_x1_n1,220000_M31_10s_x1_n5,"
                           "213000_M42_20s_x2_n20,120000_M1_1s_x1_n1,oddname");
    EXPECT_EQ(all.w.total, 7);
    Win top(3);
    for (const char *n : night)
        top.add(Group::Sessions, n);
    EXPECT_EQ(top.names(), "115959_M2_1s_x1_n1,023000_M42_20s_x2_n20,000000_M3_1s_x1_n1");
    EXPECT_EQ(top.w.total, 7);
    EXPECT_EQ(top.w.n, 3);
    // Arrival order does not matter (FAT keeps creation order: oldest first, the worst case for a top list).
    Win rev(3);
    for (int i = 6; i >= 0; --i)
        rev.add(Group::Sessions, night[i]);
    EXPECT_EQ(rev.names(), top.names());
    // Same key: the name decides.
    Win tie(2);
    tie.add(Group::Sessions, "213000_A_1s_x1_n1");
    tie.add(Group::Sessions, "213000_B_1s_x1_n1");
    tie.add(Group::Sessions, "213000_C_1s_x1_n1");
    EXPECT_EQ(tie.names(), "213000_C_1s_x1_n1,213000_B_1s_x1_n1");
    Win none(0);
    none.add(Group::Sessions, "213000_A_1s_x1_n1");
    EXPECT_EQ(none.w.n, 0);
    EXPECT_EQ(none.w.total, 1);
}

TEST(FilesTest, ListItems)
{
    uint32_t k = 0;
    EXPECT_TRUE(listItem(Group::Sessions, "213000_M42_20s_x2_n20", true, k));
    EXPECT_FALSE(listItem(Group::Sessions, "213000_M42_20s_x2_n20", false, k));  // a file in RAWS
    EXPECT_FALSE(listItem(Group::DarkRuns, "bad name", true, k));
    uint32_t kd = 0;  // a STACKED JPEG ranks as its RAWS folder would
    EXPECT_TRUE(listItem(Group::Stacked, "M42_20s_x2_n20_20261205213000.jpg", false, k));
    EXPECT_TRUE(listItem(Group::Sessions, "M42_20s_x2_n20_20261205213000", true, kd));
    EXPECT_EQ(k, kd);
    EXPECT_FALSE(listItem(Group::Stacked, "M42_20s_x2_n20_20261205213000.fits", false, k));
    EXPECT_FALSE(listItem(Group::Stacked, "x.jpg", true, k));
    EXPECT_TRUE(listItem(Group::Darks, "20s_x2.fits", false, k));
    EXPECT_FALSE(listItem(Group::Darks, "20s_x2.txt", false, k));  // a sidecar
    // Masters: shortest exposure first, then the lowest gain; other names last.
    Win d(10);
    for (const char *n : {"20s_x2.fits", "0.5s_x1.fits", "20s_x1.fits", "mine.fits", "5s_x16.fits", "50s_x1.fits"})
        d.add(Group::Darks, n, false);
    EXPECT_EQ(d.names(), "0.5s_x1.fits,5s_x16.fits,20s_x1.fits,20s_x2.fits,50s_x1.fits,mine.fits");
}

TEST(FilesTest, DarkKeyOrdersKeyedAndOldMasters)
{
    uint32_t k = 0;
    EXPECT_TRUE(listItem(Group::Darks, "20s_x4_b2ispB_notemp.fits", false, k));
    EXPECT_TRUE(listItem(Group::Darks, "20s_x4_b2ispB_t-5.fits", false, k));
    EXPECT_NE(k, 0u);
    // Bad suffixes are not ours: one token, three tokens, an empty token, another extension.
    for (const char *n : {"20s_x4_b2ispB.fits", "20s_x4_b2ispB_notemp_x.fits", "20s_x4__notemp.fits",
                          "20s_x4_b2ispB_.fits"})
    {
        EXPECT_TRUE(listItem(Group::Darks, n, false, k)) << n;  // still listed (any .fits), but at the end
        EXPECT_EQ(k, 0u) << n;
    }
    Win d(10);
    for (const char *n : {"20s_x2_b2ispB_notemp.fits", "0.5s_x1.fits", "20s_x1_b2ispB_notemp.fits", "mine.fits",
                          "5s_x16_b2ispB_notemp.fits", "20s_x1.fits"})
        d.add(Group::Darks, n, false);
    // Same order as before the keys; an old and a keyed master of one pair sit together.
    EXPECT_EQ(d.names(),
              "0.5s_x1.fits,5s_x16_b2ispB_notemp.fits,20s_x1_b2ispB_notemp.fits,20s_x1.fits,20s_x2_b2ispB_notemp.fits,"
              "mine.fits");
}

TEST(FilesTest, ImagesQueryIsStrict)
{
    ImagesQuery q{};
    ASSERT_TRUE(imagesQuery("", q));
    EXPECT_TRUE(q.nights);
    EXPECT_EQ(q.offset, 0);
    EXPECT_EQ(q.limit, kNightsDefault);
    EXPECT_EQ(q.per, kPerDefault);
    ASSERT_TRUE(imagesQuery(nullptr, q));
    EXPECT_TRUE(q.nights);
    ASSERT_TRUE(imagesQuery("offset=3&limit=5&per=10", q));
    EXPECT_EQ(q.offset, 3);
    EXPECT_EQ(q.limit, 5);
    EXPECT_EQ(q.per, 10);
    ASSERT_TRUE(imagesQuery("night=2026-12-05&group=sessions&offset=5", q));
    EXPECT_FALSE(q.nights);
    EXPECT_EQ(q.group, Group::Sessions);
    EXPECT_STREQ(q.night, "2026-12-05");
    EXPECT_EQ(q.offset, 5);
    EXPECT_EQ(q.limit, kGroupDefault);
    ASSERT_TRUE(imagesQuery("group=darkruns&night=2026-12-05", q));
    EXPECT_EQ(q.group, Group::DarkRuns);
    ASSERT_TRUE(imagesQuery("group=darks", q));
    EXPECT_EQ(q.group, Group::Darks);
    EXPECT_EQ(q.limit, kDarksDefault);
    EXPECT_STREQ(q.night, "");
    for (const char *bad :
         {"limit=0", "limit=6", "per=0", "per=11", "offset=-1", "offset=1x", "offset=", "offset", "offset=396&limit=5",
          "offset=99999", "offset=1&offset=2", "foo=1", "group=sessions", "night=2026-12-05", "group=x&night=2026-12-05",
          "group=darks&night=2026-12-05", "group=sessions&night=2026-13-05", "group=sessions&night=..%2F",
          "group=sessions&night=2026-12-05&per=2", "group=sessions&night=2026-12-05&limit=21", "group=darks&limit=21",
          "group=darks&offset=390&limit=20", "&", "offset=1&", "=1", "offset=%31",
          "group=shots&night=2026-12-05"})
        EXPECT_FALSE(imagesQuery(bad, q)) << bad;
    ASSERT_TRUE(imagesQuery("offset=395&limit=5", q));  // the window's last page
}

namespace
{
Item run(const char *name, int frames, bool jpg, bool fits, bool running = false)
{
    Item i{};
    std::snprintf(i.name, sizeof(i.name), "%s", name);
    i.frames  = frames;
    i.jpg     = jpg;
    i.fits    = fits;
    i.raws    = true;
    i.txt     = true;
    i.running = running;
    return i;
}
Item file(const char *name, uint32_t size, uint32_t time)
{
    Item i{};
    std::snprintf(i.name, sizeof(i.name), "%s", name);
    i.size = size;
    i.time = time;
    return i;
}
}  // namespace

TEST(FilesTest, NightsJson)
{
    auto p = std::make_unique<NightsPage>();
    *p     = NightsPage{};
    p->total  = 2;
    p->offset = 0;
    p->n      = 2;
    std::snprintf(p->nights[0].night, sizeof(p->nights[0].night), "NODATE");
    p->nights[0].sessions.total    = 1;
    p->nights[0].sessions.n        = 1;
    p->nights[0].sessions.items[0] = run("S0001_M42_20s_x2_n20", 3, false, false, true);
    std::snprintf(p->nights[1].night, sizeof(p->nights[1].night), "2026-12-05");
    p->nights[1].sessions.total    = 7;
    p->nights[1].sessions.n        = 1;
    p->nights[1].sessions.items[0] = run("023000_M42_20s_x2_n20", 20, true, true);
    p->nights[1].darkRuns.total    = 1;
    p->nights[1].darkRuns.n        = 1;
    p->nights[1].darkRuns.items[0] = run("oddname", 2, false, false);
    std::string out(4096, '\0');
    ASSERT_TRUE(nightsJson(*p, out.data(), out.size()));
    EXPECT_STREQ(out.c_str(),
                 R"({"total":2,"offset":0,"nights":[)"
                 R"({"night":"NODATE","sessions":{"total":1,"items":[{"name":"S0001_M42_20s_x2_n20","date":"","target":"M42",)"
                 R"("exp":20,"gain":2,"count":20,"stack":false,"fits":false,"raws":true,"txt":true,"running":true}]},)"
                 R"("darkruns":{"total":0,"items":[]}},)"
                 R"({"night":"2026-12-05","sessions":{"total":7,"items":[{"name":"023000_M42_20s_x2_n20",)"
                 R"("date":"20261206-023000","target":"M42","exp":20,"gain":2,"count":20,"stack":true,"fits":true,)"
                 R"("raws":true,"txt":true,"running":false}]},"darkruns":{"total":1,"items":[{"name":"oddname","date":"","target":"",)"
                 R"("exp":0,"gain":0,"count":0,"stack":false,"fits":false,"raws":true,"txt":true,"master":false,"running":false}]}}]})");
    EXPECT_FALSE(nightsJson(*p, out.data(), 100));
}

// The new names: the time comes from the name, NT reads back as no target, an Auto session says so, a dark run is DARK.
TEST(FilesTest, NightsJsonNewNames)
{
    auto p    = std::make_unique<NightsPage>();
    *p        = NightsPage{};
    p->total  = 2;
    p->n      = 2;
    std::snprintf(p->nights[0].night, sizeof(p->nights[0].night), "NODATE");
    p->nights[0].sessions.total    = 1;
    p->nights[0].sessions.n        = 1;
    p->nights[0].sessions.items[0] = run("NT_5s_x1_n10_S0003", 10, true, true);
    std::snprintf(p->nights[1].night, sizeof(p->nights[1].night), "2026-12-06");
    p->nights[1].sessions.total    = 2;
    p->nights[1].sessions.n        = 2;
    p->nights[1].sessions.items[0] = run("UMA_auto50s_x1_n20_20261207031233", 20, true, true);
    p->nights[1].sessions.items[1] = run("M42_0.5s_x4_n3_20261206213000", 3, false, false);
    p->nights[1].darkRuns.total    = 1;
    p->nights[1].darkRuns.n        = 1;
    p->nights[1].darkRuns.items[0] = run("DARK_20s_x2_n20_20261206230500", 20, false, false);
    p->nights[1].sessions.total    = 3;  // a STACKED JPEG alone (its RAWS folder deleted)
    p->nights[1].sessions.n        = 3;
    p->nights[1].sessions.items[2] = run("NT_1s_x1_n1_20261206220000", 0, true, false);
    p->nights[1].sessions.items[2].raws = false;
    p->nights[1].sessions.items[2].txt  = false;
    std::string out(4096, '\0');
    ASSERT_TRUE(nightsJson(*p, out.data(), out.size()));
    EXPECT_NE(out.find(R"({"name":"NT_5s_x1_n10_S0003","date":"","target":"","exp":5,"gain":1,"count":10,"stack":true,)"),
              std::string::npos)
        << out;
    EXPECT_NE(out.find(R"({"name":"UMA_auto50s_x1_n20_20261207031233","date":"20261207-031233","target":"UMA","exp":50,)"
                       R"("auto":true,"gain":1,"count":20,"stack":true,"fits":true,"raws":true,"txt":true,"running":false})"),
              std::string::npos)
        << out;
    EXPECT_NE(out.find(R"({"name":"M42_0.5s_x4_n3_20261206213000","date":"20261206-213000","target":"M42","exp":0.5,"gain":4,)"),
              std::string::npos)
        << out;
    EXPECT_NE(out.find(R"({"name":"DARK_20s_x2_n20_20261206230500","date":"20261206-230500","target":"DARK",)"),
              std::string::npos)
        << out;
    EXPECT_NE(out.find(R"({"name":"NT_1s_x1_n1_20261206220000","date":"20261206-220000","target":"","exp":1,"gain":1,)"
                       R"("count":1,"stack":true,"fits":false,"raws":false,"txt":false,"running":false})"),
              std::string::npos)
        << out;
}

// Folders list newest first by their time, either form; the old and the new may share a night.
TEST(FilesTest, ListItemOrdersNewAndOldRuns)
{
    uint32_t a = 0, b = 0, c = 0, d = 0;
    ASSERT_TRUE(listItem(Group::Sessions, "M42_20s_x2_n20_20261205213000", true, a));
    ASSERT_TRUE(listItem(Group::Sessions, "ZZZ_20s_x2_n20_20261206023000", true, b));
    ASSERT_TRUE(listItem(Group::Sessions, "213000_M42_20s_x2_n20", true, c));
    ASSERT_TRUE(listItem(Group::Sessions, "S0009_M42_20s_x2_n20", true, d));
    EXPECT_GT(b, a);
    EXPECT_GT(a, c);  // a new name is always newer than an old one
    EXPECT_GT(c, d);
}

// The largest page the query allows, of the longest names, fits the route's buffer.
TEST(FilesTest, NightsJsonWorstCaseFits)
{
    auto p    = std::make_unique<NightsPage>();
    *p        = NightsPage{};
    p->total  = 99999;
    p->offset = 99999;
    p->n      = kNightsMax;
    const std::string longName(kNameMax, 'a');
    for (int i = 0; i < kNightsMax; ++i)
    {
        std::snprintf(p->nights[i].night, sizeof(p->nights[i].night), "2026-12-05");
        for (GroupPage *g : {&p->nights[i].sessions, &p->nights[i].darkRuns})
        {
            g->total = 99999;
            g->n     = kPerMax;
            for (int k = 0; k < kPerMax; ++k)
            {
                g->items[k]         = run(longName.c_str(), 999, true, true, false);
                g->items[k].size    = 4000000000u;
                g->items[k].time    = 4000000000u;
            }
        }
    }
    // A leaf of ours with the longest parts, so date/target/exp are filled too.
    p->nights[0].sessions.items[0] = run("235959_ABCDEFGHIJKLMNOP_12.345s_x16_n999-99", 999, true, true);
    std::string out(kImagesOutMax, '\0');
    EXPECT_TRUE(nightsJson(*p, out.data(), out.size()));
}

TEST(FilesTest, GroupJson)
{
    GroupPage g{};
    g.total    = 7;
    g.n        = 1;
    g.items[0] = run("213000_M42_20s_x2_n20", 20, true, false);
    ImagesQuery q{};
    ASSERT_TRUE(imagesQuery("night=2026-12-05&group=sessions&offset=5", q));
    char out[1024];
    ASSERT_TRUE(groupJson(q, g, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"night":"2026-12-05","group":"sessions","total":7,"offset":5,"items":[{"name":"213000_M42_20s_x2_n20",)"
                      R"("date":"20261205-213000","target":"M42","exp":20,"gain":2,"count":20,"stack":true,)"
                      R"("fits":false,"raws":true,"txt":true,"running":false}]})");
    ASSERT_TRUE(imagesQuery("group=darks", q));
    g.total    = 1;
    g.items[0] = file("20s_x2.fits", 10, 20);
    ASSERT_TRUE(groupJson(q, g, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"group":"darks","total":1,"offset":0,"items":[{"name":"20s_x2.fits","size":10,"time":20}]})");
    // The largest group page of the longest names fits too.
    g.n = kGroupMax;
    for (int k = 0; k < kGroupMax; ++k)
        g.items[k] = run(std::string(kNameMax, 'a').c_str(), 999, true, true);
    ASSERT_TRUE(imagesQuery("night=2026-12-05&group=darkruns&offset=380&limit=20", q));
    std::string big(kImagesOutMax, '\0');
    EXPECT_TRUE(groupJson(q, g, big.data(), big.size()));
    EXPECT_FALSE(groupJson(q, g, out, sizeof(out)));
}


// OAFE/DARKS/RUNS and its run folders are reachable; the masters' folder never is a deletable run folder, and a dark
// run's own FITS is no master (its .txt, the bias a re-stack reads, never goes with it).
TEST(FilesTest, DarkRunsBesideTheMasters)
{
    const char *rd = "OAFE/DARKS/RUNS/DARK_20s_x2_n20_20261206023000";
    EXPECT_TRUE(dirOk("OAFE/DARKS/RUNS"));
    EXPECT_TRUE(dirOk(rd));
    for (const char *d : {"OAFE/DARKS/RUNS/a/b", "OAFE/DARKS/RUNS/", "OAFE/DARKS/RUNSX", "OAFE/DARKS/x/y"})
        EXPECT_FALSE(dirOk(d)) << d;
    EXPECT_TRUE(sessionDirOk(rd));
    for (const char *d : {"OAFE/DARKS", "OAFE/DARKS/RUNS", "OAFE/DARKS/RUNS/a/b", "OAFE/DARKS/20s_x2.fits"})
        EXPECT_FALSE(sessionDirOk(d)) << d;
    EXPECT_TRUE(fileOk((std::string(rd) + "/DARK_20s_x2_n20_20261206023000_001.fits").c_str()));
    EXPECT_TRUE(fileOk(rd));  // a delete names the run folder
    char out[kPathMax + 1];
    EXPECT_FALSE(masterSidecar((std::string(rd) + "/DARK_20s_x2_n20_20261206023000.fits").c_str(), out, sizeof(out)));
    EXPECT_FALSE(masterSidecar("OAFE/DARKS/RUNS/x.fits", out, sizeof(out)));
    // A stack holds the masters, not the other dark runs; its own run folder stays held.
    Writers w{rd, false, true, false, false};
    EXPECT_TRUE(beingWritten("OAFE/DARKS", w));
    EXPECT_TRUE(beingWritten("OAFE/DARKS/20s_x2.fits", w));
    EXPECT_TRUE(beingWritten(rd, w));
    EXPECT_TRUE(beingWritten((std::string(rd) + "/DARK_20s_x2_n20_20261206023000.jpg").c_str(), w));
    EXPECT_FALSE(beingWritten("OAFE/DARKS/RUNS", w));
    EXPECT_FALSE(beingWritten("OAFE/DARKS/RUNS/DARK_10s_x2_n20_20261206013000", w));
    w.runDir = "OAFE/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n20_20261205213000";
    EXPECT_FALSE(beingWritten(rd, w));

    ImagesQuery q{};
    ASSERT_TRUE(imagesQuery("group=darkruns", q));
    EXPECT_FALSE(q.nights);
    EXPECT_EQ(q.group, Group::DarkRuns);
    EXPECT_STREQ(q.night, "");
    EXPECT_EQ(q.limit, kGroupDefault);
    ASSERT_TRUE(imagesQuery("group=darkruns&offset=5&limit=20", q));
    for (const char *bad : {"group=darkruns&night=2026-13-05", "group=darkruns&per=2", "group=darkruns&limit=21"})
        EXPECT_FALSE(imagesQuery(bad, q)) << bad;

    GroupPage g{};
    g.total    = 1;
    g.n        = 1;
    g.items[0] = run("DARK_20s_x2_n20_20261206023000", 20, true, false);
    g.items[0].master = true;
    ASSERT_TRUE(imagesQuery("group=darkruns", q));
    std::string body(2048, '\0');
    ASSERT_TRUE(groupJson(q, g, body.data(), body.size()));
    EXPECT_STREQ(body.c_str(),
                 R"({"group":"darkruns","total":1,"offset":0,"items":[{"name":"DARK_20s_x2_n20_20261206023000",)"
                 R"("date":"20261206-023000","target":"DARK","exp":20,"gain":2,"count":20,"stack":true,"fits":false,)"
                 R"("raws":true,"txt":true,"master":true,"running":false}]})");
}

// ---- Sky test runs (GET /api/images?group=bench) ----
TEST(FilesBenchTest, QueryParse)
{
    ImagesQuery q{};
    ASSERT_TRUE(imagesQuery("group=bench", q));
    EXPECT_FALSE(q.nights);
    EXPECT_EQ(q.group, Group::Bench);
    EXPECT_STREQ(q.night, "");
    EXPECT_EQ(q.offset, 0);
    EXPECT_EQ(q.limit, kGroupDefault);
    ASSERT_TRUE(imagesQuery("group=bench&offset=7&limit=20", q));
    EXPECT_EQ(q.offset, 7);
    EXPECT_EQ(q.limit, 20);
    for (const char *bad : {"group=bench&limit=0", "group=bench&limit=21", "group=bench&night=2026-12-05",
                            "group=bench&per=2", "group=bench&offset=390&limit=20", "group=bench&offset=x",
                            "group=bench&group=bench", "group=Bench"})
        EXPECT_FALSE(imagesQuery(bad, q)) << bad;
}

TEST(FilesBenchTest, FolderFilter)
{
    uint32_t key = 0;
    EXPECT_TRUE(listItem(Group::Bench, "BENCH-NPS1_10s_x2_n10_20261205213000", true, key));
    EXPECT_GT(key, 0u);
    EXPECT_TRUE(listItem(Group::Bench, "BENCH-NPS1_10s_x2_n10_20261205213000-2", true, key));
    EXPECT_FALSE(listItem(Group::Bench, "BENCH-NPS1_10s_x2_n10_20261205213000", false, key));  // a file
    EXPECT_FALSE(listItem(Group::Bench, "DARK_10s_x2_n10_20261205213000", true, key));
    EXPECT_FALSE(listItem(Group::Bench, "M42_10s_x2_n10_20261205213000", true, key));
    EXPECT_FALSE(listItem(Group::Bench, "NT_10s_x2_n10_20261205213000", true, key));
    EXPECT_FALSE(listItem(Group::Bench, "oddname", true, key));
    EXPECT_FALSE(listItem(Group::Bench, "BENCH_10s_x2_n10_20261205213000", true, key));  // no dash: a user's target
}

TEST(FilesBenchTest, OrderAcrossNights)
{
    // Entries "<night>/<leaf>" of two nights, in the arrival order a walk gives; newest first by the UTC in the name.
    const struct
    {
        const char *night, *leaf;
    } runs[] = {{"2026-12-05", "BENCH-NPS1_10s_x2_n10_20261205213000"},
                {"2026-12-06", "BENCH-NPS1_10s_x2_n10_20261206230000"},
                {"2026-12-05", "BENCH-NPS1_10s_x4_n10_20261205230000"},
                {"2026-12-06", "BENCH-NPS1_10s_x2_n10_20261207010000"}};
    std::vector<Ranked> store(8);
    Window w;
    w.reset(store.data(), 8);
    for (const auto &r : runs)
    {
        char e[kNameMax + 1];
        uint32_t key = 0;
        ASSERT_TRUE(listItem(Group::Bench, r.leaf, true, key));
        ASSERT_TRUE(benchEntry(r.night, r.leaf, e, sizeof(e)));
        w.add(key, e, true, 0, 0);
    }
    w.sort();
    ASSERT_EQ(w.n, 4);
    const int want[] = {3, 1, 2, 0};
    for (int i = 0; i < 4; ++i)
    {
        char night[bridge::nights::kNightMax], leaf[kNameMax + 1];
        ASSERT_TRUE(benchEntrySplit(w.e[i].name, night, leaf));
        EXPECT_STREQ(night, runs[want[i]].night);
        EXPECT_STREQ(leaf, runs[want[i]].leaf);
    }
    char n[bridge::nights::kNightMax], l[kNameMax + 1];
    EXPECT_FALSE(benchEntrySplit("noslash", n, l));
    EXPECT_FALSE(benchEntrySplit("/leaf", n, l));
    EXPECT_FALSE(benchEntrySplit("2026-12-05/", n, l));
    EXPECT_FALSE(benchEntrySplit("2026-12-05-long/leaf", n, l));
}

TEST(FilesBenchTest, ResultLineAndOptics)
{
    BenchResult r{};
    const char *line = "bench result: stars=42 fwhm=3.25 fwhmpx=- bg=101.5 noise=4.2 snr=-1.5e1 lim=60 limmag=17.2 "
                       "sqm=20.4 limz=17.33 sqmz=20.53 am=1.52 meas=oafe-measure 1\n";
    ASSERT_TRUE(parseBenchResult(line, r));
    EXPECT_TRUE(r.has[0]);
    EXPECT_DOUBLE_EQ(r.v[0], 42);
    EXPECT_FALSE(r.has[2]);
    EXPECT_DOUBLE_EQ(r.v[5], -15);
    EXPECT_DOUBLE_EQ(r.v[7], 17.2);
    EXPECT_DOUBLE_EQ(r.v[bridge::kMeasAm], 1.52);
    // The last well-formed line wins; a bad one later never replaces it; the start line of a test is not a result.
    std::string text = std::string("bench: test=short try=1 pair=1/1 loc=off field=NPS1 campos=eyepiece end=ok\n") + line +
                       "bench result: stars=7 fwhm=nan fwhmpx=1 bg=1 noise=1 snr=1 lim=1 limmag=1\n"
                       "bench result: stars=9 fwhm=1 fwhmpx=1 bg=1 noise=1 snr=1 lim=1\n"
                       "bench result: stars=9 fwhm=1 fwhmpx=1 bg=1 noise=1 snr=1 lim=1 limmag=1\n"  // no zenith keys
                       "bench result: stars=9x fwhm=1 fwhmpx=1 bg=1 noise=1 snr=1 lim=1 limmag=1\n"
                       "bench result: stars=9 stars=9 fwhm=1 fwhmpx=1 bg=1 noise=1 snr=1 lim=1 limmag=1\n";
    BenchResult r2{};
    ASSERT_TRUE(parseBenchResult(text.c_str(), r2));
    EXPECT_DOUBLE_EQ(r2.v[0], 42);
    EXPECT_FALSE(parseBenchResult("stars=1\nbench: test=short\n", r2));
    EXPECT_FALSE(parseBenchResult("", r2));
    // Newer wins when valid; an unknown key and CRLF are fine.
    ASSERT_TRUE(parseBenchResult((text + "bench result: stars=5 fwhm=1 fwhmpx=1 bg=1 noise=1 snr=1 lim=1 limmag=- "
                                       "sqm=- limz=- sqmz=- am=- x=1\r\n").c_str(), r2));
    EXPECT_DOUBLE_EQ(r2.v[0], 5);
    EXPECT_FALSE(r2.has[7]);

    char o[kBenchOpticsMax];
    benchOptics("mode=x\noptics=Finder, eyepiece 25 mm\nlink=1\n", o, sizeof(o));
    EXPECT_STREQ(o, "Finder, eyepiece 25 mm");
    benchOptics("mode=x\n", o, sizeof(o));
    EXPECT_STREQ(o, "");
    char small[8];
    benchOptics("optics=0123456789\n", small, sizeof(small));
    EXPECT_STREQ(small, "0123456");
}

namespace
{
BenchItem benchItem(BenchEnd end, bool result, bool stack)
{
    BenchItem b{};
    std::snprintf(b.night, sizeof(b.night), "2026-12-05");
    std::snprintf(b.id, sizeof(b.id), "BENCH-NPS1_10s_x2_n10_20261205213000");
    b.info.end = end;
    b.result   = result;
    b.stack    = stack;
    for (int k = 0; k < kBenchKeys; ++k)
        b.meas.has[k] = k != 2, b.meas.v[k] = k + 0.5;
    return b;
}
}  // namespace

TEST(FilesBenchTest, UnmeasuredRule)
{
    EXPECT_TRUE(benchUnmeasured(benchItem(BenchEnd::Ok, false, true)));
    EXPECT_TRUE(benchUnmeasured(benchItem(BenchEnd::Tracking, false, true)));
    EXPECT_FALSE(benchUnmeasured(benchItem(BenchEnd::Ok, true, true)));    // measured
    EXPECT_FALSE(benchUnmeasured(benchItem(BenchEnd::Ok, false, false)));  // no stack
    for (BenchEnd e : {BenchEnd::Cancel, BenchEnd::Error, BenchEnd::Run, BenchEnd::Retried})
        EXPECT_FALSE(benchUnmeasured(benchItem(e, false, true)));
}

TEST(FilesBenchTest, Json)
{
    ImagesQuery q{};
    ASSERT_TRUE(imagesQuery("group=bench&offset=5", q));
    auto p     = std::make_unique<BenchPage>();
    p->total   = 7;
    p->n       = 2;
    p->items[0] = benchItem(BenchEnd::Ok, true, true);
    std::snprintf(p->items[0].optics, sizeof(p->items[0].optics), "Finder \"x\" \\ 25 mm\tok");
    p->items[1] = benchItem(BenchEnd::Cancel, false, false);
    p->items[1].info.test = BenchTest::Long;
    p->items[1].info.n    = 6;
    p->items[1].info.pair = 2;
    p->items[1].info.loc  = kLocExact;
    p->items[1].info.finder = true;
    std::string body(4096, '\0');
    ASSERT_TRUE(benchJson(q, *p, body.data(), body.size()));
    EXPECT_STREQ(body.c_str(),
                 R"({"group":"bench","total":7,"offset":5,"items":[{"night":"2026-12-05",)"
                 R"("id":"BENCH-NPS1_10s_x2_n10_20261205213000","bench":{"test":"short","try":1,"pair":1,"n":1,)"
                 R"("loc":"off","campos":"eyepiece","end":"ok","ver":1},"stack":true,"result":{"stars":0.5,"fwhm":1.5,)"
                 R"("fwhmpx":null,"bg":3.5,"noise":4.5,"snr":5.5,"lim":6.5,"limmag":7.5,"sqm":8.5,"limz":9.5,)"
                 R"("sqmz":10.5,"am":11.5},"unmeasured":false,)"
                 R"("optics":"Finder \"x\" \\ 25 mm ok"},{"night":"2026-12-05",)"
                 R"("id":"BENCH-NPS1_10s_x2_n10_20261205213000","bench":{"test":"long","try":1,"pair":2,"n":6,)"
                 R"("loc":"exact","campos":"finder","end":"cancel","ver":1},"stack":false,"result":null,"unmeasured":false,)"
                 R"("optics":""}]})");
    // The worst page (20 runs, longest labels, every escape doubling) fits the Images body.
    p->n = kGroupMax;
    for (int i = 0; i < kGroupMax; ++i)
    {
        p->items[i] = benchItem(BenchEnd::Ok, true, true);
        std::memset(p->items[i].optics, '"', kBenchOpticsMax - 1);
    }
    std::string big(kImagesOutMax, '\0');
    EXPECT_TRUE(benchJson(q, *p, big.data(), big.size()));
}
