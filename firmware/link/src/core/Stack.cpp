// The device builds with -Os, which leaves the colour JPEG's per-pixel helpers (reflect, the sorting network, the
// background lerp) as calls in loops over every pixel; at O2 they inline (as core/Calib). Host builds keep their flags.
#if defined(__XTENSA__)
#pragma GCC optimize("O2")
#endif
#include "core/Stack.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace bridge
{
void stackBinRow(const uint8_t *row0, size_t stride, int w, uint16_t *out, int cell)
{
    const int n = w / cell;
    for (int i = 0; i < n; ++i)
    {
        uint32_t s = 0;
        for (int r = 0; r < cell; ++r)
        {
            const uint8_t *p = row0 + r * stride + i * cell;
            for (int c = 0; c < cell; ++c)
                s += p[c];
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

int stackFindStars(const uint16_t *img, int w, int h, Star *out, int max, int x0, int y0, int x1, int y1)
{
    x1 = x1 > 0 && x1 < w ? x1 : w;
    y1 = y1 > 0 && y1 < h ? y1 : h;
    x0 = x0 > 0 ? x0 : 0;
    y0 = y0 > 0 ? y0 : 0;
    const int ww = x1 - x0, wh = y1 - y0;
    if (ww < 8 || wh < 8 || max <= 0)
        return 0;
    // Background and noise from a sample of the window (about 16k pixels).
    const size_t total = static_cast<size_t>(ww) * wh;
    const size_t step  = total / 16384 + 1;
    auto px            = [&](size_t i) { return img[static_cast<size_t>(y0 + i / ww) * w + x0 + i % ww]; };
    std::vector<uint32_t> hist(4096, 0);
    uint32_t n = 0;
    for (size_t i = 0; i < total; i += step, ++n)
        ++hist[px(i) > 4095 ? 4095 : px(i)];
    const int bg = histMedian(hist, n);
    std::fill(hist.begin(), hist.end(), 0);
    for (size_t i = 0; i < total; i += step)
    {
        const int d = std::abs(static_cast<int>(px(i)) - bg);
        ++hist[d > 4095 ? 4095 : d];
    }
    const float sigma = std::fmax(1.0f, 1.4826f * static_cast<float>(histMedian(hist, n)));
    const float peak  = bg + 8 * sigma;
    const float wing  = bg + 3 * sigma;

    int found = 0;
    for (int y = y0 + 3; y < y1 - 3; ++y)
        for (int x = x0 + 3; x < x1 - 3; ++x)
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

int stackEvenShift(float binned, int cell)
{
    return 2 * static_cast<int>(std::lround(binned * cell / 2.0f));
}

bool stackConfident(int nRef, int nFrm, bool found, float fx, float fy, int matches, int binW, int binH)
{
    const int least = nRef < nFrm ? nRef : nFrm;
    return nRef >= 3 && nFrm >= 3 && found && matches * 2 >= least && std::fabs(fx) <= binW / 10.0f &&
           std::fabs(fy) <= binH / 10.0f;
}

bool stackAlign(const Star *ref, int nRef, const Star *frm, int nFrm, int binW, int binH, int &dx, int &dy, int cell)
{
    dx = dy = 0;
    if (nRef < 3 || nFrm < 3)
        return false;
    float fx = 0, fy = 0;
    int matches      = 0;
    const bool found = stackOffset(ref, nRef, frm, nFrm, 1.5f, fx, fy, matches);
    if (!stackConfident(nRef, nFrm, found, fx, fy, matches, binW, binH))
        return false;
    dx = stackEvenShift(fx, cell);
    dy = stackEvenShift(fy, cell);
    return true;
}

bool stackRowRange(int y0, int n, int dy, int h, int &ra, int &rb)
{
    ra = y0 > -dy ? y0 : -dy;
    rb = y0 + n < h - dy ? y0 + n : h - dy;
    return rb > ra;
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

void stackPreviewRow(const float *m, size_t stride, int w, uint16_t *rgb, int cell)
{
    const int n       = w / cell;
    const float cells = static_cast<float>(cell / 2 * (cell / 2));  // Bayer cells per block
    for (int i = 0; i < n; ++i)
    {
        float r = 0, g = 0, b = 0;
        for (int j = 0; j < cell; j += 2)
            for (int c = 0; c < cell; c += 2)
            {
                const float *e = m + j * stride + i * cell + c;  // even row: G R
                const float *o = e + stride;                      // odd row:  B G
                r += e[1];
                g += e[0] + o[1];
                b += o[0];
            }
        const float k = 256.0f;
        rgb[3 * i]     = static_cast<uint16_t>(std::fmin(65535.0f, std::fmax(0.0f, r / cells * k)));
        rgb[3 * i + 1] = static_cast<uint16_t>(std::fmin(65535.0f, std::fmax(0.0f, g / (2 * cells) * k)));
        rgb[3 * i + 2] = static_cast<uint16_t>(std::fmin(65535.0f, std::fmax(0.0f, b / cells * k)));
    }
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

namespace bridge
{
void stackDebayerRowF(const float *up, const float *row, const float *down, int w, int y, float *rgb)
{
    const bool redRow = (y & 1) == 0;  // GRBG: even rows G R G R, odd rows B G B G
    for (int x = 0; x < w; ++x)
    {
        const int l = x > 0 ? x - 1 : x + 1, r = x < w - 1 ? x + 1 : x - 1;
        const float c = row[x], h2 = (row[l] + row[r]) / 2, v2 = (up[x] + down[x]) / 2;
        const float x4 = (row[l] + row[r] + up[x] + down[x]) / 4, d4 = (up[l] + up[r] + down[l] + down[r]) / 4;
        float *o = rgb + 3 * x;
        if (!redRow && (x & 1) == 0)  // B
            o[0] = d4, o[1] = x4, o[2] = c;
        else if (!redRow)  // G on a blue row
            o[0] = v2, o[1] = c, o[2] = h2;
        else if ((x & 1) == 0)  // G on a red row
            o[0] = h2, o[1] = c, o[2] = v2;
        else  // R
            o[0] = c, o[1] = x4, o[2] = d4;
    }
}

namespace
{
constexpr float kMedLo = -256, kMedStep = 1.0f / 16, kLumLo = -512, kLumStep = 1.0f / 8;

int reflect(int i, int n) { return i < 0 ? -i : i >= n ? 2 * (n - 1) - i : i; }
constexpr float kThird = 1.0f / 3, kNinth = 1.0f / 9;

void histAdd(uint32_t *hist, int bins, float lo, float step, float v)
{
    const float b = (v - lo) * (1 / step);  // steps are powers of 2: the same as the division
    ++hist[!(b >= 0) ? 0 : b >= bins ? bins - 1 : static_cast<int>(b)];  // NaN -> the first bin, never cast
}

// The value at sorted index `rank` (fractional: np.percentile's linear rule between the two values around it), the
// values of a bin spread evenly in it.
float histAt(const uint32_t *hist, int bins, float lo, float step, double rank)
{
    const auto at = [&](uint64_t k) {
        uint64_t before = 0;
        for (int b = 0; b < bins; ++b)
        {
            if (before + hist[b] > k)
                return lo + static_cast<float>((b + (k - before + 0.5) / hist[b]) * step);
            before += hist[b];
        }
        return lo + bins * step;
    };
    const uint64_t k = static_cast<uint64_t>(rank);
    const float a    = at(k);
    return rank > k ? a + static_cast<float>(rank - k) * (at(k + 1) - a) : a;
}

// np.median (the mean of the middle two for an even count); reorders v.
template <class T> float medianOf(T *v, size_t n)
{
    if (n == 0)
        return 0;
    std::nth_element(v, v + n / 2, v + n);
    const float hi = static_cast<float>(v[n / 2]);
    return n % 2 ? hi : (hi + static_cast<float>(*std::max_element(v, v + n / 2))) / 2;
}

float lookByte(float v, const Stretch &s)
{
    float x = (v - s.lo) / (s.hi - s.lo);
    x       = !(x > 0) ? 0 : x > 1 ? 1 : x;  // NaN -> black
    const float y = x <= 0 ? 0 : (s.m - 1) * x / ((2 * s.m - 1) * x - s.m);
    const float b = y * 255 + 0.5f;
    return !(b > 0) ? 0 : b > 255 ? 255 : b;
}

// The 8 same-colour neighbours of column x in rows y - 2, y, y + 2 (u, r, d), mirrored at the frame's edges.
void neighbours8(const float *u, const float *r, const float *d, int w, int x, float *nb)
{
    const int a = x >= 2 ? x - 2 : x + 2, b = x + 2 < w ? x + 2 : x - 2;
    nb[0] = u[a], nb[1] = u[x], nb[2] = u[b], nb[3] = r[a], nb[4] = r[b], nb[5] = d[a], nb[6] = d[x], nb[7] = d[b];
    for (int i = 0; i < 8; ++i)
        nb[i] = nb[i] == nb[i] ? nb[i] : 0;  // NaN as 0, as the rows themselves (pass 1 reads cleaned copies)
}
int sameColour(int y, int h, int d) { return y + d >= 0 && y + d < h ? y + d : y - d; }  // the plane's reflect

// Sorts 8 values in place (Batcher's network: no call per pixel); the median is the mean of v[3] and v[4].
void sort8(float *v)
{
    const auto cs = [v](int i, int j) {
        const float a = v[i], b = v[j];
        v[i]          = b < a ? b : a;
        v[j]          = b < a ? a : b;
    };
    cs(0, 1), cs(2, 3), cs(4, 5), cs(6, 7);
    cs(0, 2), cs(1, 3), cs(4, 6), cs(5, 7);
    cs(1, 2), cs(5, 6);
    cs(0, 4), cs(1, 5), cs(2, 6), cs(3, 7);
    cs(2, 4), cs(3, 5);
    cs(1, 2), cs(3, 4), cs(5, 6);
}

// The background model subtracted from row y: per phase the cells interpolated bilinearly (PIL's resize of the cell
// grid to the window's plane), clamped at the edges; the rows' lerp once per row, the columns' per pixel.
void lookBgRow(const StackLook &l, int y, float *dst)
{
    const auto axis = [](int v, int v0, float scale, int cells, int &i0, int &i1) {
        const int p   = (v - v0 - (v & 1)) / 2;  // plane pixel (v0 even)
        float s       = (p + 0.5f) * scale - 0.5f;
        s             = s < 0 ? 0 : s > cells - 1 ? static_cast<float>(cells - 1) : s;
        i0            = static_cast<int>(s);
        i1            = i0 + 1 < cells ? i0 + 1 : i0;
        return s - i0;
    };
    float rowCells[2][kLookCellsMax];  // this row's phases, x even and odd
    int j0, j1;
    const float sx = static_cast<float>(l.gw) / ((l.x1 - l.x0) / 2), sy = static_cast<float>(l.gh) / ((l.y1 - l.y0) / 2);
    const float fy = axis(y, l.y0, sy, l.gh, j0, j1);
    for (int ox = 0; ox < 2; ++ox)
    {
        const float *g = l.grid + static_cast<size_t>((y & 1) * 2 + ox) * l.gw * l.gh;
        for (int c = 0; c < l.gw; ++c)
            rowCells[ox][c] = g[j0 * l.gw + c] * (1 - fy) + g[j1 * l.gw + c] * fy;
    }
    for (int x = 0; x < l.w; ++x)
    {
        int i0, i1;
        const float fx = axis(x, l.x0, sx, l.gw, i0, i1);
        const float *c = rowCells[x & 1];
        dst[x] -= c[i0] * (1 - fx) + c[i1] * fx;
    }
}

// Demosaic input row y (cached, kLookRingA rows).
const float *lookA(StackLook &l, int y)
{
    const int slot = y % kLookRingA;
    float *dst     = reinterpret_cast<float *>(l.mem) + static_cast<size_t>(slot) * l.w;
    if (l.tagA[slot] == y)
        return dst;
    const float *u = l.hot ? l.row(l.ctx, sameColour(y, l.h, -2)) : nullptr;
    const float *r = l.row(l.ctx, y);
    const float *d = l.hot ? l.row(l.ctx, sameColour(y, l.h, 2)) : nullptr;
    if (!r || (l.hot && (!u || !d)))
        return nullptr;
    for (int x = 0; x < l.w; ++x)
        dst[x] = r[x] == r[x] ? r[x] : 0;  // NaN -> 0
    if (l.hot)
        for (int x = 0; x < l.w; ++x)
        {
            float nb[8];
            neighbours8(u, r, d, l.w, x, nb);
            const float s = l.hotSigma[(y & 1) * 2 + (x & 1)], thr = kLookHotK * (s > kLookHotFloor ? s : kLookHotFloor);
            const float v = dst[x];
            // Above all but one neighbour by thr = at most one neighbour at or above v - thr (no sort per pixel).
            int high = 0, low = 0;
            for (int i = 0; i < 8; ++i)
            {
                high += nb[i] >= v - thr;
                low += nb[i] <= v + thr;
            }
            if (high > 1 && low > 1)
                continue;
            sort8(nb);
            const float med = 0.5f * (nb[3] + nb[4]);
            bool bad        = low <= 1;  // cold: below all but one neighbour (a dark's hole, a pair of them)
            if (high <= 1)  // hot, a pair too: unless the photosites left and right are lit with it (a star)
            {
                const float a = r[x > 0 ? x - 1 : x + 1], b = r[x + 1 < l.w ? x + 1 : x - 1];  // unfixed
                const float lit = std::fmin(a == a ? a : 0, b == b ? b : 0) - med;
                bad             = !(lit > kLookStar * (v - med));
            }
            if (bad)
            {
                dst[x] = med;
                ++l.hotFixed;
            }
        }
    if (l.bg)
        lookBgRow(l, y, dst);
    l.tagA[slot] = y;
    return dst;
}

// Row y demosaiced into rgb (3 w floats), the channels' medians subtracted and the gains applied when `balanced`.
bool lookRgb(StackLook &l, int y, float *rgb, bool balanced)
{
    const float *u = lookA(l, reflect(y - 1, l.h));
    const float *c = u ? lookA(l, y) : nullptr;
    const float *d = c ? lookA(l, reflect(y + 1, l.h)) : nullptr;
    if (!d)
        return false;
    stackDebayerRowF(u, c, d, l.w, y, rgb);
    if (balanced)
        for (int i = 0; i < 3 * l.w; ++i)
            rgb[i] = (rgb[i] - l.median[i % 3]) * l.gain[i % 3];
    return true;
}

// Colour cell row cy (cached, kLookRingC rows): per cell (rows 2cy, 2cy + 1; columns 2cx, 2cx + 1) R and B less the
// cell's luminance, balanced as the pixels (medians off, gains on), summed over the 5 cells around it in the row
// (reflected). G less the luminance is minus the other two.
const float *lookC(StackLook &l, int cy)
{
    const int slot = cy % kLookRingC, cw = l.w / 2;
    float *dst     = reinterpret_cast<float *>(l.mem) + static_cast<size_t>(kLookRingA + 3 + slot) * l.w;
    if (l.tagC[slot] == cy)
        return dst;
    const float *e = lookA(l, 2 * cy);  // G R G R
    const float *o = e ? lookA(l, 2 * cy + 1) : nullptr;  // B G B G
    if (!o)
        return nullptr;
    float *cell = reinterpret_cast<float *>(l.mem) + static_cast<size_t>(kLookRingA) * l.w;  // the rgb row, free here
    for (int cx = 0; cx < cw; ++cx)
    {
        const float r = (e[2 * cx + 1] - l.median[0]) * l.gain[0];
        const float g = ((e[2 * cx] + o[2 * cx + 1]) * 0.5f - l.median[1]) * l.gain[1];
        const float b = (o[2 * cx] - l.median[2]) * l.gain[2];
        const float lum = (r + g + b) * kThird;
        cell[2 * cx]     = r - lum;
        cell[2 * cx + 1] = b - lum;
    }
    for (int cx = 0; cx < cw; ++cx)
    {
        float sr = 0, sb = 0;
        for (int k = -2; k <= 2; ++k)
        {
            const int c = reflect(cx + k, cw);
            sr += cell[2 * c];
            sb += cell[2 * c + 1];
        }
        dst[2 * cx]     = sr;
        dst[2 * cx + 1] = sb;
    }
    l.tagC[slot] = cy;
    return dst;
}

void lookPass(StackLook &l, StackRowFn row, void *ctx)
{
    l.row      = row;
    l.ctx      = ctx;
    l.hotFixed = 0;
    std::fill(l.tagA, l.tagA + kLookRingA, -1);
    std::fill(l.tagC, l.tagC + kLookRingC, -1);
}

// Pass 1's hot-pixel noise of row y (rows y - 2 .. y + 2 in the ring): |pixel - median of its 8| per phase.
void lookHotRow(StackLook &l, int y)
{
    if (y < l.y0 || y >= l.y1)
        return;
    const float *ring = reinterpret_cast<float *>(l.mem) + 2 * static_cast<size_t>(l.gw) * kLookGrid * kLookGrid;
    const auto at     = [&](int r) { return ring + static_cast<size_t>(r % 5) * l.w; };
    const float *u = at(sameColour(y, l.h, -2)), *r = at(y), *d = at(sameColour(y, l.h, 2));
    uint32_t *hist = l.mem + 2 * static_cast<size_t>(l.gw) * kLookGrid * kLookGrid + 5u * l.w;
    for (int x = l.x0; x < l.x1; ++x)
    {
        float nb[8];
        neighbours8(u, r, d, l.w, x, nb);
        sort8(nb);
        histAdd(hist + ((y & 1) * 2 + (x & 1)) * kLookHotBins, kLookHotBins, 0, 1.0f / 64,
                std::fabs(r[x] - 0.5f * (nb[3] + nb[4])));
    }
}
}  // namespace

bool stackLookBegin(StackLook &l, int w, int h, int x0, int y0, int x1, int y1, uint32_t *mem)
{
    const bool even = ((w | h | x0 | y0 | x1 | y1) & 1) == 0;
    if (!even || w < 8 || h < 8 || x0 < 0 || y0 < 0 || x1 > w || y1 > h || x1 - x0 < 2 || y1 - y0 < 2 || !mem ||
        stackLookCellsX(x0, x1) > kLookCellsMax || stackLookCellsX(y0, y1) > kLookCellsMax)
        return false;
    l      = StackLook{};
    l.w    = w, l.h = h, l.x0 = x0, l.y0 = y0, l.x1 = x1, l.y1 = y1;
    l.gw   = stackLookCellsX(x0, x1);
    l.gh   = stackLookCellsX(y0, y1);
    l.grid = reinterpret_cast<float *>(mem);
    l.mem  = mem + static_cast<size_t>(4) * l.gw * l.gh;
    return true;
}

void stackLookAdd(StackLook &l, const float *rows, int n)
{
    constexpr int g = kLookGrid;
    auto *band      = reinterpret_cast<int16_t *>(l.mem);  // [phase][cell x][plane row in cell][plane column in cell]
    float *ring    = reinterpret_cast<float *>(l.mem) + 2 * static_cast<size_t>(l.gw) * g * g;
    uint32_t *hist = l.mem + 2 * static_cast<size_t>(l.gw) * g * g + 5u * l.w;
    for (int i = 0; i < n && l.fed < l.h; ++i, ++l.fed)
    {
        const int y = l.fed, py = (y - l.y0) / 2;
        if (y == 0)
            std::fill(hist, hist + 4 * kLookHotBins, 0u);
        float *copy = ring + static_cast<size_t>(y % 5) * l.w;
        for (int x = 0; x < l.w; ++x)
        {
            const float v = rows[static_cast<size_t>(i) * l.w + x];
            copy[x]       = v == v ? v : 0;  // NaN -> 0
        }
        if (y >= 2)
            lookHotRow(l, y - 2);
        if (y < l.y0 || y >= l.y1 || py / g >= l.gh || l.gw == 0)
            continue;
        for (int x = l.x0; x < l.x0 + 2 * g * l.gw; ++x)
        {
            const int px = (x - l.x0) / 2, ph = (y & 1) * 2 + (x & 1);
            const float v = std::round(copy[x] * 64);  // ADU x 64 (+-511 ADU)
            band[((static_cast<size_t>(ph) * l.gw + px / g) * g + py % g) * g + px % g] =
                static_cast<int16_t>(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
        }
        if (py % g == g - 1 && (y & 1))  // the band's last row: its cells' medians
            for (int ph = 0; ph < 4; ++ph)
                for (int cx = 0; cx < l.gw; ++cx)
                    l.grid[(static_cast<size_t>(ph) * l.gh + py / g) * l.gw + cx] =
                        medianOf(band + (static_cast<size_t>(ph) * l.gw + cx) * g * g, static_cast<size_t>(g) * g) / 64;
    }
}

void stackLookEnd(StackLook &l)
{
    if (l.fed != l.h)
        return;
    for (int y = l.h - 2 < 0 ? 0 : l.h - 2; y < l.h; ++y)
        lookHotRow(l, y);
    const uint32_t *hist = l.mem + 2 * static_cast<size_t>(l.gw) * kLookGrid * kLookGrid + 5u * l.w;
    for (int ph = 0; ph < 4; ++ph)
    {
        const uint32_t *hp = hist + ph * kLookHotBins;
        uint64_t n         = 0;
        for (int b = 0; b < kLookHotBins; ++b)
            n += hp[b];
        l.hotSigma[ph] = n ? 1.4826f * histAt(hp, kLookHotBins, 0, 1.0f / 64, (n - 1) / 2.0) : 0;
    }
    l.hot = true;
    l.bg  = l.gw > 0 && l.gh > 0;
}

bool stackLookStats(StackLook &l, StackRowFn row, void *ctx)
{
    lookPass(l, row, ctx);
    float *rgb      = reinterpret_cast<float *>(l.mem) + static_cast<size_t>(kLookRingA) * l.w;
    uint32_t *medH  = l.mem + static_cast<size_t>(kLookRingA + 3) * l.w;
    uint32_t *lumH  = medH + 3 * kLookMedBins;
    float *samples  = reinterpret_cast<float *>(lumH + kLookLumBins);
    std::fill(medH, medH + 3 * kLookMedBins + kLookLumBins, 0u);
    size_t ns = 0, nm = 0, nl = 0, idx = 0;
    const float *g = l.gain;
    for (int y = l.y0; y < l.y1; ++y)
    {
        if (!lookRgb(l, y, rgb, false))
            return false;
        for (int x = l.x0; x < l.x1; ++x, ++idx)
        {
            const float *p = rgb + 3 * x;
            if (idx % kLookMedEvery == 0)
            {
                for (int c = 0; c < 3; ++c)
                    histAdd(medH + c * kLookMedBins, kLookMedBins, kMedLo, kMedStep, p[c]);
                ++nm;
            }
            const float lum = (g[0] * p[0] + g[1] * p[1] + g[2] * p[2]) * kThird;
            histAdd(lumH, kLookLumBins, kLumLo, kLumStep, lum);
            ++nl;
            if ((y - l.y0) % kLookSample == 0 && (x - l.x0) % kLookSample == 0)
                samples[ns++] = lum;
        }
    }
    for (int c = 0; c < 3; ++c)
        l.median[c] = histAt(medH + c * kLookMedBins, kLookMedBins, kMedLo, kMedStep,
                             (nm - 1) * (l.moon ? static_cast<double>(kLookMoonPct) : 0.5));
    const float shift = (g[0] * l.median[0] + g[1] * l.median[1] + g[2] * l.median[2]) / 3;
    if (l.moon)
    {
        const float p10 = histAt(lumH, kLookLumBins, kLumLo, kLumStep, (nl - 1) * static_cast<double>(kLookMoonPct)) - shift;
        const float p01 = histAt(lumH, kLookLumBins, kLumLo, kLumStep, (nl - 1) * static_cast<double>(kLookMoonLow)) - shift;
        l.sigma = std::fmax((p10 - p01) / kLookMoonSpread, 1.0f / 16);
        l.white = histAt(lumH, kLookLumBins, kLumLo, kLumStep, (nl - 1) * static_cast<double>(kLookWhite)) - shift;
        l.st.lo = p10 + (kLookMoonSky + kLookMoonBlackSigma) * l.sigma;
        l.st.hi = std::fmax(l.white, l.st.lo + 1.0f / 16);
        l.st.m  = 0.5f;
        return true;
    }
    const float mid   = medianOf(samples, ns);
    for (size_t i = 0; i < ns; ++i)
        samples[i] = std::fabs(samples[i] - mid);
    l.sigma = 1.4826f * medianOf(samples, ns);
    l.white = histAt(lumH, kLookLumBins, kLumLo, kLumStep, (nl - 1) * static_cast<double>(kLookWhite)) - shift;
    l.st.lo = -kLookBlackSigma * l.sigma;
    l.st.hi = std::fmax(std::fmax(l.white, 3 * l.sigma), l.st.lo + 1.0f / 16);
    const float xm = -l.st.lo / (l.st.hi - l.st.lo), t = kLookBackground;
    l.st.m         = xm > 0 && xm < t ? xm * (t - 1) / (2 * t * xm - t - xm) : 0.5f;
    return true;
}

bool stackLookRows(StackLook &l, StackRowFn row, void *ctx, StackBandFn out, void *octx)
{
    lookPass(l, row, ctx);
    const int w = l.w, cw = w / 2, ch = l.h / 2;
    float *rgb    = reinterpret_cast<float *>(l.mem) + static_cast<size_t>(kLookRingA) * w;
    float *box    = rgb + static_cast<size_t>(3 + kLookRingC) * w;  // the 5 x 5-cell means of this cell row
    uint8_t *band = reinterpret_cast<uint8_t *>(box + w);
    uint8_t *lut  = band + static_cast<size_t>(3) * kLookBand * w;
    // The stretch as a table over [black, white] (a value's nearest entry: within 0.05 of a level of the exact curve).
    const float span = l.st.hi - l.st.lo, toLut = (kLookLut - 1) / span;
    for (int i = 0; i < kLookLut; ++i)
        lut[i] = static_cast<uint8_t>(lookByte(l.st.lo + i / toLut, l.st));
    for (int y = 0; y < l.h; ++y)
    {
        if (y % 2 == 0)  // a new cell row: its colour, the box over the cell rows around it
        {
            const float *c[5];
            for (int k = 0; k < 5; ++k)
                if (!(c[k] = lookC(l, reflect(y / 2 + k - 2, ch))))
                    return false;
            for (int i = 0; i < 2 * cw; ++i)
                box[i] = (c[0][i] + c[1][i] + c[2][i] + c[3][i] + c[4][i]) * (1.0f / 25);
        }
        if (!lookRgb(l, y, rgb, true))  // after the cells: the ring keeps rows y - 1 .. y + 5
            return false;
        uint8_t *dst = band + static_cast<size_t>(y % kLookBand) * 3 * w;
        for (int x = 0; x < w; ++x)
        {
            const float *p = rgb + 3 * x, *k = box + 2 * (x >> 1);
            const float lum = (p[0] + p[1] + p[2]) * kThird - l.st.lo;
            const float v[3] = {lum + k[0], lum - k[0] - k[1], lum + k[1]};
            for (int c = 0; c < 3; ++c)
            {
                const float i  = v[c] * toLut + 0.5f;
                dst[3 * x + c] = lut[!(i > 0) ? 0 : i >= kLookLut - 1 ? kLookLut - 1 : static_cast<int>(i)];
            }
        }
        if ((y % kLookBand == kLookBand - 1 || y == l.h - 1) && !out(octx, band, y % kLookBand + 1))
            return false;
    }
    return true;
}
}  // namespace bridge
