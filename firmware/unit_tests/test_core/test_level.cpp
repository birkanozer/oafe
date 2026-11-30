#include <gtest/gtest.h>
#include <cmath>
#include "core/Level.hpp"

using core::LevelAxis;
using core::LevelCmd;
using core::LevelInputs;
using core::LevelMode;
using core::LevelReading;
using core::LevelResult;
using core::LevelRun;
using core::levelAngles;
using core::levelCalibrate;
using core::wrap180;

namespace {

constexpr float kG = 16384.0f;  // counts per g at +-2 g
constexpr float kD = 0.01745329252f;

// Gravity in the sensor frame for a polar-axis elevation `alt` and an RA angle `ra` (z along the polar axis).
void gravity(float alt, float ra, float &x, float &y, float &z)
{
    x = kG * std::cos(alt * kD) * std::sin(ra * kD);
    y = kG * std::cos(alt * kD) * std::cos(ra * kD);
    z = kG * std::sin(alt * kD);
}

LevelReading at(float alt, float ra, float altOfs = 0, float raZero = 0)
{
    float x, y, z;
    gravity(alt, ra, x, y, z);
    return levelAngles(x, y, z, kG, altOfs, raZero);
}

const LevelAxis kRa{881.2f, 4000.0f, 3.0f, 30.0f, 120.0f, 2.0f};
const LevelAxis kAlt{59500.0f, 3200.0f, 0.5f, 2.0f, 15.0f, 0.4f};

// A mount with an RA axis and an ALT axis that the sensor follows. gain: sensor degrees per commanded degree (the sign is
// the motor direction against the sensor). Moves take `moveTicks` ticks of 50 ms; a reading is published every 400 ms.
struct Sim
{
    float ra = 0, alt = 40;  // what the sensor reads (calibrated)
    float raGain = 1, altGain = 1;
    int32_t raPos = 1000, altPos = -500;
    int32_t pendRa = 0, pendAlt = 0;
    int busy = 0, moveTicks = 4;
    bool sensor = true, stall = false, foreign = false;
    uint32_t now = 0, seq = 0, lastPub = 0;
    int moves = 0, homes = 0, stops = 0;

    LevelInputs inputs() const
    {
        LevelInputs in{};
        in.nowMs = now;
        in.sensor = sensor;
        in.seq = seq;
        in.reading = at(alt, ra);
        in.moving = busy > 0 || foreign;
        in.raPos = raPos;
        in.altPos = altPos;
        return in;
    }
    void apply(const LevelCmd &c)
    {
        switch (c.kind)
        {
            case LevelCmd::MoveRa:
                pendRa = c.steps, busy = moveTicks, ++moves;
                break;
            case LevelCmd::MoveAlt:
                pendAlt = c.steps, busy = moveTicks, ++moves;
                break;
            case LevelCmd::SetRaHome:
                raPos = 0, ++homes;
                break;
            case LevelCmd::Stop:
                busy = 0, pendRa = pendAlt = 0, ++stops;
                break;
            default:
                break;
        }
    }
    void step()
    {
        now += 50;
        if (busy > 0 && --busy == 0)
        {
            raPos += pendRa, altPos += pendAlt;
            if (!stall)
            {
                ra = wrap180(ra + pendRa / kRa.stepsPerDeg * raGain);
                alt += pendAlt / kAlt.stepsPerDeg * altGain;
            }
            pendRa = pendAlt = 0;
        }
        if (now - lastPub >= 400)
            lastPub = now, ++seq;
    }
    LevelResult run(LevelRun &r, int maxTicks = 20000)
    {
        for (int i = 0; i < maxTicks && r.running(); ++i)
        {
            apply(r.tick(inputs()));
            step();
        }
        return r.result();
    }
};

LevelResult start(LevelRun &r, Sim &s, LevelMode m, float target = 41.0f, float tol = 0.1f, bool idleOk = true)
{
    return r.start(m, s.inputs(), idleOk, target, tol, kRa, kAlt);
}

}  // namespace

