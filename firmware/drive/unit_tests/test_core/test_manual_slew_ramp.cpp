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
    bool toTarget = false, parking = false, homing = false, running = false, manualFlag = false;
    bool busy() const { return ManualSlewGate::busy(toTarget, parking, homing, running, manualFlag); }
};

}  // namespace

TEST(ManualSlewGateTest, SpeedsNeedXsm1)
{
    ManualSlewGate g;
    Axes idle;
    EXPECT_FALSE(g.accepts(idle.busy()));
    g.arm(false);
    EXPECT_TRUE(g.accepts(idle.busy()));
    g.disarm();
    EXPECT_FALSE(g.accepts(idle.busy()));
}

TEST(ManualSlewGateTest, ManualThenGotoDisarmsAndRefusesLaterSpeeds)
{
    ManualSlewGate g;
    g.arm(false);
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
    g.arm(false);  // armed while the move still shows (before loop() saw it end)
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
    g.arm(false);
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

TEST(ManualSlewGateTest, HomingRefuses)
{
    ManualSlewGate g;
    g.arm(false);
    Axes a;
    a.homing = true;
    EXPECT_FALSE(g.accepts(a.busy()));
}

TEST(ManualSlewGateTest, LeaveOnlyWhileArmedOrManual)
{
    ManualSlewGate g;
    EXPECT_FALSE(g.leaveNeeded(false));  // never armed: :XSM0# must not stop a GoTo
    EXPECT_TRUE(g.leaveNeeded(true));
    g.arm(false);
    EXPECT_TRUE(g.leaveNeeded(false));  // :XSM1# alone (tracking off): :XSM0# brings tracking back
    g.positionalMove();
    EXPECT_FALSE(g.leaveNeeded(false));  // a GoTo/home/jog/level run disarmed it
    g.arm(false);
    g.disarm();
    EXPECT_FALSE(g.leaveNeeded(false));
}

// ---- Tracking after a manual slew or a positional move (F1: a move from idle ends idle, one from tracking resumes) ----

TEST(ManualSlewGateTest, ManualSlewFromIdleNeverResumesTracking)
{
    ManualSlewGate g;
    g.arm(false);  // :XSM1# with tracking off
    EXPECT_FALSE(g.resumeTracking());  // no tracking was stopped: the arrival and :XSM0# stay idle
    g.arm(false);  // a second :XSM1#
    EXPECT_FALSE(g.resumeTracking());
}

TEST(ManualSlewGateTest, ManualSlewFromTrackingResumesAtTheEnd)
{
    ManualSlewGate g;
    g.arm(true);  // :XSM1# while tracking: it stops tracking
    EXPECT_TRUE(g.resumeTracking());
    g.arm(false);  // a second :XSM1# (tracking is off now) must not forget it
    EXPECT_TRUE(g.resumeTracking());
    g.resumed();  // :XSM0# or the arrival brought tracking back
    EXPECT_FALSE(g.resumeTracking());
}

TEST(ManualSlewGateTest, SpeedThatStopsTrackingStartedAfterArmingResumesToo)
{
    ManualSlewGate g;
    g.arm(false);  // armed from idle, then tracking was started and a speed stopped it
    g.trackingStopped();
    EXPECT_TRUE(g.resumeTracking());
}

TEST(ManualSlewGateTest, ARearmAfterTheEndStartsFresh)
{
    ManualSlewGate g;
    g.arm(true);
    g.disarm();
    g.resumed();
    g.arm(false);  // the next session starts from idle
    EXPECT_FALSE(g.resumeTracking());
}

TEST(ManualSlewGateTest, MoveFromIdleEndsIdleAndFromTrackingResumes)
{
    ManualSlewGate g;
    EXPECT_FALSE(g.resumesAfterMove(false, false));  // step move or jog from idle: idle at its end
    EXPECT_TRUE(g.resumesAfterMove(true, false));    // tracking on: resumes
    EXPECT_TRUE(g.resumesAfterMove(false, true));    // tracking stopped by a move still running (a second jog axis)
}

TEST(ManualSlewGateTest, MoveThatDisarmsAManualSlewFromTrackingResumes)
{
    ManualSlewGate g;
    g.arm(true);  // tracking stopped by :XSM1#
    g.positionalMove();  // :MXd or a jog: disarms
    EXPECT_FALSE(g.armed());
    EXPECT_TRUE(g.resumesAfterMove(false, false));  // tracking was on before the manual slew
    g.resumed();  // its arrival
    EXPECT_FALSE(g.resumesAfterMove(false, false));  // later move from idle: idle
}

// Mount::stopAll (LCD STOP), stopTracking (:MT0#, LCD Stop tracking), startPark and the GoTo starts call resumed(): the
// record of a manual slew armed from tracking must not outlive them, or a later move from idle would end tracking.
TEST(ManualSlewGateTest, StopTrackingOrParkForgetsTheManualRecord)
{
    ManualSlewGate g;
    g.arm(true);  // :XSM1# while tracking, then the LCD STOP / Stop tracking / Park
    g.resumed();
    g.positionalMove();  // a later step move or jog from idle
    EXPECT_FALSE(g.resumeTracking());
    EXPECT_FALSE(g.resumesAfterMove(false, false));
}

TEST(ManualSlewGateTest, StopDuringARunThenANewSpeedStaysIdle)
{
    ManualSlewGate g;
    g.arm(true);
    g.trackingStopped();
    g.resumed();                       // LCD STOP in the ramp window
    EXPECT_FALSE(g.resumeTracking());  // a new :XSX (beginManualRun) and :XSM0# find nothing to resume
}

TEST(ManualSlewGateTest, MoveThatDisarmsAManualSlewFromIdleStaysIdle)
{
    ManualSlewGate g;
    g.arm(false);
    g.positionalMove();
    EXPECT_FALSE(g.resumesAfterMove(false, false));
}
