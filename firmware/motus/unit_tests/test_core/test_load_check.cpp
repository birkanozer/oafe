// m20: the load check's sequencer, means, verdicts and reply bodies (core/LoadCheck, docs/lx200-extensions.md :XK).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "core/LoadCheck.hpp"

using core::LoadBalance;
using core::LoadBase;
using core::LoadCheck;
using core::LoadPort;
using core::LoadReport;
using core::LoadRun;
using core::LoadStart;
using core::LoadState;
using core::LoadVerdict;

namespace {

// Moves 60 full steps/s of the clock the test drives; every call that costs a UART transaction counts.
struct FakePort : LoadPort
{
    std::vector<std::string> log;
    int uart = 0;
    uint8_t ifcnt = 0;  // 174 is the count TMCStepper cannot read
    int loseWrites = 0;  // the next n restore writes are lost
    int failed = -1;
    bool uartDead = false;
    uint32_t now = 0;
    bool stealth[2] = {}, threshold[2] = {};  // the test setup is on
    bool running[2] = {};
    uint32_t from[2] = {};
    int dir[2] = {};
    int32_t pos[2] = {};  // full steps from the start
    uint8_t gstat = 0;
    bool gstatOk = true, sgOk = true, stuck = false;
    uint32_t drv = 1u << 30;  // stealth
    int refuseLeg = -1, legs = 0;  // the n-th startLeg is refused
    uint32_t stopTakes = 0;  // ms an axis still runs after stopLeg
    uint32_t stopAt[2] = {};
    std::function<int(uint8_t, int, int32_t)> sg = [](uint8_t, int, int32_t) { return 120; };

    void note(const char *op, uint8_t a) { log.push_back(op + std::to_string(a)); }
    int32_t done(uint8_t a) const { return static_cast<int32_t>((now - from[a]) * core::kLoadFullStepsPerSec / 1000); }
    bool readGstat(uint8_t a, uint8_t &v) override
    {
        note("G", a), ++uart, v = gstat;
        return gstatOk && !uartDead;
    }
    bool readIfcnt(uint8_t, uint8_t &v) override
    {
        ++uart, v = ifcnt;
        return ifcnt != 174 && !uartDead;
    }
    bool write(bool test)
    {
        ++uart;
        if (uartDead || (!test && loseWrites > 0 && loseWrites--))
            return false;
        ++ifcnt;
        return true;
    }
    void restoreFailed(uint8_t a) override { failed = a; }
    bool readDrvStatus(uint8_t, uint32_t &v) override
    {
        ++uart, v = drv;
        return true;
    }
    bool readLoad(uint8_t a, uint16_t &v) override
    {
        ++uart, v = static_cast<uint16_t>(sg(a, dir[a], done(a)));
        return sgOk;
    }
    void setLoadChopper(uint8_t a, bool test) override
    {
        note(test ? "C+" : "C-", a);
        if (write(test))
            stealth[a] = test;
    }
    void setLoadThreshold(uint8_t a, bool test) override
    {
        note(test ? "T+" : "T-", a);
        if (write(test))
            threshold[a] = test;
    }
    bool startLeg(uint8_t a, int d) override
    {
        note(d > 0 ? "M+" : "M-", a), ++uart;  // moveStepperBy writes the microsteps
        if (legs++ == refuseLeg)
            return false;
        running[a] = true, from[a] = now, dir[a] = d, stopAt[a] = 0;
        return true;
    }
    void stopLeg(uint8_t a) override
    {
        note("S", a);
        stopAt[a] = now + stopTakes;
        running[a] = running[a] && stopTakes > 0;
    }
    bool moving(uint8_t a) override
    {
        if (running[a] && ((stopAt[a] && now >= stopAt[a]) || (!stopAt[a] && !stuck && done(a) >= core::kLoadLegSteps)))
            running[a] = false;
        return running[a];
    }
    int32_t legSteps(uint8_t a) override { return done(a); }
    bool clean() const { return !stealth[0] && !stealth[1] && !threshold[0] && !threshold[1]; }
};

LoadStart home()
{
    LoadStart s = core::loadStart(true, 0.2f, -0.1f, 41, true);
    s.fpd[0] = 1102, s.fpd[1] = 1250;
    s.supply = 15;
    return s;
}

// Steps every 12 ms (a read and the rest of loop()) until the run ends or `until` says so.
void run(LoadCheck &c, FakePort &p, const std::function<bool()> &until = nullptr)
{
    for (int i = 0; c.running() && i < 20000 && !(until && until()); ++i)
    {
        p.now += 12;
        const int before = p.uart;
        c.step(p, p.now);
        ASSERT_LE(p.uart - before, 1) << p.log.back();
    }
}

std::string runText(const LoadCheck &c, const LoadBase &b = LoadBase())
{
    char s[127];
    EXPECT_GT(core::formatLoadRun(s, sizeof s, c.run(), core::loadReport(c.run(), b)), 0u);
    EXPECT_EQ(14, std::count(s, s + strlen(s), ',')) << s;  // 15 fields, always
    return s;
}

LoadRun measured(int raF, int raR, int decF = 700, int decR = 700)
{
    LoadRun r;
    r.state = LoadState::Done;
    r.legs = 0xF;
    r.mean[0] = static_cast<uint16_t>(raF), r.mean[1] = static_cast<uint16_t>(raR);
    r.mean[2] = static_cast<uint16_t>(decF), r.mean[3] = static_cast<uint16_t>(decR);
    r.at = home();
    return r;
}

LoadBase base()
{
    LoadBase b;
    b.sg[0] = b.sg[1] = 100, b.sg[2] = b.sg[3] = 70;
    b.supply = 15;
    return b;
}

}  // namespace

