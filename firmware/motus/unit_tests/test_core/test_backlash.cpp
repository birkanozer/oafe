#include <gtest/gtest.h>
#include "core/Backlash.hpp"

using core::Backlash;

namespace {

// A motor, its gear with `play` steps of dead band and the mount's step counter. Each step goes to the model one by
// one, as the mount's loop sees them (it reads the step count every pass).
struct Rig
{
    Backlash b;
    int32_t play    = 0;
    int32_t gear    = 0;  // the real gear's slack: 0 against the - flank, play against the + flank
    int32_t axis    = 0;  // where the axis really is, in steps
    int32_t counter = 0;  // the mount's counted position

    explicit Rig(int32_t n, int32_t startGear)
    {
        play = n;
        gear = startGear;
        b.setSteps(n);
    }
    void step(int32_t n, bool counted = true)
    {
        const int32_t d = n > 0 ? 1 : -1;
        for (int32_t i = 0; i != n; i += d)
        {
            const int32_t g = gear + d < 0 ? 0 : (gear + d > play ? play : gear + d);
            if (g == gear)
                axis += d;
            gear = g;
            if (counted)
                counter += d;
            b.observe(d, counted);
        }
    }
    void runTo(int32_t target)
    {
        step(target - counter);
    }
    void settle()
    {
        counter -= b.settle();
    }
    // A positional move from standstill: aim, run, settle.
    void moveTo(int32_t target)
    {
        runTo(b.aim(counter, target));
        settle();
    }
};

}  // namespace

TEST(BacklashTest, OffChangesNothing)
{
    Rig r(0, 0);
    r.moveTo(500);
    r.moveTo(-200);
    EXPECT_EQ(r.counter, -200);
    EXPECT_EQ(r.axis, -200);
    EXPECT_EQ(r.b.aim(-200, 300), 300);
    EXPECT_EQ(r.b.need(1), 0);
    EXPECT_EQ(r.b.need(-1), 0);
}

TEST(BacklashTest, FirstMotionAfterBootTakesNoSlack)
{
    Rig r(100, 100);  // the gear happens to sit against the + flank
    EXPECT_FALSE(r.b.known());
    EXPECT_EQ(r.b.aim(0, 500), 500);  // side unknown: nothing added
    r.runTo(500);
    r.settle();
    EXPECT_TRUE(r.b.known());
    EXPECT_EQ(r.counter, 500);
    EXPECT_EQ(r.axis, 500);
    EXPECT_EQ(r.b.need(1), 0);
    EXPECT_EQ(r.b.need(-1), 100);
}

TEST(BacklashTest, ReversalTakesUpTheSlackUncounted)
{
    Rig r(100, 100);
    r.moveTo(500);
    EXPECT_EQ(r.b.aim(500, 200), 100);  // 100 extra steps of take-up
    r.runTo(100);
    EXPECT_EQ(r.b.debt(), -100);
    r.settle();
    EXPECT_EQ(r.counter, 200);
    EXPECT_EQ(r.axis, 200);
    r.moveTo(900);  // and back
    EXPECT_EQ(r.counter, 900);
    EXPECT_EQ(r.axis, 900);
}

TEST(BacklashTest, StopDuringTakeUpLeavesThePositionAndKeepsTheSlackTaken)
{
    Rig r(100, 100);
    r.moveTo(500);
    r.b.aim(500, 200);
    r.step(-40);  // STOP: the motor came to rest 40 steps into the take-up
    r.settle();
    EXPECT_EQ(r.counter, 500);
    EXPECT_EQ(r.axis, 500);
    EXPECT_EQ(r.b.need(-1), 60);
    EXPECT_EQ(r.b.need(1), 40);
    r.moveTo(800);
    EXPECT_EQ(r.counter, 800);
    EXPECT_EQ(r.axis, 800);
}

TEST(BacklashTest, MoveShorterThanTheBacklash)
{
    Rig r(100, 100);
    r.moveTo(500);
    r.moveTo(470);
    EXPECT_EQ(r.counter, 470);
    EXPECT_EQ(r.axis, 470);
    r.moveTo(480);
    EXPECT_EQ(r.counter, 480);
    EXPECT_EQ(r.axis, 480);
}

