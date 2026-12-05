#include "core/AngleMove.hpp"

#include <cmath>
#include <cstdio>

namespace core {

uint8_t angleCount(uint8_t axis)
{
    if (axis >= kAngleAxes)
        return 0;
    uint8_t n = 0;
    while (n < kAngleSizes && kAngleTable[axis][n] != 0)
        ++n;
    return n;
}

float rateFactor(uint8_t rate)
{
    static const float kFactor[] = {0.05f, 0.2f, 0.5f, 1.0f};
    return rate < 4 ? kFactor[rate] : 0.0f;
}

long angleToSteps(long arcSec, float stepsPerDeg)
{
    if (arcSec == 0)
        return 0;
    const long s = std::lround(static_cast<double>(arcSec) * stepsPerDeg / 3600.0);
    return s != 0 ? s : (arcSec > 0 ? 1 : -1);
}

long focusToSteps(long um, int32_t perMmX10)
{
    if (um == 0)
        return 0;
    const long s = static_cast<long>(std::llround(static_cast<double>(um) * perMmX10 / 10000.0));
    return s != 0 ? s : (um > 0 ? 1 : -1);
}

bool useFine(long arcSec, long ratio, bool slewRunning)
{
    return ratio > 1 && !slewRunning && arcSec != 0 && arcSec >= -kFineMaxArcSec && arcSec <= kFineMaxArcSec;
}

long foldFine(long fine, long &rem, long ratio)
{
    const long total = fine + rem;
    const long whole = total / ratio;
    rem              = total - whole * ratio;
    return whole;
}

bool holdRunSteps(long base, int dir, int limitDeg, float stepsPerDeg, long &steps)
{
    if (dir != 1 && dir != -1)
        return false;
    const long end = std::lround(limitDeg * stepsPerDeg);
    const long s   = dir * end - base;
    if (s == 0 || (s > 0) != (dir > 0))
        return false;
    steps = s;
    return true;
}

size_t formatAngleList(char *out, size_t n, uint8_t axis, bool fitted)
{
    const uint8_t count = angleCount(axis);
    if (count == 0 || n == 0)
        return 0;
    int len = std::snprintf(out, n, "%d,%u|", fitted ? 1 : 0, static_cast<unsigned>(kAngleDefaultSize));
    for (uint8_t i = 0; i < count && len > 0 && static_cast<size_t>(len) < n; ++i)
    {
        const int w =
            std::snprintf(out + len, n - static_cast<size_t>(len), "%s%ld", i ? "," : "", static_cast<long>(kAngleTable[axis][i]));
        len         = w < 0 ? -1 : len + w;
    }
    if (len <= 0 || static_cast<size_t>(len) >= n)
    {
        out[0] = '\0';
        return 0;
    }
    return static_cast<size_t>(len);
}

void angleText(char *out, size_t n, uint8_t axis, int32_t size)
{
    const long v = size;
    if (axis == 3)  // micrometres: one decimal only when it is not a whole millimetre
    {
        if (v % 1000 == 0)
            std::snprintf(out, n, "%ld mm", v / 1000);
        else
            std::snprintf(out, n, "%ld.%ld mm", v / 1000, (v % 1000) / 100);
    }
    else if (v < 60)
        std::snprintf(out, n, "%ld\"", v);
    else if (v < 3600)
        std::snprintf(out, n, "%ld'", v / 60);
    else
        std::snprintf(out, n, "%ld\xC2\xB0", v / 3600);
}

}  // namespace core
