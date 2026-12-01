#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "core/Planes.hpp"

using namespace bridge;

namespace
{
constexpr double kRad = 3.14159265358979323846 / 180;

// Shaped after a real api.adsb.lol /v2/point reply (2026-11-30, values changed): a plane on the ground, one taking off
// with alt_baro "ground" but alt_geom, one in flight, a TIS-B track with a '~' address and no alt_geom, one with only a
// lastPosition, nested arrays everywhere.
const char kReply[] =
    "{\"ac\":[\n"
    "{\"hex\":\"a01234\",\"type\":\"adsb_icao\",\"flight\":\"UAL900  \",\"r\":\"N12000\",\"t\":\"B78X\",\"alt_baro\":\"ground\","
    "\"gs\":23.5,\"true_heading\":68.44,\"lat\":50.038948,\"lon\":8.513971,\"seen_pos\":4.480,\"mlat\":[],\"tisb\":[],"
    "\"messages\":160478,\"seen\":1.0,\"rssi\":-25.5,\"dst\":2.222,\"dir\":284.0},\n"
    "{\"hex\":\"3c7a00\",\"type\":\"adsb_icao\",\"flight\":\"CFG200  \",\"alt_baro\":\"ground\",\"alt_geom\":525,\"gs\":99.0,"
    "\"track\":250.31,\"lat\":50.035381,\"lon\":8.566942,\"seen_pos\":0.954,\"mlat\":[],\"tisb\":[],\"seen\":1.0},\n"
    "{\"hex\":\"3c4a00\",\"type\":\"adsb_icao\",\"flight\":\"DLH700  \",\"alt_baro\":1350,\"alt_geom\":1900,\"gs\":148.7,"
    "\"track\":250.35,\"baro_rate\":-832,\"geom_rate\":-896,\"nav_modes\":[\"autopilot\",\"approach\"],\"lat\":50.063208,"
    "\"lon\":8.683356,\"nic\":8,\"seen_pos\":0.387,\"version\":2,\"mlat\":[],\"tisb\":[],\"seen\":0.1},\n"
    "{\"hex\":\"~2a0001\",\"type\":\"tisb_other\",\"alt_baro\":4000,\"gs\":210,\"track\":90,\"lat\":50.1,\"lon\":8.6,"
    "\"seen_pos\":2.5,\"mlat\":[],\"tisb\":[\"lat\",\"lon\"],\"seen\":2.5},\n"
    "{\"hex\":\"4b1800\",\"type\":\"adsb_icao\",\"alt_baro\":36000,\"lastPosition\":{\"lat\":49.9,\"lon\":8.1,\"nic\":8,"
    "\"seen_pos\":400.1},\"mlat\":[],\"tisb\":[],\"seen\":3.2}\n"
    "]\n,\"msg\": \"No error\"\n,\"now\": 1796015670501\n,\"total\": 5\n,\"ctime\": 1796015670501\n,\"ptime\": 0\n}\n";

struct Collect
{
    std::vector<std::string> objs;
    static void fn(const char *p, size_t n, void *ctx) { static_cast<Collect *>(ctx)->objs.emplace_back(p, n); }
};

std::vector<std::string> split(const std::string &s, size_t chunk, bool *complete = nullptr)
{
    static AdsbSplitter sp;  // 2 KB buffer: not on the test's stack
    sp.reset();
    Collect c;
    for (size_t i = 0; i < s.size(); i += chunk)
        sp.feed(s.data() + i, std::min(chunk, s.size() - i), Collect::fn, &c);
    if (complete)
        *complete = sp.complete();
    return c.objs;
}

bool parse(const std::string &obj, Plane &p)
{
    return parsePlane(obj.data(), obj.size(), p);
}

// The page's astro.js altAz, for the round trip.
void altAz(double ra, double dec, double lat, double lst, double &alt, double &az)
{
    const double h = (lst - ra) * kRad, d = dec * kRad, l = lat * kRad;
    const double y = -std::cos(d) * std::sin(h), x = std::sin(d) * std::cos(l) - std::cos(d) * std::cos(h) * std::sin(l);
    alt = std::atan2(std::sin(d) * std::sin(l) + std::cos(d) * std::cos(l) * std::cos(h), std::hypot(x, y)) / kRad;
    az  = std::fmod(std::atan2(y, x) / kRad + 360, 360);
}
}  // namespace

