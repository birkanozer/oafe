// core/Stack's colour JPEG pipeline (StackLook) against tools/stack_jpeg_proto.py on a made-up image: the numbers in
// stack_look_fixture.inc come from stack_look_fixture.py (the same image, the prototype's own functions).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "core/Stack.hpp"

namespace
{
using namespace bridge;
#include "stack_look_fixture.inc"

uint32_t lcg(uint32_t s) { return (s * 1103515245u + 12345u) & 0x7fffffffu; }

// stack_look_fixture.py image(), the same integer arithmetic (1/256 ADU), as float ADU.
std::vector<float> stackLookImage()
{
    const int W = kFixW, H = kFixH;
    const int64_t phaseOff[4] = {0, 2 * 256, -256, 64};
    std::vector<int64_t> v(static_cast<size_t>(W) * H);
    uint32_t s = 1;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            int64_t n = 0;
            for (int i = 0; i < 4; ++i)
            {
                s = lcg(s);
                n += (s >> 16) & 0xFFF;
            }
            s              = lcg(s);
            const bool hot = (s >> 8) % 500 == 0;
            int64_t val    = -3 * 256 + phaseOff[(y & 1) * 2 + (x & 1)] + x * 2 + y * 3 +
                          ((x - 208) * (x - 208) + (y - 150) * (y - 150)) / 64;
            val += n / 8;
            if (hot)
                val += (20 + s % 60) * 256;
            v[static_cast<size_t>(y) * W + x] = val;
        }
    const int64_t k[7] = {1, 6, 15, 20, 15, 6, 1};
    for (int i = 0; i < 40; ++i)
    {
        s              = lcg(s);
        const int sx   = 4 + static_cast<int>(s % (W - 8));
        s              = lcg(s);
        const int sy   = 4 + static_cast<int>(s % (H - 8));
        s              = lcg(s);
        const int64_t amp = 256 * (i == 0 ? 255 : 10 + static_cast<int64_t>(s % 120));
        for (int j = 0; j < 7; ++j)
            for (int c = 0; c < 7; ++c)
            {
                const int y = sy - 3 + j, x = sx - 3 + c, ph = (y & 1) * 2 + (x & 1);
                const int64_t cf = (ph == 1 && i % 2 == 0) || (ph == 2 && i % 2 == 1) ? 5 : 4;
                v[static_cast<size_t>(y) * W + x] += amp * cf * k[j] * k[c] / (400 * 4);
            }
    }
    for (const auto &p : {std::pair<int, int>{100, 100}, {102, 100}, {200, 150}, {201, 150}})
        v[static_cast<size_t>(p.second) * W + p.first] += 50 * 256;
    std::vector<float> out(v.size());
    for (size_t i = 0; i < v.size(); ++i)
        out[i] = static_cast<float>(std::min<int64_t>(v[i], 255 * 256)) / 256.0f;
    return out;
}

struct Img
{
    std::vector<float> px;
    int w;
    int calls = 0;
    int asked = -1;  // the reader contract: never more than 31 rows below the largest asked
    bool ok   = true;
};
const float *rowOf(void *c, int y)
{
    auto &m = *static_cast<Img *>(c);
    ++m.calls;
    if (y > m.asked)
        m.asked = y;
    if (m.asked - y > 31)
        m.ok = false;
    return m.px.data() + static_cast<size_t>(y) * m.w;
}
struct Out
{
    std::vector<uint8_t> rgb;
};
bool bandOf(void *c, const uint8_t *rgb, int rows)
{
    auto &o = *static_cast<Out *>(c);
    o.rgb.insert(o.rgb.end(), rgb, rgb + static_cast<size_t>(rows) * kFixW * 3);
    return true;
}

// The prototype's 8-bit output at every kFixStep-th pixel against ours: the largest and the mean difference.
void compareRgb(const std::vector<uint8_t> &got, const uint8_t *want, size_t nWant, int maxDiff, double meanDiff)
{
    ASSERT_EQ(got.size(), static_cast<size_t>(kFixW) * kFixH * 3);
    size_t i = 0, n = 0;
    int worst  = 0;
    double sum = 0;
    for (int y = 0; y < kFixH; y += kFixStep)
        for (int x = 0; x < kFixW; x += kFixStep)
            for (int c = 0; c < 3; ++c, ++i, ++n)
            {
                ASSERT_LT(i, nWant);
                const int d = std::abs(got[(static_cast<size_t>(y) * kFixW + x) * 3 + c] - want[i]);
                worst       = std::max(worst, d);
                sum += d;
            }
    EXPECT_EQ(i, nWant);
    EXPECT_LE(worst, maxDiff);
    EXPECT_LT(sum / n, meanDiff);
}

