// Moon sessions (m23 t01): core/Moon's meter ladder, statistic, disc finder, refusals and frame drops. The scenes are
// 8-bit 1280x948 binned-mode frames binned by stackBinRow (cell 2), as hw/Session does.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <random>
#include <vector>

#include "core/Calib.hpp"
#include "core/Moon.hpp"
#include "core/Stack.hpp"

using namespace bridge;

namespace
{
constexpr int kW = kCalibW, kH = kCalibH, kBW = kW / 2, kBH = kH / 2;
constexpr CalibWin kWin = calibStarWin(2);

// ADU above black per sensor line at stored pixel (x, y); 0 = sky.
using Flux = std::function<double(int, int)>;

struct Scene
{
    std::vector<uint8_t> raw;
    std::vector<uint16_t> lum;
    int skyMax = 0;  // the brightest sky pixel (flux 0)
};

// The sensor: black 67 plus the flux x lines plus noise (sigma ~2 ADU), clipped to 8 bits, then binned 2x2.
Scene shoot(const Flux &f, int lines, uint32_t seed = 1)
{
    Scene s;
    s.raw.resize(static_cast<size_t>(kW) * kH);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x)
        {
            const double fl = f(x, y);
            const double n  = 2.0 * (u(rng) + u(rng) + u(rng));  // sum of 3 uniforms: sigma 2
            const int v     = static_cast<int>(std::lround(std::min(255.0, std::max(0.0, 67 + fl * lines + n))));
            s.raw[static_cast<size_t>(y) * kW + x] = static_cast<uint8_t>(v);
            if (fl == 0 && v > s.skyMax)
                s.skyMax = v;
        }
    s.lum.resize(static_cast<size_t>(kBW) * kBH);
    for (int y = 0; y < kBH; ++y)
        stackBinRow(&s.raw[static_cast<size_t>(2 * y) * kW], kW, kW, &s.lum[static_cast<size_t>(y) * kBW], 2);
    return s;
}

// The 256-bin histogram over the valid area (as hw/Session frameStats on a binned frame).
void histOf(const Scene &s, uint32_t hist[256])
{
    std::memset(hist, 0, 256 * sizeof(uint32_t));
    for (int y = kCalibValidY0; y < kH; ++y)
        for (int x = kCalibValidX0; x < kCalibValidX1; ++x)
            ++hist[s.raw[static_cast<size_t>(y) * kW + x]];
}

MoonDisc discOf(const std::vector<uint16_t> &lum)
{
    return moonDisc(lum.data(), kBW, kBH, kWin.x0, kWin.y0, kWin.x1, kWin.y1);
}

Flux disc(double cx, double cy, double r, double flux)
{
    return [=](int x, int y) {
        const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
        return dx * dx + dy * dy <= r * r ? flux : 0.0;
    };
}

// A textured disc (crater-like ripples) for the sharpness tests.
Flux texturedDisc(double cx, double cy, double r, double flux)
{
    return [=](int x, int y) {
        const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
        if (dx * dx + dy * dy > r * r)
            return 0.0;
        return flux * (1.0 + 0.35 * std::sin(x / 3.0) * std::sin(y / 4.0));
    };
}

// A 2-day crescent at the 25 mm scale (5"/stored px: the Moon's 31' is 372 px across), lit on the right, the
// terminator at cos(155 deg) of the radius, brightest at the limb; `peak` ADU per line at the limb.
Flux crescent(double peak)
{
    constexpr double cx = 640, cy = 480, r = 186, term = 0.906;
    return [=](int x, int y) {
        const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
        if (dx * dx + dy * dy > r * r)
            return 0.0;
        const double half = std::sqrt(r * r - dy * dy);  // the limb's x at this row
        const double t0   = term * half;                 // the terminator's x
        if (dx <= t0)
            return 0.0;
        const double t = (dx - t0) / (half - t0 + 1e-9);  // 0 at the terminator, 1 at the limb
        return peak * (0.5 + 0.5 * t);
    };
}

std::vector<uint16_t> boxBlur(const std::vector<uint16_t> &in)
{
    std::vector<uint16_t> out(in);
    for (int y = 1; y < kBH - 1; ++y)
        for (int x = 1; x < kBW - 1; ++x)
        {
            uint32_t s = 0;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i)
                    s += in[static_cast<size_t>(y + j) * kBW + x + i];
            out[static_cast<size_t>(y) * kBW + x] = static_cast<uint16_t>((s + 4) / 9);
        }
    return out;
}
}  // namespace

