#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <set>
#include <vector>

#include "core/Calib.hpp"
#include "core/Fits.hpp"
#include "core/MemBudget.hpp"
#include "core/Stack.hpp"

using namespace bridge;

// The reference formulas (plans/archive/camera/reference/calib.py) written the plain way: full frame, every pixel,
// std::nth_element medians, a summed-area box mean. Synthetic 1280x948 BGGR frames.
namespace
{
constexpr int W = kCalibW, H = kCalibH;
constexpr float kBias = 67;

struct Rng
{
    std::mt19937 g;
    explicit Rng(uint32_t seed) : g(seed) {}
    double u() { return (g() + 0.5) / 4294967296.0; }
    double n()  // Box-Muller: the same numbers on every standard library
    {
        const double a = u(), b = u();
        return std::sqrt(-2 * std::log(a)) * std::cos(6.283185307179586 * b);
    }
};

double medianRef(std::vector<double> v)
{
    if (v.empty())
        return 0;
    const size_t h = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + h, v.end());
    const double hi = v[h];
    return v.size() & 1 ? hi : 0.5 * (hi + *std::max_element(v.begin(), v.begin() + h));
}
double madRef(const std::vector<double> &v)
{
    const double m = medianRef(v);
    std::vector<double> d(v.size());
    for (size_t i = 0; i < v.size(); ++i)
        d[i] = std::fabs(v[i] - m);
    return 1.4826 * medianRef(d);
}
double percentileRef(std::vector<double> v, double q)  // np.percentile, linear
{
    std::sort(v.begin(), v.end());
    const double r = q * (v.size() - 1);
    const size_t i = static_cast<size_t>(r);
    return i + 1 < v.size() ? v[i] + (r - i) * (v[i + 1] - v[i]) : v[i];
}

std::vector<uint8_t> toBits(const std::vector<bool> &b)
{
    std::vector<uint8_t> o((b.size() + 7) / 8, 0);
    for (size_t i = 0; i < b.size(); ++i)
        if (b[i])
            o[i >> 3] |= static_cast<uint8_t>(1u << (i & 7));
    return o;
}
std::vector<bool> fromBits(const std::vector<uint8_t> &b, size_t n)
{
    std::vector<bool> o(n);
    for (size_t i = 0; i < n; ++i)
        o[i] = calibBit(b.data(), i);
    return o;
}

// highpass(a, free): per plane, a minus the masked 15x15 box mean, scipy "reflect" edges.
std::vector<double> hpRef(const std::vector<double> &a, const std::vector<bool> &f, int w, int h)
{
    std::vector<double> out(a.size());
    auto rb = [](int q, int n) { return q < 0 ? -q - 1 : q >= n ? 2 * n - q - 1 : q; };
    for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx)
        {
            const int pw = (w - dx + 1) / 2, ph = (h - dy + 1) / 2, ew = pw + 15, eh = ph + 15;
            std::vector<double> sa((ew + 1) * (eh + 1), 0), sf((ew + 1) * (eh + 1), 0);
            for (int j = 0; j < eh; ++j)
                for (int i = 0; i < ew; ++i)
                {
                    const size_t p = static_cast<size_t>(2 * rb(j - 7, ph) + dy) * w + 2 * rb(i - 7, pw) + dx;
                    const double fv = f[p] ? 1 : 0;
                    const size_t c = (j + 1) * (ew + 1) + i + 1;
                    sa[c] = a[p] * fv + sa[c - 1] + sa[c - ew - 1] - sa[c - ew - 2];
                    sf[c] = fv + sf[c - 1] + sf[c - ew - 1] - sf[c - ew - 2];
                }
            auto box = [&](const std::vector<double> &s, int i, int j) {
                return s[(j + 15) * (ew + 1) + i + 15] - s[j * (ew + 1) + i + 15] - s[(j + 15) * (ew + 1) + i] +
                       s[j * (ew + 1) + i];
            };
            for (int j = 0; j < ph; ++j)
                for (int i = 0; i < pw; ++i)
                {
                    const size_t p = static_cast<size_t>(2 * j + dy) * w + 2 * i + dx;
                    out[p] = a[p] - box(sa, i, j) / std::max(box(sf, i, j), 1e-3);
                }
        }
    return out;
}

// Reference fit_k over the given hp values.
double fitRef(const std::vector<double> &x, const std::vector<double> &y)
{
    std::vector<bool> sel(x.size(), true);
    double k = 0;
    for (int it = 0; it < 3; ++it)
    {
        double sxy = 0, sxx = 0;
        for (size_t i = 0; i < x.size(); ++i)
            if (sel[i])
                sxy += x[i] * y[i], sxx += x[i] * x[i];
        k = sxy / sxx;
        std::vector<double> r;
        for (size_t i = 0; i < x.size(); ++i)
            if (sel[i])
                r.push_back(y[i] - k * x[i]);
        const double s = madRef(r);
        for (size_t i = 0; i < x.size(); ++i)
            sel[i] = std::fabs(y[i] - k * x[i]) < 4 * std::max(s, 0.3);
    }
    return k;
}

// repair_at, nb_values, same_colour_nb, repair_frame and prot_rule transcribed from calib.py / common.py: full frame,
// straight loops, doubles, nothing shared with Calib.cpp.
int padRef(int i, int n) { return i < 0 ? -i : i >= n ? 2 * n - 2 - i : i; }                // np.pad "reflect"
int nbvRef(int i, int c, int st, int n) { return i < 0 ? c + st : i >= n ? c - st : i; }  // nb_values

std::vector<double> repairAtRef(const std::vector<double> &a, const std::vector<bool> &mask, int w, int h)
{
    std::vector<double> out = a;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            if (!mask[static_cast<size_t>(y) * w + x])
                continue;
            std::vector<double> v;
            for (int dy = -2; dy <= 2; dy += 2)
                for (int dx = -2; dx <= 2; dx += 2)
                    if (dy || dx)
                    {
                        const size_t q = static_cast<size_t>(nbvRef(y + dy, y, 2, h)) * w + nbvRef(x + dx, x, 2, w);
                        if (!mask[q])
                            v.push_back(a[q]);
                    }
            if (!v.empty())
                out[static_cast<size_t>(y) * w + x] = medianRef(v);
        }
    return out;
}

std::vector<double> repairFrameRef(const std::vector<double> &C, const std::vector<uint8_t> &L,
                                   const std::vector<uint32_t> &top, double s, int w, int h, int &nBad)
{
    std::vector<bool> bad(C.size(), false);
    nBad = 0;
    for (uint32_t p : top)
    {
        const int x = static_cast<int>(p % w), y = static_cast<int>(p / w);
        std::vector<double> v;
        for (int dy = -2; dy <= 2; dy += 2)
            for (int dx = -2; dx <= 2; dx += 2)
                if (dy || dx)
                    v.push_back(C[static_cast<size_t>(nbvRef(y + dy, y, 2, h)) * w + nbvRef(x + dx, x, 2, w)]);
        bad[p] = (C[p] - medianRef(v) > 3 * s) || L[p] >= 255;
        nBad += bad[p];
    }
    return repairAtRef(C, bad, w, h);
}

struct RuleRef
{
    std::vector<double> out;
    std::vector<bool> mask;  // hot | cold
    int hot = 0, cold = 0;
    double sigma = 0;
};
RuleRef protRuleRef(const std::vector<double> &S, const std::vector<bool> &free, int w, int h)
{
    RuleRef r;
    const std::vector<double> hp = hpRef(S, free, w, h);
    std::vector<double> bg(S.size()), sv;
    size_t c = 0;
    for (size_t i = 0; i < S.size(); ++i)
    {
        bg[i] = S[i] - hp[i];
        if (free[i] && c++ % 5 == 0)
            sv.push_back(hp[i]);
    }
    r.sigma = std::max(madRef(sv), 0.05);
    r.mask.assign(S.size(), false);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const size_t p = static_cast<size_t>(y) * w + x;
            std::vector<double> nb;
            for (int dy = -2; dy <= 2; dy += 2)
                for (int dx = -2; dx <= 2; dx += 2)
                    if (dy || dx)
                        nb.push_back(S[static_cast<size_t>(padRef(y + dy, h)) * w + padRef(x + dx, w)]);
            const double mx = *std::max_element(nb.begin(), nb.end()), mn = *std::min_element(nb.begin(), nb.end());
            bool hot        = S[p] - mx > 6 * r.sigma;
            const bool cold = mn - S[p] > 4 * r.sigma;
            if (hot)
            {
                double adj = 0;  // (nb_values(S, 1) - nb_values(bg, 1)).mean(0)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (dy || dx)
                        {
                            const size_t q = static_cast<size_t>(nbvRef(y + dy, y, 1, h)) * w + nbvRef(x + dx, x, 1, w);
                            adj += (S[q] - bg[q]) / 8;
                        }
                if (medianRef(nb) - bg[p] > 1.5 * r.sigma || adj > std::max(1.2 * r.sigma, 0.08 * (S[p] - bg[p])))
                    hot = false;
            }
            r.mask[p] = hot || cold;
            r.hot += hot;
            r.cold += cold;
        }
    r.out = repairAtRef(S, r.mask, w, h);
    return r;
}

// Calib's stack rule on the whole frame against protRuleRef: sigma, counts, masks, values.
void expectRuleMatchesRef(const std::vector<double> &S, const std::vector<bool> &freeRef, const CalibRule &got,
                          const std::vector<uint8_t> &mask, const std::vector<float> &out)
{
    const RuleRef ref = protRuleRef(S, freeRef, W, H);
    EXPECT_NEAR(got.sigma, ref.sigma, 1e-3);
    EXPECT_EQ(got.hot, ref.hot);
    EXPECT_EQ(got.cold, ref.cold);
    size_t maskDiff = 0, valDiff = 0;
    for (size_t i = 0; i < S.size(); ++i)
    {
        maskDiff += calibBit(mask.data(), i) != ref.mask[i];
        valDiff += std::fabs(out[i] - ref.out[i]) > 1e-4;
    }
    EXPECT_EQ(maskDiff, 0u);
    EXPECT_EQ(valDiff, 0u);
}

struct StarDef
{
    float x, y, fwhm, flux;  // star-image px (2x2 cells), FWHM in star-image px, ADU
};

// The synthetic scene: a dark map with a gamma-like tail and injected hot pixels, Gaussian stars, a smooth Bayer sky.
struct Scene
{
    std::vector<double> Xt, X;  // true dark map, master excess (Xt + master noise)
    std::vector<uint32_t> hotIdx;
    std::vector<StarDef> stars;
    std::vector<double> starLight;  // ADU per pixel from the stars