constexpr size_t kCanary = 64;
struct LookRun
{
    StackLook l;
    std::vector<uint32_t> mem;
    size_t words = 0;
    Img img;
    Out out;
};
void begin(LookRun &r, std::vector<float> px, int x0 = 0, int y0 = 0, int x1 = kFixW, int y1 = kFixH)
{
    r.img.px = std::move(px);
    r.img.w  = kFixW;
    r.words = stackLookWords(kFixW, x0, y0, x1, y1);
    r.mem.assign(r.words + kCanary, 0xA5A5A5A5u);  // a canary after the block: no pass writes past it
    ASSERT_TRUE(stackLookBegin(r.l, kFixW, kFixH, x0, y0, x1, y1, r.mem.data()));
}
bool canaryIntact(const LookRun &r)
{
    for (size_t i = r.words; i < r.words + kCanary; ++i)
        if (r.mem[i] != 0xA5A5A5A5u)
            return false;
    return true;
}
}  // namespace

TEST(StackLookTest, BeginRefusesBadWindows)
{
    StackLook l;
    std::vector<uint32_t> mem(stackLookWords(64, 0, 0, 64, 64));
    EXPECT_FALSE(stackLookBegin(l, 64, 64, 1, 0, 64, 64, mem.data()));   // odd
    EXPECT_FALSE(stackLookBegin(l, 64, 64, 0, 0, 66, 64, mem.data()));   // outside
    EXPECT_FALSE(stackLookBegin(l, 64, 64, 10, 0, 10, 64, mem.data()));  // empty
    EXPECT_FALSE(stackLookBegin(l, 64, 64, 0, 0, 64, 64, nullptr));
    EXPECT_TRUE(stackLookBegin(l, 64, 64, 0, 0, 64, 64, mem.data()));
}

// t01: the stretch measured on the full image (no hot fix, no background model): the prototype's numbers.
TEST(StackLookTest, StretchOnTheFullImage)
{
    LookRun r;
    begin(r, stackLookImage());
    ASSERT_TRUE(stackLookStats(r.l, rowOf, &r.img));
    for (int c = 0; c < 3; ++c)
        EXPECT_NEAR(r.l.median[c], kFix1Med[c], 0.02f) << c;
    EXPECT_NEAR(r.l.sigma, kFix1Sigma, 1e-3f);
    EXPECT_NEAR(r.l.white, kFix1White, 0.1f);
    EXPECT_NEAR(r.l.st.m, kFix1M, 5e-4f);
    EXPECT_FLOAT_EQ(r.l.st.lo, -2.8f * r.l.sigma);
    r.img.asked = -1;  // a new pass starts at the top
    ASSERT_TRUE(stackLookRows(r.l, rowOf, &r.img, bandOf, &r.out));
    EXPECT_TRUE(r.img.ok);
    compareRgb(r.out.rgb, kFix1Rgb, sizeof(kFix1Rgb), 1, 0.05);
}

// The window: a junk border never moves the numbers.
TEST(StackLookTest, BorderOutsideTheWindowIgnored)
{
    std::vector<float> a = stackLookImage(), b = a;
    const int x0 = 16, y0 = 10, x1 = kFixW - 16;
    for (int y = 0; y < kFixH; ++y)
        for (int x = 0; x < kFixW; ++x)
            if (x < x0 - 1 || x > x1 || y < y0 - 1)  // the demosaic of the window's edge reads one pixel out
            {
                a[static_cast<size_t>(y) * kFixW + x] = 250.0f;
                b[static_cast<size_t>(y) * kFixW + x] = -40.0f + static_cast<float>((x * 7 + y * 3) % 90);
            }
    LookRun ra, rb;
    begin(ra, a, x0, y0, x1, kFixH);
    begin(rb, b, x0, y0, x1, kFixH);
    ASSERT_TRUE(stackLookStats(ra.l, rowOf, &ra.img));
    ASSERT_TRUE(stackLookStats(rb.l, rowOf, &rb.img));
    for (int c = 0; c < 3; ++c)
        EXPECT_FLOAT_EQ(ra.l.median[c], rb.l.median[c]);
    EXPECT_FLOAT_EQ(ra.l.sigma, rb.l.sigma);
    EXPECT_FLOAT_EQ(ra.l.st.hi, rb.l.st.hi);
    EXPECT_FLOAT_EQ(ra.l.st.m, rb.l.st.m);
}

