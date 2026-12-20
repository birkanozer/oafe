// The automatic polar loop (hw/Solve autoLoop) built from its core functions, at a northern and a southern site.
// The loop itself runs on the ESP32 (no host build), so this test plays its part: two solves 60 deg of RA apart ->
// polarAxis -> polarError -> polarLoopNext -> lxBuildMal / lxBuildMaz -> the simulated motors turn the mount -> one
// more solve -> polarFollow -> the next round.
//
// What the host proves: the maths is hemisphere-aware (the pole az 180 in the south, the pole-facing "right", cos|lat|)
// and a known ALT/AZ error shrinks below 3' in the south as in the north when the motors turn the way the Link assumes.
//
// What ONLY A SOUTHERN RIG CAN CONFIRM (a bench item for a southern tester, not provable here): the motor sense. The
// simulation takes ":MAL positive raises the polar axis" and ":MAZ positive turns the mount right, facing the pole
// (azimuth up, in both hemispheres)". The AZ motor sits in the base, so its sense is fixed on the ground; the ALT motor
// is in the mount body, which is turned 180 deg in azimuth in the south. Whether the real ALT/AZ senses come out as
// assumed on a southern mount is not known (kMazRightSign is not bench-verified even in the north). If one is wrong,
// the loop ends "diverging" (the last test) and the user flips the motor direction in the Drive's settings.
// Refraction is covered by Polar.Refraction in test_solve.cpp; this sky has none.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "core/Solve.hpp"

using namespace bridge;

namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double D2R = kPi / 180, R2D = 180 / kPi;
using M3 = double[3][3];

// Local N/E/Up -> the Earth-fixed equatorial axes polarError uses (x meridian, y east, z north celestial pole).
void axisFromAltAz(double alt, double az, double lat, double v[3])
{
    const double N = std::cos(alt * D2R) * std::cos(az * D2R), E = std::cos(alt * D2R) * std::sin(az * D2R),
                 Up = std::sin(alt * D2R), l = lat * D2R;
    v[0] = -N * std::sin(l) + Up * std::cos(l);
    v[1] = E;
    v[2] = N * std::cos(l) + Up * std::sin(l);
}
// The inverse: a vector's altitude and azimuth (from north through east), degrees.
void altAzOf(const double v[3], double lat, double &alt, double &az)
{
    const double l = lat * D2R;
    const double N = -v[0] * std::sin(l) + v[2] * std::cos(l), Up = v[0] * std::cos(l) + v[2] * std::sin(l);
    alt = std::asin(Up) * R2D;
    az  = std::atan2(v[1], N) * R2D;
}
void rotAbout(const double ax[3], double ang, M3 r)
{
    const double c = std::cos(ang * D2R), s = std::sin(ang * D2R), t = 1 - c, x = ax[0], y = ax[1], z = ax[2];
    const double m[3][3] = {{t * x * x + c, t * x * y - s * z, t * x * z + s * y},
                            {t * x * y + s * z, t * y * y + c, t * y * z - s * x},
                            {t * x * z - s * y, t * y * z + s * x, t * z * z + c}};
    std::memcpy(r, m, sizeof(m));
}
Orient mul(const M3 r, const Orient &o)
{
    Orient out{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k)
                out.m[i][j] += r[i][k] * o.m[k][j];
    return out;
}
// What a plate solve reports for an Earth-fixed camera frame at sidereal time lst, as solveOrient takes it back.
Orient solved(const Orient &o, double lst)
{
    auto toSky = [&](int col, double v[3]) {
        const double x = o.m[0][col], y = o.m[1][col], ca = std::cos(lst * D2R), sa = std::sin(lst * D2R);
        v[0] = ca * x - sa * y;
        v[1] = sa * x + ca * y;
        v[2] = o.m[2][col];
    };
    double cv[3], uv[3];
    toSky(0, cv);
    toSky(1, uv);
    const double ra = std::atan2(cv[1], cv[0]) * R2D;
    const RaDec c{ra < 0 ? ra + 360 : ra, std::asin(cv[2]) * R2D};
    const double a = c.ra * D2R, d = c.dec * D2R;
    const double e[3] = {-std::sin(a), std::cos(a), 0},
                 n[3] = {-std::sin(d) * std::cos(a), -std::sin(d) * std::sin(a), std::cos(d)};
    const double rot = std::atan2(uv[0] * e[0] + uv[1] * e[1] + uv[2] * e[2], uv[0] * n[0] + uv[1] * n[1] + uv[2] * n[2]) * R2D;
    return solveOrient(c, rot, lst);
}