TEST(PlanesTest, SplitsTheReplyWhateverTheChunks)
{
    bool complete = false;
    const std::vector<std::string> whole = split(kReply, sizeof(kReply), &complete);
    ASSERT_EQ(whole.size(), 5u);
    EXPECT_TRUE(complete);
    EXPECT_EQ(whole[0].front(), '{');
    EXPECT_EQ(whole[0].back(), '}');
    for (size_t chunk : {1u, 2u, 7u, 64u})
        EXPECT_EQ(split(kReply, chunk), whole) << chunk;
}

TEST(PlanesTest, SplitterFlagsATruncatedReplyAndSkipsHugeObjects)
{
    bool complete = true;
    const std::string cut(kReply, sizeof(kReply) / 2);
    EXPECT_LT(split(cut, 5, &complete).size(), 5u);
    EXPECT_FALSE(complete);

    const std::string huge = "{\"ac\":[{\"hex\":\"" + std::string(3000, 'a') + "\"},{\"hex\":\"abc\"}]}";
    const std::vector<std::string> objs = split(huge, 100, &complete);
    ASSERT_EQ(objs.size(), 1u);
    EXPECT_EQ(objs[0], "{\"hex\":\"abc\"}");
    EXPECT_TRUE(complete);

    split("]{}", 3, &complete);  // unbalanced
    EXPECT_FALSE(complete);
    split("{\"msg\":\"x\"}", 3, &complete);  // no aircraft is still a complete reply
    EXPECT_TRUE(complete);
}

TEST(PlanesTest, ParsesAircraftInTheSky)
{
    const std::vector<std::string> objs = split(kReply, 4096);
    Plane p{};
    EXPECT_FALSE(parse(objs[0], p));  // on the ground
    EXPECT_FALSE(parse(objs[1], p));  // alt_baro "ground" wins over alt_geom: rolling
    EXPECT_FALSE(parse(objs[4], p));  // only a lastPosition

    ASSERT_TRUE(parse(objs[2], p));
    EXPECT_STREQ(p.hex, "3c4a00");
    EXPECT_STREQ(p.flight, "DLH700");
    EXPECT_DOUBLE_EQ(p.lat, 50.063208);
    EXPECT_DOUBLE_EQ(p.lon, 8.683356);
    EXPECT_NEAR(p.alt, 1900 * 0.3048, 1e-9);  // alt_geom first
    EXPECT_NEAR(p.gs, 148.7 * 1852 / 3600, 1e-3);
    EXPECT_NEAR(p.track, 250.35, 1e-4);
    EXPECT_NEAR(p.vr, -896 * 0.3048 / 60, 1e-4);  // geom_rate first
    EXPECT_NEAR(p.seen, 0.387, 1e-6);
    EXPECT_TRUE(p.vel);

    ASSERT_TRUE(parse(objs[3], p));
    EXPECT_STREQ(p.hex, "~2a0001");
    EXPECT_STREQ(p.flight, "");
    EXPECT_NEAR(p.alt, 4000 * 0.3048, 1e-9);  // alt_baro when no alt_geom
    EXPECT_FLOAT_EQ(p.vr, 0);
}

