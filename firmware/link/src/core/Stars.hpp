#pragma once

#include <cstddef>
#include <cstdint>

#include "core/Solve.hpp"

// The star chart's cone query, GET /api/stars?ra=&dec=&r= (net/Files, hw/Catalog queryStars): the brightest stars
// around a point from stars.bin (core/Solve's tile layout: catConeTiles, catDecode), their Tycho IDs from the stars.ids
// sidecar (core/Tycho) and the IAU proper names matched by position (StarNames.inc, tools/make_star_names.py).
// Files are read through a port, so the Link reads the card in one SD job and the tests read memory.
namespace bridge::stars
{
constexpr float kMagMax          = 11.0f;  // the chart's faintest stars
constexpr int kMaxStars          = 300;    // the brightest kept
constexpr double kMaxRadius      = 10.0;   // deg; a larger r is capped (the Wide chart; a normal one also by coneCap)
constexpr double kFieldMaxRadius = 5.0;    // deg; coneCap's ceiling, the normal chart's
// A fixed tolerance: a name's position is moved to stars.bin's epoch (tycho::kEpoch) by its proper motion, which only
// the fast movers carry (make_star_names.py FAST: those over half the tolerance by 2027; measured on the real stars.bin
// before it, 434 of 442 names with a magnitude match, Barnard's Star, 369" off, the one bright one missed).
// shortcut: a PC-built stars.bin with another --epoch is matched as 2027 (its header has no epoch).
constexpr double kNameTolArcsec  = 120.0;  // a name's position at stars.bin's epoch to its star
constexpr float kNameTolMag      = 1.5f;   // and its V magnitude to the star's VT
constexpr int kMaxBands          = 128;
constexpr int kMaxTiles          = 512;    // a 5 deg cone needs under 100, a 10 deg one under 400
constexpr size_t kIoBytes        = 1024;
constexpr size_t kBodyMax        = 32768;  // the worst-case body fits (StarsTest.JsonBody)

struct ProperName
{
    const char *name;
    double ra;   // J2000, degrees
    double dec;
    float mag;   // V
    float pmRa;  // proper motion, mas/yr (RA times cos Dec); 0 but for the fast movers
    float pmDec;
};
const ProperName *properNames(size_t &n);  // the IAU WGSN table (StarNames.inc)

struct Star
{
    float ra;  // degrees, ICRS at stars.bin's epoch
    float dec;
    float mag;
    uint32_t index;  // the record's index in stars.bin (and stars.ids)
    uint32_t tyc;    // core/Tycho packTyc, 0 = unknown
    int16_t name;    // index in the names table, -1 = none
};

// Reads n bytes at `off` of a file; false on a short read.
using ReadFn = CatRead;  // core/Solve catWalk's port

// The search's state and result, ~13 KB (the Link puts it in PSRAM).
struct Cone
{
    Star stars[kMaxStars];
    int n;
    uint32_t fileStars;  // stars.bin's star count (search), for readIds
    CatBand bands[kMaxBands];
    CatTile tiles[kMaxTiles];
    uint16_t order[kMaxStars];
    uint8_t io[kIoBytes];
};

// The stars of a stars.bin of `size` bytes within r deg of c, to kMagMax, the kMaxStars brightest, sorted bright first
// (ties: file order). Each tile is read brightest first until a star is fainter than kMagMax or than the faintest of
// a full set. nullptr, or "catalog" (not a stars.bin of that size, a read that failed, a tile table that does not add
// up) or "tiles" (more than kMaxTiles).
const char *search(Cone &c, ReadFn read, void *ctx, uint64_t size, RaDec centre, double r);
// search, and on "tiles" the radius shrinks (x0.7, at most kShrinkTries times) until the cone fits; `r` is the radius used.
constexpr int kShrinkTries = 4;
const char *searchFit(Cone &c, ReadFn read, void *ctx, uint64_t size, RaDec centre, double &r);
// The kept stars' Tycho IDs from a stars.ids of `size` bytes whose header counts `stars` (stars.bin's count): false
// (IDs left 0) when it does not.
bool readIds(Cone &c, ReadFn read, void *ctx, uint64_t size, uint32_t stars);
// Each name within r of c (plus the tolerance) goes to the nearest kept star without a name that is within
// kNameTolArcsec and kNameTolMag of it.
void matchNames(Cone &c, const ProperName *names, size_t n, RaDec centre, double r);

// The largest r the Link reads for the active optics preset: the RAW frame's full diagonal at `scaleArcsecPx`
// (optics::scale, a finder preset's own focal length included; twice the half-diagonal, room around the field), at most
// kFieldMaxRadius; kFieldMaxRadius with no optics (0). Keeps the cone's one SD job short for an eyepiece or finder field.
double coneCap(double scaleArcsecPx);

// The query's text: ra 0..360 (360 is 0), dec -90..90, r > 0 (capped at kMaxRadius, 10 deg), plain decimals of at most 16
// characters (no exponent, no inf or nan). False: 400 query.
bool queryOk(const char *ra, const char *dec, const char *r, RaDec &centre, double &radius);
// {"ok":true,"ra":..,"dec":..,"r":..,"ids":bool,"count":n,"stars":[{"ra":83.8221,"dec":-5.3911,"mag":4.62,
//  "tyc":"4774-934-1","name":"Betelgeuse"},...]} ("tyc" with ids and a known ID, "name" when matched). 0: no room.
size_t json(const Cone &c, RaDec centre, double r, bool ids, const ProperName *names, char *out, size_t cap);
}  // namespace bridge::stars
