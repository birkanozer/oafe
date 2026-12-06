#include "core/Tycho.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace bridge::tycho
{
namespace
{
constexpr double kPi       = 3.141592653589793;
constexpr double kDegToRad = kPi / 180.0;  // as CPython's math.radians

const double kPow10[] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};

// Python's round() to an integer: half to even.
long pyRound(double v)
{
    double r = std::floor(v);
    const double d = v - r;
    if (d > 0.5 || (d == 0.5 && std::fmod(r, 2.0) != 0.0))
        r += 1.0;
    return static_cast<long>(r);
}

// Python's float % for a positive divisor.
double pyMod(double a, double b)
{
    double m = std::fmod(a, b);
    if (m != 0.0)
    {
        if (m < 0)
            m += b;
    }
    else
        m = std::copysign(0.0, b);
    return m;
}

// line[a:b] of the Python script, as a number.
bool field(const char *line, size_t n, size_t a, size_t b, double &out)
{
    if (a >= n)
        return false;
    return fieldNum(line + a, (b < n ? b : n) - a, out);
}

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
uint16_t get16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | p[1] << 8);
}
uint32_t get32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

// make_catalog.py move(): linear proper motion over `years`, then the RA wrap and the Dec clamp.
void move(double ra, double dec, double pmRa, double pmDec, double years, double &raOut, double &decOut)
{
    const double dec2 = dec + pmDec * years / 3.6e6;
    const double c    = std::cos(dec * kDegToRad);
    const double ra2  = c > 1e-6 ? ra + pmRa * years / 3.6e6 / c : ra;
    raOut             = pyMod(ra2, 360.0);
    decOut            = std::max(-90.0, std::min(90.0, dec2));
}
}  // namespace

const Layout &layout()
{
    static const Layout L = [] {
        Layout l;
        uint32_t first  = 0;
        const int bands = static_cast<int>(std::lround(180 / kBandDeg));
        for (int b = 0; b < bands; ++b)
        {
            const double d0   = -90 + b * kBandDeg, d1 = -90 + (b + 1) * kBandDeg;
            const double edge = d0 * d1 > 0 ? std::min(std::fabs(d0), std::fabs(d1)) : 0.0;
            const long n      = std::max(1L, static_cast<long>(std::ceil(360 * std::cos(edge * kDegToRad) / kBandDeg)));
            l.bands.push_back({first, static_cast<uint32_t>(n)});
            first += static_cast<uint32_t>(n);
        }
        l.tiles = first;
        return l;
    }();
    return L;
}

