#include "SunMoon.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "Solve.hpp"

namespace bridge
{
namespace
{
constexpr double kD2R = 3.14159265358979323846 / 180;
double sind(double d) { return std::sin(d * kD2R); }
double cosd(double d) { return std::cos(d * kD2R); }

struct Eq
{
    double ra, dec;  // degrees, of date
};

Eq eclToEq(double lon, double lat, double eps)
{
    return {std::atan2(sind(lon) * cosd(eps) - std::tan(lat * kD2R) * sind(eps), cosd(lon)) / kD2R,
            std::asin(sind(lat) * cosd(eps) + cosd(lat) * sind(eps) * sind(lon)) / kD2R};
}

double altOf(Eq p, double jd, double lat, double lon)
{
    const double h = gmstDeg(jd) + lon - p.ra;
    return std::asin(sind(p.dec) * sind(lat) + cosd(p.dec) * cosd(lat) * cosd(h)) / kD2R;
}

// app/astro.js moon(): Meeus ch. 47, the largest terms. D, M, M', F, coefficient (1e-6 deg; km * 1e-3 for distance).
struct Term
{
    signed char d, m, mp, f;
    int32_t k;
};
constexpr Term kMl[] = {{0, 0, 1, 0, 6288774},  {2, 0, -1, 0, 1274027}, {2, 0, 0, 0, 658314},   {0, 0, 2, 0, 213618},
                        {0, 1, 0, 0, -185116},  {0, 0, 0, 2, -114332},  {2, 0, -2, 0, 58793},   {2, -1, -1, 0, 57066},
                        {2, 0, 1, 0, 53322},    {2, -1, 0, 0, 45758},   {0, 1, -1, 0, -40923},  {1, 0, 0, 0, -34720},
                        {0, 1, 1, 0, -30383},   {2, 0, 0, -2, 15327},   {0, 0, 1, 2, -12528},   {0, 0, 1, -2, 10980},
                        {4, 0, -1, 0, 10675},   {0, 0, 3, 0, 10034},    {4, 0, -2, 0, 8548},    {2, 1, -1, 0, -7888},
                        {2, 1, 0, 0, -6766},    {1, 0, -1, 0, -5163},   {1, 1, 0, 0, 4987},     {2, -1, 1, 0, 4036},
                        {2, 0, 2, 0, 3994}};
constexpr Term kMb[] = {{0, 0, 0, 1, 5128122}, {0, 0, 1, 1, 280602}, {0, 0, 1, -1, 277693}, {2, 0, 0, -1, 173237},
                        {2, 0, -1, 1, 55413},  {2, 0, -1, -1, 46271}, {2, 0, 0, 1, 32573},   {0, 0, 2, 1, 17198},
                        {2, 0, 1, -1, 9266},   {0, 0, 2, -1, 8822},   {2, -1, 0, -1, 8216},  {2, 0, -2, -1, 4324},
                        {2, 0, 1, 1, 4200}};
constexpr Term kMr[] = {{0, 0, 1, 0, -20905355}, {2, 0, -1, 0, -3699111}, {2, 0, 0, 0, -2955968},
                        {0, 0, 2, 0, -569925},   {0, 1, 0, 0, 48888},      {0, 0, 0, 2, -3149},
                        {2, 0, -2, 0, 246158},   {2, -1, -1, 0, -152138},  {2, 0, 1, 0, -170733},
                        {2, -1, 0, 0, -204586},  {0, 1, -1, 0, -129620},   {1, 0, 0, 0, 108743},
                        {0, 1, 1, 0, 104755}};

template <size_t N>
double series(const Term (&t)[N], double D, double M, double Mp, double F, double E, bool cosine)
{
    double s = 0;
    for (const Term &r : t)
    {
        const double e = r.m == 0 ? 1 : (r.m == 1 || r.m == -1) ? E : E * E;
        const double a = r.d * D + r.m * M + r.mp * Mp + r.f * F;
        s += r.k * e * (cosine ? cosd(a) : sind(a));
    }
    return s;
}
}  // namespace

double sunAltDeg(double jd, double lat, double lon)
{
    const double n = jd - 2451545, g = 357.528 + 0.9856003 * n;
    const double l = 280.46 + 0.9856474 * n + 1.915 * sind(g) + 0.02 * sind(2 * g);
    return altOf(eclToEq(l, 0, 23.439 - 0.0000004 * n), jd, lat, lon);
}

double moonAltDeg(double jd, double lat, double lon)
{
    const double T  = (jd + 69.0 / 86400 - 2451545) / 36525;  // TT - UT 69 s, as astro.js
    const double Lp = 218.3164477 + 481267.88123421 * T - 0.0015786 * T * T;
    const double D  = 297.8501921 + 445267.1114034 * T - 0.0018819 * T * T;
    const double M  = 357.5291092 + 35999.0502909 * T - 0.0001536 * T * T;
    const double Mp = 134.9633964 + 477198.8675055 * T + 0.0087414 * T * T;
    const double F  = 93.272095 + 483202.0175233 * T - 0.0036539 * T * T;
    const double E  = 1 - 0.002516 * T - 0.0000074 * T * T;
    const double A1 = 119.75 + 131.849 * T, A2 = 53.09 + 479264.29 * T, A3 = 313.45 + 481266.484 * T;
    const double l  = series(kMl, D, M, Mp, F, E, false) + 3958 * sind(A1) + 1962 * sind(Lp - F) + 318 * sind(A2);
    const double b  = series(kMb, D, M, Mp, F, E, false) - 2235 * sind(Lp) + 382 * sind(A3) + 175 * sind(A1 - F) +
                     175 * sind(A1 + F) + 127 * sind(Lp - Mp) - 115 * sind(Lp + Mp);
    const Eq geo      = eclToEq(Lp + l / 1e6, b / 1e6, 23.4392911 - 0.0130042 * T);
    const double dist = 385000.56 + series(kMr, D, M, Mp, F, E, true) / 1000;
    // Topocentric (Meeus 40.2/40.3, spherical Earth): the Moon sits up to 1 deg lower than from the Earth's centre.
    const double p = 6378.14 / dist, h = gmstDeg(jd) + lon - geo.ra;
    const double x = cosd(geo.dec) - p * cosd(lat) * cosd(h);
    const double da = std::atan2(-p * cosd(lat) * sind(h), x) / kD2R;
    const Eq topo{geo.ra + da, std::atan2((sind(geo.dec) - p * sind(lat)) * cosd(da), x) / kD2R};
    return altOf(topo, jd, lat, lon);
}
}  // namespace bridge
