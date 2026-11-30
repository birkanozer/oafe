#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "core/UpdateApi.hpp"

using namespace bridge::updapi;

namespace
{
bool ver(const char *s, Version &v)
{
    return parseVersion(s, std::strlen(s), v);
}

Cmd cmd(const char *json, char *tag, bool *down = nullptr)
{
    bool d = false;
    const Cmd c = parseCmd(json, std::strlen(json), tag, 16, d);
    if (down)
        *down = d;
    return c;
}

const char *kHex = "4f8713199a0a5a970b811e99c8fc322f7ea1618e20dacbcc5bcaa7fc70d831f3d8d67315f682483bf7be6b429168377629db2dbed3fad93cb47306898c5fa707";
}  // namespace

TEST(UpdateApiTest, Versions)
{
    Version a{}, b{};
    ASSERT_TRUE(ver("0.12.0", a));
    ASSERT_TRUE(ver("v0.13.0", b));
    EXPECT_LT(compare(a, b), 0);
    EXPECT_GT(compare(b, a), 0);
    ASSERT_TRUE(ver("v0.12.0", b));
    EXPECT_EQ(compare(a, b), 0);
    ASSERT_TRUE(ver("1.0.10", b));
    ASSERT_TRUE(ver("1.0.9", a));
    EXPECT_GT(compare(b, a), 0);  // numeric, not text
    for (const char *bad : {"", "v", "1.2", "1.2.3.4", "1.2.3a", "1..3", "1.2.3 ", "V1.2.3", "1.2.1000", "-1.2.3", "vv1.2.3"})
        EXPECT_FALSE(ver(bad, a)) << bad;
    EXPECT_TRUE(validTag("v0.13.0", 7));
    EXPECT_FALSE(validTag("0.13.0", 6));  // tags carry the v
}

TEST(UpdateApiTest, TagFromLocation)
{
    char tag[16];
    EXPECT_TRUE(tagFromLocation("https://github.com/birkanozer/oae-firmware/releases/tag/v0.12.0", tag, sizeof(tag)));
    EXPECT_STREQ(tag, "v0.12.0");
    EXPECT_TRUE(tagFromLocation("/o/r/releases/tag/v1.2.3?x=1", tag, sizeof(tag)));
    EXPECT_STREQ(tag, "v1.2.3");
    EXPECT_FALSE(tagFromLocation("https://github.com/o/r/releases", tag, sizeof(tag)));  // no release yet
    EXPECT_FALSE(tagFromLocation("https://github.com/o/r/releases/tag/nightly", tag, sizeof(tag)));
    EXPECT_FALSE(tagFromLocation("https://github.com/o/r/releases/tag/v1.2.3/x", tag, sizeof(tag)));
    EXPECT_FALSE(tagFromLocation(nullptr, tag, sizeof(tag)));
    EXPECT_FALSE(tagFromLocation("/releases/tag/v1.2.3", tag, 6));  // does not fit
}

