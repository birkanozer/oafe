#include "core/Planes.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace bridge
{
namespace
{
constexpr double kPi  = 3.14159265358979323846;
constexpr double kRad = kPi / 180;
constexpr double kFt  = 0.3048;
constexpr double kKt  = 1852.0 / 3600;  // knots -> m/s
constexpr double kFpm = kFt / 60;       // ft/min -> m/s
// WGS84
constexpr double kA  = 6378137.0;
constexpr double kF  = 1 / 298.257223563;
constexpr double kE2 = kF * (2 - kF);
constexpr double kEarthR = 6371000.0;  // mean radius, for the short dead-reckoning steps

double norm360(double d)
{
    d = std::fmod(d, 360.0);
    return d < 0 ? d + 360 : d;
}

bool ws(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

const char *skipWs(const char *p, const char *e)
{
    while (p < e && ws(*p))
        ++p;
    return p;
}

// End of the JSON value at p (string, number, literal, or a nested object/array); nullptr when it does not end.
const char *skipValue(const char *p, const char *e)
{
    if (p >= e)
        return nullptr;
    if (*p == '"')
    {
        for (++p; p < e; ++p)
        {
            if (*p == '\\')
                ++p;
            else if (*p == '"')
                return p + 1;
        }
        return nullptr;
    }
    if (*p == '{' || *p == '[')
    {
        int depth = 0;
        bool str  = false;
        for (; p < e; ++p)
        {
            const char c = *p;
            if (str)
            {
                if (c == '\\')
                    ++p;
                else if (c == '"')
                    str = false;
            }
            else if (c == '"')
                str = true;
            else if (c == '{' || c == '[')
                ++depth;
            else if ((c == '}' || c == ']') && --depth == 0)
                return p + 1;
        }
        return nullptr;
    }
    const char *s = p;
    while (p < e && *p != ',' && *p != '}' && *p != ']' && !ws(*p))
        ++p;
    return p > s ? p : nullptr;
}

// A JSON number in [p, e): false for anything else (a string, null, true...).
bool number(const char *p, const char *e, double &out)
{
    char b[32];
    const size_t n = static_cast<size_t>(e - p);
    if (n == 0 || n >= sizeof(b) || !(*p == '-' || (*p >= '0' && *p <= '9')))
        return false;
    std::memcpy(b, p, n);
    b[n]      = '\0';
    char *end = nullptr;
    out       = std::strtod(b, &end);
    return end == b + n && std::isfinite(out);
}

// A JSON string's raw body [p+1, e-1) filtered to `keep` characters (escapes dropped), at most cap-1 of them.
void filtered(const char *p, const char *e, char *out, size_t cap, bool (*keep)(char))
{
    size_t k = 0;
    for (const char *q = p + 1; q < e - 1 && k + 1 < cap; ++q)
    {
        if (*q == '\\')
        {
            ++q;
            continue;
        }
        if (keep(*q))
            out[k++] = *q;
    }
    out[k] = '\0';
}
bool hexChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '~';
}
bool flightChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-';
}

void ecef(double lat, double lon, double h, double &x, double &y, double &z)
{
    const double sl = std::sin(lat * kRad), cl = std::cos(lat * kRad);
    const double n = kA / std::sqrt(1 - kE2 * sl * sl);
    x              = (n + h) * cl * std::cos(lon * kRad);
    y              = (n + h) * cl * std::sin(lon * kRad);
    z              = (n * (1 - kE2) + h) * sl;
}

// The value of `key` in a URL query ("a=1&b=2"), copied to out. False: absent, empty or longer than cap - 1.
bool queryValue(const char *q, const char *key, char *out, size_t cap)
{
    const size_t kl = std::strlen(key);
    for (const char *p = q; p && *p;)
    {
        const char *amp = std::strchr(p, '&');
        const size_t n  = amp ? static_cast<size_t>(amp - p) : std::strlen(p);
        if (n > kl && std::strncmp(p, key, kl) == 0 && p[kl] == '=')
        {
            const size_t vl = n - kl - 1;
            if (vl == 0 || vl >= cap)
                return false;
            std::memcpy(out, p + kl + 1, vl);
            out[vl] = '\0';
            return true;
        }
        p = amp ? amp + 1 : nullptr;
    }
    return false;
}

// A plain decimal (optional '-', digits, optional fraction) within lo..hi.
bool decimal(const char *s, double lo, double hi, double &out)
{
    const char *p = s;
    if (*p == '-')
        ++p;
    if (!(*p >= '0' && *p <= '9'))
        return false;
    char *end = nullptr;
    out       = std::strtod(s, &end);
    if (*end != '\0' || !std::isfinite(out) || out < lo || out > hi)
        return false;
    for (const char *c = s; c < end; ++c)  // no exponent, hex, inf...
        if (!((*c >= '0' && *c <= '9') || *c == '-' || *c == '.'))
            return false;
    return true;
}
}  // namespace

