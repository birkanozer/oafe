#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "BridgeConfig.hpp"
#include "core/Arbiter.hpp"
#include "core/ClockSync.hpp"

using bridge::ClockSync;
using State = bridge::ClockSync::State;

namespace
{
// 2026-11-30 18:45:10.000 UTC
constexpr int64_t kUtcMs = 1796064310000LL;

struct Steps
{
    ClockSync cs;
    uint32_t now = 1000;
    std::string next(int64_t utcMs = kUtcMs, bool clientClock = false)
    {
        char out[40];
        const size_t n = cs.next(utcMs, clientClock, now, out, sizeof(out));
        if (n == 0 && cs.wantsXu())  // the :XU step sends nothing: main.cpp's one :XU# poll answers it
            return ":XU#";
        return std::string(out, n);
    }
    void reply(const char *r) { cs.reply(r, std::strlen(r), now); }
};
}  // namespace

TEST(ClockSyncTest, CivilDates)
{
    auto c = bridge::civilOf(0);
    EXPECT_EQ(c.year, 1970);
    EXPECT_EQ(c.month, 1);
    EXPECT_EQ(c.day, 1);
    c = bridge::civilOf(kUtcMs / 1000);
    EXPECT_EQ(c.year, 2026);
    EXPECT_EQ(c.month, 11);
    EXPECT_EQ(c.day, 30);
    EXPECT_EQ(c.hour, 18);
    EXPECT_EQ(c.minute, 45);
    EXPECT_EQ(c.second, 10);
    c = bridge::civilOf(951782400);  // 2000-02-29 00:00:00, a leap day of a century leap year
    EXPECT_EQ(c.month, 2);
    EXPECT_EQ(c.day, 29);
    c = bridge::civilOf(-1);  // 1969-12-31 23:59:59
    EXPECT_EQ(c.year, 1969);
    EXPECT_EQ(c.day, 31);
    EXPECT_EQ(c.second, 59);
}

TEST(ClockSyncTest, ParseGg)
{
    int h = 99;
    EXPECT_TRUE(bridge::parseGg("-03#", 4, h));
    EXPECT_EQ(h, -3);
    EXPECT_TRUE(bridge::parseGg("+05#", 4, h));
    EXPECT_EQ(h, 5);
    EXPECT_TRUE(bridge::parseGg("+7.0#", 5, h));
    EXPECT_EQ(h, 7);
    EXPECT_FALSE(bridge::parseGg("03#", 3, h));
    EXPECT_FALSE(bridge::parseGg("#", 1, h));
    EXPECT_FALSE(bridge::parseGg("-123#", 5, h));
}

TEST(ClockSyncTest, ParseXu)
{
    bool d = true, t = true;
    const char *a = "0,0,0,0,1,0,0,00000,11111,0,0,0#";
    EXPECT_TRUE(bridge::parseXuClock(a, std::strlen(a), d, t));
    EXPECT_FALSE(d);
    EXPECT_FALSE(t);
    const char *b = "1,1,0,0,0,0,0,00000,11000,0,0,0#";
    EXPECT_TRUE(bridge::parseXuClock(b, std::strlen(b), d, t));
    EXPECT_TRUE(d);
    EXPECT_FALSE(t);
    EXPECT_FALSE(bridge::parseXuClock("#", 1, d, t));
    EXPECT_FALSE(bridge::parseXuClock("0,2,0,#", 7, d, t));
}

// The :XU step waits for the bridge's :XU# poll (main.cpp): no command of its own, once.
TEST(ClockSyncTest, XuComesFromTheSharedPoll)
{
    ClockSync cs;
    char out[40];
    EXPECT_EQ(cs.next(kUtcMs, false, 1000, out, sizeof(out)), 4u);  // :GG#
    cs.reply("-03#", 4, 1000);
    EXPECT_FALSE(cs.wantsXu());
    EXPECT_EQ(cs.next(kUtcMs, false, 1000, out, sizeof(out)), 0u);
    EXPECT_TRUE(cs.wantsXu());
    EXPECT_EQ(cs.next(kUtcMs, false, 1000, out, sizeof(out)), 0u);
    cs.noReply(1000);  // the poll got no reply: retried later
    EXPECT_FALSE(cs.wantsXu());
}