TEST(BacklashTest, JogEndsTrueOnceSettled)
{
    Rig r(100, 0);
    r.moveTo(-300);
    r.step(250);  // a continuous jog the other way, stopped by hand
    EXPECT_EQ(r.counter, -50);
    r.settle();
    EXPECT_EQ(r.counter, -150);
    EXPECT_EQ(r.axis, -150);
}

TEST(BacklashTest, RetargetThatReversesWhileRunning)
{
    Rig r(100, 100);
    r.moveTo(500);
    r.runTo(r.b.aim(500, 1000) - 200);  // under way to 1000, now at 800
    EXPECT_EQ(r.counter, 800);
    const int32_t t = r.b.aim(800, 600);  // a new target behind it
    EXPECT_EQ(t, 500);
    r.step(20);  // the ramp brakes past where it was
    r.runTo(t);
    r.settle();
    EXPECT_EQ(r.counter, 600);
    EXPECT_EQ(r.axis, 600);
}

TEST(BacklashTest, RetargetInTheMiddleOfTheTakeUp)
{
    Rig r(100, 100);
    r.moveTo(500);
    r.b.aim(500, 200);
    r.step(-30);  // 30 of the 100 taken up, debt not settled yet
    const int32_t t = r.b.aim(r.counter, 300);
    EXPECT_EQ(t, 200);
    EXPECT_EQ(r.b.base(t), 300);
    r.runTo(t);
    r.settle();
    EXPECT_EQ(r.counter, 300);
    EXPECT_EQ(r.axis, 300);
}

TEST(BacklashTest, BaseIsTheTargetBeforeTheExtra)
{
    Rig r(100, 0);
    r.moveTo(-100);
    const int32_t t = r.b.aim(-100, 1000);
    EXPECT_EQ(t, 1100);
    EXPECT_EQ(r.b.base(t), 1000);
    r.runTo(t);
    r.settle();
    EXPECT_EQ(r.b.base(1000), 1000);
}

TEST(BacklashTest, ChangingTheStepsWhilePartlyTaken)
{
    Rig r(100, 100);
    r.moveTo(500);
    r.step(-40);
    r.settle();
    r.b.setSteps(50);  // 60 still to go is more than the new band: clamped
    EXPECT_EQ(r.b.need(-1), 50);
    EXPECT_EQ(r.b.need(1), 0);
    r.b.setSteps(200);  // clamped means against the + flank: it stays there
    EXPECT_EQ(r.b.need(-1), 200);
    EXPECT_EQ(r.b.need(1), 0);
    r.b.observe(-120, true);
    r.b.setSteps(150);  // in the middle: kept
    EXPECT_EQ(r.b.need(-1), 80);
    EXPECT_EQ(r.b.need(1), 70);
}

TEST(BacklashTest, AgainstAFlankStaysAgainstItWhenTheStepsChange)
{
    Backlash b;
    b.setSteps(100);
    b.observe(10, true);
    b.setSteps(300);
    EXPECT_EQ(b.need(1), 0);
    EXPECT_EQ(b.need(-1), 300);
    b.observe(-500, true);
    b.setSteps(80);
    EXPECT_EQ(b.need(-1), 0);
    EXPECT_EQ(b.need(1), 80);
}

TEST(BacklashTest, TurningItOnUsesTheLastDirection)
{
    Backlash b;
    b.observe(-10, true);
    b.setSteps(100);
    EXPECT_EQ(b.need(-1), 0);
    EXPECT_EQ(b.need(1), 100);
    EXPECT_EQ(b.debt(), 0);
}

TEST(BacklashTest, UncountedStepsMoveTheSlackOnly)
{
    Backlash b;
    b.setSteps(100);
    b.observe(500, true);
    b.observe(-30, false);  // a DEC guide pulse South
    EXPECT_EQ(b.debt(), 0);
    EXPECT_EQ(b.need(-1), 70);
    b.observe(-200, false);
    EXPECT_EQ(b.need(1), 100);
    EXPECT_EQ(b.debt(), 0);
}

TEST(BacklashTest, ForgetMakesTheSideUnknown)
{
    Backlash b;
    b.setSteps(100);
    b.observe(500, true);
    b.forget();
    EXPECT_EQ(b.need(-1), 0);
    b.observe(-10, true);  // taken as against the - flank already
    EXPECT_EQ(b.debt(), 0);
    EXPECT_EQ(b.need(1), 100);
}
