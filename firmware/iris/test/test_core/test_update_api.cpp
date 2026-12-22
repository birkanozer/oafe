#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "core/UpdateApi.hpp"

using namespace iris::updapi;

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

TEST(UpdateApiTest, BetaVersions)
{
    Version a{}, b{};
    ASSERT_TRUE(ver("0.16.0-beta.1", a));
    EXPECT_EQ(a.beta, 1);
    ASSERT_TRUE(ver("v0.16.0-beta.2", b));
    EXPECT_LT(compare(a, b), 0);  // beta.1 < beta.2
    ASSERT_TRUE(ver("0.16.0", b));
    EXPECT_LT(compare(a, b), 0);  // a beta < its stable release
    EXPECT_GT(compare(b, a), 0);
    ASSERT_TRUE(ver("0.16.0-beta.10", b));
    ASSERT_TRUE(ver("0.16.0-beta.9", a));
    EXPECT_GT(compare(b, a), 0);  // numeric, not text
    ASSERT_TRUE(ver("0.15.9", a));
    EXPECT_GT(compare(b, a), 0);  // 0.16.0-beta.10 > 0.15.9
    ASSERT_TRUE(ver("0.16.1-beta.1", a));
    ASSERT_TRUE(ver("0.16.0", b));
    EXPECT_GT(compare(a, b), 0);
    for (const char *bad : {"0.16.0-beta", "0.16.0-beta.", "0.16.0-beta.0", "0.16.0-beta.01", "0.16.0-rc.1", "0.16.0-beta.1000",
                            "0.16.0-beta.1x", "0.16.0-", "0.16.0beta.1", "0.16.0-BETA.1"})
        EXPECT_FALSE(ver(bad, a)) << bad;
    EXPECT_TRUE(validTag("v0.16.0-beta.3", 14));
    char out[kTagCap];
    ASSERT_TRUE(ver("999.999.999-beta.999", a));
    ASSERT_TRUE(formatVersion(a, out, sizeof(out)));
    EXPECT_STREQ(out, "999.999.999-beta.999");
    EXPECT_EQ(std::strlen(out), kVersionMax);
    EXPECT_FALSE(formatVersion(a, out, 10));
    ASSERT_TRUE(ver("0.16.0", a));
    ASSERT_TRUE(formatVersion(a, out, sizeof(out)));
    EXPECT_STREQ(out, "0.16.0");
}

TEST(UpdateApiTest, Channels)
{
    Channel c = Channel::Beta;
    EXPECT_TRUE(parseChannel("stable", 6, c));
    EXPECT_EQ(c, Channel::Stable);
    EXPECT_TRUE(parseChannel("beta", 4, c));
    EXPECT_EQ(c, Channel::Beta);
    EXPECT_FALSE(parseChannel("Beta", 4, c));
    EXPECT_FALSE(parseChannel("", 0, c));
    EXPECT_STREQ(channelName(Channel::Stable), "stable");
    EXPECT_STREQ(channelName(Channel::Beta), "beta");
    Version v{};
    ASSERT_TRUE(ver("0.16.0-beta.1", v));
    EXPECT_FALSE(inChannel(v, Channel::Stable));
    EXPECT_TRUE(inChannel(v, Channel::Beta));
    ASSERT_TRUE(ver("0.16.0", v));
    EXPECT_TRUE(inChannel(v, Channel::Stable));
    EXPECT_TRUE(inChannel(v, Channel::Beta));  // the beta channel sees stable releases too

    // The feed: a stable Iris never sees a beta; a beta Iris takes whichever is newest.
    const std::string feed = "<link href=\"https://github.com/o/r/releases/tag/v0.16.0-beta.2\"/>"
                             "<link href=\"https://github.com/o/r/releases/tag/v0.15.0\"/>"
                             "<link href=\"https://github.com/o/r/releases/tag/v0.16.0-beta.1\"/>";
    char tag[kTagCap];
    TagScan stable(Channel::Stable), beta(Channel::Beta);
    stable.feed(feed.data(), feed.size());
    beta.feed(feed.data(), feed.size());
    ASSERT_TRUE(stable.best(tag, sizeof(tag)));
    EXPECT_STREQ(tag, "v0.15.0");
    ASSERT_TRUE(beta.best(tag, sizeof(tag)));
    EXPECT_STREQ(tag, "v0.16.0-beta.2");
    const std::string more = "<link href=\"https://github.com/o/r/releases/tag/v0.16.0\"/>";
    beta.feed(more.data(), more.size());
    ASSERT_TRUE(beta.best(tag, sizeof(tag)));
    EXPECT_STREQ(tag, "v0.16.0");  // the stable release outranks its betas
    TagScan none(Channel::Stable);
    const std::string onlyBeta = "/releases/tag/v0.17.0-beta.1\"";
    none.feed(onlyBeta.data(), onlyBeta.size());
    EXPECT_FALSE(none.best(tag, sizeof(tag)));

    // The channel command, and the "ahead" flag after a switch back to Stable.
    char t[kTagCap] = "";
    bool down = false;
    Channel got = Channel::Stable;
    EXPECT_EQ(parseCmd("{\"channel\":\"beta\"}", 18, t, sizeof(t), down, &got), Cmd::SetChannel);
    EXPECT_EQ(got, Channel::Beta);
    EXPECT_EQ(parseCmd("{\"channel\":\"nightly\"}", 21, t, sizeof(t), down, &got), Cmd::Invalid);
    EXPECT_EQ(parseCmd("{\"channel\":\"beta\",\"check\":true}", 31, t, sizeof(t), down, &got), Cmd::Invalid);
    EXPECT_EQ(parseCmd("{\"github\":\"v0.16.0-beta.1\"}", 27, t, sizeof(t), down, &got), Cmd::Tag);
    EXPECT_STREQ(t, "v0.16.0-beta.1");
    Status s{};
    std::strcpy(s.latest, "v0.16.0");
    s.channel  = Channel::Stable;
    s.official = true;
    char out[320];
    ASSERT_GT(statusJson(s, "0.17.0-beta.1", out, sizeof(out)), 0u);
    EXPECT_NE(std::strstr(out, "\"newer\":false"), nullptr);
    EXPECT_NE(std::strstr(out, "\"channel\":\"stable\",\"official\":true,\"ahead\":true"), nullptr);
    std::strcpy(s.latest, "v0.17.0");
    ASSERT_GT(statusJson(s, "0.17.0-beta.1", out, sizeof(out)), 0u);
    EXPECT_NE(std::strstr(out, "\"newer\":true"), nullptr);  // the stable release is newer than its beta
    EXPECT_NE(std::strstr(out, "\"ahead\":false"), nullptr);
}

