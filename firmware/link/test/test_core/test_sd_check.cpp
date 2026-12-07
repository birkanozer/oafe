#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>

#include "core/SdCheck.hpp"

using namespace bridge::sdcheck;

namespace
{
// An in-memory card: path -> kind. Parents are not enforced except where the tests need them (makeDir, list).
class FakeFs : public Fs
{
  public:
    std::map<std::string, Kind> nodes;
    std::map<std::string, bool> failMkdir, failRemove, failList, failRename;
    std::map<std::string, uint32_t> times;     // mtime
    std::map<std::string, std::string> text;   // file contents for readHead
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
    bool rename(const std::string &a, const std::string &b) override
    {
        if (failRename[a] || kind(a) == Kind::None || kind(b) != Kind::None)
            return false;  // FatFs refuses an existing destination
        std::map<std::string, Kind> moved;  // a folder takes its children with it
        for (auto it = nodes.begin(); it != nodes.end();)
        {
            if (it->first == a || it->first.compare(0, a.size() + 1, a + "/") == 0)
            {
                moved[b + it->first.substr(a.size())] = it->second;
                it = nodes.erase(it);
            }
            else
                ++it;
        }
        nodes.insert(moved.begin(), moved.end());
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
    uint32_t mtime(const std::string &p) override
    {
        auto it = times.find(p);
        return it == times.end() ? 0 : it->second;
    }
    size_t readHead(const std::string &p, char *buf, size_t cap) override
    {
        auto it = text.find(p);
        if (it == text.end() || kind(p) != Kind::File)
            return 0;
        const size_t n = it->second.size() < cap ? it->second.size() : cap;
        std::memcpy(buf, it->second.data(), n);
        return n;
    }
    int files() const
    {
        int n = 0;
        for (const auto &e : nodes)
            n += e.second == Kind::File;
        return n;
    }
};

const char *const kTree[] = {"/sd/OAFE",          "/sd/OAFE/NIGHTS",   "/sd/OAFE/DARKS", "/sd/OAFE/CATALOG",
                             "/sd/OAFE/FIRMWARE", "/sd/OAFE/BACKUP"};

void fullTree(FakeFs &fs)
{
    for (const char *d : kTree)
        fs.dir(d);
}

std::string json(const Report &r)
{
    char out[1024];
    return reportJson(r, out, sizeof(out)) ? std::string(out) : std::string("<no fit>");
}

const uint32_t k20261205_213012 = 1796506212u;  // 2026-12-05T21:30:12Z
const uint32_t k20261206_023000 = 1796524200u;  // 2026-12-06T02:30:00Z (the night of 12-05)
}  // namespace

TEST(SdCheckTest, EmptyCardGetsTheWholeTree)
{
    FakeFs fs;
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.created, 6);
    EXPECT_EQ(r.errors, 0);
    for (const char *d : kTree)
        EXPECT_EQ(fs.kind(d), Kind::Dir) << d;
    for (const char *d : {"/sd/DCIM", "/sd/OAFE/RAW", "/sd/OAFE/STACK", "/sd/OAFE/DARK", "/sd/OAFE/NIGHTS/NODATE"})
        EXPECT_EQ(fs.kind(d), Kind::None) << d;  // the old tree is never made, a night only when something goes in
    EXPECT_EQ(json(r), R"({"state":"repaired","created":6,"renamed":0,"removed":0,"moved":0,"left":0,"restored":false,)"
                       R"("unstacked":0,"errors":0,"sessions":[]})");
}

TEST(SdCheckTest, HealthyCardIsLeftAlone)
{
    FakeFs fs;
    fullTree(fs);
    const std::string run = "/sd/OAFE/NIGHTS/2026-12-05/SESSIONS/213000_M42_20s_x2_n20";
    fs.dir("/sd/OAFE/NIGHTS/2026-12-05");
    fs.dir("/sd/OAFE/NIGHTS/2026-12-05/SESSIONS");
    fs.dir("/sd/OAFE/NIGHTS/2026-12-05/SHOTS");
    fs.file("/sd/OAFE/NIGHTS/2026-12-05/SHOTS/213012_SHOT.jpg");
    fs.dir(run);
    fs.file(run + "/0001.fits");
    fs.file(run + "/stack.jpg");
    fs.file("/sd/OAFE/DARKS/20s_x2.fits");
    fs.file("/sd/OAFE/CATALOG/stars.bin");
    const auto before = fs.nodes;
    const Report r    = check(fs, "/sd");
    EXPECT_EQ(fs.nodes, before);
    EXPECT_EQ(r.created + r.renamed + r.removed + r.moved + r.left + r.unstacked + r.errors, 0);
    EXPECT_NE(json(r).find(R"("state":"ok")"), std::string::npos);
}

