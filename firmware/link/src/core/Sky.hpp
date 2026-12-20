#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Fits.hpp"
#include "core/Optics.hpp"
#include "core/Photometry.hpp"
#include "core/Solve.hpp"

// The sky meter at a session's end (m18, plans/archive/m18-sky-meter/design.md "Session end"): the pure half of hw/Session's
// measurement and hw/Solve's sky job. The luminance cells of a stored frame, the pointing hint, the altitude, the
// SKY* cards from core/Photometry's result, and the session text's `sky:` line a re-stack copies back.
namespace bridge
{
// Two stored rows y, y + 1 (raw: as read, 8-bit; cal: calibrated as the stack does, core/Calib calibApply; each w
// values, the second row right after the first) -> w / 2 luminance cells (core/Photometry PhotIn): the sum of each 2x2
// cell, NaN when a pixel is outside the sensor's valid area (core/Calib calibValid) or its raw level reached
// kPhotSatAdu. y even.
void skyLumRows(const uint8_t *raw, const float *cal, int w, int y, float *lum);

// A frame's OBJCTRA "05 35 17.3" / OBJCTDEC "-05 23 28" (core/Session sessionPointing, J2000) -> degrees. False when
// either is not that form.
bool skyPointing(const char *ra, const char *dec, RaDec &out);

// The altitude (deg, no refraction) of a J2000 position at jd (UT) from a site (lat north, lon east positive).
double skyAltDeg(RaDec j2000, double jd, double latDeg, double lonDeg);

// A solver error (hw/Solve) as the SKYERR reason: "nocatalog", "catalog", "catstars" -> "nocat", "noscale" and "busy"
// as they are, anything else "nosolve". fallback: the frame before may do better (a clouded or trailed frame: "nomatch", "stars").
const char *skyReasonOf(const char *solveErr, bool &fallback);

// SKYALT (whole degrees) by the location mode (core/Optics kLoc*): Exact only. With Latitude only a whole altitude, the
// latitude, the time and the pointing give the longitude back, so it gets the band like Off and Fuzzy.
constexpr bool skyWholeAlt(uint8_t loc) { return loc == kLocExact; }

// The cards of one measurement. altDeg NaN: no altitude (no solve, site or clock); else SKYALTB (the 10-degree band's
// lower edge) always and SKYALT (whole degrees) only with wholeAlt (skyWholeAlt).
SkyCards skyCardsOf(const PhotResult &r, double altDeg, bool wholeAlt);
// The cards of a measurement that ended before photometry: SKYERR `reason` (one of the reasons above, or "notrack": Measure
// sky's mount idle at the zenith, core/Zenith zenithIdleArrival), SKYMETH, SKYFLAG ''.
SkyCards skyCardsErr(const char *reason);

// The session text line: "sky: [sqm=20.41 ][zp=18.32 ][n=14 ][rms=0.12 ][alt=43 ][altb=40 ]flags=<moon,twilight,floor>
// [err=<reason> ]meth=oafe-sky 1\n" (present values only; `altb` is the band, `alt` whole degrees). Returns its length,
// 0 when it does not fit or c.has is false.
size_t skyLine(const SkyCards &c, char *out, size_t cap);
// A `sky:` line back (a re-stack copies it; the card is untrusted): known keys range-checked, flags and reason from
// the lists above, meth exactly kSkyMethod, else false. With wholeAlt false only the band is kept (today's location
// setting narrows, never widens). A line with "\n" or "\r\n" at its end is taken.
bool skyLineParse(const char *line, bool wholeAlt, SkyCards &out);
}  // namespace bridge
