#include <gtest/gtest.h>

#include <cmath>

#include "core/CamTemp.hpp"

using namespace bridge;

TEST(CamTempTest, NtcCelsiusFollowsTheBetaTable)
{
    const NtcCfg cfg;  // B 3950, 10k NTC at 25 C, 10k divider resistor
    const struct
    {
        int mv;
        float c;
    } t[] = {{1140, 40}, {1650, 25}, {2210, 10}, {2540, 0}, {2820, -10}, {3010, -20}};
    for (const auto &p : t)
    {
        float c = 99;
        ASSERT_TRUE(ntcCelsius(p.mv, cfg, c)) << p.mv;
        EXPECT_NEAR(c, p.c, 0.3f) << p.mv;
    }
    NtcCfg b3435;
    b3435.b = 3435;
    float a = 0, b = 0;
    ASSERT_TRUE(ntcCelsius(2540, cfg, a));
    ASSERT_TRUE(ntcCelsius(2540, b3435, b));
    EXPECT_GT(std::fabs(a - b), 0.5f);
}

TEST(CamTempTest, NtcCelsiusRefusesSaturationShortAndBadConfig)
{
    const NtcCfg cfg;
    float c = 0;
    EXPECT_FALSE(ntcCelsius(3050, cfg, c));  // open NTC or colder than about -23 C: the ADC saturates
    EXPECT_FALSE(ntcCelsius(3299, cfg, c));
    EXPECT_FALSE(ntcCelsius(99, cfg, c));  // short
    EXPECT_TRUE(ntcCelsius(100, cfg, c));
    EXPECT_TRUE(ntcCelsius(3049, cfg, c));
    NtcCfg bad;
    bad.b = 0;
    EXPECT_FALSE(ntcCelsius(1650, bad, c));
    bad = NtcCfg();
    bad.r25 = -1;
    EXPECT_FALSE(ntcCelsius(1650, bad, c));
    bad = NtcCfg();
    bad.rFixed = 0;
    EXPECT_FALSE(ntcCelsius(1650, bad, c));
    bad = NtcCfg();
    bad.b = NAN;
    EXPECT_FALSE(ntcCelsius(1650, bad, c));
    bad = NtcCfg();
    bad.rFixed = INFINITY;
    EXPECT_FALSE(ntcCelsius(1650, bad, c));
}

TEST(CamTempTest, TempKeyIsFiveDegreeStepsWithoutNegativeZero)
{
    const struct
    {
        float c;
        const char *key;
    } t[] = {{-2.4f, "t0"}, {-2.6f, "t-5"}, {2.5f, "t5"}, {-7.5f, "t-10"}, {12.4f, "t10"}, {0, "t0"}, {-0.0f, "t0"}, {25, "t25"}};
    for (const auto &p : t)
    {
        char k[12];
        tempKey(true, p.c, k, sizeof(k));
        EXPECT_STREQ(k, p.key) << p.c;
    }
    char k[12];
    tempKey(false, 20, k, sizeof(k));
    EXPECT_STREQ(k, "notemp");
}

// m14 t03: a run's readings (NaN = a frame without one): min, median, max; the dark master's key is the median's.
TEST(CamTempTest, TempStatsSkipsFramesWithoutAReading)
{
    float c[] = {7.6f, NAN, 6.9f, 8.2f, NAN, 7.4f};
    const TempStats s = tempStats(c, 6);
    EXPECT_EQ(s.n, 4);
    EXPECT_FLOAT_EQ(s.min, 6.9f);
    EXPECT_FLOAT_EQ(s.max, 8.2f);
    EXPECT_FLOAT_EQ(s.med, 7.5f);  // even count: the mean of the two middle ones
    char k[12];
    tempKey(s.n > 0, s.med, k, sizeof(k));
    EXPECT_STREQ(k, "t10");  // 7.5 rounds away from zero
    float odd[] = {-3.1f, -1.0f, -2.6f};
    const TempStats o = tempStats(odd, 3);
    EXPECT_EQ(o.n, 3);
    EXPECT_FLOAT_EQ(o.med, -2.6f);
    EXPECT_FLOAT_EQ(o.min, -3.1f);
    EXPECT_FLOAT_EQ(o.max, -1.0f);
    tempKey(o.n > 0, o.med, k, sizeof(k));
    EXPECT_STREQ(k, "t-5");
}

