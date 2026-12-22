#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>

#include "core/Fits.hpp"
#include "core/Nights.hpp"
#include "core/SdCheck.hpp"

using namespace iris::sdcheck;

namespace
{
// An in-memory card: path -> kind. Parents are not enforced except where the tests need them (makeDir, list).
class FakeFs : public Fs
{
  public:
    std::map<std::string, Kind> nodes;
    std::map<std::string, bool> failMkdir, failRemove, failList;
    bool failWrite = false;
    std::map<std::string, std::string> text;  // what writeFile wrote
    int removes = 0;

    void file(const std::string &p) { nodes[p] = Kind::File; }
    void dir(const std::string &p) { nodes[p] = Kind::Dir; }
    Kind kind(const std::string &p) override
    {
        auto it = nodes.find(p);
        return it == nodes.end() ? Kind::None : it->second;
    }
    bool makeDir(const std::string &p) override
    {
        if (failMkdir[p] || kind(p) != Kind::None)
            return false;
        nodes[p] = Kind::Dir;
        return true;
    }
    bool failRename = false;
    bool rename(const std::string &a, const std::string &b) override
    {
        if (failRename || kind(a) != Kind::File || kind(b) != Kind::None)
            return false;  // FatFs refuses an existing destination (the check renames only the catalog's own file)
        nodes.erase(a);
        nodes[b] = Kind::File;
        return true;
    }
    bool remove(const std::string &p) override
    {
        if (failRemove[p] || kind(p) != Kind::File)
            return false;
        nodes.erase(p);
        ++removes;
        return true;
    }
    bool list(const std::string &d, std::vector<Entry> &out) override
    {
        if (failList[d] || kind(d) != Kind::Dir)
            return false;
        const std::string pre = d + "/";
        for (const auto &n : nodes)
            if (n.first.compare(0, pre.size(), pre) == 0 && n.first.find('/', pre.size()) == std::string::npos)
                out.push_back({n.first.substr(pre.size()), n.second == Kind::Dir});
        return true;
    }
    std::map<std::string, std::string> heads;  // a file's first bytes, and its size in sizes
    std::map<std::string, long> sizes;
    long head(const std::string &p, char *buf, size_t n) override
    {
        if (kind(p) != Kind::File || !sizes.count(p))
            return -1;
        std::memset(buf, 0, n);
        std::memcpy(buf, heads[p].data(), heads[p].size() < n ? heads[p].size() : n);
        return sizes[p];
    }
    bool writeFile(const std::string &p, const char *t) override
    {
        const auto slash = p.rfind('/');
        if (failWrite || kind(p) == Kind::Dir || kind(p.substr(0, slash)) != Kind::Dir)
            return false;
        nodes[p] = Kind::File;
        text[p]  = t;
        return true;
    }
};

const char *const kTree[] = {"/sd/OAC",          "/sd/OAC/NIGHTS",   "/sd/OAC/DARKS", "/sd/OAC/CATALOG",
                             "/sd/OAC/FIRMWARE", "/sd/OAC/BACKUP",   "/sd/OAC/LOGS"};
const std::string kN5     = "/sd/OAC/NIGHTS/2026-12-05";
const std::string kLayout = std::string("/sd") + kMarker;

void fullTree(FakeFs &fs)
{
    for (const char *d : kTree)
        fs.dir(d);
}

void marked(FakeFs &fs)
{
    fullTree(fs);
    fs.file(kLayout);
}

std::string json(const Report &r)
{
    char out[1024];
    return reportJson(r, out, sizeof(out)) ? std::string(out) : std::string("<no fit>");
}

// A card holding only what Iris makes.
void oursOnly(FakeFs &fs)
{
    fullTree(fs);
    const std::string b = "M42_20s_x2_n20_20261205213000", run = kN5 + "/RAWS/" + b;
    for (const std::string &d : {kN5, kN5 + "/RAWS", kN5 + "/STACKED", kN5 + "/DARKRUNS", run,
                                 kN5 + "/DARKRUNS/DARK_20s_x2_n20_20261205230000", std::string("/sd/OAC/NIGHTS/NODATE")})
        fs.dir(d);
    fs.file(run + "/" + b + "_001.fits");
    fs.file(run + "/" + b + ".txt");
    fs.file(kN5 + "/STACKED/" + b + ".jpg");
    fs.dir(run + "-2");  // a repeated name's clash suffix (nights::newRunDir)
    fs.file(kN5 + "/STACKED/" + b + "-2.jpg");
    fs.file(kN5 + "/STACKED/m31_5s_x1_n3_20261205220000.JPG");  // FAT may hand names back in another case
    fs.file("/sd/OAC/DARKS/20s_x2.fits");
    fs.file("/sd/OAC/DARKS/20s_x2.txt");
    fs.file("/sd/OAC/CATALOG/stars.bin");
    fs.file("/sd/OAC/CATALOG/objects.bin.sha256");
    fs.file("/sd/OAC/FIRMWARE/motus-robin_e3-firmware.bin");
    fs.file("/sd/OAC/BACKUP/settings-20261205.txt");
    fs.file("/sd/OAC/LOGS/TEMP_20261205.csv");
    fs.file("/sd/OAC/boot-check.txt");
    fs.file("/sd/DCIM/IMG_0001.jpg");  // outside /OAC: never looked at
    fs.dir("/sd/OAE");   // the folders of earlier names: foreign like any other, never renamed or looked at
    fs.dir("/sd/OAFE");
}
}  // namespace

