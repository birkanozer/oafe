#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"

// Planes, the pure half (net/Planes runs it): the readsb v2 JSON of the free ADS-B APIs (adsb.lol, airplanes.live)
// read one aircraft at a time, the look angle from the site, dead reckoning, horizontal to equatorial of date, and the
// GET /api/planes bodies.
namespace bridge
{
// One aircraft with a usable position in the sky (parsePlane drops the rest).
struct Plane
{
    char hex[8];     // ICAO address as sent ("~" first for a non-ICAO one); only [0-9a-z~] kept
    char flight[9];  // callsign without the padding, "" when absent; only [0-9A-Za-z-] kept
    double lat, lon;  // degrees, lon east-positive
    double alt;       // metres: alt_geom (WGS84 ellipsoid) when sent, else alt_baro (pressure altitude)
    float gs;         // ground speed, m/s
    float track;      // true track over the ground, degrees
    float vr;         // vertical rate, m/s (geom_rate, else baro_rate; 0 when neither)
    float seen;       // age of the position at the reply (seen_pos, else seen; 0 when neither), seconds
    bool vel;         // gs and track were sent (dead reckoning needs both)
};

// One aircraft object: {"hex":"...","lat":..,...}. Unknown keys and nested values (arrays, lastPosition {...}) are
// skipped. False: malformed, no hex, no lat/lon, alt_baro "ground", or no altitude at all.
bool parsePlane(const char *obj, size_t n, Plane &out);

// Cuts the reply stream into the aircraft objects (the objects inside the top-level object's arrays: "ac":[{..},..]),
// whatever the chunk boundaries, so no reply-sized buffer is needed. An object longer than kObjMax is skipped.
class AdsbSplitter
{
  public:
    static constexpr size_t kObjMax = 2048;  // readsb objects are 0.5-1 KB
    using Fn = void (*)(const char *obj, size_t n, void *ctx);
    void reset() { *this = AdsbSplitter(); }
    void feed(const char *p, size_t n, Fn fn, void *ctx);
    bool complete() const { return opened_ && depth_ == 0 && !bad_; }  // the top-level object closed, nothing malformed

  private:
    char buf_[kObjMax];
    size_t len_  = 0;
    int depth_   = 0;  // {[ nesting
    bool str_    = false;
    bool esc_    = false;
    bool arr2_   = false;  // the open depth-2 container is an array
    bool keep_   = false;  // inside an aircraft object
    bool over_   = false;  // that object outgrew buf_
    bool opened_ = false;
    bool bad_    = false;
};

// ---- Geometry (WGS84; angles in degrees) ----
struct Site
{
    double lat, lon;  // degrees, lon east-positive
    double h;         // metres above the WGS84 ellipsoid (the phone's GPS altitude)
};
struct Look
{
    double el;    // elevation above the horizon (no refraction)
    double az;    // azimuth from north through east, 0..360
    double dist;  // slant range, metres
};
Look lookAngle(const Site &s, double lat, double lon, double h);
// Where the plane is dt seconds after its fix (straight line along its track at its ground and vertical speed).
void deadReckon(const Plane &p, double dt, double &lat, double &lon, double &h);
double jdFromUnixMs(int64_t ms);  // Julian date (UT)
double gmstDeg(double jd);        // Greenwich mean sidereal time (Meeus 12.4), 0..360
// Horizontal -> RA/Dec of date (RA 0..360). lst = gmst + site longitude.
void altAzToRaDec(double el, double az, double lat, double lst, double &ra, double &dec);

// ---- GET /api/planes ----
struct PlanesQuery
{
    double lat, lon;  // the site
    int h;            // site height, metres (0 when absent)
    int km;           // radius, cfg::kPlanesMinKm..kPlanesMaxKm
};
// "lat=41.01&lon=28.97&r=50[&h=120]" (any order; lat -90..90, lon -180..180, h -500..9000). False: missing or bad.
bool parsePlanesQuery(const char *q, PlanesQuery &out);
bool sameQuery(const PlanesQuery &a, const PlanesQuery &b);  // within 0.001 deg, 10 m, same radius
// "https://<host>/v2/point/<lat>/<lon>/<nm>" (the radius rounded up to whole nautical miles). 0: does not fit.
size_t planesUrl(const char *host, const PlanesQuery &q, char *out, size_t cap);

// ADS-B requests per UTC day (adsb.lol: 500 per IP without a key, the day resets at 00:00 UTC). `day`: UTC days since
// 1970 when the clock is known, else -1: counted per boot until it is known (then that count belongs to that day).
class DailyQuota
{
  public:
    bool take(int32_t day, uint32_t limit);                  // counts one request; false: none left today (not counted)
    uint32_t remaining(int32_t day, uint32_t limit) const;  // what take() would still allow today

  private:
    uint32_t usedOn(int32_t day) const { return day >= 0 && day_ >= 0 && day != day_ ? 0 : used_; }
    int32_t day_   = -1;
    uint32_t used_ = 0;
};
// An adsb.lol API key as the page may store it: 1..64 of [A-Za-z0-9._-] ("" clears it, checked by the caller).
bool validApiKey(const char *k);

// The cfg::kPlanesMax highest planes of one reply.
class PlaneList
{
  public:
    struct Item
    {
        Plane p;
        Look l;
    };
    void clear() { count_ = 0; }
    void add(const Plane &p, const Look &l);  // full: replaces the lowest when p is higher
    int count() const { return count_; }
    // [{"hex":"3c4a8c","flight":"DLH781","el":12.3,"az":71.2,"dist":8.4,"alt":579,"gs":275,"track":250,"seen":0.4},...]
    // highest first: dist km, alt m, gs km/h. 0: does not fit.
    size_t json(char *out, size_t cap);

  private:
    Item items_[cfg::kPlanesMax];
    int count_ = 0;
};
constexpr size_t kPlanesJsonCap = 2 + cfg::kPlanesMax * 150;  // one object is at most ~130 bytes
}  // namespace bridge
