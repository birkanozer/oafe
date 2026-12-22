#include "core/Objects.hpp"

#include <cstdio>
#include <cstring>

namespace iris::objects
{
const char *const kTypes[] = {"Other", "*",    "**",  "*Ass", "OCl",  "GCl",  "Cl+N", "G",   "GPair", "GTrpl", "GGroup",
                              "PN",    "HII",  "DrkN", "EmN", "Neb",  "RfN",  "SNR",  "Nova", "NonEx", "Dup"};
static_assert(sizeof(kTypes) / sizeof(kTypes[0]) == kTypeCount, "kTypeCount");

namespace
{
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }

uint16_t get16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t get32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

bool ciEqual(const char *a, size_t an, const char *b)
{
    size_t i = 0;
    for (; i < an && b[i]; ++i)
        if (upper(a[i]) != upper(b[i]))
            return false;
    return i == an && !b[i];
}
bool ciPrefix(const char *a, size_t an, const char *b)  // b starts a[0..an)
{
    size_t i = 0;
    for (; b[i]; ++i)
        if (i >= an || upper(a[i]) != upper(b[i]))
            return false;
    return true;
}
bool ciContains(const char *a, size_t an, const char *b)
{
    const size_t bn = std::strlen(b);
    for (size_t i = 0; i + bn <= an; ++i)
        if (ciPrefix(a + i, an - i, b))
            return true;
    return false;
}
}  // namespace

bool checkHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &objects, uint32_t *version)
{
    if (n < kHeadBytes || std::memcmp(p, "OACNOBJ1", 8) != 0)
        return false;
    const uint32_t v = get32(p + 8);
    if (v != 1 && v != 2)
        return false;
    const uint32_t count = get32(p + 12), bytes = get32(p + 16);
    if (count > kMaxObjects || bytes != total || bytes < kHeadBytes + (fixedBytes(v) + 2ULL) * count ||
        bytes > kHeadBytes + 255ULL * count)
        return false;
    objects = count;
    if (version)
        *version = v;
    return true;
}

bool queryOk(const char *q, char *out, size_t cap)
{
    while (*q == ' ')
        ++q;
    size_t n = std::strlen(q);
    while (n && q[n - 1] == ' ')
        --n;
    if (n == 0 || n > kQueryMax || n >= cap)
        return false;
    for (size_t i = 0; i < n; ++i)
        if (!(letter(q[i]) || digit(q[i]) || std::strchr(" '-.&+", q[i])))
            return false;
    std::memcpy(out, q, n);
    out[n] = '\0';
    return true;
}

bool limitOk(const char *text, bool present, int &limit)
{
    if (!present)
    {
        limit = kLimitDefault;
        return true;
    }
    int v    = 0;
    size_t n = 0;
    for (; digit(text[n]) && n < 3; ++n)
        v = v * 10 + (text[n] - '0');
    if (text[n] || v < 1 || v > kLimitMax)
        return false;
    limit = v;
    return true;
}

void idKey(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    for (const char *p = in; *p && o + 1 < cap; ++p)
    {
        if (*p == ' ')
            continue;
        if (*p == '0' && o > 0 && letter(out[o - 1]))
        {
            const char *q = p + 1;
            while (*q == ' ')
                ++q;
            if (digit(*q))
                continue;
        }
        out[o++] = upper(*p);
    }
    out[o] = '\0';
}

int rank(const Obj &o, const char *query)
{
    char kq[kQueryMax + 1], kid[kIdMax + 1], mk[8] = "";
    idKey(query, kq, sizeof(kq));
    idKey(o.id, kid, sizeof(kid));
    if (o.m)
        std::snprintf(mk, sizeof(mk), "M%u", static_cast<unsigned>(o.m));
    const size_t kqn = std::strlen(kq), kidn = std::strlen(kid), mkn = std::strlen(mk);
    int best = -1;
    auto take = [&best](int r) {
        if (best < 0 || r < best)
            best = r;
    };
    if (kqn)
    {
        if (ciEqual(kid, kidn, kq) || (mkn && ciEqual(mk, mkn, kq)))
            take(0);
        else if (ciPrefix(kid, kidn, kq) || (mkn && ciPrefix(mk, mkn, kq)))
            take(1);
        else if (ciContains(kid, kidn, kq))
            take(2);
    }
    for (const char *s = o.names; *s && best != 0;)
    {
        const char *e = std::strchr(s, ',');
        const size_t n = e ? static_cast<size_t>(e - s) : std::strlen(s);
        if (ciEqual(s, n, query))
            take(0);
        else if (ciPrefix(s, n, query))
            take(1);
        else if (ciContains(s, n, query))
            take(2);
        s += n + (e ? 1 : 0);
    }
    return best;
}

Scan::Scan(const char *query, int limit) : limit_(limit < 0 ? 0 : limit > kLimitMax ? kLimitMax : limit)
{
    std::snprintf(query_, sizeof(query_), "%s", query ? query : "");
}