TEST(SdCheckTest, FileInAFoldersPlaceIsMovedAside)
{
    FakeFs fs;
    fullTree(fs);
    fs.nodes.erase("/sd/OAFE/DARKS");
    fs.file("/sd/OAFE/DARKS");
    fs.file("/sd/OAFE/DARKS.bad-1");  // an earlier one: the next free number is taken
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.renamed, 1);
    EXPECT_EQ(r.created, 1);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS.bad-2"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS.bad-1"), Kind::File);  // never touched
    ASSERT_FALSE(r.actions.empty());
    EXPECT_EQ(r.actions[0], "renamed /OAFE/DARKS -> /OAFE/DARKS.bad-2");
}

TEST(SdCheckTest, OafeAsAFileIsMovedAside)
{
    FakeFs fs;
    fs.file("/sd/OAFE");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.renamed, 1);
    EXPECT_EQ(r.created, 6);
    EXPECT_EQ(fs.kind("/sd/OAFE.bad-1"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG"), Kind::Dir);
}

TEST(SdCheckTest, TempFilesGoUserDataStays)
{
    FakeFs fs;
    fullTree(fs);
    fs.file("/sd/OAFE/CATALOG/stars.bin.part");
    fs.file("/sd/OAFE/FIRMWARE/x.PART");  // FAT short names come upper case
    fs.file("/sd/OAFE/DARKS/5s_x1.fits");
    fs.dir("/sd/OAFE/DARKS/old.part");  // a folder with that name is not a temp file
    fs.file("/sd/OAFE/DARKS/a.partial");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.removed, 2);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin.part"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAFE/FIRMWARE/x.PART"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS/5s_x1.fits"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS/old.part"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS/a.partial"), Kind::File);
}

TEST(SdCheckTest, CatalogSwapIsFinishedOrUndone)
{
    FakeFs fs;
    fullTree(fs);
    fs.file("/sd/OAFE/CATALOG/stars.bin.old");  // power lost between the two renames
    Report r = check(fs, "/sd");
    EXPECT_TRUE(r.restored);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin.old"), Kind::None);

    fs.file("/sd/OAFE/CATALOG/stars.bin.old");  // power lost before the old copy was removed
    r = check(fs, "/sd");
    EXPECT_FALSE(r.restored);
    EXPECT_EQ(r.removed, 1);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin.old"), Kind::None);
}

TEST(SdCheckTest, UnfinishedSessionsAreListedNotTouched)
{
    FakeFs fs;
    fullTree(fs);
    const std::string n = "/sd/OAFE/NIGHTS/2026-12-05";
    for (const std::string &d : {n, n + "/SESSIONS", n + "/DARKRUNS", n + "/SHOTS"})
        fs.dir(d);
    fs.dir(n + "/SESSIONS/213000_M42_20s_x2_n20");
    fs.file(n + "/SESSIONS/213000_M42_20s_x2_n20/stack.jpg");
    fs.dir(n + "/SESSIONS/220000_M31_10s_x1_n5");
    fs.file(n + "/SESSIONS/220000_M31_10s_x1_n5/stack.fits");  // FITS written, JPEG not: it has a stack
    fs.dir(n + "/SESSIONS/023000_M13_10s_x1_n30");
    fs.file(n + "/SESSIONS/023000_M13_10s_x1_n30/0001.fits");
    fs.dir(n + "/DARKRUNS/023500_10s_x1_n20");  // a dark run's stack.jpg is missing too
    fs.dir(n + "/SESSIONS/bad\"name");
    fs.dir("/sd/OAFE/NIGHTS/notanight");
    fs.dir("/sd/OAFE/NIGHTS/notanight/SESSIONS");
    fs.dir("/sd/OAFE/NIGHTS/notanight/SESSIONS/x");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.unstacked, 3);
    EXPECT_EQ(fs.kind(n + "/SESSIONS/023000_M13_10s_x1_n30/0001.fits"), Kind::File);
    // A name with a quote is counted, not listed.
    EXPECT_NE(json(r).find(R"("unstacked":3,"errors":0,"sessions":["2026-12-05/SESSIONS/023000_M13_10s_x1_n30",)"
                           R"("2026-12-05/DARKRUNS/023500_10s_x1_n20"])"),
              std::string::npos)
        << json(r);
    const std::string text = reportText(r, "0.21.0");
    EXPECT_NE(text.find("OAFE Link 0.21.0"), std::string::npos);
    EXPECT_NE(text.find("/OAFE/NIGHTS/2026-12-05/SESSIONS/023000_M13_10s_x1_n30"), std::string::npos);
}

