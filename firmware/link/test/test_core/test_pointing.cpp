// core/Pointing: the points and the fit (m25).
//
// The physical mount (Review Focus 1) is built from rotations of unit vectors, never from oafe_pointing's formula:
// - Frame: equatorial, Earth-fixed, x toward H = 0 on the equator, z toward the north celestial pole; a direction
//   (H, d) is (cos d cos H, cos d sin H, sin d). Latitude enters only through the zenith (cos lat, 0, sin lat).
// - The mount body: its RA axis is body z. In the north the body frame is the equatorial frame; in the south it is
//   turned 180 deg about x (the RA axis points at the south pole), so a raw (H, d) is (-H, -d) in the body.
// - Mechanical angles from a raw position (H, d, side): RA axis angle H (+180 on the flipped side), DEC axis angle d
//   (180 - d on the flipped side); the index offsets add to those angles (IH, ID).
// - The DEC axis is body y tilted toward the RA axis by NP; the tube is perpendicular to the DEC axis but for the cone.
//   The tube turns about the DEC axis, then the whole about the RA axis.
// - Polar error: the finished direction is turned about the east-west axis (y, the polar axis' altitude) and then
//   about the zenith (its azimuth). Atmospheric refraction, flexure and backlash are not modelled.
// - Points stay within |d| <= 60 deg (second-order terms grow with tan d; the model is first order).
// The side labels (+1 home, -1 flipped) are this mount's; swapping them changes only the sign of the fitted CH, NP, ID.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <random>
#include <vector>

#include "core/Pointing.hpp"

using namespace bridge;
namespace op = oafe_pointing;

namespace
{
constexpr double kPi = 3.14159265358979323846, D2R = kPi / 180, R2D = 180 / kPi;

struct V3
{
    double x, y, z;
};
V3 dirOf(double H, double d)
{
    return {std::cos(d * D2R) * std::cos(H * D2R), std::cos(d * D2R) * std::sin(H * D2R), std::sin(d * D2R)};
}
// Rodrigues: v turned by ang degrees about the unit axis k.
V3 rot(V3 v, V3 k, double ang)
{
    const double c = std::cos(ang * D2R), s = std::sin(ang * D2R), kv = k.x * v.x + k.y * v.y + k.z * v.z;
    const V3 kx = {k.y * v.z - k.z * v.y, k.z * v.x - k.x * v.z, k.x * v.y - k.y * v.x};
    return {v.x * c + kx.x * s + k.x * kv * (1 - c), v.y * c + kx.y * s + k.y * kv * (1 - c),
            v.z * c + kx.z * s + k.z * kv * (1 - c)};
}

struct PhysMount
{
    double lat;
    double ihArcmin, idArcmin, coneArcmin, npArcmin, altArcmin, azArcmin;
};

// Where the tube really points (H, d) when the mount is at the raw position (H, d, side).
void physical(const PhysMount &m, double H, double d, int side, double &Hs, double &ds)
{
    const bool south = m.lat < 0;
    const double hb = south ? -H : H, db = south ? -d : d;
    const double theta = hb + (side < 0 ? 180 : 0) + m.ihArcmin / 60;
    const double dm    = (side > 0 ? db : 180 - db) + m.idArcmin / 60;
    const double n = m.npArcmin / 60 * D2R, c = m.coneArcmin / 60 * D2R;
    const V3 decAxis = {0, std::cos(n), std::sin(n)};
    V3 v = {std::cos(c), std::sin(c) * decAxis.y, std::sin(c) * decAxis.z};  // the tube at DEC angle 0
    v    = rot(v, decAxis, -dm);
    v    = rot(v, {0, 0, 1}, theta);
    if (south)
        v = {v.x, -v.y, -v.z};
    v = rot(v, {0, 1, 0}, m.altArcmin / 60);
    v = rot(v, {std::cos(m.lat * D2R), 0, std::sin(m.lat * D2R)}, m.azArcmin / 60);
    Hs = std::atan2(v.y, v.x) * R2D;
    ds = std::asin(v.z > 1 ? 1 : v.z) * R2D;
}

double sepArcsec(double h1, double d1, double h2, double d2)
{
    const V3 a = dirOf(h1, d1), b = dirOf(h2, d2);
    const V3 x = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    return std::atan2(std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z), a.x * b.x + a.y * b.y + a.z * b.z) * R2D * 3600;
}