TEST(LoadCheckTest, RaThenDecOutAndBackEachRestored)
{
    LoadCheck c;
    FakePort p;
    ASSERT_TRUE(c.start(3, home()));
    EXPECT_FALSE(c.start(3, home()));  // running
    run(c, p);
    EXPECT_EQ((std::vector<std::string>{"G0", "C+0", "T+0", "M+0", "M-0", "T-0", "C-0", "G0", "G1", "C+1", "T+1", "M+1", "M-1", "T-1",
                                        "C-1", "G1"}),
              p.log);
    EXPECT_EQ(LoadState::Done, c.run().state);
    EXPECT_EQ(0, c.run().why);
    EXPECT_EQ(1, c.run().seq);
    EXPECT_EQ(0xF, c.run().legs);
    EXPECT_NEAR(19000, p.now, 1500);
}

TEST(LoadCheckTest, TheMaskPicksTheAxis)
{
    for (uint8_t mask : {1, 2})
    {
        LoadCheck c;
        FakePort p;
        ASSERT_TRUE(c.start(mask, home()));
        EXPECT_EQ(mask, static_cast<uint8_t>(c.run().state));  // 1 RA, 2 DEC
        run(c, p);
        EXPECT_EQ(mask == 1 ? "G0" : "G1", p.log.front());
        EXPECT_EQ(8u, p.log.size());
        EXPECT_EQ(mask == 1 ? 0x3 : 0xC, c.run().legs);
    }
    LoadCheck c;
    EXPECT_FALSE(c.start(0, home()));
    EXPECT_FALSE(c.start(4, home()));
    EXPECT_FALSE(c.running());
}

// The mean takes full steps 24..223 only: the ramps and the slack at the ends do not count.
TEST(LoadCheckTest, TheMeanIsOverBins3To27)
{
    LoadCheck c;
    FakePort p;
    p.sg = [](uint8_t a, int dir, int32_t at) {
        if (at < 24 || at >= 224)
            return 400;
        return a ? 70 : (dir > 0 ? 120 : 130);
    };
    c.start(3, home());
    run(c, p);
    EXPECT_EQ(1200, c.run().mean[0]);
    EXPECT_EQ(1300, c.run().mean[1]);
    EXPECT_EQ(700, c.run().mean[2]);
    EXPECT_EQ(200, c.leg(0).bin[2]);
    EXPECT_EQ(60, c.leg(0).bin[3]);
    EXPECT_EQ(65, c.leg(1).bin[27]);
    EXPECT_EQ(200, c.leg(1).bin[28]);
    EXPECT_GT(c.leg(0).n, 250);
}

