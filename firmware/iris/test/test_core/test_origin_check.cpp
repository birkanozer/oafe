#include <gtest/gtest.h>

#include "core/OriginCheck.hpp"

using iris::originAllowed;

namespace
{
// Arduino IPAddress as uint32_t: first octet in the lowest byte.
constexpr uint32_t ip(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    return a | b << 8 | c << 16 | d << 24;
}
constexpr uint32_t kAp  = ip(192, 168, 4, 1);
constexpr uint32_t kSta = ip(172, 20, 10, 3);
}  // namespace

TEST(OriginCheckTest, AllowsIrisIp)
{
    EXPECT_TRUE(originAllowed("https://172.20.10.3", kSta, 0));
    EXPECT_TRUE(originAllowed("https://192.168.4.1", 0, kAp));
}

TEST(OriginCheckTest, AllowsOacLocal)
{
    EXPECT_TRUE(originAllowed("https://oac.local", 0, 0));
    EXPECT_TRUE(originAllowed("https://oac.local", kSta, kAp));
}

TEST(OriginCheckTest, AllowsMissingOrigin)
{
    EXPECT_TRUE(originAllowed(nullptr, 0, 0));
}

TEST(OriginCheckTest, RejectsOtherSite)
{
    EXPECT_FALSE(originAllowed("https://example.com", kSta, kAp));
    EXPECT_FALSE(originAllowed("https://192.168.4.2", kSta, kAp));
    EXPECT_FALSE(originAllowed("null", kSta, kAp));
    EXPECT_FALSE(originAllowed("", kSta, kAp));
}

TEST(OriginCheckTest, RejectsPlainHttpSameHost)
{
    EXPECT_FALSE(originAllowed("http://oac.local", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://192.168.4.1", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://oac.local:443", kSta, kAp));
    EXPECT_FALSE(originAllowed("HTTPS://oac.local", kSta, kAp));  // browsers send it in lower case
}

TEST(OriginCheckTest, RejectsLookalike)
{
    EXPECT_FALSE(originAllowed("https://oac.local.evil.com", kSta, kAp));
    EXPECT_FALSE(originAllowed("https://192.168.4.1.evil.com", kSta, kAp));
    EXPECT_FALSE(originAllowed("https://xoac.local", kSta, kAp));
    EXPECT_FALSE(originAllowed("https://oae.local", kSta, kAp));  // the name before OAC is not Iris any more
    EXPECT_FALSE(originAllowed("https://oac.local/", kSta, kAp));
    EXPECT_FALSE(originAllowed("https://oac.local@evil.com", kSta, kAp));
}

TEST(OriginCheckTest, AllowsPort443Only)
{
    EXPECT_TRUE(originAllowed("https://oac.local:443", 0, 0));
    EXPECT_TRUE(originAllowed("https://192.168.4.1:443", 0, kAp));
    EXPECT_FALSE(originAllowed("https://oac.local:80", 0, kAp));
    EXPECT_FALSE(originAllowed("https://oac.local:8443", 0, kAp));
    EXPECT_FALSE(originAllowed("https://oac.local:", 0, kAp));
    EXPECT_FALSE(originAllowed("https://192.168.4.1:443/", 0, kAp));
}

TEST(OriginCheckTest, ApIpOnlyWhileApUp)
{
    EXPECT_FALSE(originAllowed("https://192.168.4.1", kSta, 0));
    EXPECT_TRUE(originAllowed("https://192.168.4.1", kSta, kAp));
}

TEST(OriginCheckTest, BothIpsWhileBothUp)
{
    EXPECT_TRUE(originAllowed("https://172.20.10.3", kSta, kAp));
    EXPECT_TRUE(originAllowed("https://192.168.4.1", kSta, kAp));
    EXPECT_FALSE(originAllowed("https://172.20.10.3", 0, kAp));  // station down: its old IP no longer counts
}

TEST(OriginCheckTest, HostHeader)
{
    EXPECT_TRUE(iris::hostAllowed(nullptr, 0, 0));
    EXPECT_TRUE(iris::hostAllowed("oac.local", 0, 0));
    EXPECT_TRUE(iris::hostAllowed("192.168.4.1", 0, kAp));
    EXPECT_TRUE(iris::hostAllowed("192.168.4.1:443", 0, kAp));
    EXPECT_TRUE(iris::hostAllowed("172.20.10.3", kSta, kAp));
    EXPECT_FALSE(iris::hostAllowed("evil.com", kSta, kAp));  // DNS rebinding
    EXPECT_FALSE(iris::hostAllowed("192.168.4.1", kSta, 0));
    EXPECT_FALSE(iris::hostAllowed("oac.local:8080", kSta, kAp));
    EXPECT_FALSE(iris::hostAllowed("", kSta, kAp));
    EXPECT_FALSE(iris::hostAllowed("oac.local.evil.com", kSta, kAp));
}

TEST(OriginCheckTest, HostHeaderOnPort80)
{
    EXPECT_TRUE(iris::hostAllowed("oac.local", kSta, kAp, 80));
    EXPECT_TRUE(iris::hostAllowed("192.168.4.1:80", 0, kAp, 80));
    EXPECT_FALSE(iris::hostAllowed("oac.local:443", kSta, kAp, 80));
    EXPECT_FALSE(iris::hostAllowed("evil.com:80", kSta, kAp, 80));
    EXPECT_FALSE(iris::hostAllowed("oac.local:80", kSta, kAp));  // the app's server wants :443
}

TEST(OriginCheckTest, ToPrintable)
{
    char s[] = {'1', 'a', 0x06, 0x01, '\n', '\x7f', '\xc3', '\xa7', '#', 0};
    iris::toPrintable(s, 9, true);
    EXPECT_STREQ(s, "1a\x06???\?\?#");
    char t[] = {'x', 0x06, 0};
    iris::toPrintable(t, 2, false);
    EXPECT_STREQ(t, "x?");
}