TEST(SdCheckTest, EmptyCardGetsTheWholeTreeAndTheMarker)
{
    FakeFs fs;
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.created, 7);
    EXPECT_EQ(r.errors, 0);
    EXPECT_TRUE(r.marked);
    EXPECT_FALSE(r.unknown);
    for (const char *d : kTree)
        EXPECT_EQ(fs.kind(d), Kind::Dir) << d;
    EXPECT_EQ(fs.kind(kLayout), Kind::File);
    EXPECT_EQ(fs.text[kLayout], kMarkerText);
    EXPECT_EQ(json(r), R"({"state":"repaired","created":7,"removed":0,"restored":false,"unstacked":0,"errors":0,)"
                       R"("strangers":0,"sessions":[],"foreign":[]})");
}

// A card with only Iris's files and no marker (from before the marker) gets the marker, nothing else changes; with
// the marker, nothing at all.
TEST(SdCheckTest, OursOnlyIsMarkedAndLeftAlone)
{
    FakeFs fs;
    oursOnly(fs);
    auto before = fs.nodes;
    Report r    = check(fs, "/sd");
    EXPECT_FALSE(r.unknown);
    EXPECT_TRUE(r.marked);
    EXPECT_EQ(r.created + r.removed + r.errors + r.strangers, 0);
    before[kLayout] = Kind::File;
    EXPECT_EQ(fs.nodes, before);
    r = check(fs, "/sd");
    EXPECT_FALSE(r.marked);
    EXPECT_EQ(fs.nodes, before);
    EXPECT_NE(json(r).find(R"("state":"ok")"), std::string::npos);
}

// A night's zenith sky log (m27, Measure sky) is Iris's own.
TEST(SdCheckTest, NightSkyLogIsOurs)
{
    FakeFs fs;
    oursOnly(fs);
    fs.file(kN5 + "/SKY.txt");
    fs.file(kN5 + "/MOUNT.txt");
    const Report r = check(fs, "/sd");
    EXPECT_FALSE(r.unknown);
    EXPECT_EQ(r.strangers, 0);
    EXPECT_EQ(fs.kind(kN5 + "/SKY.txt"), Kind::File);
}

// A keyed master, its text and a cut master's .part in DARKS are Iris's own: no stranger, the card is not unknown.
TEST(SdCheckTest, KeyedMasterAndItsPartAreOurs)
{
    FakeFs fs;
    oursOnly(fs);
    fs.file("/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits");
    fs.file("/sd/OAC/DARKS/20s_x4_b2ispB_notemp.txt");
    fs.file("/sd/OAC/DARKS/10s_x2_b2ispB_notemp.fits.part");
    fs.sizes["/sd/OAC/DARKS/10s_x2_b2ispB_notemp.fits.part"] = 100;  // readable, cut short
    const Report r = check(fs, "/sd");
    EXPECT_FALSE(r.unknown);
    EXPECT_EQ(r.strangers, 0);
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits"), Kind::File);
}

// A power cut between the old master's removal and the part's rename: the whole part (its header's own size) is put
// back; a short one, or one beside a master that is still there, is removed.
TEST(SdCheckTest, MasterPartIsRestoredOnlyWhenWholeAndAlone)
{
    char hdr[iris::kFitsBlock];
    iris::FitsHeader h{-32, 100, 50, 20, 4, nullptr, "DARK", "BGGR", "DARK", 30, nullptr, "t", nullptr, nullptr, 0};
    ASSERT_EQ(iris::fitsHeader(h, hdr, sizeof(hdr)), iris::kFitsBlock);
    const long whole = static_cast<long>(iris::kFitsBlock) + 20160;  // 100 x 50 x 4 = 20000, padded to 7 blocks
    FakeFs fs;
    oursOnly(fs);
    auto part = [&](const char *name, long size) {
        const std::string p = std::string("/sd/OAC/DARKS/") + name;
        fs.file(p);
        fs.heads[p] = std::string(hdr, sizeof(hdr));
        fs.sizes[p] = size;
    };
    part("20s_x4_b2ispB_notemp.fits.part", whole);       // restored: no master
    part("10s_x4_b2ispB_notemp.fits.part", whole - 2880);  // cut short: removed
    part("10s_x2_b2ispB_notemp.fits.part", whole);       // the old master is still there: removed
    fs.file("/sd/OAC/DARKS/10s_x2_b2ispB_notemp.fits");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_TRUE(r.restored);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits.part"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/10s_x4_b2ispB_notemp.fits"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/10s_x4_b2ispB_notemp.fits.part"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/10s_x2_b2ispB_notemp.fits.part"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/10s_x2_b2ispB_notemp.fits"), Kind::File);
    EXPECT_EQ(r.removed, 2);
}

