#include <gtest/gtest.h>

#include <string>

#include "core/UpgradeGate.hpp"

using bridge::UpgradeGate;
using Origin = bridge::UpgradeGate::Origin;

namespace
{
const std::string kUpgrade = "GET /ws HTTP/1.1\r\n"
                             "Host: 192.168.4.1\r\n"
                             "Upgrade: websocket\r\n"
                             "Connection: Upgrade\r\n"
                             "Origin: http://192.168.4.1\r\n"
                             "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                             "Sec-WebSocket-Version: 13\r\n"
                             "\r\n";

UpgradeGate fed(const std::string &s)
{
    UpgradeGate g;
    g.feed(s.data(), s.size());
    return g;
}
}  // namespace

TEST(UpgradeGateTest, ReadsWsPathAndOrigin)
{
    const UpgradeGate g = fed(kUpgrade);
    EXPECT_TRUE(g.done());
    EXPECT_TRUE(g.wsPath());
    EXPECT_EQ(g.origin(), Origin::Present);
    EXPECT_STREQ(g.originValue(), "http://192.168.4.1");
}

TEST(UpgradeGateTest, SameResultForEveryChunkSplit)
{
    for (size_t cut = 0; cut <= kUpgrade.size(); ++cut)
    {
        UpgradeGate g;
        g.feed(kUpgrade.data(), cut);
        g.feed(kUpgrade.data() + cut, kUpgrade.size() - cut);
        ASSERT_TRUE(g.done()) << cut;
        ASSERT_TRUE(g.wsPath()) << cut;
        ASSERT_EQ(g.origin(), Origin::Present) << cut;
        ASSERT_STREQ(g.originValue(), "http://192.168.4.1") << cut;
    }
    UpgradeGate g;
    for (char c : kUpgrade)
        g.feed(&c, 1);
    EXPECT_STREQ(g.originValue(), "http://192.168.4.1");
}

TEST(UpgradeGateTest, NotDoneBeforeBlankLine)
{
    const UpgradeGate g = fed(kUpgrade.substr(0, kUpgrade.size() - 2));
    EXPECT_FALSE(g.done());
}

TEST(UpgradeGateTest, AbsentOrigin)
{
    const UpgradeGate g = fed("GET /ws HTTP/1.1\r\nHost: oafe.local\r\n\r\n");
    EXPECT_TRUE(g.done());
    EXPECT_EQ(g.origin(), Origin::Absent);
}

TEST(UpgradeGateTest, HeaderNameCaseAndWhitespace)
{
    const UpgradeGate g = fed("GET /ws HTTP/1.1\r\noRiGiN:   http://oafe.local \t\r\n\r\n");
    EXPECT_EQ(g.origin(), Origin::Present);
    EXPECT_STREQ(g.originValue(), "http://oafe.local");
}

TEST(UpgradeGateTest, LookalikeHeaderNamesAreNotOrigin)
{
    const UpgradeGate g = fed("GET /ws HTTP/1.1\r\nOrigin-Agent-Cluster: ?1\r\nOriginx: a\r\n\r\n");
    EXPECT_EQ(g.origin(), Origin::Absent);
}

TEST(UpgradeGateTest, DuplicateOriginUnreadable)
{
    const UpgradeGate g = fed("GET /ws HTTP/1.1\r\nOrigin: http://oafe.local\r\nOrigin: http://evil.com\r\n\r\n");
    EXPECT_EQ(g.origin(), Origin::Unreadable);
}

TEST(UpgradeGateTest, OverlongOriginUnreadable)
{
    const std::string host(200, 'a');
    const UpgradeGate g = fed("GET /ws HTTP/1.1\r\nOrigin: http://" + host + ".com\r\n\r\n");
    EXPECT_TRUE(g.done());
    EXPECT_EQ(g.origin(), Origin::Unreadable);
}