// The mount's real polar error from its true axis, arcmin, by the geometry here (not by polarError): alt above the
// pole's altitude |lat|, az as an angle on the sky from the visible pole (positive: right of it, facing it).
PolarError truth(const double A[3], double lat)
{
    double alt, az;
    altAzOf(A, lat, alt, az);
    const double poleAz = lat >= 0 ? 0 : 180;
    return {(alt - std::fabs(lat)) * 60, (std::fmod(az - poleAz + 540, 360) - 180) * std::cos(alt * D2R) * 60};
}

// The simulated motors: the whole mount (axis and camera) turns. ALT +: the axis toward the zenith, about the
// horizontal axis through the mount (zenith x axis). AZ +: to the right facing the pole = azimuth up = clockwise from
// above = a negative right-handed turn about the zenith. `sense` -1 reverses a motor.
void turnMount(Orient &cam, double A[3], double lat, bool alt, double arcmin, int sense)
{
    const double l = lat * D2R, z[3] = {std::cos(l), 0, std::sin(l)};
    double k[3] = {z[0], z[1], z[2]};
    if (alt)
    {
        const double c[3] = {A[1] * z[2] - A[2] * z[1], A[2] * z[0] - A[0] * z[2], A[0] * z[1] - A[1] * z[0]};
        const double n    = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
        for (int i = 0; i < 3; ++i)
            k[i] = c[i] / n;
    }
    M3 r;
    rotAbout(k, sense * (alt ? 1 : -1) * arcmin / 60, r);
    const double a[3] = {A[0], A[1], A[2]};
    for (int i = 0; i < 3; ++i)
        A[i] = r[i][0] * a[0] + r[i][1] * a[1] + r[i][2] * a[2];
    cam = mul(r, cam);
}

struct LoopEnd
{
    PolarLoopStep end = PolarLoopStep::Correct;
    int rounds        = 0;
    PolarError real{};  // the mount's real error when the loop ended
};

// One automatic polar run as autoLoop does it. altSense / azSense: the motors' real senses against the assumed ones.
LoopEnd polarRun(double lat, double altErr, double azErr, int altSense, int azSense)
{
    const double sg = lat >= 0 ? 1 : -1, poleAz = lat >= 0 ? 0 : 180;
    const double alt = std::fabs(lat) + altErr / 60;
    double A[3];  // the mount's real axis
    axisFromAltAz(alt, poleAz + azErr / 60 / std::cos(alt * D2R), lat, A);
    // The camera is fixed to the mount; its pointing against the axis is arbitrary (here near the visible pole's side).
    Orient cam = solveOrient({250, 70 * sg}, 15, 100);

    // measure(): a solve, the RA turn polarTurnFits picks (at home, 60 deg fits both ways), a second solve.
    double use = 0;
    EXPECT_TRUE(polarTurnFits(raAxisHours(0, 1422.2, 0, 0, lat), 60, lat, 6.5, use));
    EXPECT_DOUBLE_EQ(std::fabs(use), 60);
    const Orient o1 = solved(cam, 100);
    M3 r;
    rotAbout(A, use, r);  // the turn's physical direction about the axis does not matter to polarAxis
    cam             = mul(r, cam);
    const Orient o2 = solved(cam, 101.75);
    double axis[3], angle = 0;
    LoopEnd run;
    if (!polarAxis(o1, o2, lat, axis, angle))
    {
        ADD_FAILURE() << "no axis at " << lat;
        return run;
    }
    EXPECT_NEAR(angle, 60, 1e-6);
    Orient last = o2;
    PolarLoop loop{};
    double lst = 101.75;
    for (;;)
    {
        const PolarError pe = polarError(axis, lat);
        const PolarError tr = truth(A, lat);
        // The measured axis is the mount's axis (the solves carry no noise), in the south as in the north.
        EXPECT_NEAR(pe.alt, tr.alt, 0.05) << lat << " round " << loop.round;
        EXPECT_NEAR(pe.az, tr.az, 0.05) << lat << " round " << loop.round;
        run.end = polarLoopNext(loop, pe, 3, 5);
        run.rounds = loop.round;
        run.real   = tr;
        if (run.end != PolarLoopStep::Correct)
            return run;
        char mal[24], maz[24];
        EXPECT_GT(lxBuildMal(pe.alt, 120, mal, sizeof(mal)), 0u);
        EXPECT_GT(lxBuildMaz(pe.az, lat, 120, maz, sizeof(maz)), 0u);
        const double beforeAlt = tr.alt, beforeAz = tr.az;
        turnMount(cam, A, lat, true, std::atof(mal + 4), altSense);
        turnMount(cam, A, lat, false, std::atof(maz + 4), azSense);
        if (altSense > 0 && azSense > 0 && std::fabs(beforeAlt) > 5 && std::fabs(beforeAz) > 5)
        {
            const PolarError after = truth(A, lat);  // the commands point the right way: both errors shrink
            EXPECT_LT(std::fabs(after.alt), std::fabs(beforeAlt)) << lat;
            EXPECT_LT(std::fabs(after.az), std::fabs(beforeAz)) << lat;
        }
        lst += 0.5;
        const Orient now = solved(cam, lst);  // refresh(): one more solve, the axis follows the frame
        polarFollow(last, now, axis);
        last = now;
    }
}
}  // namespace

