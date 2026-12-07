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
    int budget  = -1;  // >= 0: changes left before the card is "pulled" (every change fails from then on)

    void file(const std::string &p) { nodes[p] = Kind::File; }
    void dir(const std::string &p) { nodes[p] = Kind::Dir; }
    bool spend()
    {
        if (budget == 0)
            return false;
        if (budget > 0)
            --budget;
        return true;
    }
    bool hasChildren(const std::string &d) const
    {
        auto it = nodes.lower_bound(d + "/");
        return it != nodes.end() && it->first.compare(0, d.size() + 1, d + "/") == 0;
    }
    Kind kind(const std::string &p) override
    {
        auto it = nodes.find(p);
        return it == nodes.end() ? Kind::None : it->second;
    }
    bool makeDir(const std::string &p) override
    {
        if (failMkdir[p] || kind(p) != Kind::None || !spend())
            return false;
        nodes[p] = Kind::Dir;
        return true;
    }
    bool removeDir(const std::string &p) override
    {
        if (kind(p) != Kind::Dir || hasChildren(p) || !spend())
            return false;  // never a folder with anything in it
        nodes.erase(p);
        return true;
    }
    std::string findSuffix(const std::string &d, const char *suffix) override
    {
        std::vector<Entry> l;
        if (!list(d, l))
            return "";
        const std::string s = suffix;
        for (const Entry &e : l)
            if (e.name.size() >= s.size() && e.name.compare(e.name.size() - s.size(), s.size(), s) == 0)
                return e.name;
        return "";
    }
    bool rename(const std::string &a, const std::string &b) override
    {
        if (failRename[a] || kind(a) == Kind::None || kind(b) != Kind::None || !spend())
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
        if (failRemove[p] || kind(p) != Kind::File || !spend())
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
    const std::string b = "M42_20s_x2_n20_20261205213000", run = "/sd/OAFE/NIGHTS/2026-12-05/RAWS/" + b;
    fs.dir("/sd/OAFE/NIGHTS/2026-12-05");
    fs.dir("/sd/OAFE/NIGHTS/2026-12-05/RAWS");
    fs.dir("/sd/OAFE/NIGHTS/2026-12-05/STACKED");
    fs.dir("/sd/OAFE/NIGHTS/2026-12-05/SHOTS");  // shots.txt alone: stays
    fs.file("/sd/OAFE/NIGHTS/2026-12-05/SHOTS/shots.txt");
    fs.file("/sd/OAFE/NIGHTS/2026-12-05/STACKED/NT_NA_xNA_n1_20261205213012.jpg");
    fs.dir(run);
    fs.file(run + "/" + b + "_001.fits");
    fs.file(run + "/" + b + ".txt");
    fs.file("/sd/OAFE/NIGHTS/2026-12-05/STACKED/" + b + ".jpg");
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
    fs.dir(n + "/RAWS/bad\"name");
    fs.dir("/sd/OAFE/NIGHTS/notanight");
    fs.dir("/sd/OAFE/NIGHTS/notanight/RAWS");
    fs.dir("/sd/OAFE/NIGHTS/notanight/RAWS/x");
    const auto before = fs.nodes;
    const Report r    = check(fs, "/sd");
    EXPECT_EQ(fs.nodes, before);
    EXPECT_EQ(r.unstacked, 3);
    // A name with a quote is counted, not listed.
    EXPECT_NE(json(r).find(R"("unstacked":3,"errors":0,"sessions":["2026-12-05/RAWS/)" + c + R"(",)"
                           R"("2026-12-05/DARKRUNS/023500_10s_x1_n20"])"),
              std::string::npos)
        << json(r);
    const std::string text = reportText(r, "0.21.0");
    EXPECT_NE(text.find("OAFE Link 0.21.0"), std::string::npos);
    EXPECT_NE(text.find("/OAFE/NIGHTS/2026-12-05/RAWS/" + c), std::string::npos);
}

