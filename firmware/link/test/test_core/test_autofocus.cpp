#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "core/Autofocus.hpp"

using namespace bridge;

namespace
{
constexpr int kW = 128, kH = 128;
constexpr float kHfdPerSigma = 2.5066f;  // 2 * sqrt(pi/2): twice a Gaussian's mean radius

struct Rng
{
    uint32_t s;
    float uni()
    {
        s = s * 1664525u + 1013904223u;
        return static_cast<float>(s >> 8) / 16777216.0f;
    }
    float gauss()  // Irwin-Hall, close enough for test noise
    {
        float a = 0;
        for (int i = 0; i < 12; ++i)
            a += uni();
        return a - 6;
    }
};

// A kW x kH frame: bg(x) + noise + every source's value at the pixel centre, rounded and clipped to 0..255.
template <class F>
std::vector<uint8_t> frame(F source, float noise = 0, uint32_t seed = 1, float bg = 20, float gradient = 0)
{
    std::vector<uint8_t> g(kW * kH);
    Rng rng{seed};
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x)
        {
            float v = bg + gradient * static_cast<float>(x) + source(static_cast<float>(x), static_cast<float>(y));
            if (noise > 0)
                v += noise * rng.gauss();
            v                = std::round(v);
            g[y * kW + x] = static_cast<uint8_t>(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    return g;
}

auto gaussian(float cx, float cy, float sigma, float amp)
{
    return [=](float x, float y) {
        const float d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
        return amp * std::exp(-d2 / (2 * sigma * sigma));
    };
}

// A defocused star: a ring of radius r (the obstruction's shadow inside), Gaussian cross-section.
auto donut(float cx, float cy, float r, float width, float amp)
{
    return [=](float x, float y) {
        const float d = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) - r;
        return amp * std::exp(-d * d / (2 * width * width));
    };
}

StarMeasure measure(std::vector<uint8_t> g)
{
    return measureStar(g.data(), kW, kH);
}
}  // namespace

// ---------------------------------------------------------------- HFD

TEST(AutofocusHfd, GaussianStarsAtKnownWidths)
{
    float last = 0;
    for (float sigma : {1.2f, 2.0f, 3.0f, 5.0f, 8.0f})
    {
        const StarMeasure m = measure(frame(gaussian(64.3f, 61.6f, sigma, 180)));
        ASSERT_TRUE(m.found) << sigma;
        EXPECT_FALSE(m.saturated);
        EXPECT_NEAR(m.hfd, kHfdPerSigma * sigma, 0.1f * kHfdPerSigma * sigma) << sigma;
        EXPECT_NEAR(m.x, 64.3f, 0.25f);
        EXPECT_NEAR(m.y, 61.6f, 0.25f);
        EXPECT_NEAR(m.bg, 20, 1.5f) << sigma;  // the widest star's faint wings reach the ring
        EXPECT_GT(m.hfd, last);  // grows with the width
        last = m.hfd;
    }
}

TEST(AutofocusHfd, GaussianWithNoise)
{
    for (uint32_t seed = 1; seed <= 5; ++seed)
    {
        const StarMeasure m = measure(frame(gaussian(60, 70, 2.5f, 120), 3, seed));
        ASSERT_TRUE(m.found) << seed;
        EXPECT_NEAR(m.hfd, kHfdPerSigma * 2.5f, 0.15f * kHfdPerSigma * 2.5f) << seed;
        EXPECT_NEAR(m.x, 60, 0.5f);
        EXPECT_NEAR(m.y, 70, 0.5f);
        EXPECT_NEAR(m.noise, 3, 1);
    }
}

TEST(AutofocusHfd, HotPixelsAreNotTheStar)
{
    auto g    = frame(gaussian(64, 64, 2, 60), 2);
    g[30 * kW + 20]  = 255;  // hot pixels brighter than the star's peak
    g[100 * kW + 101] = 255;
    g[66 * kW + 70]  = 255;  // one beside the star, inside its aperture
    const StarMeasure m = measure(g);
    ASSERT_TRUE(m.found);
    EXPECT_NEAR(m.x, 64, 0.5f);
    EXPECT_NEAR(m.y, 64, 0.5f);
    EXPECT_NEAR(m.hfd, kHfdPerSigma * 2, 0.15f * kHfdPerSigma * 2);
    EXPECT_FALSE(m.saturated);  // the hot pixel was flattened first
}

TEST(AutofocusHfd, HotPixelAloneIsNoStar)
{
    auto g          = frame([](float, float) { return 0.0f; }, 2);
    g[64 * kW + 64] = 255;
    EXPECT_FALSE(measure(g).found);
}