TEST(ClockSyncTest, NothingBeforeSntp)
{
    Steps r;
    EXPECT_EQ(r.next(0), "");
    EXPECT_EQ(r.cs.state(), State::Wait);
}

// UTC+3 (:GG# "-03"): the Robin gets local time, UTC + 3 h.
TEST(ClockSyncTest, SetsLocalDateAndTimeFromTheStoredOffset)
{
    Steps r;
    EXPECT_EQ(r.next(), ":GG#");
    EXPECT_EQ(r.next(), "");  // one command at a time
    r.reply("-03#");
    EXPECT_EQ(r.next(), ":XU#");
    r.reply("0,0,0,0,1,0,0,00000,11111,0,0,0#");
    EXPECT_EQ(r.next(), ":SC11/30/26#");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next(kUtcMs + 2000), ":SL21:45:12#");  // built from the clock at submit time
    r.reply("1");
    EXPECT_EQ(r.cs.state(), State::Done);
    EXPECT_EQ(r.next(), "");
}

TEST(ClockSyncTest, RoundsWithTheWayToTheRobin)
{
    Steps r;
    r.next();
    r.reply("+00#");
    r.next();
    r.reply("0,0,0,0,0,0,0,00000,11000,0,0,0#");
    r.next();
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next(kUtcMs + 400), ":SL18:45:11#");  // .4 s + 0.1 s rounds up
}

TEST(ClockSyncTest, ASetClockIsLeftAlone)
{
    Steps r;
    r.next();
    r.reply("-03#");
    r.next();
    r.reply("1,1,1,0,0,0,0,00000,11000,0,0,0#");  // the phone or the LCD set it
    EXPECT_EQ(r.cs.state(), State::Skipped);
    EXPECT_EQ(r.next(), "");
    Steps onlyDate;
    onlyDate.next();
    onlyDate.reply("-03#");
    onlyDate.next();
    onlyDate.reply("0,1,0,0,0,0,0,00000,11000,0,0,0#");
    EXPECT_EQ(onlyDate.cs.state(), State::Skipped);
}

TEST(ClockSyncTest, AClientClockCommandEndsIt)
{
    Steps r;
    EXPECT_EQ(r.next(kUtcMs, true), "");
    EXPECT_EQ(r.cs.state(), State::Skipped);
    Steps mid;  // between the bridge's commands
    mid.next();
    mid.reply("-03#");
    mid.next();
    mid.reply("0,0,0,0,0,0,0,00000,11000,0,0,0#");
    EXPECT_EQ(mid.next(kUtcMs, true), "");
    EXPECT_EQ(mid.cs.state(), State::Skipped);
}

TEST(ClockSyncTest, MidnightBetweenDateAndTimeResendsTheDate)
{
    Steps r;
    const int64_t late = 1796083199000LL;  // 2026-11-30 23:59:59 UTC
    r.next(late);
    r.reply("+00#");
    r.next(late);
    r.reply("0,0,0,0,0,0,0,00000,11000,0,0,0#");
    EXPECT_EQ(r.next(late), ":SC11/30/26#");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next(late + 1000), ":SC12/01/26#");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next(late + 1000), ":SL00:00:00#");
}

TEST(ClockSyncTest, NoReplyRetriesTheSameStepLater)
{
    Steps r;
    r.next();
    r.reply("-03#");
    r.next();
    r.reply("0,0,0,0,0,0,0,00000,11000,0,0,0#");
    r.next();
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next().substr(0, 3), ":SL");
    r.cs.noReply(r.now);
    EXPECT_FALSE(r.cs.awaiting());
    EXPECT_EQ(r.next(), "");
    r.now += bridge::cfg::kClockRetryMs - 1;
    EXPECT_EQ(r.next(), "");
    r.now += 1;
    EXPECT_EQ(r.next().substr(0, 3), ":SL");  // the date is set by now: the time must still go
    r.reply("0");                             // refused: later again
    EXPECT_EQ(r.next(), "");
    r.now += bridge::cfg::kClockRetryMs;
    EXPECT_EQ(r.next().substr(0, 3), ":SL");
    r.reply("1");
    EXPECT_EQ(r.cs.state(), State::Done);
}

