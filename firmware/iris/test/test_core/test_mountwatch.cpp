#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <string>

#include "core/MountWatch.hpp"

using namespace iris;

namespace
{
constexpr float kPi = 3.14159265f;

struct Watch
{
    WatchSample ring[kWatchRing]{};
    MountWatch w{ring};
    uint32_t seed = 12345;

    Watch() { w.newRun(false); }
    float noise(float sd)  // near enough normal
    {
        float s = 0;
        for (int i = 0; i < 12; ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            s += (seed >> 8) / 16777216.0f;
        }
        return (s - 6) * sd;
    }
    // `secs` of RA frames: a sine (periodS, amp), drift ("/s), noise; a cut every `cutEvery` frames (the offset jumps).
    void run(float secs, float stepS, float periodS, float amp, float drift, float sd, int cutEvery = 0,
             float fromS = 0)
    {
        float offset = 0;
        int k        = 0;
        for (float t = fromS; t < fromS + secs; t += stepS, ++k)
        {
            const bool cut = cutEvery && k && k % cutEvery == 0;
            if (cut)
                offset += noise(10);
            const float ra = amp * std::sin(2 * kPi * t / periodS) + drift * t + noise(sd) + offset;
            w.sample(1000 + static_cast<uint32_t>(t * 1000), ra, 0.01f, cut);
            w.step();
        }
        for (int i = 0; i < 2000; ++i)  // finish the open pass
            w.step();
    }
    std::string line()
    {
        char out[160] = "";
        return w.line(out, sizeof(out)) ? out : "";
    }
};
}  // namespace

TEST(MountWatch, FindsTheMotorTurnInNoiseAndDrift)
{
    Watch t;
    t.run(2400, 3, kWatchMotorTurnS, 5, 0.05f, 1);
    EXPECT_STREQ(t.w.hint(), "raPeriod");
    EXPECT_NEAR(t.w.periodS(), kWatchMotorTurnS, 20);
    EXPECT_NE(t.line().find("(RA motor turn)"), std::string::npos) << t.line();
}

TEST(MountWatch, NamesOnlyTheMotorPeriod)
{
    Watch t;
    t.run(3000, 3, 700, 6, 0, 1);
    EXPECT_STREQ(t.w.hint(), "raPeriod");
    EXPECT_NEAR(t.w.periodS(), 700, 35);
    EXPECT_EQ(t.line().find("motor"), std::string::npos) << t.line();
}

TEST(MountWatch, NeedsThreePeriodsAndThreeArcsec)
{
    Watch shortRun, small;
    shortRun.run(1100, 3, kWatchMotorTurnS, 6, 0, 0.5f);
    EXPECT_STREQ(shortRun.w.hint(), "");
    small.run(2400, 3, kWatchMotorTurnS, 2, 0, 0.3f);
    EXPECT_STREQ(small.w.hint(), "");
}

TEST(MountWatch, NoHintFromDriftNoiseOrADither)
{
    Watch drift, noise, step;
    drift.run(3000, 3, 500, 0, 0.3f, 0.5f);
    EXPECT_STREQ(drift.w.hint(), "") << drift.line();
    noise.run(3000, 3, 500, 0, 0, 4);
    EXPECT_STREQ(noise.w.hint(), "") << noise.line();
    step.run(3000, 3, 500, 0, 0, 1, 400);  // a few jumps of ~10", each cut
    EXPECT_STREQ(step.w.hint(), "") << step.line();
}

// Dither sessions cut about every third frame: whatever it can still see, it must not invent a period.
TEST(MountWatch, DenseCutsNeverHintFalsely)
{
    for (int i = 0; i < 6; ++i)
    {
        Watch t;
        t.seed += i * 977;
        t.run(7200, 20, 500, 0, 0.02f, 1.5f, 3);
        EXPECT_STREQ(t.w.hint(), "") << i << " " << t.line();
    }
}

TEST(MountWatch, GapsAreNotSampledTime)
{
    Watch holes;
    for (int i = 0; i < 6; ++i)  // 6 min of guiding every 8 min
        holes.run(360, 3, kWatchMotorTurnS, 5, 0.01f, 0.7f, 0, i * 480.0f);
    EXPECT_STREQ(holes.w.hint(), "raPeriod");
    EXPECT_NEAR(holes.w.periodS(), kWatchMotorTurnS, 25);
    Watch far;  // 2 x 5 min an hour apart: the span is long, the sampled time is not
    far.run(300, 3, kWatchMotorTurnS, 6, 0, 0.3f);
    far.run(300, 3, kWatchMotorTurnS, 6, 0, 0.3f, 0, 3600);
    EXPECT_STREQ(far.w.hint(), "");
}

