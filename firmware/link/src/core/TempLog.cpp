#include "core/TempLog.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/Nights.hpp"

namespace bridge::templog
{
int16_t tenths(float c)
{
    if (!std::isfinite(c))
        return kNone;
    const float t = std::round(c * 10.0f);  // half away from zero
    return static_cast<int16_t>(t > 3000.0f ? 3000 : t < -3000.0f ? -3000 : t);
}

void Ring::push(const Sample &s)
{
    buf_[head_] = s;
    head_       = (head_ + 1) % cap_;
    if (n_ < cap_)
        ++n_;
}

size_t Ring::copyTo(Sample *out) const
{
    const size_t first = (head_ + cap_ - n_) % cap_;
    for (size_t i = 0; i < n_; ++i)
        out[i] = buf_[(first + i) % cap_];
    return n_;
}

namespace
{
// "-12.3" ("-0.5": the sign is its own).
int fmtTenths(int16_t v, char *out, size_t cap)
{
    const int a = v < 0 ? -v : v;
    return std::snprintf(out, cap, "%s%d.%d", v < 0 ? "-" : "", a / 10, a % 10);
}
}  // namespace

bool csvName(uint32_t utc, char *out, size_t cap)
{
    char compact[24];
    const bool clock = nights::compactOf(utc, compact, sizeof(compact));  // "20261205T213000Z"
    const int n      = clock ? std::snprintf(out, cap, "TEMP_%.8s.csv", compact) : std::snprintf(out, cap, "TEMP_NODATE.csv");
    return n > 0 && static_cast<size_t>(n) < cap;
}

size_t csvLine(const Sample &s, char *out, size_t cap)
{
    char iso[24] = "";
    if (s.utc && !nights::isoOf(s.utc, iso, sizeof(iso)))
        iso[0] = '\0';
    char chip[12] = "", cam[12] = "";
    if (s.chip != kNone)
        fmtTenths(s.chip, chip, sizeof(chip));
    if (s.cam != kNone)
        fmtTenths(s.cam, cam, sizeof(cam));
    const int n = std::snprintf(out, cap, "%s,%lu,%s,%s\n", iso, static_cast<unsigned long>(s.up), chip, cam);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t minuteMeans(const Sample *s, size_t n, Sample *out)
{
    size_t j = 0;
    for (size_t at = 0; at < n; ++j)
    {
        const size_t first = n % kPerPoint ? n % kPerPoint : kPerPoint;  // the oldest group takes the remainder
        const size_t len   = at == 0 ? first : kPerPoint;
        long sum[2]        = {0, 0};
        int cnt[2]         = {0, 0};
        for (size_t i = at; i < at + len; ++i)
            for (int k = 0; k < 2; ++k)
            {
                const int16_t v = k ? s[i].cam : s[i].chip;
                if (v != kNone)
                {
                    sum[k] += v;
                    ++cnt[k];
                }
            }
        Sample m = s[at + len - 1];  // the newest member's clock
        int16_t *r[2] = {&m.chip, &m.cam};
        for (int k = 0; k < 2; ++k)  // mean, half away from zero
            *r[k] = cnt[k] ? static_cast<int16_t>((2 * sum[k] + (sum[k] < 0 ? -cnt[k] : cnt[k])) / (2 * cnt[k])) : kNone;
        out[j] = m;
        at += len;
    }
    return j;
}

size_t jsonHead(char *out, size_t cap, uint32_t now, uint32_t up)
{
    const int n = std::snprintf(out, cap, "{\"step\":%lu,\"now\":%lu,\"up\":%lu,\"chip\":[", static_cast<unsigned long>(kPointS),
                                static_cast<unsigned long>(now), static_cast<unsigned long>(up));
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t jsonSeries(const Sample *s, size_t n, size_t from, bool cam, char *out, size_t cap, size_t &next)
{
    size_t used = 0;
    next        = from;
    for (; next < n; ++next)
    {
        const int16_t v = cam ? s[next].cam : s[next].chip;
        char e[16];
        const int len = v == kNone ? std::snprintf(e, sizeof(e), "null") : fmtTenths(v, e, sizeof(e));
        const size_t comma = next > 0 ? 1 : 0;  // the first element of the whole series has none
        if (used + comma + static_cast<size_t>(len) > cap)
            break;
        if (comma)
            out[used++] = ',';
        std::memcpy(out + used, e, static_cast<size_t>(len));
        used += static_cast<size_t>(len);
    }
    return used;
}
}  // namespace bridge::templog