TEST(LoadCheckTest, SlackIsTheLightStartOfALeg)
{
    LoadCheck c;
    FakePort p;
    p.sg = [](uint8_t, int dir, int32_t at) { return at < 3 ? 60 : (dir < 0 && at < 32 ? 180 : 120); };
    c.start(1, home());
    run(c, p);
    EXPECT_EQ(0, c.leg(0).slack);
    EXPECT_EQ(32, c.leg(1).slack);
}

TEST(LoadCheckTest, EveryCancelStopsAndRestores)
{
    for (char why : {'s', 'm'})
        for (int axis : {0, 1})
        {
            LoadCheck c;
            FakePort p;
            p.stopTakes = 100;
            c.start(3, home());
            run(c, p, [&] { return p.running[axis] && p.done(static_cast<uint8_t>(axis)) > 100; });
            const uint32_t at = p.now;
            c.cancel(why, p, p.now);
            EXPECT_EQ("S" + std::to_string(axis), p.log.back());  // at once, not at the next step
            EXPECT_TRUE(c.running());  // the tracking hold lasts until the driver is restored
            c.cancel('t', p, p.now);   // the first reason stays
            run(c, p);
            EXPECT_TRUE(p.clean()) << why << axis;
            EXPECT_GE(p.now, at + (why == 's' ? 100 : 0));  // restored at standstill
            EXPECT_LE(p.now, at + 250);
            EXPECT_EQ(LoadState::Cancelled, c.run().state);
            EXPECT_EQ(why, c.run().why);
            EXPECT_EQ(1, c.run().seq);
            EXPECT_EQ(axis ? 0x3 : 0, c.run().legs);  // a finished axis keeps its result
        }
}

TEST(LoadCheckTest, ACancelBetweenPhasesNeverLeavesTheTestChopper)
{
    for (int steps = 0; steps < 6; ++steps)
    {
        LoadCheck c;
        FakePort p;
        c.start(1, home());
        for (int i = 0; i < steps; ++i)
            c.step(p, p.now += 12);
        c.cancel('s', p, p.now);
        run(c, p);
        EXPECT_TRUE(p.clean()) << steps;
        EXPECT_FALSE(c.running());
        EXPECT_EQ('s', c.run().why);
    }
    // while it restores RA after good legs: DEC does not start
    LoadCheck c;
    FakePort p;
    c.start(3, home());
    run(c, p, [&] { return !p.log.empty() && p.log.back() == "T-0"; });
    c.cancel('s', p, p.now);
    run(c, p);
    EXPECT_EQ("G0", p.log.back());
    EXPECT_EQ(LoadState::Cancelled, c.run().state);
    EXPECT_EQ(0x3, c.run().legs);
}

// A foreign move keeps the axis running: the driver is restored under it at once; after a STOP the wait has an end.
TEST(LoadCheckTest, ARestoreDoesNotWaitForSomeoneElsesMove)
{
    for (char why : {'m', 's'})
    {
        LoadCheck c;
        FakePort p;
        p.stopTakes = 60000;
        c.start(1, home());
        run(c, p, [&] { return p.running[0]; });
        const uint32_t at = p.now;
        c.cancel(why, p, p.now);
        run(c, p);
        EXPECT_TRUE(p.clean());
        EXPECT_LE(p.now, at + (why == 'm' ? 0 : LoadCheck::kRestoreWaitMs) + 90) << why;
    }
}

// The restore is proven by IFCNT: a lost write is written again, whichever of the two it was.
TEST(LoadCheckTest, ALostRestoreWriteIsWrittenAgain)
{
    for (int lost : {1, 2, 3, 7})
        for (int first = 0; first < 256; first += lost == 1 ? 1 : 51)
        {
            LoadCheck c;
            FakePort p;
            p.ifcnt = static_cast<uint8_t>(first);  // over the wrap, and over the unreadable 174
            p.loseWrites = lost;
            c.start(1, home());
            run(c, p);
            EXPECT_TRUE(p.clean()) << lost << " " << first;
            EXPECT_EQ(LoadState::Done, c.run().state) << lost << " " << first;
            EXPECT_EQ(-1, p.failed);
        }
}

