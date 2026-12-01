#include <gtest/gtest.h>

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
};

void fullTree(FakeFs &fs)
{
    for (const char *d : {"/sd/OAFE", "/sd/OAFE/RAW", "/sd/OAFE/STACK", "/sd/OAFE/DARK", "/sd/OAFE/CATALOG", "/sd/OAFE/FIRMWARE",
                          "/sd/OAFE/BACKUP", "/sd/DCIM"})
        fs.dir(d);
}
}  // namespace

TEST(SdCheckTest, EmptyCardGetsTheWholeTree)
{
    FakeFs fs;
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.created, 8);
    EXPECT_EQ(r.errors, 0);
    for (const char *d : {"/sd/OAFE", "/sd/OAFE/RAW", "/sd/OAFE/STACK", "/sd/OAFE/DARK", "/sd/OAFE/CATALOG", "/sd/OAFE/FIRMWARE",
                          "/sd/OAFE/BACKUP", "/sd/DCIM"})
        EXPECT_EQ(fs.kind(d), Kind::Dir) << d;
    char json[512];
    ASSERT_TRUE(reportJson(r, json, sizeof(json)));
    EXPECT_EQ(std::string(json), R"({"state":"repaired","created":8,"renamed":0,"removed":0,"restored":false,"unstacked":0,"errors":0,"sessions":[]})");
}

TEST(SdCheckTest, HealthyCardIsLeftAlone)
{
    FakeFs fs;
    fullTree(fs);
    fs.file("/sd/DCIM/OAE_0001.jpg");
    fs.dir("/sd/OAFE/RAW/S0001_M42");
    fs.file("/sd/OAFE/RAW/S0001_M42/S0001_M42_0001.fits");
    fs.file("/sd/OAFE/STACK/S0001_M42_stack.jpg");
    fs.file("/sd/OAFE/CATALOG/stars.bin");
    const auto before = fs.nodes;
    const Report r    = check(fs, "/sd");
    EXPECT_EQ(fs.nodes, before);
    EXPECT_EQ(r.created + r.renamed + r.removed + r.unstacked + r.errors, 0);
    char json[512];
    ASSERT_TRUE(reportJson(r, json, sizeof(json)));
    EXPECT_NE(std::string(json).find(R"("state":"ok")"), std::string::npos);
}

TEST(SdCheckTest, FileInAFoldersPlaceIsMovedAside)
{
    FakeFs fs;
    fullTree(fs);
    fs.nodes.erase("/sd/DCIM");
    fs.file("/sd/DCIM");
    fs.file("/sd/DCIM.bad-1");  // an earlier one: the next free number is taken
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.renamed, 1);
    EXPECT_EQ(r.created, 1);
    EXPECT_EQ(fs.kind("/sd/DCIM"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/DCIM.bad-2"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/DCIM.bad-1"), Kind::File);  // never touched
    ASSERT_FALSE(r.actions.empty());
    EXPECT_EQ(r.actions[0], "renamed /DCIM -> /DCIM.bad-2");
}

TEST(SdCheckTest, OafeAsAFileIsMovedAside)
{
    FakeFs fs;
    fs.file("/sd/OAFE");
    fs.dir("/sd/DCIM");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.renamed, 1);
    EXPECT_EQ(r.created, 7);
    EXPECT_EQ(fs.kind("/sd/OAFE.bad-1"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG"), Kind::Dir);
}

TEST(SdCheckTest, TempFilesGoUserDataStays)
{
    FakeFs fs;
    fullTree(fs);
    fs.file("/sd/OAFE/CATALOG/stars.bin.part");
    fs.file("/sd/OAFE/STACK/x.PART");  // FAT short names come upper case
    fs.file("/sd/DCIM/OAE_0002.jpg");
    fs.file("/sd/OAFE/DARK/5s_g1_dark.fits");
    fs.dir("/sd/OAFE/RAW/old.part");  // a folder with that name is not a temp file
    fs.file("/sd/OAFE/RAW/a.partial");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.removed, 2);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin.part"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAFE/STACK/x.PART"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/DCIM/OAE_0002.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARK/5s_g1_dark.fits"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW/old.part"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW/a.partial"), Kind::File);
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
    fs.dir("/sd/OAFE/RAW/S0001_M42");
    fs.file("/sd/OAFE/STACK/S0001_M42_stack.jpg");
    fs.dir("/sd/OAFE/RAW/S0002_M31");
    fs.file("/sd/OAFE/STACK/S0002_M31_stack.fits");  // FITS written, JPEG not: still re-stackable, but has a stack
    fs.dir("/sd/OAFE/RAW/20261130-213000_M13_10s_x30");
    fs.file("/sd/OAFE/RAW/20261130-213000_M13_10s_x30/f_0001.fits");
    fs.dir("/sd/OAFE/RAW/S0004_bad\"name");
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.unstacked, 2);
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW/20261130-213000_M13_10s_x30/f_0001.fits"), Kind::File);
    char json[512];
    ASSERT_TRUE(reportJson(r, json, sizeof(json)));
    // A name with a quote is counted, not listed.
    EXPECT_NE(std::string(json).find(R"("unstacked":2,"errors":0,"sessions":["20261130-213000_M13_10s_x30"])"),
              std::string::npos)
        << json;
    const std::string text = reportText(r, "0.14.0");
    EXPECT_NE(text.find("OAFE bridge 0.14.0"), std::string::npos);
    EXPECT_NE(text.find("/OAFE/RAW/20261130-213000_M13_10s_x30"), std::string::npos);
}

