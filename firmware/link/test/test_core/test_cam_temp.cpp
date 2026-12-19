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