constexpr double kLst = 100;

// The point a solve at the raw position gives: RAs through an LST, as hw/Solve has them.
PmPoint physPoint(const PhysMount &m, double H, double d, int side)
{
    double hs, ds;
    physical(m, H, d, side, hs, ds);
    const double raRaw = kLst - H, raSolved = kLst - hs;
    return {H, d, side, raSolved - raRaw, ds - d, 1, 0};
}

// A point from the formula's rows (exact basis) plus noise on each row, arcsec.
PmPoint basisPoint(const op::Terms &t, double H, double d, int side, double n0 = 0, double n1 = 0, uint16_t epoch = 1)
{
    double r[2] = {n0, n1};
    for (int row = 0; row < 2; ++row)
        for (int k = 0; k < op::kTerms; ++k)
            r[row] += op::basis<double>(k, row, H, d, side) * t.v[k];
    return {H, d, side, -r[0] / (std::cos(d * D2R) * 3600), r[1] / 3600, epoch, 0};
}

// 20 points spread over H -85..85 deg, d over [dLo, dLo + 80], the side by the hour angle (east: home side).
struct Pos
{
    double H, d;
    int side;
};
std::vector<Pos> spread(int count, double dLo, double dSpan)
{
    std::vector<Pos> v;
    for (int i = 0; i < count; ++i)
    {
        const double H = -85 + 170.0 * i / (count - 1), d = dLo + dSpan * ((i * 7) % count) / (count - 1);
        v.push_back({H, d, H < 0 ? 1 : -1});
    }
    return v;
}

const op::Terms kT = {{600, -900, 1200, -1500, 1800, -600}};  // IH ID CH NP MA ME, 10-30'
}  // namespace

TEST(PmPhysical, IdealMountIsTheIdentity)
{
    for (double lat : {41.0, -33.9})
        for (double H : {-170.0, -60.0, 0.0, 45.0, 120.0})
            for (double d : {-70.0, 0.0, 35.0, 80.0})
                for (int s : {1, -1})
                {
                    double hs, ds;
                    physical({lat, 0, 0, 0, 0, 0, 0}, H, d, s, hs, ds);
                    EXPECT_LT(sepArcsec(hs, ds, H, d), 1e-6) << lat << " " << H << " " << d << " " << s;
                }
}

TEST(PmPhysical, FitsAndLandsOnTargetBothSidesBothHemispheres)
{
    for (double lat : {41.0, -33.9})
    {
        const PhysMount m = {lat, 20, -15, 12, -10, 25, -18};
        const double dLo  = lat > 0 ? -20 : -60;
        Pointing pm;
        for (const Pos &p : spread(20, dLo, 80))
            ASSERT_TRUE(pm.add(physPoint(m, p.H, p.d, p.side)));
        const Pointing::Fit f = pm.fit();
        ASSERT_TRUE(f.ok) << lat << " " << (f.why ? f.why : "");
        EXPECT_EQ(f.group, 'C');
        EXPECT_EQ(f.used, 20);
        EXPECT_EQ(f.sides, 3);
        EXPECT_GT(f.rms0, 10) << lat;
        EXPECT_LT(f.rms1, 1) << lat;
        // The applied model: rawFromSky(target) on either side, fed to the mount, points at the target.
        for (double H : {-75.0, -45.0, -15.0, 15.0, 45.0, 75.0})
            for (double dd : {-10.0, 20.0, 50.0})
                for (int s : {1, -1})
                {
                    const double d = lat > 0 ? dd : -dd, ra = kLst - H;
                    double raRaw, dRaw, hs, ds;
                    op::rawFromSky<double>(f.t, kLst, ra, d, s, raRaw, dRaw);
                    physical(m, kLst - raRaw, dRaw, s, hs, ds);
                    EXPECT_LT(sepArcsec(hs, ds, H, d), 60) << lat << " H " << H << " d " << d << " side " << s;
                    double h0, d0;  // and without the model it misses by a lot
                    physical(m, H, d, s, h0, d0);
                    EXPECT_GT(sepArcsec(h0, d0, H, d), 120);
                }
    }
}