TEST(UpgradeGateTest, OddFramingUnreadable)
{
    EXPECT_EQ(fed("GET /ws HTTP/1.1\r\nOrigin : http://oafe.local\r\n\r\n").origin(), Origin::Unreadable);
    EXPECT_EQ(fed("GET /ws HTTP/1.1\r\nOrigin: http://evil.com\r\n http://more\r\n\r\n").origin(), Origin::Unreadable);
    EXPECT_EQ(fed("GET /ws HTTP/1.1\r\nX-A: 1\rOrigin: http://evil.com\r\n\r\n").origin(), Origin::Unreadable);
    static const char kNul[] = "GET /ws HTTP/1.1\r\nOrigin: http://oafe.local\0.evil.com\r\n\r\n";
    EXPECT_EQ(fed(std::string(kNul, sizeof(kNul) - 1)).origin(), Origin::Unreadable);
}

TEST(UpgradeGateTest, BareLfLineEndsRead)
{
    const UpgradeGate g = fed("GET /ws HTTP/1.1\nOrigin: http://evil.com\n\n");
    EXPECT_TRUE(g.done());
    EXPECT_EQ(g.origin(), Origin::Present);
    EXPECT_STREQ(g.originValue(), "http://evil.com");
}

TEST(UpgradeGateTest, WsPathOnlyForGetWs)
{
    EXPECT_TRUE(fed("GET /ws?x=1 HTTP/1.1\r\n\r\n").wsPath());
    EXPECT_FALSE(fed("GET /wsx HTTP/1.1\r\n\r\n").wsPath());
    EXPECT_FALSE(fed("GET / HTTP/1.1\r\n\r\n").wsPath());
    EXPECT_FALSE(fed("POST /ws HTTP/1.1\r\n\r\n").wsPath());
    EXPECT_FALSE(fed("\r\nGET /ws HTTP/1.1\r\n\r\n").wsPath());
}

TEST(UpgradeGateTest, IgnoresBytesAfterFirstRequest)
{
    const UpgradeGate g = fed("GET / HTTP/1.1\r\n\r\nGET /ws HTTP/1.1\r\nOrigin: http://evil.com\r\n\r\n");
    EXPECT_TRUE(g.done());
    EXPECT_FALSE(g.wsPath());
    EXPECT_EQ(g.origin(), Origin::Absent);
}

TEST(UpgradeGateTest, ResetStartsOver)
{
    UpgradeGate g = fed(kUpgrade);
    g.reset();
    EXPECT_FALSE(g.done());
    EXPECT_FALSE(g.wsPath());
    EXPECT_EQ(g.origin(), Origin::Absent);
}

TEST(UpgradeGateTest, PhoneIdFromTheQuery)
{
    auto idOf = [](const std::string &line) {
        return std::string(fed(line + "\r\nHost: oafe.local\r\nOrigin: http://oafe.local\r\n\r\n").phoneId());
    };
    EXPECT_EQ(idOf("GET /ws?id=0123456789abcdef HTTP/1.1"), "0123456789abcdef");
    EXPECT_EQ(idOf("GET /ws?x=1&id=0123456789abcdef&y=2 HTTP/1.1"), "0123456789abcdef");
    EXPECT_EQ(idOf("GET /ws HTTP/1.1"), "");
    EXPECT_EQ(idOf("GET /ws?id=0123456789ABCDEF HTTP/1.1"), "");   // not lowercase hex
    EXPECT_EQ(idOf("GET /ws?id=0123456789abcde HTTP/1.1"), "");    // short
    EXPECT_EQ(idOf("GET /ws?id=0123456789abcdef0 HTTP/1.1"), "");  // long
    EXPECT_EQ(idOf("GET /ws?xid=0123456789abcdef HTTP/1.1"), "");
    EXPECT_EQ(idOf("GET /api?id=0123456789abcdef HTTP/1.1"), "");  // not the socket
    EXPECT_TRUE(fed("GET /ws?id=0123456789abcdef HTTP/1.1\r\nOrigin: http://oafe.local\r\n\r\n").wsPath());
}
