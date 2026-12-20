// The pointing model's shared formula (firmware/common/oafe_pointing): identity, round trip, pole clamp, shift cap,
// basis against delta, the side signs, and vectors from an independent Python twin (also for tools/pointing_diagrams).
#include <gtest/gtest.h>

#include <cmath>

#include "oafe_pointing.hpp"

using namespace oafe_pointing;

namespace
{
const Terms kReal = {{600, -900, 1200, -1500, 1800, -600}};  // 10-30', real-size errors

double skyErrArcsec(double ra1, double d1, double ra2, double d2)
{
    double dra = std::fmod(ra1 - ra2 + 540.0, 360.0) - 180.0;
    return std::hypot(dra * std::cos(d2 * M_PI / 180), d1 - d2) * 3600;
}
}  // namespace

TEST(OafePointing, ZeroTermsAreTheIdentityExactly)
{
    const Terms z = {};
    for (double ra : {0.0, 12.5, 179.99, 359.75})
        for (double d : {-89.0, -40.0, 0.0, 61.5, 90.0})
            for (int s : {1, -1})
            {
                double a, b;
                skyFromRaw(z, 123.4, ra, d, s, a, b);
                EXPECT_EQ(a, ra);
                EXPECT_EQ(b, d);
                rawFromSky(z, 123.4, ra, d, s, a, b);
                EXPECT_EQ(a, ra);
                EXPECT_EQ(b, d);
            }
}

TEST(OafePointing, RoundTripOnAGridBothSides)
{
    const double lst = 77.7;
    for (const Terms &t : {kReal, Terms{{1800, 1800, 1800, 1800, 1800, 1800}}})
        for (int hh = -12; hh <= 12; ++hh)
            for (int d = -84; d <= 84; d += 4)
                for (int s : {1, -1})
                {
                    const double ra = std::fmod(lst - hh * 15.0 + 360.0, 360.0);
                    double rr, rd, sr, sd;
                    rawFromSky(t, lst, ra, double(d), s, rr, rd);
                    skyFromRaw(t, lst, rr, rd, s, sr, sd);
                    ASSERT_LT(skyErrArcsec(sr, sd, ra, d), 0.5) << hh << " h, " << d << " deg, side " << s;
                }
}

TEST(OafePointing, FloatRoundTripForTheDrive)
{
    const float lst = 300.25f;
    for (int hh = -12; hh <= 12; ++hh)
        for (int d = -84; d <= 84; d += 6)
            for (int s : {1, -1})
            {
                const float ra = std::fmod(lst - hh * 15.0f + 360.0f, 360.0f);
                float rr, rd, sr, sd;
                rawFromSky(kReal, lst, ra, float(d), s, rr, rd);
                skyFromRaw(kReal, lst, rr, rd, s, sr, sd);
                ASSERT_LT(skyErrArcsec(sr, sd, ra, d), 1.0) << hh << " h, " << d << " deg, side " << s;
            }
}

TEST(OafePointing, PoleClampAt85)
{
    for (double h : {-150.0, 0.0, 37.0})
        for (int s : {1, -1})
        {
            const Shift<double> a = delta(kReal, h, 85.0, s), b = delta(kReal, h, 88.0, s);
            EXPECT_EQ(a.dHdeg, b.dHdeg);
            EXPECT_EQ(a.dDdeg, b.dDdeg);
            const Shift<double> c = delta(kReal, h, -85.0, s), e = delta(kReal, h, -89.9, s);
            EXPECT_EQ(c.dHdeg, e.dHdeg);
            EXPECT_EQ(c.dDdeg, e.dDdeg);
            EXPECT_EQ(basis(NP, 0, h, 85.0, s), basis(NP, 0, h, 89.0, s));
        }
}