TEST(CamTempTest, TempStatsWithNoReadingKeysNotemp)
{
    float none[] = {NAN, NAN};
    const TempStats s = tempStats(none, 2);
    EXPECT_EQ(s.n, 0);
    char k[12];
    tempKey(s.n > 0, s.med, k, sizeof(k));
    EXPECT_STREQ(k, "notemp");  // the sensor Off: the master stays notemp, as before
    EXPECT_EQ(tempStats(nullptr, 0).n, 0);
    float inf[] = {INFINITY, 4.0f};
    EXPECT_EQ(tempStats(inf, 2).n, 1);  // only finite readings count
}

// Trust: a reading counts only after 15 steady valid ones (30 s at 2 s); no sensor, a floating pin or noise never does.
static NtcTrust feedN(int n, float c, NtcTrust t = {})
{
    for (int i = 0; i < n; ++i)
        t.feed(true, c);
    return t;
}

TEST(NtcTrustTest, TrustedAfter15SteadyReadings)
{
    NtcTrust t = feedN(14, 12.0f);
    EXPECT_FALSE(t.trusted());
    t.feed(true, 12.4f);
    EXPECT_TRUE(t.trusted());
    t.feed(true, 12.2f);  // stays trusted while the last 15 are steady
    EXPECT_TRUE(t.trusted());
}

TEST(NtcTrustTest, AJumpResets)
{
    NtcTrust t = feedN(20, 12.0f);
    ASSERT_TRUE(t.trusted());
    t.feed(true, 15.5f);  // > 3.0 C from the last one
    EXPECT_FALSE(t.trusted());
    t = feedN(14, 15.5f, t);
    EXPECT_FALSE(t.trusted());  // the jump's reading was not counted: 14 of 15
    t.feed(true, 15.5f);
    EXPECT_TRUE(t.trusted());
    NtcTrust s = feedN(20, 12.0f);
    s.feed(true, 14.0f);  // 2.0 C is no jump: still trusted (spread 2.0)
    EXPECT_TRUE(s.trusted());
}

TEST(NtcTrustTest, AnInvalidReadingResets)
{
    NtcTrust t = feedN(20, 12.0f);
    t.feed(false, 0);
    EXPECT_FALSE(t.trusted());
    t = feedN(14, 12.0f, t);
    EXPECT_FALSE(t.trusted());
    t.feed(true, 12.0f);
    EXPECT_TRUE(t.trusted());
    t.feed(true, NAN);
    EXPECT_FALSE(t.trusted());
}

TEST(NtcTrustTest, SpreadOver2CNeverTrusts)
{
    NtcTrust t;
    for (int i = 0; i < 60; ++i)
        t.feed(true, (i % 2) ? 12.0f : 14.5f);  // 2.5 C swings, each step under the 3.0 C jump
    EXPECT_FALSE(t.trusted());
    NtcTrust ok;
    for (int i = 0; i < 15; ++i)
        ok.feed(true, (i % 2) ? 12.0f : 14.0f);  // exactly 2.0 C
    EXPECT_TRUE(ok.trusted());
    NtcTrust drift;
    for (int i = 0; i < 15; ++i)
        drift.feed(true, 10.0f + 0.25f * i);  // 3.5 C over the window
    EXPECT_FALSE(drift.trusted());
    for (int i = 0; i < 15; ++i)
        drift.feed(true, 14.0f);  // settles: the old readings leave the window
    EXPECT_TRUE(drift.trusted());
}

TEST(NtcTrustTest, OutOfRangeIsInvalid)
{
    for (float c : {-25.5f, 60.5f, 150.0f, -80.0f})
        EXPECT_FALSE(feedN(30, c).trusted()) << c;
    EXPECT_TRUE(feedN(15, -25.0f).trusted());
    EXPECT_TRUE(feedN(15, 60.0f).trusted());
    NtcTrust t = feedN(20, 12.0f);
    t.feed(true, 61.0f);
    EXPECT_FALSE(t.trusted());
    t.reset();
    EXPECT_FALSE(feedN(14, 12.0f, t).trusted());
}
