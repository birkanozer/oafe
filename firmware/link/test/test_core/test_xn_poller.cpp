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

// The Drive's STOPs the Link did not write: :XU field 19 against the :Q# the arbiter wrote.
TEST(XnTest, DriveStopsCountsOnlyStopsTheLinkDidNotWrite)
{
    DriveStops d;
    d.onXu(5, 0);  // baseline
    EXPECT_EQ(d.count(), 0u);
    d.onXu(6, 0);  // an LCD STOP
    EXPECT_EQ(d.count(), 1u);
    d.onXu(7, 1);  // a :Q# of ours (or a phone's) in the same window: explained
    EXPECT_EQ(d.count(), 1u);
    d.onXu(7, 2);  // a :Q# written after the poll went out: shows next time
    d.onXu(8, 2);
    EXPECT_EQ(d.count(), 1u);
    d.onXu(10, 3);  // ours and an LCD STOP together
    EXPECT_EQ(d.count(), 2u);
    d.onXu(10, 4);  // a :Q# the Drive never counted: carried once, then forgotten
    d.onXu(10, 4);
    d.onXu(11, 4);  // so a later LCD STOP still counts
    EXPECT_EQ(d.count(), 3u);
    d.onXu(1, 4);  // wraps 11 -> 255 -> 1: 246 STOPs (a Drive reset reads the same: the safe side)
    EXPECT_EQ(d.count(), 249u);
}

TEST(XnTest, DriveStopsWithoutTheFieldNeverCounts)
{
    DriveStops d;
    d.onXu(-1, 0);  // an older Drive (17 or 18 fields), or no :XU at all
    d.onXu(-1, 3);
    EXPECT_EQ(d.count(), 0u);
    d.onXu(4, 3);  // the field appears (the Drive updated): a fresh baseline, nothing counted
    EXPECT_EQ(d.count(), 0u);
    d.onXu(-1, 3);  // gone again (two replies in a row): the next one is a baseline too
    d.onXu(-1, 3);
    d.onXu(9, 3);
    EXPECT_EQ(d.count(), 0u);
}