bool fieldNum(const char *s, size_t n, double &out)
{
    size_t i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
    while (n > i && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
        --n;
    if (i == n)
        return false;
    bool neg = false;
    if (s[i] == '-' || s[i] == '+')
        neg = s[i++] == '-';
    int64_t v   = 0;
    int digits  = 0, frac = 0;
    bool dot    = false;
    for (; i < n; ++i)
    {
        if (s[i] == '.' && !dot)
            dot = true;
        else if (s[i] >= '0' && s[i] <= '9')
        {
            if (++digits > 15)
                return false;
            v = v * 10 + (s[i] - '0');
            frac += dot;
        }
        else
            return false;
    }
    if (digits == 0)
        return false;
    const double d = static_cast<double>(v) / kPow10[frac];
    out            = neg ? -d : d;
    return true;
}

bool parseLine(const char *line, size_t n, bool suppl, Rec &out)
{
    double ra = 0, dec = 0, pmRa = 0, pmDec = 0, vt = 0, bt = 0, years = 0;
    bool hasVt = false, hasBt = false;
    if (!suppl)
    {
        hasBt = field(line, n, 110, 116, bt);
        hasVt = field(line, n, 123, 129, vt);
        if (!field(line, n, 15, 27, ra))
        {
            // 'X': no mean position; the observed one (epoch ~1991) as it is
            if (!field(line, n, 152, 164, ra) || !field(line, n, 165, 177, dec))
                return false;
            years = 0;
        }
        else
        {
            if (!field(line, n, 28, 40, dec))
                return false;
            field(line, n, 41, 48, pmRa);
            field(line, n, 49, 56, pmDec);
            years = kEpoch - 2000.0;
        }
    }
    else
    {
        if (!field(line, n, 15, 27, ra) || !field(line, n, 28, 40, dec))
            return false;
        field(line, n, 41, 48, pmRa);
        field(line, n, 49, 56, pmDec);
        years = kEpoch - 1991.25;
        hasVt = field(line, n, 96, 102, vt);
        hasBt = field(line, n, 83, 89, bt);
    }
    double t1 = 0, t2 = 0, t3 = 0;
    const bool hasTyc = field(line, n, 0, 4, t1) && field(line, n, 5, 10, t2) && field(line, n, 11, 12, t3);
    double r = 0, d = 0;
    move(ra, dec, pmRa, pmDec, years, r, d);
    if (!hasVt && !hasBt)
        return false;
    const double mag = hasVt ? vt : bt;
    if (mag > kMagMax)
        return false;
    const Layout &L = layout();
    const uint32_t b = std::min(static_cast<uint32_t>(L.bands.size() - 1), static_cast<uint32_t>((d + 90) / kBandDeg));
    const uint32_t cells = L.bands[b].cells;
    const double w       = 360.0 / cells;
    const uint32_t c     = std::min(cells - 1, static_cast<uint32_t>(r / w));
    const long x         = std::min(65535L, std::max(0L, pyRound((r - c * w) / w * 65535)));
    const long y         = std::min(65535L, std::max(0L, pyRound((d - (-90 + b * kBandDeg)) / kBandDeg * 65535)));
    const long col       = hasBt && hasVt ? pyRound((bt - vt) * 1000) : -32768;
    out.tile = L.bands[b].first + c;
    out.mag  = static_cast<int16_t>(pyRound(mag * 1000));
    out.x    = static_cast<uint16_t>(x);
    out.y    = static_cast<uint16_t>(y);
    out.col  = static_cast<int16_t>(std::max(-32767L, std::min(32767L, col)));  // as the script: unknown ends -32767
    out.tyc  = hasTyc ? packTyc(static_cast<long>(t1), static_cast<long>(t2), static_cast<long>(t3)) : 0;
    return true;
}

void packRec(const Rec &r, uint8_t out[kRecBytes])
{
    put32(out, r.tile);
    put16(out + 4, static_cast<uint16_t>(r.mag));
    put16(out + 6, r.x);
    put16(out + 8, r.y);
    put16(out + 10, static_cast<uint16_t>(r.col));
    put32(out + 12, r.tyc);
}

Rec unpackRec(const uint8_t in[kRecBytes])
{
    return Rec{get32(in), static_cast<int16_t>(get16(in + 4)), get16(in + 6), get16(in + 8),
               static_cast<int16_t>(get16(in + 10)), get32(in + 12)};
}

uint32_t packTyc(long tyc1, long tyc2, long tyc3)
{
    if (tyc1 < 1 || tyc1 > 16383 || tyc2 < 1 || tyc2 > 16383 || tyc3 < 1 || tyc3 > 7)
        return 0;
    return static_cast<uint32_t>(tyc1) << 17 | static_cast<uint32_t>(tyc2) << 3 | static_cast<uint32_t>(tyc3);
}

void tycText(uint32_t id, char out[24])
{
    if (!id)
        out[0] = '\0';
    else
        std::snprintf(out, 24, "%lu-%lu-%lu", static_cast<unsigned long>(id >> 17),
                      static_cast<unsigned long>((id >> 3) & 16383), static_cast<unsigned long>(id & 7));
}

void idsHeader(uint32_t stars, uint8_t out[kIdsHeadBytes])
{
    std::memcpy(out, "OAETYCID", 8);
    put32(out + 8, 1);
    put32(out + 12, stars);
}

bool idsCheckHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &stars)
{
    if (n < kIdsHeadBytes || std::memcmp(p, "OAETYCID", 8) != 0 || get32(p + 8) != 1 ||
        kIdsHeadBytes + 4ULL * get32(p + 12) != total)
        return false;
    stars = get32(p + 12);
    return true;
}

bool recLess(const Rec &a, const Rec &b)
{
    if (a.tile != b.tile)
        return a.tile < b.tile;
    if (a.mag != b.mag)
        return a.mag < b.mag;
    if (a.x != b.x)
        return a.x < b.x;
    if (a.y != b.y)
        return a.y < b.y;
    if (a.col != b.col)
        return a.col < b.col;
    return a.tyc < b.tyc;
}