TEST(LevelAnglesTest, AltDoesNotDependOnTheRaAngle)
{
    for (float alt : {10.0f, 25.0f, 41.0f, 60.0f, 75.0f})
        for (float ra = -175.0f; ra <= 175.0f; ra += 5.0f)
        {
            const LevelReading r = at(alt, ra);
            ASSERT_TRUE(r.valid);
            ASSERT_TRUE(r.raValid);
            EXPECT_NEAR(alt, r.altDeg, 1e-3) << alt << " " << ra;
            EXPECT_NEAR(ra, r.raDeg, 1e-3) << alt << " " << ra;
        }
}

TEST(LevelAnglesTest, SensorZAwayFromThePoleReadsTheSameAlt)
{
    float x, y, z;
    gravity(38.0f, 20.0f, x, y, z);
    const LevelReading r = levelAngles(x, y, -z, kG, 0, 0);
    EXPECT_TRUE(r.valid);
    EXPECT_NEAR(38.0f, r.altDeg, 1e-3);
}

TEST(LevelAnglesTest, RaIsInvalidNearTheVertical)
{
    EXPECT_TRUE(at(79.5f, 30).raValid);
    const LevelReading r = at(85.0f, 30);
    EXPECT_TRUE(r.valid);
    EXPECT_FALSE(r.raValid);
    EXPECT_NEAR(85.0f, r.altDeg, 1e-3);
    EXPECT_TRUE(at(90.0f, 0).valid);  // straight up: ALT still fine, no NaN
    EXPECT_FALSE(at(90.0f, 0).raValid);
}

TEST(LevelAnglesTest, ImplausibleMagnitudeIsInvalid)
{
    float x, y, z;
    gravity(40.0f, 0, x, y, z);
    EXPECT_FALSE(levelAngles(x * 0.5f, y * 0.5f, z * 0.5f, kG, 0, 0).valid);
    EXPECT_FALSE(levelAngles(x * 1.3f, y * 1.3f, z * 1.3f, kG, 0, 0).valid);
    EXPECT_FALSE(levelAngles(0, 0, 0, kG, 0, 0).valid);
    EXPECT_FALSE(levelAngles(x, y, z, 0, 0, 0).valid);
    EXPECT_TRUE(levelAngles(x * 1.1f, y * 1.1f, z * 1.1f, kG, 0, 0).valid);
}

TEST(LevelAnglesTest, OffsetsApplyAndRaWraps)
{
    const LevelReading r = at(40.0f, 170.0f, 1.5f, 20.0f);
    EXPECT_NEAR(41.5f, r.altDeg, 1e-3);
    EXPECT_NEAR(-170.0f, r.raDeg, 1e-3);
}

TEST(LevelAnglesTest, Wrap180)
{
    EXPECT_NEAR(0.0f, wrap180(360.0f), 1e-4);
    EXPECT_NEAR(-170.0f, wrap180(190.0f), 1e-4);
    EXPECT_NEAR(170.0f, wrap180(-190.0f), 1e-4);
    EXPECT_NEAR(-180.0f, wrap180(180.0f), 1e-4);
    EXPECT_NEAR(10.0f, wrap180(730.0f), 1e-4);
}

TEST(LevelCalibrateTest, OffsetsMakeTheReadingTheKnownAltAndRaZero)
{
    float x, y, z, ofs = 0, zero = 0;
    gravity(38.7f, 12.0f, x, y, z);  // raw reading at the home mark (sensor turned 12 deg, tilted)
    ASSERT_TRUE(levelCalibrate(x, y, z, kG, 40.0f, ofs, zero));
    EXPECT_NEAR(1.3f, ofs, 1e-3);
    EXPECT_NEAR(-12.0f, zero, 1e-3);
    const LevelReading r = levelAngles(x, y, z, kG, ofs, zero);
    EXPECT_NEAR(40.0f, r.altDeg, 1e-3);
    EXPECT_NEAR(0.0f, r.raDeg, 1e-3);
}

TEST(LevelCalibrateTest, RefusesABadAngleOrReading)
{
    float x, y, z, ofs = 7, zero = 7;
    gravity(40.0f, 0, x, y, z);
    EXPECT_FALSE(levelCalibrate(x, y, z, kG, 3.0f, ofs, zero));
    EXPECT_FALSE(levelCalibrate(x, y, z, kG, 85.0f, ofs, zero));
    EXPECT_FALSE(levelCalibrate(x * 2, y * 2, z * 2, kG, 40.0f, ofs, zero));
    gravity(86.0f, 0, x, y, z);
    EXPECT_FALSE(levelCalibrate(x, y, z, kG, 40.0f, ofs, zero));
    EXPECT_EQ(7.0f, ofs);  // untouched on refusal
    EXPECT_EQ(7.0f, zero);
}

