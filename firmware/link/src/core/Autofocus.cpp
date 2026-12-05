#include "core/Autofocus.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/JsonLite.hpp"

namespace bridge
{
namespace
{
constexpr float kDetect   = 4;     // brightest 3x3 box mean over the median, in noise sigmas
constexpr float kBgRing   = 5;     // background ring: aperture + 1 .. aperture + this
constexpr float kFitSpan  = 2.5f;  // fit samples within this factor of the smallest HFD
constexpr float kVDepth   = 1.1f;  // both sweep ends at least this factor over the smallest HFD

struct Img
{
    const uint8_t *g;
    int w, h;
    int at(int x, int y) const { return g[y * w + x]; }
};

int histMedian(const uint32_t *hist, uint32_t n)
{
    const uint32_t half = (n + 1) / 2;
    uint32_t acc        = 0;
    for (int i = 0; i < 256; ++i)
        if ((acc += hist[i]) >= half)
            return i;
    return 255;
}

// A circle of radius r around (cx, cy) lies inside the image.
bool inside(const Img &im, float cx, float cy, float r)
{
    return cx - r >= 0 && cy - r >= 0 && cx + r <= static_cast<float>(im.w - 1) && cy + r <= static_cast<float>(im.h - 1);
}

// Calls f(x, y, d) for every pixel with r0 <= d < r1 from (cx, cy); the caller has checked inside(r1).
template <class F>
void ring(const Img &im, float cx, float cy, float r0, float r1, F f)
{
    const int x0 = static_cast<int>(std::floor(cx - r1)), x1 = static_cast<int>(std::ceil(cx + r1));
    const int y0 = static_cast<int>(std::floor(cy - r1)), y1 = static_cast<int>(std::ceil(cy + r1));
    for (int y = std::max(0, y0); y <= std::min(im.h - 1, y1); ++y)
        for (int x = std::max(0, x0); x <= std::min(im.w - 1, x1); ++x)
        {
            const float dx = static_cast<float>(x) - cx, dy = static_cast<float>(y) - cy;
            const float d2 = dx * dx + dy * dy;
            if (d2 >= r0 * r0 && d2 < r1 * r1)
                f(x, y, std::sqrt(d2));
        }
}

// Flux centroid of the pixels within r that are over `floorV`; unchanged when there are none.
void centroid(const Img &im, float floorV, float &cx, float &cy, float r)
{
    double sw = 0, sx = 0, sy = 0;
    ring(im, cx, cy, 0, r, [&](int x, int y, float) {
        const float v = static_cast<float>(im.at(x, y)) - floorV;
        if (v > 0)
        {
            sw += v;
            sx += static_cast<double>(v) * x;
            sy += static_cast<double>(v) * y;
        }
    });
    if (sw > 0)
    {
        cx = static_cast<float>(sx / sw);
        cy = static_cast<float>(sy / sw);
    }
}

// Background of the ring r0 <= d < r1: the mean of its pixels within 3 noise sigmas of its median (a mean, so not
// rounded to whole counts; clipped, so a star or a donut arc crossing the ring does not count). n: pixels in the ring.
float ringBackground(const Img &im, float cx, float cy, float r0, float r1, float noise, int &n)
{
    uint32_t hist[256] = {};
    uint32_t cnt       = 0;
    ring(im, cx, cy, r0, r1, [&](int x, int y, float) {
        ++hist[im.at(x, y)];
        ++cnt;
    });
    n = static_cast<int>(cnt);
    if (cnt == 0)
        return 0;
    const int med = histMedian(hist, cnt);
    const int lo = std::max(0, med - static_cast<int>(std::ceil(3 * noise)));
    const int hi = std::min(255, med + static_cast<int>(std::ceil(3 * noise)));
    double sum = 0;
    uint32_t k = 0;
    for (int v = lo; v <= hi; ++v)
    {
        sum += static_cast<double>(v) * hist[v];
        k += hist[v];
    }
    return static_cast<float>(sum / k);  // k >= 1: the median's own bin
}

double det3(const double m[3][3])
{
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}
}  // namespace

StarMeasure measureStar(uint8_t *g, int w, int h)
{
    StarMeasure r{};
    if (g == nullptr || w < 16 || h < 16)
        return r;
    const uint32_t n = static_cast<uint32_t>(w) * static_cast<uint32_t>(h);

    // Background and noise of the whole crop: median and MAD.
    uint32_t hist[256] = {};
    for (uint32_t i = 0; i < n; ++i)
        ++hist[g[i]];
    const int med     = histMedian(hist, n);
    uint32_t dev[256] = {};
    for (int v = 0; v < 256; ++v)
        dev[std::abs(v - med)] += hist[v];
    const float noise = std::max(1.0f, 1.4826f * static_cast<float>(histMedian(dev, n)));
    r.noise           = noise;

    // Hot pixels: far brighter than every neighbour (a star, even a sharp one, spreads into them). Flattened in place.
    const float hot = static_cast<float>(med) + 5 * noise;
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x)
        {
            uint8_t &v = g[y * w + x];
            if (v <= hot)
                continue;
            int m = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (dx || dy)
                        m = std::max(m, static_cast<int>(g[(y + dy) * w + x + dx]));
            if (3 * (m - med) < v - med)
                v = static_cast<uint8_t>(m);
        }

