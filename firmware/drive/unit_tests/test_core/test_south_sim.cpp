// m24 t01: a host simulation of the OAE in both hemispheres, checked against the Drive's position model, GoTo maths,
// Sync, RA limits and core::homeFix (plans/archive/m24-southern-sky).
// Mount.cpp line numbers below are those of the code the simulation was written against (3076db0, before t02's
// fixes moved them by a few lines); the DISABLED_H* names are the cases t02 enabled (now without the prefix).
//
// The model is physical: the tube's direction comes from rotations of unit vectors, never from the firmware's own
// formulas. Frames: the site's horizon (x east, y north, z up) and the mount body (x its right, y forward toward the
// visible pole, z up). Mechanical assumptions (no southern mount has checked them):
// - The base stands upright. North, the body faces north; south, the same body is turned 180 deg in azimuth. The polar
//   axis is tilted to |lat|, so it points at the visible pole (north: az 0, south: az 180).
// - Home (both hemispheres): the RA ring at its mark, the tube along the polar axis. DEC counter steps turn the tube about
//   the body's DEC axis in one fixed mechanical sense (DEC is never inverted, Mount.cpp:296-297 invert only RA and TRK).
//   That sense is fixed by the northern case: north, at home, DEC counter + faces RA = LST + 6 h (hour angle -6 h), as
//   the code assumes (Mount.cpp:1450, 4930) and the northern bench confirms (test Model_NorthCalibration).
// - The RA slew counter and TRK drive the same motor (same pins, the same inversion, Mount.cpp:294-297): the RA motor
//   angle from home is RA counter + TRK hours. North, counter + raises the hour angle (Mount::currentRA reads less, the
//   northern bench); south, configureHemisphere inverts the pins, so it turns the body the other way.
// - The user's Invert rows are at their defaults (the wiki tells a southern user nothing else).
// - The RA scale is the firmware's (kSph counter steps per RA hour, 15 deg). Its 14.959/15 scale quirk and the TRK
//   time-vs-sidereal hours are the same in both hemispheres and out of scope (the ring-end checks allow for them).
// - RA_LIMIT_LEFT/RIGHT, RA_TRACKING_LIMIT, RA_PHYSICAL_LIMIT at their defaults (Configuration_adv.hpp: 5, 7, 7, 7 h); the
//   physical ring ends are symmetric about home in the body (one RA_PHYSICAL_LIMIT).
// The firmware under test: core::calculateStepperPositions and core::homeFix (the real code), Declination's wire
// conversions (real), and hand mirrors of Mount rules, each with its Mount.cpp line (Mount.cpp is not host-built).
//
// Findings (2026-12-20; each H states the code is right, "fails" means a fix or a stop-and-report):
// - H1 FAILS. South, home, DEC counter +20 deg: the tube faces RA = LST - 6 h, the model reads LST + 6 h (12 h off;
//   Model_TrueHomeReference, DISABLED_H1_*). Follows from the mechanical assumption above, not from a southern mount.
// - H2 HOLDS beyond the home reference: with the true reference (LST - 6 h) every southern GoTo (Dec -10..-85, HA all
//   round, tracked 0 / 1.5 h, LST across 0 h) lands within 0.01 deg and the model reads it back: currentRA's +12 h rule,
//   the flip and the DEC negation (Mount.cpp:5202) are right in the south. With the code's +6 h: 12 h off (DISABLED_H1H2).
// - H3 FAILS (stop and report, ruling 6): the flipped tube points right (H2), but the RALimitL/R swap (Mount.cpp:5224)
//   keeps the northern body window while tracking turns the southern body the other way, so after a southern GoTo as
//   little as 0 h of tracking is left before the ring end (north: at least 2 h), and the flip happens near the end
//   tracking moves away from (0 h is the analytic bound; the grid's minimum is 0.5 h). Without the swap the southern
//   numbers equal the northern ones (checked by hand: H3 passes).
// - H4 FAILS: checkRALimit's southern branch (Mount.cpp:5940) puts the delta 12 h off on both DEC sides (home side and
//   flipped): tracking stops at once at some ring angles and never at others (past the ring end). The hemisphere-free
//   `degreePos < 0` (currentRA's rule) gives the simulated travel exactly (checked by hand).
// - H5 FAILS while tracking: ends() (Mount.cpp:2748) shifts both southern ring ends by 2 x tracked hours (e.g. -6.0/+8.0 h
//   at 0.5 h tracked); holds at 0 h. `sign = 1` in both hemispheres is right (checked by hand). startSlewing(EAST/WEST)
//   (Mount.cpp:3643, 3710-3721) has the same sign: outside the alignment path, see E1.
// - H6 FAILS only by the refusal: with the true reference homeFix's southern counters land on the simulated true home and
//   a GoTo to the solve asks for them; the result is Side (5) from !in.north (core/HomeFix.cpp:51). With the code's
//   reference the RA correction is 12 h (Big) and the counters 12 h off (DISABLED_H1H6).
// - H7 HOLDS: :MXd +20 deg from home turns the tube 20 deg off the visible pole in both hemispheres, and the wire
//   convention puts that solve on DEC counter +20 deg (axisDec > 0).
// - H8: the northern numbers are pinned (H8_NorthernNumbersPinned); the hemisphere-free H3/H4/H5 rules and a southern-only
//   reference change leave them unchanged.
// t02 fixed H1 (core::homeRaOffsetHours at the five sites), H3 (no southern RALimitL/R swap, Mount.cpp:5224), H4
// (core::raLimitHourPos), H5 (core::raRingEnds) and H6 (homeFix's !in.north): their cases run enabled. U1 was fixed on dev (v0.22.0-beta.17: core::gotoMoveRaHours, gotoFlipLimit, gotoRaInRing)
// and its case runs enabled; E1 stays.
// - Only H1 (and the H1H2 / H1H6 cases) rests on the DEC mechanical assumption. H3, H4, H5 are counter bookkeeping (TRK
//   counts up in both hemispheres, the windows are in counter terms): H3 fails the same with the code's reference.
// - U1 (upstream, both hemispheres, a safety item): with tracked hours, a target whose moveRA and limit delta wrap on
//   opposite sides of 12 h (north: HA 6 h to 6 h + tracked hours) gets a flip that turns the RA motor about 24 h
//   (U1_*); moveSteppersTo clamps only DEC, so a northern GoTo after 1.5 h tracked to HA 6.5 h drives the RA
//   ring past its end. Fixed on dev (core::gotoMoveRaHours); gotoSteps mirrors it.
// - E1 (outside the alignment path): RA counter + turns the tube west in both hemispheres (TRK shares the motor and the
//   pin inversion, and tracking follows the sky: Model_TrackingFollowsTheSky). So in the south :Me / the RA + pad
//   (startSlewing's -sign, core::raCounterSign) move west, and a manual EAST/WEST slew aims 2 x tracked hours past the
//   ring end. By reading, untested here; it runs against the 2026-12-05 "RA + = east = :Me" decision. For the lead
//   (t07 if ends() goes to sign 1 while startSlewing keeps its sign).
#include <gtest/gtest.h>
#include <cmath>
#include <vector>