TEST(LoadCheckTest, ARestoreThatCannotBeProvenIsADriverFault)
{
    for (char why : {'\0', 's'})  // also when a STOP ended the run
    {
        LoadCheck c;
        FakePort p;
        c.start(3, home());
        run(c, p, [&] { return p.dir[0] < 0 && p.running[0] && p.done(0) > 250; });
        if (why)
            c.cancel(why, p, p.now);
        p.loseWrites = 1000;
        const uint32_t at = p.now;
        run(c, p);
        EXPECT_FALSE(c.running());
        EXPECT_EQ(LoadState::Cancelled, c.run().state);
        EXPECT_EQ('f', c.run().why);
        EXPECT_EQ(0, c.run().legs);  // no result, and DEC does not start
        EXPECT_EQ(0, p.failed);
        EXPECT_LT(p.now, at + 1000);
    }
    LoadCheck c;  // the UART dies during a leg
    FakePort p;
    c.start(2, home());
    run(c, p, [&] { return p.running[1]; });
    p.uartDead = true;
    run(c, p);
    EXPECT_EQ('f', c.run().why);
    EXPECT_EQ(1, p.failed);
}

// A driver that reset or saw an undervoltage during the legs: restored, but the readings are void.
TEST(LoadCheckTest, GstatAtTheEndVoidsTheAxis)
{
    LoadCheck c;
    FakePort p;
    c.start(3, home());
    run(c, p, [&] { return p.running[1]; });
    p.gstat = 4;
    run(c, p);
    EXPECT_EQ(LoadState::Cancelled, c.run().state);
    EXPECT_EQ('f', c.run().why);
    EXPECT_EQ(0x3, c.run().legs);  // RA's stand
    EXPECT_EQ(-1, p.failed);
    EXPECT_TRUE(p.clean());

    p.gstat = 0;  // a reset: its current and microsteps are gone, no GoTo on it
    c.start(1, home());
    run(c, p, [&] { return p.running[0]; });
    p.gstat = 1;
    run(c, p);
    EXPECT_EQ('f', c.run().why);
    EXPECT_EQ(0, p.failed);
}

namespace {

struct Motor  // AccelStepper's calls
{
    float max = 0;
    long target = 0;
    bool running = false;
    float maxSpeed() { return max; }
    void setMaxSpeed(float v) { max = v; }
    long targetPosition() { return target; }
    bool isRunning() { return running; }
};

// Mount's side of the check (startLoadCheck, loadCheckLoop, setLoadChopper, startLeg, stopLeg) from its values at boot.
struct Rig : FakePort
{
    static constexpr float kFull[2] = {1200, 1300}, kTest[2] = {480, 960};
    Motor m[2];
    float xcm[2] = {};
    core::LoadMotor lm;
    LoadCheck c;
    Rig() { m[0].max = kFull[0], m[1].max = kFull[1]; }
    void setLoadChopper(uint8_t a, bool test) override
    {
        test ? lm.take(m[a]) : lm.release(m[a], xcm[a]);
        FakePort::setLoadChopper(a, test);
    }
    bool startLeg(uint8_t a, int d) override
    {
        lm.slow(m[a], kTest[a]);
        m[a].target += d * 2048;
        m[a].running = FakePort::startLeg(a, d);
        lm.aimed(m[a]);
        return m[a].running;
    }
    void stopLeg(uint8_t a) override
    {
        if (m[a].running && lm.aims(m[a]))
            FakePort::stopLeg(a);
    }
    // One run; `at` full steps into the given leg of an axis, `act` happens (between two passes, as every command).
    void go(uint8_t mask, int axis = -1, int d = 0, const std::function<void()> &act = nullptr)
    {
        ASSERT_TRUE(c.start(mask, home()));
        bool acted = false;
        for (int i = 0; c.running() && i < 20000; ++i)
        {
            now += 12;
            for (uint8_t a = 0; a < 2; ++a)
                m[a].running = moving(a);
            if (act && !acted && axis >= 0 && running[axis] && dir[axis] == d && done(static_cast<uint8_t>(axis)) > 100)
                acted = true, act();
            bool foreign = false;
            for (uint8_t a = 0; a < 2; ++a)
                foreign = foreign || (a == c.axis() ? lm.foreign(m[a]) : m[a].running);
            if (foreign)
                c.cancel('m', *this, now);
            c.step(*this, now);
        }
        ASSERT_FALSE(c.running());
        for (uint8_t a = 0; a < 2; ++a)
            running[a] = m[a].running = false;  // someone else's move has arrived
        EXPECT_TRUE(clean());
    }
    void expectDone(uint8_t measured)
    {
        EXPECT_EQ(LoadState::Done, c.run().state) << c.run().why;
        EXPECT_EQ(measured, c.run().legs);
    }
    void expectOtherMotion()
    {
        EXPECT_EQ(LoadState::Cancelled, c.run().state);
        EXPECT_EQ('m', c.run().why);
    }
};
constexpr float Rig::kFull[2], Rig::kTest[2];

}  // namespace