// One garbled :XU# keeps the baseline (an LCD STOP across it still counts) and the :Q# not yet matched: no comparison
// was made, so the Link's own :Q# still explains a step in the next reply.
TEST(XnTest, DriveStopsKeepsItsBaselineThroughOneBadReply)
{
    DriveStops d;
    d.onXu(5, 0);   // baseline
    d.onXu(-1, 0);  // garbled
    d.onXu(6, 0);   // an LCD STOP across it
    EXPECT_EQ(d.count(), 1u);
    d.onXu(6, 1);   // a :Q# of ours written after this poll went out
    d.onXu(-1, 1);  // garbled
    d.onXu(7, 1);   // ours shows now: explained
    EXPECT_EQ(d.count(), 1u);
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

// ================================================================ :XNS / :XNC (the LCD's saved networks, update channel)
namespace
{
NetState savedState(uint8_t n, int8_t joined = -1)
{
    NetState s = makeState();
    static const char *const kNames[] = {"Home Net", "Phone#1", "Third", "Fourth", "Fifth"};
    s.saved  = n;
    s.joined = joined;
    for (uint8_t i = 0; i < n; ++i)
        std::strncpy(s.savedSsid[i], kNames[i], sizeof(s.savedSsid[i]) - 1);
    return s;
}

std::string xns(const NetState &s, uint8_t i, unsigned tag = 42)
{
    char b[48];
    const size_t n = buildXns(s, tag, i, b, sizeof b);
    return std::string(b, n);
}
}  // namespace

TEST(XnTest, XnsEntriesAndTag)
{
    const NetState s = savedState(2, 1);
    EXPECT_EQ(xns(s, 0), ":XNS042200Home Net#");
    EXPECT_EQ(xns(s, 1), ":XNS042211Phone?1#");  // '#' cleaned as :XNN does
    EXPECT_EQ(xns(s, 2), "");  // past the list
    const NetState e = savedState(0);
    EXPECT_EQ(xns(e, 0, 7), ":XNS0070#");
    EXPECT_EQ(xns(e, 1), "");
    // The hash follows the names, the order and the joined entry
    EXPECT_NE(netsHash(savedState(2, 1)), netsHash(savedState(2, 0)));
    NetState swapped = savedState(2, 1);
    std::swap(swapped.savedSsid[0], swapped.savedSsid[1]);
    EXPECT_NE(netsHash(swapped), netsHash(s));
    // The longest: a 20-character name fills the 31-character limit exactly
    NetState l = savedState(5, 4);
    std::strcpy(l.savedSsid[4], "123456789012345678901234567890");
    EXPECT_EQ(xns(l, 4).size(), 31u);
    char small[30];
    EXPECT_EQ(buildXns(l, 42, 4, small, sizeof small), 0u);  // does not fit: nothing
}

TEST(XnTest, XncAndItsReply)
{
    char b[16];
    EXPECT_EQ(std::string(b, buildXnc(0, b, sizeof b)), ":XNC0#");
    EXPECT_EQ(std::string(b, buildXnc(1, b, sizeof b)), ":XNC1#");
    NetOrders o{};
    ASSERT_TRUE(parseXnc("1#", 2, o));
    EXPECT_EQ(o.channel, 1);
    EXPECT_EQ(o.join, -1);
    ASSERT_TRUE(parseXnc("0J2042#", 7, o));
    EXPECT_EQ(o.channel, 0);
    EXPECT_EQ(o.join, 2);
    EXPECT_EQ(o.tag, 42);
    for (const char *bad : {"#", "2#", "1", "0J204#", "0J20420#", "0X2042#", "0J2a42#", "01#"})
        EXPECT_FALSE(parseXnc(bad, std::strlen(bad), o)) << bad;
}

// Only to a Drive whose :XU# has field 20: :XNC every period, the entries in turn while the Drive's list is not this one.
TEST(XnTest, NextNetsFollowsTheDrivesList)
{
    XnPoller p;
    NetState s = savedState(2, 0);
    s.channel  = 1;
    char b[48];
    EXPECT_EQ(p.nextNets(s, 1000, b, sizeof b), 0u);  // no field 20 (an older Drive): nothing
    p.driveNets(-1);                                   // the field, no list held
    EXPECT_STREQ((p.nextNets(s, 1000, b, sizeof b), b), ":XNC1#");
    EXPECT_EQ(p.channelSent(), 1);
    EXPECT_EQ(xns(s, 0, 0), (p.nextNets(s, 1010, b, sizeof b), std::string(b)));  // the first list is tag 0
    EXPECT_EQ(p.nextNets(s, 1100, b, sizeof b), 0u);  // one entry per quarter period
    EXPECT_EQ(xns(s, 1, 0), (p.nextNets(s, 1260, b, sizeof b), std::string(b)));
    EXPECT_EQ(xns(s, 0, 0), (p.nextNets(s, 1510, b, sizeof b), std::string(b)));  // again until the Drive shows it
    p.driveNets(static_cast<int>(p.netsTag(s)));
    EXPECT_EQ(p.nextNets(s, 1760, b, sizeof b), 0u);  // in step: only :XNC
    EXPECT_STREQ((p.nextNets(s, 2000, b, sizeof b), b), ":XNC1#");
    s.joined = 1;  // the station joined another: a new tag, the list again (the turn goes on)
    EXPECT_EQ(xns(s, 1, 1), (p.nextNets(s, 2010, b, sizeof b), std::string(b)));  // the next tag
    p.driveNets(kNoNetsField);
    EXPECT_EQ(p.nextNets(s, 4000, b, sizeof b), 0u);
}

// The tag is a counter bumped on every change of the list: a list never comes back under an old tag (until 1000 changes),
// and seedTag() moves the start.
TEST(XnTest, NetsTagCountsChanges)
{
    XnPoller p;
    p.seedTag(1998);
    NetState a = savedState(2, -1), b = savedState(2, 0);
    EXPECT_EQ(p.netsTag(a), 998u);
    EXPECT_EQ(p.netsTag(a), 998u);  // unchanged
    EXPECT_EQ(p.netsTag(b), 999u);
    EXPECT_EQ(p.netsTag(a), 0u);   // back to the first list: a new tag, wrapped
}