TEST(UpdateApiTest, Commands)
{
    char tag[16] = "";
    EXPECT_EQ(cmd("{\"check\":true}", tag), Cmd::Check);
    EXPECT_EQ(cmd("{\"github\":\"latest\"}", tag), Cmd::Latest);
    EXPECT_EQ(cmd("{\"github\":\"v0.13.0\"}", tag), Cmd::Tag);
    EXPECT_STREQ(tag, "v0.13.0");
    bool down = true;
    EXPECT_EQ(cmd("{\"github\":\"latest\"}", tag, &down), Cmd::Latest);
    EXPECT_FALSE(down);
    EXPECT_EQ(cmd("{\"github\":\"v0.12.1\",\"downgrade\":true}", tag, &down), Cmd::Tag);
    EXPECT_TRUE(down);
    EXPECT_EQ(cmd("{\"check\":true,\"downgrade\":true}", tag), Cmd::Invalid);  // a check installs nothing
    EXPECT_EQ(cmd("{\"github\":\"latest\",\"downgrade\":1}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("{\"check\":false}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("{\"github\":\"0.13.0\"}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("{\"github\":\"v0.13.0/../x\"}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("{\"github\":\"https://evil/x.bin\"}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("{\"check\":true,\"github\":\"latest\"}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("{}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("{\"github\":1}", tag), Cmd::Invalid);
    EXPECT_EQ(cmd("nope", tag), Cmd::Invalid);
}

TEST(UpdateApiTest, Urls)
{
    char u[128];
    EXPECT_GT(latestUrl("o/r", u, sizeof(u)), 0u);
    EXPECT_STREQ(u, "https://github.com/o/r/releases/latest");
    EXPECT_GT(assetUrl("o/r", "v1.2.3", "bridge-firmware.bin.sig", u, sizeof(u)), 0u);
    EXPECT_STREQ(u, "https://github.com/o/r/releases/download/v1.2.3/bridge-firmware.bin.sig");
    EXPECT_EQ(assetUrl("o/r", "v1.2.3", "bridge-firmware.bin", u, 20), 0u);
}

TEST(UpdateApiTest, StatusJson)
{
    Status s{};
    s.phase    = Phase::Downloading;
    std::strcpy(s.latest, "v0.13.0");
    s.got      = 1000;
    s.total    = 2000;
    s.internet = true;
    s.quiet    = true;
    char out[256];
    ASSERT_GT(statusJson(s, "0.12.0", out, sizeof(out)), 0u);
    EXPECT_STREQ(out, "{\"phase\":\"downloading\",\"current\":\"0.12.0\",\"latest\":\"v0.13.0\",\"newer\":true,\"got\":1000,"
                      "\"total\":2000,\"internet\":true,\"quiet\":true,\"rebooting\":false}");
    s.phase = Phase::Failed;
    s.error = "signature";
    std::strcpy(s.latest, "v0.12.0");
    ASSERT_GT(statusJson(s, "0.12.0", out, sizeof(out)), 0u);
    EXPECT_NE(std::strstr(out, "\"newer\":false"), nullptr);
    EXPECT_NE(std::strstr(out, ",\"error\":\"signature\"}"), nullptr);
    s.phase     = Phase::Idle;
    s.latest[0] = '\0';
    ASSERT_GT(statusJson(s, "0.12.0", out, sizeof(out)), 0u);
    EXPECT_NE(std::strstr(out, "\"latest\":\"\",\"newer\":false"), nullptr);
    EXPECT_EQ(std::strstr(out, "error"), nullptr);  // only when failed
    EXPECT_EQ(statusJson(s, "0.12.0", out, 20), 0u);
}

TEST(UpdateApiTest, SigFile)
{
    char ver[12];
    uint8_t sig[64];
    const std::string good = std::string("0.13.0:") + kHex;
    EXPECT_TRUE(parseSigFile((good + "\n").c_str(), good.size() + 1, ver, sizeof(ver), sig));
    EXPECT_STREQ(ver, "0.13.0");
    EXPECT_EQ(sig[0], 0x4f);
    EXPECT_EQ(sig[63], 0x07);
    EXPECT_FALSE(parseSigFile("", 0, ver, sizeof(ver), sig));
    for (const std::string &bad : {std::string(kHex),                          // pre-version format
                                   std::string("v0.13.0:") + kHex,             // no v
                                   std::string("0.13:") + kHex,                // not a version
                                   std::string("0.13.0 ") + kHex,              // wrong separator
                                   std::string("0.13.0:") + (kHex + 2),        // short
                                   std::string("1234.0.0:") + kHex,            // too long a field
                                   good + "x"})
        EXPECT_FALSE(parseSigFile(bad.c_str(), bad.size(), ver, sizeof(ver), sig)) << bad;
    EXPECT_FALSE(parseSigFile(good.c_str(), good.size(), ver, 6, sig));  // version does not fit
}

TEST(UpdateApiTest, RollbackRule)
{
    EXPECT_EQ(versionAllowed("0.13.0", "0.12.0", false), Allow::Ok);
    EXPECT_EQ(versionAllowed("1.0.0", "0.99.99", false), Allow::Ok);
    EXPECT_EQ(versionAllowed("0.12.0", "0.12.0", false), Allow::NotNewer);  // a reinstall needs the confirm too
    EXPECT_EQ(versionAllowed("0.11.3", "0.12.0", false), Allow::NotNewer);
    EXPECT_EQ(versionAllowed("0.9.0", "0.10.0", false), Allow::NotNewer);  // numeric, not text
    EXPECT_EQ(versionAllowed("0.11.3", "0.12.0", true), Allow::Ok);        // explicit downgrade
    EXPECT_EQ(versionAllowed("0.12.0", "0.12.0", true), Allow::Ok);
    EXPECT_EQ(versionAllowed("x", "0.12.0", true), Allow::Bad);
    EXPECT_EQ(versionAllowed("0.13.0", "garbage", false), Allow::Bad);
    EXPECT_EQ(versionAllowed(nullptr, "0.12.0", true), Allow::Bad);
}

TEST(UpdateApiTest, DrainStep)
{
    EXPECT_EQ(drainStep(10000, 65536, 2048), 2048u);
    EXPECT_EQ(drainStep(100, 65536, 2048), 100u);
    EXPECT_EQ(drainStep(10000, 500, 2048), 500u);  // the budget ends it
    EXPECT_EQ(drainStep(0, 500, 2048), 0u);
    EXPECT_EQ(drainStep(10000, 0, 2048), 0u);
}
