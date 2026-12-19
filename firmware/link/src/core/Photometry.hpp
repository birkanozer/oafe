#pragma once

#include <cstdint>

// The sky meter (m18, plans/archive/m18-sky-meter/design.md "Photometry"): forced aperture photometry at the solved catalog
// positions of one light frame, the camera's zero point against Tycho VT, and the sky beside those stars as a surface
// brightness (SQM, mag/arcsec^2). Pure; no allocation, about 3.2 KB of stack.
namespace bridge
{
constexpr int kPhotMaxStars    = 64;     // stars kept for the fit (the best by SNR when more pass); input is not capped
constexpr int kPhotMinStars    = 8;      // fewer usable stars: "fewstars"
constexpr int kPhotColourStars = 15;     // the colour term is fitted only with this many stars ...
constexpr float kPhotColourSpan = 0.5f;  // ... spanning this much BT-VT
constexpr float kPhotMaxVt     = 12;     // the catalog's faint end
constexpr int kPhotSatAdu      = 250;    // a stored pixel at or over this raw level counts as saturated (caller's rule)
constexpr float kPhotDarkAllowAdu = 0.1f;  // the master dark's level uncertainty, per stored pixel (the floor rule)

constexpr uint8_t kSkyMoon     = 1;  // the Moon above the horizon
constexpr uint8_t kSkyTwilight = 2;  // the Sun above -18 deg
constexpr uint8_t kSkyFloor    = 4;  // the sky under 3x its uncertainty: sqm is a lower bound ("at least this dark")
constexpr uint8_t kSkyNoDark   = 8;  // no master dark subtracted: no sqm

struct PhotStar
{
    float x, y;  // luminance-frame pixels (cell centres at integers), from the solve's projection
    float vt;    // catalog VT, mag
    float bv;    // catalog BT-VT, NaN when unknown
};

struct PhotIn
{
    // w x h luminance cells, rows packed: the SUM of each 2x2 CFA cell's four stored pixels, in ADU, as calibrated
    // (bias and dark subtracted when darkSubtracted, else the 4 x bias pedestal still in), negatives kept. NaN marks
    // a cell with an invalid pixel or a pixel whose raw level reached kPhotSatAdu: the caller marks it.
    const float *lum;
    int w, h;
    float expS;         // the zero point is at the frame's gain and bin
    float arcsecPerPx;  // per luminance cell
    bool darkSubtracted;
    // Every catalog star the solution projects into the frame, the saturated ones included, not only the matched pairs:
    // a star with another one nearby that is less than 2.5 mag fainter is dropped as blended, and the check sees only
    // this list (a capped list must keep the bright stars).
    const PhotStar *stars;
    int nStars;  // any number; stars outside the frame or fainter than kPhotMaxVt are skipped
    double jd;   // UT; <= 0: no clock (no Moon or twilight flag)
    double latDeg, lonDeg;  // lon east-positive
    bool hasSite;           // false: no Moon or twilight flag (no extinction fit: the caller writes the altitude)
};

struct PhotResult
{
    bool ok;           // the zero point was fitted (zp, colourTerm, nStars valid); false: reason "nocat"/"fewstars"
    float sqm;         // mag/arcsec^2; NaN without a zero point or without a master dark (reason "nodark")
    float zp;          // mag for 1 ADU/s (lum units) at the frame's gain and bin; NaN when !ok
    float colourTerm;  // c in VT = zp - 2.5 log10(flux / t) + c (BT - VT); 0 unless fitted
    float rms;         // the spread of the per-star SQM values (mag); NaN without sqm
    int nStars;        // stars in the zero-point fit
    uint8_t flags;
    char reason[12];  // "" when sqm is measured, else "nocat", "fewstars" or "nodark" (the SKYERR value)
};

PhotResult photMeasure(const PhotIn &in);
}  // namespace bridge
