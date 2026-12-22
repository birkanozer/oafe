#include <gtest/gtest.h>

#include <string>

#include "IrisConfig.hpp"
#include "core/FrontDoor.hpp"

namespace door = iris::door;

namespace
{
constexpr uint32_t kAp  = 0x0104A8C0;  // 192.168.4.1
constexpr uint32_t kSta = 0x030A14AC;  // 172.20.10.3

// The Location port 80 answers; the client reached the access point's address.
std::string location(const std::string &head, uint32_t sta = kSta, uint32_t ap = kAp, uint32_t self = kAp)
{
    char out[900];
    const std::string r(out, door::redirect(head.data(), head.size(), sta, ap, self, out, sizeof(out)));
    EXPECT_EQ(r.rfind("HTTP/1.1 302 Found\r\n", 0), 0u);
    EXPECT_EQ(r.find("\r\n\r\n"), r.size() - 4);  // no body
    EXPECT_EQ(r.find("Strict-Transport"), std::string::npos);
    const size_t a = r.find("Location: ") + 10;
    return r.substr(a, r.find("\r\n", a) - a);
}
std::string get(const std::string &path, const std::string &host)
{
    return location("GET " + path + " HTTP/1.1\r\nAccept: */*\r\nHost: " + host + "\r\n\r\n");
}
}  // namespace

TEST(FrontDoorTest, OwnHostKeepsHostAndPath)
{
    EXPECT_EQ(get("/", "oac.local"), "https://oac.local/");
    EXPECT_EQ(get("/", "oac.local:80"), "https://oac.local/");
    EXPECT_EQ(get("/update?a=1&b=%20", "192.168.4.1"), "https://192.168.4.1/update?a=1&b=%20");
    EXPECT_EQ(get("/", "172.20.10.3"), "https://172.20.10.3/");
    EXPECT_EQ(location("POST /api/stop HTTP/1.1\r\nhOsT:oac.local \r\n\r\n"), "https://oac.local/api/stop");
    EXPECT_EQ(get("//evil.com/", "oac.local"), "https://oac.local//evil.com/");  // still Iris: the host is ours
}

TEST(FrontDoorTest, ForeignOrMissingHostGoesToOwnAddress)
{
    EXPECT_EQ(get("/x", "evil.com"), "https://192.168.4.1/");
    EXPECT_EQ(get("/x", "oac.local.evil.com"), "https://192.168.4.1/");
    EXPECT_EQ(get("/x", "oac.local@evil.com"), "https://192.168.4.1/");
    EXPECT_EQ(get("/x", "oac.local:8080"), "https://192.168.4.1/");
    EXPECT_EQ(get("/x", ""), "https://192.168.4.1/");
    EXPECT_EQ(get("/x", std::string(300, 'a')), "https://192.168.4.1/");
    EXPECT_EQ(get("/x", std::string("oac.local\0.evil.com", 19)), "https://192.168.4.1/");
    EXPECT_EQ(location("GET / HTTP/1.0\r\n\r\n"), "https://192.168.4.1/");
    EXPECT_EQ(location("GET / HTTP/1.0\r\n\r\n", kSta, 0, kSta), "https://172.20.10.3/");
    EXPECT_EQ(location("GET / HTTP/1.1\r\nHost: 192.168.4.1\r\n\r\n", kSta, 0, kSta), "https://172.20.10.3/");  // AP down
    EXPECT_EQ(location("GET / HTTP/1.1\r\nX-Host: oac.local\r\n\r\n"), "https://192.168.4.1/");
}

TEST(FrontDoorTest, OddHeads)
{
    EXPECT_EQ(location(""), "https://192.168.4.1/");
    EXPECT_EQ(location("GET /x HTTP/1.1\r\nHost: oac.lo"), "https://192.168.4.1/");  // cut in the Host line
    EXPECT_EQ(get("http://evil.com/", "oac.local"), "https://oac.local/");
    EXPECT_EQ(get("/a\rSet-Cookie:", "oac.local"), "https://oac.local/");  // never a control byte in the Location
    EXPECT_EQ(get("/" + std::string(600, 'a'), "oac.local"), "https://oac.local/");
    const std::string head = "GET / HTTP/1.1\r\n\r\n";
    char small[40];
    EXPECT_EQ(door::redirect(head.data(), head.size(), kSta, kAp, kAp, small, sizeof(small)), 0u);
}

TEST(FrontDoorTest, LongestPathFitsTheAnswer)
{
    EXPECT_EQ(get("/" + std::string(511, 'a'), "oac.local"), "https://oac.local/" + std::string(511, 'a'));
}

TEST(FrontDoorTest, HeadDone)
{
    EXPECT_FALSE(door::headDone("", 0));
    EXPECT_FALSE(door::headDone("GET / HTTP/1.1\r\n", 16));
    EXPECT_TRUE(door::headDone("GET / HTTP/1.1\r\n\r\n", 18));
}

// The time at which a crowded front door closes a client, looked at every 50 ms: state(ms), heard(ms).
template <class State, class Heard> uint32_t closedAt(State state, Heard heard, bool crowded = true)
{
    door::HandshakeTime t;
    t.start(1000);
    for (uint32_t ms = 0; ms < 60000; ms += 50)
        if (t.over(1000 + ms, state(ms), heard(ms), crowded))
            return ms;
    return 0;
}

TEST(FrontDoorTest, HandshakeOfAStallerEndsEarlyWhenCrowded)
{
    const auto never = [](uint32_t) { return false; };
    const auto early = [](uint32_t ms) { return ms >= 100; };
    const auto none  = [](uint32_t) { return 0; };
    EXPECT_EQ(closedAt(none, never), iris::cfg::kSilentCrowdedMs);
    EXPECT_EQ(closedAt(none, never, false), iris::cfg::kSilentMs);
    // One byte then silence; dripped bytes and dripped alerts look the same: heard, and the state stands still.
    EXPECT_EQ(closedAt(none, early), iris::cfg::kHandshakeStepMs);
    // A whole ClientHello at 0.2 s, answered (a few states at once), then nothing.
    EXPECT_EQ(closedAt([](uint32_t ms) { return ms < 200 ? 0 : 7; }, early), 200 + iris::cfg::kHandshakeStepMs);
    // With a place free nobody waits: the whole time only.
    EXPECT_EQ(closedAt(none, early, false), iris::cfg::kHandshakeMs);
}

TEST(FrontDoorTest, HandshakeOfASlowGoodPhonePasses)
{
    // The ClientHello is whole after 1.5 s, the next flight comes 4 s later, Finished 2 s after that: done at 7.5 s.
    const auto slow  = [](uint32_t ms) { return ms < 1500 ? 0 : ms < 5500 ? 7 : ms < 7500 ? 11 : 16; };
    const auto heard = [](uint32_t ms) { return ms >= 900; };
    EXPECT_EQ(closedAt(slow, heard), iris::cfg::kHandshakeCrowdedMs);  // it was through 0.5 s before
    // Steps that never end: the whole time ends it.
    EXPECT_EQ(closedAt([](uint32_t ms) { return static_cast<int>(1 + ms / 1000); }, heard), iris::cfg::kHandshakeCrowdedMs);
}
