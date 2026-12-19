#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <vector>

#include "core/Photometry.hpp"
#include "core/SunMoon.hpp"

using namespace bridge;

namespace
{
struct Rng
{
    uint32_t s;
    float uni()
    {
        s = s * 1664525u + 1013904223u;
        return static_cast<float>(s >> 8) / 16777216.0f;
    }
    float gauss()  // Irwin-Hall
    {
        float a = 0;
        for (int i = 0; i < 12; ++i)
            a += uni();
        return a - 6;
    }
};

// A synthetic light frame in the pipeline's order: sky + Moffat stars (pixel-integrated) + dark current per stored
// pixel, Poisson and read noise, the bias, rounded and clipped to 8 bits; a cell with a pixel at kPhotSatAdu is NaN;
// then the master (bias + dark) subtracted, or not, and the four pixels summed into the luminance cell.
struct Sim
{
    int w = 320, h = 240;
    float t = 10, zp = 15.5f, sqm = 18.5f, scale = 5, colour = 0;
    float bias = 67, dark = 1, ePerAdu = 5, read = 1, fwhm = 0.8f, beta = 3, jitter = 0.4f;
    bool darkSub = true;
    uint32_t seed = 7;
};

struct Truth
{
    float x, y, vt, bv;
};

std::vector<Truth> field(Rng &r, int n, float vtLo, float vtHi, float bvLo, float bvHi, int w, int h, float margin = 16)
{
    std::vector<Truth> v;
    for (int i = 0; i < n; ++i)
        v.push_back({margin + r.uni() * (w - 1 - 2 * margin), margin + r.uni() * (h - 1 - 2 * margin),
                     vtLo + r.uni() * (vtHi - vtLo), bvLo + r.uni() * (bvHi - bvLo)});
    return v;
}

std::vector<float> render(const Sim &s, const std::vector<Truth> &stars)
{
    std::vector<float> sig(static_cast<size_t>(s.w) * s.h,
                           s.t * s.scale * s.scale * std::pow(10.0f, -0.4f * (s.sqm - s.zp)));
    const float alpha = s.fwhm / (2 * std::sqrt(std::pow(2.0f, 1 / s.beta) - 1));
    constexpr int kSub = 5, kR = 12;
    std::vector<float> psf((2 * kR + 1) * (2 * kR + 1));
    for (const Truth &st : stars)
    {
        const float flux = s.t * std::pow(10.0f, -0.4f * (st.vt - s.zp - s.colour * st.bv));
        const int cx = static_cast<int>(std::lround(st.x)), cy = static_cast<int>(std::lround(st.y));
        double sum = 0;
        for (int j = -kR; j <= kR; ++j)
            for (int i = -kR; i <= kR; ++i)
            {
                float a = 0;
                for (int sj = 0; sj < kSub; ++sj)
                    for (int si = 0; si < kSub; ++si)
                    {
                        const float dx = cx + i - 0.5f + (si + 0.5f) / kSub - st.x;
                        const float dy = cy + j - 0.5f + (sj + 0.5f) / kSub - st.y;
                        a += std::pow(1 + (dx * dx + dy * dy) / (alpha * alpha), -s.beta);
                    }
                psf[(j + kR) * (2 * kR + 1) + i + kR] = a;
                sum += a;
            }
        for (int j = -kR; j <= kR; ++j)
            for (int i = -kR; i <= kR; ++i)
            {
                const int x = cx + i, y = cy + j;
                if (x >= 0 && y >= 0 && x < s.w && y < s.h)
                    sig[static_cast<size_t>(y) * s.w + x] +=
                        static_cast<float>(flux * psf[(j + kR) * (2 * kR + 1) + i + kR] / sum);
            }
    }
    Rng r{s.seed};
    const float wts[4] = {0.9f, 1.1f, 1.1f, 0.9f};  // the CFA's colours (sum 4)
    std::vector<float> lum(sig.size());
    for (size_t c = 0; c < sig.size(); ++c)
    {
        float sum = 0;
        bool sat  = false;
        for (float wt : wts)
        {
            const float e   = sig[c] * wt / 4 + s.dark;
            const float raw = std::fmin(255.0f, std::fmax(0.0f, std::round(s.bias + e +
                                                                           r.gauss() * std::sqrt(s.read * s.read +
                                                                                                 e / s.ePerAdu))));
            sat |= raw >= kPhotSatAdu;
            sum += raw - (s.darkSub ? s.bias + s.dark : 0);
        }
        lum[c] = sat ? NAN : sum;
    }
    return lum;
}

struct Shot
{
    std::vector<float> lum;
    std::vector<PhotStar> cat;
    PhotIn in;
};

// The catalog positions as a solve gives them: the true ones off by up to `jitter` cells.
Shot setup(const Sim &s, const std::vector<Truth> &stars)
{
    Shot run;
    run.lum = render(s, stars);
    Rng r{s.seed + 99};
    for (const Truth &t : stars)
        run.cat.push_back({t.x + (r.uni() * 2 - 1) * s.jitter, t.y + (r.uni() * 2 - 1) * s.jitter, t.vt, t.bv});
    run.in = PhotIn{run.lum.data(), s.w, s.h, s.t, s.scale, s.darkSub, run.cat.data(),
                    static_cast<int>(run.cat.size()), 0, 0, 0, false};
    return run;
}
}  // namespace