    // The star: the brightest 3x3 box.
    const Img im{g, w, h};
    int best = -1, px = 0, py = 0;
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x)
        {
            int s = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    s += im.at(x + dx, y + dy);
            if (s > best)
            {
                best = s;
                px   = x;
                py   = y;
            }
        }
    if (static_cast<float>(best) / 9 - static_cast<float>(med) < kDetect * noise)
        return r;
    int peak = 0;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            peak = std::max(peak, im.at(px + dx, py + dy));
    const float peakAbove = static_cast<float>(peak - med);

    // Grow the aperture, re-centring on the centroid, until it holds the peak and the ring just inside its edge
    // [rad, rad+2) is no brighter than the background around it (ringBackground of [rad+2, rad+kBgRing)): a sky
    // gradient averages out of both rings, and the clipped mean ignores a donut arc crossing the outer one. A defocused
    // donut starts on its ring and walks to its middle as the aperture takes in more of it; "holds the peak" keeps an
    // aperture that sits in the donut's dark hole growing.
    float cx = static_cast<float>(px), cy = static_cast<float>(py), rad = 3;
    const float floor0 = static_cast<float>(med) + noise;
    for (;;)
    {
        if (!inside(im, cx, cy, rad + kBgRing))
            return r;
        for (int i = 0; i < 3; ++i)
            centroid(im, floor0, cx, cy, rad);
        if (!inside(im, cx, cy, rad + kBgRing))
            return r;
        double sum = 0;
        int n1     = 0;
        ring(im, cx, cy, rad, rad + 2, [&](int x, int y, float) {
            sum += im.at(x, y);
            ++n1;
        });
        int n2            = 0;
        const float outer = ringBackground(im, cx, cy, rad + 2, rad + kBgRing, noise, n2);
        n1                = std::max(n1, 1);
        n2                = std::max(n2, 1);
        const float thr   = std::max(3 * noise * std::sqrt(1.0f / static_cast<float>(n1) + 1.0f / static_cast<float>(n2)),
                                   0.01f * peakAbove);
        const float dx = static_cast<float>(px) - cx, dy = static_cast<float>(py) - cy;
        if (static_cast<float>(sum / n1) - outer <= thr && dx * dx + dy * dy <= (rad - 1) * (rad - 1))
            break;
        rad = rad * 1.25f + 1;
    }

    // Local background: a ring just outside the aperture.
    int bgN        = 0;
    const float bg = ringBackground(im, cx, cy, rad + 1, rad + kBgRing, noise, bgN);
    for (int i = 0; i < 2; ++i)
        centroid(im, bg + noise, cx, cy, rad);
    if (!inside(im, cx, cy, rad + 1))
        return r;

    // HFD = 2 * sum(v d) / sum(v), v = pixel - background (negative noise kept: clipping it would bias the HFD up).
    double flux = 0, moment = 0;
    int maxRaw  = 0;
    ring(im, cx, cy, 0, rad, [&](int x, int y, float d) {
        const double v = im.at(x, y) - static_cast<double>(bg);
        flux += v;
        moment += v * d;
        maxRaw = std::max(maxRaw, im.at(x, y));
    });
    if (flux <= 0 || moment <= 0)
        return r;
    r.found     = true;
    r.saturated = maxRaw >= kAfSaturated;
    r.hfd       = static_cast<float>(2 * moment / flux);
    r.x         = cx;
    r.y         = cy;
    r.flux      = static_cast<float>(flux);
    r.radius    = rad;
    r.bg        = bg;
    return r;
}

