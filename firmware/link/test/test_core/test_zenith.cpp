#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/Sky.hpp"
#include "core/Zenith.hpp"

using namespace bridge;

TEST(Zenith, TargetIsAtHourAngleMinus03AndDecEqualsLatitude)
{
    const ZenithTarget t = zenithTarget(3.0, 40);
    EXPECT_NEAR(t.raHours, 3.3, 1e-9);  // HA = LST - RA = -0.3 h
    EXPECT_DOUBLE_EQ(t.decDeg, 40);
}

TEST(Zenith, LstWrapsPastMidnight)
{
    EXPECT_NEAR(zenithTarget(23.9, 40).raHours, 0.2, 1e-9);
    EXPECT_NEAR(zenithTarget(-0.1, 40).raHours, 0.2, 1e-9);  // a negative LST wraps too
}

TEST(Zenith, SouthernSiteTargetsDecEqualsNegativeLatitudeAndFitsTheDefaultRing)
{
    const ZenithTarget t = zenithTarget(10.0, -35);
    EXPECT_NEAR(t.raHours, 10.3, 1e-9);
    EXPECT_DOUBLE_EQ(t.decDeg, -35);
    EXPECT_TRUE(zenithInRing(t.raHours, 10.0, -35, RaRing{6.5}));  // 7 h ring end minus the 0.5 h guard
}

TEST(Zenith, NorthernTargetFitsTheDefaultRingAndAWrappedLst)
{
    EXPECT_TRUE(zenithInRing(3.3, 3.0, 40, RaRing{6.5}));
    EXPECT_TRUE(zenithInRing(0.2, 23.9, 40, RaRing{6.5}));  // HA still -0.3 across the wrap
}

TEST(Zenith, RingNarrowerThanTheTargetRefuses)
{
    // Either side the Drive may choose (HA + 6 h unflipped, HA - 6 h flipped) must fit: 6.3 h for the flipped one.
    EXPECT_FALSE(zenithInRing(3.3, 3.0, 40, RaRing{6.0}));
    EXPECT_FALSE(zenithInRing(3.3, 3.0, 40, RaRing{5.0}));
    EXPECT_TRUE(zenithInRing(3.3, 3.0, 40, RaRing{6.35}));
    EXPECT_FALSE(zenithInRing(3.3, 3.0, 40, RaRing{std::nan("")}));
}

TEST(Zenith, UnknownInputsRefuse)
{
    EXPECT_FALSE(zenithInRing(std::nan(""), 3.0, 40, RaRing{6.5}));
    EXPECT_FALSE(zenithInRing(3.3, std::nan(""), 40, RaRing{6.5}));
}

// ---- The run's pure parts (m27 t03) ----

TEST(Zenith, RefusalsComeInThePhonesOrder)
{
    ZenithAsk a{false, false, true, 1, '0'};
    EXPECT_EQ(zenithRefusal(a), nullptr);
    a.state = 0;
    EXPECT_EQ(zenithRefusal(a), nullptr);  // the start from idle is allowed
    ZenithAsk all{true, true, false, 6, 'c'};
    EXPECT_STREQ(zenithRefusal(all), "nolink");
    all.xu = true;
    EXPECT_STREQ(zenithRefusal(all), "session");
    all.session = false;
    EXPECT_STREQ(zenithRefusal(all), "busy");
    all.busy = false;
    EXPECT_STREQ(zenithRefusal(all), "parked");
    all.state = 1;
    EXPECT_STREQ(zenithRefusal(all), "noclock");
    all.lock = 's';
    EXPECT_STREQ(zenithRefusal(all), "nosite");
    all.lock = 'h';
    EXPECT_STREQ(zenithRefusal(all), "nohome");
    all.lock = '\0';  // a Drive with no lock field: no info, its own GoTo decides
    EXPECT_EQ(zenithRefusal(all), nullptr);
    for (int moving : {2, 3, 4, 5, 7})
    {
        all.state = moving;
        EXPECT_STREQ(zenithRefusal(all), "busy") << moving;
    }
}

TEST(Zenith, PresetIsTheLongestAtX4OrLess)
{
    DarkPlan p{};
    ASSERT_TRUE(darkPairsParse("10x2,20x8,20x4,20x2,5x1", p));
    DarkPair z = zenithPreset(p);
    EXPECT_DOUBLE_EQ(z.exp, 20);
    EXPECT_EQ(z.gain, 4);  // 20x8 is past x4; of the two 20 s at x4 or less the higher gain
    ASSERT_TRUE(darkPairsParse("26x1,25x4", p));
    z = zenithPreset(p);
    EXPECT_DOUBLE_EQ(z.exp, 26);
    EXPECT_EQ(z.gain, 1);
    ASSERT_TRUE(darkPairsParse("10x8,20x8", p));  // none at x4 or less: the default list's
    z = zenithPreset(p);
    EXPECT_DOUBLE_EQ(z.exp, 25);
    EXPECT_EQ(z.gain, 4);
}