// A header whose size is not a number (NAXIS1 = nan) is not a whole master: the part is removed, never cast to a size.
TEST(SdCheckTest, MasterPartWithNanSizeIsRemoved)
{
    char hdr[iris::kFitsBlock];
    iris::FitsHeader h{-32, 100, 50, 20, 4, nullptr, "DARK", "BGGR", "DARK", 30, nullptr, "t", nullptr, nullptr, 0};
    ASSERT_EQ(iris::fitsHeader(h, hdr, sizeof(hdr)), iris::kFitsBlock);
    std::string head(hdr, sizeof(hdr));
    const size_t at = head.find("NAXIS1  =");
    ASSERT_NE(at, std::string::npos);
    head.replace(at + 10, 20, "                 nan");
    FakeFs fs;
    oursOnly(fs);
    const std::string p = "/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits.part";
    fs.file(p);
    fs.heads[p] = head;
    fs.sizes[p] = static_cast<long>(iris::kFitsBlock) + 20160;
    const Report r = check(fs, "/sd");
    EXPECT_FALSE(r.restored);
    EXPECT_EQ(fs.kind(p), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits"), Kind::None);
}

// An older layout (v0.21.0's SESSIONS, the RAW / STACK / DARK folders before the nights tree): unknown, nothing written,
// not even the folders; the report names the first entries.
TEST(SdCheckTest, OlderLayoutIsUnknownAndNothingIsWritten)
{
    FakeFs fs;
    fs.dir("/sd/OAC");
    fs.dir("/sd/OAC/RAW");
    fs.dir("/sd/OAC/RAW/20261129-210304_M42_20s_x20");
    fs.file("/sd/OAC/RAW/20261129-210304_M42_20s_x20/stack.part");  // never removed while unknown
    fs.dir("/sd/OAC/NIGHTS");
    fs.dir(kN5);
    fs.dir(kN5 + "/SESSIONS");
    fs.dir(kN5 + "/SESSIONS/213000_M42_20s_x2_n20");
    fs.file("/sd/OAC/CATALOG.part");
    const auto before = fs.nodes;
    const Report r    = check(fs, "/sd");
    EXPECT_TRUE(r.unknown);
    EXPECT_EQ(r.strangers, 3);
    EXPECT_EQ(fs.nodes, before);
    EXPECT_EQ(fs.removes, 0);
    EXPECT_EQ(r.created, 0);
    EXPECT_NE(json(r).find(R"("state":"unknown")"), std::string::npos) << json(r);
    EXPECT_NE(json(r).find(R"("foreign":["OAC/CATALOG.part","OAC/NIGHTS/2026-12-05/SESSIONS","OAC/RAW"])"),
              std::string::npos)
        << json(r);
    EXPECT_NE(reportText(r, "0.21.1").find("nothing written until Format or Use anyway"), std::string::npos);
}

// Each of these alone makes the layout unknown.
TEST(SdCheckTest, AnythingIrisDoesNotMakeIsAStranger)
{
    const struct
    {
        const char *path;
        bool dir;
    } cases[] = {
        {"/sd/OAC/notes.txt", false},
        {"/sd/OAC/STACK", true},
        {"/sd/OAC/NIGHTS/somefolder", true},
        {"/sd/OAC/NIGHTS/2026-13-01", true},
        {"/sd/OAC/NIGHTS/x.txt", false},
        {"/sd/OAC/NIGHTS/2026-12-05/SESSIONS", true},
        {"/sd/OAC/NIGHTS/2026-12-05/readme.txt", false},
        {"/sd/OAC/NIGHTS/2026-12-05/STACKED/M42_20s_x2_n20_20261205213000.png", false},
        {"/sd/OAC/NIGHTS/2026-12-05/STACKED/holiday.jpg", false},
        {"/sd/OAC/NIGHTS/2026-12-05/STACKED/sub", true},
        {"/sd/OAC/NIGHTS/2026-12-05/RAWS/myfolder", true},
        {"/sd/OAC/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n20_20261205213000.fits", false},
        {"/sd/OAC/NIGHTS/2026-12-05/DARKRUNS/darks", true},
        {"/sd/OAC/NIGHTS/2026-12-05/SHOTS", true},  // an older Iris's single shots: shots are sessions now
        {"/sd/OAC/NIGHTS/2026-12-05/SKY.txt", true},  // the zenith sky log is a file, never a folder
        {"/sd/OAC/NIGHTS/2026-12-05/MOUNT.txt", true},  // as the load check's log
        {"/sd/OAC/NIGHTS/2026-12-05/RAWS/SKY.txt", false},  // only beside the night's folders
        {"/sd/OAC/DARKS/sub", true},
        {"/sd/OAC/DARKS/x.png", false},
        {"/sd/OAC/CATALOG/sub", true},
        {"/sd/OAC/FIRMWARE/old", true},
        {"/sd/OAC/BACKUP/old", true},
        {"/sd/OAC/LOGS/old", true},
    };
    for (const auto &c : cases)
    {
        FakeFs fs;
        oursOnly(fs);
        for (std::string p = c.path; (p = p.substr(0, p.rfind('/'))).size() > 3;)  // its parents
            if (fs.kind(p) == Kind::None)
                fs.dir(p);
        c.dir ? fs.dir(c.path) : fs.file(c.path);
        const Report r = check(fs, "/sd");
        EXPECT_TRUE(r.unknown) << c.path;
        EXPECT_EQ(r.strangers, 1) << c.path;
        ASSERT_EQ(r.foreign.size(), 1u) << c.path;
        EXPECT_EQ("/sd/" + r.foreign[0], c.path);
        EXPECT_EQ(fs.kind(kLayout), Kind::None) << c.path;
    }
}

// Use anyway: the marker, then the next check takes the card as Iris's (its folders made) and never touches or
// reports the unknown entries again.
TEST(SdCheckTest, UseAnywayWritesTheMarker)
{
    FakeFs fs;
    fs.dir("/sd/OAC");
    fs.dir("/sd/OAC/RAW");
    fs.file("/sd/OAC/RAW/x.part");
    ASSERT_TRUE(check(fs, "/sd").unknown);
    Report r = check(fs, "/sd", true);
    EXPECT_EQ(fs.text[kLayout], kMarkerText);
    EXPECT_FALSE(r.unknown);
    EXPECT_TRUE(r.marked);
    EXPECT_EQ(r.created, 6);
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.kind("/sd/OAC/RAW/x.part"), Kind::File);  // not one of the folders it cleans
    const auto after = fs.nodes;
    r                = check(fs, "/sd");
    EXPECT_EQ(fs.nodes, after);
    EXPECT_NE(json(r).find(R"("state":"ok")"), std::string::npos);
    r = check(fs, "/sd", true);  // again: nothing to do
    EXPECT_EQ(fs.nodes, after);
}