// Gains scale the luminance and its stretch alike: equal gains give the same picture; red's gain lifts red.
TEST(StackLookTest, WhiteBalanceGains)
{
    LookRun one, two, red;
    begin(one, stackLookImage());
    begin(two, stackLookImage());
    begin(red, stackLookImage());
    two.l.gain[0] = two.l.gain[1] = two.l.gain[2] = 2;
    red.l.gain[0]                                 = 1.5f;
    for (LookRun *r : {&one, &two, &red})
    {
        ASSERT_TRUE(stackLookStats(r->l, rowOf, &r->img));
        ASSERT_TRUE(stackLookRows(r->l, rowOf, &r->img, bandOf, &r->out));
    }
    EXPECT_NEAR(two.l.sigma, 2 * one.l.sigma, 1e-3f);
    EXPECT_NEAR(two.l.median[0], one.l.median[0], 1e-6f);  // measured before the gains
    double dOne = 0, dRed = 0;
    int worst = 0;
    for (size_t i = 0; i < one.out.rgb.size(); ++i)
    {
        worst = std::max(worst, std::abs(one.out.rgb[i] - two.out.rgb[i]));
        if (i % 3 == 0)
            dOne += one.out.rgb[i], dRed += red.out.rgb[i];
    }
    EXPECT_LE(worst, 2);
    EXPECT_GT(dRed, dOne);
}

TEST(StackLookTest, ReaderFailureAborts)
{
    LookRun r;
    begin(r, stackLookImage());
    EXPECT_FALSE(stackLookStats(r.l, [](void *, int) -> const float * { return nullptr; }, nullptr));
}

namespace
{
void feed(LookRun &r, int chunk)
{
    for (int y = 0; y < kFixH; y += chunk)
        stackLookAdd(r.l, r.img.px.data() + static_cast<size_t>(y) * kFixW, std::min(chunk, kFixH - y));
    stackLookEnd(r.l);
}
}  // namespace

// t02: the background model (48 px cell medians per phase, interpolated) subtracted: the prototype's numbers.
TEST(StackLookTest, BackgroundModel)
{
    LookRun r;
    begin(r, stackLookImage());
    ASSERT_EQ(r.l.gw, 4);  // 208 plane columns: 4 whole cells, stretched over the rest
    ASSERT_EQ(r.l.gh, 3);
    feed(r, 37);
    ASSERT_TRUE(r.l.bg);
    r.l.hot = false;  // the model alone (t02's stage of the prototype)
    ASSERT_EQ(sizeof(kFix2Cells) / sizeof(float), 4u * 3 * 4);
    for (size_t i = 0; i < 48; ++i)
        EXPECT_NEAR(r.l.grid[i], kFix2Cells[i], 1.0f / 128 + 1e-4f) << i;  // stored as ADU x 64
    ASSERT_TRUE(stackLookStats(r.l, rowOf, &r.img));
    for (int c = 0; c < 3; ++c)
        EXPECT_NEAR(r.l.median[c], kFix2Med[c], 0.02f) << c;
    EXPECT_NEAR(r.l.sigma, kFix2Sigma, 0.01f);
    EXPECT_NEAR(r.l.white, kFix2White, 0.1f);
    EXPECT_NEAR(r.l.st.m, kFix2M, 2e-3f);
    r.img.asked = -1;
    ASSERT_TRUE(stackLookRows(r.l, rowOf, &r.img, bandOf, &r.out));
    EXPECT_TRUE(r.img.ok);
    compareRgb(r.out.rgb, kFix2Rgb, sizeof(kFix2Rgb), 1, 0.05);
}

// Rows pushed one at a time or all at once give the same model; rows missing leave it off.
TEST(StackLookTest, BackgroundChunksAndMissingRows)
{
    LookRun a, b, c;
    begin(a, stackLookImage());
    begin(b, stackLookImage());
    begin(c, stackLookImage());
    feed(a, 1);
    feed(b, kFixH);
    for (int i = 0; i < 48; ++i)
        EXPECT_EQ(a.l.grid[i], b.l.grid[i]);
    stackLookAdd(c.l, c.img.px.data(), kFixH - 1);
    stackLookEnd(c.l);
    EXPECT_FALSE(c.l.bg);
    EXPECT_FALSE(c.l.hot);
}