TEST(ClockSyncTest, NoUiStateRetries)
{
    Steps r;
    r.next();
    r.reply("-03#");
    r.next();
    r.reply("#");  // a firmware without :XU
    EXPECT_EQ(r.next(), "");
    r.now += bridge::cfg::kClockRetryMs;
    EXPECT_EQ(r.next(), ":XU#");
}

namespace
{
struct NullPort : bridge::RobinPort
{
    void write(const char *, size_t) override {}
};
struct NullSink : bridge::ClientSink
{
    void reply(bridge::ClientId, const char *, size_t) override {}
    void kick(bridge::ClientId) override {}
};
}  // namespace

TEST(ClockSyncTest, ArbiterSeesClientClockCommands)
{
    NullPort port;
    NullSink sink;
    bridge::Arbiter arb(port, sink);
    arb.submit(0, ":SC11/30/26#", 12);  // the bridge's own
    arb.submit(1, ":Sg-028*59#", 11);   // longitude
    EXPECT_FALSE(arb.clientClock());
    arb.submit(1, ":SG-03#", 7);
    EXPECT_TRUE(arb.clientClock());
    bridge::Arbiter arb2(port, sink);
    arb2.submit(2, ":SL21:45:12#", 12);
    EXPECT_TRUE(arb2.clientClock());
    arb2.clearClientClock();  // the Drive reset: its old boot's clock commands are forgotten
    EXPECT_FALSE(arb2.clientClock());
}

// A clock pushed under a Sync would shift the alignment: never then; tracking or moving: later.
TEST(ClockSyncTest, NeverUnderASyncNotWhileTracking)
{
    {
        Steps r;
        r.next();
        r.reply("-03#");
        EXPECT_EQ(r.next(), ":XU#");
        r.reply("0,0,0,1,0,0,0,00000,11000,0,0,0#");  // synced
        EXPECT_EQ(r.cs.state(), State::Skipped);
        EXPECT_EQ(r.next(), "");
    }
    for (const char *xu : {"1,0,0,0,0,0,0,00000,11000,0,0,0#", "2,0,0,0,0,0,0,00000,11000,0,0,0#"})
    {
        Steps r;
        r.next();
        r.reply("-03#");
        r.next();
        r.reply(xu);  // tracking (TRACK_ON_BOOT) or a GoTo: not now
        EXPECT_EQ(r.next(), "") << xu;
        r.now += bridge::cfg::kClockRetryMs;
        EXPECT_EQ(r.next(), ":XU#");
        r.reply("0,0,0,0,0,0,0,00000,11000,0,0,0#");
        EXPECT_EQ(r.next(), ":SC11/30/26#");
    }
}

namespace
{
constexpr const char *kXuUnset = "0,0,0,0,0,0,0,00000,11000,0,0,0#";
constexpr const char *kXuSet   = "0,1,1,0,0,0,0,00000,11000,0,0,0#";

// The Drive's clock set by the Link once (:GG#, :XU#, :SC, :SL acknowledged): Done.
void runToDone(Steps &r)
{
    EXPECT_EQ(r.next(), ":GG#");
    r.reply("-03#");
    EXPECT_EQ(r.next(), ":XU#");
    r.reply(kXuUnset);
    EXPECT_EQ(r.next().substr(0, 3), ":SC");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next().substr(0, 3), ":SL");
    r.reply("1");
    EXPECT_EQ(r.cs.state(), State::Done);
}
}  // namespace

