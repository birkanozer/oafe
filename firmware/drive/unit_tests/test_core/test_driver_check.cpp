#include <gtest/gtest.h>
#include <string>
#include <vector>
#include "core/DriverCheck.hpp"

using core::DriverAccum;
using core::DriverCheck;
using core::DriverHealth;
using H = core::DriverHealth;

namespace {

constexpr uint32_t kOla = 1u << 6, kOlb = 1u << 7, kStealth = 1u << 30, kStst = 1u << 31;
constexpr uint32_t kOtpw = 1u << 0, kOt = 1u << 1, kS2ga = 1u << 2, kS2gb = 1u << 3, kS2vsa = 1u << 4, kS2vsb = 1u << 5;

// n valid samples, the first `a` with ola and the first `b` with olb, plus `extra` OR-ed into the first one.
DriverAccum acc(int n, int a = 0, int b = 0, uint32_t extra = 0)
{
    DriverAccum r;
    for (int i = 0; i < n; ++i)
        r.add((i < a ? kOla : 0) | (i < b ? kOlb : 0) | (i == 0 ? extra : 0));
    return r;
}

}  // namespace

// ---------------- decoder ----------------

TEST(DriverDecodeTest, OkWithCleanSamples)
{
    EXPECT_EQ(H::Ok, core::decodeDriver(true, 0, acc(4)));
}

TEST(DriverDecodeTest, NoUartBeatsEverything)
{
    EXPECT_EQ(H::NoUart, core::decodeDriver(false, 0x07, acc(4, 4, 4, kS2ga | kOt)));
}

TEST(DriverDecodeTest, ShortsNameTheCoil)
{
    EXPECT_EQ(H::ShortA, core::decodeDriver(true, 0, acc(4, 0, 0, kS2ga)));
    EXPECT_EQ(H::ShortA, core::decodeDriver(true, 0, acc(4, 0, 0, kS2vsa)));
    EXPECT_EQ(H::ShortB, core::decodeDriver(true, 0, acc(4, 0, 0, kS2gb)));
    EXPECT_EQ(H::ShortB, core::decodeDriver(true, 0, acc(4, 0, 0, kS2vsb)));
    EXPECT_EQ(H::ShortA, core::decodeDriver(true, 0, acc(4, 0, 0, kS2ga | kS2gb)));  // both: A is named first
}

TEST(DriverDecodeTest, PriorityBelowShort)
{
    EXPECT_EQ(H::ShortB, core::decodeDriver(true, 0x07, acc(4, 4, 4, kS2gb | kOt | kOtpw)));
    EXPECT_EQ(H::Overtemp, core::decodeDriver(true, 0x07, acc(4, 4, 4, kOt | kOtpw)));
    EXPECT_EQ(H::DrvErr, core::decodeDriver(true, 0x03, acc(4, 4, 4, kOtpw)));  // drv_err beats reset, open and hot
    EXPECT_EQ(H::DrvErr, core::decodeDriver(true, 0x04, acc(4)));  // uv_cp counts as a driver error
    EXPECT_EQ(H::Reset, core::decodeDriver(true, 0x01, acc(4, 4, 0, kOtpw)));  // reset beats open and hot
    EXPECT_EQ(H::OpenAB, core::decodeDriver(true, 0, acc(4, 4, 4, kOtpw)));  // open beats hot
    EXPECT_EQ(H::Hot, core::decodeDriver(true, 0, acc(4, 0, 0, kOtpw)));
}

TEST(DriverDecodeTest, OpenLoadIsDebounced)
{
    EXPECT_EQ(H::Ok, core::decodeDriver(true, 0, acc(4, 1)));  // 1 of 4 flickers
    EXPECT_EQ(H::OpenA, core::decodeDriver(true, 0, acc(4, 2)));  // half of the samples
    EXPECT_EQ(H::OpenB, core::decodeDriver(true, 0, acc(4, 0, 3)));
    EXPECT_EQ(H::OpenAB, core::decodeDriver(true, 0, acc(4, 2, 2)));
    EXPECT_EQ(H::OpenB, core::decodeDriver(true, 0, acc(2, 0, 1)));  // two samples are enough
}

