#include <gtest/gtest.h>
#include <cmath>
#include <vector>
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
const LevelAxis kDec{2000.0f, 1300.0f, 3.0f, 30.0f, 120.0f, 2.0f};
constexpr float kDecAxisElev = 49.0f;  // the DEC axis at RA home, 41 deg latitude: gravity across it is well conditioned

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
    // The DEC sensor (off unless a test turns it on).
    bool decSensor = false;
    float dec = 0, decGain = 1;
    int32_t decPos = 300, pendDec = 0;
    int decHomes = 0;
    std::vector<char> order;  // 'r' RA home, 'd' DEC home, 'a' an ALT move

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
        in.decSensor = decSensor;
        in.decSeq = decSensor ? seq : 0;
        in.decReading = decSensor ? at(kDecAxisElev, dec) : LevelReading{};
        in.decPos = decPos;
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
                order.push_back('a');
                break;
            case LevelCmd::SetRaHome:
                raPos = 0, ++homes;
                order.push_back('r');
                break;
            case LevelCmd::Stop:
                busy = 0, pendRa = pendAlt = pendDec = 0, ++stops;
                break;
            case LevelCmd::MoveDec:
                pendDec = c.steps, busy = moveTicks, ++moves;
                break;
            case LevelCmd::SetDecHome:
                decPos = 0, ++decHomes;
                order.push_back('d');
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
            raPos += pendRa, altPos += pendAlt, decPos += pendDec;
            if (!stall)
            {
                ra = wrap180(ra + pendRa / kRa.stepsPerDeg * raGain);
                alt += pendAlt / kAlt.stepsPerDeg * altGain;
                dec = wrap180(dec + pendDec / kDec.stepsPerDeg * decGain);
            }
            pendRa = pendAlt = pendDec = 0;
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

LevelResult startDec(LevelRun &r, Sim &s, LevelMode m, bool withDec = true, const LevelAxis &dec = kDec)
{
    return r.start(m, s.inputs(), true, 41.0f, 0.1f, kRa, kAlt, dec, withDec);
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
    EXPECT_STREQ("1,41.23,-0.40,23,0,2,0,0.00", b);  // no DEC sensor: its two fields are 0
    core::formatLevelStatus(b, sizeof b, 1, 9.005f, 179.996f, -5, LevelMode::Sequence, LevelResult::Running);
    EXPECT_STREQ("1,9.01,180.00,-5,3,1,0,0.00", b);
    core::formatLevelStatus(b, sizeof b, 1, -0.004f, -0.006f, 20, LevelMode::Level, LevelResult::Running);
    EXPECT_STREQ("1,0.00,-0.01,20,2,1,0,0.00", b);
    core::formatLevelStatus(b, sizeof b, 0, 41.0f, 3.0f, 99, LevelMode::Idle, LevelResult::None);
    EXPECT_STREQ("0,0.00,0.00,0,0,0,0,0.00", b);
    core::formatLevelStatus(b, sizeof b, 2, 85.0f, 3.0f, 21, LevelMode::Idle, LevelResult::NoSensor);
    EXPECT_STREQ("2,0.00,0.00,21,0,4,0,0.00", b);
    core::formatLevelStatus(b, sizeof b, 1, 41.0f, 0.02f, 21, LevelMode::HomeDec, LevelResult::Running, 1, -12.345f);
    EXPECT_STREQ("1,41.00,0.02,21,4,1,1,-12.35", b);
    core::formatLevelStatus(b, sizeof b, 1, 41.0f, 0.02f, 21, LevelMode::Idle, LevelResult::Done, 2, -12.345f);
    EXPECT_STREQ("1,41.00,0.02,21,0,2,2,0.00", b);  // DEC sensor without a usable reading
    EXPECT_EQ(0u, core::formatLevelStatus(b, 5, 1, 41.0f, 0, 20, LevelMode::Idle, LevelResult::None));
    EXPECT_STREQ("", b);
}

// ---- the optional DEC sensor (second MPU-6050 at 0x69) ----

TEST(LevelAnglesTest, DecAngleDoesNotDependOnThePolarElevation)
{
    // RA at home: the DEC axis lies in the meridian plane, ALT tilts it within that plane, so gravity across it keeps its
    // direction; only the split between along and across changes.
    for (float axisElev : {30.0f, 49.0f, 60.0f})
        EXPECT_NEAR(17.0f, at(axisElev, 17.0f).raDeg, 0.01f) << axisElev;
}

