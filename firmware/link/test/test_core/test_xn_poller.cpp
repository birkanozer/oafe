#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "BridgeConfig.hpp"
#include "core/XnPoller.hpp"

using namespace bridge;

namespace
{
NetState makeState(Mode m = Mode::Hotspot, uint8_t clients = 1, int8_t rssi = -60, uint32_t ip = 0, const char *ssid = "")
{
    NetState s{};
    s.mode    = m;
    s.clients = clients;
    s.rssi    = rssi;
    s.ipv4    = ip;
    std::strncpy(s.ssid, ssid, sizeof(s.ssid) - 1);
    return s;
}

std::string xnn(const char *ssid)
{
    char buf[64];
    size_t n = buildXnn(ssid, buf, sizeof(buf));
    return std::string(buf, n);
}

// Arduino IPAddress as uint32_t: first octet in the lowest byte.
constexpr uint32_t ip4(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    return static_cast<uint32_t>(a) | (static_cast<uint32_t>(b) << 8) | (static_cast<uint32_t>(c) << 16) | (static_cast<uint32_t>(d) << 24);
}
}  // namespace

TEST(XnTest, XnmClampsRanges)
{
    char buf[32];
    size_t n = buildXnm(makeState(Mode::OwnWifi, 1, 0), buf, sizeof(buf));
    EXPECT_EQ(std::string(buf, n), ":XNM2,1,0#");

    n = buildXnm(makeState(Mode::Hotspot, 200, -128), buf, sizeof(buf));
    EXPECT_EQ(std::string(buf, n), ":XNM1,9,-127#");

    n = buildXnm(makeState(Mode::Connecting, 0, 55), buf, sizeof(buf));
    EXPECT_EQ(std::string(buf, n), ":XNM3,0,0#");

    n = buildXnm(makeState(Mode::Off, 3, -45), buf, sizeof(buf));
    EXPECT_EQ(std::string(buf, n), ":XNM0,3,-45#");

    EXPECT_EQ(buildXnm(makeState(), buf, 5), 0u);  // does not fit
}

TEST(XnTest, XnnReplacesHashAckControl)
{
    EXPECT_EQ(xnn("a#b"), ":XNNa?b#");
    EXPECT_EQ(xnn("a\x06" "b"), ":XNNa?b#");
    EXPECT_EQ(xnn("a\nb\tc\x1f"), ":XNNa?b?c?#");
    EXPECT_EQ(xnn("a\x7f" "b"), ":XNNa?b#");
    EXPECT_EQ(xnn("caf\xc3\xa9"), ":XNNcaf??#");  // non-ASCII bytes
    EXPECT_EQ(xnn(""), ":XNN#");
}

TEST(XnTest, XnnCutsTo20KeepsSpaces)
{
    EXPECT_EQ(xnn("My Phone Hotspot 12345678901234567890"), ":XNNMy Phone Hotspot 123#");
    EXPECT_EQ(xnn("12345678901234567890"), ":XNN12345678901234567890#");
    EXPECT_EQ(xnn("  x  "), ":XNN  x  #");

    char tiny[8];
    EXPECT_EQ(buildXnn("abcdefghij", tiny, sizeof(tiny)), 0u);  // does not fit
}

TEST(XnTest, XniFormats)
{
    char buf[32];
    size_t n = buildXni(ip4(192, 168, 4, 1), buf, sizeof(buf));
    EXPECT_EQ(std::string(buf, n), ":XNI192.168.4.1#");

    n = buildXni(0, buf, sizeof(buf));
    EXPECT_EQ(std::string(buf, n), ":XNI0.0.0.0#");

    n = buildXni(ip4(255, 255, 255, 255), buf, sizeof(buf));
    EXPECT_EQ(std::string(buf, n), ":XNI255.255.255.255#");

    EXPECT_EQ(buildXni(ip4(1, 2, 3, 4), buf, 6), 0u);
}

TEST(XnTest, ParseXngValidAndInvalid)
{
    OwnWifi v = OwnWifi::Off;
    EXPECT_TRUE(parseXng("0#", 2, v));
    EXPECT_EQ(v, OwnWifi::Auto);
    EXPECT_TRUE(parseXng("1#", 2, v));
    EXPECT_EQ(v, OwnWifi::On);
    EXPECT_TRUE(parseXng("2#", 2, v));
    EXPECT_EQ(v, OwnWifi::Off);

    v = OwnWifi::On;
    EXPECT_FALSE(parseXng("3#", 2, v));
    EXPECT_FALSE(parseXng("0", 1, v));
    EXPECT_FALSE(parseXng("00#", 3, v));
    EXPECT_FALSE(parseXng("0x", 2, v));
    EXPECT_FALSE(parseXng("", 0, v));
    EXPECT_FALSE(parseXng(nullptr, 0, v));
    EXPECT_EQ(v, OwnWifi::On);  // untouched on failure
}

