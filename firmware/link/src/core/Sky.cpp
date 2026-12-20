#include "core/Sky.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Calib.hpp"

namespace bridge
{
namespace
{
constexpr double kD2R = 3.14159265358979323846 / 180;
const char *const kFlags[]   = {"moon", "twilight", "floor"};
const uint8_t kFlagBits[]    = {kSkyMoon, kSkyTwilight, kSkyFloor};
const char *const kReasons[] = {"nosolve", "nocat", "fewstars", "nodark", "noscale", "busy", "notrack"};

bool knownReason(const char *r)
{
    for (const char *k : kReasons)
        if (std::strcmp(r, k) == 0)
            return true;
    return false;
}

void flagText(uint8_t bits, char *out, size_t cap)
{
    out[0] = '\0';
    for (int i = 0; i < 3; ++i)
        if (bits & kFlagBits[i])
            std::snprintf(out + std::strlen(out), cap - std::strlen(out), "%s%s", out[0] ? "," : "", kFlags[i]);
}

// The values a card may carry, live or copied back from the text (one rule: a re-stack never drops a line the Link wrote).
bool okSqm(double x) { return x >= 5 && x <= 30; }
bool okZp(double x) { return x >= -10 && x <= 40; }
bool okRms(double x) { return x >= 0 && x <= 10; }
bool okN(double x) { return x >= 1 && x <= 999 && x == std::floor(x); }

int bandOf(double alt)
{
    const int b = static_cast<int>(std::floor(alt / 10)) * 10;
    return b < -90 ? -90 : b > 80 ? 80 : b;
}

// "HH MM SS.s" / "sDD MM SS": three numbers, minutes and seconds under 60.
bool sexagesimal(const char *s, bool sign, double &out)
{
    if (!s)
        return false;
    double neg = 1;
    if (sign && (*s == '+' || *s == '-'))
        neg = *s++ == '-' ? -1 : 1;
    int a = 0, b = 0, used = 0;
    double c = 0;
    if (std::sscanf(s, "%d %d %lf%n", &a, &b, &c, &used) != 3 || s[used] != '\0' || a < 0 || b < 0 || b >= 60 ||
        !(c >= 0 && c < 60))
        return false;
    out = neg * (a + b / 60.0 + c / 3600.0);
    return true;
}
}  // namespace

void skyLumRows(const uint8_t *raw, const float *cal, int w, int y, float *lum)
{
    for (int i = 0; i < w / 2; ++i)
    {
        const int x  = 2 * i;
        bool bad     = false;
        float sum    = 0;
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 2; ++c)
            {
                const size_t at = static_cast<size_t>(r) * w + x + c;
                bad |= raw[at] >= kPhotSatAdu || !calibValid(x + c, y + r);
                sum += cal[at];
            }
        lum[i] = bad ? NAN : sum;
    }
}

bool skyPointing(const char *ra, const char *dec, RaDec &out)
{
    double h = 0, d = 0;
    if (!sexagesimal(ra, false, h) || !sexagesimal(dec, true, d) || h >= 24 || std::fabs(d) > 90)
        return false;
    out = {h * 15, d};
    return true;
}

double skyAltDeg(RaDec j2000, double jd, double latDeg, double lonDeg)
{
    const RaDec p   = precessFromJ2000(j2000, jd);
    const double ha = (gmstDeg(jd) + lonDeg - p.ra) * kD2R;
    const double s  = std::sin(latDeg * kD2R) * std::sin(p.dec * kD2R) +
                     std::cos(latDeg * kD2R) * std::cos(p.dec * kD2R) * std::cos(ha);
    return std::asin(std::fmax(-1.0, std::fmin(1.0, s))) / kD2R;
}

const char *skyReasonOf(const char *e, bool &fallback)
{
    fallback = e && (std::strcmp(e, "nomatch") == 0 || std::strcmp(e, "stars") == 0);
    if (e && (std::strcmp(e, "nocatalog") == 0 || std::strcmp(e, "catalog") == 0 || std::strcmp(e, "catstars") == 0))
        return "nocat";
    if (e && (std::strcmp(e, "noscale") == 0 || std::strcmp(e, "busy") == 0))
        return e;  // no optics set (the phone says where), another solve running: their own words
    return "nosolve";
}

SkyCards skyCardsOf(const PhotResult &r, double altDeg, bool wholeAlt)
{
    SkyCards c;
    c.has = true;
    if (r.ok && okZp(r.zp) && okN(r.nStars))
    {
        c.zp     = r.zp;
        c.nStars = r.nStars;
        c.sqm    = okSqm(r.sqm) ? r.sqm : NAN;
        c.rms    = okRms(r.rms) && std::isfinite(c.sqm) ? r.rms : NAN;
    }
    if (std::isfinite(altDeg))
    {
        c.altBand = bandOf(altDeg);
        if (wholeAlt)
            c.alt = static_cast<int>(std::lround(altDeg));
    }
    flagText(r.flags, c.flags, sizeof(c.flags));
    if (r.reason[0] || !std::isfinite(c.sqm))
        std::snprintf(c.err, sizeof(c.err), "%s", knownReason(r.reason) ? r.reason : "nosolve");
    return c;
}