// The simulation's own senses (a guard against a sign slip in the helper that would pass anything).
TEST(PolarSouth, SimulatedMotorsTurnTheWayTheyAreDefined)
{
    for (const double lat : {41.0, -33.9})
    {
        double A[3];
        axisFromAltAz(std::fabs(lat), lat >= 0 ? 0 : 180, lat, A);
        Orient cam = solveOrient({10, 20}, 0, 0);
        double alt0, az0, alt1, az1;
        altAzOf(A, lat, alt0, az0);
        turnMount(cam, A, lat, true, 60, 1);
        altAzOf(A, lat, alt1, az1);
        EXPECT_NEAR(alt1 - alt0, 1.0, 1e-9) << lat;
        EXPECT_NEAR(az1, az0, 1e-9) << lat;
        turnMount(cam, A, lat, false, 60, 1);
        double alt2, az2;
        altAzOf(A, lat, alt2, az2);
        EXPECT_NEAR(std::fmod(az2 - az1 + 540, 360) - 180, 1.0, 1e-9) << lat;  // azimuth up
        EXPECT_NEAR(alt2, alt1, 1e-9) << lat;
    }
}

// Known errors (arcmin, ALT too high / AZ right of the pole): the loop takes both below 3' at 41 N and at 33.9 S.
TEST(PolarSouth, KnownErrorShrinksBelowThreeArcminutes)
{
    for (const double lat : {41.0, -33.9})
        for (const auto &e : {std::pair<double, double>{30, -20}, {-75, 50}, {110, -90}, {5, 0}, {0, -40}})
        {
            const LoopEnd run = polarRun(lat, e.first, e.second, 1, 1);
            EXPECT_EQ(run.end, PolarLoopStep::Done) << lat << " alt " << e.first << " az " << e.second;
            EXPECT_LE(run.rounds, 3) << lat;
            EXPECT_LT(std::fabs(run.real.alt), 3) << lat;
            EXPECT_LT(std::fabs(run.real.az), 3) << lat;
        }
}

// A motor that turns the other way than the Link assumes (the open southern question) never converges: the loop ends
// "diverging", never "done", and never moves on a growing error a third time.
TEST(PolarSouth, WrongMotorSenseEndsDiverging)
{
    for (const double lat : {41.0, -33.9})
        for (const auto &s : {std::pair<int, int>{-1, 1}, {1, -1}})
        {
            const LoopEnd run = polarRun(lat, 60, -45, s.first, s.second);
            EXPECT_EQ(run.end, PolarLoopStep::Diverging) << lat << " alt sense " << s.first << " az sense " << s.second;
            EXPECT_LE(run.rounds, 3) << lat;
        }
}