bool parsePlane(const char *obj, size_t n, Plane &out)
{
    out = Plane{};
    const char *p = obj, *e = obj + n;
    bool hasLat = false, hasLon = false, hasGeom = false, hasBaro = false, hasGs = false, hasTrack = false;
    bool hasGeomRate = false, hasSeenPos = false, ground = false;
    double geom = 0, baro = 0, geomRate = 0, baroRate = 0, seenPos = 0, seen = 0, gsKt = 0, track = 0;
    p = skipWs(p, e);
    if (p >= e || *p != '{')
        return false;
    p = skipWs(p + 1, e);
    if (p < e && *p == '}')
        return false;
    for (;;)
    {
        if (p >= e || *p != '"')
            return false;
        const char *ke = skipValue(p, e);
        if (!ke)
            return false;
        char key[16] = {};
        const size_t kl = static_cast<size_t>(ke - p) - 2;
        if (kl < sizeof(key))
            std::memcpy(key, p + 1, kl);  // a longer key is none of ours; an escaped one never matches
        p = skipWs(ke, e);
        if (p >= e || *p != ':')
            return false;
        const char *v  = skipWs(p + 1, e);
        const char *ve = skipValue(v, e);
        if (!ve)
            return false;
        double d = 0;
        const bool num = number(v, ve, d);
        if (std::strcmp(key, "hex") == 0 && *v == '"')
            filtered(v, ve, out.hex, sizeof(out.hex), hexChar);
        else if (std::strcmp(key, "flight") == 0 && *v == '"')
            filtered(v, ve, out.flight, sizeof(out.flight), flightChar);
        else if (num)
        {
            if (std::strcmp(key, "lat") == 0)
                hasLat = true, out.lat = d;
            else if (std::strcmp(key, "lon") == 0)
                hasLon = true, out.lon = d;
            else if (std::strcmp(key, "alt_geom") == 0)
                hasGeom = true, geom = d;
            else if (std::strcmp(key, "alt_baro") == 0)
                hasBaro = true, baro = d;
            else if (std::strcmp(key, "gs") == 0)
                hasGs = true, gsKt = d;
            else if (std::strcmp(key, "track") == 0)
                hasTrack = true, track = d;
            else if (std::strcmp(key, "geom_rate") == 0)
                hasGeomRate = true, geomRate = d;
            else if (std::strcmp(key, "baro_rate") == 0)
                baroRate = d;
            else if (std::strcmp(key, "seen_pos") == 0)
                hasSeenPos = true, seenPos = d;
            else if (std::strcmp(key, "seen") == 0)
                seen = d;
        }
        else if (std::strcmp(key, "alt_baro") == 0 && ve - v == 8 && std::strncmp(v, "\"ground\"", 8) == 0)
            ground = true;
        p = skipWs(ve, e);
        if (p < e && *p == ',')
        {
            p = skipWs(p + 1, e);
            continue;
        }
        if (p < e && *p == '}')
            break;
        return false;
    }
    if (!out.hex[0] || !hasLat || !hasLon || ground || !(hasGeom || hasBaro) || out.lat < -90 || out.lat > 90 ||
        out.lon < -180 || out.lon > 180)
        return false;
    // Every number is finite (number()); out of range = a broken record, dropped whole (it could steer a GoTo).
    const double rate = hasGeomRate ? geomRate : baroRate, age = hasSeenPos ? seenPos : seen;
    out.alt           = (hasGeom ? geom : baro) * kFt;
    if (out.alt < -1000 || out.alt > 30000 || (hasGs && (gsKt < 0 || gsKt > 1000)) ||
        (hasTrack && (track < 0 || track > 360)) || std::fabs(rate) >= 20000 || age < 0 || age > 999)
        return false;
    out.gs    = static_cast<float>(gsKt * kKt);
    out.track = static_cast<float>(track);
    out.vr    = static_cast<float>(rate * kFpm);
    out.seen  = static_cast<float>(age);
    out.vel   = hasGs && hasTrack;
    return true;
}