// A new-form folder's stack files are named after it; an old-form folder's are stack.jpg / stack.fits.
TEST(SdCheckTest, NewFormRunsAreStackedByTheirOwnNames)
{
    FakeFs fs;
    fullTree(fs);
    const std::string n = "/sd/OAFE/NIGHTS/2026-12-05";
    for (const std::string &d : {n, n + "/SESSIONS", n + "/DARKRUNS"})
        fs.dir(d);
    const std::string a = "M42_20s_x2_n20_20261205213000", b = "NT_10s_x1_n5_20261205220000", c = "UMA_auto50s_x1_n3_20261205230000";
    fs.dir(n + "/SESSIONS/" + a);
    fs.file(n + "/SESSIONS/" + a + "/" + a + ".jpg");
    fs.dir(n + "/SESSIONS/" + b);
    fs.file(n + "/SESSIONS/" + b + "/" + b + ".fits");  // FITS only: it has a stack
    fs.dir(n + "/SESSIONS/" + c);
    fs.file(n + "/SESSIONS/" + c + "/stack.jpg");  // an old name in a new folder is no stack of it
    fs.file(n + "/SESSIONS/" + c + "/" + c + "_001.fits");
    fs.dir(n + "/DARKRUNS/DARK_10s_x1_n20_20261205231000");  // no stack
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.unstacked, 2);
    EXPECT_NE(json(r).find("2026-12-05/SESSIONS/" + c), std::string::npos) << json(r);
    EXPECT_NE(json(r).find("2026-12-05/DARKRUNS/DARK_10s_x1_n20_20261205231000"), std::string::npos) << json(r);
}

TEST(SdCheckTest, FailuresAreCountedAndTheRestGoesOn)
{
    FakeFs fs;
    fs.failMkdir["/sd/OAFE/DARKS"] = true;
    fs.dir("/sd/OAFE");
    fs.dir("/sd/OAFE/FIRMWARE");
    fs.file("/sd/OAFE/FIRMWARE/a.part");
    fs.failRemove["/sd/OAFE/FIRMWARE/a.part"] = true;
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 2);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS"), Kind::Dir);
    EXPECT_NE(json(r).find(R"("state":"errors")"), std::string::npos);
}

TEST(SdCheckTest, ReportListsAreCapped)
{
    FakeFs fs;
    fullTree(fs);
    fs.dir("/sd/OAFE/NIGHTS/NODATE");
    fs.dir("/sd/OAFE/NIGHTS/NODATE/SESSIONS");
    for (int i = 0; i < 30; ++i)
    {
        fs.file("/sd/OAFE/FIRMWARE/t" + std::to_string(i) + ".part");
        fs.dir("/sd/OAFE/NIGHTS/NODATE/SESSIONS/S" + std::to_string(1000 + i) + "_1s_x1_n1");
    }
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.removed, 30);
    EXPECT_EQ(r.unstacked, 30);
    EXPECT_EQ(r.actions.size(), kMaxActions);
    EXPECT_EQ(r.sessions.size(), kMaxSessions);
    char small[64];
    EXPECT_FALSE(reportJson(r, small, sizeof(small)));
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

