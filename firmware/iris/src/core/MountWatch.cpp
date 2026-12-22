#include "core/MountWatch.hpp"

#include <cmath>
#include <cstdio>

namespace iris
{
void MountWatch::newRun(bool loop)
{
    n_ = head_ = 0;
    trial_     = 0;
    passed_    = added_;
    sumRa_     = 0;
    raRate_    = 0;
    ditherCut_ = false;
    if (loop)
        hint_ = Hint::None;
}

void MountWatch::feed(const Guider &g, bool nearPole)
{
    if (g.state() == GuideState::Calibrating || !g.historyCount())
        return;
    if (g.epoch() != epoch_)
    {
        epoch_ = g.epoch();
        newRun(g.source() == GuideSource::Loop);
    }
    else if (g.historyEndMs() == endMs_)
        return;  // no new counted frame
    endMs_ = g.historyEndMs();
    // A dither's pulse goes with the frame that counts it, the reference moves at the next; a nudge lies between two.
    const bool cut = ditherCut_ || g.nudges() != nudges_;
    ditherCut_     = g.dithers() != dithers_;
    dithers_       = g.dithers();
    nudges_        = g.nudges();
    const float kRa = std::hypot(g.cal.raX, g.cal.raY) * g.scale();  // arcsec per ms, as the history's
    if (nearPole || !(kRa > 0))
        return;
    float ra, dec;
    g.history(g.historyCount() - 1, ra, dec);
    sample(endMs_, ra, kRa, cut);
}

void MountWatch::sent(const GuidePulse &p)
{
    sumRa_ += p.raMs * raRate_;
}

void MountWatch::sample(uint32_t ms, float ra, float raArcsecPerMs, bool cut)
{
    raRate_       = raArcsecPerMs;
    WatchSample s = {};
    s.ms          = ms & 0x7fffffffu;
    s.cut         = cut;
    s.ra          = ra - sumRa_;
    ring_[head_]  = s;
    head_         = (head_ + 1) % kWatchRing;
    if (n_ < kWatchRing)
        ++n_;
    ++added_;
}

// Least squares of one offset per segment (between cuts), a common drift and a sine of this period. Per-segment centred
// co-moments (Welford, single precision: the S3 has no double FPU) of v = {t, sin, cos, y}, then t taken out of the rest.
bool MountWatch::fit(float periodS, float &explained, float &amp) const
{
    const float w      = 6.2831853f / periodS;
    const uint32_t t0  = at(0).ms;
    float s[4][4]      = {};
    float mean[4]      = {};
    int m = 0, segs = 0;
    for (int k = 0; k < n_; ++k)
    {
        const WatchSample &p = at(k);
        const float t        = ((p.ms - t0) & 0x7fffffffu) * 0.001f;
        const float v[4]     = {t, std::sin(w * t), std::cos(w * t), p.ra};
        if (k == 0 || p.cut)
        {
            m = 0;
            ++segs;
        }
        if (++m == 1)
        {
            for (int i = 0; i < 4; ++i)
                mean[i] = v[i];
            continue;
        }
        const float inv = 1.0f / m;
        float d[4];
        for (int i = 0; i < 4; ++i)
        {
            d[i] = v[i] - mean[i];
            mean[i] += d[i] * inv;
        }
        for (int i = 0; i < 4; ++i)
            for (int j = i; j < 4; ++j)
                s[i][j] += d[i] * (v[j] - mean[j]);
    }
    if (n_ - segs - 3 < kWatchMinDof || !(s[0][0] > 0))
        return false;
    const auto rest = [&](int i, int j) { return s[i][j] - s[0][i] * s[0][j] / s[0][0]; };
    const float ss = rest(1, 1), sc = rest(1, 2), cc = rest(2, 2), sy = rest(1, 3), cy = rest(2, 3), yy = rest(3, 3);
    const float det = ss * cc - sc * sc;
    if (!(det > 1e-4f * ss * cc) || !(yy > 0))
        return false;
    const float a = (cc * sy - sc * cy) / det, b = (ss * cy - sc * sy) / det;
    explained     = (a * sy + b * cy) / yy;
    amp           = std::hypot(a, b);
    return std::isfinite(explained) && std::isfinite(amp);
}

// A pass: trial frequencies a quarter of the resolution (1 / span) apart, one a call.
void MountWatch::step()
{
    if (hint_ != Hint::None)
        return;
    constexpr float kFMin = 1 / kWatchMaxPeriodS, kFMax = 1 / kWatchMinPeriodS;
    if (trial_ == 0)
    {
        if (added_ == passed_ || n_ < kWatchMinDof)
            return;  // nothing new
        passed_     = added_;
        uint32_t sampled = 0;
        for (int i = 1; i < n_; ++i)
        {
            const uint32_t d = (at(i).ms - at(i - 1).ms) & 0x7fffffffu;
            if (d <= kWatchGapMs)
                sampled += d;
        }
        sampledS_ = sampled * 0.001f;
        if (sampledS_ < kWatchMinPeriods * kWatchMinPeriodS)
            return;
        const float span = ((at(n_ - 1).ms - at(0).ms) & 0x7fffffffu) * 0.001f;
        df_              = 0.25f / span;
        trials_          = static_cast<int>((kFMax - kFMin) / df_) + 1;
        bestExpl_        = 0;
    }
    // The best of the pass must itself span kWatchMinPeriods: trials down to one period fewer are fitted too, so a longer
    // period still filling up is not taken for a shorter one on its shoulder.
    const float f = kFMax - trial_ * df_;
    float expl = 0, amp = 0;
    if (sampledS_ * f >= kWatchMinPeriods - 1 && fit(1 / f, expl, amp) && expl > bestExpl_)
    {
        bestExpl_ = expl;
        bestAmp_  = amp;
        bestS_    = 1 / f;
    }
    if (++trial_ < trials_)
        return;
    trial_ = 0;
    if (bestExpl_ >= kWatchMinExplained && bestAmp_ >= kWatchMinAmpArcsec && sampledS_ >= kWatchMinPeriods * bestS_)
    {
        hint_    = Hint::RaPeriod;
        periodS_ = bestS_;
        amp_     = bestAmp_;
    }
}

const char *MountWatch::hint() const
{
    return hint_ == Hint::RaPeriod ? "raPeriod" : "";
}

bool MountWatch::line(char *out, size_t cap) const
{
    if (hint_ != Hint::RaPeriod)
        return false;
    const int k = std::snprintf(out, cap, "mount check suggested: the RA error repeats every %.1f min%s, %.1f\" either way\n",
                                static_cast<double>(periodS_ / 60),
                                std::fabs(periodS_ - kWatchMotorTurnS) <= 0.1f * kWatchMotorTurnS ? " (RA motor turn)" : "",
                                static_cast<double>(amp_));
    return k > 0 && static_cast<size_t>(k) < cap;
}
}  // namespace iris