TEST(AutofocusHfd, NoiseAloneIsNoStar)
{
    EXPECT_FALSE(measure(frame([](float, float) { return 0.0f; }, 3)).found);
    EXPECT_FALSE(measure(frame([](float, float) { return 0.0f; })).found);  // flat
}

TEST(AutofocusHfd, DefocusedDonut)
{
    const StarMeasure m = measure(frame(donut(62.5f, 66, 12, 1.5f, 60), 2));
    ASSERT_TRUE(m.found);
    EXPECT_NEAR(m.x, 62.5f, 1);
    EXPECT_NEAR(m.y, 66, 1);
    EXPECT_NEAR(m.hfd, 24, 2.4f);  // twice the ring radius
    const StarMeasure focused = measure(frame(gaussian(62.5f, 66, 1.5f, 200), 2));
    ASSERT_TRUE(focused.found);
    EXPECT_GT(m.hfd, 4 * focused.hfd);
}

TEST(AutofocusHfd, WideDonutWithSpiderVanes)
{
    auto ring = donut(64, 63, 24, 2, 40);
    auto vanes = [&](float x, float y) {
        return std::fabs(x - 64) < 1 || std::fabs(y - 63) < 1 ? 0.0f : ring(x, y);  // a Newtonian's cross shadow
    };
    for (uint32_t seed = 1; seed <= 3; ++seed)
    {
        const StarMeasure m = measure(frame(vanes, 2, seed));
        ASSERT_TRUE(m.found) << seed;
        EXPECT_NEAR(m.x, 64, 1.5f);
        EXPECT_NEAR(m.y, 63, 1.5f);
        EXPECT_NEAR(m.hfd, 48, 4.8f);
    }
}

TEST(AutofocusHfd, Saturation)
{
    EXPECT_TRUE(measure(frame(gaussian(64, 64, 2, 400))).saturated);  // clipped at 255
    EXPECT_FALSE(measure(frame(gaussian(64, 64, 2, 200))).saturated);
}

TEST(AutofocusHfd, LocalBackgroundOnAGradient)
{
    // 10 at the left edge to about 60 at the right: the crop's median is not the background at the star.
    const StarMeasure m = measure(frame(gaussian(100, 64, 2.5f, 120), 1, 3, 10, 0.4f));
    ASSERT_TRUE(m.found);
    EXPECT_NEAR(m.bg, 10 + 0.4f * 100, 2);
    EXPECT_NEAR(m.hfd, kHfdPerSigma * 2.5f, 0.12f * kHfdPerSigma * 2.5f);
}

TEST(AutofocusHfd, StarOnTheCropEdgeIsNoStar)
{
    EXPECT_FALSE(measure(frame(gaussian(3, 64, 2, 150))).found);
}

TEST(AutofocusHfd, BrightestOfTwoStars)
{
    auto both = [](float x, float y) { return gaussian(40, 40, 2, 80)(x, y) + gaussian(90, 85, 2.5f, 160)(x, y); };
    const StarMeasure m = measure(frame(both, 2));
    ASSERT_TRUE(m.found);
    EXPECT_NEAR(m.x, 90, 0.5f);
    EXPECT_NEAR(m.y, 85, 0.5f);
}

TEST(AutofocusHfd, TooSmallOrNull)
{
    uint8_t g[8 * 8] = {};
    EXPECT_FALSE(measureStar(g, 8, 8).found);
    EXPECT_FALSE(measureStar(nullptr, 64, 64).found);
}

// ---------------------------------------------------------------- curve fit

namespace
{
float hyperbola(int32_t x, double c, double minHfd, double b)
{
    const double u = (x - c) / b;
    return static_cast<float>(minHfd * std::sqrt(1 + u * u));
}

std::vector<AfSample> sweep(int32_t first, int32_t step, int count, double c, float noise = 0, uint32_t seed = 1)
{
    std::vector<AfSample> s;
    Rng rng{seed};
    for (int i = 0; i < count; ++i)
    {
        const int32_t p = first + i * step;
        s.push_back({p, hyperbola(p, c, 3, 400) * (1 + noise * rng.gauss()), false});
    }
    return s;
}
}  // namespace

TEST(AutofocusFit, ExactHyperbola)
{
    const auto s       = sweep(48000, 200, 21, 50123);
    const AfResult r   = afFit(s.data(), static_cast<int>(s.size()));
    ASSERT_EQ(r.fit, AfFit::Ok);
    EXPECT_NEAR(r.best, 50123, 5);
}