TEST(LevelRunTest, HomeRaConvergesAndSetsHome)
{
    Sim s;
    s.ra = 30.0f;
    LevelRun r;
    ASSERT_EQ(LevelResult::Running, start(r, s, LevelMode::HomeRa));
    EXPECT_EQ(LevelMode::HomeRa, r.mode());
    EXPECT_EQ(LevelResult::Done, s.run(r));
    EXPECT_NEAR(0.0f, s.ra, 0.1f);
    EXPECT_EQ(1, s.homes);
    EXPECT_EQ(0, s.raPos);
    EXPECT_LE(s.moves, 4);  // probe, then the rest in one move
    EXPECT_FALSE(r.running());
}

TEST(LevelRunTest, HomeRaFindsTheDirectionWhenTheMotorRunsTheOtherWay)
{
    Sim s;
    s.ra = -25.0f;
    s.raGain = -1;
    LevelRun r;
    ASSERT_EQ(LevelResult::Running, start(r, s, LevelMode::HomeRa));
    EXPECT_EQ(LevelResult::Done, s.run(r));
    EXPECT_NEAR(0.0f, s.ra, 0.1f);
}

TEST(LevelRunTest, AlreadyHomeSetsHomeWithoutMoving)
{
    Sim s;
    s.ra = 0.05f;
    LevelRun r;
    start(r, s, LevelMode::HomeRa);
    EXPECT_EQ(LevelResult::Done, s.run(r));
    EXPECT_EQ(0, s.moves);
    EXPECT_EQ(1, s.homes);
}

TEST(LevelRunTest, LevelConvergesWithAScaleError)
{
    for (float gain : {1.0f, 0.85f, 1.2f, -1.0f})
    {
        Sim s;
        s.alt = 35.5f;
        s.altGain = gain;
        LevelRun r;
        ASSERT_EQ(LevelResult::Running, start(r, s, LevelMode::Level, 41.0f, 0.1f));
        EXPECT_EQ(LevelResult::Done, s.run(r)) << gain;
        EXPECT_NEAR(41.0f, s.alt, 0.1f) << gain;
        EXPECT_EQ(0, s.homes);
    }
}

TEST(LevelRunTest, FirstMoveIsAShortProbe)
{
    Sim s;
    s.alt = 30.0f;
    LevelRun r;
    start(r, s, LevelMode::Level, 41.0f);
    LevelCmd c;
    for (int i = 0; i < 100 && c.kind == LevelCmd::None; ++i)
    {
        c = r.tick(s.inputs());
        s.step();
    }
    ASSERT_EQ(LevelCmd::MoveAlt, c.kind);
    EXPECT_NEAR(0.5f * kAlt.stepsPerDeg, c.steps, 1);
}

TEST(LevelRunTest, SequenceHomesRaThenLevels)
{
    Sim s;
    s.ra = 20.0f;
    s.alt = 39.0f;
    LevelRun r;
    ASSERT_EQ(LevelResult::Running, start(r, s, LevelMode::Sequence, 41.0f));
    EXPECT_EQ(LevelResult::Done, s.run(r));
    EXPECT_NEAR(0.0f, s.ra, 0.1f);
    EXPECT_NEAR(41.0f, s.alt, 0.1f);
    EXPECT_EQ(1, s.homes);
}