TEST(Photometry, test_zp_and_sqm_within_005)
{
    Sim s;
    Rng r{1};
    Shot run           = setup(s, field(r, 60, 9.0f, 12.0f, 0.0f, 0.0f, s.w, s.h));
    const PhotResult p = photMeasure(run.in);
    ASSERT_TRUE(p.ok) << p.reason;
    EXPECT_NEAR(p.zp, s.zp, 0.05);
    EXPECT_NEAR(p.sqm, s.sqm, 0.05);
    EXPECT_GE(p.nStars, 15);
    EXPECT_LT(p.rms, 0.1);
    EXPECT_FALSE(p.flags & kSkyFloor);
    EXPECT_EQ(p.flags, 0);
    EXPECT_STREQ(p.reason, "");
    EXPECT_EQ(p.colourTerm, 0);

    // Wide wings (Moffat beta 2): still a sane zero point; the ~2 % beyond the aperture's reach stays lost.
    Sim wide = s;
    wide.beta = 2;
    Rng r2{11};
    Shot w2            = setup(wide, field(r2, 60, 9.0f, 12.0f, 0.0f, 0.0f, s.w, s.h));
    const PhotResult q = photMeasure(w2.in);
    ASSERT_TRUE(q.ok) << q.reason;
    EXPECT_NEAR(q.zp, s.zp, 0.08);
    EXPECT_NEAR(q.sqm, s.sqm, 0.08);

    // Moon and twilight flags from the clock and the site (Greenwich; altitudes from app/astro.js).
    run.in.hasSite = true;
    run.in.latDeg  = 51.4769;
    run.in.jd      = 2460301.375;  // Sun -45.9, Moon +53.6
    EXPECT_EQ(photMeasure(run.in).flags, kSkyMoon);
    run.in.jd = 2460301.77083;  // Sun -13.5, Moon -15.1
    EXPECT_EQ(photMeasure(run.in).flags, kSkyTwilight);
    run.in.jd = 0;  // no clock: no flags
    EXPECT_EQ(photMeasure(run.in).flags, 0);
}

TEST(Photometry, test_forced_at_catalog_positions)
{
    // More than kPhotMaxStars catalog stars, the brightest (all the finder would keep) saturated.
    Sim s;
    Rng r{2};
    auto stars = field(r, 80, 6.5f, 9.5f, 0, 0, s.w, s.h);
    auto faint = field(r, 40, 10.5f, 12.0f, 0, 0, s.w, s.h);
    stars.insert(stars.end(), faint.begin(), faint.end());
    Shot run           = setup(s, stars);
    const PhotResult p = photMeasure(run.in);
    ASSERT_TRUE(p.ok) << p.reason;
    EXPECT_GE(p.nStars, kPhotMinStars);
    EXPECT_LE(p.nStars, 40);
    EXPECT_NEAR(p.zp, s.zp, 0.05);
    EXPECT_NEAR(p.sqm, s.sqm, 0.05);
}

TEST(Photometry, test_fewstars)
{
    Sim s;
    Rng r{3};
    Shot run      = setup(s, field(r, 6, 10.5f, 11.5f, 0, 0, s.w, s.h));
    PhotResult p = photMeasure(run.in);
    EXPECT_FALSE(p.ok);
    EXPECT_STREQ(p.reason, "fewstars");
    EXPECT_TRUE(std::isnan(p.zp));
    EXPECT_TRUE(std::isnan(p.sqm));

    run.in.nStars = 0;
    p             = photMeasure(run.in);
    EXPECT_FALSE(p.ok);
    EXPECT_STREQ(p.reason, "nocat");

    // Only stars outside the frame or fainter than the catalog: nothing to measure either.
    PhotStar out[2] = {{-5, 10, 10, NAN}, {50, 50, 13, NAN}};
    run.in.stars    = out;
    run.in.nStars   = 2;
    EXPECT_STREQ(photMeasure(run.in).reason, "nocat");
}