TEST(UpdateApiTest, TagFromLocation)
{
    char tag[16];
    EXPECT_TRUE(tagFromLocation("https://github.com/birkanozer/openastrocam/releases/tag/v0.12.0", tag, sizeof(tag)));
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
    EXPECT_GT(assetUrl("o/r", "v1.2.3", "iris-firmware.bin.sig", u, sizeof(u)), 0u);
    EXPECT_STREQ(u, "https://github.com/o/r/releases/download/v1.2.3/iris-firmware.bin.sig");
    EXPECT_EQ(assetUrl("o/r", "v1.2.3", "iris-firmware.bin", u, 20), 0u);
}

TEST(UpdateApiTest, HostOf)
{
    char h[48];
    EXPECT_TRUE(hostOf("https://github.com/o/r/releases/download/v1/x.sig", h, sizeof(h)));
    EXPECT_STREQ(h, "github.com");
    EXPECT_TRUE(hostOf("https://release-assets.githubusercontent.com/github-production-release-asset/1?sp=r&sig=a%2F", h, sizeof(h)));
    EXPECT_STREQ(h, "release-assets.githubusercontent.com");
    EXPECT_TRUE(hostOf("http://mirror.example:8080/a", h, sizeof(h)));  // the port is not part of the host
    EXPECT_STREQ(h, "mirror.example");
    EXPECT_TRUE(hostOf("https://github.com", h, sizeof(h)));  // no path
    EXPECT_STREQ(h, "github.com");
    EXPECT_TRUE(hostOf("https://github.com?x=1", h, sizeof(h)));
    EXPECT_STREQ(h, "github.com");
    EXPECT_FALSE(hostOf("/o/r/releases/tag/v1", h, sizeof(h)));  // a relative Location has no host
    EXPECT_FALSE(hostOf("github.com/o", h, sizeof(h)));
    EXPECT_FALSE(hostOf("https:///x", h, sizeof(h)));
    EXPECT_FALSE(hostOf("https://github.com/o", h, 6));  // does not fit
    EXPECT_FALSE(hostOf(nullptr, h, sizeof(h)));
}

TEST(UpdateApiTest, OnlyAFailedConnectionIsRetried)
{
    EXPECT_TRUE(retryOpen(-1));    // connection, handshake or timeout failed
    EXPECT_FALSE(retryOpen(-2));   // out of memory: a retry cannot help
    EXPECT_FALSE(retryOpen(-3));   // a refused redirect fails again
    EXPECT_FALSE(retryOpen(200));
    EXPECT_FALSE(retryOpen(302));
    EXPECT_FALSE(retryOpen(404));  // no such asset
    EXPECT_FALSE(retryOpen(403));
    EXPECT_FALSE(retryOpen(429));
    EXPECT_FALSE(retryOpen(500));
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
                      "\"total\":2000,\"internet\":true,\"quiet\":true,\"rebooting\":false,\"channel\":\"stable\","
                      "\"official\":false,\"ahead\":false}");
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