TEST(DriverDecodeTest, TooFewValidSamples)
{
    EXPECT_EQ(H::NoSample, core::decodeDriver(true, 0, acc(0)));
    EXPECT_EQ(H::NoSample, core::decodeDriver(true, 0, acc(1, 1)));  // one sample with ola proves nothing
    EXPECT_EQ(H::Hot, core::decodeDriver(true, 0, acc(1, 0, 0, kOtpw)));  // higher priority still wins
}

TEST(DriverDecodeTest, StealthAndStandstillSamplesAreNotValidForOpenLoad)
{
    DriverAccum a;
    for (int i = 0; i < 4; ++i)
    {
        a.add(kStealth | kOla);
        a.add(kStst | kOlb);
    }
    EXPECT_EQ(0, a.n);
    EXPECT_EQ(H::NoSample, core::decodeDriver(true, 0, a));
    a.add(0);
    a.add(0);
    EXPECT_EQ(H::Ok, core::decodeDriver(true, 0, a));  // the invalid ola/olb samples did not count
    a.add(kStealth | kS2gb);  // but a short bit counts from any sample
    EXPECT_EQ(H::ShortB, core::decodeDriver(true, 0, a));
}

TEST(DriverDecodeTest, TwoLegsOfSamplesKeepTheHalfRule)
{
    EXPECT_EQ(H::Ok, core::decodeDriver(true, 0, acc(400, 140)));  // ~200 samples a leg: 35 % flagged is not open
    EXPECT_EQ(H::OpenA, core::decodeDriver(true, 0, acc(400, 200)));
}

TEST(DriverDecodeTest, CountersSaturate)
{
    DriverAccum a;
    for (int i = 0; i < 70000; ++i)
        a.add(kOla);
    EXPECT_EQ(65535, a.n);
    EXPECT_EQ(65535, a.olaN);
    EXPECT_EQ(0, a.olbN);
    EXPECT_EQ(H::OpenA, core::decodeDriver(true, 0, a));
}

// ---------------- sequencer ----------------

namespace {

// Records every call; one counter per UART transaction. moving() is true for `legPolls` polls after a move.
struct FakePort : core::DriverPort
{
    std::vector<std::string> log;  // "G0" gstat, "I0" ifcnt, "D0" drv_status, "C0t" / "C0f" chopper, "M0+100" move
    int uart = 0;
    int32_t steps[5] = {100, 100, 100, 100, 100};
    uint8_t gstat[5] = {};
    uint8_t ifcnt[5] = {};
    uint32_t drv[5] = {};
    bool gstatOk[5] = {true, true, true, true, true};
    uint8_t ifcntPerWrite = 1;  // what a chopper write adds to IFCNT (0: the write was lost)
    bool refuse = false;
    bool refuseBack = false;  // refuse only the move with negative steps
    int ifcntSkip = 0, ifcntFails = 0;  // after `ifcntSkip` good IFCNT reads, `ifcntFails` reads fail
    int drvReads = 0;
    uint32_t drvFailMask = 0;  // bit i: DRV_STATUS read number i (0-based) fails
    int legPolls = 4;
    int movingLeft[5] = {};
    bool chopperTest[5] = {};

