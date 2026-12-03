#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

// Set home from a plate solve (:XHC / :XHS, docs/lx200-extensions.md). Home is set at the OAE marks by eye; a solve
// near home then says where the mount really points. A Sync only shifts the sky reference (_zeroPosRA/_zeroPosDEC) and
// leaves the step counters on the home set by eye, so the RA limits and the meridian flip still count from there. This
// moves the counters instead: with the sky reference at its home value (DEC 0, RA the LST + 6 h - tracked hours the
// mechanical home faces now), the counters become what the mount's own model (Mount::currentRA / currentDEC and the
// Sync's DEC rule, mirrored here) needs to show the solved position. home = current position - solved offset.
//
// Near home only: both axes at most kHomeFixNearDeg from home by the counters (RA including the tracked hours), so a
// steps-per-degree error adds little; the solve at least kHomeFixPoleDeg from the pole (nearer, the frame's centre
// hardly depends on the RA angle, and the polar alignment error would land in the RA home); the correction at most
// kHomeFixMaxDeg on each axis (a home set by eye at the marks is not further off: more is a bad solve or the other
// side of the pole). And only with DEC turned the way the mount's GoTos turn it from home (north: the DEC counter up):
// on the other side upstream's position model (+12 h when DEC is below home) and its GoTo maths (which flip there)
// disagree, so the corrected counters would not be where a GoTo to the same position goes. In the southern
// hemisphere they disagree on both sides (upstream), so it is refused there. And only while the mount tracks: the solve
// was taken a while before :XHS, and the tracked hours cancel the sky's turn meanwhile; idle, nothing would, and the RA
// home would land off by the sidereal time between the exposure and the confirm (0.25 deg a minute).
constexpr float kHomeFixNearDeg = 30.0f;
constexpr float kHomeFixPoleDeg = 15.0f;
constexpr float kHomeFixMaxDeg = 5.0f;

struct HomeFixIn
{
    long raSteps, decSteps;      // RA and DEC stepper positions (slew microsteps, 0 = home)
    float trackedHours;          // Mount::getTrackedHours: the RA axis has turned this much more since home
    float stepsPerRaDeg;         // RA slew microsteps per degree
    float stepsPerSiderealHour;  // as Mount::currentRA uses it
    float stepsPerDecDeg;        // DEC slew microsteps per degree
    float zeroRaHours;           // the RA sky reference at home: LST + 6 h (OAE) - trackedHours
    float solvedRaHours;         // the solve (JNow)
    float solvedDecDeg;
    bool north;
    bool tracking;               // Mount::isSlewingTRK
};

// Wire values (the first field of the :XHC / :XHS reply).
enum class HomeFixResult : uint8_t
{
    Refused = 0,  // not idle, no clock, a fault (decided by the caller)
    Done = 1,     // :XHC: it would be taken; :XHS: taken
    Far = 2,      // an axis more than kHomeFixNearDeg from home
    Pole = 3,     // the solve within kHomeFixPoleDeg of the pole
    Big = 4,      // the correction more than kHomeFixMaxDeg on an axis
    Side = 5,     // DEC on the side GoTos do not use (turned the other way from home), or the southern hemisphere
    Idle = 6      // the mount does not track (start tracking, then solve)
};

struct HomeFixOut
{
    HomeFixResult result = HomeFixResult::Refused;
    long raSteps = 0, decSteps = 0;  // the new counters (valid for every result but Refused)
    float zeroRaHours = 0;           // the RA sky reference to store with them (DEC's is 0)
    float raShiftDeg = 0, decShiftDeg = 0;  // how far the counters move, axis degrees (new - old)
};

HomeFixOut homeFix(const HomeFixIn &in);

// The reply body without the '#': "<result>,<raShift>,<decShift>", the shifts in whole arc-minutes ("0,0,0" when
// refused).
size_t formatHomeFix(char *out, size_t n, const HomeFixOut &o);

}  // namespace core
