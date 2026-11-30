#include <gtest/gtest.h>

#include "core/OriginCheck.hpp"

using bridge::originAllowed;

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

TEST(OriginCheckTest, AllowsBridgeIp)
{
    EXPECT_TRUE(originAllowed("http://172.20.10.3", kSta, 0));
    EXPECT_TRUE(originAllowed("http://192.168.4.1", 0, kAp));
}

TEST(OriginCheckTest, AllowsOaeLocal)
{
    EXPECT_TRUE(originAllowed("http://oafe.local", 0, 0));
    EXPECT_TRUE(originAllowed("http://oafe.local", kSta, kAp));
}

TEST(OriginCheckTest, AllowsMissingOrigin)
{
    EXPECT_TRUE(originAllowed(nullptr, 0, 0));
}

TEST(OriginCheckTest, RejectsOtherSite)
{
    EXPECT_FALSE(originAllowed("http://example.com", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://192.168.4.2", kSta, kAp));
    EXPECT_FALSE(originAllowed("null", kSta, kAp));
    EXPECT_FALSE(originAllowed("", kSta, kAp));
}

TEST(OriginCheckTest, RejectsHttpsSameHost)
{
    EXPECT_FALSE(originAllowed("https://oafe.local", kSta, kAp));
    EXPECT_FALSE(originAllowed("https://192.168.4.1", kSta, kAp));
}

TEST(OriginCheckTest, RejectsLookalike)
{
    EXPECT_FALSE(originAllowed("http://oafe.local.evil.com", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://192.168.4.1.evil.com", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://xoafe.local", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://oae.local", kSta, kAp));  // the name before OAFE is not the bridge any more
    EXPECT_FALSE(originAllowed("http://oafe.local/", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://oafe.local@evil.com", kSta, kAp));
}

TEST(OriginCheckTest, AllowsPort80Only)
{
    EXPECT_TRUE(originAllowed("http://oafe.local:80", 0, 0));
    EXPECT_TRUE(originAllowed("http://192.168.4.1:80", 0, kAp));
    EXPECT_FALSE(originAllowed("http://oafe.local:8080", 0, kAp));
    EXPECT_FALSE(originAllowed("http://oafe.local:", 0, kAp));
    EXPECT_FALSE(originAllowed("http://192.168.4.1:80/", 0, kAp));
}

TEST(OriginCheckTest, ApIpOnlyWhileApUp)
{
    EXPECT_FALSE(originAllowed("http://192.168.4.1", kSta, 0));
    EXPECT_TRUE(originAllowed("http://192.168.4.1", kSta, kAp));
}

TEST(OriginCheckTest, BothIpsWhileBothUp)
{
    EXPECT_TRUE(originAllowed("http://172.20.10.3", kSta, kAp));
    EXPECT_TRUE(originAllowed("http://192.168.4.1", kSta, kAp));
    EXPECT_FALSE(originAllowed("http://172.20.10.3", 0, kAp));  // station down: its old IP no longer counts
}

TEST(OriginCheckTest, HostHeader)
{
    EXPECT_TRUE(bridge::hostAllowed(nullptr, 0, 0));
    EXPECT_TRUE(bridge::hostAllowed("oafe.local", 0, 0));
    EXPECT_TRUE(bridge::hostAllowed("192.168.4.1", 0, kAp));
    EXPECT_TRUE(bridge::hostAllowed("192.168.4.1:80", 0, kAp));
    EXPECT_TRUE(bridge::hostAllowed("172.20.10.3", kSta, kAp));
    EXPECT_FALSE(bridge::hostAllowed("evil.com", kSta, kAp));  // DNS rebinding
    EXPECT_FALSE(bridge::hostAllowed("192.168.4.1", kSta, 0));
    EXPECT_FALSE(bridge::hostAllowed("oafe.local:8080", kSta, kAp));
    EXPECT_FALSE(bridge::hostAllowed("", kSta, kAp));
    EXPECT_FALSE(bridge::hostAllowed("oafe.local.evil.com", kSta, kAp));
}

TEST(OriginCheckTest, HostHeaderOnOtherPort)
{
    EXPECT_TRUE(bridge::hostAllowed("oafe.local:81", kSta, kAp, 81));
    EXPECT_TRUE(bridge::hostAllowed("192.168.4.1:81", 0, kAp, 81));
    EXPECT_TRUE(bridge::hostAllowed(nullptr, 0, 0, 81));
    EXPECT_FALSE(bridge::hostAllowed("oafe.local", kSta, kAp, 81));  // only port 80 may be left out
    EXPECT_FALSE(bridge::hostAllowed("oafe.local:80", kSta, kAp, 81));
    EXPECT_FALSE(bridge::hostAllowed("evil.com:81", kSta, kAp, 81));
    EXPECT_FALSE(bridge::hostAllowed("oafe.local:81", kSta, kAp));  // the main server wants :80
}

TEST(OriginCheckTest, ToPrintable)
{
    char s[] = {'1', 'a', 0x06, 0x01, '\n', '\x7f', '\xc3', '\xa7', '#', 0};
    bridge::toPrintable(s, 9, true);
    EXPECT_STREQ(s, "1a\x06???\?\?#");
    char t[] = {'x', 0x06, 0};
    bridge::toPrintable(t, 2, false);
    EXPECT_STREQ(t, "x?");
}