    bool touched(uint8_t a) const
    {
        for (const std::string &s : log)
            if (s.size() > 1 && s[1] == static_cast<char>('0' + a))
                return true;
        return false;
    }
    int count(const std::string &s) const
    {
        int n = 0;
        for (const std::string &x : log)
            n += x == s;
        return n;
    }
    void note(const char *k, uint8_t a, const std::string &extra = "")
    {
        log.push_back(std::string(k) + static_cast<char>('0' + a) + extra);
        ++uart;
    }
    bool readGstat(uint8_t a, uint8_t &v) override
    {
        note("G", a);
        v = gstat[a];
        return gstatOk[a];
    }
    bool readIfcnt(uint8_t a, uint8_t &v) override
    {
        note("I", a);
        v = ifcnt[a];
        if (ifcntSkip > 0)
            return --ifcntSkip, true;
        if (ifcntFails > 0)
            return --ifcntFails, false;
        return true;
    }
    bool readDrvStatus(uint8_t a, uint32_t &v) override
    {
        note("D", a);
        v = drv[a];
        const int i = drvReads++;
        return !(drvFailMask >> i & 1);
    }
    void setTestChopper(uint8_t a, bool test) override
    {
        note("C", a, test ? "t" : "f");
        chopperTest[a] = test;
        ifcnt[a] = static_cast<uint8_t>(ifcnt[a] + ifcntPerWrite);
    }
    bool startMove(uint8_t a, int32_t s) override
    {
        note("M", a, (s > 0 ? "+" : "") + std::to_string(s));
        if (refuse || (refuseBack && s < 0))
            return false;
        movingLeft[a] = legPolls;
        return true;
    }
    bool moving(uint8_t a) override
    {
        if (movingLeft[a] <= 0)
            return false;
        --movingLeft[a];
        return true;
    }
    int32_t testSteps(uint8_t a) override { return steps[a]; }
};

// Steps until the check ends; every step may do at most one UART transaction. Returns the number of steps.
int run(DriverCheck &c, FakePort &p, uint32_t dt = 1, uint32_t now = 1000, int limit = 5000)
{
    int n = 0;
    while (c.running() && n < limit)
    {
        const int before = p.uart;
        now += dt;
        c.step(p, now);
        EXPECT_LE(p.uart - before, 1) << "step " << n;
        ++n;
    }
    return n;
}

// Only this axis has a motor to test.
void only(FakePort &p, uint8_t axis)
{
    for (uint8_t a = 0; a < 5; ++a)
        p.steps[a] = a == axis ? 100 : 0;
}

}  // namespace

TEST(DriverCheckTest, ChecksRaDecAzAltInOrderAndNeverTouchesFocus)
{
    DriverCheck c;
    FakePort p;
    c.start();
    for (uint8_t a : {0, 1, 2, 4})
        EXPECT_EQ(H::Unknown, c.result(a));
    EXPECT_TRUE(c.running());
    run(c, p);
    EXPECT_FALSE(c.running());
    for (uint8_t a : {0, 1, 2, 4})
        EXPECT_EQ(H::Ok, c.result(a)) << int(a);
    EXPECT_EQ(H::NotFitted, c.result(3));
    EXPECT_FALSE(p.touched(3));
    std::string order;  // axis of every gstat read, which opens each axis
    for (const std::string &s : p.log)
        if (s[0] == 'G')
            order += s[1];
    EXPECT_EQ("0124", order);
}

TEST(DriverCheckTest, OneAxisSequenceIsOutAndBackThenRestore)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.legPolls = 2;
    c.start();
    run(c, p);
    const std::vector<std::string> want = {"G0", "I0", "C0t", "I0", "M0+100", "D0", "D0", "M0-100", "D0", "D0", "C0f"};
    EXPECT_EQ(want, p.log);
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, AxisIsTestingWhileItRuns)
{
    DriverCheck c;
    FakePort p;
    only(p, 1);
    c.start();
    c.step(p, 1001);  // RA is not fitted, so DEC starts in the same step
    EXPECT_TRUE(c.running());
    EXPECT_EQ(1, c.axis());
    EXPECT_EQ(H::Testing, c.result(1));
    EXPECT_EQ(H::NotFitted, c.result(0));
    run(c, p);
    EXPECT_EQ(H::Ok, c.result(1));
}

TEST(DriverCheckTest, NotFittedAxisIsSkippedWithoutAnyCall)
{
    DriverCheck c;
    FakePort p;
    only(p, 2);
    c.start();
    run(c, p);
    EXPECT_EQ(H::NotFitted, c.result(0));
    EXPECT_EQ(H::NotFitted, c.result(1));
    EXPECT_EQ(H::Ok, c.result(2));
    EXPECT_EQ(H::NotFitted, c.result(4));
    EXPECT_FALSE(p.touched(0) || p.touched(1) || p.touched(4));
}

