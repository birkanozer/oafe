#include "core/Objects.hpp"

#include <cstdio>
#include <cstring>

#include "core/Tycho.hpp"

namespace bridge::objects
{
const char *const kTypes[] = {"Other", "*",    "**",  "*Ass", "OCl",  "GCl",  "Cl+N", "G",   "GPair", "GTrpl", "GGroup",
                              "PN",    "HII",  "DrkN", "EmN", "Neb",  "RfN",  "SNR",  "Nova", "NonEx", "Dup"};
static_assert(sizeof(kTypes) / sizeof(kTypes[0]) == kTypeCount, "kTypeCount");

namespace
{
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }

void put16(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint16_t get16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t get32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

// Printable ASCII but '"' and '\\'; anything else '?'.
void sanitize(char *s)
{
    for (; *s; ++s)
        if (*s < 0x20 || *s > 0x7e || *s == '"' || *s == '\\')
            *s = '?';
}

// "[-]digits[.digits]" scaled by 10^decimals, the first dropped digit rounding half up. False beyond 9 digits
// once scaled (`long` is 32 bits on the ESP32 and MinGW; the sexagesimal total stays under 2^31 too).
bool decimal(const char *s, int decimals, long &out)
{
    bool neg = false;
    if (*s == '-')
    {
        neg = true;
        ++s;
    }
    long v     = 0;
    int digits = 0, frac = -1;
    bool round = false;
    for (; *s; ++s)
    {
        if (*s == '.' && frac < 0)
        {
            frac = 0;
            continue;
        }
        if (!digit(*s))
            return false;
        if (frac >= decimals)
        {
            if (frac == decimals)
                round = *s >= '5';
            ++frac;
            continue;
        }
        if (++digits > 9)
            return false;
        v = v * 10 + (*s - '0');
        if (frac >= 0)
            ++frac;
    }
    const int pad = decimals - (frac < 0 ? 0 : (frac > decimals ? decimals : frac));
    if (digits == 0 || digits + pad > 9)  // 9 digits once scaled: a 32-bit long never wraps (make_objects.py: same)
        return false;
    for (int f = 0; f < pad; ++f)
        v *= 10;
    v += round;
    out = neg ? -v : v;
    return true;
}

// "D:M:S[.s]" (D 1..3 digits, M 1..2, S a decimal under 60) in units of 10^-decimals seconds; `sign`: an optional
// leading '+' or '-'.
bool sexagesimal(const char *s, int decimals, bool sign, long &out)
{
    bool neg = false;
    if (sign && (*s == '+' || *s == '-'))
        neg = *s++ == '-';
    const char *c1 = std::strchr(s, ':');
    const char *c2 = c1 ? std::strchr(c1 + 1, ':') : nullptr;
    if (!c2 || std::strchr(c2 + 1, ':') || c1 == s || c1 - s > 3 || c2 == c1 + 1 || c2 - c1 > 3 || c2[1] == '-')
        return false;
    long d = 0, m = 0, sec = 0;
    for (const char *p = s; p < c2; ++p)
        if (p != c1 && !digit(*p))
            return false;
    for (const char *p = s; p < c1; ++p)
        d = d * 10 + (*p - '0');
    for (const char *p = c1 + 1; p < c2; ++p)
        m = m * 10 + (*p - '0');
    if (!decimal(c2 + 1, decimals, sec))
        return false;
    long unit = 1;
    for (int i = 0; i < decimals; ++i)
        unit *= 10;
    if (m >= 60 || sec >= 60 * unit)
        return false;
    const long v = (d * 3600 + m * 60) * unit + sec;
    out          = neg ? -v : v;
    return true;
}

// "NGC0224" -> "NGC 224": the letters, a space, the number without leading zeros, the rest.
void display(const char *name, char *out, size_t cap)
{
    size_t i = 0;
    while (letter(name[i]))
        ++i;
    if (i == 0 || !digit(name[i]))
    {
        std::snprintf(out, cap, "%s", name);
        return;
    }
    size_t j = i;
    while (digit(name[j]))
        ++j;
    size_t z = i;
    while (z + 1 < j && name[z] == '0')
        ++z;
    std::snprintf(out, cap, "%.*s %.*s%s", static_cast<int>(i), name, static_cast<int>(j - z), name + z, name + j);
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

bool csvField(const char *line, size_t n, int index, char *out, size_t cap)
{
    if (n && line[n - 1] == '\r')
        --n;
    size_t pos = 0, o = 0;
    bool fits  = true;
    for (int k = 0;; ++k)
    {
        const bool want = k == index;
        o               = 0;
        auto add        = [&](char c) {
            if (!want)
                return;
            if (o + 1 < cap)
                out[o++] = c;
            else
                fits = false;
        };
        if (pos < n && line[pos] == '"')
        {
            ++pos;
            while (pos < n)
            {
                if (line[pos] == '"')
                {
                    if (pos + 1 < n && line[pos + 1] == '"')
                    {
                        add('"');
                        pos += 2;
                        continue;
                    }
                    ++pos;
                    break;
                }
                add(line[pos++]);
            }
            while (pos < n && line[pos] != ';')  // text after the closing quote: dropped
                ++pos;
        }
        else
            while (pos < n && line[pos] != ';')
                add(line[pos++]);
        if (want)
        {
            if (cap)
                out[o] = '\0';
            return fits && cap;
        }
        if (pos >= n)
            return false;
        ++pos;  // the ';'
    }
}

bool parseRow(const char *line, size_t n, Obj &out)
{
    char name[48], type[16], ra[24], dec[24], f[24];
    if (!csvField(line, n, 0, name, sizeof(name)) || !csvField(line, n, 1, type, sizeof(type)) ||
        !csvField(line, n, 2, ra, sizeof(ra)) || !csvField(line, n, 3, dec, sizeof(dec)))
        return false;
    if (std::strcmp(name, "Name") == 0 || std::strcmp(type, "NonEx") == 0 || !name[0])
        return false;
    long r = 0, d = 0;
    if (!sexagesimal(ra, 2, false, r) || r >= 8640000 || !sexagesimal(dec, 1, true, d) || d > 3240000 ||
        d < -3240000)
        return false;
    Obj o;
    sanitize(name);
    char id[64];
    display(name, id, sizeof(id));
    if (std::strlen(id) > kIdMax)
        return false;
    std::strcpy(o.id, id);
    o.ra  = static_cast<uint32_t>(r);
    o.dec = static_cast<int32_t>(d);
    for (int t = 1; t < kTypeCount; ++t)
        if (std::strcmp(type, kTypes[t]) == 0)
            o.type = static_cast<uint8_t>(t);
    long v = 0;
    if (csvField(line, n, 5, f, sizeof(f)) && decimal(f, 1, v) && v > 0 && v <= 65535)
        o.size = static_cast<uint16_t>(v);
    if (csvField(line, n, 6, f, sizeof(f)) && decimal(f, 1, v) && v > 0 && v <= 65535)
        o.minor = static_cast<uint16_t>(v);
    if (csvField(line, n, 13, f, sizeof(f)) && decimal(f, 2, v) && v > -32767 && v < kNoMag)
        o.surf = static_cast<int16_t>(v);
    if ((csvField(line, n, 9, f, sizeof(f)) && decimal(f, 2, v) && v > -32767 && v < kNoMag) ||
        (csvField(line, n, 8, f, sizeof(f)) && decimal(f, 2, v) && v > -32767 && v < kNoMag))
        o.mag = static_cast<int16_t>(v);
    if (std::strcmp(type, "Dup") != 0 && csvField(line, n, 23, f, sizeof(f)) && f[0] != '-' && decimal(f, 0, v) &&
        v > 0 && v <= 110)
        o.m = static_cast<uint8_t>(v);
    char names[400];
    if (csvField(line, n, 28, names, sizeof(names)))
    {
        sanitize(names);
        size_t len       = std::strlen(names);
        const size_t max = 255 - kFixedBytesV2 - 2 - std::strlen(o.id);  // a v2 record: 255 - fixed - id - NUL
        if (len > max)
        {
            size_t k = max;
            while (k > 0 && names[k] != ',')
                --k;
            len = k > 0 ? k : max;
        }
        std::memcpy(o.names, names, len);
        o.names[len] = '\0';
    }
    out = o;
    return true;
}

size_t packRec(const Obj &o, uint8_t *out)
{
    const size_t idn = std::strlen(o.id), nn = std::strlen(o.names);
    const size_t len = kFixedBytesV2 + idn + 1 + nn;
    if (idn == 0 || idn > kIdMax || len > 255)
        return 0;
    out[0] = static_cast<uint8_t>(len);
    put32(out + 1, o.ra);
    put32(out + 5, static_cast<uint32_t>(o.dec));
    put16(out + 9, static_cast<uint16_t>(o.mag));
    put16(out + 11, o.size);
    put16(out + 13, o.minor);
    put16(out + 15, static_cast<uint16_t>(o.surf));
    out[17] = o.type;
    out[18] = o.m;
    std::memcpy(out + kFixedBytesV2, o.id, idn + 1);
    std::memcpy(out + kFixedBytesV2 + idn + 1, o.names, nn);
    return len;
}

void header(uint32_t objects, uint32_t bytes, uint8_t out[kHeadBytes])
{
    std::memset(out, 0, kHeadBytes);
    std::memcpy(out, "OAFEOBJ1", 8);
    put32(out + 8, 2);
    put32(out + 12, objects);
    put32(out + 16, bytes);
    std::memcpy(out + 20, kSource, sizeof(kSource) - 1);
}

bool checkHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &objects, uint32_t *version)
{
    if (n < kHeadBytes || std::memcmp(p, "OAFEOBJ1", 8) != 0)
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
    long v = 0;
    if (!text[0] || text[0] == '-' || std::strlen(text) > 3 || !decimal(text, 0, v) || std::strchr(text, '.') ||
        v < 1 || v > kLimitMax)
        return false;
    limit = static_cast<int>(v);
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
        o.minor = get16(r + 13);
        o.surf  = static_cast<int16_t>(get16(r + 15));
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

std::vector<uint8_t> buildInMemory(const std::vector<const char *> &lines)
{
    std::vector<uint8_t> f(kHeadBytes);
    uint32_t count = 0;
    for (const char *l : lines)
    {
        Obj o;
        uint8_t rec[255];
        size_t n = std::strlen(l);
        if (n > tycho::Lines::kMaxLine)
            n = tycho::Lines::kMaxLine;
        if (!parseRow(l, n, o))
            continue;
        const size_t len = packRec(o, rec);
        f.insert(f.end(), rec, rec + len);
        ++count;
    }
    header(count, static_cast<uint32_t>(f.size()), f.data());
    return f;
}
}  // namespace bridge::objects