    Scene()
    {
        Rng r(1);
        Xt.resize(W * H);
        X.resize(W * H);
        for (size_t i = 0; i < Xt.size(); ++i)
        {
            const double e = -std::log(r.u());
            Xt[i]          = 0.8 + 1.5 * e * std::sqrt(e) / 1.33;  // gamma-like tail
        }
        std::set<uint32_t> hs;
        while (hs.size() < 3000)
            hs.insert(static_cast<uint32_t>(r.g() % (W * H)));
        hotIdx.assign(hs.begin(), hs.end());
        for (uint32_t p : hotIdx)
            Xt[p] += 50 + 150 * r.u();
        for (size_t i = 0; i < X.size(); ++i)
            X[i] = Xt[i] + 0.1 * r.n();
        const float fw[3] = {1.0f, 1.5f, 2.5f};
        for (int i = 0; i < 45; ++i)
            stars.push_back({static_cast<float>(45 + r.u() * 560), static_cast<float>(15 + r.u() * 450), fw[i % 3],
                             static_cast<float>(i < 3 ? 30000 : 300 + 3000 * r.u())});
        starLight.assign(W * H, 0);
        for (const StarDef &s : stars)
            addStar(starLight, s);
    }
    static void addStar(std::vector<double> &img, const StarDef &s)
    {
        const double sg = s.fwhm * 2 / 2.3548, cx = s.x * 2 + 0.5, cy = s.y * 2 + 0.5;
        for (int y = static_cast<int>(cy) - 12; y <= static_cast<int>(cy) + 12; ++y)
            for (int x = static_cast<int>(cx) - 12; x <= static_cast<int>(cx) + 12; ++x)
                if (x >= 0 && y >= 0 && x < W && y < H)
                    img[static_cast<size_t>(y) * W + x] +=
                        s.flux / (6.283185 * sg * sg) * std::exp(-((x - cx) * (x - cx) + (y - cy) * (y - cy)) / (2 * sg * sg));
    }
    static double sky(int x, int y)
    {
        static const double lvl[4] = {8, 10, 10, 9};
        return lvl[(y & 1) * 2 + (x & 1)] + 3.0 * x / W + 2.0 * y / H;
    }
    std::vector<uint8_t> light(double k, uint32_t seed, bool withStars = true) const
    {
        Rng r(seed);
        std::vector<uint8_t> L(W * H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const size_t i = static_cast<size_t>(y) * W + x;
                const double v = kBias + sky(x, y) + k * Xt[i] + (withStars ? starLight[i] : 0) + 1.5 * r.n();
                L[i]           = static_cast<uint8_t>(std::max(0.0, std::min(255.0, std::round(v))));
            }
        return L;
    }
    std::vector<Star> starList() const
    {
        std::vector<Star> s;
        for (const StarDef &d : stars)
            s.push_back({d.x, d.y, d.flux});
        return s;
    }
};

const Scene &scene()
{
    static const Scene s;
    return s;
}

// The caller's ring of 32 rows, checking the row order Calib promises.
struct Ring
{
    const std::vector<float> *src;
    std::vector<float> buf = std::vector<float>(32 * W);
    int next = 0, maxY = -1;
    bool ok  = true;
    static const float *get(void *c, int y)
    {
        Ring &r = *static_cast<Ring *>(c);
        if (y < r.maxY - 31)
            r.ok = false;
        r.maxY = std::max(r.maxY, y);
        while (r.next <= y)
        {
            std::copy_n(r.src->data() + static_cast<size_t>(r.next) * W, W, r.buf.data() + (r.next & 31) * W);
            ++r.next;
        }
        return r.buf.data() + (y & 31) * W;
    }
};

// The master prep, once for the suite.
struct Prepped
{
    std::vector<uint8_t> free = std::vector<uint8_t>(W * H / 8);
    std::vector<int16_t> x    = std::vector<int16_t>(calibSampleCap(W, H));
    std::vector<uint32_t> hot = std::vector<uint32_t>(W * H / 100 + 1);
    std::vector<int16_t> binX = std::vector<int16_t>(W / 2 * H / 2);
    std::vector<int64_t> work = std::vector<int64_t>(calibWorkWords(W));
    CalibPrep p{};
    bool ringOk = false;
    Prepped()
    {
        std::vector<float> Xf(scene().X.begin(), scene().X.end());
        p = CalibPrep{W, H, free.data(), x.data(), 0, hot.data(), hot.size(), 0, binX.data(), work.data(), 0, 0};
        Ring r1{&Xf}, r2{&Xf};
        calibPrepPass1(p, Ring::get, &r1);
        calibPrepPass2(p, Ring::get, &r2);
        ringOk = r1.ok && r2.ok;
    }
};
const Prepped &prep()
{
    static const Prepped p;
    return p;
}

std::vector<double> toD(const std::vector<uint8_t> &L, double sub = 0)
{
    std::vector<double> o(L.size());
    for (size_t i = 0; i < L.size(); ++i)
        o[i] = L[i] - sub;
    return o;
}

// Every 7th value of v at the free pixels, raster order.
std::vector<double> every7(const std::vector<double> &v, const std::vector<bool> &f)
{
    std::vector<double> o;
    size_t c = 0;
    for (size_t i = 0; i < v.size(); ++i)
        if (f[i] && c++ % 7 == 0)
            o.push_back(v[i]);
    return o;
}

// Rows [ya, yb) of a frame with 4 guard rows of -1e6 on each side: a read outside the promised rows shows.
std::vector<float> guarded(const std::vector<float> &a, int ya, int yb)
{
    std::vector<float> o(static_cast<size_t>(yb - ya + 8) * W, -1e6f);
    std::copy(a.begin() + static_cast<size_t>(ya) * W, a.begin() + static_cast<size_t>(yb) * W, o.begin() + 4 * W);
    return o;
}

std::vector<int16_t> hpSamples(const std::vector<uint8_t> &L)
{
    const Prepped &pp = prep();
    std::vector<int16_t> y(pp.x.size());
    std::vector<int64_t> work(calibWorkWords(W));
    EXPECT_EQ(calibHpSamples(L.data(), W, H, pp.free.data(), work.data(), y.data()), pp.p.nx);
    return y;
}
}  // namespace

TEST(CalibTest, ValidEdges)
{
    EXPECT_FALSE(calibValid(500, 11));
    EXPECT_TRUE(calibValid(500, 12));
    EXPECT_FALSE(calibValid(63, 500));
    EXPECT_TRUE(calibValid(64, 500));
    EXPECT_TRUE(calibValid(1243, 500));
    EXPECT_FALSE(calibValid(1244, 500));
    EXPECT_TRUE(calibValid(1243, 947));
}

TEST(CalibTest, BiasFromFrameMedians)
{
    // A frame's median counts the valid pixels only: the border rows and columns (here far brighter) are left out.
    std::vector<uint8_t> f(static_cast<size_t>(W) * H, 200);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (calibValid(x, y))
                f[static_cast<size_t>(y) * W + x] = static_cast<uint8_t>(x % 3 == 0 ? 66 : 67);
    EXPECT_EQ(calibFrameMedian(f.data(), W), 67);
    for (int y = 12; y < H; ++y)  // two thirds at 66 now: the median moves
        for (int x = 64; x < 1244; ++x)
            if (x % 3 == 1)
                f[static_cast<size_t>(y) * W + x] = 66;
    EXPECT_EQ(calibFrameMedian(f.data(), W), 66);
    // The run's bias: the median of the frame medians (an even count: the mean of the middle two), one outlier ignored.
    const int ten[kCalibBiasFrames] = {67, 66, 68, 67, 90, 67, 66, 67, 68, 67};
    EXPECT_DOUBLE_EQ(calibBias(ten, kCalibBiasFrames), 67.0);
    const int four[4] = {4, 1, 3, 2};
    EXPECT_DOUBLE_EQ(calibBias(four, 4), 2.5);
    EXPECT_DOUBLE_EQ(calibBias(four, 1), 4.0);
    EXPECT_DOUBLE_EQ(calibBias(four, 0), -1.0);  // none: no OAFEBIAS card
}

TEST(CalibTest, StarWindowIsTheWholeValidCells)
{
    const CalibWin w = calibStarWin(2);  // a binned run's 640x474 star image
    EXPECT_EQ(w.x0, 32);
    EXPECT_EQ(w.y0, 6);
    EXPECT_EQ(w.x1, 622);  // x 32-621
    EXPECT_EQ(w.y1, 474);  // y 6-473
    // Every star pixel inside has a valid 2x2 cell; the first ones outside do not.
    auto cellValid = [](int sx, int sy) {
        return calibValid(2 * sx, 2 * sy) && calibValid(2 * sx + 1, 2 * sy) && calibValid(2 * sx, 2 * sy + 1) &&
               calibValid(2 * sx + 1, 2 * sy + 1);
    };
    EXPECT_TRUE(cellValid(w.x0, w.y0));
    EXPECT_TRUE(cellValid(w.x1 - 1, w.y1 - 1));
    EXPECT_FALSE(cellValid(w.x0 - 1, w.y0));
    EXPECT_FALSE(cellValid(w.x0, w.y0 - 1));
    EXPECT_FALSE(cellValid(w.x1, w.y0));
}

TEST(CalibTest, HighpassRollingEqualsDirect)
{
    const Scene &s = scene();
    Rng r(7);
    std::vector<bool> f(W * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            f[static_cast<size_t>(y) * W + x] = calibValid(x, y) && r.u() > 0.05;  // holes in the mask
    const std::vector<uint8_t> bits = toBits(f);
    const std::vector<double> ref   = hpRef(s.X, f, W, H);
    std::vector<float> a(s.X.begin(), s.X.end()), out(static_cast<size_t>(W) * H);
    std::vector<int64_t> work(calibWorkWords(W));
    // Whole frame, then strips with their 14-row halo (edges included).
    calibHighpass(a.data(), W, H, 0, 0, H, bits.data(), work.data(), out.data());
    double worst = 0;
    for (size_t i = 0; i < out.size(); ++i)
        worst = std::max(worst, std::fabs(out[i] - ref[i]));
    EXPECT_LT(worst, 1e-4);
    worst = 0;
    for (int y0 = 0; y0 < H; y0 += 40)
    {
        const int y1 = std::min(H, y0 + 40), ya = std::max(0, y0 - 14), yb = std::min(H, y1 + 14);
        const std::vector<float> strip = guarded(a, ya, yb);
        calibHighpass(strip.data() + 4 * W, W, H, ya, y0, y1, bits.data(), work.data(),
                      out.data() + static_cast<size_t>(y0) * W);
    }
    for (size_t i = 0; i < out.size(); ++i)
        worst = std::max(worst, std::fabs(out[i] - ref[i]));
    EXPECT_LT(worst, 1e-4);
}

TEST(CalibTest, MasterPrepFreeHotBinned)
{
    const Scene &s    = scene();
    const Prepped &pp = prep();
    EXPECT_TRUE(pp.ringOk);
    // Free: valid and X below its 99.9th percentile over the valid pixels.
    std::vector<double> xv;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (calibValid(x, y))
                xv.push_back(s.X[static_cast<size_t>(y) * W + x]);
    const double p999 = percentileRef(xv, 0.999);
    size_t refFree = 0, free = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            const size_t i = static_cast<size_t>(y) * W + x;
            refFree += calibValid(x, y) && s.X[i] < p999;
            free += calibBit(pp.free.data(), i);
            if (calibBit(pp.free.data(), i))
            {
                ASSERT_TRUE(calibValid(x, y));
            }
        }
    EXPECT_NEAR(static_cast<double>(free), static_cast<double>(refFree), 0.0002 * xv.size());
    EXPECT_NEAR(static_cast<double>(free) / xv.size(), 0.999, 0.0003);
    EXPECT_EQ(pp.p.nx, (free + 6) / 7);
    // hp(X) at the samples equals the direct formula.
    const std::vector<bool> f      = fromBits(pp.free, W * H);
    const std::vector<double> hpX  = every7(hpRef(s.X, f, W, H), f);
    ASSERT_EQ(hpX.size(), pp.p.nx);
    for (size_t i = 0; i < hpX.size(); ++i)
        ASSERT_NEAR(pp.x[i] / 16.0, hpX[i], 1 / 32.0 + 1e-4) << i;
    // Hot list: the top 1 % of the excess over the same-colour median (np.pad edges), whole frame.
    std::vector<double> ex(W * H);
    auto rp = [](int i, int n) { return i < 0 ? -i : i >= n ? 2 * n - 2 - i : i; };
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            std::vector<double> nb;
            for (int dy = -2; dy <= 2; dy += 2)
                for (int dx = -2; dx <= 2; dx += 2)
                    if (dy || dx)
                        nb.push_back(s.X[static_cast<size_t>(rp(y + dy, H)) * W + rp(x + dx, W)]);
            ex[static_cast<size_t>(y) * W + x] = s.X[static_cast<size_t>(y) * W + x] - medianRef(nb);
        }
    const double p99 = percentileRef(ex, 0.99);
    std::set<uint32_t> refHot;
    for (size_t i = 0; i < ex.size(); ++i)
        if (ex[i] > p99)
            refHot.insert(static_cast<uint32_t>(i));
    const std::set<uint32_t> hot(pp.hot.begin(), pp.hot.begin() + pp.p.nHot);
    EXPECT_TRUE(std::is_sorted(pp.hot.begin(), pp.hot.begin() + pp.p.nHot));
    EXPECT_LE(hot.size(), refHot.size());
    EXPECT_GT(hot.size(), refHot.size() * 0.99);
    for (uint32_t p : hot)
        ASSERT_TRUE(refHot.count(p)) << p;
    for (uint32_t p : s.hotIdx)
        ASSERT_TRUE(hot.count(p)) << p;
    // Binned X: the 2x2 sum, x 16.
    const size_t c = 300 * (W / 2) + 200;
    EXPECT_NEAR(pp.binX[c] / 16.0, s.X[600 * W + 400] + s.X[600 * W + 401] + s.X[601 * W + 400] + s.X[601 * W + 401],
                1 / 32.0);
}

