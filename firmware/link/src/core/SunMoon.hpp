#pragma once

// Sun and Moon altitudes for the sky meter's flags (core/Photometry): app/astro.js's low-precision Sun (Astronomical
// Almanac) and its truncated Meeus ch. 47 Moon, topocentric, no refraction. About 0.05 deg; the flags need far less.
namespace bridge
{
// jd is UT; lat north-positive, lon east-positive, degrees.
double sunAltDeg(double jd, double lat, double lon);
double moonAltDeg(double jd, double lat, double lon);
}  // namespace bridge