TEST(Moon, LadderSteps)
{
    MoonStep s = moonProbeNext(16, 250, 1, 0);  // clipped: a quarter
    EXPECT_EQ(s.lines, 4);
    EXPECT_FALSE(s.locked);
    s = moonProbeNext(16, 134, 1, 0);  // 16 x 133 / 67 = 31.8, down to 16: the same, locked
    EXPECT_EQ(s.lines, 16);
    EXPECT_TRUE(s.locked);
    s = moonProbeNext(16, 90, 1, 0);  // 92.5 -> 64
    EXPECT_EQ(s.lines, 64);
    EXPECT_FALSE(s.locked);
    s = moonProbeNext(16, 200, 1, 0);  // exactly on target: stays
    EXPECT_EQ(s.lines, 16);
    EXPECT_TRUE(s.locked);
    s = moonProbeNext(2, 255, 1, 0);  // a quarter of 2 is at least 1
    EXPECT_EQ(s.lines, 1);
    EXPECT_FALSE(s.locked);
    s = moonProbeNext(16, 67, 1, 0);  // at the black: the longest
    EXPECT_EQ(s.lines, kMoonLinesMax);
    EXPECT_FALSE(s.locked);
    s = moonProbeNext(256, 70, 2, 0);  // capped at 256: the same, locked
    EXPECT_EQ(s.lines, 256);
    EXPECT_TRUE(s.locked);
}

// The meter locks only an exposure it measured below clipping: never the step it would try next, never a clipped one.
TEST(Moon, LockOnlyMeasuredUnclipped)
{
    MoonStep s = moonProbeNext(64, 100, kMoonProbes, 16);  // the last probe asks 256 (257.9): its own 64 lines
    EXPECT_EQ(s.lines, 64);
    EXPECT_TRUE(s.locked);
    s = moonProbeNext(64, 250, kMoonProbes, 16);  // the last probe clipped: the last unclipped one before it
    EXPECT_EQ(s.lines, 16);
    EXPECT_TRUE(s.locked);
    s = moonProbeNext(64, 250, kMoonProbes, 0);  // every probe clipped: nothing to lock (0, refused nomoon)
    EXPECT_EQ(s.lines, 0);
    EXPECT_TRUE(s.locked);
    s = moonProbeNext(1, 252, 2, 0);  // 1 line still clipped: nothing to lock
    EXPECT_EQ(s.lines, 0);
    EXPECT_TRUE(s.locked);
    // the review's cycle 16 (100) -> 64 (clipped) -> 16 (100) -> 64 (clipped): 16, never the clipped 64
    int lines = 16, good = 0;
    const int stats[] = {100, 250, 100, 250};
    for (int p = 1; p <= kMoonProbes; ++p)
    {
        s = moonProbeNext(lines, stats[p - 1], p, good);
        if (stats[p - 1] < kAutoSatAdu)
            good = lines;
        if (s.locked)
            break;
        lines = s.lines;
    }
    EXPECT_TRUE(s.locked);
    EXPECT_EQ(s.lines, 16);
}

TEST(Moon, MeterStatistic)
{
    uint32_t h[256] = {};
    EXPECT_EQ(moonMeterStat(h), 0);
    h[67]  = 1000000;
    h[200] = 2000;
    EXPECT_EQ(moonMeterStat(h), 200);
    h[200] = 1999;
    EXPECT_EQ(moonMeterStat(h), 67);
    std::memset(h, 0, sizeof(h));
    h[67]  = 1000000;
    h[255] = 1500;
    h[180] = 600;
    h[120] = 5000;
    EXPECT_EQ(moonMeterStat(h), 180);
}

TEST(Moon, FullDisc)
{
    constexpr double cx = 640.6, cy = 470.3, r = 150;
    const Scene s       = shoot(disc(cx, cy, r, 8.0), 16);  // 128 ADU above black
    const MoonDisc d    = discOf(s.lum);
    ASSERT_TRUE(d.found);
    EXPECT_FALSE(d.edge);
    EXPECT_FALSE(d.big);
    // binned px i covers stored 2i..2i+1; this scene puts stored px x's centre at x + 0.5, so the cell's centre is at
    // 2i + 1 here (hw/Session moonStored: 2i + 0.5 with pixel centres at whole numbers, as core/Solve)
    EXPECT_NEAR(d.cx, (cx - 1.0) / 2, 0.5);
    EXPECT_NEAR(d.cy, (cy - 1.0) / 2, 0.5);
    const double area = M_PI * (r / 2) * (r / 2);
    EXPECT_NEAR(d.n, area, area * 0.02);
    EXPECT_GT(d.sharp, 0);
    EXPECT_EQ(moonRefusal(d), nullptr);
}