// v0.20: not once per Link boot but whenever the Drive reports its clock unset again (a Drive reset with the Link up).
TEST(ClockSyncTest, ADriveResetGetsTheClockAgain)
{
    Steps r;
    runToDone(r);
    const std::string xu = std::string(kXuSet);
    EXPECT_FALSE(r.cs.observeXu(xu.c_str(), xu.size()));  // the Drive keeps what it was given
    EXPECT_EQ(r.next(), "");
    EXPECT_TRUE(r.cs.observeXu(kXuUnset, std::strlen(kXuUnset)));  // reset: date and time 0 again
    EXPECT_EQ(r.cs.state(), State::Wait);
    EXPECT_EQ(r.next(), ":GG#");  // the whole sequence again
    r.reply("-03#");
    EXPECT_EQ(r.next(), ":XU#");
    r.reply(kXuUnset);
    EXPECT_EQ(r.next(), ":SC11/30/26#");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next(), ":SL21:45:10#");
    r.reply("1");
    EXPECT_EQ(r.cs.state(), State::Done);
    EXPECT_EQ(r.next(), "");
}

// B3: a Drive reset after our :SC was taken and before our :SL: date and time both go again, from the date. Also when
// the :SL itself landed on the new boot (time set, date not).
TEST(ClockSyncTest, ADriveResetBetweenDateAndTimeSendsBothAgain)
{
    Steps r;
    r.next();
    r.reply("-03#");
    r.next();
    r.reply(kXuUnset);
    EXPECT_EQ(r.next(), ":SC11/30/26#");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_FALSE(r.cs.observeXu(kXuUnset, std::strlen(kXuUnset)));  // the reset, before the :SL went
    EXPECT_EQ(r.next(), ":SC11/30/26#");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next(), ":SL21:45:10#");
    r.reply("1");
    EXPECT_EQ(r.cs.state(), State::Done);
    const char *timeOnly = "0,0,1,0,0,0,0,00000,11000,0,0,0#";  // the :SL landed on a new boot
    EXPECT_FALSE(r.cs.observeXu(timeOnly, std::strlen(timeOnly)));
    EXPECT_EQ(r.next(), ":SC11/30/26#");
    r.reply("1Updating Planetary Data#                              #");
    EXPECT_EQ(r.next(), ":SL21:45:10#");
    r.reply("1");
    EXPECT_FALSE(r.cs.observeXu(kXuSet, std::strlen(kXuSet)));
    EXPECT_EQ(r.next(), "");
}

// A clock someone else set (Skipped) is never resent for a lost date: only our own.
TEST(ClockSyncTest, ALostDateOfAClockSomeoneSetIsLeftAlone)
{
    Steps r;
    r.next();
    r.reply("-03#");
    r.next();
    r.reply(kXuSet);
    EXPECT_EQ(r.cs.state(), State::Skipped);
    const char *timeOnly = "0,0,1,0,0,0,0,00000,11000,0,0,0#";
    EXPECT_FALSE(r.cs.observeXu(timeOnly, std::strlen(timeOnly)));
    EXPECT_EQ(r.next(), "");
}

// Both unset, never seen set: nothing to re-arm (a phone may be mid-way through its own clock commands).
TEST(ClockSyncTest, UnsetWithoutHavingBeenSetReArmsNothing)
{
    Steps r;
    r.next(kUtcMs, true);  // a client clock command: Skipped for this Drive boot
    EXPECT_EQ(r.cs.state(), State::Skipped);
    EXPECT_FALSE(r.cs.observeXu(kXuUnset, std::strlen(kXuUnset)));
    EXPECT_EQ(r.cs.state(), State::Skipped);
    EXPECT_EQ(r.next(kUtcMs, true), "");
}

// A clock a client or the LCD set (XU shows it set) is never overwritten; only a later reset (unset after set) re-arms.
TEST(ClockSyncTest, AClientClockIsNeverOverwrittenButAResetAfterItReArms)
{
    Steps r;
    EXPECT_EQ(r.next(), ":GG#");
    r.reply("-03#");
    EXPECT_EQ(r.next(), ":XU#");
    r.reply(kXuSet);
    EXPECT_EQ(r.cs.state(), State::Skipped);
    EXPECT_FALSE(r.cs.observeXu(kXuSet, std::strlen(kXuSet)));
    EXPECT_EQ(r.next(), "");
    EXPECT_TRUE(r.cs.observeXu(kXuUnset, std::strlen(kXuUnset)));  // the Drive reset
    // ...and the phone sets the clock again before the Link gets to it: the client command ends it for this boot
    EXPECT_EQ(r.next(kUtcMs, true), "");
    EXPECT_EQ(r.cs.state(), State::Skipped);
    EXPECT_EQ(r.next(kUtcMs, true), "");
}