TEST(DriverCheckTest, IfcntMismatchIsNoUartAndRestoresTheChopper)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.ifcntPerWrite = 0;  // the spreadCycle write never landed
    c.start();
    run(c, p);
    EXPECT_EQ(H::NoUart, c.result(0));
    EXPECT_EQ(0, p.count("M0+100"));  // no move
    EXPECT_EQ("C0f", p.log.back());
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, IfcntMoreThanOneIsNoUart)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.ifcntPerWrite = 2;
    c.start();
    run(c, p);
    EXPECT_EQ(H::NoUart, c.result(0));
    EXPECT_EQ(0, p.count("M0+100"));
}

TEST(DriverCheckTest, IfcntWrapsAt255)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.ifcnt[0] = 255;
    c.start();
    run(c, p);
    EXPECT_EQ(H::Ok, c.result(0));
}

TEST(DriverCheckTest, GstatReadFailureIsNoUartWithoutMoveOrChopperChange)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.gstatOk[0] = false;
    c.start();
    run(c, p);
    EXPECT_EQ(H::NoUart, c.result(0));
    const std::vector<std::string> want = {"G0"};  // TMCStepper already retried: no second read
    EXPECT_EQ(want, p.log);
}

TEST(DriverCheckTest, RefusedMoveLeavesUnknownRestoresAndGoesOn)
{
    DriverCheck c;
    FakePort p;
    p.steps[2] = p.steps[4] = 0;
    p.refuse = true;
    c.start();
    run(c, p);
    EXPECT_EQ(H::Unknown, c.result(0));
    EXPECT_EQ(H::Unknown, c.result(1));  // the next axis was still tried
    EXPECT_EQ(1, p.count("M0+100"));
    EXPECT_EQ(1, p.count("M1+100"));
    EXPECT_EQ(0, p.count("M0-100"));  // no way back from a move that never started
    EXPECT_FALSE(p.chopperTest[0] || p.chopperTest[1]);
}

// IFCNT 174 always fails its CRC check: with GSTAT fine, an unreadable IFCNT skips the write proof, it does not mean NoUart.
TEST(DriverCheckTest, UnreadableIfcntBeforeTheChopperSkipsTheProofAndStillTests)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.ifcntFails = 1;
    c.start();
    run(c, p);
    EXPECT_EQ(H::Ok, c.result(0));
    EXPECT_EQ(1, p.count("I0"));  // no n1 read without an n0
    EXPECT_EQ(1, p.count("C0t"));
    EXPECT_EQ(1, p.count("M0+100"));
    EXPECT_EQ(1, p.count("M0-100"));
    EXPECT_EQ("C0f", p.log.back());
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, UnreadableIfcntAfterTheChopperSkipsTheProofAndStillTests)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.ifcntSkip = 1;
    p.ifcntFails = 1;
    c.start();
    run(c, p);
    EXPECT_EQ(H::Ok, c.result(0));
    EXPECT_EQ(1, p.count("M0+100"));
    EXPECT_EQ(1, p.count("M0-100"));
    EXPECT_EQ("C0f", p.log.back());
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, RefusedBackMoveLeavesUnknownAndRestoresTheChopper)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.refuseBack = true;
    c.start();
    run(c, p);
    EXPECT_EQ(H::Unknown, c.result(0));
    EXPECT_EQ(1, p.count("M0+100"));
    EXPECT_EQ(1, p.count("M0-100"));
    EXPECT_EQ("C0f", p.log.back());
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, AxisThatNeverReportsMovingIsNoSampleEndToEnd)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.legPolls = 0;
    c.start();
    run(c, p);
    EXPECT_EQ(H::NoSample, c.result(0));
    EXPECT_EQ(0, p.count("D0"));
    EXPECT_EQ(1, p.count("M0+100"));
    EXPECT_EQ(1, p.count("M0-100"));
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, OneFailedDrvStatusSampleIsNoUartAtTheEnd)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.drvFailMask = 1u << 1;  // TMCStepper already retried it
    c.start();
    run(c, p);
    EXPECT_EQ(H::NoUart, c.result(0));
    EXPECT_EQ(1, p.count("M0-100"));  // the move was still finished
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, ALegThatNeverStopsEndsAfterFifteenSeconds)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.legPolls = 1000000;
    c.start();
    const int n = run(c, p, 1000);  // a step every second
    EXPECT_FALSE(c.running());
    EXPECT_EQ(1, p.count("M0+100"));
    EXPECT_EQ(1, p.count("M0-100"));
    EXPECT_NEAR(15, p.count("D0") / 2, 1);  // about 15 samples per leg
    EXPECT_LT(n, 50);
    EXPECT_EQ(H::Ok, c.result(0));
    EXPECT_FALSE(p.chopperTest[0]);
}

