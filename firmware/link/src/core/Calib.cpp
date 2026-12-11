// The device builds with -Os, which leaves the per-pixel helpers (calibBit, reflBox, the rounding, the bins, the
// selectRank lambdas) as calls in the hot loops; at O2 they inline. Host builds keep their own flags.
#if defined(__XTENSA__)
#pragma GCC optimize("O2")
#endif
#include "core/Calib.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace bridge
{
void (*calibYield)() = nullptr;
int64_t (*calibClockUs)() = nullptr;

namespace
{
// A long loop's row y (or one pass over the samples, pace()): calibYield every kYieldUs of work when the clock is set
// (the device), else every 64 rows and after each pass. The last yield's time, low 32 bits: the camera and stack tasks
// both pace, a race only moves one yield.
constexpr uint32_t kYieldUs = 100000;
std::atomic<uint32_t> lastYield{0};
void pace()
{
    if (!calibYield)
        return;
    if (calibClockUs)
    {
        if (static_cast<uint32_t>(calibClockUs()) - lastYield.load(std::memory_order_relaxed) < kYieldUs)
            return;
        calibYield();
        lastYield.store(static_cast<uint32_t>(calibClockUs()), std::memory_order_relaxed);
        return;
    }
    calibYield();
}
void pace(int y)
{
    if (calibYield && (calibClockUs || (y & 63) == 63))
        pace();
}

int64_t nowUs() { return calibClockUs ? calibClockUs() : 0; }
// The µs since t into acc, t moved on to now.
void lap(int64_t &t, uint32_t &acc)
{
    const int64_t n = nowUs();
    acc += static_cast<uint32_t>(n - t);
    t = n;
}

constexpr float kFix = 65536;  // the box sums' fixed point: exact rolling sums, no drift over 474 plane rows

// Edge rules, each where the reference uses it: scipy's uniform_filter "reflect" (edge repeated) for the box,
// np.pad "reflect" (edge not repeated) for same_colour_nb, nb_values' "the other side of the pixel" for the repairs.
// One reflection only: reflBox needs n >= 8 (planes of 8 px or more each way).
int reflBox(int q, int n) { return q < 0 ? -q - 1 : q >= n ? 2 * n - q - 1 : q; }
int reflPad(int i, int n) { return i < 0 ? -i : i >= n ? 2 * n - 2 - i : i; }
int reflNb(int i, int c, int s, int n) { return i < 0 ? c + s : i >= n ? c - s : i; }
int refl(bool pad, int i, int c, int s, int n) { return pad ? reflPad(i, n) : reflNb(i, c, s, n); }

// std::lrint, std::floor, std::fmin/fmax and float division are library calls on the ESP32-S3 (soft or out of line):
// the hot loops use these inline forms, equal to the library's for every input they get (checked over every float
// on the host, signalling NaNs aside, which no arithmetic makes).
// std::lrint under round to nearest even: 2^23 added to |v| < 2^23 rounds it to an integer exactly so.
long rnd(float v)
{
    const float a = std::fabs(v);
    if (!(a < 2147483648.f))
        return std::lrint(v);
    const long r = a < 8388608.f ? static_cast<long>((a + 8388608.f) - 8388608.f) : static_cast<long>(a);
    return v < 0 ? -r : r;
}
int ifloor(float v)  // static_cast<int>(std::floor(v)), |v| < 2^31
{
    const int i = static_cast<int>(v);
    return i > v ? i - 1 : i;
}
int16_t q16(float v)
{
    const long q = rnd(v * 16);
    return static_cast<int16_t>(q < -32767 ? -32767 : q > 32767 ? 32767 : q);
}
int32_t fix(float v)  // NaN as fmin's: 2047
{
    return static_cast<int32_t>(rnd((v < 2047.f ? (v > -2048.f ? v : -2048.f) : 2047.f) * kFix));
}
int bin16(float v)  // 1/16 ADU bins over -64..192 ADU, clamped (floor(v * 16) + 1024)
{
    const float t = v * 16;
    return !(t >= -1024.f) ? 0 : t >= 3072.f ? 4095 : ifloor(t) + 1024;
}
void setBit(uint8_t *bits, size_t i, bool on)
{
    if (on)
        bits[i >> 3] |= static_cast<uint8_t>(1u << (i & 7));
    else
        bits[i >> 3] &= static_cast<uint8_t>(~(1u << (i & 7)));
}

// The median of 8 (every same-colour neighbour median): Batcher's sorting network, then the mean of the middle two as
// medianOf's (std::nth_element is a call per pixel on the device).
float median8(const float *in)
{
    float v[8];
    std::copy(in, in + 8, v);
    auto cs = [&](int i, int j) {
        const float a = v[i], b = v[j];
        v[i] = b < a ? b : a;
        v[j] = b < a ? a : b;
    };
    cs(0, 1), cs(2, 3), cs(4, 5), cs(6, 7);
    cs(0, 2), cs(1, 3), cs(4, 6), cs(5, 7);
    cs(1, 2), cs(5, 6);
    cs(0, 4), cs(1, 5), cs(2, 6), cs(3, 7);
    cs(2, 4), cs(3, 5);
    cs(1, 2), cs(3, 4), cs(5, 6);
    return 0.5f * (v[4] + v[3]);
}

// np.median: the middle value, the mean of the two middle ones for an even count. Reorders v (n != 8).
float medianOf(float *v, size_t n)
{
    if (n == 8)
        return median8(v);
    if (n == 0)
        return 0;
    std::nth_element(v, v + n / 2, v + n);
    const float hi = v[n / 2];
    return n & 1 ? hi : 0.5f * (hi + *std::max_element(v, v + n / 2));
}

// The 8 same-colour neighbours (x +-2 on rows up, mid, dn already picked by the caller's edge rule).
template <class T> void nbSame(const T *up, const T *mid, const T *dn, int x, int w, bool pad, float *v)
{
    const int xl = refl(pad, x - 2, x, 2, w), xr = refl(pad, x + 2, x, 2, w);
    v[0] = up[xl], v[1] = up[x], v[2] = up[xr], v[3] = mid[xl], v[4] = mid[xr], v[5] = dn[xl], v[6] = dn[x],
    v[7] = dn[xr];
}

// The value of rank `rank` among the values each(cb) hands over, clamped to [lo, hi): two passes of a 256-bin
// histogram, the second inside the first's bin (resolution (hi - lo) / 65536). No buffer of the values.
template <class Each> float selectRank(Each each, size_t rank, float lo, float hi)
{
    uint32_t hist[256];
    const float d = (hi - lo) / 256;
    // A multiply for the division (a library call per sample on the device): equal when the span is a power of two
    // (madOf's 128 and 64), a division otherwise.
    int e;
    const bool pow2 = std::frexp(hi - lo, &e) == 0.5f;
    auto binOf      = [pow2](float v, float l, float dd, float inv) {
        const float b = pow2 ? (v - l) * inv : (v - l) / dd;
        return b < 0 ? 0 : b >= 255 ? 255 : static_cast<int>(b);
    };
    const float inv = 1 / d;
    std::fill(hist, hist + 256, 0u);
    each([&](float v) { ++hist[binOf(v, lo, d, inv)]; });
    pace();
    int b = 0;
    while (b < 255 && hist[b] <= rank)
        rank -= hist[b++];
    const float lo2 = lo + b * d, d2 = d / 256, inv2 = 1 / d2;
    std::fill(hist, hist + 256, 0u);
    each([&](float v) {
        if (binOf(v, lo, d, inv) == b)
            ++hist[binOf(v, lo2, d2, inv2)];
    });
    pace();
    int b2 = 0;
    while (b2 < 255 && hist[b2] <= rank)
        rank -= hist[b2++];
    return lo2 + (b2 + 0.5f) * d2;
}

// 1.4826 x the median absolute deviation from the median of the n values each(cb) hands over (ADU, |r| < 64).
template <class Each> float madOf(Each each, size_t n)
{
    if (n == 0)
        return 0;
    const float med = selectRank(each, n / 2, -64, 64);
    auto dev        = [&](auto cb) { each([&](float v) { cb(std::fabs(v - med)); }); };
    return 1.4826f * selectRank(dev, n / 2, 0, 64);
}

// Masked box mean per Bayer plane (highpass): rolling column sums of A*f and f over 15 plane rows per row parity,
// then a rolling 15-plane-column sum along the row. A row's sums need rows y-16..y+14 (y-14..y+14 on its first call).
struct Box
{
    int w, h;
    int64_t *af[2], *ff[2];
    int at[2];
};
Box boxOf(int64_t *work, int w, int h) { return Box{w, h, {work, work + w}, {work + 2 * w, work + 3 * w}, {-9, -9}}; }

// row(q): frame row q (uint8_t or float). out(x, bg) for x = 0..w-1 in order; bg() is the box mean at x.
template <class Row, class Out> void boxRow(Box &b, int y, Row row, const uint8_t *free, Out out)
{
    const int p = y & 1, pr = y >> 1, np = (b.h - p + 1) / 2;
    int64_t *af = b.af[p], *ff = b.ff[p];
    auto add = [&](int q, int sgn) {
        const int yy   = 2 * reflBox(q, np) + p;
        const auto *r  = row(yy);
        const size_t o = static_cast<size_t>(yy) * b.w;
        for (int x = 0; x < b.w; ++x)
            if (calibBit(free, o + x))
            {
                af[x] += sgn * fix(r[x]);
                ff[x] += sgn;
            }
    };
    if (b.at[p] == pr - 1)
    {
        add(pr + 7, 1);
        add(pr - 8, -1);
    }
    else
    {
        std::fill(af, af + b.w, 0);
        std::fill(ff, ff + b.w, 0);
        for (int d = -7; d <= 7; ++d)
            add(pr + d, 1);
    }
    b.at[p] = pr;
    // Both column parities side by side, so out() sees the row in raster order.
    const int n0 = (b.w + 1) / 2, n1 = b.w / 2;
    int64_t sa[2] = {0, 0}, sf[2] = {0, 0};
    for (int d = -7; d <= 7; ++d)
        for (int c = 0; c < 2; ++c)
        {
            const int x = 2 * reflBox(d, c ? n1 : n0) + c;
            sa[c] += af[x];
            sf[c] += ff[x];
        }
    for (int q = 0; q < n0; ++q)
        for (int c = 0; c < 2; ++c)
        {
            const int n = c ? n1 : n0;
            if (q >= n)
                continue;
            if (q > 0)
            {
                const int xi = 2 * reflBox(q + 7, n) + c, xo = 2 * reflBox(q - 8, n) + c;
                sa[c] += af[xi] - af[xo];
                sf[c] += ff[xi] - ff[xo];
            }
            // The mean only when out() asks (bg()): the sample paths need every 7th free pixel's, and on the device
            // each one is two int64-to-float conversions and two divisions.
            const int64_t a = sa[c], f = sf[c];
            out(2 * q + c, [a, f] { return f ? static_cast<float>(a) / kFix / static_cast<float>(f) : 0.f; });
        }
}

// boxRow for byte rows (hp(L)): plain integer sums, 16-bit column sums (15 x 255 fits) in the int64 work buffer, the
// row coming in and the row going out in one pass. bg() equals boxRow's to the bit: there a byte sum S went in as
// S x 2^16 and float(S x 2^16) / kFix is float(S) exactly (S < 2^24).
struct Box8
{
    int w, h;
    int16_t *af[2], *ff[2];
    int at[2];
};
Box8 box8Of(int64_t *work, int w, int h)
{
    auto *c = reinterpret_cast<int16_t *>(work);  // 4w halves of the 4w words calibWorkWords gives
    return Box8{w, h, {c, c + w}, {c + 2 * w, c + 3 * w}, {-9, -9}};
}
template <class Out> void boxRow8(Box8 &b, int y, const uint8_t *L, const uint8_t *free, Out out)
{
    const int p = y & 1, pr = y >> 1, np = (b.h - p + 1) / 2;
    int16_t *af = b.af[p], *ff = b.ff[p];
    auto rowAt  = [&](int q) { return 2 * reflBox(q, np) + p; };
    if (b.at[p] == pr - 1)
    {
        const size_t oi = static_cast<size_t>(rowAt(pr + 7)) * b.w, oo = static_cast<size_t>(rowAt(pr - 8)) * b.w;
        const uint8_t *ri = L + oi, *ro = L + oo;
        for (int x = 0; x < b.w; ++x)
        {
            if (calibBit(free, oi + x))
            {
                af[x] = static_cast<int16_t>(af[x] + ri[x]);
                ++ff[x];
            }
            if (calibBit(free, oo + x))
            {
                af[x] = static_cast<int16_t>(af[x] - ro[x]);
                --ff[x];
            }
        }
    }
    else
    {
        std::fill(af, af + b.w, 0);
        std::fill(ff, ff + b.w, 0);
        for (int d = -7; d <= 7; ++d)
        {
            const size_t o   = static_cast<size_t>(rowAt(pr + d)) * b.w;
            const uint8_t *r = L + o;
            for (int x = 0; x < b.w; ++x)
                if (calibBit(free, o + x))
                {
                    af[x] = static_cast<int16_t>(af[x] + r[x]);
                    ++ff[x];
                }
        }
    }
    b.at[p]      = pr;
    const int n0 = (b.w + 1) / 2, n1 = b.w / 2;
    int32_t sa[2] = {0, 0}, sf[2] = {0, 0};
    for (int d = -7; d <= 7; ++d)
        for (int c = 0; c < 2; ++c)
        {
            const int x = 2 * reflBox(d, c ? n1 : n0) + c;
            sa[c] += af[x];
            sf[c] += ff[x];
        }
    for (int q = 0; q < n0; ++q)
        for (int c = 0; c < 2; ++c)
        {
            const int n = c ? n1 : n0;
            if (q >= n)
                continue;
            if (q > 0)
            {
                const int xi = 2 * reflBox(q + 7, n) + c, xo = 2 * reflBox(q - 8, n) + c;
                sa[c] += af[xi] - af[xo];
                sf[c] += ff[xi] - ff[xo];
            }
            const int32_t a = sa[c], f = sf[c];
            out(2 * q + c, [a, f] { return f ? static_cast<float>(a) / static_cast<float>(f) : 0.f; });
        }
}
}  // namespace

bool calibValid(int x, int y) { return y >= kCalibValidY0 && x >= kCalibValidX0 && x < kCalibValidX1; }

int calibFrameMedian(const uint8_t *frame, size_t stride)
{
    static uint32_t hist[256];  // off the camera task's 8 KB stack (one caller at a time: the camera task)
    std::memset(hist, 0, sizeof(hist));
    uint32_t n         = 0;
    for (int y = 0; y < kCalibH; ++y)
        for (int x = 0; x < kCalibW; ++x)
            if (calibValid(x, y))
            {
                ++hist[frame[static_cast<size_t>(y) * stride + x]];
                ++n;
            }
    uint32_t acc = 0;
    for (int v = 0; v < 256; ++v)
        if ((acc += hist[v]) * 2 >= n)
            return v;
    return 255;
}

double calibBias(const int *medians, int n)
{
    if (n < 1)
        return -1;
    int v[64];
    n = n < 64 ? n : 64;
    std::copy(medians, medians + n, v);
    std::sort(v, v + n);
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

void calibHighpass(const float *a, int w, int h, int ya, int y0, int y1, const uint8_t *free, int64_t *work,
                   float *out)
{
    Box b    = boxOf(work, w, h);
    auto row = [&](int q) { return a + static_cast<size_t>(q - ya) * w; };
    for (int y = y0; y < y1; ++y)
    {
        const float *r = row(y);
        float *o       = out + static_cast<size_t>(y - y0) * w;
        boxRow(b, y, row, free, [&](int x, auto bg) { o[x] = r[x] - bg(); });
        pace(y);
    }
}

void calibPrepPass1(CalibPrep &p, CalibRowFn row, void *ctx)
{
    // Both 4096-bin histograms in one array: the X counts in the low 32 bits, the excess counts in the high 32.
    int64_t *hist = p.work;
    std::fill(hist, hist + 4096, 0);
    uint32_t nValid = 0;
    float v[8];
    p.usMedian = p.usBox = 0;
    for (int y = 0; y < p.h; ++y)
    {
        const float *dn = row(ctx, reflPad(y + 2, p.h)), *mid = row(ctx, y), *up = row(ctx, reflPad(y - 2, p.h));
        int64_t t = nowUs();
        for (int x = 0; x < p.w; ++x)
        {
            if (calibValid(x, y))
            {
                ++hist[bin16(mid[x])];
                ++nValid;
            }
            nbSame(up, mid, dn, x, p.w, true, v);
            hist[bin16(mid[x] - medianOf(v, 8))] += int64_t{1} << 32;
        }
        lap(t, p.usMedian);
        pace(y);
    }
    // The bin holding np.percentile's rank q (N - 1).
    auto rankBin = [&](int shift, uint32_t n, double q) {
        const int64_t r = n ? static_cast<int64_t>(q * (n - 1)) : 0;
        int64_t cum     = 0;
        int b           = 0;
        auto at         = [&](int i) { return (hist[i] >> shift) & 0xffffffff; };
        while (b < 4095 && cum + at(b) <= r)
            cum += at(b++);
        return b;
    };
    p.freeBin = rankBin(0, nValid, 0.999);
    p.hotBin  = rankBin(32, static_cast<uint32_t>(p.w) * p.h, 0.99);
}

void calibPrepPass2(CalibPrep &p, CalibRowFn row, void *ctx)
{
    Box b       = boxOf(p.work, p.w, p.h);
    auto rowOf  = [&](int q) { return row(ctx, q); };
    int freeTo  = 0;  // rows whose free bits are written
    size_t cnt  = 0;
    const int bw = p.w / 2;
    p.nx = p.nHot = 0;
    float v[8];
    for (int y = 0; y < p.h; ++y)
    {
        // The box reads free bits up to row y+14: write them as those rows come in.
        for (; freeTo <= std::min(y + 14, p.h - 1); ++freeTo)
        {
            const float *r = row(ctx, freeTo);
            for (int x = 0; x < p.w; ++x)
                setBit(p.free, static_cast<size_t>(freeTo) * p.w + x, calibValid(x, freeTo) && bin16(r[x]) < p.freeBin);
        }
        const float *mid = row(ctx, y);
        const size_t o   = static_cast<size_t>(y) * p.w;
        int64_t t        = nowUs();
        boxRow(b, y, rowOf, p.free, [&](int x, auto bg) {
            if (calibBit(p.free, o + x) && cnt++ % kCalibStride == 0)
                p.x[p.nx++] = q16(mid[x] - bg());
        });
        lap(t, p.usBox);
        const float *dn = row(ctx, reflPad(y + 2, p.h)), *up = row(ctx, reflPad(y - 2, p.h));
        t               = nowUs();
        for (int x = 0; x < p.w && p.nHot < p.hotCap; ++x)
        {
            nbSame(up, mid, dn, x, p.w, true, v);
            if (bin16(mid[x] - medianOf(v, 8)) > p.hotBin)
                p.hot[p.nHot++] = static_cast<uint32_t>(o + x);
        }
        lap(t, p.usMedian);
        if (y & 1 && y / 2 < p.h / 2)
        {
            const float *r0 = row(ctx, y - 1);
            int16_t *bx     = p.binX + static_cast<size_t>(y / 2) * bw;
            for (int cx = 0; cx < bw; ++cx)
                bx[cx] = q16(r0[2 * cx] + r0[2 * cx + 1] + mid[2 * cx] + mid[2 * cx + 1]);
        }
        pace(y);
    }
}

size_t calibHpSamples(const uint8_t *L, int w, int h, const uint8_t *free, int64_t *work, int16_t *y)
{
    Box8 b   = box8Of(work, w, h);
    size_t n = 0;
    int skip = 0;  // free pixels to the next sample (every kCalibStride-th, the first one too)
    for (int r = 0; r < h; ++r)
    {
        const uint8_t *row = L + static_cast<size_t>(r) * w;
        const size_t o     = static_cast<size_t>(r) * w;
        boxRow8(b, r, L, free, [&](int x, auto bg) {
            if (!calibBit(free, o + x))
                return;
            if (skip == 0)
            {
                y[n++] = q16(row[x] - bg());
                skip   = kCalibStride;
            }
            --skip;
        });
        pace(r);
    }
    return n;
}

CalibFit calibFitK(const int16_t *x, const int16_t *y, size_t n, float prevK)
{
    bool all  = true;  // fit 1 takes every sample
    float selK = 0, selThr = 0;
    auto in   = [&](size_t i) { return y[i] != kCalibNone && (all || std::fabs(y[i] - selK * x[i]) < selThr); };
    float k   = 0;
    size_t m  = 0;
    int64_t sxy = 0, sxx = 0, syy = 0;
    for (int fit = 0; fit < 3; ++fit)
    {
        sxy = sxx = syy = 0;
        m               = 0;
        for (size_t i = 0; i < n; ++i)
            if (in(i))
            {
                sxy += static_cast<int32_t>(x[i]) * y[i];
                sxx += static_cast<int32_t>(x[i]) * x[i];
                syy += static_cast<int32_t>(y[i]) * y[i];
                ++m;
            }
        pace();
        if (sxx == 0)
            return CalibFit{prevK, true, m, 0};
        k = static_cast<float>(static_cast<double>(sxy) / static_cast<double>(sxx));
        if (fit == 2)
            break;
        auto res      = [&](auto cb) {
            for (size_t i = 0; i < n; ++i)
                if (in(i))
                    cb((y[i] - k * x[i]) / 16);
        };
        const float s = madOf(res, m);
        selK          = k;
        selThr        = 4 * std::fmax(s, 0.3f) * 16;
        all           = false;
    }
    const double rss = static_cast<double>(syy) - 2.0 * k * static_cast<double>(sxy) +
                       static_cast<double>(k) * k * static_cast<double>(sxx);
    const float se   = m > 1 ? static_cast<float>(std::sqrt(std::fmax(rss, 0.0) / (m - 1) / static_cast<double>(sxx)))
                             : INFINITY;
    if (m < 2000 || !(k >= 0.2f && k <= 5.0f) || !(se <= 0.05f))
        return CalibFit{prevK, true, m, se};
    return CalibFit{k, false, m, se};
}

float calibFrameSigma(const int16_t *x, const int16_t *y, size_t n, float k)
{
    size_t m = 0;
    for (size_t i = 0; i < n; ++i)
        m += y[i] != kCalibNone;
    auto res = [&](auto cb) {
        for (size_t i = 0; i < n; ++i)
            if (y[i] != kCalibNone)
                cb((y[i] - k * x[i]) / 16);
    };
    return std::fmax(madOf(res, m), 0.3f);
}

void calibResidual(const int16_t *x, int16_t *y, size_t n, float k)
{
    for (size_t i = 0; i < n; ++i)
        if (y[i] != kCalibNone)
            y[i] = q16((y[i] - k * x[i]) / 16);
}

float calibTemporalSigma(const int16_t *r1, const int16_t *r2, size_t n)
{
    int64_t s = 0, s2 = 0;
    size_t m = 0;
    for (size_t i = 0; i < n; ++i)
    {
        if (r1[i] == kCalibNone || r2[i] == kCalibNone)
            continue;
        const int32_t d = std::max(-320, std::min(320, r2[i] - r1[i]));  // +-20 ADU
        s += d;
        s2 += d * d;
        ++m;
    }
    if (m == 0)
        return 0.3f;
    const double mean = static_cast<double>(s) / m, var = static_cast<double>(s2) / m - mean * mean;
    return std::fmax(static_cast<float>(std::sqrt(std::fmax(var, 0.0)) / 16 / std::sqrt(2.0)), 0.3f);
}

bool calibNearStar(int x, int y, const Star *s, int n)
{
    const float cx = static_cast<float>(x >> 1), cy = static_cast<float>(y >> 1);
    for (int i = 0; i < n; ++i)
        if (std::fabs(cx - s[i].x) <= 4 && std::fabs(cy - s[i].y) <= 4)
            return true;
    return false;
}

namespace
{
// The set bits of bits[o, o + n) (a nibble table: no popcount instruction on the device).
size_t bitsSet(const uint8_t *bits, size_t o, size_t n)
{
    static constexpr uint8_t kNib[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
    size_t c = 0, i = o;
    const size_t e = o + n;
    for (; i < e && (i & 7); ++i)
        c += calibBit(bits, i);
    for (; i + 8 <= e; i += 8)
        c += kNib[bits[i >> 3] & 15] + kNib[bits[i >> 3] >> 4];
    for (; i < e; ++i)
        c += calibBit(bits, i);
    return c;
}

bool rowNearStar(int y, const Star *s, int n)
{
    for (int i = 0; i < n; ++i)
        if (std::fabs(static_cast<float>(y >> 1) - s[i].y) <= 4)
            return true;
    return false;
}
}  // namespace

size_t calibDropNearStars(const uint8_t *free, int w, int h, const Star *s, int n, int16_t *y)
{
    size_t cnt = 0, dropped = 0;
    for (int r = 0; r < h; ++r)
    {
        const bool near = rowNearStar(r, s, n);
        const size_t o  = static_cast<size_t>(r) * w;
        if (!near)  // only the sample count moves on
        {
            cnt += bitsSet(free, o, static_cast<size_t>(w));
            pace(r);
            continue;
        }
        for (int x = 0; x < w; ++x)
            if (calibBit(free, o + x) && cnt++ % kCalibStride == 0 && near && calibNearStar(x, r, s, n))
            {
                int16_t &v = y[(cnt - 1) / kCalibStride];
                dropped += v != kCalibNone;
                v = kCalibNone;
            }
        pace(r);
    }
    return dropped;
}

void calibFreeMask(int w, int h, const Star *s, int n, uint8_t *bits)
{
    std::memset(bits, 0, (static_cast<size_t>(w) * h + 7) / 8);
    for (int y = 0; y < h; ++y)
    {
        const bool near = rowNearStar(y, s, n);
        for (int x = 0; x < w; ++x)
            if (calibValid(x, y) && !(near && calibNearStar(x, y, s, n)))
                setBit(bits, static_cast<size_t>(y) * w + x, true);
    }
}

void calibStarImage(const uint8_t *L, int w, int h, float bias, float k, const int16_t *binX, uint16_t *img,
                    float *work)
{
    const int bw = w / 2, bh = h / 2, gw = (bw + 15) / 16, gh = (bh + 15) / 16;
    float *grid = work, *tmp = work + gw * gh;
    // Pass 1: the calibrated sum per cell, ADU x kStarScale + 32768; 0 marks a cell with an invalid pixel.
    for (int cy = 0; cy < bh; ++cy)
    {
        pace(cy);
        for (int cx = 0; cx < bw; ++cx)
        {
            const size_t c = static_cast<size_t>(cy) * bw + cx;
            if (!calibValid(2 * cx, 2 * cy) || !calibValid(2 * cx + 1, 2 * cy + 1))
            {
                img[c] = 0;
                continue;
            }
            const uint8_t *p = L + static_cast<size_t>(2 * cy) * w + 2 * cx;
            float v          = p[0] + p[1] + p[w] + p[w + 1] - 4 * bias;
            if (binX)
                v -= k * binX[c] / 16;
            img[c] = static_cast<uint16_t>(std::max(1L, std::min(65535L, rnd(v * kStarScale) + 32768)));
        }
    }
    // Local background: the median of each 16x16 block's valid cells.
    for (int gy = 0; gy < gh; ++gy)
        for (int gx = 0; gx < gw; ++gx)
        {
            size_t m = 0;
            for (int cy = gy * 16; cy < std::min(bh, gy * 16 + 16); ++cy)
                for (int cx = gx * 16; cx < std::min(bw, gx * 16 + 16); ++cx)
                    if (const uint16_t v = img[static_cast<size_t>(cy) * bw + cx])
                        tmp[m++] = v;
            grid[gy * gw + gx] = m ? medianOf(tmp, m) - 32768 : NAN;
        }
    // Pass 2: minus the background interpolated between block centres (over the blocks that have one).
    for (int cy = 0; cy < bh; ++cy)
    {
        pace(cy);
        const float fy = (cy + 0.5f) / 16 - 0.5f;
        const int y0   = ifloor(fy);
        const float ty = fy - y0;
        for (int cx = 0; cx < bw; ++cx)
        {
            uint16_t &o = img[static_cast<size_t>(cy) * bw + cx];
            if (o == 0)
            {
                o = kStarPed;
                continue;
            }
            const float fx = (cx + 0.5f) / 16 - 0.5f;
            const int x0   = ifloor(fx);
            const float tx = fx - x0;
            float sw = 0, sg = 0;
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i)
                {
                    const int gx = x0 + i, gy = y0 + j;
                    if (gx < 0 || gy < 0 || gx >= gw || gy >= gh || std::isnan(grid[gy * gw + gx]))
                        continue;
                    const float wt = (i ? tx : 1 - tx) * (j ? ty : 1 - ty);
                    sw += wt;
                    sg += wt * grid[gy * gw + gx];
                }
            const float bg = sw == 1 ? sg : sw > 0 ? sg / sw : 0;  // the weights sum to 1 exactly inside: no division
            o = static_cast<uint16_t>(std::max(0L, std::min(65535L, rnd(o - 32768 - bg) + kStarPed)));
        }
    }
}

int calibMasterCheck(Star *s, int n, const int16_t *binX, int bw, int bh, float k)
{
    int kept = 0;
    for (int i = 0; i < n; ++i)
    {
        const int cx = std::max(0, std::min(bw - 1, static_cast<int>(std::lrint(s[i].x))));
        const int cy = std::max(0, std::min(bh - 1, static_cast<int>(std::lrint(s[i].y))));
        float ring[16];
        size_t m = 0;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
            {
                const int x = cx + dx, y = cy + dy;
                if ((std::abs(dx) == 2 || std::abs(dy) == 2) && x >= 0 && y >= 0 && x < bw && y < bh)
                    ring[m++] = binX[static_cast<size_t>(y) * bw + x];
            }
        const float dark = k * (binX[static_cast<size_t>(cy) * bw + cx] - medianOf(ring, m)) / 16;
        if (!(dark > 0.3f * s[i].flux / kStarScale))
            s[kept++] = s[i];
    }
    return kept;
}

int calibListRepair(float *C, const uint8_t *L, int w, int h, int ya, int y0, int y1, const uint32_t *hot,
                    size_t nHot, float sf, uint8_t *flags)
{
    auto at       = [&](int x, int y) -> float & { return C[static_cast<size_t>(y - ya) * w + x]; };
    auto nbAt     = [&](uint32_t p, float *v, uint32_t *idx) {
        const int x = static_cast<int>(p % w), y = static_cast<int>(p / w);
        int i       = 0;
        for (int dy = -2; dy <= 2; dy += 2)
            for (int dx = -2; dx <= 2; dx += 2)
                if (dy || dx)
                {
                    const int yy = reflNb(y + dy, y, 2, h), xx = reflNb(x + dx, x, 2, w);
                    v[i]         = at(xx, yy);
                    if (idx)
                        idx[i] = static_cast<uint32_t>(yy) * w + xx;
                    ++i;
                }
    };
    auto rowIdx  = [&](int y) {
        return static_cast<size_t>(std::lower_bound(hot, hot + nHot, static_cast<uint32_t>(y) * w) - hot);
    };
    const size_t i0 = rowIdx(std::max(y0 - 2, 0)), i1 = rowIdx(std::min(y1 + 2, h));
    float v[8];
    uint32_t idx[8];
    // Decide on the unrepaired rows first (2 rows beyond the strip: a bad neighbour across its edge is left out).
    for (size_t i = i0; i < i1; ++i)
    {
        const uint32_t p = hot[i];
        nbAt(p, v, nullptr);
        const float c = at(static_cast<int>(p % w), static_cast<int>(p / w));
        flags[i - i0] = (c - medianOf(v, 8) > 3 * sf) || L[p - static_cast<size_t>(ya) * w] >= 255;
    }
    int bad = 0;
    for (size_t i = rowIdx(y0), e = rowIdx(y1); i < e; ++i)
    {
        if (!flags[i - i0])
            continue;
        ++bad;
        nbAt(hot[i], v, idx);
        size_t m = 0;
        for (int j = 0; j < 8; ++j)
        {
            const uint32_t *f = std::lower_bound(hot + i0, hot + i1, idx[j]);
            if (!(f != hot + i1 && *f == idx[j] && flags[f - hot - i0]))
                v[m++] = v[j];
        }
        if (m)
            at(static_cast<int>(hot[i] % w), static_cast<int>(hot[i] / w)) = medianOf(v, m);
    }
    return bad;
}

CalibRule calibStackRule(const float *S, int w, int h, int ya, int y0, int y1, const uint8_t *free, int64_t *work,
                         uint8_t *mask, float *scratch, float *out)
{
    CalibRule res{0, 0, 0};
    auto row = [&](int q) { return S + static_cast<size_t>(q - ya) * w; };
    // Sigma: every 5th free pixel of the strip's own rows.
    Box b      = boxOf(work, w, h);
    size_t cnt = 0, ns = 0;
    for (int y = y0; y < y1; ++y)
    {
        const float *r = row(y);
        const size_t o = static_cast<size_t>(y) * w;
        boxRow(b, y, row, free, [&](int x, auto bg) {
            if (calibBit(free, o + x) && cnt++ % 5 == 0)
                scratch[ns++] = r[x] - bg();
        });
        pace(y);
    }
    float med = medianOf(scratch, ns);
    for (size_t i = 0; i < ns; ++i)
        scratch[i] = std::fabs(scratch[i] - med);
    const float sigma = res.sigma = std::fmax(1.4826f * medianOf(scratch, ns), 0.05f);
    // Masks on rows [ma, mb), all from the unrepaired rows. The mask runs one row behind the box: the adjacent test
    // takes each photosite above its own plane's background, rows y-1..y+1 in a 3-row ring (scratch is free now).
    const int ma = std::max(y0 - 2, 0), mb = std::min(y1 + 2, h);
    std::memset(mask, 0, (static_cast<size_t>(mb - ma) * w + 7) / 8);
    b         = boxOf(work, w, h);
    int bgTo  = std::max(ma - 1, 0);  // next background row to compute
    auto bgOf = [&](int q) { return scratch + static_cast<size_t>(q % 3) * w; };
    float v[8];
    for (int y = ma; y < mb; ++y)
    {
        for (; bgTo <= std::min(y + 1, h - 1); ++bgTo)
        {
            float *g = bgOf(bgTo);
            boxRow(b, bgTo, row, free, [&](int x, auto bg) { g[x] = bg(); });
        }
        pace(y);
        const int yu = reflPad(y - 1, h), yd = reflPad(y + 1, h);
        const float *mid = row(y), *up = row(reflPad(y - 2, h)), *dn = row(reflPad(y + 2, h));
        const float *u1 = row(yu), *d1 = row(yd), *gu = bgOf(yu), *gm = bgOf(y), *gd = bgOf(yd);
        const bool core = y >= y0 && y < y1;
        for (int x = 0; x < w; ++x)
        {
            nbSame(up, mid, dn, x, w, true, v);
            const float s = mid[x], bg = gm[x], mx = *std::max_element(v, v + 8), mn = *std::min_element(v, v + 8);
            bool hot = s - mx > 6 * sigma;
            const bool cold = mn - s > 4 * sigma;
            if (hot)
            {
                const int xl = reflPad(x - 1, w), xr = reflPad(x + 1, w);
                const float adj = (u1[xl] - gu[xl] + u1[x] - gu[x] + u1[xr] - gu[xr] + mid[xl] - gm[xl] + mid[xr] -
                                   gm[xr] + d1[xl] - gd[xl] + d1[x] - gd[x] + d1[xr] - gd[xr]) /
                                  8;
                if (medianOf(v, 8) - bg > 1.5f * sigma || adj > std::fmax(1.2f * sigma, 0.08f * (s - bg)))
                    hot = false;
            }
            if (hot || cold)
                setBit(mask, static_cast<size_t>(y - ma) * w + x, true);
            if (core)
            {
                res.hot += hot;
                res.cold += cold;
            }
        }
    }
    // One repair of both masks (repair_at), into out.
    std::memcpy(out, row(y0), sizeof(float) * static_cast<size_t>(y1 - y0) * w);
    auto masked = [&](int x, int y) { return calibBit(mask, static_cast<size_t>(y - ma) * w + x); };
    for (int y = y0; y < y1; ++y)
        for (int x = 0; x < w; ++x)
        {
            if (!masked(x, y))
                continue;
            size_t m = 0;
            for (int dy = -2; dy <= 2; dy += 2)
                for (int dx = -2; dx <= 2; dx += 2)
                    if (dy || dx)
                    {
                        const int yy = reflNb(y + dy, y, 2, h), xx = reflNb(x + dx, x, 2, w);
                        if (!masked(xx, yy))
                            v[m++] = row(yy)[xx];
                    }
            if (m)
                out[static_cast<size_t>(y - y0) * w + x] = medianOf(v, m);
        }
    return res;
}

float *calibRuleNext(CalibRuleRun &q, int n)
{
    if (q.sb + n > q.sa + static_cast<int>(calibRuleCap(q.r)))
    {
        const int keep = std::max(q.next - kCalibHalo, 0);  // the next part's halo above it
        std::memmove(q.S, q.S + static_cast<size_t>(keep - q.sa) * q.w, sizeof(float) * static_cast<size_t>(q.sb - keep) * q.w);
        q.sa = keep;
    }
    return q.S + static_cast<size_t>(q.sb - q.sa) * q.w;
}

bool calibRuleAdd(CalibRuleRun &q, int n, CalibEmit emit, void *ctx)
{
    q.sb += n;
    const int end = q.sb >= q.h ? q.h : q.sb - kCalibLag;
    while (q.next < end)
    {
        const int y1      = std::min(end, q.next + q.r);
        const CalibRule c = calibStackRule(q.S, q.w, q.h, q.sa, q.next, y1, q.free, q.work, q.mask, q.scratch, q.out);
        q.sigmaMin = q.next == 0 ? c.sigma : std::fmin(q.sigmaMin, c.sigma);
        q.sigmaMax = std::fmax(q.sigmaMax, c.sigma);
        q.hot += c.hot;
        q.cold += c.cold;
        if (!emit(ctx, q.next, q.out, y1 - q.next))
            return false;
        q.next = y1;
    }
    return true;
}

void calibApply(const uint8_t *L, const uint16_t *D, size_t n, float bias, float k, float *C)
{
    for (size_t i = 0; i < n; ++i)
        C[i] = D ? L[i] - bias - k * (D[i] / 256.f - bias) : L[i];
}

int calibShiftRow(const float *C, int w, int y, int dx, int dy, int16_t *out, bool validOnly)
{
    int got = 0;
    for (int x = 0; x < w; ++x)
    {
        const int s   = x + dx;
        const bool ok = s >= 0 && s < w && (calibValid(s, y + dy) || !calibValid(x, y));
        out[x]        = ok ? q16(C[s]) : kCalibNone;
        got += ok && (!validOnly || calibValid(x, y));
    }
    return got;
}

namespace
{
// Whether value j of rows y0... counts in the rejected share (y0 < 0: every value).
bool counted(size_t j, int y0)
{
    return y0 < 0 || calibValid(static_cast<int>(j % kCalibW), y0 + static_cast<int>(j / kCalibW));
}
}  // namespace

uint32_t calibCombine(const int16_t *v, int n, size_t m, float floorAdu, float *out, int y0)
{
    if (n < 1 || n > 50)
        return kCalibRefused;
    float a[50], t[50];
    bool keep[50];
    uint32_t rejected = 0;
    for (size_t j = 0; j < m; ++j)
    {
        int c = 0;
        for (int i = 0; i < n; ++i)
            if (const int16_t s = v[static_cast<size_t>(i) * m + j]; s != kCalibNone)
                a[c++] = s / 16.f;
        if (c == 0)
        {
            out[j] = 0;
            continue;
        }
        if (c <= 4)
        {
            float s = 0;
            for (int i = 0; i < c; ++i)
                s += a[i];
            out[j] = s / c;
            continue;
        }
        int kc = c;
        std::fill(keep, keep + c, true);
        for (int it = 0; it < 3 && kc; ++it)
        {
            size_t q = 0;
            for (int i = 0; i < c; ++i)
                if (keep[i])
                    t[q++] = a[i];
            const float med = medianOf(t, q);
            q               = 0;
            for (int i = 0; i < c; ++i)
                if (keep[i])
                    t[q++] = std::fabs(a[i] - med);
            const float s = std::fmax(1.4826f * medianOf(t, q), floorAdu);
            kc            = 0;
            for (int i = 0; i < c; ++i)
                kc += keep[i] = std::fabs(a[i] - med) <= 3 * s;
        }
        if (counted(j, y0))
            rejected += c - kc;
        if (kc)
        {
            float s = 0;
            for (int i = 0; i < c; ++i)
                if (keep[i])
                    s += a[i];
            out[j] = s / kc;
        }
        else
            out[j] = medianOf(a, c);
    }
    return rejected;
}

void calibWelford(const int16_t *v, size_t m, float *mean, float *m2, uint16_t *cnt)
{
    for (size_t j = 0; j < m; ++j)
    {
        if (v[j] == kCalibNone)
            continue;
        const float x = v[j] / 16.f, d = x - mean[j];
        mean[j] += d / ++cnt[j];
        m2[j] += d * (x - mean[j]);
    }
}

void calibClipAdd(const int16_t *v, size_t m, const float *mean, const float *m2, const uint16_t *cnt, float floorAdu,
                  float *sum, uint16_t *kept)
{
    for (size_t j = 0; j < m; ++j)
    {
        if (v[j] == kCalibNone || !cnt[j])
            continue;
        const float x = v[j] / 16.f, s = std::fmax(std::sqrt(m2[j] / cnt[j]), floorAdu);
        if (std::fabs(x - mean[j]) <= 3 * s)
        {
            sum[j] += x;
            ++kept[j];
        }
    }
}

uint32_t calibClipEnd(size_t m, const float *mean, const uint16_t *cnt, const float *sum, const uint16_t *kept,
                      float *out, int y0)
{
    uint32_t rejected = 0;
    for (size_t j = 0; j < m; ++j)
    {
        out[j] = kept[j] ? sum[j] / kept[j] : cnt[j] ? mean[j] : 0;
        if (counted(j, y0))
            rejected += cnt[j] - kept[j];
    }
    return rejected;
}

void calibMasterRows(const uint8_t *be32, size_t n, float bias, float *x)
{
    for (size_t i = 0; i < n; ++i)
    {
        const uint32_t u = (static_cast<uint32_t>(be32[4 * i]) << 24) | (static_cast<uint32_t>(be32[4 * i + 1]) << 16) |
                           (static_cast<uint32_t>(be32[4 * i + 2]) << 8) | be32[4 * i + 3];
        float v;
        std::memcpy(&v, &u, sizeof(v));
        x[i] = std::isnan(v) ? 0 : v * 255 - bias;
    }
}

CalibFrame calibFrame(CalibRun &r, const uint8_t *L, int frame, uint16_t *img, Star *stars, int max, CalibWin win)
{
    CalibSteps us{};
    int64_t t      = nowUs();
    const size_t n = calibHpSamples(L, r.w, r.h, r.free, r.work, r.y);
    lap(t, us.hp);
    CalibFit fit{0, false, n, 0};
    if (r.x)
        fit = calibFitK(r.x, r.y, n, r.k);
    lap(t, us.fit);
    int ns = 0;
    if (r.starWork)
    {
        calibStarImage(L, r.w, r.h, r.bias, fit.k, r.binX, img, r.starWork);
        lap(t, us.starImage);
        ns = stackFindStars(img, r.w / 2, r.h / 2, stars, max, win.x0, win.y0, win.x1, win.y1);
        if (r.binX)
            ns = calibMasterCheck(stars, ns, r.binX, r.w / 2, r.h / 2, fit.k);
        lap(t, us.search);
        calibDropNearStars(r.free, r.w, r.h, stars, ns, r.y);
        lap(t, us.drop);
        if (r.x)
        {
            const CalibFit first = fit;
            fit = calibFitK(r.x, r.y, n, r.k);
            if (fit.fallback && !first.fallback)  // the stars took too many samples: this frame's own first fit
                fit = first;
        }
        lap(t, us.fit);
    }
    // No master: X = 0, so r = y (k 0: x is read but adds nothing).
    const int16_t *x  = r.x ? r.x : r.y;
    const float sigma = calibFrameSigma(x, r.y, n, fit.k);
    if (r.r1 && frame <= 2)
    {
        if (r.x)
            calibResidual(r.x, r.y, n, fit.k);
        if (frame == 1)
            std::memcpy(r.r1, r.y, n * sizeof(int16_t));
        else
            r.temporalSigma = calibTemporalSigma(r.r1, r.y, n);
    }
    if (r.x)
        r.k = fit.k;
    lap(t, us.sigma);
    return CalibFrame{fit.k, fit.fallback, sigma, ns, us};
}
}  // namespace bridge