void AdsbSplitter::feed(const char *p, size_t n, Fn fn, void *ctx)
{
    for (size_t i = 0; i < n; ++i)
    {
        const char c = p[i];
        if (keep_)
        {
            if (len_ < kObjMax)
                buf_[len_++] = c;
            else
                over_ = true;
        }
        if (str_)
        {
            if (esc_)
                esc_ = false;
            else if (c == '\\')
                esc_ = true;
            else if (c == '"')
                str_ = false;
            continue;
        }
        if (c == '"')
            str_ = true;
        else if (c == '{' || c == '[')
        {
            ++depth_;
            if (depth_ == 1)
            {
                if (c != '{' || opened_)
                    bad_ = true;
                opened_ = true;
            }
            else if (depth_ == 2)
                arr2_ = c == '[';
            else if (depth_ == 3 && arr2_ && c == '{')
            {
                keep_    = true;
                over_    = false;
                buf_[0]  = c;
                len_     = 1;
            }
        }
        else if (c == '}' || c == ']')
        {
            if (depth_ == 0)
            {
                bad_ = true;
                continue;
            }
            if (--depth_ == 2 && keep_)
            {
                keep_ = false;
                if (!over_)
                    fn(buf_, len_, ctx);
            }
        }
    }
}

Look lookAngle(const Site &s, double lat, double lon, double h)
{
    double sx, sy, sz, px, py, pz;
    ecef(s.lat, s.lon, s.h, sx, sy, sz);
    ecef(lat, lon, h, px, py, pz);
    const double dx = px - sx, dy = py - sy, dz = pz - sz;
    const double sl = std::sin(s.lat * kRad), cl = std::cos(s.lat * kRad);
    const double so = std::sin(s.lon * kRad), co = std::cos(s.lon * kRad);
    const double east  = -so * dx + co * dy;
    const double north = -sl * co * dx - sl * so * dy + cl * dz;
    const double up    = cl * co * dx + cl * so * dy + sl * dz;
    Look l;
    l.el   = std::atan2(up, std::hypot(east, north)) / kRad;
    l.az   = norm360(std::atan2(east, north) / kRad);
    l.dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    return l;
}

void deadReckon(const Plane &p, double dt, double &lat, double &lon, double &h)
{
    const double d = p.vel ? p.gs * dt : 0;
    lat            = p.lat + d * std::cos(p.track * kRad) / kEarthR / kRad;
    lon            = p.lon + d * std::sin(p.track * kRad) / (kEarthR * std::cos(p.lat * kRad)) / kRad;
    if (lon > 180)
        lon -= 360;
    else if (lon < -180)
        lon += 360;
    h = p.alt + p.vr * dt;
}

double jdFromUnixMs(int64_t ms)
{
    return static_cast<double>(ms) / 86400000.0 + 2440587.5;
}

double gmstDeg(double jd)
{
    const double d = jd - 2451545.0, t = d / 36525;
    return norm360(280.46061837 + 360.98564736629 * d + 0.000387933 * t * t - t * t * t / 38710000);
}

void altAzToRaDec(double el, double az, double lat, double lst, double &ra, double &dec)
{
    const double se = std::sin(el * kRad), ce = std::cos(el * kRad);
    const double sl = std::sin(lat * kRad), cl = std::cos(lat * kRad);
    const double sa = std::sin(az * kRad), ca = std::cos(az * kRad);
    dec            = std::asin(std::max(-1.0, std::min(1.0, sl * se + cl * ce * ca))) / kRad;
    const double ha = std::atan2(-sa * ce, cl * se - sl * ce * ca) / kRad;
    ra             = norm360(lst - ha);
}