// C1 of the m20 review: with a "leg" assumed before the first one, no run after boot got past its first pass.
TEST(LoadCheckTest, RunAfterRunFromBoot)
{
    for (uint8_t mask : {1, 2, 3})
    {
        Rig r;
        const uint8_t all = static_cast<uint8_t>((mask & 1 ? 0x3 : 0) | (mask & 2 ? 0xC : 0));
        for (int n = 1; n <= 3; ++n)
        {
            r.go(mask);
            r.expectDone(all);
            EXPECT_EQ(n, r.c.run().seq);
            EXPECT_EQ(Rig::kFull[0], r.m[0].max);
            EXPECT_EQ(Rig::kFull[1], r.m[1].max);
        }
    }
}

TEST(LoadCheckTest, RunsAfterACancelAndAtOtherSpeeds)
{
    Rig r;
    r.go(3, 0, 1, [&] { r.c.cancel('s', r, r.now); });  // STOP in RA's out leg
    EXPECT_EQ('s', r.c.run().why);
    EXPECT_EQ(Rig::kFull[0], r.m[0].max);
    r.go(3);
    r.expectDone(0xF);

    ASSERT_TRUE(r.c.start(1, home()));  // a STOP before anything was touched
    r.c.cancel('s', r, r.now);
    ASSERT_FALSE(r.c.running());
    r.go(3);
    r.expectDone(0xF);

    r.m[0].max = 240, r.m[1].max = 260;  // a slower rate, or a move by angle, before the run: given back
    r.go(3);
    r.expectDone(0xF);
    EXPECT_EQ(240, r.m[0].max);
    EXPECT_EQ(260, r.m[1].max);

    r.m[0].max = Rig::kTest[0];  // the test speed itself
    r.go(3);
    r.expectDone(0xF);
    EXPECT_EQ(Rig::kTest[0], r.m[0].max);
}

TEST(LoadCheckTest, AnotherSpeedOrMoveEndsTheRunAndKeepsItsSpeed)
{
    for (int a : {0, 1})
        for (int d : {1, -1})
        {
            Rig r;
            Motor &m = r.m[a];
            r.go(3, a, d, [&] { r.m[0].max = 600, r.m[1].max = 650; });  // :RM#
            r.expectOtherMotion();
            EXPECT_EQ(a ? 650 : 600, m.max);
            r.go(3);
            r.expectDone(0xF);

            r.go(3, a, d, [&] { m.max = Rig::kFull[a]; });  // Go home, to the leg's own target
            r.expectOtherMotion();
            EXPECT_EQ(Rig::kFull[a], m.max);

            r.go(3, a, d, [&] { m.target += 5000; });  // a step move: it keeps the speed it finds
            r.expectOtherMotion();
            EXPECT_EQ(Rig::kFull[a], m.max);

            r.go(3, a, d, [&] { r.xcm[a] = m.max, m.max = 300, m.target += 5000; });  // :XCM
            r.expectOtherMotion();
            EXPECT_EQ(300, m.max);
            EXPECT_EQ(Rig::kFull[a], r.xcm[a]);  // its arrival gives this back
            m.max = r.xcm[a], r.xcm[a] = 0;

            r.go(3, a, d, [&] { r.running[1 - a] = r.m[1 - a].running = true, r.from[1 - a] = r.now, r.stopAt[1 - a] = 0; });
            r.expectOtherMotion();  // the other axis
            r.go(3);
            r.expectDone(0xF);
        }
    Rig r;  // :XKS between an :XCM's last step and its arrival: the arrival still restores the full speed
    r.xcm[0] = Rig::kFull[0], r.m[0].max = 300;
    r.go(1);
    r.expectDone(0x3);
    EXPECT_EQ(Rig::kFull[0], r.xcm[0]);
}

