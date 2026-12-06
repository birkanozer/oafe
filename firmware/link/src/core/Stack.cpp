#include "core/Stack.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace bridge
{
void stackBinRow(const uint8_t *row0, size_t stride, int w, uint16_t *out)
{
    const int n = w / kStackBin;
    for (int i = 0; i < n; ++i)
    {
        uint32_t s = 0;
        for (int r = 0; r < kStackBin; ++r)
        {
            const uint8_t *p = row0 + r * stride + i * kStackBin;
            s += p[0] + p[1] + p[2] + p[3];
        }
        out[i] = static_cast<uint16_t>(s);
    }
}

namespace
{
// Median of the histogram's values.
int histMedian(const std::vector<uint32_t> &h, uint32_t total)
{
    uint32_t acc = 0;
    for (size_t v = 0; v < h.size(); ++v)
    {
        acc += h[v];
        if (acc * 2 >= total)
            return static_cast<int>(v);
    }
    return static_cast<int>(h.size()) - 1;
}
}  // namespace

int stackFindStars(const uint16_t *img, int w, int h, Star *out, int max)
{
    if (w < 8 || h < 8 || max <= 0)
        return 0;
    // Background and noise from a sample (about 16k pixels).
    const size_t total = static_cast<size_t>(w) * h;
    const size_t step  = total / 16384 + 1;
    std::vector<uint32_t> hist(4096, 0);
    uint32_t n = 0;
    for (size_t i = 0; i < total; i += step, ++n)
        ++hist[img[i] > 4095 ? 4095 : img[i]];
    const int bg = histMedian(hist, n);
    std::fill(hist.begin(), hist.end(), 0);
    for (size_t i = 0; i < total; i += step)
    {
        const int d = std::abs(static_cast<int>(img[i]) - bg);
        ++hist[d > 4095 ? 4095 : d];
    }
    const float sigma = std::fmax(1.0f, 1.4826f * static_cast<float>(histMedian(hist, n)));
    const float peak  = bg + 8 * sigma;
    const float wing  = bg + 3 * sigma;

    int found = 0;
    for (int y = 3; y < h - 3; ++y)
        for (int x = 3; x < w - 3; ++x)
        {
            const uint16_t *p = img + static_cast<size_t>(y) * w + x;
            const int v       = p[0];
            if (v <= peak)
                continue;
            // A local maximum (strict towards up/left, so a flat top counts once), with a body of lit neighbours.
            if (v <= p[-w - 1] || v <= p[-w] || v <= p[-w + 1] || v <= p[-1] || v < p[1] || v < p[w - 1] ||
                v < p[w] || v < p[w + 1])
                continue;
            const int lit = (p[-w - 1] > wing) + (p[-w] > wing) + (p[-w + 1] > wing) + (p[-1] > wing) +
                            (p[1] > wing) + (p[w - 1] > wing) + (p[w] > wing) + (p[w + 1] > wing);
            if (lit < 3)
                continue;
            float sx = 0, sy = 0, sf = 0;
            for (int j = -2; j <= 2; ++j)
                for (int i = -2; i <= 2; ++i)
                {
                    const float f = static_cast<float>(p[j * w + i]) - bg;
                    if (f > 0)
                    {
                        sx += f * i;
                        sy += f * j;
                        sf += f;
                    }
                }
            const Star s{x + sx / sf, y + sy / sf, sf};
            // Keep the brightest `max`, sorted.
            int at = found < max ? found : max;
            while (at > 0 && out[at - 1].flux < s.flux)
            {
                if (at < max)
                    out[at] = out[at - 1];
                --at;
            }
            if (at < max)
            {
                out[at] = s;
                if (found < max)
                    ++found;
            }
        }
    return found;
}

bool stackOffset(const Star *ref, int nRef, const Star *frm, int nFrm, float tol, float &dx, float &dy, int &matches)
{
    matches = 0;
    if (nRef <= 0 || nFrm <= 0)
        return false;
    int best = 0;
    float bx = 0, by = 0;
    for (int a = 0; a < nRef; ++a)
        for (int b = 0; b < nFrm; ++b)
        {
            const float cx = frm[b].x - ref[a].x;
            const float cy = frm[b].y - ref[a].y;
            // Pairs agreeing with this candidate: each reference star counts once (its closest frame star).
            int votes = 0;
            float sx = 0, sy = 0;
            for (int i = 0; i < nRef; ++i)
            {
                float bestD = tol * tol;
                int hit     = -1;
                for (int j = 0; j < nFrm; ++j)
                {
                    const float ex = frm[j].x - ref[i].x - cx;
                    const float ey = frm[j].y - ref[i].y - cy;
                    const float d  = ex * ex + ey * ey;
                    if (d <= bestD)
                    {
                        bestD = d;
                        hit   = j;
                    }
                }
                if (hit >= 0)
                {
                    ++votes;
                    sx += frm[hit].x - ref[i].x;
                    sy += frm[hit].y - ref[i].y;
                }
            }
            if (votes > best)
            {
                best = votes;
                bx   = sx / votes;
                by   = sy / votes;
            }
        }
    int need = nRef < nFrm ? nRef : nFrm;
    need     = need > 3 ? 3 : need;
    matches  = best;
    if (best < need)
        return false;
    dx = bx;
    dy = by;
    return true;
}

int stackEvenShift(float binned)
{
    return 2 * static_cast<int>(std::lround(binned * kStackBin / 2.0f));
}

bool stackConfident(int nRef, int nFrm, bool found, float fx, float fy, int matches, int binW, int binH)
{
    const int least = nRef < nFrm ? nRef : nFrm;
    return nRef >= 3 && nFrm >= 3 && found && matches * 2 >= least && std::fabs(fx) <= binW / 10.0f &&
           std::fabs(fy) <= binH / 10.0f;
}

bool stackAlign(const Star *ref, int nRef, const Star *frm, int nFrm, int binW, int binH, int &dx, int &dy)
{
    dx = dy = 0;
    if (nRef < 3 || nFrm < 3)
        return false;
    float fx = 0, fy = 0;
    int matches      = 0;
    const bool found = stackOffset(ref, nRef, frm, nFrm, 1.5f, fx, fy, matches);
    if (!stackConfident(nRef, nFrm, found, fx, fy, matches, binW, binH))
        return false;
    dx = stackEvenShift(fx);
    dy = stackEvenShift(fy);
    return true;
}

bool stackRowRange(int y0, int n, int dy, int h, int &ra, int &rb)
{
    ra = y0 > -dy ? y0 : -dy;
    rb = y0 + n < h - dy ? y0 + n : h - dy;
    return rb > ra;
}

void stackAddRow(const uint8_t *adu, int w, int dx, float *sum, uint16_t *count)
{
    const int x0 = dx < 0 ? -dx : 0;
    const int x1 = dx > 0 ? w - dx : w;
    for (int x = x0; x < x1; ++x)
    {
        sum[x] += adu[x + dx];
        ++count[x];
    }
}

void stackAddRowDark(const uint8_t *adu, const uint16_t *dark, int w, int dx, float *sum, uint16_t *count)
{
    const int x0 = dx < 0 ? -dx : 0;
    const int x1 = dx > 0 ? w - dx : w;
    for (int x = x0; x < x1; ++x)
    {
        sum[x] += adu[x + dx] - dark[x + dx] * (1.0f / 256);
        ++count[x];
    }
}

void stackDarkFrom32(const uint8_t *be32, size_t n, uint16_t *dark)
{
    for (size_t i = 0; i < n; ++i)
    {
        const uint32_t u = (static_cast<uint32_t>(be32[4 * i]) << 24) | (static_cast<uint32_t>(be32[4 * i + 1]) << 16) |
                           (static_cast<uint32_t>(be32[4 * i + 2]) << 8) | be32[4 * i + 3];
        float v;
        std::memcpy(&v, &u, sizeof(v));
        const float a = v * 255.0f * 256.0f + 0.5f;
        dark[i]       = static_cast<uint16_t>(a > 65535.0f ? 65535.0f : a > 0 ? a : 0);  // NaN -> 0
    }
}

void stackAduFrom16(const uint8_t *be16, size_t n, uint8_t *adu)
{
    for (size_t i = 0; i < n; ++i)
        adu[i] = static_cast<uint8_t>(be16[2 * i] ^ 0x80);
}

void stackPreviewRow(const float *m, size_t stride, int w, uint16_t *rgb)
{
    const int n = w / kStackBin;
    for (int i = 0; i < n; ++i)
    {
        float r = 0, g = 0, b = 0;
        for (int j = 0; j < kStackBin; j += 2)
        {
            const float *e = m + j * stride + i * kStackBin;  // even row: B G B G
            const float *o = e + stride;                       // odd row:  G R G R
            b += e[0] + e[2];
            g += e[1] + e[3] + o[0] + o[2];
            r += o[1] + o[3];
        }
        const float k = 256.0f;
        rgb[3 * i]     = static_cast<uint16_t>(std::fmin(65535.0f, std::fmax(0.0f, r / 4 * k)));
        rgb[3 * i + 1] = static_cast<uint16_t>(std::fmin(65535.0f, std::fmax(0.0f, g / 8 * k)));
        rgb[3 * i + 2] = static_cast<uint16_t>(std::fmin(65535.0f, std::fmax(0.0f, b / 4 * k)));
    }
}

void stackDebayerRow(const uint16_t *up, const uint16_t *row, const uint16_t *down, int w, int y, uint16_t *rgb)
{
    const bool redRow = (y & 1) != 0;  // BGGR: even rows B G B G, odd rows G R G R
    for (int x = 0; x < w; ++x)
    {
        const int l = x > 0 ? x - 1 : x + 1, r = x < w - 1 ? x + 1 : x - 1;
        const uint32_t c = row[x];
        const uint32_t h2 = (static_cast<uint32_t>(row[l]) + row[r] + 1) / 2;          // left, right
        const uint32_t v2 = (static_cast<uint32_t>(up[x]) + down[x] + 1) / 2;          // up, down
        const uint32_t x4 = (static_cast<uint32_t>(row[l]) + row[r] + up[x] + down[x] + 2) / 4;
        const uint32_t d4 = (static_cast<uint32_t>(up[l]) + up[r] + down[l] + down[r] + 2) / 4;  // diagonals
        uint32_t R, G, B;
        if (!redRow && (x & 1) == 0)  // B
            B = c, G = x4, R = d4;
        else if (!redRow)  // G on a blue row: blue left and right, red above and below
            G = c, B = h2, R = v2;
        else if ((x & 1) == 0)  // G on a red row
            G = c, R = h2, B = v2;
        else  // R
            R = c, G = x4, B = d4;
        rgb[3 * x]     = static_cast<uint16_t>(R);
        rgb[3 * x + 1] = static_cast<uint16_t>(G);
        rgb[3 * x + 2] = static_cast<uint16_t>(B);
    }
}

Stretch stackStretchFor(const uint16_t *rgb, size_t pixels)
{
    std::vector<uint32_t> hist(4096, 0);
    for (size_t i = 0; i < pixels; ++i)
        ++hist[((rgb[3 * i] + rgb[3 * i + 1] + rgb[3 * i + 2]) / 3) >> 4];
    return stackStretchHist(hist.data(), pixels);
}

Stretch stackStretchHist(const uint32_t *hist, size_t pixels)
{
    const auto at = [&](double frac) {
        const uint64_t want = static_cast<uint64_t>(frac * static_cast<double>(pixels));
        uint64_t acc        = 0;
        for (size_t v = 0; v < 4096; ++v)
        {
            acc += hist[v];
            if (acc > want)
                return static_cast<float>(v * 16 + 8);
        }
        return 65535.0f;
    };
    Stretch s{};
    s.lo = at(0.001);
    s.hi = std::fmax(at(0.9995), s.lo + 16);
    const float med = at(0.5);
    const float xm  = std::fmin(1.0f, std::fmax(0.0f, (med - s.lo) / (s.hi - s.lo)));
    constexpr float t = 0.25f;
    s.m = 0.5f;  // linear when the median is already bright
    if (xm > 0 && xm < t)
        s.m = xm * (t - 1) / (2 * t * xm - t - xm);
    return s;
}

void stackStretchLut(const Stretch &s, uint8_t *lut)
{
    for (uint32_t v = 0; v < 65536; ++v)
    {
        const uint16_t one[3] = {static_cast<uint16_t>(v), 0, 0};
        uint8_t out[3];
        stackApplyStretch(one, 1, s, out);
        lut[v] = out[0];
    }
}

namespace
{
float wbValue(float v, const WhiteBal &wb, int c)
{
    const float x = (v - wb.black[c]) * wb.gain[c] + wb.black[1];
    return x < 0 ? 0 : x > 65535 ? 65535 : x;
}
}  // namespace

WhiteBal stackWhiteBalance(const uint16_t *rgb, size_t pixels, uint16_t clip, float manualR, float manualB)
{
    const bool manual = manualR > 0 && manualB > 0;
    WhiteBal wb       = kWhiteBalNone;
    if (pixels == 0)
        return wb;
    std::vector<uint32_t> hist(65536);  // full resolution (PSRAM on the bridge): the median exactly
    const auto quantile = [&](double frac) {
        const uint64_t want = static_cast<uint64_t>(frac * static_cast<double>(pixels));
        uint64_t acc        = 0;
        size_t v            = 0;
        while (v + 1 < hist.size() && (acc += hist[v]) <= want)
            ++v;
        return static_cast<float>(v);
    };
    for (int c = 0; c < 3; ++c)
    {
        std::fill(hist.begin(), hist.end(), 0);
        for (size_t i = 0; i < pixels; ++i)
            ++hist[rgb[3 * i + c]];
        wb.black[c] = quantile(0.5);
    }
    // The blocks clearly above the background: L = R + 2G + B (above the medians; the 16 pixels of a block) over its
    // median + 5 sigma (sigma from the 16 % point). With R and B noise twice G's variance, each channel's noise is
    // equally correlated with L, so picking by L favours no colour.
    const auto lum = [&](const uint16_t *p) {
        return (p[0] - wb.black[0]) + 2 * (p[1] - wb.black[1]) + (p[2] - wb.black[2]);
    };
    std::fill(hist.begin(), hist.end(), 0);
    for (size_t i = 0; i < pixels; ++i)  // L / 16 + 16384 in 0..65535
    {
        const long b = std::lround(lum(rgb + 3 * i) / 16) + 16384;
        ++hist[b < 0 ? 0 : b > 65535 ? 65535 : b];
    }
    const float medL = (quantile(0.5) - 16384) * 16, sigL = medL - (quantile(0.1587) - 16384) * 16;
    const float thr  = medL + 5 * sigL;
    double sum[3]    = {0, 0, 0};
    size_t n         = 0;
    for (size_t i = 0; i < pixels; ++i)
    {
        const uint16_t *p = rgb + 3 * i;
        if (p[0] >= clip || p[1] >= clip || p[2] >= clip || !(lum(p) > thr))
            continue;
        ++n;
        for (int c = 0; c < 3; ++c)
            sum[c] += p[c] - wb.black[c];
    }
    const auto clampGain = [](double g) {
        return static_cast<float>(g < kWbGainMin ? kWbGainMin : g > kWbGainMax ? kWbGainMax : g);
    };
    if (manual)
    {
        wb.gain[0] = clampGain(manualR);
        wb.gain[2] = clampGain(manualB);
        return wb;
    }
    const double minSum = 64.0 * static_cast<double>(n);  // the picked blocks: 1/4 ADU above the median on average
    if (n < 20 || sum[0] < minSum || sum[1] < minSum || sum[2] < minSum)
        return kWhiteBalNone;
    wb.gain[0]   = clampGain(sum[1] / sum[0]);
    wb.gain[2]   = clampGain(sum[1] / sum[2]);
    wb.fromStack = true;
    return wb;
}

void stackApplyWhiteBal(uint16_t *rgb, size_t pixels, const WhiteBal &wb)
{
    for (size_t i = 0; i < pixels * 3; ++i)
        rgb[i] = static_cast<uint16_t>(std::lround(wbValue(rgb[i], wb, static_cast<int>(i % 3))));
}

void stackWhiteBalLut(const Stretch &s, const WhiteBal &wb, uint8_t *lut3)
{
    for (int c = 0; c < 3; ++c)
        for (uint32_t v = 0; v < 65536; ++v)
        {
            const uint16_t one[3] = {static_cast<uint16_t>(std::lround(wbValue(static_cast<float>(v), wb, c))), 0, 0};
            uint8_t out[3];
            stackApplyStretch(one, 1, s, out);
            lut3[c * 65536 + v] = out[0];
        }
}

void stackApplyStretch(const uint16_t *rgb, size_t pixels, const Stretch &s, uint8_t *rgb8)
{
    const float span = s.hi - s.lo;
    for (size_t i = 0; i < pixels * 3; ++i)
    {
        float x = (rgb[i] - s.lo) / span;
        x       = x < 0 ? 0 : x > 1 ? 1 : x;
        // Midtone transfer: MTF(m, x) = (m - 1) x / ((2m - 1) x - m)
        const float y = x == 0 ? 0 : (s.m - 1) * x / ((2 * s.m - 1) * x - s.m);
        rgb8[i]       = static_cast<uint8_t>(std::lround(255 * (y < 0 ? 0 : y > 1 ? 1 : y)));
    }
}
}  // namespace bridge
