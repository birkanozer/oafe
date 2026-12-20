// The pointing model's formula, one implementation for both parts: the Link fits the terms from solved points
// (basis), the Drive applies them to every GoTo (rawFromSky) and to its readings (skyFromRaw).
// Pure C++, <cmath> only, no STL, no Arduino (the Drive builds with ETL_NO_STL).
//
// Conventions (equatorial, TPoint form):
// - Angles in degrees: hour angle H = LST - RA, declination d, RA and LST 0..360 (hours x 15).
// - side: +1 on the home side (the Drive's DEC counter >= 0, both hemispheres), -1 flipped. Any value < 0 is -1.
//   Never pass the wire's 0/1 side (:XPR#, 1 = flipped): convert with flipped ? -1 : +1 (0 would read as home).
// - Terms in arcseconds, |term| <= kMaxTermArcsec (the Drive validates, the Link refuses a fit past it).
// - The model is a function of the RAW (mount, no model) position: sky = raw + delta(raw), with
//     dH = IH + s*CH*sec d + s*NP*tan d - MA*cos H*tan d + ME*sin H*tan d
//     dD = s*ID + MA*sin H + ME*cos H
//   H_sky = H_raw + dH, so RA_sky = RA_raw - dH; d_sky = d_raw + dD.
// - sec d and tan d use d clamped to +-kPoleClampDeg. The shift on the sky, |(dH*cos d, dD)|, is capped at
//   kMaxShiftDeg (scaled down as a whole, cos of the clamped d). A non-finite shift is zero.
// - Fit rows (basis): row 0 = dH*cos d, row 1 = dD, both in arcseconds per arcsecond of the term (dimensionless),
//   uncapped. A point's measured rows: row 0 = -wrap180(RA_solved - RA_raw)*cos d_raw*3600, row 1 =
//   (d_solved - d_raw)*3600, with H = LST - RA_raw and d = d_raw.
// - Outputs: RA wrapped to [0, 360), declination clamped to +-90 (near the pole the model is not accurate anyway).
// R is float (the Drive: no double trigonometry linked) or double (the Link's fit); both are instantiated in the .cpp.
#pragma once

namespace oafe_pointing
{
enum Term
{
    IH,  // RA (hour angle) index offset
    ID,  // DEC index offset
    CH,  // cone: the optical axis not perpendicular to the DEC axis
    NP,  // the DEC axis not perpendicular to the RA axis
    MA,  // polar axis off the pole in azimuth
    ME,  // polar axis off the pole in altitude
    kTerms
};  // also the :XPT index order

constexpr float kMaxTermArcsec = 7200, kMaxShiftDeg = 2, kPoleClampDeg = 85;

struct Terms
{
    float v[kTerms];  // arcsec; all zero = the identity
};

template <typename R> struct Shift
{
    R dHdeg, dDdeg;  // hour angle and declination shift, degrees (sky - raw)
};

// The shift at a raw position; clamps d for sec/tan and caps the result.
template <typename R> Shift<R> delta(const Terms &t, R haDeg, R decDeg, int side);
// Reading: the sky position of a raw (mount) position.
template <typename R> void skyFromRaw(const Terms &t, R lstDeg, R raRaw, R decRaw, int side, R &ra, R &dec);
// GoTo: the raw position that points at a sky target (fixed-point raw = target - delta(raw), to convergence, at
// most 20 rounds; 2 rounds leave minutes of arc near the pole with real-size terms).
template <typename R> void rawFromSky(const Terms &t, R lstDeg, R ra, R dec, int side, R &raRaw, R &decRaw);
// The fit's design matrix entry: row 0 (dH*cos d) or row 1 (dD) per arcsecond of `term`, at a raw position.
template <typename R> R basis(int term, int row, R haDeg, R decDeg, int side);
}  // namespace oafe_pointing