SkyCards skyCardsErr(const char *reason)
{
    SkyCards c;
    c.has = true;
    std::snprintf(c.err, sizeof(c.err), "%s", reason && knownReason(reason) ? reason : "nosolve");
    return c;
}

size_t skyLine(const SkyCards &c, char *out, size_t cap)
{
    if (!c.has || cap == 0)
        return 0;
    size_t n = 0;
    bool ok  = true;
    auto put = [&](const char *fmt, auto... v) {
        const int k = std::snprintf(out + n, cap - n, fmt, v...);
        ok          = ok && k >= 0 && n + static_cast<size_t>(k) < cap;
        if (ok)
            n += static_cast<size_t>(k);
    };
    put("%s", "sky: ");
    if (std::isfinite(c.sqm))
        put("sqm=%.2f ", static_cast<double>(c.sqm));
    if (std::isfinite(c.zp))
        put("zp=%.2f ", static_cast<double>(c.zp));
    if (c.nStars > 0)
        put("n=%d ", c.nStars);
    if (std::isfinite(c.rms))
        put("rms=%.2f ", static_cast<double>(c.rms));
    if (c.alt != kSkyAltNone)
        put("alt=%d ", c.alt);
    if (c.altBand != kSkyAltNone)
        put("altb=%d ", c.altBand);
    put("flags=%s ", c.flags);
    if (c.err[0])
        put("err=%s ", c.err);
    put("meth=%s\n", kSkyMethod);
    return ok ? n : 0;
}

bool skyLineParse(const char *line, bool wholeAlt, SkyCards &out)
{
    char buf[160];
    if (!line || std::strncmp(line, "sky: ", 5) != 0)
        return false;
    const size_t len = std::strcspn(line, "\r\n");
    if (len >= sizeof(buf) || line[len + std::strspn(line + len, "\r\n")] != '\0')
        return false;
    std::memcpy(buf, line, len);
    buf[len] = '\0';
    char *meth = std::strstr(buf, " meth=");
    if (!meth || std::strcmp(meth + 6, kSkyMethod) != 0)
        return false;
    *meth = '\0';
    SkyCards c;
    c.has     = true;
    bool flag = false;
    for (char *t = std::strtok(buf + 5, " "); t; t = std::strtok(nullptr, " "))
    {
        char *v = std::strchr(t, '=');
        if (!v)
            return false;
        *v++ = '\0';
        char *end = nullptr;
        const double x = std::strtod(v, &end);
        const bool num = *v && end && *end == '\0' && std::isfinite(x);
        const bool whole = num && x == std::floor(x);
        if (std::strcmp(t, "sqm") == 0 && num && okSqm(x))
            c.sqm = static_cast<float>(x);
        else if (std::strcmp(t, "zp") == 0 && num && okZp(x))
            c.zp = static_cast<float>(x);
        else if (std::strcmp(t, "rms") == 0 && num && okRms(x))
            c.rms = static_cast<float>(x);
        else if (std::strcmp(t, "n") == 0 && num && okN(x))
            c.nStars = static_cast<int>(x);
        else if (std::strcmp(t, "alt") == 0 && whole && x >= -90 && x <= 90)
            c.alt = static_cast<int>(x);
        else if (std::strcmp(t, "altb") == 0 && whole && x >= -90 && x <= 80 && static_cast<int>(x) % 10 == 0)
            c.altBand = static_cast<int>(x);
        else if (std::strcmp(t, "err") == 0 && knownReason(v))
            std::snprintf(c.err, sizeof(c.err), "%s", v);
        else if (std::strcmp(t, "flags") == 0)
        {
            uint8_t bits = 0;
            for (char *f = v; *f;)
            {
                const size_t k = std::strcspn(f, ",");
                int i          = 0;
                while (i < 3 && !(std::strlen(kFlags[i]) == k && std::strncmp(f, kFlags[i], k) == 0))
                    ++i;
                if (i == 3)
                    return false;
                bits |= kFlagBits[i];
                f += k + (f[k] == ',');
            }
            flagText(bits, c.flags, sizeof(c.flags));
            flag = true;
        }
        else
            return false;
    }
    if (!flag)
        return false;
    if (c.alt != kSkyAltNone && c.altBand == kSkyAltNone)
        c.altBand = bandOf(c.alt);
    if (!wholeAlt)
        c.alt = kSkyAltNone;
    out = c;
    return true;
}
}  // namespace bridge