bool parsePlanesQuery(const char *q, PlanesQuery &out)
{
    char v[24];
    double lat, lon, r, h = 0;
    if (!q || !queryValue(q, "lat", v, sizeof(v)) || !decimal(v, -90, 90, lat) || !queryValue(q, "lon", v, sizeof(v)) ||
        !decimal(v, -180, 180, lon) || !queryValue(q, "r", v, sizeof(v)) ||
        !decimal(v, cfg::kPlanesMinKm, cfg::kPlanesMaxKm, r))
        return false;
    if (queryValue(q, "h", v, sizeof(v)) && !decimal(v, -500, 9000, h))
        return false;
    out.lat = lat;
    out.lon = lon;
    out.km  = static_cast<int>(r);
    out.h   = static_cast<int>(std::lround(h));
    return true;
}

bool sameQuery(const PlanesQuery &a, const PlanesQuery &b)
{
    return std::fabs(a.lat - b.lat) < 0.001 && std::fabs(a.lon - b.lon) < 0.001 && std::abs(a.h - b.h) <= 10 &&
           a.km == b.km;
}

bool DailyQuota::take(int32_t day, uint32_t limit)
{
    used_ = usedOn(day);
    if (day >= 0)
        day_ = day;
    if (used_ >= limit)
        return false;
    ++used_;
    return true;
}

uint32_t DailyQuota::remaining(int32_t day, uint32_t limit) const
{
    const uint32_t u = usedOn(day);
    return u < limit ? limit - u : 0;
}

bool validApiKey(const char *k)
{
    const size_t n = std::strlen(k);
    if (n < 1 || n > 64)
        return false;
    for (const char *c = k; *c; ++c)
        if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || *c == '.' ||
              *c == '_' || *c == '-'))
            return false;
    return true;
}

size_t planesUrl(const char *host, const PlanesQuery &q, char *out, size_t cap)
{
    const int nm = static_cast<int>(std::ceil(q.km / 1.852));
    const int n  = std::snprintf(out, cap, "https://%s/v2/point/%.4f/%.4f/%d", host, q.lat, q.lon, nm);
    return n > 0 && static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : 0;
}

void PlaneList::add(const Plane &p, const Look &l)
{
    if (count_ < cfg::kPlanesMax)
    {
        items_[count_++] = {p, l};
        return;
    }
    int low = 0;
    for (int i = 1; i < count_; ++i)
        if (items_[i].l.el < items_[low].l.el)
            low = i;
    if (l.el > items_[low].l.el)
        items_[low] = {p, l};
}

size_t PlaneList::json(char *out, size_t cap)
{
    std::sort(items_, items_ + count_, [](const Item &a, const Item &b) { return a.l.el > b.l.el; });
    size_t k = 0;
    auto put = [&](int n) { return n > 0 && (k += static_cast<size_t>(n)) < cap; };
    if (!put(std::snprintf(out, cap, "[")))
        return 0;
    for (int i = 0; i < count_; ++i)
    {
        const Item &it = items_[i];
        char gs[12] = "null", track[12] = "null";
        if (it.p.vel)
        {
            std::snprintf(gs, sizeof(gs), "%ld", std::lround(it.p.gs * 3.6));
            std::snprintf(track, sizeof(track), "%ld", std::lround(it.p.track) % 360);
        }
        if (!put(std::snprintf(out + k, cap - k,
                               "%s{\"hex\":\"%s\",\"flight\":\"%s\",\"el\":%.1f,\"az\":%.1f,\"dist\":%.1f,\"alt\":%ld,"
                               "\"gs\":%s,\"track\":%s,\"seen\":%.1f}",
                               i ? "," : "", it.p.hex, it.p.flight, it.l.el, it.l.az, it.l.dist / 1000,
                               std::lround(it.p.alt), gs, track, it.p.seen)))
            return 0;
    }
    if (!put(std::snprintf(out + k, cap - k, "]")))
        return 0;
    return k;
}
}  // namespace bridge
