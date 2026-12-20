#include "core/Moon.hpp"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace bridge
{
int moonMeterStat(const uint32_t hist[256])
{
    uint32_t acc = 0;
    for (int v = 255; v >= 0; --v)
    {
        acc += hist[v];
        if (acc >= static_cast<uint32_t>(kMoonMeterPx))
            return v;
    }
    return 0;
}

MoonStep moonProbeNext(int lines, int stat, int probesTaken, int lastGood)
{
    int next;
    if (stat >= kAutoSatAdu)
        next = lines / 4 > 1 ? lines / 4 : 1;
    else if (stat <= kAutoBlackAdu)
        next = kMoonLinesMax;
    else
    {
        // the largest power of two p with p x (stat - black) <= lines x (target - black): integer, so no rounding edge
        next = 1;
        while (next * 2 <= kMoonLinesMax &&
               next * 2 * (stat - kAutoBlackAdu) <= lines * (kMoonTargetAdu - kAutoBlackAdu))
            next *= 2;
    }
    if (next != lines && probesTaken < kMoonProbes)
        return {next, false};
    return {stat >= kAutoSatAdu ? lastGood : lines, true};  // only a measured, unclipped exposure is ever locked
}

namespace
{
constexpr int kBins = 4096;  // binned values (cell 2: 0..1020, cell 4: 0..4080), clamped

// The value at or below which `share` of the histogram lies.
int histPoint(const std::vector<uint32_t> &h, uint64_t total, double share)
{
    const uint64_t want = static_cast<uint64_t>(std::ceil(total * share));
    uint64_t acc        = 0;
    for (int v = 0; v < kBins; ++v)
    {
        acc += h[v];
        if (acc >= want && acc > 0)
            return v;
    }
    return kBins - 1;
}
}  // namespace

MoonDisc moonDisc(const uint16_t *lum, int w, int h, int wx0, int wy0, int wx1, int wy1)
{
    MoonDisc d{};
    wx0 = wx0 < 0 ? 0 : wx0;
    wy0 = wy0 < 0 ? 0 : wy0;
    wx1 = wx1 > w ? w : wx1;
    wy1 = wy1 > h ? h : wy1;
    if (wx1 - wx0 < 3 || wy1 - wy0 < 3)
        return d;
    std::vector<uint32_t> hist(kBins, 0);
    for (int y = wy0; y < wy1; ++y)
        for (int x = wx0; x < wx1; ++x)
        {
            const int v = lum[static_cast<size_t>(y) * w + x];
            ++hist[v < kBins ? v : kBins - 1];
        }
    const uint64_t total = static_cast<uint64_t>(wx1 - wx0) * (wy1 - wy0);
    const int bg         = histPoint(hist, total, 0.10);
    const int peak       = histPoint(hist, total, 0.999);
    const int thr        = bg + (peak - bg) / 2;

    double sx = 0, sy = 0, sv = 0, sl = 0;
    int nl = 0;  // lit pixels with all four neighbours inside the window (the Laplacian's)
    d.x0 = wx1;
    d.y0 = wy1;
    d.x1 = d.y1 = -1;
    for (int y = wy0; y < wy1; ++y)
    {
        const uint16_t *row = lum + static_cast<size_t>(y) * w;
        for (int x = wx0; x < wx1; ++x)
        {
            const int v = row[x];
            if (v <= thr)
                continue;
            ++d.n;
            sx += x;
            sy += y;
            d.x0 = x < d.x0 ? x : d.x0;
            d.x1 = x > d.x1 ? x : d.x1;
            d.y0 = y < d.y0 ? y : d.y0;
            d.y1 = y > d.y1 ? y : d.y1;
            if (x > wx0 && x < wx1 - 1 && y > wy0 && y < wy1 - 1)
            {
                const double lap = 4.0 * v - row[x - 1] - row[x + 1] - row[x - w] - row[x + w];
                sl += lap * lap;
                sv += v - bg;
                ++nl;
            }
        }
    }
    d.found = d.n >= kMoonMinPx && peak - bg >= kMoonPeakFloor;
    if (d.n == 0)
        return d;
    d.cx   = static_cast<float>(sx / d.n);
    d.cy   = static_cast<float>(sy / d.n);
    d.edge = d.x0 < wx0 + kMoonEdgePx || d.y0 < wy0 + kMoonEdgePx || d.x1 >= wx1 - kMoonEdgePx ||
             d.y1 >= wy1 - kMoonEdgePx;
    d.big = (d.x1 - d.x0 + 1) * 100 > kMoonBigPct * (wx1 - wx0) || (d.y1 - d.y0 + 1) * 100 > kMoonBigPct * (wy1 - wy0);
    if (nl > 0 && sv > 0)
    {
        const double mean = sv / nl;
        d.sharp           = static_cast<float>(sl / nl / (mean * mean));
    }
    return d;
}

const char *moonRefusal(const MoonDisc &d)
{
    if (!d.found)
        return "nomoon";
    if (d.big)
        return "moonbig";
    if (d.edge)
        return "moonedge";
    return nullptr;
}

const char *moonFrameSkip(const MoonDisc &ref, const MoonDisc &d, int binW, int binH)
{
    if (!d.found)
        return "nodisc";
    if (d.edge)
        return "edge";
    if (std::abs(d.n - ref.n) * 100 > kMoonSkipPct * ref.n)
        return "size";
    if (std::fabs(d.cx - ref.cx) > binW / 10.0f || std::fabs(d.cy - ref.cy) > binH / 10.0f)
        return "shift";
    return nullptr;
}
}  // namespace bridge