TEST(ClockSyncTest, AfterAResetNothingWithoutSntp)
{
    Steps r;
    runToDone(r);
    EXPECT_TRUE(r.cs.observeXu(kXuUnset, std::strlen(kXuUnset)));
    EXPECT_EQ(r.next(0), "");
    EXPECT_EQ(r.cs.state(), State::Wait);
    EXPECT_EQ(r.next(), ":GG#");  // SNTP arrives
}

// A reset while the Drive tracks or moves: the existing guards still hold (the :XU step waits).
TEST(ClockSyncTest, AfterAResetNotWhileTracking)
{
    Steps r;
    runToDone(r);
    EXPECT_TRUE(r.cs.observeXu(kXuUnset, std::strlen(kXuUnset)));
    r.next();
    r.reply("-03#");
    r.next();
    r.reply("1,0,0,0,0,0,0,00000,11000,0,0,0#");  // TRACK_ON_BOOT
    EXPECT_EQ(r.next(), "");
    EXPECT_EQ(r.cs.state(), State::Xu);
}

// A reply that is not a :XU# answer changes nothing.
TEST(ClockSyncTest, ObserveXuIgnoresGarbage)
{
    Steps r;
    runToDone(r);
    EXPECT_FALSE(r.cs.observeXu("#", 1));
    EXPECT_FALSE(r.cs.observeXu("0,2,0,#", 7));
    EXPECT_EQ(r.cs.state(), State::Done);
}

TEST(ClockSyncTest, ParseXuSync)
{
    int st    = -1;
    bool sync = false;
    ASSERT_TRUE(bridge::parseXuSync("1,1,1,1,0,0,0,00000,11000,0,0,0#", std::strlen("1,1,1,1,0,0,0,00000,11000,0,0,0#"), st, sync));
    EXPECT_EQ(st, 1);
    EXPECT_TRUE(sync);
    ASSERT_TRUE(bridge::parseXuSync("0,0,0,0,0", std::strlen("0,0,0,0,0"), st, sync));
    EXPECT_EQ(st, 0);
    EXPECT_FALSE(sync);
    const char *xu13 = "1,1,1,1,0,0,0,00000,11000,0,0,0,1#";  // a v0.18 Drive: the unsaved field appended
    ASSERT_TRUE(bridge::parseXuSync(xu13, std::strlen(xu13), st, sync));
    EXPECT_TRUE(sync);
    bool d = false, t = false;
    ASSERT_TRUE(bridge::parseXuClock(xu13, std::strlen(xu13), d, t));
    EXPECT_TRUE(d && t);
    const char *xu17 = "1,1,1,1,0,0,0,00000,11000,0,0,0,1,0,11---,1,0#";  // v0.20: home, site, lock appended
    ASSERT_TRUE(bridge::parseXuSync(xu17, std::strlen(xu17), st, sync));
    EXPECT_TRUE(sync);
    ASSERT_TRUE(bridge::parseXuClock(xu17, std::strlen(xu17), d, t));
    EXPECT_FALSE(bridge::parseXuSync("0,0,0,2,0", std::strlen("0,0,0,2,0"), st, sync));
    EXPECT_FALSE(bridge::parseXuSync("0,0,0", std::strlen("0,0,0"), st, sync));
    EXPECT_FALSE(bridge::parseXuSync("#", std::strlen("#"), st, sync));
}

