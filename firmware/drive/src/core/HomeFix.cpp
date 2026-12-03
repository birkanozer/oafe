#include "core/HomeFix.hpp"

#include <cmath>
#include <cstdio>

namespace core {

namespace {

float wrap24(float h)
{
    h = std::fmod(h, 24.0f);
    return h < 0 ? h + 24.0f : h;
}

float wrap12(float h)  // -12..12
{
    h = wrap24(h);
    return h > 12.0f ? h - 24.0f : h;
}

}  // namespace

HomeFixOut homeFix(const HomeFixIn &in)
{
    HomeFixOut o;
    // The model with the sky reference at home (Mount::currentRA, currentDEC with _zeroPosDEC 0).
    const float axisDec = in.decSteps / in.stepsPerDecDeg;  // DEC axis degrees from home (signed)
    const float modelRa = wrap24(in.zeroRaHours - in.raSteps / in.stepsPerSiderealHour + (axisDec < 0 ? 12.0f : 0.0f));
    // As Mount::syncPosition: RA by the short way, DEC by the axis distance from the pole on the mount's side.
    const float raAdjust = wrap12(in.solvedRaHours - modelRa);
    const float solvedAxis = in.north ? 90.0f - in.solvedDecDeg : 90.0f + in.solvedDecDeg;  // Declination::FromSeconds
    float decAdjust = std::fabs(solvedAxis) - std::fabs(axisDec);
    if (axisDec < 0)
        decAdjust = -decAdjust;

    o.raSteps = in.raSteps - std::lround(raAdjust * in.stepsPerSiderealHour);
    o.decSteps = in.decSteps + std::lround(decAdjust * in.stepsPerDecDeg);
    o.zeroRaHours = wrap24(in.zeroRaHours);
    o.raShiftDeg = (o.raSteps - in.raSteps) / in.stepsPerRaDeg;
    o.decShiftDeg = (o.decSteps - in.decSteps) / in.stepsPerDecDeg;

    const float raAxisDeg = (in.raSteps + in.trackedHours * in.stepsPerSiderealHour) / in.stepsPerRaDeg;
    if (!in.tracking)
        o.result = HomeFixResult::Idle;
    else if (std::fabs(raAxisDeg) > kHomeFixNearDeg || std::fabs(axisDec) > kHomeFixNearDeg)
        o.result = HomeFixResult::Far;
    else if (!in.north || axisDec < 0)
        o.result = HomeFixResult::Side;
    else if (90.0f - std::fabs(in.solvedDecDeg) < kHomeFixPoleDeg)
        o.result = HomeFixResult::Pole;
    else if (std::fabs(o.raShiftDeg) > kHomeFixMaxDeg || std::fabs(o.decShiftDeg) > kHomeFixMaxDeg)
        o.result = HomeFixResult::Big;
    else
        o.result = HomeFixResult::Done;
    return o;
}

size_t formatHomeFix(char *out, size_t n, const HomeFixOut &o)
{
    if (n == 0)
        return 0;
    const bool refused = o.result == HomeFixResult::Refused;
    const long ra = refused ? 0 : std::lround(o.raShiftDeg * 60.0f), dec = refused ? 0 : std::lround(o.decShiftDeg * 60.0f);
    const int len = snprintf(out, n, "%u,%ld,%ld", static_cast<unsigned>(o.result), ra, dec);
    return len > 0 && static_cast<size_t>(len) < n ? static_cast<size_t>(len) : 0;
}

}  // namespace core