TEST(SdCheckTest, FailuresAreCountedAndTheRestGoesOn)
{
    FakeFs fs;
    fs.failMkdir["/sd/OAFE/DARK"] = true;
    fs.dir("/sd/OAFE");
    fs.dir("/sd/OAFE/STACK");
    fs.file("/sd/OAFE/STACK/a.part");
    fs.failRemove["/sd/OAFE/STACK/a.part"] = true;
    const Report r = check(fs, "/sd");
    EXPECT_EQ(r.errors, 2);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG"), Kind::Dir);
    EXPECT_EQ(fs.kind("/sd/DCIM"), Kind::Dir);
    char json[512];
    ASSERT_TRUE(reportJson(r, json, sizeof(json)));
    EXPECT_NE(std::string(json).find(R"("state":"errors")"), std::string::npos);
}

TEST(SdCheckTest, ReportListsAreCapped)
{
    FakeFs fs;
    fullTree(fs);
    for (int i = 0; i < 30; ++i)
    {
        fs.file("/sd/DCIM/t" + std::to_string(i) + ".part");
        fs.dir("/sd/OAFE/RAW/S" + std::to_string(1000 + i) + "_X");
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

// A card from before the OAFE rename: /OAE becomes /OAFE in one rename, every file with it.
TEST(SdCheckTest, OldFolderBecomesOafe)
{
    FakeFs fs;
    for (const char *d : {"/sd/OAE", "/sd/OAE/RAW", "/sd/OAE/STACK", "/sd/OAE/CATALOG", "/sd/DCIM"})
        fs.dir(d);
    fs.dir("/sd/OAE/RAW/S0001_M42");
    fs.file("/sd/OAE/RAW/S0001_M42/S0001_M42_0001.fits");
    fs.file("/sd/OAE/STACK/S0001_M42_stack.jpg");
    fs.file("/sd/OAE/CATALOG/stars.bin");
    const Report r = check(fs, "/sd");
    EXPECT_TRUE(r.migrated);
    EXPECT_FALSE(r.oldKept);
    EXPECT_EQ(r.errors, 0);
    EXPECT_EQ(r.created, 3);  // only /OAFE/DARK, /OAFE/FIRMWARE and /OAFE/BACKUP were missing
    EXPECT_EQ(r.unstacked, 0);
    EXPECT_EQ(fs.kind("/sd/OAE"), Kind::None);
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW/S0001_M42/S0001_M42_0001.fits"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/STACK/S0001_M42_stack.jpg"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/CATALOG/stars.bin"), Kind::File);
    EXPECT_EQ(fs.kind("/sd/OAFE/DARK"), Kind::Dir);
    ASSERT_FALSE(r.actions.empty());
    EXPECT_EQ(r.actions[0], "renamed /OAE -> /OAFE");
    EXPECT_NE(reportText(r, "1.0.0").find("renamed /OAE -> /OAFE"), std::string::npos);
    char json[512];
    ASSERT_TRUE(reportJson(r, json, sizeof(json)));
    EXPECT_NE(std::string(json).find(R"("state":"repaired")"), std::string::npos);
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
    char json[512];
    ASSERT_TRUE(reportJson(r, json, sizeof(json)));
    EXPECT_NE(std::string(json).find(R"("state":"ok")"), std::string::npos);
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
    EXPECT_EQ(fs.kind("/sd/OAFE/RAW"), Kind::Dir);  // the new tree is made anyway; the next mount reports both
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