// t03: the whole prototype: hot pixels fixed, background subtracted, full-size luminance with smoothed colour.
TEST(StackLookTest, WholePipeline)
{
    LookRun r;
    begin(r, stackLookImage());
    feed(r, 64);
    ASSERT_TRUE(r.l.hot);
    for (int p = 0; p < 4; ++p)
        EXPECT_NEAR(r.l.hotSigma[p], kFix3Hot[p], 0.01f) << p;
    for (size_t i = 0; i < 48; ++i)  // taken before the fix: the t02 cells; the prototype's after it differ a little
    {
        EXPECT_NEAR(r.l.grid[i], kFix2Cells[i], 1.0f / 128 + 1e-4f) << i;
        EXPECT_NEAR(r.l.grid[i], kFix3Cells[i], 0.02f) << i;
    }
    ASSERT_TRUE(stackLookStats(r.l, rowOf, &r.img));
    for (int c = 0; c < 3; ++c)
        EXPECT_NEAR(r.l.median[c], kFix3Med[c], 0.02f) << c;
    EXPECT_NEAR(r.l.sigma, kFix3Sigma, 0.01f);
    EXPECT_NEAR(r.l.white, kFix3White, 0.1f);
    EXPECT_NEAR(r.l.st.m, kFix3M, 2e-3f);
    r.img.asked = -1;
    r.img.calls = 0;
    ASSERT_TRUE(stackLookRows(r.l, rowOf, &r.img, bandOf, &r.out));
    EXPECT_TRUE(r.img.ok);
    EXPECT_EQ(r.img.calls, 3 * kFixH);  // each row computed once: asked as itself and as two rows' neighbour
    EXPECT_EQ(static_cast<int>(r.l.hotFixed), kFix3Fixed);
    compareRgb(r.out.rgb, kFix3Rgb, sizeof(kFix3Rgb), 1, 0.05);
    EXPECT_TRUE(canaryIntact(r));
}

// A window not at the origin (and not whole cells) through every pass: the prototype on the crop it covers. Inside the
// window's edges our neighbours are the frame's real pixels where the crop reflects, so the numbers differ a little and
// the output is compared 8 pixels in from the window's edges.
TEST(StackLookTest, WindowAgainstThePrototypeOnItsCrop)
{
    const int x0 = kFix4Win[0], y0 = kFix4Win[1], x1 = kFix4Win[2], y1 = kFix4Win[3];
    LookRun r;
    begin(r, stackLookImage(), x0, y0, x1, y1);
    ASSERT_EQ(r.l.gw, 3);
    ASSERT_EQ(r.l.gh, 3);
    feed(r, 50);
    ASSERT_TRUE(r.l.hot && r.l.bg);
    for (int p = 0; p < 4; ++p)
        EXPECT_NEAR(r.l.hotSigma[p], kFix4Hot[p], 0.02f) << p;
    ASSERT_EQ(sizeof(kFix4Cells) / sizeof(float), 36u);
    for (size_t i = 0; i < 36; ++i)
        EXPECT_NEAR(r.l.grid[i], kFix4Cells[i], 0.03f) << i;
    ASSERT_TRUE(stackLookStats(r.l, rowOf, &r.img));
    for (int c = 0; c < 3; ++c)
        EXPECT_NEAR(r.l.median[c], kFix4Med[c], 0.03f) << c;
    EXPECT_NEAR(r.l.sigma, kFix4Sigma, 0.02f);
    EXPECT_NEAR(r.l.white, kFix4White, 0.3f);
    EXPECT_NEAR(r.l.st.m, kFix4M, 3e-3f);
    r.img.asked = -1;
    ASSERT_TRUE(stackLookRows(r.l, rowOf, &r.img, bandOf, &r.out));
    EXPECT_TRUE(canaryIntact(r));
    const int cw = x1 - x0, ch = y1 - y0;
    size_t i = 0, n = 0;
    int worst = 0;
    double sum = 0;
    for (int cy = 0; cy < ch; cy += kFixStep)
        for (int cx = 0; cx < cw; cx += kFixStep)
            for (int c = 0; c < 3; ++c, ++i)
            {
                if (cx < 8 || cy < 8 || cx >= cw - 8 || cy >= ch - 8)
                    continue;
                const int d = std::abs(r.out.rgb[(static_cast<size_t>(y0 + cy) * kFixW + x0 + cx) * 3 + c] - kFix4Rgb[i]);
                worst       = std::max(worst, d);
                sum += d;
                ++n;
            }
    EXPECT_EQ(i, sizeof(kFix4Rgb));
    EXPECT_LE(worst, 2);
    EXPECT_LT(sum / n, 0.1);
}

