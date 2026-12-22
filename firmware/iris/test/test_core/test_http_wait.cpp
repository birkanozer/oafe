#include <gtest/gtest.h>

#include "core/HttpWait.hpp"

using iris::HttpWait;
namespace cfg = iris::cfg;

namespace
{
constexpr int kTimeout = -3;

// The client's side of a read: takes at most `ms`, moves the clock, returns bytes.
using Peer = int (*)(uint32_t &us, uint32_t ms);
int drip(uint32_t &us, uint32_t ms)  // a byte every 0.9 s: never runs into the stall limit
{
    us += (ms < 900 ? ms : 900) * 1000;
    return ms < 900 ? kTimeout : 1;
}
int flood(uint32_t &us, uint32_t)  // never pauses: 32 bytes are always there, no read ever waits
{
    us += 9;
    return 32;
}

// One request read as net/Ws and the server's purge do it, until a read fails; the clock in us, and the reads made.
size_t request(HttpWait &w, uint32_t &us, Peer peer, uint32_t floor = cfg::kRequestCrowdedMs)
{
    const auto ms = [&us] { return us / 1000; };
    w.start(ms(), floor);
    w.body();
    for (size_t n = 1;; ++n)
    {
        const int r = w.read(ms, [&](uint32_t limit) { return peer(us, limit); }, kTimeout);
        us += 2;  // the server's loop around the read
        if (r <= 0 || n > 10000000)
            return n;
    }
}
}  // namespace

TEST(HttpWaitTest, OneClientGetsTheWholeTimeAndNoMore)
{
    for (const Peer peer : {drip, flood})
    {
        HttpWait w;
        uint32_t us = 5000000;
        request(w, us, peer);
        EXPECT_NEAR(us / 1000, 5000 + cfg::kRequestMs, 2);
    }
}

TEST(HttpWaitTest, APoolOfThemHoldsAStopForAtMostNineSeconds)
{
    for (const Peer peer : {drip, flood})
    {
        HttpWait w;
        uint32_t us = 0;
        for (int round = 0; round < 20; ++round)
        {
            const uint32_t t0 = us;
            for (int i = 0; i < cfg::kHttpMaxSockets - 1; ++i)  // the other sessions, one of them a WebSocket
                request(w, us, peer, i == 3 ? cfg::kBodyMs : cfg::kRequestCrowdedMs);
            EXPECT_LE(us - t0, 9000000u) << round;
        }
    }
}

TEST(HttpWaitTest, SpentTimeIsForgotten)
{
    HttpWait w;
    uint32_t us = 0;
    request(w, us, drip);
    uint32_t now = us / 1000;
    w.start(now);
    EXPECT_EQ(w.left(now), cfg::kRequestMs / 4);  // what the 3 s themselves gave back
    for (uint32_t end = now + 4 * cfg::kRequestMs; now < end; now += 3)  // many quick requests do not stop it
        w.start(now);
    w.start(now);
    EXPECT_GE(w.left(now), cfg::kRequestMs - 2);
}

TEST(HttpWaitTest, ClockWrap)
{
    HttpWait w;
    uint32_t now = 0xFFFFFF00;
    w.start(now);
    w.start(now);
    w.read([&] { return now; }, [&](uint32_t) { now += 1000; return 1; }, kTimeout);
    EXPECT_EQ(w.left(now), cfg::kRequestMs - 1000);
}

TEST(HttpWaitTest, AnUploadHasItsOwnTimeAndLeavesTheRest)
{
    HttpWait w;
    uint32_t now     = 1000;
    const auto clock = [&] { return now; };
    const auto take  = [&](uint32_t ms) { return w.read(clock, [&](uint32_t) { now += ms; return 1; }, kTimeout); };
    w.start(now);
    take(500);
    w.upload(now, 20000);
    take(15000);
    EXPECT_EQ(w.left(now), 5000u);
    take(6000);
    EXPECT_EQ(take(0), kTimeout);  // its time is up as well, bytes or not
    now += 700;                    // the handler's end: not the client's time
    w.uploadEnd(now);
    EXPECT_EQ(w.left(now), cfg::kRequestMs - 500);  // the purge of an unread rest
}

TEST(HttpWaitTest, AWebSocketFrameKeepsASecondAfterAnotherClientsStall)
{
    HttpWait w;
    uint32_t us = 0;
    request(w, us, drip);
    const uint32_t now = us / 1000;
    w.start(now, cfg::kBodyMs);
    EXPECT_EQ(w.left(now), cfg::kBodyMs);
}

TEST(HttpWaitTest, WithTheTimeUpAReplyStillGoesOut)
{
    HttpWait w;
    uint32_t us = 0;
    request(w, us, drip);
    const auto ms = [&] { return us / 1000; };
    EXPECT_EQ(w.send(ms, [](uint32_t limit) { return limit == 0 ? 7 : -1; }), 7);
}

TEST(HttpWaitTest, ASmallBodyGetsASecondAfterASlowClientOncePerPeriod)
{
    HttpWait w;
    uint32_t now = 20000;
    const auto spend = [&](uint32_t ms) { w.send([&, first = true]() mutable { const uint32_t t = first ? now : now + ms; first = false; return t; }, [](uint32_t) { return 1; }); };
    w.start(now);
    spend(cfg::kRequestMs);  // a slow head (the clock stays)
    w.start(now);
    EXPECT_EQ(w.left(now), cfg::kRequestCrowdedMs);
    w.body();
    EXPECT_EQ(w.left(now), cfg::kBodyMs);
    spend(400);
    EXPECT_EQ(w.left(now), cfg::kBodyMs - 400);
    w.start(now);
    w.body();
    EXPECT_LT(w.left(now), cfg::kBodyMs);  // the next one waits its turn
}