TEST(OafePointing, ShiftCappedAt2Degrees)
{
    const Terms big = {{7200, 7200, 7200, 7200, 7200, 7200}};
    for (int hh = -12; hh <= 12; hh += 3)
        for (int d = -89; d <= 89; d += 7)
            for (int s : {1, -1})
            {
                const Shift<double> sh = delta(big, hh * 15.0, double(d), s);
                const double dc = std::fmin(85.0, std::fabs(d));
                EXPECT_LE(std::hypot(sh.dHdeg * std::cos(dc * M_PI / 180), sh.dDdeg), 2.0 + 1e-12);
            }
    const Shift<double> sh = delta(Terms{{7200, 7200, 0, 0, 0, 0}}, 0.0, 0.0, 1);  // 2.83 deg uncapped
    EXPECT_NEAR(sh.dHdeg, std::sqrt(2.0), 1e-12);
    EXPECT_NEAR(sh.dDdeg, std::sqrt(2.0), 1e-12);
    const Shift<double> bad = delta(Terms{{NAN, 0, 0, 0, 0, 0}}, 0.0, 0.0, 1);
    EXPECT_EQ(bad.dHdeg, 0.0);
    EXPECT_EQ(bad.dDdeg, 0.0);
}

TEST(OafePointing, BasisMatchesDeltaByFiniteDifferences)
{
    for (int hh = -11; hh <= 11; hh += 2)
        for (int d = -80; d <= 80; d += 10)
            for (int s : {1, -1})
                for (int k = 0; k < kTerms; ++k)
                {
                    Terms t = kReal;
                    const Shift<double> a = delta(t, hh * 15.0, double(d), s);
                    t.v[k] += 1;  // 1"
                    const Shift<double> b = delta(t, hh * 15.0, double(d), s);
                    const double cd = std::cos(d * M_PI / 180);
                    EXPECT_NEAR((b.dHdeg - a.dHdeg) * cd * 3600, basis(k, 0, hh * 15.0, double(d), s), 1e-6);
                    EXPECT_NEAR((b.dDdeg - a.dDdeg) * 3600, basis(k, 1, hh * 15.0, double(d), s), 1e-6);
                }
    EXPECT_EQ(basis(kTerms, 0, 0.0, 0.0, 1), 0.0);
    EXPECT_EQ(basis(IH, 2, 0.0, 0.0, 1), 0.0);
}

TEST(OafePointing, SideTermsFlipWithTheSide)
{
    for (int k = 0; k < kTerms; ++k)
    {
        Terms t = {};
        t.v[k]  = 900;
        const bool flips = k == CH || k == NP || k == ID;
        for (double h : {-100.0, 20.0})
            for (double d : {-50.0, 35.0})
            {
                const Shift<double> a = delta(t, h, d, 1), b = delta(t, h, d, -1);
                EXPECT_DOUBLE_EQ(b.dHdeg, flips ? -a.dHdeg : a.dHdeg) << k;
                EXPECT_DOUBLE_EQ(b.dDdeg, flips ? -a.dDdeg : a.dDdeg) << k;
            }
    }
}

// From an independent Python twin written in the sec/tan form (the design's formula as printed).
TEST(OafePointing, PythonTwinVectors)
{
    struct V
    {
        double h, d;
        int s;
        double dH, dD;
    };
    const V v[] = {
        {0, 0, 1, 0.500000000000, -0.416666666667},     {45, 30, 1, 0.038838706988, -0.014297739604},
        {-60, -40, -1, -0.529432634458, -0.266346035226}, {150, 70, -1, 1.297583627216, 0.644337567297},
        {-170, 84, 1, 4.351540836516, -0.172689463331},  {30, 88, 1, -6.673146233212, -0.144337567297},
        {100, -89, -1, -7.536762730364, 0.771345239451},
    };
    for (const V &x : v)
    {
        const Shift<double> sh = delta(kReal, x.h, x.d, x.s);
        EXPECT_NEAR(sh.dHdeg, x.dH, 1e-9) << x.h << " " << x.d;
        EXPECT_NEAR(sh.dDdeg, x.dD, 1e-9) << x.h << " " << x.d;
    }
}
