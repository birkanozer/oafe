#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "core/Lx200Framer.hpp"
#include "core/Push.hpp"

using namespace bridge;
using namespace bridge::push;

namespace
{
uint16_t sub(const char *s, bool *isSub = nullptr)
{
    uint16_t m      = 0xFFFF;
    const bool ours = parseSubscribe(s, std::strlen(s), m);
    if (isSub)
        *isSub = ours;
    return ours ? m : 0xFFFF;
}
constexpr uint16_t bit(Topic t)
{
    return static_cast<uint16_t>(1u << t);
}
}  // namespace

TEST(Push, Subscribe)
{
    EXPECT_EQ(sub("{push info,cam,ses}"), bit(Info) | bit(Cam) | bit(Ses));
    EXPECT_EQ(sub("{push info cam}"), bit(Info) | bit(Cam));
    EXPECT_EQ(sub("{push af,focus,guide,solve,sd,cat,nets}"),
              bit(Af) | bit(Focus) | bit(Guide) | bit(Solve) | bit(Sd) | bit(Cat) | bit(Nets));
    EXPECT_EQ(sub("{push }"), 0);  // stop
    EXPECT_EQ(sub("{push}"), 0);
    EXPECT_EQ(sub("{push info,,later,camx,cam}"), bit(Info) | bit(Cam));  // unknown names skipped, no prefix match
    EXPECT_EQ(sub("{hello}"), 0);                                         // ours, but nothing
    EXPECT_EQ(sub("{push info"), 0);                                      // unterminated: nothing
}

TEST(Push, LxIsNotASubscription)
{
    bool ours = true;
    sub(":XU#", &ours);
    EXPECT_FALSE(ours);
    sub("\x06", &ours);
    EXPECT_FALSE(ours);
    uint16_t m = 7;
    EXPECT_FALSE(parseSubscribe("", 0, m));
}

// A Link without pushes feeds the subscription to its LX200 framer: it must vanish there, not glue onto the next command.
TEST(Push, OldFramerDropsTheSubscription)
{
    Lx200Framer f;
    std::string got;
    const char *s = "{push info,cam,ses,guide,solve,focus,af,sd,cat,nets}:XU#";
    f.feed(reinterpret_cast<const uint8_t *>(s), std::strlen(s), [&](const char *c, size_t n) { got.assign(c, n); },
           [] { FAIL(); });
    EXPECT_EQ(got, ":XU#");
    for (const char *n : kNames)
        EXPECT_EQ(std::strpbrk(n, ":#\x06"), nullptr);
}

TEST(Push, HashNeverZero)
{
    EXPECT_NE(hash("", 0), 0u);
    EXPECT_EQ(hash("abc", 3), hash("abc", 3));
    EXPECT_NE(hash("abc", 3), hash("abd", 3));
}

TEST(Push, FrameHeader)
{
    uint8_t h[4] = {};
    EXPECT_EQ(frameHeader(125, h), 2u);
    EXPECT_EQ(h[0], 0x82);
    EXPECT_EQ(h[1], 125);
    EXPECT_EQ(frameHeader(126, h), 4u);
    EXPECT_EQ(h[1], 126);
    EXPECT_EQ(h[2], 0);
    EXPECT_EQ(h[3], 126);
    EXPECT_EQ(frameHeader(2100, h), 4u);
    EXPECT_EQ((h[2] << 8) | h[3], 2100);
}