TEST(MountWatch, OneHintASession)
{
    Watch t;
    t.run(2400, 3, kWatchMotorTurnS, 6, 0, 0.5f);
    ASSERT_STREQ(t.w.hint(), "raPeriod");
    const std::string first = t.line();
    t.run(3000, 3, 700, 8, 0, 0.5f, 0, 2400);
    EXPECT_EQ(t.line(), first);
    t.w.newRun(false);  // the session source: a later run of the same session keeps it
    EXPECT_STREQ(t.w.hint(), "raPeriod");
    t.w.newSession();  // no new frames yet: the ended run's ring says nothing
    for (int i = 0; i < 2000; ++i)
        t.w.step();
    EXPECT_STREQ(t.w.hint(), "");
    t.w.newRun(false);
    t.run(2400, 3, kWatchMotorTurnS, 6, 0, 0.5f);
    ASSERT_STREQ(t.w.hint(), "raPeriod");
    t.w.newRun(true);  // a loop run starts afresh
    EXPECT_STREQ(t.w.hint(), "");
}

// The feed from a real Guider: its pulses come out of the RA series (the guided error is near zero, the period is not).
TEST(MountWatch, FeedSeesThroughTheGuider)
{
    Guider g;
    g.cal.valid    = true;
    g.cal.raX      = 0.01f;  // 0.01 px per ms
    g.cal.decY     = 0.01f;
    g.arcsecPerPx  = 1.5f;
    g.set.minPx    = 0;
    g.set.aggrRa   = 0.9f;
    Watch t;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    float pulses = 0;  // px of RA pulses so far
    uint32_t ms  = 10000;
    for (int i = 0; i < 800; ++i, ms += 3000)
    {
        const float truth = 4 * std::sin(2 * kPi * (ms * 0.001f) / kWatchMotorTurnS);  // px: 6"
        g.onFrame({true, truth + pulses, 0, 10, 20, ms, ms + 1000});
        t.w.feed(g);
        t.w.feed(g);  // no new frame: nothing
        GuidePulse p;
        uint32_t id;
        if (g.ask(p, id))
        {
            g.sent(id, ms + 1100);
            t.w.sent(p);
            pulses += p.raMs * g.cal.raX;
        }
        t.w.step();
    }
    for (int i = 0; i < 2000; ++i)
        t.w.step();
    EXPECT_STREQ(t.w.hint(), "raPeriod");
    EXPECT_NEAR(t.w.periodS(), kWatchMotorTurnS, 20);
}

namespace
{
// A session-source run through a real Guider whose star follows the pulses.
struct SessionRun
{
    Watch t;
    Guider g;
    void run(int frames, float raAmpPx, int ditherEvery, bool nearPole = false)
    {
        g.cal.valid   = true;
        g.cal.raX     = 0.01f;
        g.cal.decY    = 0.01f;
        g.arcsecPerPx = 1.5f;
        g.set.minPx   = 0;
        ASSERT_TRUE(g.start(GuideSource::Session));
        float x = 0, y = 0;
        int dithers = 0;
        uint32_t ms = 10000;
        for (int i = 0; i < frames; ++i, ms += 20000)
        {
            if (ditherEvery && i && i % ditherEvery == 0)
                g.ditherNext(++dithers);
            const float ra = raAmpPx * std::sin(2 * kPi * (ms * 0.001f) / kWatchMotorTurnS);
            g.onFrame({true, ra + x + t.noise(0.2f), y + t.noise(0.2f), 10, 20, ms, ms + 10000});
            t.w.feed(g, nearPole);
            GuidePulse p;
            uint32_t id;
            if (g.ask(p, id))
            {
                g.sent(id, ms + 10100);
                t.w.sent(p);
                x += p.raMs * g.cal.raX;
                y += p.decMs * g.cal.decY;
            }
            t.w.step();
        }
        for (int i = 0; i < 2000; ++i)
            t.w.step();
    }
};
}  // namespace

TEST(MountWatch, FeedCutsAtDithers)
{
    SessionRun flat, turn, pole;
    flat.run(360, 0, 3);
    EXPECT_GT(flat.g.dithers(), 100);
    EXPECT_STREQ(flat.t.w.hint(), "") << flat.t.line();
    turn.run(360, 6, 3);  // 9" under dither jumps of up to 18": only visible with the jumps cut out
    EXPECT_STREQ(turn.t.w.hint(), "raPeriod");
    EXPECT_NEAR(turn.t.w.periodS(), kWatchMotorTurnS, 25);
    pole.run(360, 6, 3, true);  // past |DEC| 60: the watch takes nothing
    EXPECT_STREQ(pole.t.w.hint(), "");
}