TEST(PlanesTest, RejectsBadAircraft)
{
    Plane p{};
    EXPECT_FALSE(parse("{\"hex\":\"abc\",\"lat\":1,\"lon\":2}", p));                 // no altitude
    EXPECT_FALSE(parse("{\"hex\":\"abc\",\"lon\":2,\"alt_baro\":100}", p));         // no lat
    EXPECT_FALSE(parse("{\"lat\":1,\"lon\":2,\"alt_baro\":100}", p));               // no hex
    EXPECT_FALSE(parse("{\"hex\":\"abc\",\"lat\":91,\"lon\":2,\"alt_baro\":100}", p));
    EXPECT_FALSE(parse("{\"hex\":\"abc\",\"lat\":1,\"lon\":2,\"alt_baro\":200000}", p));
    EXPECT_FALSE(parse("{\"hex\":\"abc\",\"lat\":1,\"lon\":2,\"alt_baro\":100", p));  // unterminated
    EXPECT_FALSE(parse("{\"hex\":\"abc\" \"lat\":1}", p));                          // no comma
    EXPECT_FALSE(parse("[]", p));
    // out of range or non-finite fields drop the whole record
    for (const char *bad : {"\"gs\":-1", "\"gs\":1001", "\"track\":361", "\"track\":-0.5", "\"geom_rate\":20000",
                            "\"baro_rate\":-25000", "\"seen_pos\":-1", "\"seen\":5000", "\"lon\":180.5"})
    {
        const std::string o = std::string("{\"hex\":\"abc\",\"lat\":1,\"lon\":2,\"alt_baro\":100,") + bad + "}";
        EXPECT_FALSE(parse(o, p)) << bad;
    }
    // JSON has no NaN or Infinity: such tokens (or overflowing numbers) are not numbers, so the field is absent
    EXPECT_FALSE(parse("{\"hex\":\"abc\",\"lat\":NaN,\"lon\":2,\"alt_baro\":100}", p));
    EXPECT_FALSE(parse("{\"hex\":\"abc\",\"lat\":1,\"lon\":2,\"alt_baro\":1e999}", p));
    ASSERT_TRUE(parse("{\"hex\":\"abc\",\"lat\":1,\"lon\":2,\"alt_baro\":100,\"gs\":Infinity,\"track\":10}", p));
    EXPECT_FALSE(p.vel);
    // null values are absent ones, odd characters are dropped from the names
    ASSERT_TRUE(parse("{\"hex\":\"AB\\\"c<d\",\"flight\":\"X\\\"Y<1 \",\"lat\":1,\"lon\":2,\"alt_baro\":100,\"gs\":null,"
                      "\"track\":10}",
                      p));
    EXPECT_STREQ(p.hex, "cd");
    EXPECT_STREQ(p.flight, "XY1");
    EXPECT_FALSE(p.vel);
}

TEST(PlanesTest, LookAngle)
{
    const Site s{40, 30, 100};
    Look l = lookAngle(s, 40, 30, 10100);  // straight up
    EXPECT_NEAR(l.el, 90, 1e-6);
    EXPECT_NEAR(l.dist, 10000, 1e-3);

    // 10 km north at the same height above the site: 45 deg less the Earth's curvature (~0.05 deg over 10 km)
    const double dLat = 10000 / 6371000.0 / kRad;
    l = lookAngle(s, 40 + dLat, 30, 10100);
    EXPECT_NEAR(l.az, 0, 0.01);
    EXPECT_NEAR(l.el, 45 - 0.04, 0.05);
    EXPECT_NEAR(l.dist, 14142, 30);

    l = lookAngle(s, 40, 30.2, 100);  // due east on the ground: just below the horizon
    EXPECT_NEAR(l.az, 90, 0.1);
    EXPECT_LT(l.el, 0);
    EXPECT_GT(l.el, -0.2);
    l = lookAngle(s, 39.9, 29.9, 5000);
    EXPECT_GT(l.az, 180);
    EXPECT_LT(l.az, 270);
}