// A marker that cannot be written: Use anyway leaves the card unknown and writes nothing else; an empty card gets its
// folders but says so. GET /api/sd carries "error":"marker" for the page.
TEST(SdCheckTest, MarkerThatCannotBeWrittenIsReported)
{
    FakeFs fs;
    fs.dir("/sd/OAC");
    fs.dir("/sd/OAC/RAW");
    fs.failWrite = true;
    const auto before = fs.nodes;
    Report r          = check(fs, "/sd", true);
    EXPECT_TRUE(r.unknown);
    EXPECT_TRUE(r.markerFailed);
    EXPECT_EQ(fs.nodes, before);
    EXPECT_NE(json(r).find(R"({"state":"unknown","error":"marker",)"), std::string::npos) << json(r);
    FakeFs empty;
    empty.failWrite = true;
    r               = check(empty, "/sd");
    EXPECT_FALSE(r.unknown);
    EXPECT_TRUE(r.markerFailed);
    EXPECT_EQ(r.created, 7);
    EXPECT_NE(json(r).find(R"({"state":"errors","error":"marker",)"), std::string::npos) << json(r);
}

// A folder the scan cannot read: no marker on a guess, nothing written; the folder is named.
TEST(SdCheckTest, UnreadableFolderIsUnknown)
{
    FakeFs fs;
    oursOnly(fs);
    fs.failList[kN5] = true;
    const auto before = fs.nodes;
    const Report r    = check(fs, "/sd");
    EXPECT_TRUE(r.unknown);
    EXPECT_EQ(fs.nodes, before);
    ASSERT_EQ(r.foreign.size(), 1u);
    EXPECT_EQ(r.foreign[0], "OAC/NIGHTS/2026-12-05");
}

TEST(SdCheckTest, FileInAFoldersPlaceIsLeftAndReported)
{
    FakeFs fs;
    marked(fs);
    fs.nodes.erase("/sd/OAC/DARKS");
    fs.file("/sd/OAC/DARKS");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 1);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS"), Kind::File);
    ASSERT_FALSE(r.actions.empty());
    EXPECT_EQ(r.actions[0], "cannot create /OAC/DARKS");
    FakeFs one;  // without the marker the file is a stranger
    fullTree(one);
    one.nodes.erase("/sd/OAC/DARKS");
    one.file("/sd/OAC/DARKS");
    EXPECT_TRUE(check(one, "/sd").unknown);
}

TEST(SdCheckTest, OacAsAFileIsLeftAndReported)
{
    FakeFs fs;
    fs.file("/sd/OAC");
    const Report r = check(fs, "/sd");
    EXPECT_GT(r.errors, 0);
    EXPECT_EQ(fs.kind("/sd/OAC"), Kind::File);
    EXPECT_EQ(fs.removes, 0);
}