// NaN in the stack (a value the reader did not clean) reads as 0 in every pass: the same result as a row of zeros.
TEST(StackLookTest, NaNRowReadsAsZero)
{
    std::vector<float> a = stackLookImage(), b = a;
    for (int x = 0; x < kFixW; ++x)
    {
        a[static_cast<size_t>(120) * kFixW + x] = std::nanf("");
        b[static_cast<size_t>(120) * kFixW + x] = 0;
    }
    LookRun ra, rb;
    begin(ra, a);
    begin(rb, b);
    for (LookRun *r : {&ra, &rb})
    {
        feed(*r, 40);
        ASSERT_TRUE(stackLookStats(r->l, rowOf, &r->img));
        r->img.asked = -1;
        ASSERT_TRUE(stackLookRows(r->l, rowOf, &r->img, bandOf, &r->out));
    }
    for (int p = 0; p < 4; ++p)
        EXPECT_FLOAT_EQ(ra.l.hotSigma[p], rb.l.hotSigma[p]);
    for (int i = 0; i < 48; ++i)
        EXPECT_FLOAT_EQ(ra.l.grid[i], rb.l.grid[i]);
    EXPECT_FLOAT_EQ(ra.l.sigma, rb.l.sigma);
    EXPECT_FLOAT_EQ(ra.l.white, rb.l.white);
    EXPECT_EQ(ra.out.rgb, rb.out.rgb);
}

// A frame of the smallest size and a window under one cell (gw == 0): the hot fix runs, no background model, every
// pass completes inside its block. Under 8 x 8 is refused.
TEST(StackLookTest, SmallFrameAndNoWholeCell)
{
    StackLook l;
    std::vector<uint32_t> tiny(stackLookWords(6, 0, 0, 6, 6) + 64);
    EXPECT_FALSE(stackLookBegin(l, 6, 6, 0, 0, 6, 6, tiny.data()));
    for (const int side : {8, 40})
    {
        Img img;
        img.w = side;
        img.px.resize(static_cast<size_t>(side) * side);
        for (size_t i = 0; i < img.px.size(); ++i)
            img.px[i] = static_cast<float>((i * 7919) % 97) / 10 + (i % 211 == 5 ? 80 : 0);
        std::vector<uint32_t> mem(stackLookWords(side, 0, 0, side, side) + kCanary, 0xA5A5A5A5u);
        ASSERT_TRUE(stackLookBegin(l, side, side, 0, 0, side, side, mem.data())) << side;
        EXPECT_EQ(l.gw, 0);
        stackLookAdd(l, img.px.data(), side);
        stackLookEnd(l);
        EXPECT_TRUE(l.hot);
        EXPECT_FALSE(l.bg);
        ASSERT_TRUE(stackLookStats(l, rowOf, &img));
        int bands = 0;
        ASSERT_TRUE(stackLookRows(l, rowOf, &img, [](void *c, const uint8_t *, int) { return ++*static_cast<int *>(c) > 0; },
                                  &bands));
        EXPECT_EQ(bands, (side + kLookBand - 1) / kLookBand);
        for (size_t i = mem.size() - kCanary; i < mem.size(); ++i)
            ASSERT_EQ(mem[i], 0xA5A5A5A5u) << side;
    }
}

TEST(StackLookTest, WordsCoverEveryPass)
{
    // The binned frame with the sensor's valid area (core/Calib): 12 x 9 cells per phase.
    const size_t words = stackLookWords(1280, 64, 12, 1244, 948);
    EXPECT_EQ(stackLookCellsX(64, 1244), 12);
    EXPECT_EQ(stackLookCellsX(12, 948), 9);
    EXPECT_LT(words * 4, 320u * 1024);  // the push pass's cell rows are the largest part
}

// No model (a dark run, or a light stack with no master: raw ADU, the ~67 ADU black plus the sky): medians up to the
// raw 255 are measured, not clamped. The t01 image lifted by 140 ADU gives t01's numbers lifted by 140.
TEST(StackLookTest, RawLevelsWithoutAModel)
{
    std::vector<float> a = stackLookImage();
    for (float &v : a)
        v += 140;
    LookRun r;
    begin(r, a);
    ASSERT_TRUE(stackLookStats(r.l, rowOf, &r.img));
    for (int c = 0; c < 3; ++c)
        EXPECT_NEAR(r.l.median[c], kFix1Med[c] + 140, 0.02f) << c;
    EXPECT_NEAR(r.l.sigma, kFix1Sigma, 1e-3f);
    EXPECT_NEAR(r.l.white, kFix1White, 0.1f);
}

