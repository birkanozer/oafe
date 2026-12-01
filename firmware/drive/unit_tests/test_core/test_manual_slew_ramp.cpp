#include <gtest/gtest.h>
#include "core/ManualSlewRamp.hpp"

using core::ManualSlewRamp;

namespace {

// Runs the ramp as the step ISR does (every `stepUs`), returns the time it took to end in microseconds.
uint32_t runToStop(ManualSlewRamp &r, float &speed, float accel, uint32_t startUs, uint32_t stepUs)
{
    uint32_t t = startUs;
    for (int i = 0; i < 1000000 && r.active(); ++i)
    {
        speed = r.advance(speed, accel, t);
        t += stepUs;
    }
    return t - startUs;
}

}  // namespace

TEST(ManualSlewRampTest, IdleRampLeavesTheSpeedAlone)
{
    ManualSlewRamp r;
    EXPECT_FALSE(r.active());
    EXPECT_EQ(r.advance(500.0f, 100.0f, 5), 500.0f);
}

TEST(ManualSlewRampTest, DeceleratesAtTheAxisAcceleration)
{
    ManualSlewRamp r;
    float v = 1000.0f;
    r.request();
    EXPECT_EQ(r.advance(v, 500.0f, 0), 1000.0f);  // the first pass only starts the clock
    v = r.advance(v, 500.0f, 1000000);              // one second later: 500 steps/s lost
    EXPECT_NEAR(v, 500.0f, 0.01f);
    EXPECT_TRUE(r.active());
    v = r.advance(v, 500.0f, 1500000);
    EXPECT_NEAR(v, 250.0f, 0.01f);
}

TEST(ManualSlewRampTest, EndsAtZeroInSpeedOverAccelerationAndNeverReverses)
{
    for (float start : {1000.0f, -1000.0f, 37.5f, -2.0f})
    {
        ManualSlewRamp r;
        float v = start;
        r.request();
        const uint32_t us = runToStop(r, v, 250.0f, 100, 1000);
        EXPECT_FALSE(r.active());
        EXPECT_EQ(v, 0.0f);
        const float expect = (start < 0 ? -start : start) / 250.0f * 1e6f;
        EXPECT_NEAR(static_cast<float>(us), expect, 8000.0f);
    }
}

TEST(ManualSlewRampTest, SpeedFallsMonotonicallyAndKeepsItsSign)
{
    ManualSlewRamp r;
    float v = -800.0f;
    r.request();
    uint32_t t = 0;
    float last = -v;
    while (r.active())
    {
        v = r.advance(v, 400.0f, t);
        t += 1000;
        EXPECT_LE(v, 0.0f);
        EXPECT_LE(-v, last);
        last = -v;
    }
    EXPECT_EQ(v, 0.0f);
}

TEST(ManualSlewRampTest, NoAccelerationOrNoSpeedStopsAtOnce)
{
    ManualSlewRamp a;
    a.request();
    EXPECT_EQ(a.advance(900.0f, 0.0f, 10), 0.0f);
    EXPECT_FALSE(a.active());
    ManualSlewRamp b;
    b.request();
    EXPECT_EQ(b.advance(0.0f, 100.0f, 10), 0.0f);
    EXPECT_FALSE(b.active());
}

TEST(ManualSlewRampTest, CancelEndsTheRampWithoutTouchingTheSpeed)
{
    ManualSlewRamp r;
    r.request();
    r.advance(300.0f, 100.0f, 0);
    r.cancel();
    EXPECT_FALSE(r.active());
    EXPECT_EQ(r.advance(300.0f, 100.0f, 1000000), 300.0f);
}

TEST(ManualSlewRampTest, ARepeatedRequestRestartsTheClock)
{
    ManualSlewRamp r;
    r.request();
    r.advance(600.0f, 100.0f, 0);
    r.request();  // a second STOP: the interval since the first pass must not count twice
    EXPECT_EQ(r.advance(600.0f, 100.0f, 2000000), 600.0f);
    EXPECT_NEAR(r.advance(600.0f, 100.0f, 3000000), 500.0f, 0.01f);
}

TEST(ManualSlewRampTest, SurvivesTheMicrosecondClockWrapping)
{
    ManualSlewRamp r;
    float v = 1000.0f;
    r.request();
    uint32_t t = 0xFFFFFF00u;
    r.advance(v, 1000.0f, t);
    t += 500000u;  // wraps past 0
    v = r.advance(v, 1000.0f, t);
    EXPECT_NEAR(v, 500.0f, 0.01f);
}