TEST(SdCheckTest, TempFilesGoUserDataStays)
{
    FakeFs fs;
    marked(fs);
    fs.file("/sd/OAC/CATALOG/stars.bin.part");
    for (const char *f : {"tid07.bin", "TYC20.BIN"})  // an older Iris's catalog build
        fs.file(std::string("/sd/OAC/CATALOG/") + f);
    for (const char *f : {"stars.bin", "tid7.bin", "tidxx.bin", "tid07.txt"})
        fs.file(std::string("/sd/OAC/CATALOG/") + f);
    fs.file("/sd/OAC/FIRMWARE/tid07.bin");
    fs.file("/sd/OAC/FIRMWARE/x.PART");  // FAT short names come upper case
    fs.file("/sd/OAC/DARKS/5s_x1.fits");
    fs.dir("/sd/OAC/DARKS/old.part");  // a folder with that name is not a temp file
    fs.file("/sd/OAC/DARKS/a.partial");
    fs.file("/sd/OAC/other.part");  // /OAC itself: maybe another tool's (kept with Use anyway), never removed
    const Report r = check(fs, "/sd");
    EXPECT_EQ(fs.kind("/sd/OAC/other.part"), Kind::File);
    EXPECT_EQ(r.removed, 4);
    EXPECT_EQ(fs.kind("/sd/OAC/CATALOG/stars.bin.part"), Kind::None);
    for (const char *f : {"tid07.bin", "TYC20.BIN"})
        EXPECT_EQ(fs.kind(std::string("/sd/OAC/CATALOG/") + f), Kind::None);
    for (const char *f : {"stars.bin", "tid7.bin", "tidxx.bin", "tid07.txt"})
        EXPECT_EQ(fs.kind(std::string("/sd/OAC/CATALOG/") + f), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAC/FIRMWARE/tid07.bin"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAC/FIRMWARE/x.PART"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/5s_x1.fits"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/old.part"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/OAC/DARKS/a.partial"), Kind::File);
}

// A cut stack's temp files (the FITS and JPEG are written as .part, renamed once both are whole) go at mount; the run's
// earlier stack, its frames and a dark run's own JPEG stay. A STACKED .part is Iris's (no stranger).
TEST(SdCheckTest, CutStackPartsGo)
{
    FakeFs fs;
    fullTree(fs);  // no marker: the scan sees the STACKED part
    const std::string a = "M42_20s_x2_n20_20261205213000", d = "DARK_20s_x2_n20_20261205230000";
    for (const std::string &x : {kN5, kN5 + "/RAWS", kN5 + "/STACKED", kN5 + "/DARKRUNS", kN5 + "/RAWS/" + a,
                                 kN5 + "/DARKRUNS/" + d})
        fs.dir(x);
    fs.file(kN5 + "/RAWS/" + a + "/" + a + "_001.fits");
    fs.file(kN5 + "/RAWS/" + a + "/" + a + ".fits");
    fs.file(kN5 + "/RAWS/" + a + "/" + a + ".fits.part");
    fs.file(kN5 + "/STACKED/" + a + ".jpg");
    fs.file(kN5 + "/STACKED/" + a + ".jpg.part");
    fs.file(kN5 + "/DARKRUNS/" + d + "/" + d + ".fits.part");
    fs.sizes[kN5 + "/DARKRUNS/" + d + "/" + d + ".fits.part"] = 100;  // readable, cut short
    char jpg[160];
    ASSERT_TRUE(iris::nights::stackJpg(("OAC/NIGHTS/2026-12-05/DARKRUNS/" + d).c_str(), jpg, sizeof(jpg)));
    fs.file(std::string("/sd/") + jpg + ".part");
    const Report r = check(fs, "/sd");
    EXPECT_FALSE(r.unknown);
    EXPECT_EQ(r.strangers, 0);
    EXPECT_EQ(r.removed, 4);
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + a + "/" + a + ".fits.part"), Kind::None);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + a + ".jpg.part"), Kind::None);
    EXPECT_EQ(fs.kind(kN5 + "/DARKRUNS/" + d + "/" + d + ".fits.part"), Kind::None);
    EXPECT_EQ(fs.kind(std::string("/sd/") + jpg + ".part"), Kind::None);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + a + "/" + a + ".fits"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + a + ".jpg"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + a + "/" + a + "_001.fits"), Kind::File);
    EXPECT_EQ(r.unstacked, 1);  // the dark run: only parts, no stack
}