TEST(Photometry, test_saturated_and_edge_dropped)
{
    Sim s;
    Rng r{4};
    auto stars = field(r, 14, 10.5f, 11.5f, 0, 0, s.w, s.h, 20);
    auto sat   = field(r, 10, 7.0f, 8.0f, 0, 0, s.w, s.h, 20);
    stars.insert(stars.end(), sat.begin(), sat.end());
    for (int i = 0; i < 10; ++i)  // on the edges: their aperture leaves the frame
        stars.push_back({i % 2 ? 1.0f : s.w - 2.0f, 30.0f + 18 * i, 10.5f + 0.05f * i, 0});
    Shot run           = setup(s, stars);
    const PhotResult p = photMeasure(run.in);
    ASSERT_TRUE(p.ok) << p.reason;
    EXPECT_GE(p.nStars, kPhotMinStars);
    EXPECT_LE(p.nStars, 14);
    EXPECT_NEAR(p.zp, s.zp, 0.05);
}

TEST(Photometry, test_no_dark_no_sqm)
{
    Sim s;
    s.darkSub = false;  // the 4 x bias pedestal and the dark current stay in
    Rng r{5};
    Shot run           = setup(s, field(r, 60, 9.0f, 12.0f, 0, 0, s.w, s.h));
    const PhotResult p = photMeasure(run.in);
    ASSERT_TRUE(p.ok);
    EXPECT_NEAR(p.zp, s.zp, 0.05);  // the annulus takes the local level
    EXPECT_TRUE(std::isnan(p.sqm));
    EXPECT_TRUE(p.flags & kSkyNoDark);
    EXPECT_STREQ(p.reason, "nodark");
}

TEST(Photometry, test_floor_dark_site)
{
    Sim s;
    s.sqm = 22;  // 0.6 ADU per cell in 10 s: under 3 x the 0.4 ADU dark allowance
    Rng r{6};
    auto stars = field(r, 60, 9.0f, 12.0f, 0, 0, s.w, s.h);
    Shot run    = setup(s, stars);
    PhotResult p = photMeasure(run.in);
    ASSERT_TRUE(p.ok);
    EXPECT_TRUE(p.flags & kSkyFloor);
    EXPECT_TRUE(p.flags & kSkyFloor);
    EXPECT_STREQ(p.reason, "");
    EXPECT_LT(p.sqm, s.sqm + 0.05);  // a lower bound: at least this dark
    EXPECT_GT(p.sqm, 20.5);

    s.sqm = 30;  // no sky at all: still a finite bound
    run   = setup(s, stars);
    p     = photMeasure(run.in);
    ASSERT_TRUE(p.ok);
    EXPECT_TRUE(p.flags & kSkyFloor);
    EXPECT_TRUE(std::isfinite(p.sqm));
    EXPECT_LT(p.sqm, 23);
}

TEST(Photometry, test_colour_term_fixed_unless_spread)
{
    Sim s;
    s.colour = 0.15f;
    Rng r{8};
    Shot run      = setup(s, field(r, 40, 10.0f, 12.0f, -0.2f, 1.6f, s.w, s.h));
    PhotResult p = photMeasure(run.in);
    ASSERT_TRUE(p.ok);
    EXPECT_NEAR(p.colourTerm, 0.15, 0.06);
    EXPECT_NEAR(p.zp, s.zp, 0.05);

    run = setup(s, field(r, 40, 10.0f, 12.0f, 0.5f, 0.8f, s.w, s.h));  // span 0.3: fixed
    p   = photMeasure(run.in);
    ASSERT_TRUE(p.ok);
    EXPECT_EQ(p.colourTerm, 0);

    run = setup(s, field(r, 14, 10.5f, 11.5f, -0.2f, 1.6f, s.w, s.h));  // under 15 stars: fixed
    p   = photMeasure(run.in);
    ASSERT_TRUE(p.ok);
    EXPECT_EQ(p.colourTerm, 0);
}

TEST(Photometry, test_sun_moon_alt_known_dates)
{
    // Independent anchor: the June solstice Sun at Greenwich's noon stands at 90 - lat + 23.44.
    EXPECT_NEAR(sunAltDeg(2460483.0, 51.4769, 0), 90 - 51.4769 + 23.44, 0.3);
    // References from app/astro.js (sun(), body("moon") topocentric, altAz).
    struct Case
    {
        double jd, lat, lon, sun, moon;
    } cases[] = {
        {2460666.41667, 51.4769, 0, -53.889, -8.939},   // 2024-12-21 22:00 UTC
        {2460748.79028, -33.9, 18.4, 26.461, -27.324},  // 2025-03-14 06:58 UTC
        {2461394.33333, 40, -74, 13.102, 23.247},       // 2026-12-19 20:00 UTC
        {2460926.25, 28.3, -16.5, 16.770, -17.895},     // 2025-09-07 18:00 UTC
        {2460301.375, 51.4769, 0, -45.860, 53.619},
        {2460301.77083, 51.4769, 0, -13.507, -15.146},
    };
    for (const Case &c : cases)
    {
        EXPECT_NEAR(sunAltDeg(c.jd, c.lat, c.lon), c.sun, 0.1) << c.jd;
        EXPECT_NEAR(moonAltDeg(c.jd, c.lat, c.lon), c.moon, 0.5) << c.jd;
    }
}