TEST(DriverCheckTest, TheLegTimeoutHoldsAcrossTheMillisWrap)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.legPolls = 1000000;
    c.start();
    const int n = run(c, p, 1000, 0xFFFFFF00u);  // the clock passes 2^32 within the first step
    EXPECT_FALSE(c.running());
    EXPECT_NEAR(15, p.count("D0") / 2, 1);
    EXPECT_LT(n, 50);
    EXPECT_EQ(H::Ok, c.result(0));
}

TEST(DriverCheckTest, CountsAndGstatAreKeptPerAxis)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.gstat[0] = 2;  // drv_err alone still moves, so a latched short is named
    p.drv[0] = kS2gb | (1u << 16);
    c.start();
    run(c, p);
    EXPECT_EQ(H::ShortB, c.result(0));
    EXPECT_EQ(1, p.count("M0+100"));
    EXPECT_GE(c.validSamples(0), 2);
    EXPECT_EQ(0, c.flaggedA(0));
    EXPECT_EQ(0, c.flaggedB(0));
    EXPECT_EQ(2, c.rawGstat(0));
}

TEST(DriverCheckTest, FlaggedCountsPerCoilAreKeptAndClearedByTheNextStart)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.drv[0] = kOla;  // coil A flagged in every sample, coil B in none
    c.start();
    run(c, p);
    EXPECT_EQ(H::OpenA, c.result(0));
    EXPECT_GE(c.validSamples(0), 2);
    EXPECT_EQ(c.validSamples(0), c.flaggedA(0));
    EXPECT_EQ(0, c.flaggedB(0));
    c.start();
    EXPECT_EQ(0, c.validSamples(0));
    EXPECT_EQ(0, c.flaggedA(0));
}

TEST(DriverCheckTest, ResetIsReportedNotCleared)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.gstat[0] = 1;
    c.start();
    run(c, p);
    EXPECT_EQ(H::Reset, c.result(0));
    EXPECT_EQ(1, p.gstat[0]);  // the port has no GSTAT write at all
    const std::vector<std::string> want = {"G0"};  // config lost: no chopper write, no move
    EXPECT_EQ(want, p.log);
}

TEST(DriverCheckTest, ResetWithDrvErrIsDrvErrWithoutMoving)
{
    DriverCheck c;
    FakePort p;
    only(p, 0);
    p.gstat[0] = 3;
    c.start();
    run(c, p);
    EXPECT_EQ(H::DrvErr, c.result(0));
    const std::vector<std::string> want = {"G0"};
    EXPECT_EQ(want, p.log);
}

TEST(DriverCheckTest, CancelRestoresTheChopperAndForgetsTheAxisUnderTest)
{
    DriverCheck c;
    FakePort p;
    c.start();
    uint32_t now = 1000;
    while (!(c.running() && c.axis() == 1 && p.count("D1") >= 1))  // DEC is mid-move, RA is done
        c.step(p, ++now);
    ASSERT_TRUE(p.chopperTest[1]);
    const size_t calls = p.log.size();
    c.cancel(p);
    EXPECT_FALSE(p.chopperTest[1]);
    EXPECT_EQ("C1f", p.log.back());
    EXPECT_EQ(calls + 1, p.log.size());
    EXPECT_FALSE(c.running());
    EXPECT_EQ(H::Unknown, c.result(1));
    EXPECT_EQ(H::Ok, c.result(0));  // finished axes keep their result
    c.step(p, ++now);  // nothing more happens
    EXPECT_EQ(calls + 1, p.log.size());
}