#include "core/CoordinateMath.hpp"
#include "core/HomeFix.hpp"
#include "core/types/Declination.hpp"

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr float kStepsPerRaDeg = 881.24f;
constexpr float kSph = kStepsPerRaDeg * 14.95904348958f;  // Mount: stepsPerSiderealHour
constexpr float kStepsPerDecDeg = 2000.0f;
constexpr float kLimitLeft = 5.0f, kLimitRight = 7.0f, kPhysLimit = 7.0f;
constexpr double kNorthLat = 41.0, kSouthLat = -33.9;  // neutral sites
constexpr double kTolDeg = 0.01;                       // pointing tolerance

struct V
{
    double x, y, z;
};
V add(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V mul(V a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double len(V a) { return std::sqrt(dot(a, a)); }
// v turned by deg about the unit axis k (right hand, Rodrigues).
V rot(V v, V k, double deg)
{
    const double c = std::cos(deg * kDeg), s = std::sin(deg * kDeg);
    return add(add(mul(v, c), mul(cross(k, v), s)), mul(k, dot(k, v) * (1 - c)));
}
double angleDeg(V a, V b) { return std::atan2(len(cross(a, b)), dot(a, b)) / kDeg; }
double wrap24(double h)
{
    h = std::fmod(h, 24.0);
    return h < 0 ? h + 24 : h;
}
double wrap12(double h)
{
    h = wrap24(h);
    return h > 12 ? h - 24 : h;
}

// The sky in the horizon frame: a star at hour angle ha (h) and declination dec (deg), at latitude lat.
V sky(double ha, double dec, double lat)
{
    const double h = ha * 15 * kDeg, d = dec * kDeg, p = lat * kDeg;
    return {-std::cos(d) * std::sin(h), std::cos(p) * std::sin(d) - std::sin(p) * std::cos(d) * std::cos(h),
            std::sin(p) * std::sin(d) + std::cos(p) * std::cos(d) * std::cos(h)};
}
void haDec(V v, double lat, double &ha, double &dec)
{
    const double p = lat * kDeg;
    dec = std::asin(std::fmax(-1.0, std::fmin(1.0, v.y * std::cos(p) + v.z * std::sin(p)))) / kDeg;
    ha = wrap24(std::atan2(-v.x, v.z * std::cos(p) - v.y * std::sin(p)) / kDeg / 15);
}

// The physical mount and its counters.
struct Rig
{
    double lat;
    double lst0 = 3.25;     // LST at Set home (h)
    long ra = 0, dec = 0;   // RA and DEC slew counters (0 = home as set)
    double trk = 0;         // TRK in hours (Mount::getTrackedHours); the sky turned as much since Set home
    long offRa = 0, offDec = 0;  // the true mechanical home sits at counters (-offRa, -offDec): a home set off by eye

    bool north() const { return lat > 0; }  // Mount.cpp:276, 1464: the equator counts south
    double lst() const { return lst0 + trk; }
    // The RA motor angle from the true home, RA hours, in the counter's sense (RA counter + TRK, one motor).
    double motorH() const { return (ra + offRa) / kSph + trk; }
    // The body's turn about its polar axis (right hand, RA hours): the pins are inverted in the south.
    double bodyH() const { return (north() ? -1 : 1) * motorH(); }
    V site(V b) const { return north() ? b : V{-b.x, -b.y, b.z}; }  // body -> horizon (south: turned 180 deg)
    V polarAxis() const { return site({0, std::cos(std::fabs(lat) * kDeg), std::sin(std::fabs(lat) * kDeg)}); }
    V tube() const
    {
        const double c = std::cos(std::fabs(lat) * kDeg), s = std::sin(std::fabs(lat) * kDeg);
        const V axis{0, c, s}, decAxis{0, s, -c};  // the DEC axis at home: across the polar axis, in the body's yz plane
        return site(rot(rot(axis, decAxis, double(dec + offDec) / kStepsPerDecDeg), axis, bodyH() * 15));
    }
    // Where the tube points: RA (h), Dec (deg).
    void pointing(double &raH, double &decDeg) const
    {
        double ha;
        haDec(tube(), lat, ha, decDeg);
        raH = wrap24(lst() - ha);
    }
    V target(double raH, double decDeg) const { return sky(lst() - raH, decDeg, lat); }
    // The direction tracking turns the body (+1 / -1), from the model.
    double trackSense() const
    {
        Rig r = *this;
        r.trk += 1;
        return r.bodyH() > bodyH() ? 1 : -1;
    }
};

// The RA hours from home the simulated tube faces at home with DEC counter +20 deg, less the LST: the true home
// reference.
double trueHomeRef(double lat)
{
    Rig r{lat};
    r.dec = std::lround(20 * kStepsPerDecDeg);
    double ra, dec;
    r.pointing(ra, dec);
    return wrap12(ra - r.lst());
}

// ---- The Drive's state and its rules (hand mirrors, Mount.cpp lines) ----

struct Fw
{
    double zeroRa;      // _zeroPosRA (h)
    float zeroDec = 0;  // _zeroPosDEC (deg)
};

// The home reference: setHome (Mount.cpp:4930) and its copies (1450, 4994, 5045, 5062) add core::homeRaOffsetHours to
// the LST on the OAE (t02; was 6 h in both hemispheres).
float codeHomeRef(bool north) { return core::homeRaOffsetHours(north); }
Fw codeHome(const Rig &r) { return Fw{wrap24(r.lst0 + codeHomeRef(r.north()))}; }
Fw trueHome(const Rig &r) { return Fw{wrap24(r.lst0 + trueHomeRef(r.lat))}; }

// Mount::currentRA (Mount.cpp:1535-1557): +12 h when DEC is below home, in both hemispheres.
float modelRa(const Rig &r, const Fw &f)
{
    float hourPos = -r.ra / kSph;
    hourPos += static_cast<float>(f.zeroRa);
    const float degreePos = r.dec / kStepsPerDecDeg + f.zeroDec;
    if (degreePos < 0)
        hourPos += 12;
    return static_cast<float>(wrap24(hourPos));
}
// Mount::currentDEC (Mount.cpp:1566-1572), shown on the wire through axisToCelestialSeconds.
double modelDec(const Rig &r, const Fw &f)
{
    const float degreePos = r.dec / kStepsPerDecDeg + f.zeroDec;
    return core::Declination::axisToCelestialSeconds(std::lround(degreePos * 3600.0f), r.north()) / 3600.0;
}
// The target's DEC as :Sd stores it (Declination::fromCelestialSeconds -> celestialToAxisSeconds).
float wireAxis(const Rig &r, double decDeg)
{
    return core::Declination::celestialToAxisSeconds(std::lround(decDeg * 3600.0), r.north()) / 3600.0f;
}

// Mount::calculateRAandDECSteppers (Mount.cpp:5139-5285) feeding core::calculateStepperPositions.
core::SlewResult gotoSteps(const Rig &r, const Fw &f, double raH, double decDeg)
{
    core::SlewGeometry g{};
    float moveRA = static_cast<float>(wrap24(raH - f.zeroRa));  // :5153 (DayTime keeps 0..24)
    if (moveRA > 12)
        moveRA -= 24;  // :5188
    float delta = static_cast<float>(raH - (f.zeroRa + r.trk));  // :5167-5172
    while (delta > 12)
        delta -= 24;  // :5178
    while (delta < -12)
        delta += 24;  // :5182
    float moveDEC = wireAxis(r, decDeg);
    if (!r.north())
        moveDEC = -moveDEC;  // :5202
    moveRA = core::gotoMoveRaHours(moveRA, delta, static_cast<float>(r.trk));  // :5225 (U1)
    g.moveRA = moveRA;
    g.moveDEC = moveDEC;
    g.homeTargetDeltaRA = delta;
    g.stepsPerSiderealHour = kSph;
    g.stepsPerDECDegree = kStepsPerDecDeg;
    g.zeroPosDEC = f.zeroDec;
    g.raLimitL = -core::gotoFlipLimit(kLimitLeft, kPhysLimit);  // :5258-5259 (m24 no swap, U1 clamp)
    g.raLimitR = core::gotoFlipLimit(kLimitRight, kPhysLimit);
    return core::calculateStepperPositions(g);
}
void gotoTarget(Rig &r, const Fw &f, double raH, double decDeg)
{
    const core::SlewResult s = gotoSteps(r, f, raH, decDeg);
    r.ra = s.targetRASteps;
    r.dec = s.targetDECSteps;
}

// Mount::syncPosition (Mount.cpp:1582-1636): the sky reference moves, the counters stay.
void syncTo(const Rig &r, Fw &f, double raH, double decDeg)
{
    float raAdjust = static_cast<float>(raH) - modelRa(r, f);  // :1605
    while (raAdjust > 12)
        raAdjust -= 24;
    while (raAdjust < -12)
        raAdjust += 24;
    f.zeroRa = wrap24(f.zeroRa + raAdjust);  // :1615
    const float degreePos = r.dec / kStepsPerDecDeg + f.zeroDec;  // :1619
    float decAdjust = std::fabs(wireAxis(r, decDeg)) - std::fabs(degreePos);  // :1622 (currentDEC is degreePos)
    if (degreePos < 0)
        decAdjust = -decAdjust;  // :1628
    f.zeroDec += decAdjust;
}

// Mount::checkRALimit (Mount.cpp:5927-5974): the RA hours past home toward the tracking limit (tracking stops above
// _raTrackingLimit).
float raLimitDelta(const Rig &r, const Fw &f)
{
    const float homeRA = static_cast<float>(f.zeroRa + r.trk);
    const float degreePos = r.dec / kStepsPerDecDeg + f.zeroDec;
    const float hourPos = core::raLimitHourPos(modelRa(r, f), degreePos);  // :5940 (t02)
    float d = homeRA - hourPos;  // :5948
    while (d > 12)
        d -= 24;
    while (d < -12)
        d += 24;
    return d;
}

// Mount::raStepMoveAllowed's ends() (Mount.cpp:2745-2752): the RA counter at the two ring ends (t02: core::raRingEnds).
void ringEnds(const Rig &r, long &east, long &west)
{
    core::raRingEnds(kStepsPerRaDeg, kPhysLimit, static_cast<float>(r.trk), east, west);
}

// Mount::homeFromSolve's input (Mount.cpp:5051-5067); zeroRef: the home reference it adds.
core::HomeFixIn homeFixIn(const Rig &r, double zeroRef, double solvedRa, double solvedDec)
{
    core::HomeFixIn in{};
    in.raSteps = r.ra;
    in.decSteps = r.dec;
    in.trackedHours = static_cast<float>(r.trk);
    in.stepsPerRaDeg = kStepsPerRaDeg;
    in.stepsPerSiderealHour = kSph;
    in.stepsPerDecDeg = kStepsPerDecDeg;
    in.zeroRaHours = static_cast<float>(r.lst() - r.trk + zeroRef);  // :5061-5062
    in.solvedRaHours = static_cast<float>(solvedRa);
    in.solvedDecDeg = static_cast<float>(solvedDec);
    in.north = r.north();
    in.tracking = true;
    return in;
}

// ---- The target grid ----

struct Target
{
    double lst0, trk, ha, dec;
};
std::vector<Target> grid(double lat)
{
    std::vector<Target> t;
    for (double lst0 : {3.25, 23.6})
        for (double trk : {0.0, 1.5})
            for (double ha = -11.5; ha < 12; ha += 1)
                for (double d = 10; d <= 85; d += 15)
                    t.push_back({lst0, trk, ha, lat > 0 ? d : -d});
    return t;
}
Rig rigFor(double lat, const Target &t)
{
    Rig r{lat};
    r.lst0 = t.lst0;
    r.trk = t.trk;
    return r;
}

// GoTo every grid target: the tube points there and the model reads it back. zeroRef: the home reference.
void expectGotosLand(double lat, double zeroRef)
{
    for (const Target &t : grid(lat))
    {
        Rig r = rigFor(lat, t);
        const Fw f{wrap24(r.lst0 + zeroRef)};
        const double ra = wrap24(r.lst() - t.ha);
        gotoTarget(r, f, ra, t.dec);
        const V want = r.target(ra, t.dec);
        EXPECT_NEAR(0, angleDeg(r.tube(), want), kTolDeg) << "lst0 " << t.lst0 << " trk " << t.trk << " ha " << t.ha << " dec " << t.dec;
        EXPECT_NEAR(0, angleDeg(r.target(modelRa(r, f), modelDec(r, f)), want), kTolDeg)
            << "model, lst0 " << t.lst0 << " trk " << t.trk << " ha " << t.ha << " dec " << t.dec;
    }
}

// moveRA (target - _zeroPosRA) and the limit delta (target - _zeroPosRA - tracked hours) wrapped on opposite sides of
// +-12 h (Mount.cpp:5167-5194): U1.
bool wrapEdge(const Rig &r, const Fw &f, double raH)
{
    return std::fabs(wrap12(raH - f.zeroRa) - r.trk - wrap12(raH - f.zeroRa - r.trk)) > 12;
}

// After every GoTo: inside the ring ends, and at least RA_PHYSICAL_LIMIT - RA_LIMIT_LEFT (2 h) of tracking left before
// the ring end on the tracking side (the northern design: "around 2h in worst case", Mount.cpp:5214-5222).
void expectTrackingRoom(double lat, double zeroRef)
{
    for (const Target &t : grid(lat))
    {
        Rig r = rigFor(lat, t);
        const Fw f{wrap24(r.lst0 + zeroRef)};
        const double ra = wrap24(r.lst() - t.ha);
        gotoTarget(r, f, ra, t.dec);
        const double room = kPhysLimit - r.trackSense() * r.bodyH();
        EXPECT_LE(std::fabs(r.bodyH()), kPhysLimit + 1e-3) << "ha " << t.ha << " dec " << t.dec << " trk " << t.trk;
        EXPECT_GE(room, kPhysLimit - kLimitLeft - 1e-3) << "ha " << t.ha << " dec " << t.dec << " trk " << t.trk;
    }
}

}  // namespace

// ---- The model's anchors (no firmware) ----

// At home the tube lies on the polar axis, which points at the visible celestial pole at altitude |lat|.
TEST(SouthSim, Model_HomeTubeOnTheVisiblePole)
{
    for (double lat : {kNorthLat, kSouthLat})
    {
        const Rig r{lat};
        EXPECT_NEAR(0, angleDeg(r.tube(), sky(0, lat > 0 ? 90 : -90, lat)), 1e-9) << lat;
        EXPECT_NEAR(std::fabs(lat), std::asin(r.polarAxis().z) / kDeg, 1e-9) << lat;
    }
}

// The northern calibration: at home DEC counter + faces RA = LST + 6 h, and RA counter + raises the hour angle
// (Mount::currentRA reads less), as the code assumes and the northern bench shows.
TEST(SouthSim, Model_NorthCalibration)
{
    Rig r{kNorthLat};
    r.dec = std::lround(20 * kStepsPerDecDeg);
    double ra, dec;
    r.pointing(ra, dec);
    EXPECT_NEAR(6.0, wrap12(ra - r.lst()), 1e-9);
    EXPECT_NEAR(70.0, dec, 1e-9);
    r.ra = std::lround(kSph);  // one RA hour
    double ra2, dec2;
    r.pointing(ra2, dec2);
    EXPECT_NEAR(-1.0, wrap12(ra2 - ra), 1e-4);
    EXPECT_NEAR(70.0, dec2, 1e-9);
}

// Tracking holds the pointing in both hemispheres (the RA pin inversion is what makes it follow the southern sky), and
// RA counter + (the motor's tracking sense) turns the tube west, raising the hour angle, in both.
TEST(SouthSim, Model_TrackingFollowsTheSky)
{
    for (double lat : {kNorthLat, kSouthLat})
        for (long dec : {30000L, -50000L})
        {
            Rig r{lat};
            r.ra = std::lround(-1.3 * kSph);
            r.dec = dec;
            double ra0, dec0, ra1, dec1;
            r.pointing(ra0, dec0);
            r.trk += 1.5;  // LST and the motor together
            r.pointing(ra1, dec1);
            EXPECT_NEAR(0, angleDeg(r.target(ra0, dec0), r.target(ra1, dec1)), 1e-6) << lat << " " << dec;
            double ha0, ha1, d;
            haDec(r.tube(), lat, ha0, d);
            r.ra += std::lround(0.5 * kSph);
            haDec(r.tube(), lat, ha1, d);
            EXPECT_NEAR(0.5, wrap12(ha1 - ha0), 1e-3) << lat << " " << dec;
        }
}

// The true home reference: north LST + 6 h (the code's), south LST - 6 h. The DEC sense is mechanical, and the southern
// body faces the other way, so DEC + turns the tube west at a southern home.
TEST(SouthSim, Model_TrueHomeReference)
{
    EXPECT_NEAR(6.0, trueHomeRef(kNorthLat), 1e-9);
    EXPECT_NEAR(-6.0, trueHomeRef(kSouthLat), 1e-9);
}

// ---- H1: the home reference ----

TEST(SouthSim, H1_NorthHomeReadsTheSimulatedRa)
{
    Rig r{kNorthLat};
    r.dec = std::lround(20 * kStepsPerDecDeg);
    double ra, dec;
    r.pointing(ra, dec);
    EXPECT_NEAR(0, wrap12(modelRa(r, codeHome(r)) - ra), 1e-3);
    EXPECT_NEAR(dec, modelDec(r, codeHome(r)), 1e-3);
}

// Failed before t02: the model read 12 h off (+6 h against the true -6 h).
TEST(SouthSim, H1_SouthHomeReadsTheSimulatedRa)
{
    Rig r{kSouthLat};
    r.dec = std::lround(20 * kStepsPerDecDeg);
    double ra, dec;
    r.pointing(ra, dec);
    EXPECT_NEAR(0, wrap12(modelRa(r, codeHome(r)) - ra), 1e-3);
    EXPECT_NEAR(dec, modelDec(r, codeHome(r)), 1e-3);
}

// ---- H2 and H3: GoTo round trip and the flip ----

TEST(SouthSim, H2_NorthGotosLand) { expectGotosLand(kNorthLat, codeHomeRef(true)); }

// With the true reference the southern GoTo maths (the +12 h rule, the flip, the DEC negation) lands on every target.
TEST(SouthSim, H2_SouthGotosLandWithTheTrueReference) { expectGotosLand(kSouthLat, trueHomeRef(kSouthLat)); }

// Failed before t02: with +6 h every southern GoTo pointed 12 h off (H1).
TEST(SouthSim, H1H2_SouthGotosLandWithTheCodeReference) { expectGotosLand(kSouthLat, codeHomeRef(false)); }

TEST(SouthSim, H3_NorthTrackingRoomAfterGoto) { expectTrackingRoom(kNorthLat, codeHomeRef(true)); }

// Failed before t02: the RALimitL/R swap (Mount.cpp:5224) kept the northern body window, but tracking turns the southern
// body the other way, so the 5 h side faced away from the tracking side.
TEST(SouthSim, H3_SouthTrackingRoomAfterGoto) { expectTrackingRoom(kSouthLat, trueHomeRef(kSouthLat)); }

// U1 (upstream, both hemispheres, a safety item): with tracked hours, a target whose moveRA and limit delta wrap on opposite
// sides of 12 h (north: hour angle between 6 h and 6 h + tracked hours;
// south, true reference: between -6 h and tracked hours - 6 h) gets a flip that turns the RA motor about 24 h:
// the pointing is right, the RA ring end is not respected (moveSteppersTo clamps only DEC). Fails today; not for t02.
TEST(SouthSim, U1_GotoAcrossTheTwelveHourWrapStaysInsideTheRing)
{
    for (double lat : {kNorthLat, kSouthLat})
    {
        Rig r{lat};
        r.trk = 1.5;
        const Fw f{wrap24(r.lst0 + trueHomeRef(lat))};
        const double ha = lat > 0 ? 6.5 : -5.5;
        const double ra = wrap24(r.lst() - ha);
        ASSERT_TRUE(wrapEdge(r, f, ra));
        gotoTarget(r, f, ra, lat > 0 ? 40 : -40);
        EXPECT_NEAR(0, angleDeg(r.tube(), r.target(ra, lat > 0 ? 40 : -40)), kTolDeg) << lat;
        EXPECT_LE(std::fabs(r.bodyH()), kPhysLimit) << lat;
    }
}

// ---- Sync ----

// A Sync takes the 12 h shift: after one, southern GoTos land even with the code's reference (why upstream users who
// sync never see H1).
TEST(SouthSim, Sync_SouthGotosLandAfterASync)
{
    Rig r{kSouthLat};
    r.offRa = std::lround(2.0f * kStepsPerRaDeg);
    r.offDec = std::lround(1.5f * kStepsPerDecDeg);
    r.dec = std::lround(20 * kStepsPerDecDeg);
    Fw f = codeHome(r);
    double ra, dec;
    r.pointing(ra, dec);
    syncTo(r, f, ra, dec);
    EXPECT_NEAR(0, angleDeg(r.target(modelRa(r, f), modelDec(r, f)), r.tube()), kTolDeg);
    for (double ha : {-9.5, -3.0, 0.5, 4.0, 8.5})
        for (double d : {-15.0, -50.0, -80.0})
        {
            Rig g = r;
            const double tra = wrap24(g.lst() - ha);
            gotoTarget(g, f, tra, d);
            EXPECT_NEAR(0, angleDeg(g.tube(), g.target(tra, d)), kTolDeg) << ha << " " << d;
        }
}

// ---- H4: the RA tracking limit ----

namespace {
// checkRALimit's delta against the simulated RA travel from home in the tracking direction; both DEC sides, the motor
// east and west of home, with and without tracked hours.
void expectRaLimitDelta(double lat)
{
    for (double motor : {-5.0, -1.0, 0.0, 2.0, 5.5})
        for (double trk : {0.0, 1.0})
            for (double decDeg : {30.0, -30.0})
            {
                Rig r{lat};
                r.trk = trk;
                r.ra = std::lround((motor - trk) * kSph);
                r.dec = std::lround(decDeg * kStepsPerDecDeg);
                EXPECT_NEAR(r.trackSense() * r.bodyH(), raLimitDelta(r, trueHome(r)), 1e-3)
                    << "motor " << motor << " trk " << trk << " dec " << decDeg;
            }
}
}  // namespace

TEST(SouthSim, H4_NorthRaLimitDelta) { expectRaLimitDelta(kNorthLat); }

// Failed before t02 on both DEC sides: the southern branch (Mount.cpp:5940) took 12 h off on the home side and not below
// it, against currentRA's own rule, so the delta was 12 h off everywhere.
TEST(SouthSim, H4_SouthRaLimitDelta) { expectRaLimitDelta(kSouthLat); }

// ---- H5: the RA ring ends of a step move ----

namespace {
// ends() at the same mechanical angle (body +-RA_PHYSICAL_LIMIT) in both hemispheres. 0.03 h covers the 14.959/15 scale.
void expectRingEnds(double lat, double trk)
{
    Rig r{lat};
    r.trk = trk;
    long east, west;
    ringEnds(r, east, west);
    r.ra = east;
    const double a = r.bodyH();
    r.ra = west;
    const double b = r.bodyH();
    EXPECT_NEAR(kPhysLimit, std::fmax(a, b), 0.03) << "trk " << trk;
    EXPECT_NEAR(-kPhysLimit, std::fmin(a, b), 0.03) << "trk " << trk;
}
}  // namespace

TEST(SouthSim, H5_NorthRingEnds)
{
    for (double trk : {0.0, 0.5, 2.0})
        expectRingEnds(kNorthLat, trk);
}

TEST(SouthSim, H5_SouthRingEndsUntracked) { expectRingEnds(kSouthLat, 0.0); }

// Failed before t02: in the south ends() shifted both ends by twice the tracked hours (its sign flipped the tracked hours
// too, but TRK turns the motor the same counter way in both hemispheres).
TEST(SouthSim, H5_SouthRingEndsTracked)
{
    for (double trk : {0.5, 2.0})
        expectRingEnds(kSouthLat, trk);
}

// ---- H6 and H7: the true-home stage ----

namespace {
// Home set 2 deg (RA) and 1.5 deg (DEC) off; Go home (counters 0) while tracking; :MXd +20 deg (the raw DEC counter,
// MeadeCommandProcessor.cpp:1338); the solve is the simulated pointing.
Rig decTurned(double lat)
{
    Rig r{lat};
    r.offRa = std::lround(2.0f * kStepsPerRaDeg);
    r.offDec = -std::lround(1.5f * kStepsPerDecDeg);
    r.trk = 0.2;
    r.ra = 0;
    r.dec = std::lround(20 * kStepsPerDecDeg);
    return r;
}
// The fix puts the counters on the simulated true home; after it the model reads the solve and a GoTo to the solve asks
// for the counters the mount already stands on.
void expectHomeFixFindsTheTrueHome(double lat, double zeroRef, bool checkResult)
{
    Rig r = decTurned(lat);
    double ra, dec;
    r.pointing(ra, dec);
    const core::HomeFixOut o = core::homeFix(homeFixIn(r, zeroRef, ra, dec));
    if (checkResult)
    {
        EXPECT_EQ(core::HomeFixResult::Done, o.result);
    }
    EXPECT_NEAR(r.ra + r.offRa, o.raSteps, 3);
    EXPECT_NEAR(r.dec + r.offDec, o.decSteps, 3);
    // Apply it (Mount::homeFromSolve, Mount.cpp:5069-5075): the counters move, the mount does not.
    r.offRa += r.ra - o.raSteps;
    r.offDec += r.dec - o.decSteps;
    r.ra = o.raSteps;
    r.dec = o.decSteps;
    const Fw f{o.zeroRaHours};
    EXPECT_NEAR(0, angleDeg(r.target(modelRa(r, f), modelDec(r, f)), r.tube()), kTolDeg);
    const core::SlewResult s = gotoSteps(r, f, ra, dec);
    EXPECT_NEAR(o.raSteps, s.targetRASteps, 3);
    EXPECT_NEAR(o.decSteps, s.targetDECSteps, 3);
}
}  // namespace

TEST(SouthSim, H6_NorthHomeFixFindsTheTrueHome) { expectHomeFixFindsTheTrueHome(kNorthLat, codeHomeRef(true), true); }

// The counters homeFix computes in the south are already right with the true reference; only its result is refused.
TEST(SouthSim, H6_SouthHomeFixCountersWithTheTrueReference)
{
    expectHomeFixFindsTheTrueHome(kSouthLat, trueHomeRef(kSouthLat), false);
}

// Failed before t02: Side (5), the !in.north refusal (core/HomeFix.cpp:51).
TEST(SouthSim, H6_SouthHomeFixDoneWithTheTrueReference)
{
    expectHomeFixFindsTheTrueHome(kSouthLat, trueHomeRef(kSouthLat), true);
}

// Failed before t02: Side, and with +6 h the RA correction was 12 h (Big).
TEST(SouthSim, H1H6_SouthHomeFixDoneWithTheCodeReference)
{
    expectHomeFixFindsTheTrueHome(kSouthLat, codeHomeRef(false), true);
}

// :MXd +20 deg from home turns the tube 20 deg off the visible pole, and a GoTo to where it points asks for DEC counter
// +20 deg (home side, axisDec > 0, as :XHS takes it) in both hemispheres.
TEST(SouthSim, H7_DecTurnLandsOnTheHomeSide)
{
    for (double lat : {kNorthLat, kSouthLat})
    {
        Rig r{lat};
        r.dec = std::lround(20 * kStepsPerDecDeg);
        EXPECT_NEAR(20, angleDeg(r.tube(), sky(0, lat > 0 ? 90 : -90, lat)), 1e-9) << lat;
        double ra, dec;
        r.pointing(ra, dec);
        EXPECT_NEAR(lat > 0 ? 70 : -70, dec, 1e-9) << lat;
        const float axis = wireAxis(r, dec);
        EXPECT_NEAR(20, r.north() ? axis : -axis, 1e-3) << lat;  // Mount.cpp:5202
    }
}

// ---- H8: the northern numbers (t02 must not change them) ----

// Literal northern values from the mirrors and the real core code (raLimitDelta and ringEnds call t02's core helpers) at
// lat 41, LST 3.25 h at home, the code's reference. Unchanged by t02.
TEST(SouthSim, H8_NorthernNumbersPinned)
{
    const Rig r{kNorthLat};
    const Fw f = codeHome(r);
    core::SlewResult s = gotoSteps(r, f, wrap24(r.lst() + 3.0), 50);  // home side
    EXPECT_EQ(39547, s.targetRASteps);
    EXPECT_EQ(80000, s.targetDECSteps);
    s = gotoSteps(r, f, wrap24(r.lst() - 2.0), 30);  // past the left limit: flipped
    EXPECT_EQ(-52730, s.targetRASteps);
    EXPECT_EQ(-120000, s.targetDECSteps);
    Rig t = r;
    t.trk = 0.5;
    s = gotoSteps(t, f, wrap24(t.lst() - 8.0), 60);  // past the right limit: flipped
    EXPECT_EQ(19773, s.targetRASteps);
    EXPECT_EQ(-60000, s.targetDECSteps);
    t.ra = s.targetRASteps;
    t.dec = s.targetDECSteps;
    EXPECT_NEAR(19.750057, modelRa(t, f), 1e-4);
    EXPECT_NEAR(60.0, modelDec(t, f), 1e-4);

    Rig a = r;
    a.trk = 1;
    a.ra = std::lround(-2 * kSph);
    a.dec = std::lround(30 * kStepsPerDecDeg);
    EXPECT_NEAR(-1.0, raLimitDelta(a, f), 1e-4);
    a.trk = 0;
    a.ra = std::lround(3 * kSph);
    a.dec = std::lround(-30 * kStepsPerDecDeg);
    EXPECT_NEAR(3.0, raLimitDelta(a, f), 1e-4);

    long east, west;
    t.ra = 0;
    ringEnds(t, east, west);
    EXPECT_EQ(-99139, east);
    EXPECT_EQ(85920, west);

    Rig h = decTurned(kNorthLat);
    double ra, dec;
    h.pointing(ra, dec);
    const core::HomeFixOut o = core::homeFix(homeFixIn(h, codeHomeRef(true), ra, dec));
    EXPECT_EQ(core::HomeFixResult::Done, o.result);
    EXPECT_EQ(1762, o.raSteps);
    EXPECT_EQ(37000, o.decSteps);
    EXPECT_NEAR(9.25, o.zeroRaHours, 1e-4);
    EXPECT_NEAR(1.999455, o.raShiftDeg, 1e-4);
    EXPECT_NEAR(-1.5, o.decShiftDeg, 1e-4);
}