TEST(XnTest, PollerCycleTiming)
{
    XnPoller p;
    char buf[40];
    NetState s = makeState(Mode::Hotspot, 1, -60, ip4(192, 168, 4, 1), "OAFE-Link");

    // Start: M, I, N, G one per 250 ms tick.
    EXPECT_STREQ((p.next(s, 1000, buf, sizeof(buf)), buf), ":XNM1,1,-60#");
    EXPECT_EQ(p.next(s, 1100, buf, sizeof(buf)), 0u);  // nothing due inside the tick
    EXPECT_STREQ((p.next(s, 1250, buf, sizeof(buf)), buf), ":XNI192.168.4.1#");
    EXPECT_STREQ((p.next(s, 1500, buf, sizeof(buf)), buf), ":XNNOAFE-Link#");
    EXPECT_STREQ((p.next(s, 1750, buf, sizeof(buf)), buf), ":XNG#");

    // Unchanged: M and G every second, I and N skipped.
    EXPECT_STREQ((p.next(s, 2000, buf, sizeof(buf)), buf), ":XNM1,1,-60#");
    EXPECT_EQ(p.next(s, 2250, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.next(s, 2500, buf, sizeof(buf)), 0u);
    EXPECT_STREQ((p.next(s, 2750, buf, sizeof(buf)), buf), ":XNG#");

    // Changed IP is sent at its next slot, SSID still is not.
    s.ipv4 = ip4(172, 20, 10, 2);
    EXPECT_STREQ((p.next(s, 3000, buf, sizeof(buf)), buf), ":XNM1,1,-60#");
    EXPECT_STREQ((p.next(s, 3250, buf, sizeof(buf)), buf), ":XNI172.20.10.2#");
    EXPECT_EQ(p.next(s, 3500, buf, sizeof(buf)), 0u);
    EXPECT_STREQ((p.next(s, 3750, buf, sizeof(buf)), buf), ":XNG#");

    // Changed SSID.
    std::strcpy(s.ssid, "Other Net");
    p.next(s, 4000, buf, sizeof(buf));
    EXPECT_EQ(p.next(s, 4250, buf, sizeof(buf)), 0u);
    EXPECT_STREQ((p.next(s, 4500, buf, sizeof(buf)), buf), ":XNNOther Net#");
    p.next(s, 4750, buf, sizeof(buf));

    // Refresh every 10 s even when unchanged (last I at 3250, last N at 4500).
    uint32_t t = 5000;
    bool sawI = false, sawN = false;
    for (; t < 15000; t += 250)
    {
        size_t n = p.next(s, t, buf, sizeof(buf));
        if (n && std::strncmp(buf, ":XNI", 4) == 0)
        {
            sawI = true;
            EXPECT_GE(t, 13250u);
        }
        if (n && std::strncmp(buf, ":XNN", 4) == 0)
        {
            sawN = true;
            EXPECT_GE(t, 14500u);
        }
    }
    EXPECT_TRUE(sawI);
    EXPECT_TRUE(sawN);

    // Tiny buffer: nothing written, nothing consumed wrongly.
    XnPoller q;
    EXPECT_EQ(q.next(s, 0, buf, 3), 0u);
}

TEST(XnTest, ParseXuState)
{
    uint8_t st = 9;
    EXPECT_TRUE(parseXuState("2,1,1,1,0,0,0,00000,11110,1,45296,-163800#", 42, st));
    EXPECT_EQ(st, 2);
    EXPECT_TRUE(parseXuState("3,1,1,1,0,0,0,00000,11110,1,45296,-163800,1#", 44, st));  // v0.18: field 13 appended
    EXPECT_EQ(st, 3);
    const char *idle = "0,0,0,0,1,0,0,00000,11111,0,0,0#";
    EXPECT_TRUE(parseXuState(idle, std::strlen(idle), st));
    EXPECT_EQ(st, 0);
    EXPECT_FALSE(parseXuState("#", 1, st));        // firmware without the LCD UI
    EXPECT_FALSE(parseXuState("2,1", 3, st));      // no '#'
    EXPECT_FALSE(parseXuState("12,1#", 5, st));    // two digits
    EXPECT_FALSE(parseXuState("x,1#", 4, st));
    EXPECT_FALSE(parseXuState(nullptr, 0, st));
    EXPECT_EQ(st, 0);  // untouched on failure
}

TEST(XnTest, RobinMotionStates)
{
    RobinMotion m;
    EXPECT_FALSE(m.moving(0));  // nothing heard: no Robin, nothing moves
    for (uint8_t s : {2, 3, 4, 5})  // Slewing, Jogging, Parking, Homing
    {
        m.onState(s, 1000);
        EXPECT_TRUE(m.moving(1000)) << int(s);
    }
    for (uint8_t s : {0, 1, 6, 7})  // Idle, Tracking, Parked, Fault
    {
        m.onState(s, 1000);
        EXPECT_FALSE(m.moving(1000)) << int(s);
    }
    m.onState(2, 1000);
    EXPECT_TRUE(m.moving(1000 + cfg::kXuStaleMs - 1));  // no reply for a while: still moving
    EXPECT_FALSE(m.moving(1000 + cfg::kXuStaleMs));     // gone or deaf too long: forgotten
    m.onState(1, 2000);
    EXPECT_FALSE(m.moving(2001));  // GoTo ended, tracking
}

TEST(XnTest, UiPollTimingAndBackoff)
{
    XnPoller p;
    char buf[8];
    EXPECT_EQ(p.nextUi(100, buf, sizeof(buf)), 4u);
    EXPECT_STREQ(buf, ":XU#");
    EXPECT_EQ(p.nextUi(100 + cfg::kXuPollMs - 1, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextUi(100 + cfg::kXuPollMs, buf, sizeof(buf)), 4u);
    // One or two misses keep the period; the third in a row backs off.
    uint32_t t = 100 + cfg::kXuPollMs;
    p.uiUnanswered(t);
    p.uiUnanswered(t);
    EXPECT_EQ(p.nextUi(t + cfg::kXuPollMs, buf, sizeof(buf)), 4u);
    t += cfg::kXuPollMs;
    p.uiUnanswered(t);
    EXPECT_EQ(p.nextUi(t + cfg::kXuPollMs, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextUi(t + cfg::kXuBackoffMs, buf, sizeof(buf)), 4u);
    // An answer resets the count.
    p.uiUnanswered(t);
    p.uiAnswered(false, t);
    p.uiUnanswered(t);
    p.uiUnanswered(t);
    EXPECT_EQ(p.nextUi(t + cfg::kXuBackoffMs + cfg::kXuPollMs, buf, sizeof(buf)), 4u);
    // The rotation is not shifted by the :XU poll (own timer).
    XnPoller q;
    char b[40];
    EXPECT_EQ(q.nextUi(0, b, 3), 0u);  // tiny buffer
    NetState s = makeState();
    EXPECT_GT(q.next(s, 1000, b, sizeof(b)), 0u);
}

// A module waiting for the mount state (main.cpp xuWanted) gets the poll at once, past the period and a backoff; once.
TEST(XnTest, UiNowSendsAtOnce)
{
    XnPoller p;
    char buf[8];
    EXPECT_EQ(p.nextUi(100, buf, sizeof(buf)), 4u);
    EXPECT_EQ(p.nextUi(150, buf, sizeof(buf)), 0u);
    p.uiNow();
    EXPECT_EQ(p.nextUi(150, buf, sizeof(buf)), 4u);
    EXPECT_EQ(p.nextUi(160, buf, sizeof(buf)), 0u);  // then the period again
    for (int i = 0; i < cfg::kXuMisses; ++i)
        p.uiUnanswered(200);
    EXPECT_EQ(p.nextUi(200 + cfg::kXuPollMs, buf, sizeof(buf)), 0u);  // backing off
    p.uiNow();
    EXPECT_EQ(p.nextUi(200 + cfg::kXuPollMs, buf, sizeof(buf)), 4u);
}

// RA and DEC for the mnt push: :GR# then :GD# after an answered :XU# while a page subscribes (a deaf Drive or the :XU#
// backoff sends none), at most once per poll period (a uiNow burst adds no pairs).
TEST(XnTest, PosFollowsAnsweredUi)
{
    XnPoller p;
    char buf[8];
    EXPECT_EQ(p.nextPos(buf, sizeof(buf)), 0u);  // no :XU# answer yet
    p.uiAnswered(false, 1000);
    EXPECT_EQ(p.nextPos(buf, sizeof(buf)), 0u);  // nobody subscribed
    p.uiAnswered(true, 2000);
    EXPECT_EQ(p.nextPos(buf, 3), 0u);  // tiny buffer: nothing, still due
    ASSERT_EQ(p.nextPos(buf, sizeof(buf)), 4u);
    EXPECT_STREQ(buf, ":GR#");
    ASSERT_EQ(p.nextPos(buf, sizeof(buf)), 4u);
    EXPECT_STREQ(buf, ":GD#");
    EXPECT_EQ(p.nextPos(buf, sizeof(buf)), 0u);
    p.uiAnswered(true, 2100);  // an extra :XU# (uiNow) inside the period
    EXPECT_EQ(p.nextPos(buf, sizeof(buf)), 0u);
    p.uiAnswered(true, 2000 + cfg::kXuPollMs - 100);  // the next poll, early by a little
    EXPECT_EQ(p.nextPos(buf, sizeof(buf)), 4u);
}