TEST(AutofocusFit, NoisyHyperbola)
{
    for (uint32_t seed = 1; seed <= 10; ++seed)
    {
        const auto s     = sweep(48000, 200, 21, 49870, 0.03f, seed);
        const AfResult r = afFit(s.data(), static_cast<int>(s.size()));
        ASSERT_EQ(r.fit, AfFit::Ok) << seed;
        EXPECT_NEAR(r.best, 49870, 100) << seed;  // half a step
    }
}

TEST(AutofocusFit, MinimumAtAnEnd)
{
    const auto s = sweep(48000, 200, 11, 47000);  // still falling at the top end... rising: focus below the sweep
    EXPECT_EQ(afFit(s.data(), static_cast<int>(s.size())).fit, AfFit::NoMinimum);
    const auto t = sweep(48000, 200, 11, 53000);
    EXPECT_EQ(afFit(t.data(), static_cast<int>(t.size())).fit, AfFit::NoMinimum);
}

TEST(AutofocusFit, FlatCurve)
{
    std::vector<AfSample> s;
    Rng rng{7};
    for (int i = 0; i < 11; ++i)
        s.push_back({1000 + 100 * i, 5.0f + 0.05f * rng.gauss(), false});
    s[5].hfd = 4.9f;  // a minimum inside, but the ends are not 10 % over it
    EXPECT_EQ(afFit(s.data(), static_cast<int>(s.size())).fit, AfFit::NoMinimum);
}

TEST(AutofocusFit, SaturatedNearTheMinimum)
{
    auto s = sweep(48000, 200, 21, 50000);
    s[10].saturated = true;
    EXPECT_EQ(afFit(s.data(), static_cast<int>(s.size())).fit, AfFit::Saturated);
    s[10].saturated = false;
    s[0].saturated  = true;  // far out of the fit window: ignored
    EXPECT_EQ(afFit(s.data(), static_cast<int>(s.size())).fit, AfFit::Ok);
}

TEST(AutofocusFit, TooFewSamples)
{
    const auto s = sweep(48000, 200, 21, 50000);
    EXPECT_EQ(afFit(s.data(), 2).fit, AfFit::NoStar);
    EXPECT_EQ(afFit(nullptr, 0).fit, AfFit::NoStar);
    EXPECT_STREQ(afFitError(AfFit::NoStar), "nostar");
    EXPECT_STREQ(afFitError(AfFit::Saturated), "saturated");
    EXPECT_STREQ(afFitError(AfFit::NoMinimum), "nominimum");
}

TEST(AutofocusFit, SharpVWithFewNearPoints)
{
    // Steep V: only the minimum and one neighbour each side are within the span; three points still fit.
    std::vector<AfSample> s;
    for (int i = 0; i < 9; ++i)
    {
        const int32_t p = 1000 + 500 * i;
        s.push_back({p, hyperbola(p, 3100, 2, 60), false});
    }
    const AfResult r = afFit(s.data(), static_cast<int>(s.size()));
    ASSERT_EQ(r.fit, AfFit::Ok);
    EXPECT_NEAR(r.best, 3100, 250);
}

// The whole chain on synthetic frames: star width from a hyperbola, measured, fitted.
TEST(AutofocusFit, EndToEndOnSyntheticFrames)
{
    const double focus = 20345;
    std::vector<AfSample> s;
    for (int i = 0; i < 15; ++i)
    {
        const int32_t p     = 19000 + 200 * i;
        const float hfd     = hyperbola(p, focus, 3.5, 300);
        const float sigma   = hfd / kHfdPerSigma;
        const float amp     = 2000 / (sigma * sigma);  // same flux, dimmer when wide
        auto g              = frame(gaussian(63.4f, 64.7f, sigma, amp > 230 ? 230 : amp), 2, 100 + i);
        const StarMeasure m = measureStar(g.data(), kW, kH);
        ASSERT_TRUE(m.found) << p;
        s.push_back({p, m.hfd, m.saturated});
    }
    const AfResult r = afFit(s.data(), static_cast<int>(s.size()));
    ASSERT_EQ(r.fit, AfFit::Ok);
    EXPECT_NEAR(r.best, focus, 100);
}

// ---------------------------------------------------------------- plan

TEST(AutofocusPlan, CentredOnThePosition)
{
    AfPlan p{};
    ASSERT_TRUE(afPlan(50000, 2000, 200, 100000, p));
    EXPECT_EQ(p.first, 49000);
    EXPECT_EQ(p.step, 200);
    EXPECT_EQ(p.count, 11);
}