TEST(PmFit, ExactBasisRecoversEveryTerm)
{
    Pointing pm;
    for (const Pos &p : spread(20, -20, 80))
        pm.add(basisPoint(kT, p.H, p.d, p.side));
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.group, 'C');
    for (int k = 0; k < op::kTerms; ++k)
        EXPECT_NEAR(f.t.v[k], kT.v[k], 1) << k;
    EXPECT_LT(f.rms1, 0.02);  // whole-arcsecond rounding only
}

TEST(PmFit, ExactBasisWithTenArcsecNoise)
{
    std::mt19937 rng(7);
    std::normal_distribution<double> noise(0, 10);
    Pointing pm;
    for (const Pos &p : spread(40, -20, 80))
        pm.add(basisPoint(kT, p.H, p.d, p.side, noise(rng), noise(rng)));
    ASSERT_EQ(pm.points(), 40);
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.group, 'C');
    // 3 sigma / sqrt(n) per row is ~3.4"; the terms are correlated (variance inflation up to ~10 on this set): 15".
    for (int k = 0; k < op::kTerms; ++k)
        EXPECT_NEAR(f.t.v[k], kT.v[k], 15) << k;
    EXPECT_NEAR(f.rms1 * 60, 10 * std::sqrt(2.0), 3);  // the residual is the noise
}

TEST(PmGroups, ThreePointsGiveOffsets)
{
    Pointing pm;
    pm.add(basisPoint(kT, -40, 10, 1));
    pm.add(basisPoint(kT, 0, 30, 1));
    EXPECT_STREQ(pm.fit().why, "few");
    EXPECT_FALSE(pm.fit().ok);
    pm.add(basisPoint(kT, 40, 50, -1));
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.group, 'A');
    EXPECT_EQ(f.sides, 1);  // one point on side -1 does not count
    EXPECT_EQ(f.t.v[op::CH], 0);
    EXPECT_EQ(f.t.v[op::MA], 0);
}

TEST(PmGroups, SixAtOneHourAngleAreNotB)
{
    Pointing pm;
    for (double d : {-20.0, 0.0, 15.0, 30.0, 45.0, 60.0})
        pm.add(basisPoint(kT, 30, d, -1));
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.group, 'A');
    EXPECT_EQ(f.sides, 2);
}

TEST(PmGroups, TenAtOneDeclinationOneSideAreNotC)
{
    Pointing pm;
    for (int i = 0; i < 10; ++i)
        pm.add(basisPoint(kT, -80 + 160.0 * i / 9, 30, 1));
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_NE(f.group, 'C');
    EXPECT_EQ(f.group, 'A');  // d spread 0 refuses B too
    EXPECT_EQ(f.sides, 1);
}

TEST(PmGroups, ConditioningRefusesCOnOneSideNearTheEquator)
{
    // Spread passes C (12 points, d spread 40), but on one side sec d of -20..20 is nearly the constant IH: the
    // variance inflation refuses C and B is used.
    Pointing pm;
    for (int i = 0; i < 12; ++i)
        pm.add(basisPoint(kT, -80 + 160.0 * i / 11, -20 + 40.0 * ((i * 5) % 12) / 11, 1));
    const Pointing::Fit f = pm.fit();
    ASSERT_EQ(pm.points(), 12);
    EXPECT_EQ(f.group, 'B');
}

