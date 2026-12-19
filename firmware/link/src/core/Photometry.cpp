#include "Photometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "SunMoon.hpp"

namespace bridge
{
namespace
{
constexpr float kProbeR    = 3;     // the FWHM pass's aperture, cells
constexpr float kApMin     = 2.5f;  // aperture radius floor: stars are about one cell wide (undersampled)
constexpr float kApMax     = 8;
constexpr float kFwhmSnr   = 20;    // stars bright enough to size the aperture from
constexpr float kMinSnr    = 10;    // usable for the zero point (~0.1 mag each)
constexpr int kMinSkyCells = 20;    // an annulus with fewer valid cells is no sky
constexpr float kSkySigMin = 0.5f;  // clip sigma floor (lum ADU): a quantised, nearly flat annulus has no spread
constexpr int kCogStars    = 10;    // curve of growth from the brightest fitted stars
constexpr float kClip      = 3;
constexpr float kBlendMag  = 2.5f;  // a catalog neighbour less than this much fainter (10 % of the flux) blends

struct Cell
{
    const PhotIn &in;
    float x, y;
    // Calls f(v, d2) for each cell centre within r of (x, y); false when one lies outside the frame (skipped).
    template <class F>
    bool each(float r, F f) const
    {
        const int x0 = static_cast<int>(std::floor(x - r)), x1 = static_cast<int>(std::ceil(x + r));
        const int y0 = static_cast<int>(std::floor(y - r)), y1 = static_cast<int>(std::ceil(y + r));
        bool inside  = true;
        for (int cy = y0; cy <= y1; ++cy)
            for (int cx = x0; cx <= x1; ++cx)
            {
                const float dx = cx - x, dy = cy - y, d2 = dx * dx + dy * dy;
                if (d2 > r * r)
                    continue;
                if (cx < 0 || cy < 0 || cx >= in.w || cy >= in.h)
                {
                    inside = false;
                    continue;
                }
                f(in.lum[static_cast<size_t>(cy) * in.w + cx], d2);
            }
        return inside;
    }
    // Aperture sum; false when a cell is NaN (saturated or invalid) or outside the frame.
    bool sum(float r, float &s, int &n) const
    {
        s         = 0;
        n         = 0;
        bool good = true;
        good &= each(r, [&](float v, float) {
            good &= !std::isnan(v);
            s += v;
            ++n;
        });
        return good;
    }
    // Sigma-clipped mean of the annulus rIn..rOut (NaN and off-frame cells skipped): the local sky level per cell.
    bool sky(float rIn, float rOut, float &mean, float &sig, int &n) const
    {
        mean = 0;
        sig  = INFINITY;
        n    = 0;
        for (int it = 0; it < 5; ++it)
        {
            float s = 0;
            int c   = 0;
            auto take = [&](float v, float d2) {
                return d2 >= rIn * rIn && !std::isnan(v) && std::fabs(v - mean) <= kClip * sig;
            };
            each(rOut, [&](float v, float d2) {
                if (take(v, d2))
                {
                    s += v;
                    ++c;
                }
            });
            if (c < kMinSkyCells)
                return false;
            const float m = s / c;
            float ss      = 0;
            each(rOut, [&](float v, float d2) {
                if (take(v, d2))
                    ss += (v - m) * (v - m);
            });
            const float sg = std::max(kSkySigMin, std::sqrt(ss / (c - 1)));
            const bool same = c == n && std::fabs(m - mean) < 1e-4f;
            mean = m;
            sig  = sg;
            n    = c;
            if (same)
                break;
        }
        return true;
    }
};

float median(const float *v, int n, float *scratch)
{
    std::copy(v, v + n, scratch);
    std::nth_element(scratch, scratch + n / 2, scratch + n);
    const float hi = scratch[n / 2];
    if (n % 2)
        return hi;
    return (hi + *std::max_element(scratch, scratch + n / 2)) / 2;
}

struct Meas
{
    int idx;  // into in.stars
    float flux, snr, vt, bv;
    float sky, sig;  // annulus clipped mean and sigma, lum ADU per cell
    int nSky;
};

bool usable(const PhotIn &in, const PhotStar &s)
{
    return std::isfinite(s.x) && std::isfinite(s.y) && s.x >= 0 && s.y >= 0 && s.x <= in.w - 1 && s.y <= in.h - 1 &&
           s.vt <= kPhotMaxVt;
}
// Another catalog star within `radius` that is less than kBlendMag fainter: its light would enter the aperture or
// the inner sky (a saturated neighbour's wings reach several cells), so the catalog says this star is blended.
bool crowded(const PhotIn &in, int i, float radius)
{
    const PhotStar &a = in.stars[i];
    for (int j = 0; j < in.nStars; ++j)
    {
        const PhotStar &b = in.stars[j];
        const float dx = b.x - a.x, dy = b.y - a.y;
        if (j != i && dx * dx + dy * dy < radius * radius && b.vt < a.vt + kBlendMag)
            return true;
    }
    return false;
}
}  // namespace

PhotResult photMeasure(const PhotIn &in)
{
    PhotResult res{};
    res.sqm = res.zp = res.rms = NAN;
    if (in.hasSite && in.jd > 0)
    {
        if (moonAltDeg(in.jd, in.latDeg, in.lonDeg) > 0)
            res.flags |= kSkyMoon;
        if (sunAltDeg(in.jd, in.latDeg, in.lonDeg) > -18)
            res.flags |= kSkyTwilight;
    }
    if (!in.darkSubtracted)
        res.flags |= kSkyNoDark;
    auto fail = [&](const char *why) {
        std::strncpy(res.reason, why, sizeof res.reason - 1);
        return res;
    };
    if (!in.lum || in.w <= 0 || in.h <= 0 || !(in.expS > 0) || !(in.arcsecPerPx > 0))
        return fail("nocat");

    float scratch[kPhotMaxStars], fw[kPhotMaxStars];
    int nIn = 0, nFw = 0;
    // Pass 1: the FWHM from the stars clearly above the noise (cells over half the peak, as a disc's diameter).
    for (int i = 0; i < in.nStars; ++i)
    {
        const PhotStar &st = in.stars[i];
        if (!usable(in, st))
            continue;
        ++nIn;
        const Cell c{in, st.x, st.y};
        float s, bg, sig;
        int n, nb;
        if (nFw == kPhotMaxStars || crowded(in, i, 2 * kProbeR) || !c.sum(kProbeR, s, n) ||
            !c.sky(2 * kProbeR, 2 * kProbeR + 4, bg, sig, nb))
            continue;
        const float flux = s - n * bg;
        if (flux < kFwhmSnr * sig * std::sqrt(n * (1.0f + float(n) / nb)))
            continue;
        float peak = 0;
        c.each(1.5f, [&](float v, float) { peak = std::max(peak, v - bg); });
        int area = 0;
        c.each(kProbeR, [&](float v, float) { area += v - bg >= peak / 2; });
        fw[nFw++] = 2 * std::sqrt(area / 3.14159265f);
    }
    if (nIn == 0)
        return fail("nocat");
    const float r   = std::min(kApMax, std::max(kApMin, 3 * (nFw ? median(fw, nFw, scratch) : 1.0f)));
    const float rIn = std::max(2 * r, r + 3), rOut = rIn + 4;

    // Pass 2: forced photometry at every catalog position; the best kPhotMaxStars by SNR are kept.
    Meas m[kPhotMaxStars];
    int nm = 0;
    for (int i = 0; i < in.nStars; ++i)
    {
        const PhotStar &st = in.stars[i];
        if (!usable(in, st))
            continue;
        const Cell c{in, st.x, st.y};
        float s, bg, sig;
        int n, nb;
        if (crowded(in, i, rIn) || !c.sum(r, s, n) || !c.sky(rIn, rOut, bg, sig, nb))
            continue;
        const float flux = s - n * bg, snr = flux / (sig * std::sqrt(n * (1.0f + float(n) / nb)));
        if (!(snr >= kMinSnr))
            continue;
        int slot = nm < kPhotMaxStars ? nm++ : -1;
        if (slot < 0)
        {
            slot = 0;
            for (int k = 1; k < nm; ++k)
                if (m[k].snr < m[slot].snr)
                    slot = k;
            if (m[slot].snr >= snr)
                continue;
        }
        m[slot] = {i, flux, snr, st.vt, st.bv, bg, sig, nb};
    }

    // Zero point: VT = zp - 2.5 log10(flux / t) + c (BT - VT), sigma-clipped.
    int nBv     = 0;
    float bvLo  = INFINITY, bvHi = -INFINITY;
    for (int k = 0; k < nm; ++k)
        if (std::isfinite(m[k].bv))
        {
            ++nBv;
            bvLo = std::min(bvLo, m[k].bv);
            bvHi = std::max(bvHi, m[k].bv);
        }
    // shortcut: the colour term stays 0 (luminance against VT) unless the field's own stars pin it; a fixed value
    // measured on the sky night (t06) replaces this.
    const bool fitColour = nBv >= kPhotColourStars && bvHi - bvLo >= kPhotColourSpan;
    float y[kPhotMaxStars];  // VT + 2.5 log10(flux / t), the zero point plus the colour part
    bool act[kPhotMaxStars];
    int na = 0;
    for (int k = 0; k < nm; ++k)
    {
        y[k]   = m[k].vt + 2.5f * std::log10(m[k].flux / in.expS);
        act[k] = !fitColour || std::isfinite(m[k].bv);
        na += act[k];
    }
    float zp = NAN, col = 0;
    for (int it = 0; it < 10 && na >= kPhotMinStars; ++it)
    {
        // Fit on the active stars (mean, or a line in BT-VT), then clip at 3 sigma (MAD on the first pass) widened by
        // each star's own error.
        if (fitColour)
        {
            float sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (int k = 0; k < nm; ++k)
                if (act[k])
                {
                    sx += m[k].bv;
                    sy += y[k];
                }
            const float mx = sx / na, my = sy / na;
            for (int k = 0; k < nm; ++k)
                if (act[k])
                {
                    sxx += (m[k].bv - mx) * (m[k].bv - mx);
                    sxy += (m[k].bv - mx) * (y[k] - my);
                }
            col = sxx > 0 ? sxy / sxx : 0;  // y = zp + c bv
            zp  = my - col * mx;
        }
        else
        {
            int c = 0;
            for (int k = 0; k < nm; ++k)
                if (act[k])
                    scratch[c++] = y[k];
            zp = it ? 0 : median(scratch, c, fw);
            if (it)
            {
                for (int k = 0; k < c; ++k)
                    zp += scratch[k];
                zp /= c;
            }
        }
        int c = 0;
        float ss = 0;
        for (int k = 0; k < nm; ++k)
            if (act[k])
            {
                const float d = y[k] - (zp + col * (fitColour ? m[k].bv : 0));
                fw[c++]       = std::fabs(d);
                ss += d * d;
            }
        const float sig = std::max(0.01f, it ? std::sqrt(ss / std::max(1, c - 1)) : 1.4826f * median(fw, c, scratch));
        int kept        = 0;
        for (int k = 0; k < nm; ++k)
        {
            const bool candidate = !fitColour || std::isfinite(m[k].bv);
            const float e = 1.0857f / m[k].snr;  // the star's own error, mag: a small sample's MAD alone clips some
            const float d = y[k] - (zp + col * (fitColour ? m[k].bv : 0));
            act[k]        = candidate && std::fabs(d) <= kClip * std::sqrt(sig * sig + e * e);
            kept += act[k];
        }
        if (kept == na && it)
            break;
        na = kept;
    }
    if (na < kPhotMinStars || !std::isfinite(zp))
        return fail("fewstars");
    // Curve of growth: the flux beyond r, from the brightest fitted stars' flux in 2r (same sky); a blend the fit
    // clipped never sets it.
    float cog = 1;
    {
        int order[kPhotMaxStars], no = 0, nc = 0;
        float e2 = 0;
        for (int k = 0; k < nm; ++k)
            if (act[k])
                order[no++] = k;
        std::sort(order, order + no, [&](int a, int b) { return m[a].snr > m[b].snr; });
        for (int k = 0; k < no && nc < kCogStars; ++k)
        {
            const Meas &q = m[order[k]];
            const Cell c{in, in.stars[q.idx].x, in.stars[q.idx].y};
            if (q.snr < 3 * kMinSnr)
                break;
            // The ring r..2r above the sky; a cell off by more than 3 sigma is a neighbour (or noise both ways), not
            // this star's wing (far under sigma out there): it counts as sky.
            float ring = 0;
            int nRing  = 0;
            bool clean = true;
            if (c.each(2 * r, [&](float v, float d2) {
                    clean &= !std::isnan(v);
                    nRing += d2 > r * r;
                    if (d2 > r * r && std::fabs(v - q.sky) <= kClip * q.sig)
                        ring += v - q.sky;
                }) &&
                clean)
            {
                // Its expected error: the ring's noise and the sky level's own error over the ring's cells.
                e2 += q.sig * q.sig * nRing * (1 + float(nRing) / q.nSky) / (q.flux * q.flux);
                fw[nc++] = 1 + ring / q.flux;
            }
        }
        // Applied only when it stands out of its scatter (measured, or expected from the noise, whichever is larger):
        // at 3 FWHM a good PSF loses well under 1 %, less than the ring's noise and neighbours add.
        if (nc >= 3)
        {
            const float med = median(fw, nc, scratch);
            for (int k = 0; k < nc; ++k)
                fw[k] = std::fabs(fw[k] - med);
            const float spread = std::max(1.4826f * median(fw, nc, scratch), std::sqrt(e2 / nc));
            if (med - 1 > kClip * 1.2533f * spread / std::sqrt(float(nc)))
                cog = med;
        }
    }

    res.ok         = true;
    res.zp         = zp + 2.5f * std::log10(cog);
    res.colourTerm = fitColour ? col : 0;
    res.nStars     = na;
    if (!in.darkSubtracted)
        return fail("nodark");  // the bias is only assumed (kAutoBlackAdu), off by more than the sky itself

    // Sky: the median annulus level beside the fitted stars, per second and arcsec^2. Under 3x its uncertainty (the
    // annuli's noise and the dark's level, kPhotDarkAllowAdu per stored pixel) it is a floor: that bound instead.
    int c = 0;
    float e2 = 0;
    for (int k = 0; k < nm; ++k)
        if (act[k])
        {
            scratch[c++] = m[k].sky;
            e2 += m[k].sig * m[k].sig / m[k].nSky;
        }
    float sky       = median(scratch, c, fw);
    const float u   = std::sqrt(1.5708f * e2 / (c * c) + 16 * kPhotDarkAllowAdu * kPhotDarkAllowAdu);
    const float per = in.expS * in.arcsecPerPx * in.arcsecPerPx;
    if (!(sky >= 3 * u))
    {
        sky = 3 * u;
        res.flags |= kSkyFloor;
    }
    res.sqm = res.zp - 2.5f * std::log10(sky / per);
    float mean = 0, ss = 0;
    int n      = 0;
    for (int k = 0; k < c; ++k)
        if (scratch[k] > 0)
        {
            fw[n] = -2.5f * std::log10(scratch[k] / per);
            mean += fw[n++];
        }
    mean /= std::max(1, n);
    for (int k = 0; k < n; ++k)
        ss += (fw[k] - mean) * (fw[k] - mean);
    res.rms = n > 1 ? std::sqrt(ss / (n - 1)) : 0;
    return res;
}
}  // namespace bridge