TEST(LevelRunTest, Refusals)
{
    LevelRun r;
    Sim s;
    s.sensor = false;
    EXPECT_EQ(LevelResult::NoSensor, start(r, s, LevelMode::Level));
    EXPECT_EQ(LevelResult::NoSensor, r.result());
    s = Sim();
    EXPECT_EQ(LevelResult::Busy, start(r, s, LevelMode::Level, 41, 0.1f, false));
    s.foreign = true;  // tracking or a slew
    EXPECT_EQ(LevelResult::Busy, start(r, s, LevelMode::HomeRa));
    s = Sim();
    EXPECT_EQ(LevelResult::Range, start(r, s, LevelMode::Level, 3.0f));
    EXPECT_EQ(LevelResult::Range, start(r, s, LevelMode::Level, 60.0f));  // 20 deg away, more than 15
    s.ra = 10.0f;
    EXPECT_EQ(LevelResult::NotHome, start(r, s, LevelMode::Level));
    s.ra = 150.0f;
    EXPECT_EQ(LevelResult::Range, start(r, s, LevelMode::HomeRa));
    s.ra = 0;
    s.alt = 85.0f;  // RA meaningless
    EXPECT_EQ(LevelResult::Range, start(r, s, LevelMode::HomeRa));
    EXPECT_FALSE(r.running());
    EXPECT_EQ(LevelResult::Busy, start(r, s, LevelMode::Idle));
}

TEST(LevelRunTest, NoAltMotorIsBusy)
{
    LevelRun r;
    Sim s;
    LevelAxis none = kAlt;
    none.stepsPerDeg = 0;
    EXPECT_EQ(LevelResult::Busy, r.start(LevelMode::Level, s.inputs(), true, 41, 0.1f, kRa, none));
    EXPECT_EQ(LevelResult::Running, r.start(LevelMode::HomeRa, s.inputs(), true, 41, 0.1f, kRa, none));
}

TEST(LevelRunTest, SequenceSeeksRaThenAlt)
{
    Sim s;
    s.ra = 20.0f;
    s.alt = 39.0f;
    LevelRun r;
    start(r, s, LevelMode::Sequence, 41.0f);
    EXPECT_TRUE(r.seekingRa());
    bool sawAlt = false;
    for (int i = 0; i < 20000 && r.running(); ++i)
    {
        s.apply(r.tick(s.inputs()));
        sawAlt |= r.running() && !r.seekingRa();
        if (r.running() && !r.seekingRa())
        {
            EXPECT_EQ(1, s.homes);  // RA home is set before ALT starts
        }
        s.step();
    }
    EXPECT_TRUE(sawAlt);
    EXPECT_FALSE(r.seekingRa());
}

TEST(LevelRunTest, AStartWhileRunningIsRefusedAndKeepsTheRun)
{
    Sim s;
    s.ra = 30;
    LevelRun r;
    start(r, s, LevelMode::HomeRa);
    EXPECT_EQ(LevelResult::Busy, start(r, s, LevelMode::Level));
    EXPECT_EQ(LevelResult::Running, r.result());
    EXPECT_EQ(LevelMode::HomeRa, r.mode());
}

TEST(LevelRunTest, AbortStops)
{
    Sim s;
    s.ra = 30;
    LevelRun r;
    start(r, s, LevelMode::HomeRa);
    for (int i = 0; i < 30; ++i)
    {
        s.apply(r.tick(s.inputs()));
        s.step();
    }
    r.abort();
    EXPECT_EQ(LevelResult::Stopped, r.result());
    EXPECT_FALSE(r.running());
    EXPECT_EQ(LevelCmd::None, r.tick(s.inputs()).kind);
    r.abort();  // idle: nothing changes
    EXPECT_EQ(LevelResult::Stopped, r.result());
}

TEST(LevelRunTest, ForeignMotionStopsTheRun)
{
    Sim s;
    s.alt = 38;
    LevelRun r;
    start(r, s, LevelMode::Level);
    s.apply(r.tick(s.inputs()));
    s.step();
    s.foreign = true;  // a GoTo from another client during the settle
    EXPECT_EQ(LevelResult::Stopped, s.run(r));
    EXPECT_EQ(0, s.moves);
}

TEST(LevelRunTest, AMovedPositionStopsTheRun)
{
    Sim s;
    s.alt = 38;
    LevelRun r;
    start(r, s, LevelMode::Level);
    s.apply(r.tick(s.inputs()));
    s.altPos += 100;  // someone stepped ALT between two ticks
    EXPECT_EQ(LevelResult::Stopped, s.run(r));
}

TEST(LevelRunTest, AMoveCutShortStopsTheRun)
{
    Sim s;
    s.alt = 38;
    LevelRun r;
    start(r, s, LevelMode::Level);
    for (int i = 0; i < 200 && s.moves == 0; ++i)
    {
        s.apply(r.tick(s.inputs()));
        s.step();
    }
    ASSERT_EQ(1, s.moves);
    s.pendAlt /= 2;  // the move ends early
    EXPECT_EQ(LevelResult::Stopped, s.run(r));
}