// ---- ManualSlewGate: manual slew against positional moves (Mount::endManualForMove, Mount::setSpeed) ----

using core::ManualSlewGate;

namespace {

// The mount's state as Mount::manualSpeedAccepted() feeds it.
struct Axes
{
    bool toTarget = false, parking = false, homing = false, levelRun = false, running = false, manualFlag = false;
    bool busy() const { return ManualSlewGate::busy(toTarget, parking, homing, levelRun, running, manualFlag); }
};

}  // namespace

TEST(ManualSlewGateTest, SpeedsNeedXsm1)
{
    ManualSlewGate g;
    Axes idle;
    EXPECT_FALSE(g.accepts(idle.busy()));
    g.arm();
    EXPECT_TRUE(g.accepts(idle.busy()));
    g.disarm();
    EXPECT_FALSE(g.accepts(idle.busy()));
}

TEST(ManualSlewGateTest, ManualThenGotoDisarmsAndRefusesLaterSpeeds)
{
    ManualSlewGate g;
    g.arm();
    Axes a;
    a.running = a.manualFlag = true;  // jogging
    EXPECT_TRUE(g.accepts(a.busy()));
    g.ra.request();  // a STOP ramp under way when the GoTo comes
    g.positionalMove();
    EXPECT_FALSE(g.armed());
    EXPECT_FALSE(g.ra.active());
    EXPECT_FALSE(g.dec.active());
    a.manualFlag = false;  // Mount drops the flag with positionalMove()
    a.toTarget   = true;
    EXPECT_FALSE(g.accepts(a.busy()));  // the GoTo runs: no :XSX/:XSY can switch the ISR back to runSpeed()
    a = Axes{};                         // arrived
    EXPECT_FALSE(g.accepts(a.busy()));  // still disarmed: a fresh :XSM1# is needed
}

TEST(ManualSlewGateTest, GotoThenManualSpeedIsRefused)
{
    ManualSlewGate g;
    Axes a;
    a.toTarget = a.running = true;
    EXPECT_FALSE(g.accepts(a.busy()));  // never armed
    g.arm();                            // armed while the move still shows (before loop() saw it end)
    EXPECT_FALSE(g.accepts(a.busy()));
    a.toTarget = false;  // a directional :Mx slew: RA/DEC running with the manual flag down
    EXPECT_TRUE(a.busy());
    EXPECT_FALSE(g.accepts(a.busy()));
    a = Axes{};
    EXPECT_TRUE(g.accepts(a.busy()));
}

TEST(ManualSlewGateTest, ManualThenParkDisarms)
{
    ManualSlewGate g;
    g.arm();
    Axes a;
    a.parking = true;  // :hP# while armed: park() ramps the run down, then startSlewingToHome() calls positionalMove()
    EXPECT_FALSE(g.accepts(a.busy()));
    g.ra.request();
    g.dec.request();
    g.positionalMove();
    EXPECT_FALSE(g.armed());
    EXPECT_FALSE(g.ra.active());
    EXPECT_FALSE(g.dec.active());
    a.toTarget = a.running = true;
    EXPECT_FALSE(g.accepts(a.busy()));
}

TEST(ManualSlewGateTest, ManualThenLevelRunIsRefused)
{
    ManualSlewGate g;
    g.arm();
    Axes a;
    a.levelRun = true;  // between the run's moves nothing runs, yet the run owns RA and ALT
    EXPECT_FALSE(g.accepts(a.busy()));
    g.positionalMove();  // the run's MoveSteps
    EXPECT_FALSE(g.armed());
    a.levelRun = false;
    EXPECT_FALSE(g.accepts(a.busy()));
}

TEST(ManualSlewGateTest, HomingRefuses)
{
    ManualSlewGate g;
    g.arm();
    Axes a;
    a.homing = true;
    EXPECT_FALSE(g.accepts(a.busy()));
}

TEST(ManualSlewGateTest, LeaveOnlyWhileArmedOrManual)
{
    ManualSlewGate g;
    EXPECT_FALSE(g.leaveNeeded(false));  // never armed: :XSM0# must not stop a GoTo
    EXPECT_TRUE(g.leaveNeeded(true));
    g.arm();
    EXPECT_TRUE(g.leaveNeeded(false));  // :XSM1# alone (tracking off): :XSM0# brings tracking back
    g.positionalMove();
    EXPECT_FALSE(g.leaveNeeded(false));  // a GoTo/home/jog/level run disarmed it
    g.arm();
    g.disarm();
    EXPECT_FALSE(g.leaveNeeded(false));
}