TEST(LoadCheckTest, ARefusedLegEndsTheRun)
{
    for (int leg = 0; leg < 4; ++leg)
    {
        LoadCheck c;
        FakePort p;
        p.refuseLeg = leg;
        c.start(3, home());
        run(c, p);
        EXPECT_EQ('l', c.run().why) << leg;
        EXPECT_TRUE(p.clean());
        EXPECT_EQ(leg < 2 ? 0 : 0x3, c.run().legs & (leg < 2 ? 0x2 : 0x3)) << leg;
        EXPECT_FALSE(p.running[0] || p.running[1]);
    }
}

TEST(LoadCheckTest, ALegThatNeverArrivesTimesOut)
{
    LoadCheck c;
    FakePort p;
    p.stuck = true;
    p.now = 0xFFFFF000;  // across the millis wrap
    c.start(1, home());
    run(c, p);
    EXPECT_EQ('t', c.run().why);
    EXPECT_TRUE(p.clean());
    EXPECT_NEAR(LoadCheck::kLegTimeoutMs, p.now - 0xFFFFF000, 300);
}

TEST(LoadCheckTest, DriverFaults)
{
    {
        LoadCheck c;  // a reset driver lost its setup: nothing is written, nothing moves
        FakePort p;
        p.gstat = 1;
        c.start(3, home());
        run(c, p);
        EXPECT_EQ((std::vector<std::string>{"G0", "S0"}), p.log);
        EXPECT_EQ('f', c.run().why);
    }
    {
        LoadCheck c;
        FakePort p;
        p.gstatOk = false;
        c.start(1, home());
        run(c, p);
        EXPECT_EQ('f', c.run().why);
    }
    {
        LoadCheck c;  // a short: the leg ends at once
        FakePort p;
        p.drv |= 1u << 2;
        c.start(1, home());
        run(c, p);
        EXPECT_EQ('f', c.run().why);
        EXPECT_LT(p.now, 1000u);
        EXPECT_TRUE(p.clean());
    }
    for (int k : {0, 1, 2})  // no readings, hot, not in stealthChop: both legs finish, so the axis is back, no result
    {
        LoadCheck c;
        FakePort p;
        p.sgOk = k != 0;
        p.drv = k == 1 ? (1u << 30 | 1) : (k == 2 ? 0 : p.drv);
        c.start(3, home());
        run(c, p);
        EXPECT_EQ('f', c.run().why) << k;
        EXPECT_EQ("G0", p.log.back()) << k;  // DEC does not start
        EXPECT_EQ(0, c.run().legs) << k;
        EXPECT_TRUE(p.clean());
    }
}

TEST(LoadCheckTest, ANewRunForgetsTheOldResultButCountsOn)
{
    LoadCheck c;
    FakePort p;
    c.start(3, home());
    run(c, p);
    ASSERT_TRUE(c.start(1, home()));
    EXPECT_EQ(0, c.run().legs);
    EXPECT_EQ(LoadCheck::kEmpty, c.leg(3).bin[10]);
    run(c, p);
    EXPECT_EQ(2, c.run().seq);
}