bool afPlan(int32_t pos, int32_t range, int32_t step, int32_t max, AfPlan &out)
{
    if (range < 1 || step < 1 || max < 0)
        return false;
    const int64_t lo    = std::min<int64_t>(std::max<int64_t>(static_cast<int64_t>(pos) - range / 2, 0), max);
    const int64_t hi    = std::min<int64_t>(std::max<int64_t>(static_cast<int64_t>(pos) + range / 2, 0), max);
    const int64_t count = (hi - lo) / step + 1;
    if (count < cfg::kAfMinSamples || count > cfg::kAfMaxSamples)
        return false;
    out = {static_cast<int32_t>(lo), step, static_cast<int>(count)};
    return true;
}

int32_t afApproach(int32_t target, int32_t backlash)
{
    const int32_t d = backlash > cfg::kAfBacklash ? backlash : cfg::kAfBacklash;
    return target > d ? target - d : 0;
}

AfResult afFit(const AfSample *s, int n)
{
    if (s == nullptr || n < 3)
        return {AfFit::NoStar, 0};
    int m = 0;
    for (int i = 1; i < n; ++i)
        if (s[i].hfd < s[m].hfd)
            m = i;
    if (m == 0 || m == n - 1)
        return {AfFit::NoMinimum, 0};
    const float minH = s[m].hfd;
    int lo = m - 1, hi = m + 1;
    while (lo > 0 && s[lo - 1].hfd <= kFitSpan * minH)
        --lo;
    while (hi < n - 1 && s[hi + 1].hfd <= kFitSpan * minH)
        ++hi;
    for (int i = lo; i <= hi; ++i)
        if (s[i].saturated)
            return {AfFit::Saturated, 0};
    if (s[0].hfd < kVDepth * minH || s[n - 1].hfd < kVDepth * minH)
        return {AfFit::NoMinimum, 0};

    // Weighted least squares of y = hfd^2 = a u^2 + b u + c, u = (pos - pos[m]) / span, weights (ymin / y)^2 (the
    // smallest-HFD sample weighs 1, so the determinant's scale does not depend on the star's size).
    const double span = std::max<double>(1, static_cast<double>(s[hi].pos) - s[lo].pos);
    const double ymin = std::max(static_cast<double>(minH) * minH, 1e-6);
    double S[5] = {}, T[3] = {};
    for (int i = lo; i <= hi; ++i)
    {
        const double u = (static_cast<double>(s[i].pos) - s[m].pos) / span;
        const double y = static_cast<double>(s[i].hfd) * s[i].hfd;
        const double w = (ymin / std::max(y, 1e-6)) * (ymin / std::max(y, 1e-6));
        double p       = w;
        for (int k = 0; k < 5; ++k, p *= u)
        {
            S[k] += p;
            if (k < 3)
                T[k] += p * y;
        }
    }
    const double M[3][3] = {{S[4], S[3], S[2]}, {S[3], S[2], S[1]}, {S[2], S[1], S[0]}};
    const double d       = det3(M);
    if (std::fabs(d) < 1e-12)
        return {AfFit::NoMinimum, 0};
    const double Ma[3][3] = {{T[2], S[3], S[2]}, {T[1], S[2], S[1]}, {T[0], S[1], S[0]}};
    const double Mb[3][3] = {{S[4], T[2], S[2]}, {S[3], T[1], S[1]}, {S[2], T[0], S[0]}};
    const double a = det3(Ma) / d, b = det3(Mb) / d;
    if (!(a > 0))
        return {AfFit::NoMinimum, 0};
    const double best = s[m].pos + (-b / (2 * a)) * span;
    if (!(best >= s[lo].pos && best <= s[hi].pos))
        return {AfFit::NoMinimum, 0};
    return {AfFit::Ok, static_cast<int32_t>(std::lround(best))};
}

