#include "core/Tycho.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace iris::tycho
{
namespace
{
constexpr double kPi       = 3.141592653589793;
constexpr double kDegToRad = kPi / 180.0;  // as CPython's math.radians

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

uint32_t get32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}

}  // namespace

void move(double ra, double dec, double pmRa, double pmDec, double years, double &raOut, double &decOut)
{
    const double dec2 = dec + pmDec * years / 3.6e6;
    const double c    = std::cos(dec * kDegToRad);
    const double ra2  = c > 1e-6 ? ra + pmRa * years / 3.6e6 / c : ra;
    raOut             = pyMod(ra2, 360.0);
    decOut            = std::max(-90.0, std::min(90.0, dec2));
}

void tycText(uint32_t id, char out[24])
{
    if (!id)
        out[0] = '\0';
    else
        std::snprintf(out, 24, "%lu-%lu-%lu", static_cast<unsigned long>(id >> 17),
                      static_cast<unsigned long>((id >> 3) & 16383), static_cast<unsigned long>(id & 7));
}

bool idsCheckHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &stars)
{
    if (n < kIdsHeadBytes || std::memcmp(p, "OACTYCID", 8) != 0 || get32(p + 8) != 1 ||
        kIdsHeadBytes + 4ULL * get32(p + 12) != total)
        return false;
    stars = get32(p + 12);
    return true;
}

}  // namespace iris::tycho
