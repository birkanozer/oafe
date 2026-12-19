#include "core/CamTemp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/Session.hpp"

namespace bridge
{
bool ntcCfgValid(const NtcCfg &c)
{
    return c.b >= 2000 && c.b <= 6000 && c.r25 >= 1000 && c.r25 <= 200000 && c.rFixed >= 1000 && c.rFixed <= 200000;
}

bool ntcCelsius(int mv, const NtcCfg &cfg, float &out)
{
    auto ok = [](float v) { return std::isfinite(v) && v > 0; };
    if (mv >= 3050 || mv < 100 || !ok(cfg.b) || !ok(cfg.r25) || !ok(cfg.rFixed))
        return false;
    const double r = static_cast<double>(cfg.rFixed) * mv / (3300 - mv);
    out            = static_cast<float>(1.0 / (1.0 / 298.15 + std::log(r / cfg.r25) / cfg.b) - 273.15);
    return std::isfinite(out);
}

void NtcTrust::feed(bool valid, float c)
{
    if (!valid || !std::isfinite(c) || c < -25 || c > 60 || (n_ > 0 && std::fabs(c - w_[(head_ + kCount - 1) % kCount]) > 3.0f))
    {
        n_ = 0;
        return;
    }
    w_[head_] = c;
    head_     = (head_ + 1) % kCount;
    if (n_ < kCount)
        n_++;
}

bool NtcTrust::trusted() const
{
    if (n_ < kCount)
        return false;
    const auto mm = std::minmax_element(w_, w_ + kCount);
    return *mm.second - *mm.first <= 2.0f;
}

void tempKey(bool have, float c, char *out, size_t cap)
{
    if (!have)
    {
        std::snprintf(out, cap, "%s", kTempKeyNone);
        return;
    }
    const int step = static_cast<int>(std::lround(c / 5)) * 5;  // lround: half away from zero; int 0 has no sign
    std::snprintf(out, cap, "t%d", step);
}

float ccdRound(float c)
{
    return std::round(c * 10.0f) / 10.0f + 0.0f;  // + 0: no -0.0
}

TempStats tempStats(float *c, int n)
{
    if (!c || n <= 0)
        return TempStats{0, 0, 0, 0};
    const int k = static_cast<int>(std::partition(c, c + n, [](float v) { return std::isfinite(v); }) - c);
    if (k == 0)
        return TempStats{0, 0, 0, 0};
    std::sort(c, c + k);
    return TempStats{k, c[0], k % 2 ? c[k / 2] : (c[k / 2 - 1] + c[k / 2]) / 2, c[k - 1]};
}
}  // namespace bridge