TEST(PlanesTest, DeadReckoning)
{
    Plane p{};
    p.lat = 40, p.lon = 30, p.alt = 10000, p.gs = 250, p.track = 0, p.vr = 5, p.vel = true;
    double lat, lon, h;
    deadReckon(p, 10, lat, lon, h);
    EXPECT_NEAR(lat, 40 + 2500 / 6371000.0 / kRad, 1e-9);
    EXPECT_NEAR(lon, 30, 1e-12);
    EXPECT_NEAR(h, 10050, 1e-9);
    p.track = 90;
    deadReckon(p, 10, lat, lon, h);
    EXPECT_NEAR(lat, 40, 1e-9);
    EXPECT_NEAR(lon, 30 + 2500 / (6371000.0 * std::cos(40 * kRad)) / kRad, 1e-9);
    p.vel = false;  // no speed: stays put
    deadReckon(p, 10, lat, lon, h);
    EXPECT_DOUBLE_EQ(lat, 40);
    EXPECT_DOUBLE_EQ(lon, 30);
    p.lon = 179.99, p.vel = true;
    deadReckon(p, 100, lat, lon, h);
    EXPECT_LT(lon, -179);  // wrapped
}

TEST(PlanesTest, SiderealTimeAndEquatorial)
{
    EXPECT_DOUBLE_EQ(jdFromUnixMs(0), 2440587.5);
    // Meeus example 12.a: 1987 April 10, 0h UT -> 13h10m46.3668s
    EXPECT_NEAR(gmstDeg(2446895.5), (13 + 10 / 60.0 + 46.3668 / 3600) * 15, 1e-4);

    double ra, dec;
    altAzToRaDec(90, 0, 40, 123, ra, dec);  // zenith: Dec = latitude, RA = LST
    EXPECT_NEAR(dec, 40, 1e-9);
    EXPECT_NEAR(ra, 123, 1e-6);
    altAzToRaDec(0, 0, 40, 0, ra, dec);  // north horizon: 90 - lat above the pole, on the meridian below it
    EXPECT_NEAR(dec, 50, 1e-9);
    EXPECT_NEAR(ra, 180, 1e-6);
    for (double az = 5; az < 360; az += 37)  // round trip through the page's altAz
        for (double el = -5; el < 89; el += 13)
        {
            altAzToRaDec(el, az, 41, 200, ra, dec);
            double a, z;
            altAz(ra, dec, 41, 200, a, z);
            EXPECT_NEAR(a, el, 1e-6);
            EXPECT_NEAR(z, az, 1e-6);
        }
}

TEST(PlanesTest, Query)
{
    PlanesQuery q{};
    ASSERT_TRUE(parsePlanesQuery("lat=41.0123&lon=-28.9&r=50&h=120", q));
    EXPECT_DOUBLE_EQ(q.lat, 41.0123);
    EXPECT_DOUBLE_EQ(q.lon, -28.9);
    EXPECT_EQ(q.km, 50);
    EXPECT_EQ(q.h, 120);
    ASSERT_TRUE(parsePlanesQuery("r=5&lon=0&lat=-90", q));
    EXPECT_EQ(q.h, 0);
    EXPECT_FALSE(parsePlanesQuery("lat=41&lon=29", q));             // no radius
    EXPECT_FALSE(parsePlanesQuery("lat=41&lon=29&r=4", q));         // too small
    EXPECT_FALSE(parsePlanesQuery("lat=41&lon=29&r=101", q));       // too big
    EXPECT_FALSE(parsePlanesQuery("lat=91&lon=29&r=50", q));
    EXPECT_FALSE(parsePlanesQuery("lat=1e1&lon=29&r=50", q));       // no exponents
    EXPECT_FALSE(parsePlanesQuery("lat=41&lon=29x&r=50", q));
    EXPECT_FALSE(parsePlanesQuery("lat=41&lon=29&r=50&h=99999", q));
    EXPECT_FALSE(parsePlanesQuery("lat=&lon=29&r=50", q));
    EXPECT_FALSE(parsePlanesQuery(nullptr, q));

    PlanesQuery a{41, 29, 100, 50}, b = a;
    EXPECT_TRUE(sameQuery(a, b));
    b.lat += 0.0005;
    b.h += 10;
    EXPECT_TRUE(sameQuery(a, b));
    b.km = 25;
    EXPECT_FALSE(sameQuery(a, b));
    b    = a;
    b.lon += 0.002;
    EXPECT_FALSE(sameQuery(a, b));

    char url[96];
    ASSERT_GT(planesUrl("api.adsb.lol", a, url, sizeof(url)), 0u);
    EXPECT_STREQ(url, "https://api.adsb.lol/v2/point/41.0000/29.0000/27");  // 50 km = 26.998 nm, rounded up
    EXPECT_EQ(planesUrl("api.adsb.lol", a, url, 20), 0u);
}