const char *afFitError(AfFit f)
{
    switch (f)
    {
        case AfFit::NoStar:
            return "nostar";
        case AfFit::Saturated:
            return "saturated";
        case AfFit::NoMinimum:
            return "nominimum";
        case AfFit::Ok:
            break;
    }
    return "";
}

AfRequest parseAfPost(const char *body, size_t n)
{
    const AfRequest bad{AfOp::Bad, 0, 0, false};
    bool start = false, stop = false, lease = false, hasStart, hasStop, hasRange, hasStep, hasLease;
    long range = 0, step = 0;
    if (!jsonFlatBool(body, n, "start", start, hasStart) || !jsonFlatBool(body, n, "stop", stop, hasStop) ||
        !jsonFlatInt(body, n, "range", range, hasRange) || !jsonFlatInt(body, n, "step", step, hasStep) ||
        !jsonFlatBool(body, n, "lease", lease, hasLease))
        return bad;
    if (hasStart == hasStop)
        return bad;
    if (hasStop)
        return stop && !hasLease ? AfRequest{AfOp::Stop, 0, 0, false} : bad;
    if (!start || (hasRange && (range < 1 || range > cfg::kFocusMaxSteps)) || (hasStep && step < 1) ||
        (hasRange && hasStep && step > range))
        return bad;
    return {AfOp::Start, hasRange ? static_cast<int32_t>(range) : 0, hasStep ? static_cast<int32_t>(step) : 0, lease};
}

void afAutoFill(double fRatio, double perMm, int32_t maxSteps, int32_t &range, int32_t &step)
{
    const int32_t gaps = cfg::kAfAutoSamples - 1;
    if (range > 0 && step > 0)
        return;
    if (range > 0)  // a typed range: its samples
    {
        step = range / gaps > 0 ? range / gaps : 1;
        return;
    }
    if (!(fRatio > 0) || !(perMm > 0))  // no optics or no focus scale: the fixed values (a typed step stays)
    {
        if (step <= 0)
        {
            step  = cfg::kAfAutoStep;
            range = cfg::kAfAutoRange < maxSteps ? cfg::kAfAutoRange : maxSteps;
            return;
        }
    }
    else if (step <= 0)
    {
        const double cfzMm = 4.88 * 0.55e-3 * fRatio * fRatio;
        const double s     = std::round(2 * cfzMm * perMm);
        step = s < cfg::kAfAutoMinStep ? cfg::kAfAutoMinStep : s > maxSteps ? maxSteps : static_cast<int32_t>(s);
    }
    const int64_t r = static_cast<int64_t>(step) * gaps;
    range           = r > maxSteps ? maxSteps : static_cast<int32_t>(r);
}

bool afStatusJson(const AfStatus &s, char *out, size_t cap)
{
    static const char *const kState[] = {"idle", "running", "done", "failed"};
    size_t at                         = 0;
    auto put                          = [&](int k) {
        if (k < 0 || static_cast<size_t>(k) >= cap - at)
            return false;
        at += static_cast<size_t>(k);
        return true;
    };
    if (cap == 0 || !put(std::snprintf(out, cap, "{\"state\":\"%s\",\"samples\":[", kState[static_cast<int>(s.state)])))
        return false;
    for (int i = 0; i < s.count; ++i)
        if (!put(std::snprintf(out + at, cap - at, "%s[%ld,%.2f]", i ? "," : "", static_cast<long>(s.samples[i].pos),
                               static_cast<double>(s.samples[i].hfd))))
            return false;
    if (!(s.hasBest ? put(std::snprintf(out + at, cap - at, "],\"best\":%ld", static_cast<long>(s.best)))
                    : put(std::snprintf(out + at, cap - at, "],\"best\":null"))))
        return false;
    if (s.state == AfState::Failed && s.error && !put(std::snprintf(out + at, cap - at, ",\"error\":\"%s\"", s.error)))
        return false;
    return put(std::snprintf(out + at, cap - at, "}"));
}
}  // namespace bridge