TEST(Zenith, PostBody)
{
    bool lease = false;
    char time[17];
    const char ok[] = R"({"lease":true,"time":"20261220T210304Z"})";
    ASSERT_TRUE(zenithPostParse(ok, sizeof(ok) - 1, lease, time, sizeof(time)));
    EXPECT_TRUE(lease);
    EXPECT_STREQ(time, "20261220T210304Z");
    ASSERT_TRUE(zenithPostParse("{}", 2, lease, time, sizeof(time)));
    EXPECT_FALSE(lease);
    EXPECT_STREQ(time, "");
    for (const char *bad : {R"({"lease":7})", R"({"time":"tonight"})", R"({"lease":true,"lease":false})", "{"})
        EXPECT_FALSE(zenithPostParse(bad, std::strlen(bad), lease, time, sizeof(time))) << bad;
}

TEST(Zenith, ReturnsToTheTrackedTargetElseHome)
{
    EXPECT_EQ(zenithBack(1, true), ZenithBack::Target);
    EXPECT_EQ(zenithBack(1, false), ZenithBack::Home);
    EXPECT_EQ(zenithBack(0, true), ZenithBack::Home);  // idle at the start: nothing was tracked
    EXPECT_EQ(zenithBack(-1, true), ZenithBack::Home);
}

TEST(Zenith, SkyTxtLineCarriesUtcAndKindBeforeTheMethod)
{
    SkyCards c;
    c.has     = true;
    c.sqm     = 20.41f;
    c.zp      = 18.32f;
    c.nStars  = 14;
    c.rms     = 0.12f;
    c.altBand = 80;
    std::snprintf(c.flags, sizeof(c.flags), "floor");
    char line[256];
    ASSERT_GT(zenithSkyLine(c, "20261220T210304Z", line, sizeof(line)), 0u);
    EXPECT_STREQ(line, "sky: sqm=20.41 zp=18.32 n=14 rms=0.12 altb=80 flags=floor utc=20261220T210304Z kind=zenith "
                       "meth=oafe-sky 1\n");
    SkyCards e;
    e.has = true;
    std::snprintf(e.err, sizeof(e.err), "nodark");
    ASSERT_GT(zenithSkyLine(e, "", line, sizeof(line)), 0u);
    EXPECT_STREQ(line, "sky: flags= err=nodark kind=zenith meth=oafe-sky 1\n");
    EXPECT_EQ(zenithSkyLine(c, "20261220T210304Z", line, 40), 0u);  // too short: nothing
    EXPECT_EQ(zenithSkyLine(SkyCards{}, "", line, sizeof(line)), 0u);
}

TEST(Zenith, StatusBody)
{
    ZenithStatus s;
    char out[300];
    ASSERT_TRUE(zenithStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"idle","sky":null,"err":null})");
    s.step = ZenithStep::Done;
    s.hasSky = true;
    s.sky.has = true;
    s.sky.sqm = 20.41f;
    s.sky.alt = 86;
    s.sky.altBand = 80;
    std::snprintf(s.sky.flags, sizeof(s.sky.flags), "moon,floor");
    ASSERT_TRUE(zenithStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"done","sky":{"sqm":20.41,"alt":86,"altb":80,"flags":"moon,floor"},"err":null})");
    s = ZenithStatus{};
    s.step = ZenithStep::Failed;
    s.err  = "lease";
    ASSERT_TRUE(zenithStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"failed","sky":null,"err":"lease"})");
    EXPECT_FALSE(zenithStatusJson(s, out, 20));
}

namespace
{
// A scripted run: each step answers its token (nullptr: goes on); the calls are logged.
struct FakeRun : ZenithPort
{
    const char *aimE = nullptr, *goE = nullptr, *shootE = nullptr, *backE = nullptr;
    const char *skyErr = "";
    bool stop = false;
    std::string log;
    const char *aim() override { return log += "aim ", aimE; }
    const char *go() override { return log += "go ", goE; }
    const char *shoot(SkyCards &out) override
    {
        log += "shoot ";
        out.has = true;
        std::snprintf(out.err, sizeof(out.err), "%s", skyErr);
        return shootE;
    }
    void record(const SkyCards &) override { log += "record "; }
    const char *back() override { return log += "back ", backE; }
    bool stopped() override { return stop; }
    void step(ZenithStep s) override { log += "[" + std::to_string(static_cast<int>(s)) + "] "; }
};
}  // namespace

TEST(Zenith, RunGoesMeasuresRecordsAndReturns)
{
    FakeRun r;
    SkyCards sky;
    bool measured = false;
    EXPECT_EQ(zenithRun(r, sky, measured), nullptr);
    EXPECT_TRUE(measured);
    EXPECT_EQ(r.log, "[1] aim go [2] shoot record [4] back ");
}