void packStar(const Rec &r, uint8_t out[kCatStarBytes])
{
    put16(out, r.x);
    put16(out + 2, r.y);
    put16(out + 4, static_cast<uint16_t>(r.mag));
    put16(out + 6, static_cast<uint16_t>(r.col));
}

void header(uint32_t stars, uint8_t out[kCatHeaderBytes])
{
    const Layout &L = layout();
    std::memset(out, 0, kCatHeaderBytes);
    std::memcpy(out, "OAESTAR1", 8);
    put32(out + 8, 1);
    put32(out + 12, stars);
    put32(out + 16, static_cast<uint32_t>(L.bands.size()));
    put32(out + 20, L.tiles);
    const float band = static_cast<float>(kBandDeg), mag = static_cast<float>(kMagMax);
    uint32_t u;
    std::memcpy(&u, &band, 4);
    put32(out + 24, u);
    std::memcpy(&u, &mag, 4);
    put32(out + 28, u);
    std::memcpy(out + 32, kSource, sizeof(kSource) - 1);
}

void Lines::feed(const uint8_t *p, size_t n, Fn fn, void *ctx)
{
    for (size_t i = 0; i < n; ++i)
    {
        if (p[i] == '\n')
        {
            fn(ctx, buf_, n_);
            n_ = 0;
        }
        else if (n_ < kMaxLine)
            buf_[n_++] = static_cast<char>(p[i]);
    }
}

void Lines::flush(Fn fn, void *ctx)
{
    if (n_)
        fn(ctx, buf_, n_);
    n_ = 0;
}

long gzipHeader(const uint8_t *p, size_t n)
{
    if (n < 10)
        return 0;
    if (p[0] != 0x1f || p[1] != 0x8b || p[2] != 8 || (p[3] & 0xe0))
        return -1;
    const uint8_t flg = p[3];
    size_t i          = 10;
    if (flg & 4)  // FEXTRA
    {
        if (n < i + 2)
            return 0;
        i += 2 + (p[i] | p[i + 1] << 8);
    }
    for (const uint8_t f : {uint8_t{8}, uint8_t{16}})  // FNAME, FCOMMENT: NUL-terminated
    {
        if (!(flg & f))
            continue;
        while (i < n && p[i])
            ++i;
        if (i >= n)
            return 0;
        ++i;
    }
    if (flg & 2)  // FHCRC
        i += 2;
    return i > n ? 0 : static_cast<long>(i);
}

std::vector<Range> planRanges(const std::vector<uint32_t> &counts, uint32_t maxStars)
{
    std::vector<Range> out;
    Range r{0, 0, 0};
    for (uint32_t t = 0; t < counts.size(); ++t)
    {
        if (r.end > r.first && r.stars + counts[t] > maxStars)
        {
            out.push_back(r);
            r = Range{t, t, 0};
        }
        r.end = t + 1;
        r.stars += counts[t];
    }
    if (r.end > r.first)
        out.push_back(r);
    return out;
}

std::vector<uint8_t> buildInMemory(std::vector<Rec> recs, std::vector<uint8_t> *ids)
{
    std::sort(recs.begin(), recs.end(), recLess);
    const Layout &L = layout();
    std::vector<uint8_t> f(kCatHeaderBytes + 8 * L.bands.size() + 4 * (L.tiles + 1) + kCatStarBytes * recs.size());
    header(static_cast<uint32_t>(recs.size()), f.data());
    size_t at = kCatHeaderBytes;
    for (const CatBand &b : L.bands)
    {
        put32(&f[at], b.first);
        put32(&f[at + 4], b.cells);
        at += 8;
    }
    size_t k = 0;
    for (uint32_t t = 0; t <= L.tiles; ++t)
    {
        while (k < recs.size() && recs[k].tile < t)
            ++k;
        put32(&f[at], static_cast<uint32_t>(k));
        at += 4;
    }
    for (const Rec &r : recs)
    {
        packStar(r, &f[at]);
        at += kCatStarBytes;
    }
    if (ids)
    {
        ids->assign(kIdsHeadBytes + 4 * recs.size(), 0);
        idsHeader(static_cast<uint32_t>(recs.size()), ids->data());
        for (size_t i = 0; i < recs.size(); ++i)
            put32(ids->data() + kIdsHeadBytes + 4 * i, recs[i].tyc);
    }
    return f;
}
}  // namespace bridge::tycho