// A swap removes the old file before its rename, so a cut or failed rename leaves the part as the only copy: a whole
// FITS part whose FITS is gone is put back; a JPEG part only once the FITS swap was done (no FITS part, the FITS
// there) and its JPEG is gone. A cut FITS, a JPEG part beside a FITS part (cut while encoding: no size rule) and a dark
// run's JPEG part (its FITS is the master in DARKS) go.
TEST(SdCheckTest, OnlyCopyStackPartsAreRestored)
{
    char hdr[iris::kFitsBlock];
    iris::FitsHeader h{-32, 100, 50, 20, 4, nullptr, "M42", "BGGR", "LIGHT", 3, nullptr, "t", nullptr, nullptr, 0};
    ASSERT_EQ(iris::fitsHeader(h, hdr, sizeof(hdr)), iris::kFitsBlock);
    const long whole = static_cast<long>(iris::kFitsBlock) + 20160;
    FakeFs fs;
    marked(fs);
    const std::string a = "M42_20s_x2_n3_20261205213000",  // FITS swap failed: its whole part, the old JPEG stays
        b = "M31_20s_x2_n3_20261205214000",                 // JPEG swap failed: the new FITS, its JPEG part
        c = "M33_20s_x2_n3_20261205215000",                 // first stack cut writing the FITS: a short part
        e = "M45_20s_x2_n3_20261205220000",                 // first stack cut encoding the JPEG: FITS whole, JPEG cut
        d = "DARK_20s_x2_n3_20261205230000";                // a dark run whose JPEG swap failed (no FITS of its own)
    for (const std::string &x : {kN5, kN5 + "/RAWS", kN5 + "/STACKED", kN5 + "/DARKRUNS"})
        fs.dir(x);
    for (const std::string &x : {a, b, c, e})
        fs.dir(kN5 + "/RAWS/" + x);
    fs.dir(kN5 + "/DARKRUNS/" + d);
    auto fitsPart = [&](const std::string &p, long size) {
        fs.file(p);
        fs.heads[p] = std::string(hdr, sizeof(hdr));
        fs.sizes[p] = size;
    };
    const std::string ra = kN5 + "/RAWS/" + a + "/" + a, rb = kN5 + "/RAWS/" + b + "/" + b,
                      rc = kN5 + "/RAWS/" + c + "/" + c, re = kN5 + "/RAWS/" + e + "/" + e;
    fitsPart(ra + ".fits.part", whole);
    fs.file(kN5 + "/STACKED/" + a + ".jpg");
    fs.file(rb + ".fits");
    fs.file(kN5 + "/STACKED/" + b + ".jpg.part");
    fitsPart(rc + ".fits.part", whole - 2880);
    fitsPart(re + ".fits.part", whole);
    fs.file(kN5 + "/STACKED/" + e + ".jpg.part");
    const std::string dj = kN5 + "/DARKRUNS/" + d + "/" + d + ".jpg";
    fs.file(dj + ".part");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_TRUE(r.restored);
    EXPECT_EQ(fs.kind(ra + ".fits"), Kind::File);
    EXPECT_EQ(fs.kind(ra + ".fits.part"), Kind::None);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + b + ".jpg"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + b + ".jpg.part"), Kind::None);
    EXPECT_EQ(fs.kind(rc + ".fits"), Kind::None);
    EXPECT_EQ(fs.kind(rc + ".fits.part"), Kind::None);
    EXPECT_EQ(fs.kind(re + ".fits"), Kind::File);  // whole: kept; its cut JPEG goes (a re-stack makes it)
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + e + ".jpg"), Kind::None);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + e + ".jpg.part"), Kind::None);
    EXPECT_EQ(fs.kind(dj), Kind::None);
    EXPECT_EQ(fs.kind(dj + ".part"), Kind::None);
    EXPECT_EQ(r.removed, 3);
    EXPECT_EQ(r.unstacked, 2);  // c and the dark run: frames only
}

// A part that is the only copy but cannot be renamed stays: an error, never removed.
TEST(SdCheckTest, OnlyCopyPartThatCannotBeRenamedStays)
{
    char hdr[iris::kFitsBlock];
    iris::FitsHeader h{-32, 100, 50, 20, 4, nullptr, "M42", "BGGR", "LIGHT", 3, nullptr, "t", nullptr, nullptr, 0};
    ASSERT_EQ(iris::fitsHeader(h, hdr, sizeof(hdr)), iris::kFitsBlock);
    FakeFs fs;
    marked(fs);
    const std::string a = "M42_20s_x2_n3_20261205213000", run = kN5 + "/RAWS/" + a;
    for (const std::string &x : {kN5, kN5 + "/RAWS", run})
        fs.dir(x);
    const std::string p = run + "/" + a + ".fits.part";
    fs.file(p);
    fs.heads[p] = std::string(hdr, sizeof(hdr));
    fs.sizes[p] = static_cast<long>(iris::kFitsBlock) + 20160;
    const std::string mp = "/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits.part";  // a master's too
    fs.file(mp);
    fs.heads[mp] = std::string(hdr, sizeof(hdr));
    fs.sizes[mp] = static_cast<long>(iris::kFitsBlock) + 20160;
    fs.failRename = true;  // a card error
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 2);
    EXPECT_EQ(fs.kind(p), Kind::File);
    EXPECT_EQ(fs.kind(mp), Kind::File);
    EXPECT_EQ(r.removed, 0);
}

// A part whose header cannot be read (a transient card error at mount) may be the only copy: kept, an error, never
// removed. A run's stack part and a master's alike.
TEST(SdCheckTest, UnreadablePartIsKept)
{
    FakeFs fs;
    marked(fs);
    const std::string a = "M42_20s_x2_n3_20261205213000", run = kN5 + "/RAWS/" + a;
    for (const std::string &x : {kN5, kN5 + "/RAWS", run})
        fs.dir(x);
    const std::string p = run + "/" + a + ".fits.part", mp = "/sd/OAC/DARKS/20s_x4_b2ispB_notemp.fits.part";
    fs.file(p);   // no head: the fake's read fails
    fs.file(mp);
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 2);
    EXPECT_EQ(fs.kind(p), Kind::File);
    EXPECT_EQ(fs.kind(mp), Kind::File);
    EXPECT_EQ(r.removed, 0);
    EXPECT_FALSE(r.restored);
}