TEST(AutofocusPlan, ClampedToTheTravel)
{
    AfPlan p{};
    ASSERT_TRUE(afPlan(300, 2000, 200, 100000, p));  // 0 .. 1300
    EXPECT_EQ(p.first, 0);
    EXPECT_EQ(p.count, 7);
    ASSERT_TRUE(afPlan(99900, 2000, 200, 100000, p));  // 98900 .. 100000
    EXPECT_EQ(p.first, 98900);
    EXPECT_EQ(p.count, 6);
    EXPECT_LE(p.first + (p.count - 1) * p.step, 100000);
}

TEST(AutofocusPlan, SampleCountBounds)
{
    AfPlan p{};
    EXPECT_FALSE(afPlan(0, 400, 200, 100000, p));        // 0 .. 200: 2 positions
    EXPECT_FALSE(afPlan(50000, 10000, 100, 100000, p));  // 101 positions
    EXPECT_TRUE(afPlan(50000, 4000, 100, 100000, p));    // 41
    EXPECT_EQ(p.count, cfg::kAfMaxSamples);
    EXPECT_TRUE(afPlan(50000, 800, 200, 100000, p));  // 5
    EXPECT_EQ(p.count, cfg::kAfMinSamples);
    EXPECT_FALSE(afPlan(50000, 0, 200, 100000, p));
    EXPECT_FALSE(afPlan(50000, 1000, 0, 100000, p));
}

TEST(AutofocusPlan, Approach)
{
    EXPECT_EQ(afApproach(1000), 1000 - cfg::kAfBacklash);
    EXPECT_EQ(afApproach(cfg::kAfBacklash / 2), 0);
    EXPECT_EQ(afApproach(0), 0);
    EXPECT_EQ(afApproach(1000, 50), 1000 - cfg::kAfBacklash);  // a smaller backlash keeps the margin
    EXPECT_EQ(afApproach(1000, cfg::kAfBacklash + 100), 900 - cfg::kAfBacklash);
    EXPECT_EQ(afApproach(100, cfg::kAfBacklash + 100), 0);
}

// ---------------------------------------------------------------- API

namespace
{
AfRequest parse(const char *s)
{
    return parseAfPost(s, std::strlen(s));
}
}  // namespace

TEST(AutofocusApi, ParseStartAndStop)
{
    AfRequest r = parse("{\"start\":true,\"range\":2000,\"step\":200}");
    EXPECT_EQ(r.op, AfOp::Start);
    EXPECT_EQ(r.range, 2000);
    EXPECT_EQ(r.step, 200);
    EXPECT_EQ(parse("{\"stop\":true}").op, AfOp::Stop);
    EXPECT_EQ(parse("{\"range\":2000,\"step\":200,\"start\":true,\"x\":1}").op, AfOp::Start);  // order, extra keys
}

// v0.20: range and step may be left out (Auto), "lease" with start.
TEST(AutofocusApi, ParseAutoAndLease)
{
    AfRequest r = parse("{\"start\":true}");
    EXPECT_EQ(r.op, AfOp::Start);
    EXPECT_EQ(r.range, 0);
    EXPECT_EQ(r.step, 0);
    EXPECT_FALSE(r.lease);
    r = parse("{\"start\":true,\"range\":2000,\"lease\":true}");
    EXPECT_EQ(r.op, AfOp::Start);
    EXPECT_EQ(r.range, 2000);
    EXPECT_EQ(r.step, 0);
    EXPECT_TRUE(r.lease);
    r = parse("{\"start\":true,\"step\":150}");
    EXPECT_EQ(r.range, 0);
    EXPECT_EQ(r.step, 150);
    EXPECT_EQ(parse("{\"stop\":true,\"lease\":true}").op, AfOp::Bad);
    EXPECT_EQ(parse("{\"start\":true,\"lease\":1}").op, AfOp::Bad);
}