// m23 t03: the Moon look. A bright disc on a noisy sky takes up to half the window and more, so the sky level is a low
// percentile and the black sits 3 sigma above it; white is the 99.99 % point and the curve is linear.
namespace
{
constexpr int kMW = 320, kMH = 240, kMcx = 160, kMcy = 120, kMr = 70;
std::vector<float> moonImage()
{
    std::vector<float> v(static_cast<size_t>(kMW) * kMH);
    uint32_t s = 7;
    for (int y = 0; y < kMH; ++y)
        for (int x = 0; x < kMW; ++x)
        {
            float n = 0;
            for (int i = 0; i < 4; ++i)
            {
                s = lcg(s);
                n += static_cast<float>((s >> 16) & 0xFFF) / 4096.0f;
            }
            float val = 68.0f + (n - 2.0f) * 2.5f;  // sky: ~68 ADU, noise sigma ~ 1.4
            const int dx = x - kMcx, dy = y - kMcy;
            if (dx * dx + dy * dy <= kMr * kMr)  // a ramp from 90 to 250 ADU left to right
                val += 22.0f + 160.0f * static_cast<float>(dx + kMr) / (2 * kMr);
            v[static_cast<size_t>(y) * kMW + x] = val;
        }
    return v;
}
}  // namespace

TEST(StackLookTest, MoonLookKeepsTheSkyBlackAndTheDiscMonotonic)
{
    Img img;
    img.px = moonImage();
    img.w  = kMW;
    std::vector<uint32_t> mem(stackLookWords(kMW, 0, 0, kMW, kMH));
    StackLook l;
    ASSERT_TRUE(stackLookBegin(l, kMW, kMH, 0, 0, kMW, kMH, mem.data()));
    l.moon = true;  // as a dark: no stackLookAdd / stackLookEnd
    ASSERT_TRUE(stackLookStats(l, rowOf, &img));
    EXPECT_FLOAT_EQ(l.st.m, 0.5f);
    EXPECT_GT(l.st.lo, 0.0f);  // black above the sky's mean
    img.asked = -1;
    struct Rgb
    {
        std::vector<uint8_t> v;
    } o;
    ASSERT_TRUE(stackLookRows(l, rowOf, &img, [](void *c, const uint8_t *rgb, int rows) {
                    auto &r = *static_cast<Rgb *>(c);
                    r.v.insert(r.v.end(), rgb, rgb + static_cast<size_t>(rows) * kMW * 3);
                    return true;
                }, &o));
    ASSERT_EQ(o.v.size(), static_cast<size_t>(kMW) * kMH * 3);
    int skyMax = 0, discMax = 0;
    double colSum[kMW] = {};
    int colN[kMW]      = {};
    for (int y = 0; y < kMH; ++y)
        for (int x = 0; x < kMW; ++x)
        {
            const int dx = x - kMcx, dy = y - kMcy, d2 = dx * dx + dy * dy;
            const uint8_t *p = &o.v[(static_cast<size_t>(y) * kMW + x) * 3];
            const int g = (p[0] + p[1] + p[2]) / 3;
            if (d2 > (kMr + 10) * (kMr + 10))
                skyMax = std::max(skyMax, static_cast<int>(*std::max_element(p, p + 3)));
            if (d2 <= (kMr - 3) * (kMr - 3))
            {
                discMax = std::max(discMax, static_cast<int>(*std::max_element(p, p + 3)));
                colSum[x] += g;
                ++colN[x];
            }
        }
    EXPECT_LE(skyMax, 5);
    EXPECT_GE(discMax, 240);
    // The output rises with the disc's brightness: the mean grey of columns 10 px apart never falls.
    double prev = -1;
    for (int x = kMcx - kMr + 8; x < kMcx + kMr - 8; x += 10)
    {
        double s = 0;
        int n    = 0;
        for (int k = x; k < x + 10; ++k)
            s += colSum[k], n += colN[k];
        ASSERT_GT(n, 0);
        EXPECT_GE(s / n, prev) << x;
        prev = s / n;
    }
}