TEST(Moon, CrescentMetersInsideAndIsFound)
{
    const Flux f = crescent(2.0);
    int lines    = kMoonFirstLines;
    Scene last;
    int lastStat = 0, good = 0;
    MoonStep st{lines, false};
    for (int probe = 1; probe <= kMoonProbes && !st.locked; ++probe)
    {
        const Scene s = shoot(f, lines, static_cast<uint32_t>(probe));
        uint32_t h[256];
        histOf(s, h);
        const int stat = moonMeterStat(h);
        if (stat < kAutoSatAdu)
        {
            last     = s;
            lastStat = stat;
        }
        st    = moonProbeNext(lines, stat, probe, good);
        if (stat < kAutoSatAdu)
            good = lines;
        lines = st.lines;
    }
    EXPECT_TRUE(st.locked);
    EXPECT_EQ(st.lines, good);  // the lock is the last unclipped probe
    ASSERT_GT(lastStat, 0);
    EXPECT_LT(lastStat, kAutoSatAdu);   // locked below clipping
    EXPECT_GT(lastStat, last.skyMax);   // the statistic is on the crescent, not the sky
    EXPECT_GT(lastStat, kAutoBlackAdu + 60);
    const MoonDisc d = discOf(last.lum);
    EXPECT_TRUE(d.found) << d.n;
    EXPECT_GE(d.n, kMoonMinPx);
    EXPECT_EQ(moonRefusal(d), nullptr);
}

TEST(Moon, EdgeBigAndNothing)
{
    // touching the window's right edge (stored column 1243 is the last valid one)
    MoonDisc d = discOf(shoot(disc(kCalibValidX1 - 150, 480, 150, 8.0), 16).lum);
    EXPECT_TRUE(d.found);
    EXPECT_TRUE(d.edge);
    EXPECT_FALSE(d.big);
    EXPECT_STREQ(moonRefusal(d), "moonedge");

    // 840 of the window's 936 stored rows: over 85 %, clear of the edge
    d = discOf(shoot(disc(640, 486, 420, 8.0), 16).lum);
    EXPECT_TRUE(d.found);
    EXPECT_FALSE(d.edge);
    EXPECT_TRUE(d.big);
    EXPECT_STREQ(moonRefusal(d), "moonbig");

    // big and at the edge: big wins
    d = discOf(shoot(disc(640, 486, 462, 8.0), 16).lum);
    EXPECT_TRUE(d.edge);
    EXPECT_TRUE(d.big);
    EXPECT_STREQ(moonRefusal(d), "moonbig");

    // an empty sky
    d = discOf(shoot([](int, int) { return 0.0; }, 256).lum);
    EXPECT_FALSE(d.found);
    EXPECT_STREQ(moonRefusal(d), "nomoon");

    // cap on: black, noise and a few hot pixels
    Scene cap = shoot([](int, int) { return 0.0; }, 16, 7);
    for (int i = 0; i < 60; ++i)
    {
        const int x = 70 + (i * 977) % 1160, y = 20 + (i * 613) % 920;
        cap.raw[static_cast<size_t>(y) * kW + x] = 255;
        cap.lum[static_cast<size_t>(y / 2) * kBW + x / 2] += 188;
    }
    d = discOf(cap.lum);
    EXPECT_FALSE(d.found);
    EXPECT_STREQ(moonRefusal(d), "nomoon");
}

TEST(Moon, SharpnessFallsWithBlurAndIgnoresLevel)
{
    const Scene s       = shoot(texturedDisc(640, 480, 200, 3.75), 16);  // 60 +- 21 ADU
    const MoonDisc sharp = discOf(s.lum);
    const MoonDisc blur  = discOf(boxBlur(boxBlur(s.lum)));
    ASSERT_TRUE(sharp.found);
    ASSERT_TRUE(blur.found);
    EXPECT_LT(blur.sharp, sharp.sharp * 0.7f);

    const MoonDisc twice = discOf(shoot(texturedDisc(640, 480, 200, 3.75), 32, 3).lum);  // 120 +- 42 ADU
    ASSERT_TRUE(twice.found);
    EXPECT_NEAR(twice.sharp, sharp.sharp, sharp.sharp * 0.25f);
}

TEST(Moon, FrameSkip)
{
    MoonDisc ref{};
    ref.found = true;
    ref.cx    = 300;
    ref.cy    = 240;
    ref.n     = 10000;
    MoonDisc d = ref;
    EXPECT_EQ(moonFrameSkip(ref, d, kBW, kBH), nullptr);
    d.cx = ref.cx + kBW / 10.0f;  // a tenth of the frame: still kept
    d.n  = 12500;                 // +25 %: kept
    EXPECT_EQ(moonFrameSkip(ref, d, kBW, kBH), nullptr);
    d.cx = ref.cx + kBW / 10.0f + 0.5f;
    EXPECT_STREQ(moonFrameSkip(ref, d, kBW, kBH), "shift");
    d    = ref;
    d.cy = ref.cy - kBH / 10.0f - 0.5f;
    EXPECT_STREQ(moonFrameSkip(ref, d, kBW, kBH), "shift");
    d   = ref;
    d.n = 7400;
    EXPECT_STREQ(moonFrameSkip(ref, d, kBW, kBH), "size");
    d.n = 12600;
    EXPECT_STREQ(moonFrameSkip(ref, d, kBW, kBH), "size");
    d      = ref;
    d.edge = true;
    EXPECT_STREQ(moonFrameSkip(ref, d, kBW, kBH), "edge");
    d.found = false;
    EXPECT_STREQ(moonFrameSkip(ref, d, kBW, kBH), "nodisc");
}