TEST(Push, NextChangedSendsEachChangeOnce)
{
    std::string bodies[kTopics];
    bodies[Info] = "{\"version\":\"0.18.0\"}";
    bodies[Cam]  = "{\"ok\":true}";
    bodies[Ses]  = "";  // none this round (e.g. a lock not free): skipped
    auto bodyOf  = [&](Topic t, char *out, size_t cap) -> size_t {
        const std::string &b = bodies[t];
        if (b.size() > cap)
            return cap;  // does not fit
        std::memcpy(out, b.data(), b.size());
        return b.size();
    };
    Sent sent;
    char buf[64];
    size_t len    = 0;
    uint32_t h    = 0;
    const auto m  = static_cast<uint16_t>(bit(Info) | bit(Cam) | bit(Ses));
    uint8_t t     = nextChanged(m, sent, 0, buf, sizeof(buf), len, h, bodyOf);
    ASSERT_EQ(t, Info);
    EXPECT_EQ(std::string(buf, len), "info {\"version\":\"0.18.0\"}");
    sent.hash[t] = h;
    t            = nextChanged(m, sent, 0, buf, sizeof(buf), len, h, bodyOf);
    ASSERT_EQ(t, Cam);
    EXPECT_EQ(std::string(buf, len), "cam {\"ok\":true}");
    sent.hash[t] = h;
    EXPECT_EQ(nextChanged(m, sent, 0, buf, sizeof(buf), len, h, bodyOf), kTopics);  // nothing changed
    bodies[Cam] = "{\"ok\":false}";
    EXPECT_EQ(nextChanged(m, sent, 0, buf, sizeof(buf), len, h, bodyOf), Cam);
    bodies[Ses] = "{\"state\":\"idle\"}";
    sent.hash[Cam] = h;
    EXPECT_EQ(nextChanged(m, sent, 0, buf, sizeof(buf), len, h, bodyOf), Ses);
    EXPECT_EQ(nextChanged(bit(Info), Sent{}, 0, buf, sizeof(buf), len, h, bodyOf), Info);  // a new subscription: all again
    bodies[Info] = std::string(80, 'x');  // too big for buf: skipped, never cut
    EXPECT_EQ(nextChanged(bit(Info), Sent{}, 0, buf, sizeof(buf), len, h, bodyOf), kTopics);
    EXPECT_EQ(nextChanged(0, Sent{}, 0, buf, sizeof(buf), len, h, bodyOf), kTopics);
}

TEST(Push, KeepAliveResendsUnchanged)
{
    auto bodyOf = [](Topic, char *out, size_t) -> size_t {
        std::memcpy(out, "{}", 2);
        return 2;
    };
    Sent sent;
    char buf[32];
    size_t len = 0;
    uint32_t h = 0;
    ASSERT_EQ(nextChanged(bit(Cam), sent, 1000, buf, sizeof(buf), len, h, bodyOf), Cam);
    sent.hash[Cam] = h;
    sent.at[Cam]   = 1000;
    EXPECT_EQ(nextChanged(bit(Cam), sent, 1000 + kKeepMs - 1, buf, sizeof(buf), len, h, bodyOf), kTopics);
    EXPECT_EQ(nextChanged(bit(Cam), sent, 1000 + kKeepMs, buf, sizeof(buf), len, h, bodyOf), Cam);
    sent.at[Cam] = 0xFFFFF000u;  // across the millis() wrap
    EXPECT_EQ(nextChanged(bit(Cam), sent, 0x00000100u, buf, sizeof(buf), len, h, bodyOf), kTopics);
}

TEST(Push, InfoHashIgnoresRssiOnly)
{
    const std::string a = "{\"version\":\"0.18.0\",\"staRssi\":-61,\"join\":\"idle\"}";
    const std::string b = "{\"version\":\"0.18.0\",\"staRssi\":-64,\"join\":\"idle\"}";
    const std::string c = "{\"version\":\"0.18.0\",\"staRssi\":-61,\"join\":\"scanning\"}";
    EXPECT_EQ(topicHash(Info, a.data(), a.size()), topicHash(Info, b.data(), b.size()));
    EXPECT_NE(topicHash(Info, a.data(), a.size()), topicHash(Info, c.data(), c.size()));
    EXPECT_NE(topicHash(Cam, a.data(), a.size()), topicHash(Cam, b.data(), b.size()));  // only info drops it
    const std::string last = "{\"staRssi\":-50}";
    const std::string last2 = "{\"staRssi\":-70}";
    EXPECT_EQ(topicHash(Info, last.data(), last.size()), topicHash(Info, last2.data(), last2.size()));
    EXPECT_NE(topicHash(Info, "", 0), 0u);
}

TEST(Push, SendResult)
{
    EXPECT_EQ(sendResult(-1, 100), SendResult::Skip);  // nothing taken (EAGAIN): next round
    EXPECT_EQ(sendResult(0, 100), SendResult::Skip);
    EXPECT_EQ(sendResult(100, 100), SendResult::Sent);
    EXPECT_EQ(sendResult(40, 100), SendResult::Cut);   // part of a frame: close the client
}
