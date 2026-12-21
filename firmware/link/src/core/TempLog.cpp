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

void Ring::stampClock(uint32_t utcNow, uint32_t upNow)
{
    for (size_t i = 0; i < n_; ++i)
    {
        Sample &s = buf_[i];
        if (!s.utc && s.up <= upNow && utcNow >= upNow - s.up)
            s.utc = utcNow - (upNow - s.up);
    }
}

void Ring::prepend(const Sample *older, size_t k)
{
    if (k > cap_ - n_)
    {
        older += k - (cap_ - n_);  // the newest of them fit
        k = cap_ - n_;
    }
    const size_t first = (head_ + cap_ - n_) % cap_;
    for (size_t i = 0; i < k; ++i)
        buf_[(first + cap_ - k + i) % cap_] = older[i];
    n_ += k;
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

void slotMeans(const Sample *s, size_t n, uint32_t now, Slot *out)
{
    for (size_t i = 0; i < kSlots; ++i)
        out[i] = Slot{kNone, kNone, {0, 0}, {0, 0}};
    const int64_t start = static_cast<int64_t>(now) - static_cast<int64_t>(kSlots * kSlotS);
    for (size_t i = 0; i < n; ++i)
    {
        if (!s[i].utc || s[i].utc < start || s[i].utc >= now)
            continue;
        Slot &o = out[(s[i].utc - start) / kSlotS];
        for (int k = 0; k < 2; ++k)
        {
            const int16_t v = k ? s[i].cam : s[i].chip;
            if (v != kNone)
            {
                o.sum[k] += v;
                ++o.cnt[k];
            }
        }
    }
    for (size_t i = 0; i < kSlots; ++i)
    {
        int16_t *r[2] = {&out[i].chip, &out[i].cam};
        for (int k = 0; k < 2; ++k)
        {
            const long sum = out[i].sum[k], cnt = out[i].cnt[k];
            if (cnt)
                *r[k] = static_cast<int16_t>((2 * sum + (sum < 0 ? -cnt : cnt)) / (2 * cnt));
        }
    }
}

namespace
{
// "-12.3" / "4.5" / "" (-> kNone) up to the end of the field; false when it is not a number with one decimal.
bool tenthsField(const char *p, const char *e, int16_t &v)
{
    if (p == e)
    {
        v = kNone;
        return true;
    }
    const bool neg = *p == '-';
    p += neg;
    long a = 0;
    const char *d = p;
    while (p < e && *p >= '0' && *p <= '9' && p - d < 4)
        a = a * 10 + (*p++ - '0');
    if (p == d || p + 2 != e || *p != '.' || p[1] < '0' || p[1] > '9')
        return false;
    a = a * 10 + (p[1] - '0');
    v = static_cast<int16_t>(neg ? -a : a);
    return true;
}
}  // namespace

bool parseCsvRow(const char *line, size_t len, Sample &out)
{
    while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        --len;
    constexpr size_t kIso = 20;  // "2026-12-21T08:07:10Z"
    if (len < kIso + 1 || line[kIso] != ',')
        return false;
    char compact[17];  // "20261221T080710Z"
    const char *p = line;
    size_t j      = 0;
    for (size_t i = 0; i < kIso; ++i)
        if (i != 4 && i != 7 && i != 13 && i != 16)
            compact[j++] = line[i];
    compact[j] = '\0';
    const uint32_t utc = nights::phoneUtc(compact);
    if (!utc || line[4] != '-' || line[7] != '-' || line[13] != ':' || line[16] != ':')
        return false;
    const char *end = line + len;
    const char *c1 = static_cast<const char *>(std::memchr(p + kIso + 1, ',', len - kIso - 1));
    if (!c1)
        return false;
    uint32_t up = 0;
    const char *q = p + kIso + 1;
    if (q == c1 || c1 - q > 10)
        return false;
    for (; q < c1; ++q)
    {
        if (*q < '0' || *q > '9')
            return false;
        up = up * 10 + static_cast<uint32_t>(*q - '0');
    }
    const char *c2 = static_cast<const char *>(std::memchr(c1 + 1, ',', static_cast<size_t>(end - c1 - 1)));
    int16_t chip, cam;
    if (!c2 || !tenthsField(c1 + 1, c2, chip) || !tenthsField(c2 + 1, end, cam))
        return false;
    out = Sample{utc, up, chip, cam};
    return true;
}

size_t csvRows(const char *buf, size_t n, bool skipFirst, uint32_t from, uint32_t before, Sample *out, size_t nOut, size_t cap)
{
    for (size_t at = 0; at < n;)
    {
        const char *nl = static_cast<const char *>(std::memchr(buf + at, '\n', n - at));
        const size_t len = nl ? static_cast<size_t>(nl - (buf + at)) : n - at;
        Sample r;
        if (!skipFirst && nl && parseCsvRow(buf + at, len, r) && r.utc >= from && r.utc < before)  // no '\n': torn last line
        {
            if (nOut == cap)  // full: the oldest goes, like Ring::prepend (shortcut: a copy per row, only past 6 h of rows)
            {
                std::memmove(out, out + 1, (cap - 1) * sizeof(Sample));
                --nOut;
            }
            out[nOut++] = r;
        }
        skipFirst = false;
        at += len + 1;
    }
    return nOut;
}

size_t jsonHead(char *out, size_t cap, uint32_t now)
{
    const int n = std::snprintf(out, cap, "{\"step\":%lu,\"now\":%lu,\"chip\":[", static_cast<unsigned long>(kSlotS),
                                static_cast<unsigned long>(now));
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

size_t jsonSeries(const Slot *s, size_t n, size_t from, bool cam, char *out, size_t cap, size_t &next)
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