TEST(LevelRunTest, HomeDecConvergesAndSetsDecHome)
{
    Sim s;
    s.decSensor = true;
    s.dec = -35.0f;
    s.decGain = -1;  // the motor runs against the sensor: the probe flips it once
    LevelRun r;
    ASSERT_EQ(LevelResult::Running, startDec(r, s, LevelMode::HomeDec));
    EXPECT_TRUE(r.seekingDec());
    EXPECT_EQ(LevelResult::Done, s.run(r));
    EXPECT_NEAR(0.0f, s.dec, 0.1f);
    EXPECT_EQ(1, s.decHomes);
    EXPECT_EQ(0, s.homes);
    EXPECT_EQ(0, s.decPos);
    EXPECT_EQ(1000, s.raPos);  // RA and ALT untouched
    EXPECT_EQ(-500, s.altPos);
}

TEST(LevelRunTest, SequenceHomesRaThenDecThenLevels)
{
    Sim s;
    s.decSensor = true;
    s.ra = 15.0f;
    s.dec = 40.0f;
    s.alt = 39.0f;
    LevelRun r;
    ASSERT_EQ(LevelResult::Running, startDec(r, s, LevelMode::Sequence));
    EXPECT_EQ(LevelResult::Done, s.run(r));
    EXPECT_NEAR(0.0f, s.ra, 0.1f);
    EXPECT_NEAR(0.0f, s.dec, 0.1f);
    EXPECT_NEAR(41.0f, s.alt, 0.1f);
    ASSERT_GE(s.order.size(), 3u);
    EXPECT_EQ('r', s.order[0]);
    EXPECT_EQ('d', s.order[1]);
    EXPECT_EQ('a', s.order[2]);
}

// No calibrated DEC sensor (withDec false): the sequence is Home RA then Level ALT as in v0.12.0.
TEST(LevelRunTest, SequenceWithoutDecLeavesDecAlone)
{
    Sim s;
    s.decSensor = true;
    s.ra = 15.0f;
    s.dec = 40.0f;
    s.alt = 39.0f;
    LevelRun r;
    ASSERT_EQ(LevelResult::Running, startDec(r, s, LevelMode::Sequence, false));
    EXPECT_EQ(LevelResult::Done, s.run(r));
    EXPECT_EQ(0, s.decHomes);
    EXPECT_FLOAT_EQ(40.0f, s.dec);
    EXPECT_EQ(300, s.decPos);
}

TEST(LevelRunTest, HomeDecRefusals)
{
    LevelRun r;
    Sim s;
    EXPECT_EQ(LevelResult::NoSensor, startDec(r, s, LevelMode::HomeDec));  // no DEC sensor
    s.decSensor = true;
    s.ra = 2.0f;  // RA not at home: the DEC zero would be off by ~2.3 deg
    EXPECT_EQ(LevelResult::NotHome, startDec(r, s, LevelMode::HomeDec));
    s.ra = 0.5f;
    s.dec = 150.0f;
    EXPECT_EQ(LevelResult::Range, startDec(r, s, LevelMode::HomeDec));
    s.dec = 10.0f;
    LevelAxis none = kDec;
    none.stepsPerDeg = 0;
    EXPECT_EQ(LevelResult::Busy, startDec(r, s, LevelMode::HomeDec, true, none));
    s.foreign = true;
    EXPECT_EQ(LevelResult::Busy, startDec(r, s, LevelMode::HomeDec));
    EXPECT_FALSE(r.running());
}

// A DEC sensor gone while its move runs ends the run and stops that move.
TEST(LevelRunTest, DecSensorLostMidRunStops)
{
    Sim s;
    s.decSensor = true;
    s.dec = 60.0f;
    LevelRun r;
    ASSERT_EQ(LevelResult::Running, startDec(r, s, LevelMode::HomeDec));
    for (int i = 0; i < 200 && s.moves == 0; ++i)
    {
        s.apply(r.tick(s.inputs()));
        s.step();
    }
    ASSERT_EQ(1, s.moves);
    s.decSensor = false;  // cable through the DEC rotation
    s.apply(r.tick(s.inputs()));
    EXPECT_EQ(LevelResult::NoSensor, r.result());
    EXPECT_EQ(1, s.stops);  // its own move is stopped
    EXPECT_FALSE(r.running());
}