TEST(LoadCheckTest, Verdicts)
{
    auto ra = [](int f, int r, const LoadBase &b) { return core::loadReport(measured(f, r), b).verdict[0]; };
    EXPECT_EQ(LoadVerdict::Normal, ra(1000, 1000, base()));
    EXPECT_EQ(LoadVerdict::Normal, ra(800, 1200, base()));  // 20 % exactly
    EXPECT_EQ(LoadVerdict::High, ra(799, 1000, base()));
    EXPECT_EQ(LoadVerdict::High, ra(1000, 799, base()));
    EXPECT_EQ(LoadVerdict::Low, ra(1201, 1000, base()));
    EXPECT_EQ(LoadVerdict::High, ra(1300, 700, base()));  // both: more load is the one that hurts
    EXPECT_EQ(LoadVerdict::NoBaseline, ra(1000, 1000, LoadBase()));
    LoadBase half = base();
    half.sg[1] = 0;
    EXPECT_EQ(LoadVerdict::NoBaseline, ra(1000, 1000, half));
    LoadBase other = base();
    other.supply = 24;
    EXPECT_EQ(LoadVerdict::OtherSupply, ra(1000, 1000, other));
    other.supply = 0;  // typed in: judged at any voltage
    EXPECT_EQ(LoadVerdict::Normal, ra(1000, 1000, other));
    EXPECT_EQ(LoadVerdict::NearStall, ra(1000, 99, base()));
    EXPECT_EQ(LoadVerdict::NearStall, ra(99, 1000, LoadBase()));  // baseline or not

    LoadRun away = measured(1000, 1000);
    away.at = core::loadStart(true, 5.1f, 0, 41, true);
    EXPECT_EQ(LoadVerdict::ProfileOnly, core::loadReport(away, base()).verdict[0]);
    away.at = core::loadStart(false, 0, 0, 41, true);
    EXPECT_EQ(LoadVerdict::ProfileOnly, core::loadReport(away, base()).verdict[1]);

    LoadRun one = measured(1000, 1000);
    one.legs = 0x7;  // DEC's back leg is missing
    EXPECT_EQ(LoadVerdict::Normal, core::loadReport(one, base()).verdict[0]);
    EXPECT_EQ(LoadVerdict::NotMeasured, core::loadReport(one, base()).verdict[1]);

    const LoadReport r = core::loadReport(measured(750, 1100, 700, 770), base());
    EXPECT_EQ(25, r.pct[0]);
    EXPECT_EQ(-10, r.pct[1]);
    EXPECT_EQ(0, r.pct[2]);
    EXPECT_EQ(-10, r.pct[3]);
}

// Go home leaves the RA counter at minus the tracked steps in both hemispheres (Mount::startSlewingToHome).
TEST(LoadCheckTest, RaFromHomeCountsTheTrackedAngle)
{
    for (bool north : {true, false})
    {
        EXPECT_FLOAT_EQ(0, core::raFromHomeDeg(north, -45, 3)) << north;
        EXPECT_FLOAT_EQ(north ? -30 : 30, core::raFromHomeDeg(north, 0, 2));  // + is the way the + leg turns: counter down north, up south
        EXPECT_FLOAT_EQ(20, core::raFromHomeDeg(north, core::raCounterSign(north) * 20.0f, 0));
    }
}