TEST(CalibTest, KFitRecoversScale)
{
    const Scene &s    = scene();
    const Prepped &pp = prep();
    const std::vector<bool> f     = fromBits(pp.free, W * H);
    std::vector<double> hpXall;
    const std::vector<double> hpXfull = hpRef(s.X, f, W, H);
    for (size_t i = 0; i < f.size(); ++i)
        if (f[i])
            hpXall.push_back(hpXfull[i]);
    for (double k : {0.8, 1.0, 1.4})
    {
        const std::vector<uint8_t> L = s.light(k, 100 + static_cast<uint32_t>(k * 10));
        std::vector<int16_t> y       = hpSamples(L);
        const CalibFit fit           = calibFitK(pp.x.data(), y.data(), pp.p.nx, 1.0f);
        EXPECT_FALSE(fit.fallback);
        EXPECT_NEAR(fit.k, k, 0.01 * k);
        // The all-pixel reference fit.
        const std::vector<double> hpL = hpRef(toD(L, kBias), f, W, H);
        std::vector<double> yAll;
        for (size_t i = 0; i < f.size(); ++i)
            if (f[i])
                yAll.push_back(hpL[i]);
        const double kAll = fitRef(hpXall, yAll);
        EXPECT_NEAR(fit.k, kAll, 0.01 * kAll);
        // The refit after the star search: samples near the stars dropped.
        const std::vector<Star> st = s.starList();
        const size_t dropped = calibDropNearStars(pp.free.data(), W, H, st.data(), static_cast<int>(st.size()), y.data());
        EXPECT_GT(dropped, 1000u);
        const CalibFit re = calibFitK(pp.x.data(), y.data(), pp.p.nx, fit.k);
        EXPECT_FALSE(re.fallback);
        EXPECT_NEAR(re.k, k, 0.01 * k);
        EXPECT_LT(re.kept, fit.kept);
    }
}

TEST(CalibTest, KFitGuard)
{
    std::vector<int16_t> x(1000), y(1000);
    Rng r(3);
    for (size_t i = 0; i < x.size(); ++i)
    {
        x[i] = static_cast<int16_t>(r.n() * 40);
        y[i] = static_cast<int16_t>(x[i] + r.n() * 16);
    }
    CalibFit f = calibFitK(x.data(), y.data(), x.size(), 0.9f);
    EXPECT_TRUE(f.fallback);
    EXPECT_FLOAT_EQ(f.k, 0.9f);
    std::vector<int16_t> flat(200000, 0), y2(200000);
    for (int16_t &v : y2)
        v = static_cast<int16_t>(r.n() * 16);
    f = calibFitK(flat.data(), y2.data(), flat.size(), 1.0f);
    EXPECT_TRUE(f.fallback);
    EXPECT_FLOAT_EQ(f.k, 1.0f);
    // Enough samples and leverage: no fallback.
    std::vector<int16_t> x3(20000), y3(20000);
    for (size_t i = 0; i < x3.size(); ++i)
    {
        x3[i] = static_cast<int16_t>(r.n() * 40);
        y3[i] = static_cast<int16_t>(std::lrint(1.2 * x3[i] + r.n() * 16));
    }
    f = calibFitK(x3.data(), y3.data(), x3.size(), 1.0f);
    EXPECT_FALSE(f.fallback);
    EXPECT_NEAR(f.k, 1.2, 0.02);
    // k outside 0.2-5, then a fit with little leverage (standard error over 0.05): the previous k.
    std::vector<int16_t> y7(x3.size()), xs(x3.size()), ys(x3.size());
    for (size_t i = 0; i < x3.size(); ++i)
    {
        y7[i] = static_cast<int16_t>(std::lrint(7.0 * x3[i] + r.n() * 16));
        xs[i] = static_cast<int16_t>(std::lrint(r.n() * 2));
        ys[i] = static_cast<int16_t>(std::lrint(xs[i] + r.n() * 64));
    }
    f = calibFitK(x3.data(), y7.data(), x3.size(), 1.1f);
    EXPECT_TRUE(f.fallback);
    EXPECT_FLOAT_EQ(f.k, 1.1f);
    f = calibFitK(xs.data(), ys.data(), xs.size(), 1.1f);
    EXPECT_TRUE(f.fallback);
    EXPECT_GT(f.se, 0.05f);
    EXPECT_GT(f.kept, 2000u);
}

TEST(CalibTest, FrameAndTemporalSigma)
{
    const Scene &s                = scene();
    const Prepped &pp             = prep();
    const std::vector<bool> f     = fromBits(pp.free, W * H);
    const double k                = 1.0;
    const std::vector<uint8_t> L1 = s.light(k, 501), L2 = s.light(k, 502);
    std::vector<int16_t> y1 = hpSamples(L1), y2 = hpSamples(L2);
    const CalibFit f1 = calibFitK(pp.x.data(), y1.data(), pp.p.nx, 1.0f);
    const CalibFit f2 = calibFitK(pp.x.data(), y2.data(), pp.p.nx, 1.0f);
    // Frame sigma against the MAD of the high-passed calibrated frame over every 7th free pixel (star-free mask).
    std::vector<double> C1(W * H), C2(W * H);
    for (size_t i = 0; i < C1.size(); ++i)
    {
        C1[i] = L1[i] - kBias - f1.k * s.X[i];
        C2[i] = L2[i] - kBias - f2.k * s.X[i];
    }
    std::vector<bool> fs = f;
    const std::vector<Star> st = s.starList();
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (calibNearStar(x, y, st.data(), static_cast<int>(st.size())))
                fs[static_cast<size_t>(y) * W + x] = false;
    const double ref = std::max(madRef(every7(hpRef(C1, fs, W, H), fs)), 0.3);
    calibDropNearStars(pp.free.data(), W, H, st.data(), static_cast<int>(st.size()), y1.data());
    calibDropNearStars(pp.free.data(), W, H, st.data(), static_cast<int>(st.size()), y2.data());
    const float sf = calibFrameSigma(pp.x.data(), y1.data(), pp.p.nx, f1.k);
    EXPECT_NEAR(sf, ref, 0.05 * ref);
    EXPECT_GT(sf, 1.0f);
    // Temporal sigma: std of clipped (C2 - C1) over the free pixels / sqrt 2.
    double sm = 0, s2 = 0;
    size_t m = 0;
    for (size_t i = 0; i < C1.size(); ++i)
        if (fs[i])
        {
            const double d = std::max(-20.0, std::min(20.0, C2[i] - C1[i]));
            sm += d, s2 += d * d, ++m;
        }
    const double tref = std::max(std::sqrt(s2 / m - (sm / m) * (sm / m)) / std::sqrt(2.0), 0.3);
    calibResidual(pp.x.data(), y1.data(), pp.p.nx, f1.k);
    calibResidual(pp.x.data(), y2.data(), pp.p.nx, f2.k);
    const float ts = calibTemporalSigma(y1.data(), y2.data(), pp.p.nx);
    EXPECT_NEAR(ts, tref, 0.05 * tref);
    EXPECT_NEAR(ts, 1.5, 0.15);  // the read noise
    // Identical frames: the floor.
    EXPECT_FLOAT_EQ(calibTemporalSigma(y1.data(), y1.data(), pp.p.nx), 0.3f);
}

TEST(CalibTest, ScalarBiasChangesHpLittle)
{
    // A per-pixel bias 67 +- 0.5 (smooth) against the scalar 67: hp(C) moves by hp(b - 67) only.
    const Prepped &pp = prep();
    std::vector<float> b(static_cast<size_t>(W) * H), out(b.size());
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            b[static_cast<size_t>(y) * W + x] =
                static_cast<float>(0.5 * std::sin(6.2832 * x / W) * std::cos(6.2832 * y / H));
    std::vector<int64_t> work(calibWorkWords(W));
    calibHighpass(b.data(), W, H, 0, 0, H, pp.free.data(), work.data(), out.data());
    float worst = 0;
    for (size_t i = 0; i < out.size(); ++i)
        if (calibBit(pp.free.data(), i))
            worst = std::max(worst, std::fabs(out[i]));
    EXPECT_LT(worst, 0.05f);
}

TEST(CalibTest, StarImageAndMasterCheck)
{
    const Scene &s    = scene();
    const Prepped &pp = prep();
    const int bw = W / 2, bh = H / 2;
    std::vector<uint16_t> img(static_cast<size_t>(bw) * bh);
    std::vector<float> work(calibStarWork(W, H));
    Star found[64];
    // Noise and dark only, dark scaled away: no star.
    const std::vector<uint8_t> dark = s.light(1.0, 900, false);
    calibStarImage(dark.data(), W, H, kBias, 1.0f, pp.binX.data(), img.data(), work.data());
    EXPECT_EQ(stackFindStars(img.data(), bw, bh, found, 64), 0);
    EXPECT_EQ(img[0], kStarPed);  // invalid cell
    // Without the dark terms the hot pixels come up.
    calibStarImage(dark.data(), W, H, kBias, 1.0f, nullptr, img.data(), work.data());
    EXPECT_GT(stackFindStars(img.data(), bw, bh, found, 64), 0);
    // With stars: the stars come back, the master check keeps them.
    const std::vector<uint8_t> L = s.light(1.0, 901);
    calibStarImage(L.data(), W, H, kBias, 1.0f, pp.binX.data(), img.data(), work.data());
    int n = stackFindStars(img.data(), bw, bh, found, 64);
    EXPECT_GE(n, 40);
    EXPECT_EQ(calibMasterCheck(found, n, pp.binX.data(), bw, bh, 1.0f), n);
    for (int i = 0; i < n; ++i)
    {
        bool near = false;
        for (const StarDef &d : s.stars)
            near |= std::fabs(d.x - found[i].x) < 1.5f && std::fabs(d.y - found[i].y) < 1.5f;
        EXPECT_TRUE(near) << found[i].x << "," << found[i].y;
    }
    // A dark blob of flux 100 where the binned X carries 80 of it goes; a star of flux 1000 stays.
    std::vector<int16_t> bx(static_cast<size_t>(bw) * bh, 3 * 16);
    bx[100 * bw + 100] = static_cast<int16_t>((3 + 80) * 16);
    Star cand[2]       = {{100.2f, 99.8f, 100.0f * kStarScale}, {300, 200, 1000.0f * kStarScale}};
    ASSERT_EQ(calibMasterCheck(cand, 2, bx.data(), bw, bh, 1.0f), 1);
    EXPECT_FLOAT_EQ(cand[0].x, 300);
}