// Review Focus 1 and 3: a STOP (or the lease) during the GoTo, the exposure or the return ends the run there: nothing
// after it moves. A limit refuses before any move (Focus 2).
TEST(Zenith, AStopOrALapsedLeaseEndsTheRunWhereItIs)
{
    {
        FakeRun r;
        r.aimE = "limit";
        SkyCards sky;
        bool measured = true;
        EXPECT_STREQ(zenithRun(r, sky, measured), "limit");
        EXPECT_FALSE(measured);
        EXPECT_EQ(r.log, "[1] aim ");
    }
    {
        FakeRun r;
        r.goE = "stopped";
        SkyCards sky;
        bool measured = true;
        EXPECT_STREQ(zenithRun(r, sky, measured), "stopped");
        EXPECT_EQ(r.log, "[1] aim go ");  // no frame, no return GoTo
    }
    {
        FakeRun r;
        r.shootE = "stopped";  // the lease lapsed during the exposure: stopped as by a STOP
        SkyCards sky;
        bool measured = true;
        EXPECT_STREQ(zenithRun(r, sky, measured), "stopped");
        EXPECT_FALSE(measured);
        EXPECT_EQ(r.log, "[1] aim go [2] shoot ");
    }
    {
        FakeRun r;
        r.stop = true;  // during the card write
        SkyCards sky;
        bool measured = false;
        EXPECT_STREQ(zenithRun(r, sky, measured), "stopped");
        EXPECT_TRUE(measured);
        EXPECT_EQ(r.log, "[1] aim go [2] shoot record ");
    }
    {
        FakeRun r;
        r.backE = "stopped";
        SkyCards sky;
        bool measured = false;
        EXPECT_STREQ(zenithRun(r, sky, measured), "stopped");
        EXPECT_TRUE(measured);
    }
}

// No master dark (ruling a): aim() refuses before any move: no GoTo, no frame, no SKY.txt line.
TEST(Zenith, NoMasterDarkRefusesBeforeAnyMove)
{
    FakeRun r;
    r.aimE = "nodark";
    SkyCards sky;
    bool measured = true;
    EXPECT_STREQ(zenithRun(r, sky, measured), "nodark");
    EXPECT_FALSE(measured);
    EXPECT_EQ(r.log, "[1] aim ");
}

// A measurement that gives no value (a frame or solve error, or the mount idle at the zenith: "notrack") is recorded
// with its reason, and the mount still returns.
TEST(Zenith, NoValueStillRecordsAndReturns)
{
    FakeRun r;
    r.skyErr = "notrack";
    SkyCards sky;
    bool measured = false;
    EXPECT_EQ(zenithRun(r, sky, measured), nullptr);
    EXPECT_STREQ(sky.err, "notrack");
    EXPECT_EQ(r.log, "[1] aim go [2] shoot record [4] back ");
    // "notrack" is a reason the card, the line and a re-stack's parse keep.
    const SkyCards c = skyCardsErr("notrack");
    EXPECT_STREQ(c.err, "notrack");
    char line[160];
    ASSERT_GT(skyLine(c, line, sizeof(line)), 0u);
    SkyCards back;
    EXPECT_TRUE(skyLineParse(line, true, back)) << line;
    EXPECT_STREQ(back.err, "notrack");
}

// Ruling (b): idle after the zenith GoTo. Within 1 deg of the zenith the Drive just did not start tracking (skip the
// frame, go back); farther, or no position read, someone stopped or moved it (a STOP: the mount stays put).
TEST(Zenith, IdleArrivalOnlyWithinOneDegreeOfTheZenith)
{
    EXPECT_TRUE(zenithIdleArrival(true, 0.0));
    EXPECT_TRUE(zenithIdleArrival(true, 0.4));
    EXPECT_TRUE(zenithIdleArrival(true, 1.0));
    EXPECT_FALSE(zenithIdleArrival(true, 1.01));
    EXPECT_FALSE(zenithIdleArrival(true, 40.0));
    EXPECT_FALSE(zenithIdleArrival(false, 0.0));  // :GR#/:GD# not read
    EXPECT_FALSE(zenithIdleArrival(true, NAN));
}

// The gate before each own move (m03 contract, ruling 2026-12-21): an LCD STOP since the run began (the Drive's STOP
// count) ends the run, also from idle, where the state alone shows nothing; a client move or STOP first says "moved".
TEST(Zenith, MoveGateSeesAnLcdStopFromIdle)
{
    EXPECT_EQ(zenithMoveGate(true, 0, false, false), nullptr);  // idle start: allowed
    EXPECT_EQ(zenithMoveGate(true, 1, false, false), nullptr);  // tracking
    EXPECT_STREQ(zenithMoveGate(true, 0, false, true), "stopped");  // an LCD STOP while idle
    EXPECT_STREQ(zenithMoveGate(true, 1, false, true), "stopped");
    EXPECT_STREQ(zenithMoveGate(true, 0, true, true), "moved");
    EXPECT_STREQ(zenithMoveGate(true, 2, false, false), "busy");
    EXPECT_STREQ(zenithMoveGate(true, 2, false, false, true), "lcd");  // the Drive's LCD runs a move (field 21)
    EXPECT_STREQ(zenithMoveGate(true, 0, false, true, true), "lcd");   // an LCD STOP and a new LCD move: the LCD's
    EXPECT_STREQ(zenithMoveGate(true, 2, true, false, true), "moved");
    EXPECT_STREQ(zenithMoveGate(false, -1, false, true), "nomount");  // no fresh :XU#: no count either
}