// A card from before the OAFE rename: /OAE becomes /OAFE in one rename, every file with it (and then into the nights
// tree like any card from before it).
TEST(SdCheckTest, OldFolderBecomesOafe)
{
    FakeFs fs;
    for (const char *d : {"/sd/OAE", "/sd/OAE/RAW", "/sd/OAE/STACK", "/sd/OAE/CATALOG"})
        fs.dir(d);
    fs.dir("/sd/OAE/RAW/S0001_M42_1s_x3");
    fs.file("/sd/OAE/RAW/S0001_M42_1s_x3/S0001_M42_1s_x3_0001.fits");
    fs.file("/sd/OAE/STACK/S0001_M42_1s_x3_stack.jpg");
    fs.file("/sd/OAE/CATALOG/stars.bin");
    const Report r = check(fs, "/sd");
    EXPECT_TRUE(r.migrated);
    EXPECT_FALSE(r.oldKept);
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(r.created, 4);  // NIGHTS, DARKS, FIRMWARE, BACKUP
    EXPECT_EQ(r.unstacked, 0);
    EXPECT_EQ(fs.kind("/sd/OAE"), Kind::None);
    const std::string run = "/sd/OAFE/NIGHTS/NODATE/SESSIONS/S0001_M42_1s_x1_n3";
    EXPECT_EQ(fs.kind(run + "/S0001_M42_1s_x3_0001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(run + "/stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin"), Kind::File);
    ASSERT_FALSE(r.actions.empty());
    EXPECT_EQ(r.actions[0], "renamed /OAE -> /OAFE");
    EXPECT_NE(reportText(r, "1.0.0").find("renamed /OAE -> /OAFE"), std::string::npos);
    EXPECT_NE(json(r).find(R"("state":"repaired")"), std::string::npos);
}

// Both there: /OAE is never touched, the report says so, nothing counts as an error.
TEST(SdCheckTest, OldFolderBesideOafeIsLeftAndReported)
{
    FakeFs fs;
    fullTree(fs);
    fs.dir("/sd/OAE");
    fs.dir("/sd/OAE/RAW");
    fs.file("/sd/OAE/RAW/x.part");  // not one of ours any more: left as it is too
    const auto before = fs.nodes;
    const Report r    = check(fs, "/sd");
    EXPECT_EQ(fs.nodes, before);
    EXPECT_FALSE(r.migrated);
    EXPECT_TRUE(r.oldKept);
    EXPECT_EQ(r.errors, 0);
    EXPECT_NE(reportText(r, "1.0.0").find("/OAE (from before OAFE) is still on the card"), std::string::npos);
    EXPECT_NE(json(r).find(R"("state":"ok")"), std::string::npos);
}

TEST(SdCheckTest, OldFolderThatCannotBeRenamedIsAnError)
{
    FakeFs fs;
    fs.dir("/sd/OAE");
    fs.file("/sd/OAE/keep.txt");
    fs.failRename["/sd/OAE"] = true;
    const Report r           = check(fs, "/sd");
    EXPECT_FALSE(r.migrated);
    EXPECT_EQ(r.errors, 1);
    EXPECT_EQ(fs.kind("/sd/OAE/keep.txt"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS"), Kind::Dir);  // the new tree is made anyway; the next mount reports both
    ASSERT_FALSE(r.actions.empty());
    EXPECT_EQ(r.actions[0], "cannot rename /OAE -> /OAFE");
}

TEST(SdCheckTest, OldNameAsAFileIsNotOurs)
{
    FakeFs fs;
    fs.file("/sd/OAE");
    const Report r = check(fs, "/sd");
    EXPECT_FALSE(r.migrated);
    EXPECT_FALSE(r.oldKept);
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.kind("/sd/OAE"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE"), Kind::Dir);
}

TEST(SdCheckTest, NeitherFolderIsAFreshTree)
{
    FakeFs fs;
    const Report r = check(fs, "/sd");
    EXPECT_FALSE(r.migrated);
    EXPECT_FALSE(r.oldKept);
    EXPECT_EQ(fs.kind("/sd/OAE"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAFE"), Kind::Dir);
}

namespace
{
// A card as the Link wrote it before v0.21.
void oldCard(FakeFs &fs)
{
    fullTree(fs);
    for (const char *d : {"/sd/DCIM", "/sd/OAFE/RAW", "/sd/OAFE/STACK", "/sd/OAFE/DARK"})
        fs.dir(d);
    // A dated light session with its stack and a gain in session.txt.
    const std::string a = "/sd/OAFE/RAW/20261206-023000_M42_20s_x20";
    fs.dir(a);
    fs.file(a + "/20261206-023000_M42_20s_x20_0001.fits");
    fs.file(a + "/20261206-023000_M42_20s_x20_0002.fits");
    fs.file(a + "/session.txt");
    fs.text[a + "/session.txt"] = "OAFE imaging session x\nframes: 20, gain: x4 (0x350A/B = 0x040)\n";
    fs.file("/sd/OAFE/STACK/20261206-023000_M42_20s_x20_stack.jpg");
    fs.file("/sd/OAFE/STACK/20261206-023000_M42_20s_x20_stack.fits");
    // A numbered dark session dated by its folder (no session.txt gain: x1).
    const std::string d = "/sd/OAFE/RAW/S0007_DARK_0.5s_x3";
    fs.dir(d);
    fs.file(d + "/S0007_DARK_0.5s_x3_0001.fits");
    fs.times[d] = k20261205_213012;
    fs.file("/sd/OAFE/STACK/S0007_DARK_0.5s_x3_stack.jpg");
    fs.file("/sd/OAFE/DARK/0.5s_g1_dark.fits");
    // A numbered session with no date at all, never stacked.
    fs.dir("/sd/OAFE/RAW/S0008_10s_x2");
    fs.file("/sd/OAFE/RAW/S0008_10s_x2/S0008_10s_x2_0001.fits");
    // An orphan stack (its frames were deleted).
    fs.file("/sd/OAFE/STACK/20261204-220000_M31_5s_x10_stack.jpg");
    // Captures: one dated, one not.
    fs.file("/sd/DCIM/OAE_0001.jpg");
    fs.times["/sd/DCIM/OAE_0001.jpg"] = k20261205_213012;
    fs.file("/sd/DCIM/OAE_0002.JPG");
    // Not ours: left where they are.
    fs.file("/sd/DCIM/IMG_1234.jpg");
    fs.file("/sd/OAFE/STACK/notes.txt");
    fs.dir("/sd/OAFE/RAW/my folder");
    fs.file("/sd/OAFE/DARK/mine.fits");
}
}  // namespace

TEST(SdCheckTest, OldCardMovesIntoTheNightsTree)
{
    FakeFs fs;
    oldCard(fs);
    const int files = fs.files();
    const Report r  = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.removes, 0);       // never deletes
    EXPECT_EQ(fs.files(), files);   // every file is still there
    const std::string n5 = "/sd/OAFE/NIGHTS/2026-12-05", nn = "/sd/OAFE/NIGHTS/NODATE";
    // The dated session: 02:30 UTC on 12-06 is the night of 12-05; x = gain (4), n = count (20).
    const std::string a = n5 + "/SESSIONS/023000_M42_20s_x4_n20";
    EXPECT_EQ(fs.kind(a), Kind::Dir);
    EXPECT_EQ(fs.kind(a + "/20261206-023000_M42_20s_x20_0001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(a + "/session.txt"), Kind::File);
    EXPECT_EQ(fs.kind(a + "/stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(a + "/stack.fits"), Kind::File);
    // The dark: DARKRUNS by its folder's date, no target, gain 1; its master renamed.
    const std::string d = n5 + "/DARKRUNS/213012_0.5s_x1_n3";
    EXPECT_EQ(fs.kind(d + "/S0007_DARK_0.5s_x3_0001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(d + "/stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS/0.5s_x1.fits"), Kind::File);
    // No date: NODATE with its own S number.
    EXPECT_EQ(fs.kind(nn + "/SESSIONS/S0008_10s_x1_n2/S0008_10s_x2_0001.fits"), Kind::File);
    // The orphan stack gets a folder of its own.
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS/2026-12-04/SESSIONS/220000_M31_5s_x1_n10/stack.jpg"), Kind::File);
    // Captures.
    EXPECT_EQ(fs.kind(n5 + "/SHOTS/20261205213012_SHOT.jpg"), Kind::File);  // the full UTC time, noon UTC night
    EXPECT_EQ(fs.kind(nn + "/SHOTS/S0002_SHOT.jpg"), Kind::File);
    // Not ours: where they were.
    for (const char *p : {"/sd/DCIM/IMG_1234.jpg", "/sd/OAFE/STACK/notes.txt", "/sd/OAFE/DARK/mine.fits"})
        EXPECT_EQ(fs.kind(p), Kind::File) << p;
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW/my folder"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW"), Kind::Dir);  // the old folders stay
    EXPECT_EQ(r.left, 3);  // DCIM's other files are not counted: other cameras use DCIM
    EXPECT_EQ(r.unstacked, 1);  // S0008
    EXPECT_GT(r.moved, 0);
    EXPECT_NE(json(r).find(R"("state":"repaired")"), std::string::npos);
    EXPECT_NE(reportText(r, "0.21.0").find("moved"), std::string::npos);
    // Idempotent: the next mount finds nothing to move.
    const auto after = fs.nodes;
    const Report again = check(fs, "/sd");
    EXPECT_EQ(again.moved, 0);
    EXPECT_EQ(again.errors, 0);
    EXPECT_EQ(fs.nodes, after);
}

// A name already taken in the new tree gets a suffix; nothing is overwritten.
TEST(SdCheckTest, OldCardNameClashGetsASuffix)
{
    FakeFs fs;
    oldCard(fs);
    const std::string n5 = "/sd/OAFE/NIGHTS/2026-12-05";
    fs.dir(n5);
    fs.dir(n5 + "/SESSIONS");
    fs.dir(n5 + "/SESSIONS/023000_M42_20s_x4_n20");
    fs.file(n5 + "/SESSIONS/023000_M42_20s_x4_n20/0001.fits");
    fs.dir(n5 + "/SHOTS");
    fs.file(n5 + "/SHOTS/20261205213012_SHOT.jpg");
    fs.file("/sd/OAFE/DARKS/0.5s_x1.fits");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.kind(n5 + "/SESSIONS/023000_M42_20s_x4_n20/0001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/SESSIONS/023000_M42_20s_x4_n20-1/20261206-023000_M42_20s_x20_0001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/SHOTS/20261205213012_SHOT-1.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS/0.5s_x1-1.fits"), Kind::File);
    EXPECT_EQ(fs.removes, 0);
}

// Power lost midway: the stacks went into the old session folder, the folder itself did not move. The next mount
// finishes it.
TEST(SdCheckTest, OldCardResumesAfterACrash)
{
    FakeFs fs;
    oldCard(fs);
    const std::string a = "/sd/OAFE/RAW/20261206-023000_M42_20s_x20";
    fs.failRename[a] = true;
    Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 1);
    EXPECT_EQ(fs.kind(a + "/stack.jpg"), Kind::File);  // pulled in first
    EXPECT_EQ(fs.kind("/sd/OAFE/STACK/20261206-023000_M42_20s_x20_stack.jpg"), Kind::None);
    fs.failRename.clear();
    r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    const std::string to = "/sd/OAFE/NIGHTS/2026-12-05/SESSIONS/023000_M42_20s_x4_n20";
    EXPECT_EQ(fs.kind(to + "/stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(to + "/stack.fits"), Kind::File);
    EXPECT_EQ(fs.kind(a), Kind::None);
    EXPECT_EQ(fs.removes, 0);
}

// An orphan stack goes straight into its run folder in the new tree: /OAFE/RAW is never made again for it.
TEST(SdCheckTest, OrphanStackGoesStraightToTheNewTree)
{
    FakeFs fs;
    fullTree(fs);
    fs.dir("/sd/OAFE/STACK");
    fs.file("/sd/OAFE/STACK/20261204-220000_M31_5s_x10_stack.jpg");
    fs.file("/sd/OAFE/STACK/20261204-220000_M31_5s_x10_stack.fits");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    const std::string run = "/sd/OAFE/NIGHTS/2026-12-04/SESSIONS/220000_M31_5s_x1_n10";
    EXPECT_EQ(fs.kind(run + "/stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(run + "/stack.fits"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW"), Kind::None);
}

// A stack whose place is taken stays where it is (counted as left): no "stack-1.jpg" nothing would read.
TEST(SdCheckTest, StackWhosePlaceIsTakenStays)
{
    FakeFs fs;
    fullTree(fs);
    fs.dir("/sd/OAFE/STACK");
    fs.dir("/sd/OAFE/RAW");
    fs.dir("/sd/OAFE/RAW/S0003_M42_1s_x2");
    fs.file("/sd/OAFE/RAW/S0003_M42_1s_x2/stack.jpg");
    fs.file("/sd/OAFE/STACK/S0003_M42_1s_x2_stack.jpg");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(r.left, 1);
    EXPECT_EQ(fs.kind("/sd/OAFE/STACK/S0003_M42_1s_x2_stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS/NODATE/SESSIONS/S0003_M42_1s_x1_n2/stack.jpg"), Kind::File);
    EXPECT_EQ(fs.removes, 0);
}