TEST(CalibTest, ListRepair)
{
    Rng r(11);
    std::vector<float> C(static_cast<size_t>(W) * H);
    std::vector<uint8_t> L(C.size());
    for (size_t i = 0; i < C.size(); ++i)
    {
        C[i] = static_cast<float>(5 + r.n());
        L[i] = 80;
    }
    std::vector<double> stars(C.size(), 0);
    Scene::addStar(stars, {300, 200, 1.0f, 2000});
    for (size_t i = 0; i < C.size(); ++i)
        C[i] += static_cast<float>(stars[i]);
    // List pixels: outliers, saturated, quiet; a few in pairs (a bad neighbour is left out) and on strip edges.
    std::set<uint32_t> list, outl, sat;
    for (int i = 0; i < 4000; ++i)
    {
        const uint32_t p = static_cast<uint32_t>(r.g() % C.size());
        if (stars[p] > 0.01)
            continue;
        list.insert(p);
        if (i % 4 == 0)
        {
            C[p] += 30;
            outl.insert(p);
        }
        else if (i % 4 == 1)
        {
            L[p] = 255;
            sat.insert(p);
        }
    }
    for (int x = 100; x < 200; x += 8)  // same-colour pairs across the strip edge at row 40
    {
        const uint32_t a = 38 * W + x, b = 40 * W + x;
        list.insert(a), list.insert(b), outl.insert(a), outl.insert(b);
        C[a] += 40, C[b] += 40;
    }
    const std::vector<uint32_t> hot(list.begin(), list.end());
    const std::vector<float> orig = C;
    std::vector<uint8_t> flags(hot.size());
    // Whole frame in one call, then in strips of 40 rows: the same result.
    std::vector<float> whole = C;
    const int nBadWhole      = calibListRepair(whole.data(), L.data(), W, H, 0, 0, H, hot.data(), hot.size(), 1.0f,
                                               flags.data());
    // The reference transcription: the same count and values.
    int nBadRef = 0;
    const std::vector<double> ref = repairFrameRef(std::vector<double>(orig.begin(), orig.end()), L, hot, 1.0, W, H,
                                                   nBadRef);
    EXPECT_EQ(nBadWhole, nBadRef);
    size_t refDiff = 0;
    for (size_t i = 0; i < ref.size(); ++i)
        refDiff += std::fabs(whole[i] - ref[i]) > 1e-5;
    EXPECT_EQ(refDiff, 0u);
    int nBad = 0;
    for (int y0 = 0; y0 < H; y0 += 40)
    {
        const int y1 = std::min(H, y0 + 40), ya = std::max(0, y0 - 4), yb = std::min(H, y1 + 4);
        std::vector<float> strip(orig.begin() + static_cast<size_t>(ya) * W, orig.begin() + static_cast<size_t>(yb) * W);
        nBad += calibListRepair(strip.data(), L.data() + static_cast<size_t>(ya) * W, W, H, ya, y0, y1, hot.data(),
                                hot.size(), 1.0f, flags.data());
        std::copy(strip.begin() + static_cast<size_t>(y0 - ya) * W, strip.begin() + static_cast<size_t>(y1 - ya) * W,
                  C.begin() + static_cast<size_t>(y0) * W);
    }
    EXPECT_EQ(nBad, nBadWhole);
    EXPECT_EQ(C, whole);
    EXPECT_GE(nBad, static_cast<int>(outl.size() + sat.size()));
    EXPECT_LT(nBad, static_cast<int>(outl.size() + sat.size()) + 30);  // a quiet list pixel past 3 sigma by chance
    for (uint32_t p : outl)
        EXPECT_LT(std::fabs(C[p] - 5), 4) << p;
    for (uint32_t p : sat)
        EXPECT_NE(C[p], orig[p]) << p;
    size_t changed = 0;
    for (size_t i = 0; i < C.size(); ++i)
        changed += C[i] != orig[i];
    EXPECT_EQ(changed, static_cast<size_t>(nBad));  // nothing but bad list pixels moved: stars and quiet pixels kept
}