TEST(AutofocusApi, AutoRangeAndStepFromTheFocalRatio)
{
    int32_t range = 0, step = 0;
    // f/9.2 (76/700), 819.2 half steps per mm: CFZ 4.88 x 0.55 um x 84.8 = 228 um, step 2 CFZ = 373 half steps.
    afAutoFill(700.0 / 76, 819.2, 100000, range, step);
    EXPECT_EQ(step, 373);
    EXPECT_EQ(range, 373 * 14);
    AfPlan p{};
    EXPECT_TRUE(afPlan(50000, range, step, 100000, p));
    EXPECT_EQ(p.count, 15);
    // f/5: a finer step; a short travel caps the range.
    range = step = 0;
    afAutoFill(5, 819.2, 100000, range, step);
    EXPECT_EQ(step, 110);
    EXPECT_EQ(range, 1540);
    range = step = 0;
    afAutoFill(9.2, 819.2, 3000, range, step);
    EXPECT_EQ(range, 3000);
    // Very fast optics: at least kAfAutoMinStep.
    range = step = 0;
    afAutoFill(1, 100, 100000, range, step);
    EXPECT_EQ(step, cfg::kAfAutoMinStep);
    // No optics or no focus scale: the fixed values.
    range = step = 0;
    afAutoFill(0, 819.2, 100000, range, step);
    EXPECT_EQ(range, cfg::kAfAutoRange);
    EXPECT_EQ(step, cfg::kAfAutoStep);
    range = step = 0;
    afAutoFill(9.2, 0, 100000, range, step);
    EXPECT_EQ(step, cfg::kAfAutoStep);
    // A typed value stays; the other follows from it.
    range = 2800;
    step  = 0;
    afAutoFill(9.2, 819.2, 100000, range, step);
    EXPECT_EQ(range, 2800);
    EXPECT_EQ(step, 200);
    range = 0;
    step  = 100;
    afAutoFill(9.2, 819.2, 100000, range, step);
    EXPECT_EQ(step, 100);
    EXPECT_EQ(range, 1400);
    range = 2000;
    step  = 300;
    afAutoFill(9.2, 819.2, 100000, range, step);
    EXPECT_EQ(range, 2000);
    EXPECT_EQ(step, 300);
}

TEST(AutofocusApi, ParseRejects)
{
    for (const char *s : {"{}", "{\"stop\":false}", "{\"start\":false,\"range\":2000,\"step\":200}",
                          "{\"start\":true,\"stop\":true,\"range\":2000,\"step\":200}", "{\"start\":true,\"range\":200,\"step\":300}",
                          "{\"start\":true,\"range\":0,\"step\":0}", "{\"start\":true,\"range\":2000,\"step\":-5}",
                          "{\"start\":true,\"range\":100001,\"step\":5000}", "{\"start\":true,\"range\":2000.5,\"step\":200}",
                          "{\"start\":true,\"range\":\"2000\",\"step\":200}", "{\"start\":1,\"range\":2000,\"step\":200}",
                          "[1]", "{\"start\":true,\"range\":2000,\"step\":200"})
        EXPECT_EQ(parse(s).op, AfOp::Bad) << s;
}

TEST(AutofocusApi, StatusJson)
{
    char out[512];
    AfStatus s{AfState::Idle, nullptr, 0, false, 0, nullptr};
    ASSERT_TRUE(afStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, "{\"state\":\"idle\",\"samples\":[],\"best\":null}");

    const AfSample samples[] = {{49000, 12.344f, false}, {49200, 8.5f, true}};
    s                        = {AfState::Running, samples, 2, false, 0, nullptr};
    ASSERT_TRUE(afStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, "{\"state\":\"running\",\"samples\":[[49000,12.34],[49200,8.50]],\"best\":null}");

    s = {AfState::Done, samples, 2, true, 49150, nullptr};
    ASSERT_TRUE(afStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, "{\"state\":\"done\",\"samples\":[[49000,12.34],[49200,8.50]],\"best\":49150}");

    s = {AfState::Failed, samples, 1, false, 0, "nominimum"};
    ASSERT_TRUE(afStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, "{\"state\":\"failed\",\"samples\":[[49000,12.34]],\"best\":null,\"error\":\"nominimum\"}");

    EXPECT_FALSE(afStatusJson(s, out, 20));
    EXPECT_FALSE(afStatusJson(s, out, std::strlen("{\"state\":\"failed\",\"samples\":[[49000,12.34]],\"best\":null,"
                                                 "\"error\":\"nominimum\"}")));  // no room for the NUL
}

TEST(AutofocusApi, StatusJsonFitsTheLargestSweep)
{
    std::vector<AfSample> s(cfg::kAfMaxSamples, AfSample{cfg::kFocusMaxSteps, 999.99f, false});
    char out[1024];
    const AfStatus st{AfState::Failed, s.data(), cfg::kAfMaxSamples, true, cfg::kFocusMaxSteps, "interrupted"};
    EXPECT_TRUE(afStatusJson(st, out, sizeof(out)));
}