bool Scan::record(const uint8_t *r, size_t n)
{
    const size_t fixed = fixedBytes(version_);
    if (n < fixed + 2 || r[0] != n)
        return false;
    Obj o;
    o.ra    = get32(r + 1);
    o.dec   = static_cast<int32_t>(get32(r + 5));
    o.mag   = static_cast<int16_t>(get16(r + 9));
    o.size  = get16(r + 11);
    if (version_ != 1)
    {
    }
    o.type  = r[fixed - 2];
    o.m     = r[fixed - 1];
    if (o.ra >= 8640000 || o.dec > 3240000 || o.dec < -3240000 || o.type >= kTypeCount || o.m > 110)
        return false;
    const uint8_t *id = r + fixed;
    const void *nul   = std::memchr(id, 0, n - fixed);
    if (!nul)
        return false;
    const size_t idn = static_cast<size_t>(static_cast<const uint8_t *>(nul) - id);
    if (idn == 0 || idn > kIdMax)
        return false;
    std::memcpy(o.id, id, idn + 1);
    const size_t nn = n - fixed - idn - 1;
    std::memcpy(o.names, id + idn + 1, nn);
    o.names[nn] = '\0';
    if (std::memchr(o.names, 0, nn))
        return false;
    const uint32_t order = seen_++;
    const int rk         = query_[0] ? rank(o, query_) : -1;
    if (rk < 0)
        return true;
    ++total_;
    if (limit_ == 0)
        return true;
    auto worse = [](const Hit &a, int rka, int16_t mag, uint32_t ord) {  // a after (rk, mag, ord)
        if (a.rank != rka)
            return a.rank > rka;
        if (a.mag != mag)
            return a.mag > mag;
        return a.order > ord;
    };
    if (nHits_ == limit_ && !worse(hits_[nHits_ - 1], rk, o.mag, order))
        return true;
    int at = nHits_ < limit_ ? nHits_++ : nHits_ - 1;
    while (at > 0 && worse(hits_[at - 1], rk, o.mag, order))
    {
        hits_[at] = hits_[at - 1];
        --at;
    }
    hits_[at] = Hit{rk, o.mag, order, o};
    return true;
}

bool Scan::feed(const uint8_t *p, size_t n)
{
    while (n)
    {
        if (carryN_ == 0)
        {
            const size_t len = p[0];
            if (len < fixedBytes(version_) + 2)
                return false;
            if (n >= len)
            {
                if (!record(p, len))
                    return false;
                p += len;
                n -= len;
                continue;
            }
        }
        const size_t len  = carryN_ ? carry_[0] : p[0];
        const size_t take = len - carryN_ < n ? len - carryN_ : n;
        std::memcpy(carry_ + carryN_, p, take);
        carryN_ += take;
        p += take;
        n -= take;
        if (carryN_ == len)
        {
            carryN_ = 0;
            if (!record(carry_, len))
                return false;
        }
    }
    return true;
}

bool Scan::finish(uint32_t objects) const
{
    return carryN_ == 0 && seen_ == objects;
}

size_t Scan::json(char *out, size_t cap) const
{
    size_t at = 0;
    auto put  = [&](const char *fmt, auto... args) {
        if (at >= cap)
            return;
        int k;
        if constexpr (sizeof...(args) == 0)
            k = std::snprintf(out + at, cap - at, "%s", fmt);  // plain text: no format string without arguments
        else
            k = std::snprintf(out + at, cap - at, fmt, args...);
        at = k < 0 ? cap : at + static_cast<size_t>(k);
    };
    auto str = [&](const char *s, size_t n) {  // a JSON string: '"' and '\\' escaped, bytes outside ASCII text \u00XX
        put("\"");
        for (size_t i = 0; i < n; ++i)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == '"' || c == '\\')
                put("\\%c", c);
            else if (c < 0x20 || c > 0x7e)
                put("\\u%04x", c);
            else
                put("%c", c);
        }
        put("\"");
    };
    put("{\"ok\":true,\"total\":%lu,\"results\":[", static_cast<unsigned long>(total_));
    for (int i = 0; i < nHits_; ++i)
    {
        const Obj &o = hits_[i].o;
        put("%s{\"id\":", i ? "," : "");
        str(o.id, std::strlen(o.id));
        if (o.m)
            put(",\"m\":%u", static_cast<unsigned>(o.m));
        put(",\"type\":\"%s\",\"ra\":%.5f,\"dec\":%.5f", kTypes[o.type], o.ra / 24000.0, o.dec / 36000.0);
        if (o.mag != kNoMag)
            put(",\"mag\":%.2f", o.mag / 100.0);
        if (o.size)
            put(",\"size\":%.1f", o.size / 10.0);
        if (o.names[0])
        {
            put(",\"names\":[");
            bool first = true;
            for (const char *s = o.names; *s;)
            {
                const char *e  = std::strchr(s, ',');
                const size_t n = e ? static_cast<size_t>(e - s) : std::strlen(s);
                if (n)
                {
                    if (!first)
                        put(",");
                    str(s, n);
                    first = false;
                }
                s += n + (e ? 1 : 0);
            }
            put("]");
        }
        put("}");
    }
    put("]}");
    return at < cap ? at : 0;
}

}  // namespace iris::objects
