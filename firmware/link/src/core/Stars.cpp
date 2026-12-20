#include "core/Stars.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Catalog.hpp"
#include "core/Optics.hpp"
#include "core/Tycho.hpp"

namespace bridge::stars
{
namespace
{
const ProperName kNames[] = {
#include "core/StarNames.inc"
};

uint32_t le32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

// Max-heap on magnitude (the faintest kept on top).
bool fainter(const Star &a, const Star &b)
{
    return a.mag != b.mag ? a.mag < b.mag : a.index < b.index;
}

bool number(const char *s, double lo, double hi, double &out)
{
    const size_t n = std::strlen(s);
    if (n == 0 || n > 16)
        return false;
    for (size_t i = 0; i < n; ++i)
        if (!((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || (i == 0 && (s[i] == '-' || s[i] == '+'))))
            return false;
    char *end     = nullptr;
    const double v = std::strtod(s, &end);
    if (end != s + n || !std::isfinite(v) || v < lo || v > hi)
        return false;
    out = v;
    return true;
}
}  // namespace

const ProperName *properNames(size_t &n)
{
    n = sizeof(kNames) / sizeof(kNames[0]);
    return kNames;
}

double coneCap(double scaleArcsecPx)
{
    if (!(scaleArcsecPx > 0))
        return kFieldMaxRadius;
    const double diag = scaleArcsecPx * std::hypot(double(kOpticsFrameW), double(kOpticsFrameH)) / 3600.0;
    return std::min(diag, kFieldMaxRadius);
}

const char *search(Cone &c, ReadFn read, void *ctx, uint64_t size, RaDec centre, double r)
{
    c.n         = 0;
    c.fileStars = 0;
    CatFile cf{};
    if (!read(ctx, 0, c.io, kCatHeaderBytes) || !catapi::checkHead(c.io, kCatHeaderBytes, size, cf))
        return "catalog";
    c.fileStars = cf.stars;
    // Each tile brightest first: it ends at a star fainter than kMagMax or than the faintest of a full set.
    struct Keep : CatVisit
    {
        Cone &c;
        RaDec centre;
        double r;
        Keep(Cone &cone, RaDec ce, double rr) : c(cone), centre(ce), r(rr) {}
        int star(const CatTile &, const CatStar &s, uint32_t index) override
        {
            const Star st{s.ra, s.dec, s.mag, index, 0, -1};
            if (s.mag > kMagMax || (c.n == kMaxStars && !fainter(st, c.stars[0])))
                return 0;  // the rest of the tile is fainter still
            if (skySeparation(centre, {s.ra, s.dec}) > r)
                return 1;
            if (c.n == kMaxStars)
            {
                std::pop_heap(c.stars, c.stars + c.n, fainter);
                --c.n;
            }
            c.stars[c.n++] = st;
            std::push_heap(c.stars, c.stars + c.n, fainter);
            return 1;
        }
    } keep(c, centre, r);
    int nt = 0;
    if (const char *e = catWalk(cf, read, ctx, c.bands, kMaxBands, c.tiles, kMaxTiles, nt, c.io, kIoBytes, centre, r, keep))
        return e;
    std::sort(c.stars, c.stars + c.n, fainter);
    return nullptr;
}

const char *searchFit(Cone &c, ReadFn read, void *ctx, uint64_t size, RaDec centre, double &r)
{
    const char *e = search(c, read, ctx, size, centre, r);
    for (int i = 0; i < kShrinkTries && e && std::strcmp(e, "tiles") == 0; ++i)
    {
        r *= 0.7;
        e = search(c, read, ctx, size, centre, r);
    }
    return e;
}

bool readIds(Cone &c, ReadFn read, void *ctx, uint64_t size, uint32_t stars)
{
    uint8_t h[tycho::kIdsHeadBytes];
    uint32_t n = 0;
    if (!read(ctx, 0, h, sizeof(h)) || !tycho::idsCheckHead(h, sizeof(h), size, n) || n != stars)
        return false;
    for (int i = 0; i < c.n; ++i)
        c.order[i] = static_cast<uint16_t>(i);
    std::sort(c.order, c.order + c.n, [&c](uint16_t a, uint16_t b) { return c.stars[a].index < c.stars[b].index; });
    for (int i = 0; i < c.n; ++i)  // in file order: every seek goes forward
    {
        Star &s = c.stars[c.order[i]];
        uint8_t v[4];
        if (s.index >= n || !read(ctx, tycho::kIdsHeadBytes + 4ULL * s.index, v, 4))
        {
            for (int j = 0; j < c.n; ++j)
                c.stars[j].tyc = 0;
            return false;
        }
        s.tyc = le32(v);
    }
    return true;
}

void matchNames(Cone &c, const ProperName *names, size_t n, RaDec centre, double r)
{
    const double tol = kNameTolArcsec / 3600.0;
    for (size_t k = 0; k < n && k < 32767; ++k)
    {
        RaDec p{};
        tycho::move(names[k].ra, names[k].dec, names[k].pmRa, names[k].pmDec, tycho::kEpoch - 2000.0, p.ra, p.dec);
        if (skySeparation(centre, p) > r + tol)
            continue;
        int best        = -1;
        double bestSep = tol;
        for (int i = 0; i < c.n; ++i)
        {
            const Star &s = c.stars[i];
            if (s.name >= 0 || std::fabs(s.mag - names[k].mag) > kNameTolMag)
                continue;
            const double d = skySeparation(p, {s.ra, s.dec});
            if (d <= bestSep)
            {
                best    = i;
                bestSep = d;
            }
        }
        if (best >= 0)
            c.stars[best].name = static_cast<int16_t>(k);
    }
}

bool queryOk(const char *ra, const char *dec, const char *r, RaDec &centre, double &radius)
{
    double a = 0, d = 0, rr = 0;
    if (!number(ra, 0, 360, a) || !number(dec, -90, 90, d) || !number(r, 0, 1e9, rr) || rr <= 0)
        return false;
    centre = {a >= 360 ? 0.0 : a, d};
    radius = std::min(rr, kMaxRadius);
    return true;
}

size_t json(const Cone &c, RaDec centre, double r, bool ids, const ProperName *names, char *out, size_t cap)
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
    put("{\"ok\":true,\"ra\":%.5f,\"dec\":%.5f,\"r\":%.3f,\"ids\":%s,\"count\":%d,\"stars\":[", centre.ra, centre.dec, r,
        ids ? "true" : "false", c.n);
    for (int i = 0; i < c.n; ++i)
    {
        const Star &s = c.stars[i];
        put("%s{\"ra\":%.4f,\"dec\":%.4f,\"mag\":%.2f", i ? "," : "", static_cast<double>(s.ra),
            static_cast<double>(s.dec), static_cast<double>(s.mag));
        if (ids && s.tyc)
        {
            char t[24];
            tycho::tycText(s.tyc, t);
            put(",\"tyc\":\"%s\"", t);
        }
        if (s.name >= 0)
            put(",\"name\":\"%s\"", names[s.name].name);  // the table's plain ASCII (make_star_names.py checks it)
        put("}");
    }
    put("]}");
    return at < cap ? at : 0;
}
}  // namespace bridge::stars