TEST(DriverCheckTest, CancelBeforeTheChopperChangedMakesNoCall)
{
    DriverCheck c;
    FakePort p;
    c.start();
    c.step(p, 1001);  // gstat read of RA
    c.cancel(p);
    EXPECT_EQ(1u, p.log.size());
    EXPECT_FALSE(c.running());
    EXPECT_EQ(H::Unknown, c.result(0));
}

TEST(DriverCheckTest, StepWhileIdleDoesNothingAndStartForgetsOldResults)
{
    DriverCheck c;
    FakePort p;
    c.step(p, 5);
    EXPECT_TRUE(p.log.empty());
    only(p, 0);
    c.start();
    run(c, p);
    EXPECT_EQ(H::Ok, c.result(0));
    c.start();
    EXPECT_EQ(H::Unknown, c.result(0));
    EXPECT_EQ(H::NotFitted, c.result(3));
}

// ---------------- :XCD reply (docs/lx200-extensions.md) ----------------

TEST(DriverResultTest, PercentIsNeverZeroForAFlaggedSampleAndNeverHundredUnlessAll)
{
    EXPECT_EQ(0u, core::flaggedPercent(0, 0));
    EXPECT_EQ(0u, core::flaggedPercent(0, 400));
    EXPECT_EQ(1u, core::flaggedPercent(1, 400));  // 0.25 % shows as 1, as the LCD footer
    EXPECT_EQ(35u, core::flaggedPercent(140, 400));
    EXPECT_EQ(99u, core::flaggedPercent(399, 400));
    EXPECT_EQ(100u, core::flaggedPercent(400, 400));
}

TEST(DriverResultTest, ReplyBodyIsHealthAPercentBPercentSamplesGstat)
{
    char b[32];
    DriverCheck c;
    EXPECT_EQ(9u, core::formatDriverResult(b, sizeof b, c, 0));
    EXPECT_STREQ("0,0,0,0,0", b);  // nothing checked yet: Unknown, no samples
    EXPECT_EQ(0u, core::formatDriverResult(b, sizeof b, c, 5));  // past the last axis id: nothing
    EXPECT_EQ(0u, core::formatDriverResult(b, sizeof b, c, 255));

    FakePort p;
    p.drv[0] = kOla;  // coil A open on every valid sample
    p.drv[1] = kOla;
    p.gstat[1] = 0x01;  // the driver reset: the axis ends before any move (n 0), GSTAT is the raw number
    c.start();
    run(c, p);
    const std::string n0 = std::to_string(c.validSamples(0));
    ASSERT_NE("0", n0);
    core::formatDriverResult(b, sizeof b, c, 0);
    EXPECT_EQ("7,100,0," + n0 + ",0", b);  // DriverHealth::OpenA
    core::formatDriverResult(b, sizeof b, c, 1);
    EXPECT_STREQ("10,0,0,0,1", b);  // DriverHealth::Reset
    core::formatDriverResult(b, sizeof b, c, 2);
    EXPECT_EQ("4,0,0," + std::to_string(c.validSamples(2)) + ",0", b);  // Ok
    core::formatDriverResult(b, sizeof b, c, 3);
    EXPECT_STREQ("1,0,0,0,0", b);  // Focus is never checked: NotFitted
}

TEST(DriverResultTest, ReplyThatDoesNotFitIsNothing)
{
    char b[8];
    DriverCheck c;
    EXPECT_EQ(0u, core::formatDriverResult(b, sizeof b, c, 0));  // "0,0,0,0,0" needs 10 bytes
}