// Task 2's SESSIONS (new-form names): each folder moves to RAWS as it is, its JPEG to STACKED; a dark run stays.
TEST(SdCheckTest, NewFormSessionsMoveToRawsAndStacked)
{
    FakeFs fs;
    fullTree(fs);
    const std::string n = "/sd/OAFE/NIGHTS/2026-12-05";
    for (const std::string &d : {n, n + "/SESSIONS", n + "/DARKRUNS"})
        fs.dir(d);
    const std::string a = "M42_20s_x2_n20_20261205213000", b = "NT_10s_x1_n5_20261205220000", c = "UMA_auto50s_x1_n3_20261205230000";
    for (const std::string &x : {a, b, c})
    {
        fs.dir(n + "/SESSIONS/" + x);
        fs.file(n + "/SESSIONS/" + x + "/" + x + ".txt");
        fs.file(n + "/SESSIONS/" + x + "/" + x + "_001.fits");
    }
    fs.file(n + "/SESSIONS/" + a + "/" + a + ".jpg");
    fs.file(n + "/SESSIONS/" + a + "/" + a + ".fits");
    fs.file(n + "/SESSIONS/" + b + "/" + b + ".fits");  // FITS only: it has a stack
    const std::string d = "DARK_10s_x1_n20_20261205231000";
    fs.dir(n + "/DARKRUNS/" + d);
    fs.file(n + "/DARKRUNS/" + d + "/" + d + ".jpg");
    const int files = fs.files();
    const Report r  = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.removes, 0);
    EXPECT_EQ(fs.files(), files);
    EXPECT_EQ(fs.kind(n + "/SESSIONS"), Kind::None);  // emptied: removed
    for (const std::string &x : {a, b, c})
    {
        EXPECT_EQ(fs.kind(n + "/RAWS/" + x + "/" + x + "_001.fits"), Kind::File) << x;
        EXPECT_EQ(fs.kind(n + "/RAWS/" + x + "/" + x + ".txt"), Kind::File) << x;
    }
    EXPECT_EQ(fs.kind(n + "/STACKED/" + a + ".jpg"), Kind::File);
    EXPECT_EQ(fs.kind(n + "/RAWS/" + a + "/" + a + ".jpg"), Kind::None);
    EXPECT_EQ(fs.kind(n + "/RAWS/" + a + "/" + a + ".fits"), Kind::File);
    EXPECT_EQ(fs.kind(n + "/DARKRUNS/" + d + "/" + d + ".jpg"), Kind::File);  // a dark run's JPEG stays in it
    EXPECT_EQ(r.unstacked, 1);
    EXPECT_NE(json(r).find("2026-12-05/RAWS/" + c), std::string::npos) << json(r);
    const auto after = fs.nodes;
    const Report again = check(fs, "/sd");
    EXPECT_EQ(again.moved, 0);
    EXPECT_EQ(fs.nodes, after);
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
    fs.dir("/sd/OAFE/NIGHTS/NODATE/RAWS");
    for (int i = 0; i < 30; ++i)
    {
        fs.file("/sd/OAFE/FIRMWARE/t" + std::to_string(i) + ".part");
        fs.dir("/sd/OAFE/NIGHTS/NODATE/RAWS/NT_1s_x1_n1_S" + std::to_string(1000 + i));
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
    const std::string run = "/sd/OAFE/NIGHTS/NODATE/RAWS/M42_1s_x1_n3_S0001";
    EXPECT_EQ(fs.kind(run + "/M42_1s_x1_n3_S0001_001.fits"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS/NODATE/STACKED/M42_1s_x1_n3_S0001.jpg"), Kind::File);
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
    // The dated session: 02:30 UTC on 12-06 is the night of 12-05; x = gain (4), n = count (20); every file named by
    // the folder, the JPEG in STACKED.
    const std::string base = "M42_20s_x4_n20_20261206023000", a = n5 + "/RAWS/" + base;
    EXPECT_EQ(fs.kind(a), Kind::Dir);
    EXPECT_EQ(fs.kind(a + "/" + base + "_001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(a + "/" + base + "_002.fits"), Kind::File);
    EXPECT_EQ(fs.kind(a + "/" + base + ".txt"), Kind::File);
    EXPECT_EQ(fs.kind(a + "/" + base + ".fits"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/STACKED/" + base + ".jpg"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/SESSIONS"), Kind::None);  // emptied: removed
    // The dark: DARKRUNS by its folder's date, no target, gain 1; its master renamed. Dark runs stay as they are.
    const std::string d = n5 + "/DARKRUNS/213012_0.5s_x1_n3";
    EXPECT_EQ(fs.kind(d + "/S0007_DARK_0.5s_x3_0001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(d + "/stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARKS/0.5s_x1.fits"), Kind::File);
    // No date: NODATE with its own S number.
    EXPECT_EQ(fs.kind(nn + "/RAWS/NT_10s_x1_n2_S0008/NT_10s_x1_n2_S0008_001.fits"), Kind::File);
    // The orphan stack gets a folder of its own (empty once its JPEG is in STACKED).
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS/2026-12-04/STACKED/M31_5s_x1_n10_20261204220000.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS/2026-12-04/RAWS/M31_5s_x1_n10_20261204220000"), Kind::Dir);
    // Captures: STACKED, exposure and gain not known (no shots.txt); the emptied SHOTS removed.
    EXPECT_EQ(fs.kind(n5 + "/STACKED/NT_NA_xNA_n1_20261205213012.jpg"), Kind::File);  // the full UTC time
    EXPECT_EQ(fs.kind(nn + "/STACKED/NT_NA_xNA_n1_S0002.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/SHOTS"), Kind::None);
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
    // The old move's "-1" (before this layout), then the new tree's "-2" for the second folder of one base.
    const std::string b = "M42_20s_x4_n20_20261206023000";
    EXPECT_EQ(fs.kind(n5 + "/RAWS/" + b + "/" + b + "_001.fits"), Kind::File);  // the one that was there
    EXPECT_EQ(fs.kind(n5 + "/RAWS/" + b + "-2/" + b + "-2_001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/RAWS/" + b + "-2/" + b + "-2.txt"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/STACKED/" + b + "-2.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/STACKED/NT_NA_xNA_n1_20261205213012.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/STACKED/NT_NA_xNA_n1_20261205213012-2.jpg"), Kind::File);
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
    const std::string n5 = "/sd/OAFE/NIGHTS/2026-12-05", b = "M42_20s_x4_n20_20261206023000";
    EXPECT_EQ(fs.kind(n5 + "/STACKED/" + b + ".jpg"), Kind::File);
    EXPECT_EQ(fs.kind(n5 + "/RAWS/" + b + "/" + b + ".fits"), Kind::File);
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
    const std::string n4 = "/sd/OAFE/NIGHTS/2026-12-04", b = "M31_5s_x1_n10_20261204220000";
    EXPECT_EQ(fs.kind(n4 + "/STACKED/" + b + ".jpg"), Kind::File);
    EXPECT_EQ(fs.kind(n4 + "/RAWS/" + b + "/" + b + ".fits"), Kind::File);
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
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS/NODATE/STACKED/M42_1s_x1_n2_S0003.jpg"), Kind::File);
    EXPECT_EQ(fs.removes, 0);
    // The next mount: its run folder has moved on, so the stack left behind is an orphan now and is filed as an item
    // of its own ("-2", a JPEG alone); the mount after that changes nothing.
    Report again = check(fs, "/sd");
    EXPECT_EQ(again.errors, 0);
    EXPECT_EQ(fs.kind("/sd/OAFE/STACK/S0003_M42_1s_x2_stack.jpg"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAFE/NIGHTS/NODATE/STACKED/M42_1s_x1_n2_S0003-2.jpg"), Kind::File);
    const auto after = fs.nodes;
    again            = check(fs, "/sd");
    EXPECT_EQ(again.moved, 0);
    EXPECT_EQ(fs.nodes, after);
    EXPECT_EQ(fs.removes, 0);
}

namespace
{
const std::string kN5 = "/sd/OAFE/NIGHTS/2026-12-05", kNN = "/sd/OAFE/NIGHTS/NODATE";

// A card as v0.21.0 wrote it (old-form SESSIONS, SHOTS with shots.txt), with task 2's new-form SESSIONS beside them.
void v021Card(FakeFs &fs)
{
    fullTree(fs);
    for (const std::string &d : {kN5, kN5 + "/SESSIONS", kN5 + "/SHOTS", kNN, kNN + "/SESSIONS", kN5 + "/RAWS"})
        fs.dir(d);
    // Old form, dated, stacked: frames 0001.., stack.*, session.txt.
    const std::string a = kN5 + "/SESSIONS/213000_M42_20s_x4_n3";
    fs.dir(a);
    for (const char *f : {"0001.fits", "0002.fits", "0003.fits", "stack.jpg", "stack.fits", "session.txt"})
        fs.file(a + "/" + f);
    // Old form at a site east (Japan): its session.txt's night_noon_utc files 11:00 UTC on 12-05, not 12-06.
    const std::string j = kN5 + "/SESSIONS/110000_M31_5s_x1_n1";
    fs.dir(j);
    fs.file(j + "/0001.fits");
    fs.file(j + "/session.txt");
    fs.text[j + "/session.txt"] = "mode=custom\ntype=light\nnight_noon_utc=2026-12-05T03:00:00Z\nsite_lon=135.000\n";
    // Old form, no target, no clock.
    const std::string s = kNN + "/SESSIONS/S0005_10s_x1_n2";
    fs.dir(s);
    fs.file(s + "/0001.fits");
    fs.file(s + "/0002.fits");
    // New form whose RAWS name is taken already: -2, its files renamed with it.
    const std::string b = "M13_1s_x1_n1_20261205230000";
    fs.dir(kN5 + "/RAWS/" + b);
    fs.file(kN5 + "/RAWS/" + b + "/" + b + "_001.fits");
    fs.dir(kN5 + "/SESSIONS/" + b);
    fs.file(kN5 + "/SESSIONS/" + b + "/" + b + "_001.fits");
    fs.file(kN5 + "/SESSIONS/" + b + "/" + b + ".txt");
    fs.file(kN5 + "/SESSIONS/" + b + "/" + b + ".jpg");
    fs.file(kN5 + "/SESSIONS/stray.txt");  // not ours: left
    // Shots: an old short head (a Live JPEG: exposure "auto"), FITS with and without a shots.txt line.
    fs.file(kN5 + "/SHOTS/213012_M42.jpg");
    fs.file(kN5 + "/SHOTS/20261205220000_SHOT.fits");
    fs.file(kN5 + "/SHOTS/20261205221500_M31.fits");
    fs.file(kN5 + "/SHOTS/shots.txt");
    fs.text[kN5 + "/SHOTS/shots.txt"] =
        "time=2026-12-05T21:30:12Z file=213012_M42.jpg exposure=auto gain=auto target=M42\n"
        "time=2026-12-05T22:00:00Z file=20261205220000_SHOT.fits exposure=2.000 gain=4 target=\n";
}
}  // namespace

TEST(SdCheckTest, V021CardMovesIntoStackedAndRaws)
{
    FakeFs fs;
    v021Card(fs);
    const int files = fs.files();
    const Report r  = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.removes, 0);
    EXPECT_EQ(fs.files(), files);
    const std::string a = "M42_20s_x4_n3_20261205213000", ra = kN5 + "/RAWS/" + a;
    for (const std::string &f : {a + "_001.fits", a + "_002.fits", a + "_003.fits", a + ".fits", a + ".txt"})
        EXPECT_EQ(fs.kind(ra + "/" + f), Kind::File) << f;
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + a + ".jpg"), Kind::File);
    const std::string j = "M31_5s_x1_n1_20261205110000";  // night_noon_utc, not the noon UTC rule's 20261206110000
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + j + "/" + j + "_001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + j + "/" + j + ".txt"), Kind::File);
    const std::string s = "NT_10s_x1_n2_S0005";
    EXPECT_EQ(fs.kind(kNN + "/RAWS/" + s + "/" + s + "_002.fits"), Kind::File);
    const std::string b = "M13_1s_x1_n1_20261205230000";
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + b + "/" + b + "_001.fits"), Kind::File);  // the one there, untouched
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + b + "-2/" + b + "-2_001.fits"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + b + "-2/" + b + "-2.txt"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + b + "-2.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/SESSIONS/stray.txt"), Kind::File);  // SESSIONS keeps what is not ours
    EXPECT_EQ(fs.kind(kNN + "/SESSIONS"), Kind::None);
    // Shots: STACKED for a JPEG, RAWS/<base>/<base>.fits for a FITS; values only from a FITS line.
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/M42_NA_xNA_n1_20261205213012.jpg"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/NT_2s_x4_n1_20261205220000/NT_2s_x4_n1_20261205220000.fits"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/M31_NA_xNA_n1_20261205221500/M31_NA_xNA_n1_20261205221500.fits"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/SHOTS/shots.txt"), Kind::File);  // stays, and SHOTS with it
    EXPECT_EQ(r.left, 1);
    EXPECT_EQ(r.unstacked, 3);  // M31 (110000), S0005 and the M13 that was there
    const auto after   = fs.nodes;
    const Report again = check(fs, "/sd");
    EXPECT_EQ(again.moved, 0);
    EXPECT_EQ(again.errors, 0);
    EXPECT_EQ(fs.nodes, after);
}

// A cut (power, a pulled card) after any single change, then a full mount: always the same card as one uncut mount.
TEST(SdCheckTest, CutAfterEveryChangeEndsTheSame)
{
    auto card = [](FakeFs &fs) {
        v021Card(fs);
        oldCard(fs);  // and a card from before the nights tree on top
    };
    FakeFs ref;
    card(ref);
    check(ref, "/sd");
    int cuts = 0;
    for (int k = 0;; ++k)
    {
        FakeFs fs;
        card(fs);
        fs.budget = k;
        check(fs, "/sd");
        const bool cut = fs.budget == 0;
        fs.budget      = -1;
        const Report r = check(fs, "/sd");
        EXPECT_EQ(r.errors, 0) << "cut after " << k;
        EXPECT_EQ(fs.removes, 0);
        EXPECT_EQ(fs.nodes, ref.nodes) << "cut after " << k << " changes";
        if (!cut)
            break;
        ++cuts;
    }
    EXPECT_GT(cuts, 40);
}

// The cap: at most kMoveCap renames a mount, then the next mount goes on.
TEST(SdCheckTest, MovesAreCappedPerMount)
{
    FakeFs fs;
    fullTree(fs);
    fs.dir(kN5);
    fs.dir(kN5 + "/SHOTS");
    for (int i = 0; i < kMoveCap + 5; ++i)
    {
        char name[40];
        std::snprintf(name, sizeof(name), "/SHOTS/2026120522%02d%02d_M42.jpg", i / 60 % 60, i % 60);
        fs.file(kN5 + name);
    }
    Report r = check(fs, "/sd");
    EXPECT_TRUE(r.more);
    EXPECT_EQ(r.moved, kMoveCap);
    EXPECT_NE(reportText(r, "0.21.1").find("at the next mount"), std::string::npos);
    r = check(fs, "/sd");
    EXPECT_FALSE(r.more);
    EXPECT_EQ(r.moved, 5);
    EXPECT_EQ(fs.kind(kN5 + "/SHOTS"), Kind::None);
}

// A RAWS folder whose JPEG is still inside (a cut after its move) gets it moved; a STACKED JPEG alone is fine.
TEST(SdCheckTest, RawsJpegInsideMovesToStacked)
{
    FakeFs fs;
    fullTree(fs);
    const std::string b = "M42_1s_x1_n1_20261205213000", c = "M31_1s_x1_n1_20261205220000";
    for (const std::string &d : {kN5, kN5 + "/RAWS", kN5 + "/RAWS/" + b, kN5 + "/STACKED"})
        fs.dir(d);
    fs.file(kN5 + "/RAWS/" + b + "/" + b + ".jpg");
    fs.file(kN5 + "/STACKED/" + c + ".jpg");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + b + ".jpg"), Kind::File);
    EXPECT_EQ(fs.kind(kN5 + "/RAWS/" + b + "/" + b + ".jpg"), Kind::None);
    EXPECT_EQ(fs.kind(kN5 + "/STACKED/" + c + ".jpg"), Kind::File);
    EXPECT_EQ(r.unstacked, 0);
}