TEST(SdCheckTest, CatalogSwapIsFinishedOrUndone)
{
    FakeFs fs;
    fullTree(fs);
    fs.file("/sd/OAC/CATALOG/stars.bin.old");  // power lost between the two renames
    Report r = check(fs, "/sd");
    EXPECT_TRUE(r.restored);
    EXPECT_EQ(fs.kind("/sd/OAC/CATALOG/stars.bin"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAC/CATALOG/stars.bin.old"), Kind::None);

    fs.file("/sd/OAC/CATALOG/stars.bin.old");  // power lost before the old copy was removed
    r = check(fs, "/sd");
    EXPECT_FALSE(r.restored);
    EXPECT_EQ(r.removed, 1);
    EXPECT_EQ(fs.kind("/sd/OAC/CATALOG/stars.bin"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAC/CATALOG/stars.bin.old"), Kind::None);
}

TEST(SdCheckTest, UnfinishedSessionsAreListedNotTouched)
{
    FakeFs fs;
    marked(fs);
    const std::string n = kN5;
    for (const std::string &d : {n, n + "/RAWS", n + "/STACKED", n + "/DARKRUNS"})
        fs.dir(d);
    const std::string a = "M42_20s_x2_n20_20261205213000", b = "M31_10s_x1_n5_20261205220000", c = "M13_10s_x1_n30_20261206023000";
    fs.dir(n + "/RAWS/" + a);
    fs.file(n + "/STACKED/" + a + ".jpg");
    fs.dir(n + "/RAWS/" + b);
    fs.file(n + "/RAWS/" + b + "/" + b + ".fits");  // FITS written, JPEG not: it has a stack
    fs.dir(n + "/RAWS/" + c);
    fs.file(n + "/RAWS/" + c + "/" + c + "_001.fits");
    fs.dir(n + "/DARKRUNS/023500_10s_x1_n20");  // a dark run's stack.jpg is missing too
    fs.dir(n + "/RAWS/bad\"name");              // kept with Use anyway
    fs.dir("/sd/OAC/NIGHTS/notanight");
    fs.dir("/sd/OAC/NIGHTS/notanight/RAWS");
    fs.dir("/sd/OAC/NIGHTS/notanight/RAWS/x");
    const auto before = fs.nodes;
    const Report r    = check(fs, "/sd");
    EXPECT_EQ(fs.nodes, before);
    EXPECT_EQ(r.unstacked, 3);
    // A name with a quote is counted, not listed.
    EXPECT_NE(json(r).find(R"("unstacked":3,"errors":0,"strangers":0,"sessions":["2026-12-05/RAWS/)" + c + R"(",)"
                           R"("2026-12-05/DARKRUNS/023500_10s_x1_n20"])"),
              std::string::npos)
        << json(r);
    const std::string text = reportText(r, "0.21.0");
    EXPECT_NE(text.find("OAC Iris 0.21.0"), std::string::npos);
    EXPECT_NE(text.find("/OAC/NIGHTS/2026-12-05/RAWS/" + c), std::string::npos);
}

TEST(SdCheckTest, FailuresAreCountedAndTheRestGoesOn)
{
    FakeFs fs;
    fs.failMkdir["/sd/OAC/DARKS"] = true;
    fs.dir("/sd/OAC");
    fs.dir("/sd/OAC/FIRMWARE");
    fs.file("/sd/OAC/FIRMWARE/a.part");
    fs.failRemove["/sd/OAC/FIRMWARE/a.part"] = true;
    fs.failList["/sd/OAC/BACKUP"]            = true;  // not there yet: made, then listed for temp files
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 3);
    EXPECT_EQ(fs.kind("/sd/OAC/CATALOG"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/OAC/NIGHTS"), Kind::Dir);
    EXPECT_NE(json(r).find(R"("state":"errors")"), std::string::npos);
}

TEST(SdCheckTest, ReportListsAreCapped)
{
    FakeFs fs;
    fullTree(fs);
    fs.dir("/sd/OAC/NIGHTS/NODATE");
    fs.dir("/sd/OAC/NIGHTS/NODATE/RAWS");
    for (int i = 0; i < 30; ++i)
    {
        fs.file("/sd/OAC/FIRMWARE/t" + std::to_string(i) + ".part");
        fs.dir("/sd/OAC/NIGHTS/NODATE/RAWS/NT_1s_x1_n1_S" + std::to_string(1000 + i));
    }
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.removed, 30);
    EXPECT_EQ(r.unstacked, 30);
    EXPECT_EQ(r.actions.size(), kMaxActions);
    EXPECT_EQ(r.sessions.size(), kMaxSessions);
    char small[64];
    EXPECT_FALSE(reportJson(r, small, sizeof(small)));

    FakeFs many;  // and the unknown entries
    fullTree(many);
    for (int i = 0; i < 30; ++i)
        many.dir("/sd/OAC/OLD" + std::to_string(i));
    const Report u = check(many, "/sd");
    EXPECT_EQ(u.strangers, static_cast<int>(kMaxSessions) + 1);  // the scan stops there: "more than 8"
    EXPECT_EQ(u.foreign.size(), kMaxSessions);
}

TEST(SdCheckTest, TempNames)
{
    EXPECT_TRUE(isTempName("stars.bin.part"));
    EXPECT_TRUE(isTempName("A.PaRt"));
    EXPECT_FALSE(isTempName(".part"));
    EXPECT_FALSE(isTempName("part"));
    EXPECT_FALSE(isTempName("x.parts"));
    EXPECT_FALSE(isTempName(nullptr));
}

// OAC/DARKS/RUNS holds the dark runs beside their masters: its run folders are Iris's (an unmarked card stays
// known), anything else in it is a stranger; a cut stack's part there goes, a run with no stack is listed as
// DARKS/RUNS/<name>, and the masters' folder is never touched beyond its own temp files.
TEST(SdCheckTest, DarkRunsBesideTheMasters)
{
    FakeFs fs;
    oursOnly(fs);
    const std::string runs = "/sd/OAC/DARKS/RUNS", a = "DARK_20s_x2_n20_20261206023000", b = "DARK_10s_x4_n20_S0002";
    fs.dir(runs);
    fs.dir(runs + "/" + a);
    fs.file(runs + "/" + a + "/" + a + "_001.fits");
    fs.file(runs + "/" + a + "/" + a + ".jpg");
    fs.file(runs + "/" + a + "/" + a + ".txt");
    fs.dir(runs + "/" + b);
    fs.file(runs + "/" + b + "/" + b + "_001.fits");
    fs.file(runs + "/" + b + "/" + b + ".jpg.part");  // a cut stack's
    Report r = check(fs, "/sd");
    EXPECT_FALSE(r.unknown) << json(r);
    EXPECT_EQ(r.strangers, 0);
    EXPECT_TRUE(r.marked);
    EXPECT_EQ(fs.kind(runs + "/" + b + "/" + b + ".jpg.part"), Kind::None);
    EXPECT_EQ(fs.kind(runs + "/" + b + "/" + b + "_001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(runs + "/" + a + "/" + a + ".jpg"), Kind::File);
    EXPECT_NE(json(r).find("\"DARKS/RUNS/" + b + "\""), std::string::npos) << json(r);
    EXPECT_NE(reportText(r, "0.22.0").find("  /OAC/DARKS/RUNS/" + b + "\n"), std::string::npos);

    for (const std::string &x : {runs + "/notours", runs + "/x.fits", runs + "/" + a + "/sub"})
    {
        FakeFs f2;
        oursOnly(f2);
        f2.dir(runs);
        f2.dir(runs + "/" + a);
        if (x == runs + "/x.fits")
            f2.file(x);
        else
            f2.dir(x);
        const Report r2 = check(f2, "/sd");
        // A run folder's own files are not looked into (as in a night's RAWS).
        EXPECT_EQ(r2.unknown, x != runs + "/" + a + "/sub") << x;
    }
}

// test_mixed_header_blocks (m18), the card check's side: a run stack's part is whole by its own header's size, one block
// (a re-stack of an old run) or two (a light stack since m18). A two-block part cut by exactly one block has a one-block
// stack's size: it is not whole and goes.
TEST(SdCheckTest, StackPartsWholeByTheirOwnHeaderBlocks)
{
    char one[iris::kFitsBlock], two[iris::kFitsHeaderMax];
    iris::FitsHeader h{-32, 100, 50, 20, 4, nullptr, "M42", "GRBG", "LIGHT", 3, nullptr, "t", nullptr, nullptr, 0};
    ASSERT_EQ(iris::fitsHeader(h, one, sizeof(one)), iris::kFitsBlock);
    iris::SkyCards sky;
    sky.has = true;
    h.sky   = &sky;
    ASSERT_EQ(iris::fitsHeader(h, two, sizeof(two)), iris::kFitsHeaderMax);
    const long data = 20160;  // 100 x 50 x 4 = 20000, padded to 7 blocks
    FakeFs fs;
    marked(fs);
    const std::string a = "M42_20s_x2_n3_20261205213000", b = "M31_20s_x2_n3_20261205214000",
                      c = "M33_20s_x2_n3_20261205215000";
    for (const std::string &x : {kN5, kN5 + "/RAWS", kN5 + "/STACKED"})
        fs.dir(x);
    auto part = [&](const std::string &id, const char *hdr, size_t n, long size) {
        fs.dir(kN5 + "/RAWS/" + id);
        const std::string p = kN5 + "/RAWS/" + id + "/" + id + ".fits.part";
        fs.file(p);
        fs.heads[p] = std::string(hdr, n);
        fs.sizes[p] = size;
        return kN5 + "/RAWS/" + id + "/" + id;
    };
    const std::string ra = part(a, one, sizeof(one), static_cast<long>(iris::kFitsBlock) + data);
    const std::string rb = part(b, two, sizeof(two), static_cast<long>(iris::kFitsHeaderMax) + data);
    const std::string rc = part(c, two, sizeof(two), static_cast<long>(iris::kFitsBlock) + data);  // cut
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.kind(ra + ".fits"), Kind::File);
    EXPECT_EQ(fs.kind(rb + ".fits"), Kind::File);
    EXPECT_EQ(fs.kind(rc + ".fits"), Kind::None);
    EXPECT_EQ(fs.kind(rc + ".fits.part"), Kind::None);
}