TEST(LevelRunTest, StalledAxisIsNoProgress)
{
    Sim s;
    s.alt = 36;
    s.stall = true;
    LevelRun r;
    start(r, s, LevelMode::Level);
    EXPECT_EQ(LevelResult::NoProgress, s.run(r));
    EXPECT_EQ(1, s.moves);  // the probe showed nothing
}

TEST(LevelRunTest, DirectionFlipsOnlyOnce)
{
    Sim s;
    s.alt = 36;
    s.altGain = -1;
    LevelRun r;
    start(r, s, LevelMode::Level);
    // after the flip the axis turns round again (as if a second reversal): no second flip
    for (int i = 0; i < 20000 && r.running(); ++i)
    {
        s.apply(r.tick(s.inputs()));
        if (s.moves == 2)
            s.altGain = 1;
        s.step();
    }
    EXPECT_EQ(LevelResult::NoProgress, r.result());
}

TEST(LevelRunTest, SlowConvergenceEndsInTimeout)
{
    Sim s;
    s.alt = 30;
    s.altGain = 0.32f;  // follows, but barely
    LevelRun r;
    start(r, s, LevelMode::Level, 41.0f, 0.01f);
    EXPECT_EQ(LevelResult::Timeout, s.run(r, 200000));
    EXPECT_EQ(LevelRun::kMaxMoves, s.moves);
}

TEST(LevelRunTest, AMoveThatNeverEndsTimesOutAndStops)
{
    Sim s;
    s.alt = 38;
    s.moveTicks = 30000;
    LevelRun r;
    start(r, s, LevelMode::Level);
    EXPECT_EQ(LevelResult::Timeout, s.run(r, 40000));
    EXPECT_EQ(1, s.stops);
}

TEST(LevelRunTest, LostSensorEndsTheRun)
{
    Sim s;
    s.alt = 38;
    LevelRun r;
    start(r, s, LevelMode::Level);
    for (int i = 0; i < 200 && s.moves == 0; ++i)
    {
        s.apply(r.tick(s.inputs()));
        s.step();
    }
    s.sensor = false;
    EXPECT_EQ(LevelResult::NoSensor, s.run(r));
    EXPECT_EQ(1, s.stops);  // it went while the probe ran
}

TEST(LevelRunTest, NoFreshReadingIsNoSensor)
{
    Sim s;
    s.alt = 38;
    LevelRun r;
    start(r, s, LevelMode::Level);
    for (int i = 0; i < 400 && r.running(); ++i)
    {
        s.apply(r.tick(s.inputs()));
        s.now += 50;  // time passes, no reading is published
    }
    EXPECT_EQ(LevelResult::NoSensor, r.result());
}

TEST(LevelStatusTest, Format)
{
    char b[64];
    ASSERT_GT(core::formatLevelStatus(b, sizeof b, 1, 41.234f, -0.4f, 23, LevelMode::Idle, LevelResult::Done), 0u);
    EXPECT_STREQ("1,41.23,-0.40,23,0,2", b);
    core::formatLevelStatus(b, sizeof b, 1, 9.005f, 179.996f, -5, LevelMode::Sequence, LevelResult::Running);
    EXPECT_STREQ("1,9.01,180.00,-5,3,1", b);
    core::formatLevelStatus(b, sizeof b, 1, -0.004f, -0.006f, 20, LevelMode::Level, LevelResult::Running);
    EXPECT_STREQ("1,0.00,-0.01,20,2,1", b);
    core::formatLevelStatus(b, sizeof b, 0, 41.0f, 3.0f, 99, LevelMode::Idle, LevelResult::None);
    EXPECT_STREQ("0,0.00,0.00,0,0,0", b);
    core::formatLevelStatus(b, sizeof b, 2, 85.0f, 3.0f, 21, LevelMode::Idle, LevelResult::NoSensor);
    EXPECT_STREQ("2,0.00,0.00,21,0,4", b);
    EXPECT_EQ(0u, core::formatLevelStatus(b, 5, 1, 41.0f, 0, 20, LevelMode::Idle, LevelResult::None));
    EXPECT_STREQ("", b);
}