TEST(UpdateApiTest, BetaSigFile)
{
    char ver[kVersionMax + 1];
    uint8_t sig[64];
    const std::string good = std::string("0.16.0-beta.12:") + kHex;
    EXPECT_TRUE(parseSigFile(good.c_str(), good.size(), ver, sizeof(ver), sig));
    EXPECT_STREQ(ver, "0.16.0-beta.12");
    // 15 characters are signed (OacSig signedMessage, tools/sign_release.py VERSION_MAX): a longer version is refused.
    const std::string longest = std::string("0.16.10-beta.10:") + kHex;
    EXPECT_TRUE(parseSigFile(longest.c_str(), longest.size(), ver, sizeof(ver), sig));
    for (const char *v : {"0.16.10-beta.100", "999.999.999-beta.999"})
    {
        const std::string tooLong = std::string(v) + ":" + kHex;
        EXPECT_FALSE(parseSigFile(tooLong.c_str(), tooLong.size(), ver, sizeof(ver), sig)) << v;
    }
    EXPECT_EQ(versionAllowed("0.16.0-beta.2", "0.16.0-beta.1", false), Allow::Ok);
    EXPECT_EQ(versionAllowed("0.16.0", "0.16.0-beta.3", false), Allow::Ok);
    EXPECT_EQ(versionAllowed("0.16.0-beta.3", "0.16.0", false), Allow::NotNewer);  // back to a beta: confirm
    EXPECT_EQ(versionAllowed("0.15.0", "0.16.0-beta.1", false), Allow::NotNewer);  // Beta -> Stable never auto-downgrades
    EXPECT_EQ(versionAllowed("0.15.0", "0.16.0-beta.1", true), Allow::Ok);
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

TEST(UpdateApiTest, UploadTooSlow)
{
    EXPECT_FALSE(uploadTooSlow(9999, 0, 120000, 4096));  // the first 10 s are free (the timeouts end a silent one)
    EXPECT_TRUE(uploadTooSlow(10000, 40959, 120000, 4096));
    EXPECT_FALSE(uploadTooSlow(10000, 40960, 120000, 4096));
    EXPECT_FALSE(uploadTooSlow(119999, 4000000, 120000, 16384));
    EXPECT_TRUE(uploadTooSlow(120000, 4000000, 120000, 16384));
}

TEST(UpdateApiTest, DrainStep)
{
    EXPECT_EQ(drainStep(10000, 65536, 2048), 2048u);
    EXPECT_EQ(drainStep(100, 65536, 2048), 100u);
    EXPECT_EQ(drainStep(10000, 500, 2048), 500u);  // the budget ends it
    EXPECT_EQ(drainStep(0, 500, 2048), 0u);
    EXPECT_EQ(drainStep(10000, 0, 2048), 0u);
}

TEST(UpdateApiTest, TimedStep)
{
    EXPECT_EQ(timedStep(2000000, 0, kLingerMs, 1024), 1024u);
    EXPECT_EQ(timedStep(300, 500, kLingerMs, 1024), 300u);
    EXPECT_EQ(timedStep(0, 500, kLingerMs, 1024), 0u);                    // the whole body done
    EXPECT_EQ(timedStep(2000000, kLingerMs - 1, kLingerMs, 1024), 1024u);
    EXPECT_EQ(timedStep(2000000, kLingerMs, kLingerMs, 1024), 0u);        // the deadline ends it
    EXPECT_EQ(timedStep(5000, 20001, 20000, 4096), 0u);
}

TEST(UpdateApiTest, PageSendMs)
{
    EXPECT_EQ(pageSendMs(0), 10000u);
    EXPECT_EQ(pageSendMs(2048), 11000u);
    EXPECT_EQ(pageSendMs(146242), 81407u);  // the bundled index.html at 2 KB/s, plus 10 s
}

TEST(UpdateApiTest, TlsNoMemory)
{
    EXPECT_TRUE(tlsNoMemory(0x101, 0));          // esp-tls's own ESP_ERR_NO_MEM
    EXPECT_TRUE(tlsNoMemory(0x8017, -0x7F00));   // mbedtls_ssl_setup: MBEDTLS_ERR_SSL_ALLOC_FAILED (the field log)
    EXPECT_TRUE(tlsNoMemory(0x8017, 0x7F00));    // as esp-tls records it (-ret)
    EXPECT_TRUE(tlsNoMemory(0x801A, -0x0010));   // handshake: MPI alloc
    EXPECT_TRUE(tlsNoMemory(0x801A, -(0x2700 + 0x0010)));  // X509 cert verify + MPI alloc (high + low part)
    EXPECT_TRUE(tlsNoMemory(0x8015, -(0x2880 + 0x0062)));  // X509 alloc + an ASN.1 code
    EXPECT_TRUE(tlsNoMemory(0x801A, -0x4D80));   // ECP
    EXPECT_FALSE(tlsNoMemory(0, 0));
    EXPECT_FALSE(tlsNoMemory(0x8004, 0));        // connect failed
    EXPECT_FALSE(tlsNoMemory(0x801A, -0x7780));  // MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE
    EXPECT_FALSE(tlsNoMemory(0x801A, -0x2700));  // MBEDTLS_ERR_X509_CERT_VERIFY_FAILED
    EXPECT_FALSE(tlsNoMemory(0x801A, -0x6800));  // MBEDTLS_ERR_SSL_TIMEOUT
    EXPECT_STREQ(kTlsNoMemory, "tlsmem");
}