// The site longitude read (:Gg#): when the Drive's :XU# site flag comes on, again after a client's :Sg or the Drive's
// return; a lost or unreadable reply is asked again after kClockRetryMs, the last value kept meanwhile.
namespace
{
// The latitude read that follows every answered :Gg# (m04: the images' site).
void latRead(bridge::SiteRead &s, uint32_t now)
{
    char cmd[8];
    ASSERT_EQ(s.next(true, true, now, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gt#");
    s.reply("+41*01#", 7, now);
    EXPECT_TRUE(s.site().latKnown);
}
}  // namespace

TEST(SiteReadTest, ReadsWhenTheSiteIsSetAndAgainAfterSg)
{
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(1);
    EXPECT_FALSE(s.site().known);
    EXPECT_EQ(s.next(false, false, 0, cmd, sizeof(cmd)), 0u);  // the :XU# poll lost: no Drive now
    ASSERT_EQ(s.next(true, true, 0, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gg#");
    s.reply("-135*00#", 8, 10);
    EXPECT_TRUE(s.site().known);
    EXPECT_DOUBLE_EQ(s.site().lonEast, 135);
    latRead(s, 15);
    EXPECT_EQ(s.next(true, true, 20, cmd, sizeof(cmd)), 0u);  // read: nothing due
    s.onClient(":SG-09#", 7);                                    // the UTC offset, not the site
    EXPECT_EQ(s.next(true, true, 30, cmd, sizeof(cmd)), 0u);
    s.onClient(":St+41*01#", 10);  // the latitude (m04): both read again
    ASSERT_EQ(s.next(true, true, 32, cmd, sizeof(cmd)), 4u);
    s.reply("-135*00#", 8, 34);
    latRead(s, 36);
    s.onClient(":Sg+105*00#", 11);
    ASSERT_EQ(s.next(true, true, 40, cmd, sizeof(cmd)), 4u);
    s.reply("+105*00#", 8, 50);
    EXPECT_DOUBLE_EQ(s.site().lonEast, -105);
    latRead(s, 55);
    s.again();  // the Drive answers again after a lost :XU#
    EXPECT_EQ(s.next(true, true, 60, cmd, sizeof(cmd)), 4u);
}

// The Drive loads its stored site (100 E when never stored) at boot but counts it only once set or confirmed: the
// longitude is trusted only while :XU# says so (noon UTC otherwise), and read again when the flag comes on.
TEST(SiteReadTest, OnlyASetSiteCounts)
{
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(0);
    EXPECT_EQ(s.next(true, true, 0, cmd, sizeof(cmd)), 0u);  // not set: no read at all
    s.onClient(":Sg-100*00#", 11);                          // half a site (the flag needs :St too)
    EXPECT_EQ(s.next(true, true, 10, cmd, sizeof(cmd)), 0u);
    s.onXu(1);
    ASSERT_EQ(s.next(true, true, 20, cmd, sizeof(cmd)), 4u);
    s.reply("-100*00#", 8, 30);
    EXPECT_TRUE(s.site().known);
    s.onXu(0);  // the Drive rebooted: its site is not set any more
    EXPECT_FALSE(s.site().known);
    EXPECT_EQ(s.next(true, true, 1000000, cmd, sizeof(cmd)), 0u);
    s.onXu(-1);  // an older Drive without the field: never trusted
    EXPECT_FALSE(s.site().known);
    s.onXu(1);  // set again (maybe another site): unknown until read, read at once
    EXPECT_FALSE(s.site().known);
    ASSERT_EQ(s.next(true, true, 1000010, cmd, sizeof(cmd)), 4u);
    s.reply("+105*00#", 8, 1000020);
    EXPECT_TRUE(s.site().known);
    EXPECT_DOUBLE_EQ(s.site().lonEast, -105);
}

// Every read waits for quiet (no client command, no motion the Drive reports; guiding and sessions do not count, main.cpp
// siteQuiet): the first, the retries, an :Sg's.
// The flag seen set again and again reads once.
TEST(SiteReadTest, EveryReadWaitsForQuiet)
{
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(1);
    EXPECT_EQ(s.next(true, false, 0, cmd, sizeof(cmd)), 0u);
    ASSERT_EQ(s.next(true, true, 10, cmd, sizeof(cmd)), 4u);
    s.noReply(20);
    const uint32_t retry = 20 + bridge::cfg::kClockRetryMs;
    EXPECT_EQ(s.next(true, false, retry, cmd, sizeof(cmd)), 0u);
    ASSERT_EQ(s.next(true, true, retry + 1, cmd, sizeof(cmd)), 4u);
    s.reply("-135*00#", 8, retry + 2);
    latRead(s, retry + 2);
    s.onXu(1);  // the next :XU# polls say set again: nothing to read
    s.onXu(1);
    EXPECT_EQ(s.next(true, true, retry + 3, cmd, sizeof(cmd)), 0u);
    EXPECT_TRUE(s.site().known);
    s.onClient(":Sg-136*00#", 11);
    EXPECT_EQ(s.next(true, false, retry + 4, cmd, sizeof(cmd)), 0u);
    EXPECT_EQ(s.next(true, true, retry + 5, cmd, sizeof(cmd)), 4u);
}

// An LCD longitude edit changes nothing in :XU#: read again every kSiteRecheckMs, only while quiet.
TEST(SiteReadTest, IdleRecheck)
{
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(1);
    ASSERT_EQ(s.next(true, true, 0, cmd, sizeof(cmd)), 4u);
    s.reply("-135*00#", 8, 100);
    latRead(s, 100);
    const uint32_t due = 100 + bridge::cfg::kSiteRecheckMs;
    EXPECT_EQ(s.next(true, true, due - 1, cmd, sizeof(cmd)), 0u);
    EXPECT_EQ(s.next(true, false, due, cmd, sizeof(cmd)), 0u);  // a client command or a GoTo: not now
    ASSERT_EQ(s.next(true, true, due + 5000, cmd, sizeof(cmd)), 4u);
    s.reply("-136*00#", 8, due + 5100);
    latRead(s, due + 5100);
    EXPECT_DOUBLE_EQ(s.site().lonEast, 136);
    EXPECT_EQ(s.next(true, true, due + 5200, cmd, sizeof(cmd)), 0u);
}

TEST(SiteReadTest, LostOrGarbledRepliesRetryLater)
{
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(1);
    ASSERT_EQ(s.next(true, true, 1000, cmd, sizeof(cmd)), 4u);
    s.noReply(1100);
    EXPECT_EQ(s.next(true, true, 1100 + bridge::cfg::kClockRetryMs - 1, cmd, sizeof(cmd)), 0u);  // never once a pass
    ASSERT_EQ(s.next(true, true, 1100 + bridge::cfg::kClockRetryMs, cmd, sizeof(cmd)), 4u);
    s.reply("-028*59#", 8, 40000);
    ASSERT_TRUE(s.site().known);
    latRead(s, 40050);  // the pair done: what follows is a :Gg# again
    s.onClient(":Sg-030*00#", 11);
    ASSERT_EQ(s.next(true, true, 40100, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gg#");
    s.reply("#", 1, 40200);  // garbage: the last value stays, asked again later
    EXPECT_TRUE(s.site().known);
    EXPECT_DOUBLE_EQ(s.site().lonEast, 28 + 59 / 60.0);
    EXPECT_EQ(s.next(true, true, 40300, cmd, sizeof(cmd)), 0u);
    EXPECT_EQ(s.next(true, true, 40200 + bridge::cfg::kClockRetryMs, cmd, sizeof(cmd)), 4u);
    s.onClient(":Sg-030*00#", 11);  // a new :Sg reads at once, past the wait
    EXPECT_EQ(s.next(true, true, 40400, cmd, sizeof(cmd)), 4u);
}

// A client's :Sg while the Link's :Gg# is in flight: that reply carries the old site, so it is read once more.
TEST(SiteReadTest, SgDuringTheReadAsksAgain)
{
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(1);
    ASSERT_EQ(s.next(true, true, 0, cmd, sizeof(cmd)), 4u);
    s.onClient(":Sg-135*00#", 11);
    s.reply("+105*00#", 8, 10);
    latRead(s, 15);
    EXPECT_DOUBLE_EQ(s.site().lonEast, -105);
    ASSERT_EQ(s.next(true, true, 20, cmd, sizeof(cmd)), 4u);
    s.reply("-135*00#", 8, 30);
    EXPECT_DOUBLE_EQ(s.site().lonEast, 135);
    latRead(s, 35);
    EXPECT_EQ(s.next(true, true, 40, cmd, sizeof(cmd)), 0u);
}

// A Drive reset with the site set on its LCD before the new boot's first answered :XU#: field 16 never shows 0, only
// the clock says the Drive restarted (date and time unset after set). main.cpp reads the site again then.
TEST(SiteReadTest, ADriveResetSeenByItsClockReadsAgain)
{
    Steps r;
    runToDone(r);
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(1);
    ASSERT_EQ(s.next(true, true, 0, cmd, sizeof(cmd)), 4u);
    s.reply("-135*00#", 8, 10);
    latRead(s, 15);
    EXPECT_FALSE(r.cs.observeXu(kXuSet, std::strlen(kXuSet)));
    s.onXu(1);
    EXPECT_EQ(s.next(true, true, 20, cmd, sizeof(cmd)), 0u);
    if (r.cs.observeXu(kXuUnset, std::strlen(kXuUnset)))  // as main.cpp onXu
        s.onDriveReset();
    s.onXu(1);  // the site flag never went off
    EXPECT_FALSE(s.site().known);  // the old boot's longitude is not trusted meanwhile
    ASSERT_EQ(s.next(true, true, 30, cmd, sizeof(cmd)), 4u);
    s.reply("-030*00#", 8, 40);
    EXPECT_DOUBLE_EQ(s.site().lonEast, 30);
}

// m04 t04: the latitude comes right after the longitude (never holding it up), is read again after a client's :St,
// retried alone when lost, and forgotten with the site flag or a Drive reset.
TEST(SiteReadTest, LatitudeFollowsTheLongitude)
{
    bridge::SiteRead s;
    char cmd[8];
    s.onXu(1);
    ASSERT_EQ(s.next(true, true, 0, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gg#");
    s.reply("-135*00#", 8, 10);
    EXPECT_TRUE(s.site().known);      // the night rule has its longitude at once
    EXPECT_FALSE(s.site().latKnown);
    ASSERT_EQ(s.next(true, true, 20, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gt#");
    s.noReply(30);  // lost: the latitude alone again, after the wait
    EXPECT_EQ(s.next(true, true, 40, cmd, sizeof(cmd)), 0u);
    ASSERT_EQ(s.next(true, true, 30 + bridge::cfg::kClockRetryMs, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gt#");
    s.reply("-33*52#", 7, 40000);
    ASSERT_TRUE(s.site().latKnown);
    EXPECT_NEAR(s.site().latNorth, -(33 + 52 / 60.0), 1e-9);
    EXPECT_DOUBLE_EQ(s.site().lonEast, 135);
    EXPECT_EQ(s.next(true, true, 40010, cmd, sizeof(cmd)), 0u);
    s.onClient(":St+41*01#", 10);  // a client set the latitude: both read again
    ASSERT_EQ(s.next(true, true, 40020, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gg#");
    s.reply("-135*00#", 8, 40030);
    latRead(s, 40040);
    EXPECT_NEAR(s.site().latNorth, 41 + 1 / 60.0, 1e-9);
    s.onXu(0);  // the flag went off: neither is trusted
    EXPECT_FALSE(s.site().latKnown);
    s.onXu(1);  // set again: unknown until read, the longitude first
    EXPECT_FALSE(s.site().latKnown);
    ASSERT_EQ(s.next(true, true, 50000, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gg#");
    s.reply("-135*00#", 8, 50010);
    s.onDriveReset();  // mid-pair: back to the longitude
    EXPECT_FALSE(s.site().known);
    ASSERT_EQ(s.next(true, true, 50020, cmd, sizeof(cmd)), 4u);
    EXPECT_STREQ(cmd, ":Gg#");
}