TEST(CalibTest, StackRule)
{
    Rng r(21);
    const float sg = 0.3f;
    std::vector<double> S(static_cast<size_t>(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            S[static_cast<size_t>(y) * W + x] = 10 + 3.0 * x / W + sg * r.n();  // uniform: one level for every colour
    // Two between photosites, two centred on one (frame centre 2x + 0.5 an integer).
    const std::vector<StarDef> sd = {{200, 100, 1.0f, 400},   {400, 300, 1.5f, 600},  {300, 20, 1.0f, 300},
                                     {500, 400, 1.5f, 200},   {250.25f, 350.25f, 1.0f, 300}, {150.25f, 250.25f, 1.5f, 300}};
    std::vector<Star> st;
    for (const StarDef &d : sd)
    {
        Scene::addStar(S, d);
        st.push_back({d.x, d.y, d.flux});
    }
    std::vector<size_t> hotPx, coldPx;
    for (int i = 0; i < 300; ++i)
    {
        const int x = 70 + static_cast<int>(r.u() * 1160), y = 14 + static_cast<int>(r.u() * 920);
        if (calibNearStar(x, y, st.data(), static_cast<int>(st.size())))
            continue;
        const size_t p = static_cast<size_t>(y) * W + x;
        (i % 2 ? coldPx : hotPx).push_back(p);
        S[p] += i % 2 ? -5 : 8;
    }
    for (int x = 700; x < 780; x += 8)  // on both sides of a strip boundary, not adjacent (that would look lit)
        S[static_cast<size_t>(39) * W + x] += 8, S[static_cast<size_t>(40) * W + x + 4] += 8,
            hotPx.push_back(39 * W + x), hotPx.push_back(40 * W + x + 4);
    // Two rows outside a strip (its mask margin, judged with the background of the row beyond: the halo's last row).
    auto clear = [&](int x, int y) {  // no injected pixel within 3 (a same-colour pair hides both)
        for (const std::vector<size_t> *l : {&hotPx, &coldPx})
            for (size_t q : *l)
                if (std::abs(static_cast<int>(q % W) - x) <= 3 && std::abs(static_cast<int>(q / W) - y) <= 3)
                    return false;
        return true;
    };
    for (int y = 78; y < H - 40; y += 40)
        for (int x = 900; x < 1000; x += 10)
            for (const int dy : {0, 3})  // row y0 - 2 of the strip below, row y1 + 1 of the strip above
            {
                const int yy = y + dy, xx = x + (dy ? 5 : 0);
                if (!clear(xx, yy) || calibNearStar(xx, yy, st.data(), static_cast<int>(st.size())))
                    continue;
                S[static_cast<size_t>(yy) * W + xx] += 8;
                hotPx.push_back(static_cast<size_t>(yy) * W + xx);
            }
    std::vector<float> Sf(S.begin(), S.end());
    std::vector<uint8_t> free(W * H / 8), mask((H + 4) * W / 8 + 1);
    calibFreeMask(W, H, st.data(), static_cast<int>(st.size()), free.data());
    std::vector<int64_t> work(calibWorkWords(W));
    std::vector<float> scratch(static_cast<size_t>(W) * H / 5 + 1), whole(Sf.size()), strips(Sf.size());
    const CalibRule all = calibStackRule(Sf.data(), W, H, 0, 0, H, free.data(), work.data(), mask.data(),
                                         scratch.data(), whole.data());
    expectRuleMatchesRef(S, fromBits(free, W * H), all, mask, whole);
    const std::vector<uint8_t> wholeMask = mask;
    EXPECT_NEAR(all.sigma, sg, 0.05 * sg);
    // Every injected pixel, plus at most a few noise pixels past 6 / 4 sigma.
    EXPECT_GE(all.hot, static_cast<int>(hotPx.size()));
    EXPECT_LE(all.hot, static_cast<int>(hotPx.size()) + 5);
    EXPECT_GE(all.cold, static_cast<int>(coldPx.size()));
    EXPECT_LE(all.cold, static_cast<int>(coldPx.size()) + 10);
    int hot = 0, cold = 0;
    size_t maskDiff = 0;
    for (int y0 = 0; y0 < H; y0 += 40)
    {
        const int y1 = std::min(H, y0 + 40), ya = std::max(0, y0 - kCalibHalo), yb = std::min(H, y1 + kCalibHalo);
        const std::vector<float> strip = guarded(Sf, ya, yb);
        const CalibRule rs = calibStackRule(strip.data() + 4 * W, W, H, ya, y0, y1, free.data(), work.data(),
                                            mask.data(), scratch.data(), strips.data() + static_cast<size_t>(y0) * W);
        EXPECT_NEAR(rs.sigma, all.sigma, 0.06 * all.sigma) << y0;
        hot += rs.hot, cold += rs.cold;
        const int ma = std::max(y0 - 2, 0), mb = std::min(H, y1 + 2);  // the strip's masks, margins included
        for (size_t i = 0; i < static_cast<size_t>(mb - ma) * W; ++i)
            maskDiff += calibBit(mask.data(), i) != calibBit(wholeMask.data(), static_cast<size_t>(ma) * W + i);
    }
    // Per-strip sigma moves a marginal noise pixel at most; the injected ones and the stars come out the same.
    EXPECT_NEAR(hot, all.hot, 2);
    EXPECT_NEAR(cold, all.cold, 2);
    size_t differ = 0;
    for (size_t i = 0; i < whole.size(); ++i)
        differ += strips[i] != whole[i];
    EXPECT_LE(differ, 4u);
    EXPECT_LE(maskDiff, 8u);  // a marginal noise pixel under a strip's own sigma, never the margins' hot pixels
    for (const std::vector<float> *o : {&whole, &strips})
    {
        for (size_t p : hotPx)
            EXPECT_LT(std::fabs((*o)[p] - Sf[p] + 8), 1.5) << p;
        for (size_t p : coldPx)
            EXPECT_LT(std::fabs((*o)[p] - Sf[p] - 5), 1.5) << p;
        for (const StarDef &d : sd)
        {
            const int cx = static_cast<int>(std::lrint(d.x * 2 + 0.5)), cy = static_cast<int>(std::lrint(d.y * 2 + 0.5));
            const size_t p  = static_cast<size_t>(cy) * W + cx;
            const double bg = 10 + 3.0 * cx / W;
            EXPECT_GE((*o)[p] - bg, 0.9 * (Sf[p] - bg)) << d.x;
            for (int y = cy - 5; y <= cy + 5; ++y)  // the whole footprint untouched
                for (int x = cx - 5; x <= cx + 5; ++x)
                    EXPECT_EQ((*o)[static_cast<size_t>(y) * W + x], Sf[static_cast<size_t>(y) * W + x]) << d.x;
        }
    }
}

TEST(CalibTest, StackRuleColour)
{
    // Planes at different levels (B +0, G +3, R +6 ADU): hot pixels go and faint 1-px stars stay on every plane.
    Rng r(23);
    const float sg = 0.3f;
    auto lvl       = [](int x, int y) { return 10.0 + 3.0 * ((x & 1) + (y & 1)); };  // BGGR: B 10, G 13, R 16
    std::vector<double> S(static_cast<size_t>(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            S[static_cast<size_t>(y) * W + x] = lvl(x, y) + sg * r.n();
    // 1-px stars peaking on a B, G, G and R photosite, peaks 2.5 to 20 ADU.
    std::vector<StarDef> sd;
    std::vector<size_t> peaks;
    const float amp[4] = {2.5f, 3.0f, 5.0f, 20.0f};
    for (int c = 0; c < 4; ++c)
        for (int a = 0; a < 4; ++a)
        {
            const int cx = 200 + a * 200 + (c & 1), cy = 200 + c * 150 + (c >> 1);
            const double s2 = 2 * std::pow(2 / 2.3548, 2);
            sd.push_back({(cx - 0.5f) / 2, (cy - 0.5f) / 2, 1.0f, static_cast<float>(amp[a] * 3.14159265 * s2)});
            Scene::addStar(S, sd.back());
            peaks.push_back(static_cast<size_t>(cy) * W + cx);
        }
    std::vector<Star> st;
    for (const StarDef &d : sd)
        st.push_back({d.x, d.y, d.flux});
    std::vector<size_t> hotPx;
    for (int y = 100; y < 900; y += 37)
        for (int x = 101; x < 1200; x += 53)
            if (!calibNearStar(x, y, st.data(), static_cast<int>(st.size())))
            {
                S[static_cast<size_t>(y) * W + x] += 8;
                hotPx.push_back(static_cast<size_t>(y) * W + x);
            }
    int planes[4] = {0, 0, 0, 0};
    for (size_t p : hotPx)
        ++planes[((p / W) & 1) * 2 + (p % W & 1)];
    for (int c = 0; c < 4; ++c)
        ASSERT_GT(planes[c], 20) << c;
    std::vector<float> Sf(S.begin(), S.end()), out(Sf.size());
    std::vector<uint8_t> free(W * H / 8), mask((H + 4) * W / 8 + 1);
    calibFreeMask(W, H, st.data(), static_cast<int>(st.size()), free.data());
    std::vector<int64_t> work(calibWorkWords(W));
    std::vector<float> scratch(static_cast<size_t>(W) * H / 5 + 1);
    const CalibRule all = calibStackRule(Sf.data(), W, H, 0, 0, H, free.data(), work.data(), mask.data(),
                                         scratch.data(), out.data());
    expectRuleMatchesRef(S, fromBits(free, W * H), all, mask, out);
    for (size_t p : hotPx)
        EXPECT_LT(std::fabs(out[p] - Sf[p] + 8), 1.5) << "hot " << p % W << "," << p / W;
    for (size_t p : peaks)
        EXPECT_EQ(out[p], Sf[p]) << "star " << p % W << "," << p / W;
}

namespace
{
std::vector<int16_t> frames(int n, size_t m, uint32_t seed, double sg = 1.0)
{
    Rng r(seed);
    std::vector<int16_t> v(static_cast<size_t>(n) * m);
    for (int16_t &x : v)
        x = static_cast<int16_t>(std::lrint((10 + sg * r.n()) * 16));
    return v;
}
}  // namespace

namespace
{
// sigma_clip_mean on one pixel's values: the mean of the kept, the number kept (0: the median of all).
std::pair<double, int> clipRef(const std::vector<double> &F, double floor)
{
    std::vector<bool> keep(F.size(), true);
    for (int it = 0; it < 3; ++it)
    {
        std::vector<double> k;
        for (size_t i = 0; i < F.size(); ++i)
            if (keep[i])
                k.push_back(F[i]);
        if (k.empty())
            break;
        const double med = medianRef(k), s = std::max(madRef(k), floor);
        for (size_t i = 0; i < F.size(); ++i)
            keep[i] = std::fabs(F[i] - med) <= 3 * s;
    }
    double sum = 0;
    int kc     = 0;
    for (size_t i = 0; i < F.size(); ++i)
        if (keep[i])
            sum += F[i], ++kc;
    return {kc ? sum / kc : medianRef(F), kc};
}
}  // namespace

TEST(CalibTest, CombineSigmaClip)
{
    const size_t m = 4000;
    for (int n : {5, 10, 20})
    {
        std::vector<int16_t> v = frames(n, m, 30 + n);
        for (size_t j = 0; j < m; j += 10)
            v[(j % n) * m + j] += 40 * 16;  // a 40 sigma hit
        std::vector<float> out(m);
        calibCombine(v.data(), n, m, 1.0f, out.data());
        for (size_t j = 0; j < m; ++j)
        {
            std::vector<double> F;
            for (int i = 0; i < n; ++i)
                F.push_back(v[static_cast<size_t>(i) * m + j] / 16.0);
            ASSERT_NEAR(out[j], clipRef(F, 1.0).first, 1e-4) << n << " " << j;
            if (j % 10 == 0)
            {
                EXPECT_LT(std::fabs(out[j] - 10), 20.0 / n) << n << " " << j;  // the hit would add 40 / n
            }
        }
    }
    // A 10 sigma trail in one frame.
    {
        const int n = 10;
        std::vector<int16_t> v = frames(n, m, 40);
        for (size_t j = 1000; j < 1100; ++j)
            v[3 * m + j] += 10 * 16;
        std::vector<float> out(m);
        calibCombine(v.data(), n, m, 1.0f, out.data());
        for (size_t j = 1000; j < 1100; ++j)
            EXPECT_LT(std::fabs(out[j] - 10), 1.2) << j;
    }
    // Gaussian samples: about 0.27 % rejected.
    {
        const int n = 20;
        const size_t mm = 50000;
        std::vector<int16_t> v = frames(n, mm, 41, 4.0);
        std::vector<float> out(mm);
        const double rej = 100.0 * calibCombine(v.data(), n, mm, 4.0f, out.data()) / (n * mm);  // floor = sigma_t
        EXPECT_GT(rej, 0.15);
        EXPECT_LT(rej, 0.45);
    }
    // Identical integers: the floor keeps them all (MAD 0); a one-step neighbour stays.
    {
        const int n = 10;
        std::vector<int16_t> v(n * 1, 12 * 16);
        v[4] = 13 * 16;
        float out;
        EXPECT_EQ(calibCombine(v.data(), n, 1, 0.5f, &out), 0u);
        EXPECT_NEAR(out, 12.1f, 1e-4);
    }
}

TEST(CalibTest, CombineValueComesBack)
{
    // 12 is out after round 1 (centre 7, s 1.48) and back in round 2 (the 20 gone, s 2.97).
    const std::vector<double> F = {3, 5, 6, 6, 6, 8, 8, 8, 12, 20};
    std::vector<int16_t> v;
    for (double x : F)
        v.push_back(static_cast<int16_t>(x * 16));
    const auto ref = clipRef(F, 0.5);
    ASSERT_EQ(ref.second, 9);
    float out;
    EXPECT_EQ(calibCombine(v.data(), static_cast<int>(v.size()), 1, 0.5f, &out), 1u);
    EXPECT_NEAR(out, ref.first, 1e-5);
    EXPECT_NEAR(out, 62.0 / 9, 1e-5);
}

TEST(CalibTest, CombineSmallAndMissing)
{
    const int16_t v4[] = {10 * 16, 11 * 16, 12 * 16, 100 * 16};
    float out;
    EXPECT_EQ(calibCombine(v4, 4, 1, 0.3f, &out), 0u);
    EXPECT_FLOAT_EQ(out, 33.25f);  // N <= 4: the plain mean
    const int16_t v1 = 7 * 16;
    calibCombine(&v1, 1, 1, 0.3f, &out);
    EXPECT_FLOAT_EQ(out, 7.0f);
    const int16_t vm[] = {10 * 16, kCalibNone, 12 * 16};
    calibCombine(vm, 3, 1, 0.3f, &out);
    EXPECT_FLOAT_EQ(out, 11.0f);  // no frame behind a value: skipped
    // 0 or more than 50 frames: refused, nothing written (more go through the two-pass functions).
    std::vector<int16_t> v51(51, 160);
    out = -1;
    EXPECT_EQ(calibCombine(v51.data(), 51, 1, 0.3f, &out), kCalibRefused);
    EXPECT_EQ(calibCombine(v51.data(), 0, 1, 0.3f, &out), kCalibRefused);
    EXPECT_FLOAT_EQ(out, -1.0f);
    const int16_t none[] = {kCalibNone, kCalibNone};
    calibCombine(none, 2, 1, 0.3f, &out);
    EXPECT_FLOAT_EQ(out, 0.0f);
}

TEST(CalibTest, CombineTwoPassOver50)
{
    const int n    = 100;
    const size_t m = 2000;
    std::vector<int16_t> v = frames(n, m, 50);
    for (size_t j = 0; j < m; j += 5)
        v[(j % n) * m + j] += 40 * 16;
    std::vector<float> mean(m, 0), m2(m, 0), sum(m, 0), out(m);
    std::vector<uint16_t> cnt(m, 0), kept(m, 0);
    for (int i = 0; i < n; ++i)
        calibWelford(v.data() + static_cast<size_t>(i) * m, m, mean.data(), m2.data(), cnt.data());
    for (int i = 0; i < n; ++i)
        calibClipAdd(v.data() + static_cast<size_t>(i) * m, m, mean.data(), m2.data(), cnt.data(), 0.3f, sum.data(),
                     kept.data());
    const uint32_t rej = calibClipEnd(m, mean.data(), cnt.data(), sum.data(), kept.data(), out.data());
    EXPECT_GE(rej, m / 5);
    for (size_t j = 0; j < m; j += 5)
    {
        EXPECT_LT(std::fabs(out[j] - 10), 0.4) << j;
        EXPECT_LT(kept[j], cnt[j]);
    }
}

TEST(CalibTest, MasterRowsFromFits)
{
    // The stack's float FITS rows (big-endian, mean ADU / 255) back to X = D - bias in ADU; a NaN is no excess.
    const float d[4] = {67.0f / 255, 80.5f / 255, 0, std::nanf("")};
    uint8_t be[16];
    fitsRowF32(d, 4, be);
    float x[4];
    calibMasterRows(be, 4, 67, x);
    EXPECT_NEAR(x[0], 0, 1e-4);
    EXPECT_NEAR(x[1], 13.5, 1e-4);
    EXPECT_NEAR(x[2], -67, 1e-4);
    EXPECT_EQ(x[3], 0);
}

// The camera task's per-frame work (calibFrame): with the master, without one, and a dark run's samples only.
TEST(CalibTest, LiveFrame)
{
    const Scene &s    = scene();
    const Prepped &pp = prep();
    const int bw = W / 2, bh = H / 2;
    std::vector<int16_t> y(calibSampleCap(W, H)), r1(y.size());
    std::vector<int64_t> work(calibWorkWords(W));
    std::vector<float> sw(calibStarWork(W, H));
    std::vector<uint16_t> img(static_cast<size_t>(bw) * bh);
    Star st[60];
    const CalibWin win = calibStarWin(2);
    CalibRun run{W, H, pp.free.data(), pp.x.data(), pp.binX.data(), kBias, work.data(), sw.data(), y.data(), r1.data()};
    EXPECT_FLOAT_EQ(run.k, 1.0f);  // frame 1's fallback
    const CalibFrame f1 = calibFrame(run, s.light(1.2, 701).data(), 1, img.data(), st, 60, win);
    EXPECT_FALSE(f1.fallback);
    EXPECT_NEAR(f1.k, 1.2, 0.012);
    EXPECT_GE(f1.stars, 40);
    for (int i = 0; i < f1.stars; ++i)
    {
        bool near = false;
        for (const StarDef &d : s.stars)
            near |= std::fabs(d.x - st[i].x) < 1.5f && std::fabs(d.y - st[i].y) < 1.5f;
        EXPECT_TRUE(near) << st[i].x << "," << st[i].y;
    }
    EXPECT_GT(f1.sigma, 1.0f);
    EXPECT_FLOAT_EQ(run.temporalSigma, 0.0f);
    const CalibFrame f2 = calibFrame(run, s.light(1.2, 702).data(), 2, img.data(), st, 60, win);
    EXPECT_NEAR(f2.k, 1.2, 0.012);
    EXPECT_NEAR(run.temporalSigma, 1.5, 0.15);  // the read noise
    // A fit out of the guard's range (k 7): the previous frame's k.
    const CalibFrame f3 = calibFrame(run, s.light(7.0, 703).data(), 3, img.data(), st, 60, win);
    EXPECT_TRUE(f3.fallback);
    EXPECT_FLOAT_EQ(f3.k, f2.k);
    EXPECT_NEAR(run.temporalSigma, 1.5, 0.15);  // frames 1 and 2 only

    // No master: the valid pixels as samples, k 0, the star image without the dark terms.
    std::vector<uint8_t> valid(W * H / 8);
    calibFreeMask(W, H, nullptr, 0, valid.data());
    CalibRun none{W, H, valid.data(), nullptr, nullptr, kBias, work.data(), sw.data(), y.data(), r1.data()};
    const CalibFrame n1 = calibFrame(none, s.light(1.0, 711).data(), 1, img.data(), st, 60, win);
    EXPECT_FLOAT_EQ(n1.k, 0.0f);
    EXPECT_FALSE(n1.fallback);
    EXPECT_GE(n1.stars, 40);
    EXPECT_GT(n1.sigma, 1.0f);
    calibFrame(none, s.light(1.0, 712).data(), 2, img.data(), st, 60, win);
    EXPECT_NEAR(none.temporalSigma, 1.5, 0.2);  // the dark cancels between two frames

    // A dark run: no star image, the temporal sigma still measured.
    CalibRun dark{W, H, valid.data(), nullptr, nullptr, kBias, work.data(), nullptr, y.data(), r1.data()};
    EXPECT_EQ(calibFrame(dark, s.light(1.0, 721, false).data(), 1, nullptr, st, 60, win).stars, 0);
    calibFrame(dark, s.light(1.0, 722, false).data(), 2, nullptr, st, 60, win);
    EXPECT_NEAR(dark.temporalSigma, 1.5, 0.2);
}

// The device's yield hook (task watchdog, bench t10: a no-master frame starved IDLE0 past 5 s), never changing a result.
// No clock (the host): every 64 rows and after each pass. A clock (the device): once per 100 ms of work.
int yields = 0;
void countYield() { ++yields; }
int64_t fakeUs = 0;
int64_t fakeClock() { return fakeUs += 1000; }  // 1 ms a reading

TEST(CalibTest, LongLoopsYieldWithoutChangingTheResult)
{
    const Scene &s = scene();
    std::vector<int16_t> y(calibSampleCap(W, H)), r1(y.size());
    std::vector<int64_t> work(calibWorkWords(W));
    std::vector<float> sw(calibStarWork(W, H));
    std::vector<uint16_t> img(static_cast<size_t>(W / 2) * (H / 2));
    std::vector<uint8_t> valid(W * H / 8);
    calibFreeMask(W, H, nullptr, 0, valid.data());
    Star st[60];
    const auto frame = s.light(1.0, 731);
    CalibRun a{W, H, valid.data(), nullptr, nullptr, kBias, work.data(), sw.data(), y.data(), r1.data()};
    const CalibFrame plain = calibFrame(a, frame.data(), 1, img.data(), st, 60, calibStarWin(2));
    yields     = 0;
    calibYield = countYield;
    CalibRun b{W, H, valid.data(), nullptr, nullptr, kBias, work.data(), sw.data(), y.data(), r1.data()};
    const CalibFrame paced = calibFrame(b, frame.data(), 1, img.data(), st, 60, calibStarWin(2));
    const int byRows = yields;
    // hp samples, the star image's two passes and the near-star drop every 64 rows (14 + 7 + 7 + 14), plus the
    // frame sigma's four sample passes.
    EXPECT_GE(byRows, 14 + 7 + 7 + 14 + 4);
    EXPECT_EQ(paced.stars, plain.stars);
    EXPECT_FLOAT_EQ(paced.sigma, plain.sigma);
    EXPECT_FLOAT_EQ(paced.k, plain.k);
    // By time: a reading per row and per pass at 1 ms each, so about one yield per 100 rows or passes.
    yields       = 0;
    calibClockUs = fakeClock;
    CalibRun c{W, H, valid.data(), nullptr, nullptr, kBias, work.data(), sw.data(), y.data(), r1.data()};
    const CalibFrame timed = calibFrame(c, frame.data(), 1, img.data(), st, 60, calibStarWin(2));
    calibClockUs = nullptr;
    calibYield   = nullptr;
    EXPECT_GE(yields, 20);  // 948 + 474 + 474 + the drop's 948 row readings alone
    EXPECT_LT(yields, 60);
    EXPECT_EQ(timed.stars, plain.stars);
    EXPECT_FLOAT_EQ(timed.sigma, plain.sigma);
    EXPECT_GT(timed.us.hp, 0u);  // the step times come from the same clock
}

// A strip under 15 rows (948 % 16 leaves 4): scratch of exactly 3w floats (the floor of max(rows*w/5+1, 3w)) is enough.
TEST(CalibTest, StackRuleShortStripScratchFloor)
{
    Rng r(31);
    std::vector<float> S(static_cast<size_t>(W) * H);
    for (float &v : S)
        v = static_cast<float>(10 + 0.3 * r.n());
    S[static_cast<size_t>(945) * W + 600] += 8;  // not 946-947: their +2 neighbour reflects onto themselves
    std::vector<uint8_t> free(W * H / 8), mask((8 * W + 7) / 8);
    calibFreeMask(W, H, nullptr, 0, free.data());
    std::vector<int64_t> work(calibWorkWords(W));
    const size_t need = std::max(static_cast<size_t>(4) * W / 5 + 1, static_cast<size_t>(3) * W);
    ASSERT_EQ(need, static_cast<size_t>(3) * W);
    std::vector<float> scratch(need + 64, -7.0f), big(static_cast<size_t>(W) * H / 5 + 1);
    std::vector<float> out(static_cast<size_t>(4) * W), outBig(out.size());
    const CalibRule a = calibStackRule(S.data(), W, H, 0, 944, 948, free.data(), work.data(), mask.data(), scratch.data(),
                                       out.data());
    for (size_t i = need; i < scratch.size(); ++i)
        ASSERT_EQ(scratch[i], -7.0f) << i;  // nothing written past the floor
    const CalibRule b = calibStackRule(S.data(), W, H, 0, 944, 948, free.data(), work.data(), mask.data(), big.data(),
                                       outBig.data());
    EXPECT_EQ(a.hot, b.hot);
    EXPECT_GE(a.hot, 1);
    EXPECT_EQ(out, outBig);
}

namespace
{
struct Emitted
{
    std::vector<float> *img;
    int next = 0;
    bool inOrder = true;
    static bool put(void *c, int y0, float *rows, int n)
    {
        auto &e = *static_cast<Emitted *>(c);
        e.inOrder &= y0 == e.next && n % 2 == 0;
        e.next = y0 + n;
        std::copy(rows, rows + static_cast<size_t>(n) * W, e.img->begin() + static_cast<size_t>(y0) * W);
        return true;
    }
};
// The rule driver over a whole stack pushed in strips of r rows; the repaired image.
std::vector<float> ruleRun(const std::vector<float> &S, const std::vector<uint8_t> &free, int r, CalibRuleRun *res)
{
    std::vector<float> Sbuf(calibRuleCap(r) * W), out(static_cast<size_t>(r) * W), img(S.size(), -1);
    std::vector<int64_t> work(calibWorkWords(W));
    std::vector<uint8_t> mask(((r + 4) * W + 7) / 8);
    std::vector<float> scratch(std::max(static_cast<size_t>(r) * W / 5 + 1, static_cast<size_t>(3) * W));
    CalibRuleRun q{W, H, r, Sbuf.data(), free.data(), work.data(), mask.data(), scratch.data(), out.data()};
    Emitted e{&img};
    for (int y0 = 0; y0 < H; y0 += r)
    {
        const int n = std::min(r, H - y0);
        float *dst  = calibRuleNext(q, n);
        std::copy(S.begin() + static_cast<size_t>(y0) * W, S.begin() + static_cast<size_t>(y0 + n) * W, dst);
        EXPECT_TRUE(calibRuleAdd(q, n, Emitted::put, &e));
    }
    EXPECT_TRUE(e.inOrder);
    EXPECT_EQ(e.next, H);
    *res = q;
    return img;
}
}  // namespace

// The halo bookkeeping: pushed in strips of 40, 16 or 8 rows (stars and hot pixels on the part boundaries), the driver
// gives exactly the one-big-strip result where the sigma is the same everywhere (a noise-free stack: the 0.05 floor).
TEST(CalibTest, RuleRunEqualsOneBigStrip)
{
    std::vector<double> Sd(static_cast<size_t>(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            Sd[static_cast<size_t>(y) * W + x] = 10 + 3.0 * x / W + 2.0 * y / H;
    // Stars across the parts' boundaries of r = 40 (rows 22, 62, 102: the rule runs 18 rows behind) and of 16 and 8.
    const std::vector<StarDef> sd = {{300, 11.0f, 1.5f, 600}, {500, 30.75f, 1.0f, 400}, {200, 50.75f, 2.0f, 900},
                                     {400, 3.75f, 1.5f, 500}};
    std::vector<Star> st;
    for (const StarDef &d : sd)
    {
        Scene::addStar(Sd, d);
        st.push_back({d.x, d.y, d.flux});
    }
    std::vector<size_t> hotPx;
    for (int y : {21, 22, 23, 61, 62, 101, 102, 939, 944, 945})
    {
        const size_t p = static_cast<size_t>(y) * W + 900 + 8 * (y % 7);
        Sd[p] += 8;
        hotPx.push_back(p);
    }
    std::vector<float> S(Sd.begin(), Sd.end()), whole(S.size());
    std::vector<uint8_t> free(W * H / 8), mask((H + 4) * W / 8 + 1);
    calibFreeMask(W, H, st.data(), static_cast<int>(st.size()), free.data());
    std::vector<int64_t> work(calibWorkWords(W));
    std::vector<float> scratch(static_cast<size_t>(W) * H / 5 + 1);
    const CalibRule all =
        calibStackRule(S.data(), W, H, 0, 0, H, free.data(), work.data(), mask.data(), scratch.data(), whole.data());
    for (size_t p : hotPx)
        EXPECT_LT(std::fabs(whole[p] - S[p] + 8), 0.1) << p;
    for (int r : {40, 16, 8})
    {
        CalibRuleRun q{};
        const std::vector<float> got = ruleRun(S, free, r, &q);
        EXPECT_EQ(q.hot, all.hot) << r;
        EXPECT_EQ(q.cold, all.cold) << r;
        EXPECT_FLOAT_EQ(q.sigmaMin, all.sigma) << r;
        EXPECT_FLOAT_EQ(q.sigmaMax, all.sigma) << r;
        size_t differ = 0;
        for (size_t i = 0; i < got.size(); ++i)
            differ += got[i] != whole[i];
        EXPECT_EQ(differ, 0u) << r;
    }
}

// One frame's strip values: the calibration, the shift, the values written (the rejected share's denominator).
TEST(CalibTest, ApplyAndShiftRow)
{
    const uint8_t L[4]  = {70, 100, 255, 0};
    const uint16_t D[4] = {static_cast<uint16_t>(77 * 256), static_cast<uint16_t>(67 * 256), 0, 65535};
    float C[4];
    calibApply(L, D, 4, 67.0f, 0.5f, C);
    EXPECT_FLOAT_EQ(C[0], 70 - 67 - 0.5f * 10);
    EXPECT_FLOAT_EQ(C[1], 33.0f);
    EXPECT_FLOAT_EQ(C[2], 255 - 67 + 0.5f * 67);
    calibApply(L, nullptr, 4, 67.0f, 0.5f, C);  // no master: the raw values
    EXPECT_FLOAT_EQ(C[1], 100.0f);
    const float c[6] = {1.0f, 2.0f, 3.0f, -4.0f, 5.5f, 6.0f};
    int16_t out[6];
    EXPECT_EQ(calibShiftRow(c, 6, 100, 2, 0, out), 4);  // ref x takes frame x + 2
    EXPECT_EQ(out[0], 3 * 16);
    EXPECT_EQ(out[1], -4 * 16);
    EXPECT_EQ(out[3], 6 * 16);
    EXPECT_EQ(out[4], kCalibNone);
    EXPECT_EQ(out[5], kCalibNone);
    EXPECT_EQ(calibShiftRow(c, 6, 100, -2, 0, out), 4);
    EXPECT_EQ(out[0], kCalibNone);
    EXPECT_EQ(out[2], 16);
    // Calibrated at the sensor pixel, then shifted: a hot pixel at sensor x = 4 (200 ADU, 190 in the master, sky 10
    // above a black of 67) is gone at reference x = 2, which takes sensor x = 4.
    {
        const uint8_t Lh[8] = {77, 77, 77, 77, 200, 77, 77, 77};
        uint16_t Dh[8];
        for (uint16_t &d : Dh)
            d = 67 * 256;
        Dh[4] = 190 * 256;
        float Ch[8];
        int16_t vh[8];
        calibApply(Lh, Dh, 8, 67.0f, 1.0f, Ch);
        EXPECT_EQ(calibShiftRow(Ch, 8, 100, 2, 0, vh), 6);
        for (int x = 0; x < 6; ++x)
            EXPECT_EQ(vh[x], 10 * 16) << x;
        EXPECT_EQ(vh[6], kCalibNone);
    }
    // The sensor's border never shifts into the valid area (columns 64-1243, rows 12 and up); a border pixel keeps
    // what it takes.
    {
        std::vector<float> row(W, 5.0f);
        std::vector<int16_t> o(W);
        EXPECT_EQ(calibShiftRow(row.data(), W, 100, 2, 0, o.data()), W - 2 - 2);
        EXPECT_EQ(o[1241], 5 * 16);
        EXPECT_EQ(o[1242], kCalibNone);  // would take 1244
        EXPECT_EQ(o[1243], kCalibNone);
        EXPECT_EQ(o[1244], 5 * 16);  // invalid itself: takes 1246 as before
        EXPECT_EQ(o[1278], kCalibNone);  // outside the row
        EXPECT_EQ(o[62], 5 * 16);
        EXPECT_EQ(calibShiftRow(row.data(), W, 100, -2, 0, o.data()), W - 2 - 2);
        EXPECT_EQ(o[64], kCalibNone);  // would take 62
        EXPECT_EQ(o[65], kCalibNone);
        EXPECT_EQ(o[66], 5 * 16);
        EXPECT_EQ(calibShiftRow(row.data(), W, 12, 0, -2, o.data()), W - (1244 - 64));  // row 12 would take row 10
        EXPECT_EQ(o[100], kCalibNone);
        EXPECT_EQ(o[10], 5 * 16);
    }
    // rejected_pct: the clip's rejected values over the values written. 5 frames, 2 shifted out at one end: one hit.
    std::vector<int16_t> v(5 * 6);
    const float flat[6] = {10, 10, 10, 10, 10, 10};
    int values = 0;
    for (int i = 0; i < 5; ++i)
        values += calibShiftRow(flat, 6, 100, i < 2 ? 2 : 0, 0, v.data() + i * 6);
    v[4 * 6 + 1] = 50 * 16;
    float o[6];
    const uint32_t rej = calibCombine(v.data(), 5, 6, 0.5f, o);
    EXPECT_EQ(values, 26);
    EXPECT_EQ(rej, 1u);
    EXPECT_FLOAT_EQ(o[1], 10.0f);
    EXPECT_NEAR(100.0 * rej / values, 3.846, 1e-3);
}

// rejected_pct over the sensor's valid area only: values and rejections at invalid reference pixels (the border,
// which takes any frame pixel) are left out of both sides when asked (calibShiftRow validOnly, calibCombine and
// calibClipEnd y0).
TEST(CalibTest, RejectedShareValidOnly)
{
    const int W = kCalibW, N = 5;
    std::vector<float> row(W, 10.0f);
    std::vector<int16_t> v(static_cast<size_t>(N) * W);
    int all = 0, valid = 0;
    for (int i = 0; i < N; ++i)
    {
        all += calibShiftRow(row.data(), W, 100, 0, 0, v.data() + static_cast<size_t>(i) * W);
        valid += calibShiftRow(row.data(), W, 100, 0, 0, v.data() + static_cast<size_t>(i) * W, true);
    }
    EXPECT_EQ(all, N * W);
    EXPECT_EQ(valid, N * (kCalibValidX1 - kCalibValidX0));
    v[3 * static_cast<size_t>(W) + 10]  = 90 * 16;  // border column: rejected, not counted with y0
    v[3 * static_cast<size_t>(W) + 500] = 90 * 16;  // valid column
    std::vector<float> out(W);
    EXPECT_EQ(calibCombine(v.data(), N, W, 0.5f, out.data()), 2u);
    EXPECT_EQ(calibCombine(v.data(), N, W, 0.5f, out.data(), 100), 1u);
    EXPECT_EQ(calibCombine(v.data(), N, W, 0.5f, out.data(), 0), 0u);  // row 0 is above the valid rows
    // The two-pass end: one rejected value in each column, the border one left out.
    std::vector<float> mean(W, 10), sum(W, 40);
    std::vector<uint16_t> cnt(W, 5), kept(W, 4);
    EXPECT_EQ(calibClipEnd(W, mean.data(), cnt.data(), sum.data(), kept.data(), out.data()), static_cast<uint32_t>(W));
    EXPECT_EQ(calibClipEnd(W, mean.data(), cnt.data(), sum.data(), kept.data(), out.data(), 100),
              static_cast<uint32_t>(kCalibValidX1 - kCalibValidX0));
}

// The strip rows: R = clamp(2 MiB / (N x 2560), 8, 40), even; over 50 frames (two passes) the most.
TEST(CalibTest, StackStripRows)
{
    EXPECT_EQ(memStackRows(1), 40);
    EXPECT_EQ(memStackRows(4), 40);
    EXPECT_EQ(memStackRows(5), 40);
    EXPECT_EQ(memStackRows(20), 40);  // 2 MiB / (20 x 2560) = 40.96
    EXPECT_EQ(memStackRows(21), 38);  // 39.0: even
    EXPECT_EQ(memStackRows(50), 16);  // 16.4
    EXPECT_EQ(memStackRows(51), 40);  // two passes: no N-frame buffer
    EXPECT_EQ(memStackRows(999), 40);
    for (int n = 1; n <= 50; ++n)
    {
        EXPECT_EQ(memStackRows(n) % 2, 0) << n;
        EXPECT_LE(memStackStrip(n), 2u << 20) << n;
    }
}

// A synthetic 20-frame run through the stack task's host-testable steps strip by strip (calibApply, the list repair with
// its halo, calibShiftRow, calibCombine, the rule driver) against the reference done on whole frames (repair_frame,
// sigma_clip_mean, prot_rule): the combine equal, the rule within StackRule's tolerances. The top Hs rows of the frames
// (8 strips: the whole frame takes most of a minute in the native build); the frames' calibration and list repair see
// the whole frame's edges, the combined stack ends at Hs.
TEST(CalibTest, SyntheticRunMatchesReference)
{
    const Scene &s    = scene();
    const Prepped &pp = prep();
    const int N = 20, R = memStackRows(N), Hs = 8 * R;
    const size_t px = static_cast<size_t>(W) * Hs;
    const float ts = 1.5f, sf = 1.6f;
    const std::vector<uint32_t> hot(pp.hot.begin(), pp.hot.begin() + pp.p.nHot);
    std::vector<uint16_t> D(static_cast<size_t>(W) * H);
    for (size_t i = 0; i < D.size(); ++i)
        D[i] = static_cast<uint16_t>(std::lrint(std::min(255.0, s.X[i] + kBias) * 256));
    std::vector<std::vector<uint8_t>> Ls;
    std::vector<float> ks;
    for (int i = 0; i < N; ++i)
    {
        ks.push_back(static_cast<float>(1.0 + 0.02 * (i % 5)));
        Ls.push_back(s.light(ks.back(), 900 + i));
    }
    for (int j = 0; j < 30; ++j)  // hits in frame 6
        Ls[5][static_cast<size_t>(20 + 9 * j) * W + 300 + 29 * j] = 250;
    // Reference: whole frames, doubles, then the Link's storage step (ADU x 16).
    std::vector<int16_t> refV(static_cast<size_t>(N) * px);
    for (int i = 0; i < N; ++i)
    {
        std::vector<double> C(static_cast<size_t>(W) * H);
        for (size_t p = 0; p < C.size(); ++p)
            C[p] = Ls[i][p] - kBias - ks[i] * (D[p] / 256.0 - kBias);
        int nBad          = 0;
        const auto Crep = repairFrameRef(C, Ls[i], hot, sf, W, H, nBad);
        EXPECT_GT(nBad, 0);
        for (size_t p = 0; p < px; ++p)
            refV[static_cast<size_t>(i) * px + p] = static_cast<int16_t>(std::lrint(Crep[p] * 16));
    }
    std::set<size_t> hits;
    for (int j = 0; j < 30; ++j)
        hits.insert(static_cast<size_t>(20 + 9 * j) * W + 300 + 29 * j);
    // The reference combine at every 7th pixel and the hits (the whole frame would take most of a minute).
    auto sref = [&](size_t p) {
        std::vector<double> F(N);
        for (int i = 0; i < N; ++i)
            F[i] = refV[static_cast<size_t>(i) * px + p] / 16.0;
        return clipRef(F, ts).first;
    };
    // The Link: strips of R rows.
    std::vector<int16_t> v(static_cast<size_t>(N) * R * W);
    std::vector<float> C(static_cast<size_t>(R + 8) * W), Slink(px), img(px, -1);
    std::vector<uint8_t> flags(hot.size()), free(px / 8), mask(((R + 4) * W + 7) / 8);
    const std::vector<Star> st = s.starList();
    calibFreeMask(W, Hs, st.data(), static_cast<int>(st.size()), free.data());
    std::vector<float> Sbuf(calibRuleCap(R) * W), out(static_cast<size_t>(R) * W);
    std::vector<int64_t> work(calibWorkWords(W));
    std::vector<float> scratch(std::max(static_cast<size_t>(R) * W / 5 + 1, static_cast<size_t>(3) * W));
    CalibRuleRun q{W, Hs, R, Sbuf.data(), free.data(), work.data(), mask.data(), scratch.data(), out.data()};
    Emitted e{&img};
    uint64_t values = 0, rejected = 0;
    for (int y0 = 0; y0 < Hs; y0 += R)
    {
        const int n = std::min(R, Hs - y0), fa = std::max(y0 - 4, 0), fb = std::min(y0 + n + 4, H);
        const size_t m = static_cast<size_t>(n) * W;
        for (int i = 0; i < N; ++i)
        {
            const size_t a = static_cast<size_t>(fa) * W;
            calibApply(Ls[i].data() + a, D.data() + a, static_cast<size_t>(fb - fa) * W, kBias, ks[i], C.data());
            calibListRepair(C.data(), Ls[i].data() + a, W, H, fa, y0, y0 + n, hot.data(), hot.size(), sf, flags.data());
            for (int y = y0; y < y0 + n; ++y)
                values += calibShiftRow(C.data() + static_cast<size_t>(y - fa) * W, W, y, 0, 0,
                                        v.data() + i * m + static_cast<size_t>(y - y0) * W);
        }
        float *dst = calibRuleNext(q, n);
        rejected += calibCombine(v.data(), N, m, ts, dst);
        std::copy(dst, dst + m, Slink.begin() + static_cast<size_t>(y0) * W);
        ASSERT_TRUE(calibRuleAdd(q, n, Emitted::put, &e));
    }
    EXPECT_EQ(values, static_cast<uint64_t>(N) * px);
    size_t combDiff = 0;
    for (size_t p = 0; p < Slink.size(); p += 7)
        combDiff += std::fabs(Slink[p] - sref(p)) > 0.02;
    // Float against double: a k x X at a 1/32 ADU rounding edge moves a sample by 1/16, in every frame of that k at once
    // (the edge is the master's value): 4 frames here, 0.0125 in the mean. More only where it flips a clip decision.
    EXPECT_LE(combDiff, 5u);
    const double pct = 100.0 * rejected / values;
    EXPECT_GT(pct, 0.1);  // Gaussian tails plus the hits
    EXPECT_LT(pct, 1.0);
    for (size_t p : hits)  // the hits are gone
    {
        EXPECT_LT(std::fabs(Slink[p] - sref(p)), 0.02) << p;
        EXPECT_LT(Slink[p], 40.0f) << p;
    }
    // The rule on the Link's own combined stack, strip by strip against the whole-frame prot_rule.
    const RuleRef ref = protRuleRef(std::vector<double>(Slink.begin(), Slink.end()), fromBits(free, px), W, Hs);
    EXPECT_GE(q.sigmaMin, 0.94 * ref.sigma);
    EXPECT_LE(q.sigmaMax, 1.06 * ref.sigma);
    EXPECT_NEAR(q.hot, ref.hot, 3 + ref.hot / 50);
    EXPECT_NEAR(q.cold, ref.cold, 3 + ref.cold / 50);
    size_t differ = 0;
    for (size_t p = 0; p < img.size(); ++p)
        differ += std::fabs(img[p] - ref.out[p]) > 1e-4;
    EXPECT_LE(differ, 8u);  // a marginal pixel under a strip's own sigma (StackRule's tolerance)
}

// The per-frame calibration, the master prep, the list repair and the stack rule pinned byte for byte (m01 t02: the
// speed-up changes no output). Its own fixture from integer random numbers and exact float steps only (no libm), so the
// digests hold on any IEEE host; recorded from the path before the speed-up.
namespace
{
struct Digest
{
    uint64_t h = 1469598103934665603ull;
    template <class T> void add(const T *p, size_t n)
    {
        const auto *b = reinterpret_cast<const uint8_t *>(p);
        for (size_t i = 0; i < n * sizeof(T); ++i)
            h = (h ^ b[i]) * 1099511628211ull;
    }
    template <class T> void add(const T &v) { add(&v, 1); }
};
}  // namespace

TEST(CalibTest, OutputsPinned)
{
    std::mt19937 g(4242);
    std::vector<float> X(static_cast<size_t>(W) * H);
    for (float &v : X)  // one draw per statement: the order of operands is unspecified
    {
        v = static_cast<float>(g() % 2400) / 1024.f;
        if (g() % 300 == 0)
            v += 50.f + static_cast<float>(g() % 150);
    }
    // 30 stars: a 5x5 block of integer weights x flux / 64, at even sensor pixels.
    std::vector<int> sx, sy, sf;
    for (int i = 0; i < 30; ++i)
    {
        sx.push_back((80 + static_cast<int>(g() % 1100)) & ~1);
        sy.push_back((20 + static_cast<int>(g() % 900)) & ~1);
        sf.push_back(40 + static_cast<int>(g() % 400));
    }
    auto light = [&](float k, uint32_t seed, bool stars) {
        std::mt19937 n(seed);
        std::vector<uint8_t> L(X.size());
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const size_t i = static_cast<size_t>(y) * W + x;
                const float v  = 67.f + 8.f + static_cast<float>((x & 1) + 2 * (y & 1)) + static_cast<float>(x) / 512.f +
                                 k * X[i] + static_cast<float>(static_cast<int>(n() % 7) - 3);
                L[i] = static_cast<uint8_t>(std::max(0L, std::min(255L, std::lrint(v))));
            }
        for (size_t s = 0; stars && s < sx.size(); ++s)
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                {
                    uint8_t &p = L[static_cast<size_t>(sy[s] + dy) * W + sx[s] + dx];
                    p = static_cast<uint8_t>(std::min(255, p + sf[s] * (9 - dx * dx - dy * dy) / 64));
                }
        return L;
    };
    Digest d;
    // The master prep.
    std::vector<uint8_t> free(static_cast<size_t>(W) * H / 8);
    std::vector<int16_t> x(calibSampleCap(W, H)), binX(static_cast<size_t>(W / 2) * (H / 2));
    std::vector<uint32_t> hot(static_cast<size_t>(W) * H / 100 + 1);
    std::vector<int64_t> work(calibWorkWords(W));
    CalibPrep p{W, H, free.data(), x.data(), 0, hot.data(), hot.size(), 0, binX.data(), work.data(), 0, 0};
    Ring r1{&X}, r2{&X};
    calibPrepPass1(p, Ring::get, &r1);
    calibPrepPass2(p, Ring::get, &r2);
    d.add(free.data(), free.size());
    d.add(x.data(), p.nx);
    d.add(hot.data(), p.nHot);
    d.add(binX.data(), binX.size());
    d.add(p.freeBin);
    d.add(p.hotBin);
    const uint64_t prepDigest = d.h;
    // Frames: master (frame 3 a fallback: k below the guard), no master, a dark run.
    std::vector<int16_t> y(x.size()), r1s(x.size());
    std::vector<float> sw(calibStarWork(W, H));
    std::vector<uint16_t> img(binX.size());
    std::vector<uint8_t> valid(free.size());
    calibFreeMask(W, H, nullptr, 0, valid.data());
    Star st[60];
    const CalibWin win = calibStarWin(2);
    CalibRun runs[3] = {
        {W, H, free.data(), x.data(), binX.data(), 67.f, work.data(), sw.data(), y.data(), r1s.data()},
        {W, H, valid.data(), nullptr, nullptr, 67.f, work.data(), sw.data(), y.data(), r1s.data()},
        {W, H, valid.data(), nullptr, nullptr, 67.f, work.data(), nullptr, y.data(), r1s.data()}};
    int fallbacks = 0, found = 0;
    for (int ri = 0; ri < 3; ++ri)
        for (int f = 1; f <= 3; ++f)
        {
            const auto L       = light(f == 3 && ri == 0 ? 0.f : 1.25f, 100 * ri + f, ri < 2);  // frame 3: no dark, k 0
            const CalibFrame c = calibFrame(runs[ri], L.data(), f, ri < 2 ? img.data() : nullptr, st, 60, win);
            d.add(c.k);
            d.add(c.fallback);
            d.add(c.sigma);
            d.add(c.stars);
            d.add(st, static_cast<size_t>(c.stars));
            d.add(y.data(), y.size());
            d.add(runs[ri].temporalSigma);
            if (ri < 2)
                d.add(img.data(), img.size());
            fallbacks += c.fallback;
            found += c.stars;
        }
    EXPECT_EQ(fallbacks, 1);  // the fixture reaches the guard's path
    EXPECT_GT(found, 100);
    // The list repair and the stack rule on a calibrated frame.
    const auto L = light(1.25f, 900, true);
    std::vector<uint16_t> D(X.size());
    for (size_t i = 0; i < D.size(); ++i)
        D[i] = static_cast<uint16_t>(std::lrint(std::min(255.f, X[i] + 67.f) * 256));
    std::vector<float> C(X.size());
    calibApply(L.data(), D.data(), C.size(), 67.f, 1.25f, C.data());
    std::vector<uint8_t> flags(p.nHot);
    d.add(calibListRepair(C.data(), L.data(), W, H, 0, 0, H, hot.data(), p.nHot, 1.6f, flags.data()));
    d.add(C.data(), C.size());
    for (int i = 0; i < 200; ++i)
    {
        const size_t row = 20 + g() % 130;
        C[row * W + 70 + g() % 1150] += i % 2 ? -9.f : 12.f;
    }
    const int rows = 160;  // one strip (a whole frame is slow at -O0)
    std::vector<uint8_t> mask(static_cast<size_t>(rows + 4) * W / 8 + 1);
    std::vector<float> scratch(static_cast<size_t>(rows) * W / 5 + 1), out(static_cast<size_t>(rows) * W);
    const CalibRule rule = calibStackRule(C.data(), W, H, 0, 0, rows, valid.data(), work.data(), mask.data(),
                                          scratch.data(), out.data());
    d.add(rule.hot);
    d.add(rule.cold);
    d.add(rule.sigma);
    d.add(out.data(), out.size());
    EXPECT_EQ(prepDigest, 0xdddccff701b4b8e2ull) << std::hex << prepDigest;
    EXPECT_EQ(d.h, 0xf9fd95183d8904adull) << std::hex << d.h;
}