TEST(PmGroups, IdenticalPointsCollapseAndCollinearOnesFitOffsetsOnly)
{
    // Identical points replace each other (2 deg rule): never 3 points, "few".
    Pointing pm;
    for (int i = 0; i < 5; ++i)
        pm.add(basisPoint(kT, 20, 40, 1));
    EXPECT_EQ(pm.points(), 1);
    EXPECT_STREQ(pm.fit().why, "few");
    // Points on one hour circle (a line on the sky): no polar or cone terms, only the offsets (as a Sync there).
    pm.clear();
    for (double d : {-20.0, 0.0, 20.0, 40.0, 60.0})
        pm.add(basisPoint(kT, 20, d, 1));
    EXPECT_EQ(pm.fit().group, 'A');
}

TEST(PmFit, OneOutlierIsDropped)
{
    const op::Terms t = {{300, -200, 400, -250, 500, 350}};
    Pointing pm;
    for (const Pos &p : spread(20, -20, 80))
        pm.add(basisPoint(t, p.H, p.d, p.side));
    PmPoint bad = basisPoint(t, 0, 75, 1);
    bad.dDecDeg += 0.5;  // 30'
    pm.add(bad);
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.used, 20);
    for (int k = 0; k < op::kTerms; ++k)
        EXPECT_NEAR(f.t.v[k], t.v[k], 1) << k;
}

TEST(PmPoints, ReplacedWithinTwoDegreesOnTheSameSide)
{
    const op::Terms ih = {{100, 0, 0, 0, 0, 0}};
    Pointing pm;
    PmPoint first = basisPoint(ih, 0, 0, 1);
    first.dDecDeg = 0.3;  // 18' that the replacement must remove
    pm.add(first);
    pm.add(basisPoint(ih, 1, 0.5, 1));  // ~1.1 deg away, same side: replaces
    EXPECT_EQ(pm.points(), 1);
    pm.add(basisPoint(ih, 1, 0.5, -1));  // the other side: kept
    EXPECT_EQ(pm.points(), 2);
    pm.add(basisPoint(ih, 30, 20, 1));
    EXPECT_EQ(pm.points(), 3);
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_NEAR(f.t.v[op::IH], 100, 1);
    EXPECT_NEAR(f.t.v[op::ID], 0, 1);
    // The 2 deg is on the sky: 3 deg of H at d 60 is 1.5 deg.
    pm.add(basisPoint(ih, 33, 60, 1));
    pm.add(basisPoint(ih, 36, 60, 1));
    EXPECT_EQ(pm.points(), 4);
}

TEST(PmPoints, RingKeepsTheNewest64)
{
    const op::Terms good = {{100, 0, 0, 0, 0, 0}}, bad = {{5000, 3000, 0, 0, 0, 0}};
    Pointing pm;
    int added = 0;
    for (double d : {-30.0, 0.0, 30.0, 60.0})
        for (int h = -80; h <= 80 && added < 70; h += 8, ++added)
            ASSERT_TRUE(pm.add(basisPoint(added < 6 ? bad : good, h, d, h < 0 ? 1 : -1)));
    EXPECT_EQ(added, 70);
    EXPECT_EQ(pm.points(), 64);
    const Pointing::Fit f = pm.fit();
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.used, 64);
    EXPECT_NEAR(f.t.v[op::IH], 100, 1);
    EXPECT_NEAR(f.t.v[op::ID], 0, 1);
}

TEST(PmPoints, EpochChangeDropsEveryPoint)
{
    Pointing pm;
    for (int i = 0; i < 5; ++i)
        pm.add(basisPoint(kT, -60 + 30 * i, 20, 1, 0, 0, 1));
    pm.epochSeen(1);
    EXPECT_EQ(pm.points(), 5);
    pm.epochSeen(2);
    EXPECT_EQ(pm.points(), 0);
    for (int i = 0; i < 3; ++i)
        pm.add(basisPoint(kT, -60 + 30 * i, 20, 1, 0, 0, 2));
    EXPECT_EQ(pm.points(), 3);
    pm.add(basisPoint(kT, 60, 20, 1, 0, 0, 3));  // a point of a newer epoch drops the older ones
    EXPECT_EQ(pm.points(), 1);
    pm.clear();
    EXPECT_EQ(pm.points(), 0);
}