TEST(PlanesTest, ListKeepsTheHighestAndWritesThemFirst)
{
    static PlaneList list;
    list.clear();
    Plane p{};
    std::strcpy(p.hex, "abc123");
    std::strcpy(p.flight, "THY1");
    p.alt = 10000, p.gs = 250, p.track = 359.7f, p.seen = 0.44f, p.vel = true;
    for (int i = 0; i < cfg::kPlanesMax + 10; ++i)
        list.add(p, Look{static_cast<double>(i % 50) - 5, 10, 20000});
    EXPECT_EQ(list.count(), cfg::kPlanesMax);
    static char out[kPlanesJsonCap];
    const size_t n = list.json(out, sizeof(out));
    ASSERT_GT(n, 0u);
    EXPECT_EQ(std::strlen(out), n);
    const std::string s(out);
    EXPECT_EQ(s.rfind("[{\"hex\":\"abc123\",\"flight\":\"THY1\",\"el\":44.0,\"az\":10.0,\"dist\":20.0,\"alt\":10000,"
                      "\"gs\":900,\"track\":0,\"seen\":0.4},",
                      0),
              0u);
    EXPECT_EQ(s.back(), ']');
    EXPECT_EQ(s.find("\"el\":4.0,"), std::string::npos);  // the 10 lowest (-5..4) were dropped
    EXPECT_NE(s.find("\"el\":5.0,"), std::string::npos);
    EXPECT_EQ(list.json(out, 100), 0u);

    list.clear();
    p.vel = false;
    list.add(p, Look{1, 2, 3});
    ASSERT_GT(list.json(out, sizeof(out)), 0u);
    EXPECT_NE(std::string(out).find("\"gs\":null,\"track\":null"), std::string::npos);
    list.clear();
    ASSERT_GT(list.json(out, sizeof(out)), 0u);
    EXPECT_STREQ(out, "[]");
}

TEST(DailyQuotaTest, CountsPerUtcDayAndPerBootUntilTheClockIsKnown)
{
    DailyQuota q;
    EXPECT_EQ(q.remaining(-1, 3), 3u);
    EXPECT_TRUE(q.take(-1, 3));  // no clock yet: counted for this boot
    EXPECT_TRUE(q.take(-1, 3));
    EXPECT_EQ(q.remaining(20000, 3), 1u);  // the clock arrives: the boot's count belongs to today
    EXPECT_TRUE(q.take(20000, 3));
    EXPECT_FALSE(q.take(20000, 3));  // limit reached, not counted
    EXPECT_EQ(q.remaining(20000, 3), 0u);
    EXPECT_EQ(q.remaining(-1, 3), 0u);      // the clock lost again: still today's count
    EXPECT_EQ(q.remaining(20001, 3), 3u);   // UTC midnight
    EXPECT_TRUE(q.take(20001, 3));
    EXPECT_EQ(q.remaining(20001, 3), 2u);
    EXPECT_EQ(q.remaining(20001, 10), 9u);  // a key raises the limit
}

TEST(DailyQuotaTest, ApiKeyCharacters)
{
    EXPECT_TRUE(validApiKey("abc-DEF_123.x"));
    EXPECT_TRUE(validApiKey(std::string(64, 'a').c_str()));
    EXPECT_FALSE(validApiKey(std::string(65, 'a').c_str()));
    EXPECT_FALSE(validApiKey(""));
    EXPECT_FALSE(validApiKey("a b"));
    EXPECT_FALSE(validApiKey("a\"b"));
    EXPECT_FALSE(validApiKey("a\r\nx-evil: 1"));
}