TEST(LoadCheckTest, BalancePoseFromTheLatitude)
{
    auto pose = [](float ra, float dec, float lat, bool north = true) {
        const LoadStart s = core::loadStart(true, ra, dec, lat, north);
        return std::string(s.pose[0] ? "R" : "-") + (s.pose[1] ? "D" : "-");
    };
    EXPECT_EQ("--", pose(0, 0, 41));
    EXPECT_EQ("--", pose(59, 131, 41));
    EXPECT_EQ("--", pose(121, 131, 41));
    // RA 90 deg from home: DEC turns in the meridian, the tube from the pole (altitude = latitude) by DEC degrees
    EXPECT_EQ("R-", pose(90, 0, 41));   // at the pole, 41 deg up
    EXPECT_EQ("RD", pose(90, 41, 41));  // the northern horizon (+ east, DEC up: hour angle 12 h)
    EXPECT_EQ("RD", pose(90, 12, 41));
    EXPECT_EQ("R-", pose(90, 10, 41));
    EXPECT_EQ("R-", pose(90, -41, 41));   // the other way: over the zenith
    EXPECT_EQ("RD", pose(90, -139, 41));  // the southern horizon
    EXPECT_EQ("RD", pose(-90, -41, 41));  // RA the other way mirrors it
    EXPECT_EQ("R-", pose(-90, 41, 41));
    EXPECT_EQ("RD", pose(90, 0, 25));  // a low latitude: the pole is in reach
    EXPECT_EQ("RD", pose(90, 41, -41, false));
    EXPECT_EQ("R-", pose(90, -41, -41, false));
    EXPECT_FALSE(core::loadStart(false, 90, 41, 41, true).pose[0]);  // home not set
}

TEST(LoadCheckTest, BalanceNamesTheHeavySide)
{
    LoadRun r = measured(1000, 1000, 700, 1000);
    EXPECT_EQ(LoadBalance::NotInPose, core::loadReport(r, LoadBase()).balance[0]);
    r.at = core::loadStart(true, 90, 41, 41, true);
    LoadReport o = core::loadReport(r, LoadBase());  // needs no baseline
    EXPECT_EQ(LoadBalance::Balanced, o.balance[0]);
    EXPECT_EQ(LoadBalance::HeavyPlus, o.balance[1]);  // a lower count is more load
    EXPECT_EQ(LoadVerdict::ProfileOnly, o.verdict[1]);
    r.mean[2] = 1000, r.mean[3] = 770;
    EXPECT_EQ(LoadBalance::HeavyMinus, core::loadReport(r, LoadBase()).balance[1]);
    r.mean[3] = 780;
    EXPECT_EQ(LoadBalance::Balanced, core::loadReport(r, LoadBase()).balance[1]);
}

TEST(LoadCheckTest, ReplyBodies)
{
    LoadCheck c;
    EXPECT_EQ("0,0,,,,,,0,0,0,0,,,,", runText(c));
    char s[127];
    ASSERT_GT(core::formatLoadProfile(s, sizeof s, c, 0), 0u);
    EXPECT_EQ("0,0," + std::string(64, 'F'), s);
    EXPECT_EQ(0u, core::formatLoadProfile(s, sizeof s, c, 4));

    FakePort p;
    p.sg = [](uint8_t a, int, int32_t) { return a ? 70 : 510; };
    c.start(3, home());
    EXPECT_EQ("1,0,,,,,,0,0,0,0,2,-1,1102,1250", runText(c));
    run(c, p, [&] { return p.running[1]; });
    EXPECT_EQ("2,0,,5100,5100,,,5,0,0,0,2,-1,1102,1250", runText(c));
    c.cancel('s', p, p.now);
    EXPECT_EQ("2,0,,5100,5100,,,5,0,0,0,2,-1,1102,1250", runText(c));  // the driver is still being restored: no reason yet
    run(c, p);
    EXPECT_EQ("4,1,s,5100,5100,,,5,0,0,0,2,-1,1102,1250", runText(c));
    ASSERT_GT(core::formatLoadProfile(s, sizeof s, c, 0), 0u);
    const std::string prof = s;
    EXPECT_EQ(std::to_string(c.leg(0).n) + ",0,", prof.substr(0, prof.size() - 64));
    EXPECT_EQ("FEFEFE", prof.substr(prof.size() - 64, 6));  // SG 510: FF stays the empty bin

    // the longest :XKR body fits MeadeResponse
    LoadRun r = measured(5100, 5100, 5100, 5100);
    r.seq = 65535, r.why = 's', r.state = LoadState::Cancelled;
    r.at.pos[0] = r.at.pos[1] = -1800;
    EXPECT_GT(core::formatLoadRun(s, sizeof s, r, core::loadReport(r, base())), 0u);
    EXPECT_EQ(0u, core::formatLoadRun(s, 20, r, core::loadReport(r, base())));
}