TEST(PmPoints, RefusesNearThePoleAndNonFinite)
{
    Pointing pm;
    EXPECT_FALSE(pm.add(basisPoint(kT, 0, 85.5, 1)));
    EXPECT_FALSE(pm.add(basisPoint(kT, 0, -85.5, -1)));
    EXPECT_TRUE(pm.add(basisPoint(kT, 0, 85, 1)));
    PmPoint p = basisPoint(kT, 30, 10, 1);
    p.dRaDeg  = std::nan("");
    EXPECT_FALSE(pm.add(p));
    EXPECT_EQ(pm.points(), 1);
}

TEST(PmFit, OverTheCapIsRefused)
{
    const op::Terms big = {{8000, 0, 0, 0, 0, 0}};  // from basis(): delta() would cap the shift and hide it
    Pointing pm;
    for (const Pos &p : spread(12, -20, 80))
        pm.add(basisPoint(big, p.H, p.d, p.side));
    const Pointing::Fit f = pm.fit();
    EXPECT_FALSE(f.ok);
    EXPECT_STREQ(f.why, "cap");
}

TEST(PmFit, NotBetterIsRefused)
{
    const op::Terms none = {};
    Pointing pm;
    for (const Pos &p : spread(12, -20, 80))
        pm.add(basisPoint(none, p.H, p.d, p.side));
    const Pointing::Fit f = pm.fit();
    EXPECT_FALSE(f.ok);
    EXPECT_STREQ(f.why, "worse");
}

TEST(PmBody, FitCollectAndOff)
{
    char buf[400];
    PmStatus s{};
    s.on        = true;
    s.points    = 9;
    s.epoch     = 7;
    s.fit.ok    = true;
    s.fit.group = 'B';
    s.fit.t     = {{61, -30, 0, 0, 1200, -5}};
    s.fit.used  = 8;
    s.fit.sides = 3;
    s.fit.rms0  = 23.456;
    s.fit.rms1  = 0.4;
    ASSERT_TRUE(pmBody(s, buf, sizeof buf));
    EXPECT_STREQ(buf, "{\"on\":true,\"state\":\"fit\",\"why\":null,\"pos\":\"eyepiece\",\"points\":9,"
                      "\"used\":8,\"sides\":3,\"group\":\"B\",\"terms\":[61,-30,0,0,1200,-5],"
                      "\"rms0\":23.46,\"rms1\":0.40,\"epoch\":7}");
    PmStatus c{};
    c.finder = true;
    c.points = 2;
    c.fit    = {false, 0, "few", {}, 2, 1, 0, 0};
    ASSERT_TRUE(pmBody(c, buf, sizeof buf));
    EXPECT_STREQ(buf, "{\"on\":false,\"state\":\"collect\",\"why\":\"few\",\"pos\":\"finder\",\"points\":2,"
                      "\"used\":2,\"sides\":1,\"group\":null,\"terms\":null,\"rms0\":null,\"rms1\":null,\"epoch\":0}");
    c.fit.why = "worse";
    ASSERT_TRUE(pmBody(c, buf, sizeof buf));
    EXPECT_NE(std::strstr(buf, "\"state\":\"nofit\",\"why\":\"worse\""), nullptr);
    s.off = true;
    ASSERT_TRUE(pmBody(s, buf, sizeof buf));
    EXPECT_NE(std::strstr(buf, "\"state\":\"off\""), nullptr);
    EXPECT_NE(std::strstr(buf, "\"terms\":[61,"), nullptr);  // the fit still shows while Off
    EXPECT_FALSE(pmBody(s, buf, 40));                         // too small: refused, never cut
}
