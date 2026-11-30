#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "core/Solve.hpp"
#include "core/Stack.hpp"

using namespace bridge;

namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double D2R = kPi / 180, R2D = 180 / kPi;
constexpr int kW = 2556, kH = 1920;
constexpr double kMask = 1100;

double angDiff(double a, double b)
{
    return std::fabs(std::fmod(a - b + 540.0, 360.0) - 180.0);
}

// ---- A synthetic sky: stars uniform on a cap, N(<m) per deg^2 = dens * 10^(0.4 (m - 12)) ----
std::vector<CatStar> sky(RaDec c, double radius, double dens, unsigned seed)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> U(0, 1);
    const double area = 2 * kPi * (1 - std::cos(radius * D2R)) * R2D * R2D;
    const int n       = static_cast<int>(area * dens);
    const double ca = std::cos(c.ra * D2R), sa = std::sin(c.ra * D2R), cd = std::cos(c.dec * D2R),
                 sd = std::sin(c.dec * D2R);
    std::vector<CatStar> out;
    for (int i = 0; i < n; ++i)
    {
        const double z = 1 - U(rng) * (1 - std::cos(radius * D2R)), ph = U(rng) * 2 * kPi, r = std::sqrt(1 - z * z);
        // Local (around the pole) -> rotate to c: local z axis to c.
        const double lx = r * std::cos(ph), ly = r * std::sin(ph), lz = z;
        // basis: c, east, north
        const double ex = -sa, ey = ca, ez = 0, nx = -sd * ca, ny = -sd * sa, nz = cd;
        const double vx = lz * cd * ca + lx * ex + ly * nx, vy = lz * cd * sa + lx * ey + ly * ny, vz = lz * sd + lx * ez + ly * nz;
        double m = 12 + 2.5 * std::log10(std::fmax(1e-9, U(rng)));
        if (m < 3)
            m = 3;
        double ra = std::atan2(vy, vx) * R2D;
        out.push_back({static_cast<float>(ra < 0 ? ra + 360 : ra), static_cast<float>(std::asin(vz) * R2D),
                       static_cast<float>(m)});
    }
    return out;
}

struct Truth
{
    RaDec centre;
    double scale;  // "/px
    double rot;    // deg
    int parity;
    double distortion = 0;  // fractional radial distortion at kMask
};

// Gnomonic projection (deg) about c.
bool project(RaDec c, RaDec p, double &xi, double &eta)
{
    const double a = p.ra * D2R, d = p.dec * D2R, a0 = c.ra * D2R, d0 = c.dec * D2R;
    const double cosc = std::sin(d0) * std::sin(d) + std::cos(d0) * std::cos(d) * std::cos(a - a0);
    if (cosc < 0.3)
        return false;
    xi  = std::cos(d) * std::sin(a - a0) / cosc * R2D;
    eta = (std::cos(d0) * std::sin(d) - std::sin(d0) * std::cos(d) * std::cos(a - a0)) / cosc * R2D;
    return true;
}

struct Px
{
    double x, y, mag;
};
// Catalog stars on the frame (inside the rectangle and the mask), magnitude kept.
std::vector<Px> render(const std::vector<CatStar> &cat, const Truth &t)
{
    const double phi = kPi / 2 - t.rot * D2R + t.parity * kPi / 2;
    const std::complex<double> a = std::polar(t.scale / 3600, phi);
    std::vector<Px> out;
    for (const CatStar &s : cat)
    {
        double xi, eta;
        if (!project(t.centre, {s.ra, s.dec}, xi, eta))
            continue;
        std::complex<double> z = std::complex<double>(xi, eta) / a;
        z *= 1 + t.distortion * std::norm(z) / (kMask * kMask);
        const double x = z.real(), y = t.parity * z.imag();
        if (std::fabs(x) < kW / 2.0 - 4 && std::fabs(y) < kH / 2.0 - 4 && x * x + y * y < kMask * kMask)
            out.push_back({x, y, s.mag});
    }
    return out;
}

struct Noise
{
    double magLimit = 11;
    double drop     = 0.15;  // fraction of detectable stars lost
    int extras      = 3;     // false detections
    double rankSigma = 0.3;  // mag scatter of the brightness rank (colour, saturation)
    double posSigma  = 0.7;  // px
};
std::vector<SolveStar> detect(const std::vector<Px> &px, const Noise &nz, unsigned seed)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> U(0, 1);
    std::normal_distribution<double> N(0, 1);
    struct D
    {
        double key;
        SolveStar s;
    };
    std::vector<D> d;
    for (const Px &p : px)
        if (p.mag <= nz.magLimit && U(rng) >= nz.drop)
            d.push_back({p.mag + nz.rankSigma * N(rng),
                         {static_cast<float>(p.x + nz.posSigma * N(rng)), static_cast<float>(p.y + nz.posSigma * N(rng))}});
    for (int i = 0; i < nz.extras; ++i)
    {
        const double r = kMask * std::sqrt(U(rng)), a = U(rng) * 2 * kPi;
        const double x = r * std::cos(a), y = std::fmax(-955.0, std::fmin(955.0, r * std::sin(a)));
        d.push_back({nz.magLimit - 3 * U(rng), {static_cast<float>(x), static_cast<float>(y)}});
    }
    std::sort(d.begin(), d.end(), [](const D &a, const D &b) { return a.key < b.key; });
    std::vector<SolveStar> out;
    for (size_t i = 0; i < d.size() && i < static_cast<size_t>(kSolveMaxImg); ++i)
        out.push_back(d[i].s);
    return out;
}

SolveParams params(int parity = 0)
{
    return SolveParams{0.7, 3.0, parity, 5.0, kMask, 6};
}

RaDec offset(RaDec c, double distDeg, double paDeg)
{
    const double d = distDeg * D2R, pa = paDeg * D2R, d0 = c.dec * D2R;
    const double dec = std::asin(std::sin(d0) * std::cos(d) + std::cos(d0) * std::sin(d) * std::cos(pa));
    const double ra  = c.ra * D2R + std::atan2(std::sin(pa) * std::sin(d) * std::cos(d0),
                                               std::cos(d) - std::sin(d0) * std::sin(dec));
    double r = std::fmod(ra * R2D, 360.0);
    return {r < 0 ? r + 360 : r, dec * R2D};
}
}  // namespace

// ---------------------------------------------------------------- sky math
TEST(SolveMath, JulianDate)
{
    double jd = 0;
    ASSERT_TRUE(solveJd("20000101T120000Z", jd));
    EXPECT_NEAR(jd, 2451545.0, 1e-9);
    ASSERT_TRUE(solveJd("20261130T200000Z", jd));
    EXPECT_NEAR(jd, 2461375.3333333335, 1e-7);
    EXPECT_FALSE(solveJd("2026-11-30T20:00", jd));
    EXPECT_FALSE(solveJd("20261330T200000Z", jd));
}

// Numbers from app/astro.js itself (run in a browser, 2026-11-30): precess and gmst.
TEST(SolveMath, PrecessionMatchesAstroJs)
{
    const double jd = 2461375.3333333335;  // 2026-11-30 20:00 UTC
    struct C
    {
        double ra, dec, jd, wra, wdec;
    } cases[] = {
        {279.23473, 38.78369, jd, 279.460735305, 38.808027192},
        {37.95456, 89.26411, jd, 46.812171888, 89.375092381},
        {359.9, -0.5, jd, 0.244857565, -0.350164500},
        {10.68, 41.27, 2440000.5, 10.247114678, 41.096941445},
        {41.054063, 49.22775, 2462088.69, 41.547214, 49.348483},  // Meeus 21.b (astro_check.html)
    };
    for (const C &c : cases)
    {
        const RaDec p = precessFromJ2000({c.ra, c.dec}, c.jd);
        EXPECT_LT(angDiff(p.ra, c.wra) * std::cos(c.wdec * D2R), 2e-6) << c.ra;
        EXPECT_NEAR(p.dec, c.wdec, 2e-6) << c.ra;
        const RaDec back = precessToJ2000(p, c.jd);
        EXPECT_LT(skySeparation(back, {c.ra, c.dec}), 1e-8) << c.ra;
    }
    EXPECT_NEAR(gmstDeg(jd), 9.702806279, 1e-6);
    EXPECT_NEAR(gmstDeg(2446895.5), 197.693195, 1e-5);  // Meeus 12.a
}

TEST(SolveMath, LxText)
{
    char b[16];
    fmtRaText(359.99875, b);  // 23:59:59.7 rounds and carries to 00:00:00 (astro.js fmtRa)
    EXPECT_STREQ(b, "00:00:00");
    fmtRaText(15.5, b);
    EXPECT_STREQ(b, "01:02:00");
    fmtDecText(-0.5, '*', b);
    EXPECT_STREQ(b, "-00*30:00");
    fmtDecText(89.99999, '*', b);
    EXPECT_STREQ(b, "+90*00:00");
    fmtDecText(-12.3456, ':', b);
    EXPECT_STREQ(b, "-12:20:44");
    char cmd[32];
    ASSERT_EQ(lxBuildSr(83.8221, cmd, sizeof(cmd)), 12u);
    EXPECT_STREQ(cmd, ":Sr05:35:17#");
    ASSERT_EQ(lxBuildSd(-5.3911, cmd, sizeof(cmd)), 13u);
    EXPECT_STREQ(cmd, ":Sd-05*23:28#");
    EXPECT_EQ(lxBuildSd(1, cmd, 8), 0u);

    double v = 0;
    ASSERT_TRUE(lxParseRa("05:35:17#", 9, v));
    EXPECT_NEAR(v, (5 + 35 / 60.0 + 17 / 3600.0) * 15, 1e-9);
    ASSERT_TRUE(lxParseRa("05:35.3#", 8, v));
    EXPECT_NEAR(v, (5 + 35.3 / 60.0) * 15, 1e-9);
    EXPECT_FALSE(lxParseRa("25:00:00#", 9, v));
    EXPECT_FALSE(lxParseRa("05:35:17x", 9, v));
    ASSERT_TRUE(lxParseDec("-05*23'28#", 10, v));
    EXPECT_NEAR(v, -(5 + 23 / 60.0 + 28 / 3600.0), 1e-9);
    ASSERT_TRUE(lxParseDec("+89*59#", 7, v));
    EXPECT_NEAR(v, 89 + 59 / 60.0, 1e-9);
    ASSERT_TRUE(lxParseDec("-00*30:00", 9, v));
    EXPECT_NEAR(v, -0.5, 1e-12);
    EXPECT_FALSE(lxParseDec("+91*00'00#", 10, v));

    ASSERT_TRUE(lxParseStepsPerDeg("r,1,1422.2,2|10,100,1000,10000,50000#", 37, v));
    EXPECT_NEAR(v, 1422.2, 1e-9);
    EXPECT_FALSE(lxParseStepsPerDeg("r,1,0.0,2|1#", 12, v));
    EXPECT_FALSE(lxParseStepsPerDeg("#", 1, v));
    int st = -1;
    ASSERT_TRUE(lxParseUiState("3,1,2,1,0,0,0,0,31,0,0,0#", 25, st));
    EXPECT_EQ(st, 3);
    EXPECT_FALSE(lxParseUiState("#", 1, st));
}

// ---------------------------------------------------------------- catalog file
namespace
{
void put32(std::vector<uint8_t> &b, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void putF(std::vector<uint8_t> &b, float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    put32(b, u);
}
// The same layout as tools/make_catalog.py (2 deg bands).
std::vector<uint8_t> catFile(std::vector<CatBand> &bands, uint32_t &tiles)
{
    tiles = 0;
    bands.clear();
    for (int b = 0; b < 90; ++b)
    {
        const double d0 = -90 + 2.0 * b, d1 = d0 + 2;
        const double edge = d0 * d1 > 0 ? std::fmin(std::fabs(d0), std::fabs(d1)) : 0;
        const uint32_t n = std::max(1, static_cast<int>(std::ceil(360 * std::cos(edge * D2R) / 2.0)));
        bands.push_back({tiles, n});
        tiles += n;
    }
    std::vector<uint8_t> f;
    const char magic[8] = {'O', 'A', 'E', 'S', 'T', 'A', 'R', '1'};
    f.insert(f.end(), magic, magic + 8);
    put32(f, 1);
    put32(f, 1);  // one star
    put32(f, 90);
    put32(f, tiles);
    putF(f, 2.0f);
    putF(f, 12.0f);
    f.resize(64, 0);
    for (const CatBand &b : bands)
    {
        put32(f, b.first);
        put32(f, b.cells);
    }
    return f;
}
}  // namespace

TEST(SolveCatalog, HeaderTilesAndDecode)
{
    std::vector<CatBand> bands;
    uint32_t tiles = 0;
    std::vector<uint8_t> f = catFile(bands, tiles);
    CatFile cf{};
    ASSERT_TRUE(catParseHeader(f.data(), f.size(), cf));
    EXPECT_EQ(cf.bands, 90u);
    EXPECT_EQ(cf.tiles, tiles);
    EXPECT_EQ(catStartsOffset(cf), 64u + 8 * 90);
    EXPECT_EQ(catStarsOffset(cf), 64u + 8 * 90 + 4 * (tiles + 1));
    std::vector<uint8_t> bad = f;
    bad[0] = 'X';
    EXPECT_FALSE(catParseHeader(bad.data(), bad.size(), cf));

    std::vector<CatTile> t(5000);
    // A cone at RA 0.5, Dec 10: wraps to the last RA cells, never repeats a tile.
    int n = catConeTiles(cf, bands.data(), {0.5, 10}, 3, t.data(), 5000);
    ASSERT_GT(n, 0);
    bool sawLast = false, sawFirst = false;
    for (int i = 0; i < n; ++i)
    {
        sawLast |= t[i].cell == bands[t[i].band].cells - 1;
        sawFirst |= t[i].cell == 0;
        for (int j = 0; j < i; ++j)
            EXPECT_NE(t[i].tile, t[j].tile);
    }
    EXPECT_TRUE(sawLast && sawFirst);
    // Near the pole every RA cell of the top bands.
    n = catConeTiles(cf, bands.data(), {123, 88.5}, 3, t.data(), 5000);
    int top = 0;
    for (int i = 0; i < n; ++i)
        top += t[i].band == 89;
    EXPECT_EQ(top, static_cast<int>(bands[89].cells));
    EXPECT_EQ(catConeTiles(cf, bands.data(), {0, 0}, 10, t.data(), 3), -1);

    // A star in band 50 (Dec 10..12), cell 3: x = half the cell, y = a quarter of the band, mag 9.5.
    const uint8_t rec[8] = {0xFF, 0x7F, 0xFF, 0x3F, 0x1C, 0x25, 0, 0};
    const CatTile tt{bands[50].first + 3, 50, 3};
    const CatStar s = catDecode(cf, bands.data(), tt, rec);
    const double w  = 360.0 / bands[50].cells;
    EXPECT_NEAR(s.ra, (3 + 0.5) * w, 1e-3);
    EXPECT_NEAR(s.dec, 10.5, 1e-3);
    EXPECT_NEAR(s.mag, 9.5, 1e-6);
}

TEST(SolveCatalog, BinnedStarsToPixels)
{
    const Star in[3] = {{319.0f, 239.5f, 10}, {0, 0, 9}, {600, 470, 8}};
    SolveStar out[3];
    ASSERT_EQ(solveStarsFromBinned(in, 3, kW, kH, 1100, out), 1);  // the corners are outside the mask
    EXPECT_NEAR(out[0].x, 0.0f, 1e-3);
    EXPECT_NEAR(out[0].y, 0.0f, 1e-3);
}

// ---------------------------------------------------------------- solver
namespace
{
struct Stats
{
    int ok = 0, wrong = 0, total = 0;
    double worstSec = 0, worstRot = 0, worstScale = 0, ms = 0;
};
void check(const SolveResult &r, const Truth &t, Stats &s)
{
    ++s.total;
    if (!r.ok)
        return;
    const double err = skySeparation(r.centre, t.centre) * 3600;
    const double rot = angDiff(r.rotDeg, t.rot);
    const double sc  = std::fabs(r.scale / t.scale - 1);
    if (err > 60 || r.parity != t.parity || rot > 1)
    {
        ++s.wrong;
        return;
    }
    ++s.ok;
    s.worstSec   = std::max(s.worstSec, err);
    s.worstRot   = std::max(s.worstRot, rot);
    s.worstScale = std::max(s.worstScale, sc);
}
}  // namespace

TEST(Solver, SyntheticFields)
{
    Stats s;
    int enough = 0, solvedEnough = 0;
    std::mt19937 rng(42);
    std::uniform_real_distribution<double> U(0, 1);
    for (int k = 0; k < 24; ++k)
    {
        const RaDec mount{U(rng) * 360, -60 + U(rng) * 140};
        const std::vector<CatStar> cat = sky(mount, 8, 35, 100 + k);
        Truth t{offset(mount, 4.5 * std::sqrt(U(rng)), U(rng) * 360), 0.8 + 2.1 * U(rng), U(rng) * 360,
                k % 2 ? -1 : 1, (k % 3) * 0.01};
        Noise nz;
        nz.magLimit = 10.5 + U(rng);
        const std::vector<SolveStar> img = detect(render(cat, t), nz, 7 + k);
        const auto t0 = std::chrono::steady_clock::now();
        const SolveResult r = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(),
                                         static_cast<int>(cat.size()), mount, params(), nullptr, nullptr);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        s.ms += ms;
        if (std::getenv("OAFE_SOLVE_VERBOSE"))
            std::printf("  case %d: %zu stars, true scale %.2f par %d dist %.3f -> %s err %.1f\" par %d scale %.3f rot "
                        "%.2f/%.2f matched %d rms %.1f hyp %ld tiles %ld %.0f ms\n",
                        k, img.size(), t.scale, t.parity, t.distortion, r.ok ? "ok" : "no",
                        r.ok ? skySeparation(r.centre, t.centre) * 3600 : 0.0, r.parity, r.scale, r.rotDeg, t.rot,
                        r.matched, r.rmsArcsec, r.hypotheses, r.tiles, ms);
        check(r, t, s);
        if (img.size() >= 8)
            ++enough, solvedEnough += r.ok && skySeparation(r.centre, t.centre) * 3600 < 60;
    }
    std::printf("solver synthetic: %d/%d solved (%d/%d with 8+ stars), %d wrong, worst %.1f\" %.3f deg %.4f scale, "
                "%.1f ms avg\n",
                s.ok, s.total, solvedEnough, enough, s.wrong, s.worstSec, s.worstRot, s.worstScale, s.ms / s.total);
    EXPECT_EQ(s.wrong, 0);
    EXPECT_GE(solvedEnough, enough - 2);  // 2 % distortion with 9-10 stars misses some (radial fit needs 8 pairs)
    EXPECT_LT(s.worstSec, 5);
    EXPECT_LT(s.worstRot, 0.1);
}

TEST(Solver, KnownScaleAndParityNarrowTheSearch)
{
    const RaDec mount{83.8, -5.4};
    const std::vector<CatStar> cat = sky(mount, 8, 35, 9);
    const Truth t{offset(mount, 2, 40), 1.42, 200, -1, 0.01};
    const std::vector<SolveStar> img = detect(render(cat, t), Noise{}, 3);
    SolveParams p = params(-1);
    p.scaleMin    = 1.42 / 1.08;
    p.scaleMax    = 1.42 * 1.08;
    const SolveResult a = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(), static_cast<int>(cat.size()),
                                     mount, p, nullptr, nullptr);
    ASSERT_TRUE(a.ok);
    EXPECT_LT(skySeparation(a.centre, t.centre) * 3600, 5);
    const SolveResult b = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(), static_cast<int>(cat.size()),
                                     mount, params(), nullptr, nullptr);
    ASSERT_TRUE(b.ok);
    EXPECT_LE(a.tiles, b.tiles);
}

TEST(Solver, WrapAndPole)
{
    for (const RaDec mount : {RaDec{0.2, 30}, RaDec{359.9, -10}, RaDec{40, 87.5}, RaDec{200, -86}})
    {
        const std::vector<CatStar> cat = sky(mount, 8, 60, 11);
        const Truth t{offset(mount, 1.5, 100), 1.4, 30, 1};
        const std::vector<SolveStar> img = detect(render(cat, t), Noise{}, 5);
        const SolveResult r = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(),
                                         static_cast<int>(cat.size()), mount, params(), nullptr, nullptr);
        ASSERT_TRUE(r.ok) << mount.ra << " " << mount.dec << ": " << img.size() << " stars, " << r.tiles << " patches";
        EXPECT_LT(skySeparation(r.centre, t.centre) * 3600, 5) << mount.ra << " " << mount.dec;
        EXPECT_LT(angDiff(r.rotDeg, 30), 0.1);
    }
}

TEST(Solver, FewStars)
{
    // A sparse field: 6-9 stars detected.
    int ok = 0, wrong = 0;
    for (int k = 0; k < 8; ++k)
    {
        const RaDec mount{190, 27};
        const std::vector<CatStar> cat = sky(mount, 8, 25, 200 + k);  // about the galactic pole
        const Truth t{offset(mount, 1, 45 * k), 1.4, 45.0 * k, 1};
        Noise nz;
        nz.magLimit = 11.5;
        nz.extras   = 1;
        std::vector<SolveStar> img = detect(render(cat, t), nz, 30 + k);
        if (img.size() > 9)
            img.resize(9);
        const SolveResult r = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(),
                                         static_cast<int>(cat.size()), mount, params(), nullptr, nullptr);
        if (r.ok)
            (skySeparation(r.centre, t.centre) * 3600 < 10 ? ok : wrong)++;
        if (std::getenv("OAFE_SOLVE_VERBOSE"))
            std::printf("  few %d: %zu stars, %s, matched %d\n", k, img.size(), r.ok ? "ok" : "no", r.matched);
    }
    std::printf("solver few stars (<= 9): %d/8 solved, %d wrong\n", ok, wrong);
    EXPECT_EQ(wrong, 0);
    EXPECT_GE(ok, 4);
}

// No true match: random star lists, and a hint outside the radius. Nothing may be accepted. OAFE_SOLVE_LONG=1 runs 12
// rounds (about 9.5 M tries; the gate's -O0 build runs 2).
TEST(Solver, NoFalsePositives)
{
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> U(0, 1);
    int accepted = 0;
    long hyps = 0;
    const int rounds = std::getenv("OAFE_SOLVE_LONG") ? 12 : 2;
    for (int k = 0; k < rounds; ++k)
    {
        const RaDec mount{U(rng) * 360, -60 + U(rng) * 140};
        const std::vector<CatStar> cat = sky(mount, 8, 60, 300 + k);
        std::vector<SolveStar> img;
        for (int i = 0; i < 40; ++i)
        {
            const double r = kMask * std::sqrt(U(rng)), a = U(rng) * 2 * kPi;
            img.push_back({static_cast<float>(r * std::cos(a)),
                           static_cast<float>(std::fmax(-955.0, std::fmin(955.0, r * std::sin(a))))});
        }
        SolveResult r = plateSolve(img.data(), 40, cat.data(), static_cast<int>(cat.size()), mount, params(),
                                   nullptr, nullptr);
        accepted += r.ok;
        hyps += r.hypotheses;
        // A real field, but 7 deg away from the hint with a 5 deg radius.
        const Truth t{offset(mount, 7, U(rng) * 360), 1.4, U(rng) * 360, k % 2 ? 1 : -1};
        const std::vector<SolveStar> real = detect(render(cat, t), Noise{}, 50 + k);
        r = plateSolve(real.data(), static_cast<int>(real.size()), cat.data(), static_cast<int>(cat.size()), mount,
                       params(), nullptr, nullptr);
        if (r.ok && skySeparation(r.centre, t.centre) * 3600 > 60)
            ++accepted;
        hyps += r.hypotheses;
    }
    std::printf("solver false-positive check: %d accepted of %d runs, %ld hypotheses tried\n", accepted, 2 * rounds,
                hyps);
    EXPECT_EQ(accepted, 0);
}

TEST(Solver, CancelStops)
{
    const RaDec mount{100, 20};
    const std::vector<CatStar> cat = sky(mount, 8, 35, 1);
    std::vector<SolveStar> img;
    for (int i = 0; i < 20; ++i)
        img.push_back({static_cast<float>((i * 7919) % 1700 - 850), static_cast<float>((i * i * 104729) % 1700 - 850) * 0.55f});
    int calls = 0;
    const SolveResult r = plateSolve(
        img.data(), 20, cat.data(), static_cast<int>(cat.size()), mount, params(),
        [](void *c) { return ++*static_cast<int *>(c) > 5; }, &calls);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(calls, 6);
}

// Pixels: an 8-bit BGGR-like frame (black 67 ADU, noise, Gaussian stars, hot pixels, vignetting), binned and
// searched by core/Stack exactly as on the board.
TEST(Solver, RenderedFrames)
{
    int ok = 0;
    for (int k = 0; k < 3; ++k)
    {
        const RaDec mount{k * 120.0 + 10, 20.0 + 15 * k};
        const std::vector<CatStar> cat = sky(mount, 8, 35, 400 + k);
        const Truth t{offset(mount, 2.5, 70.0 * k), 1.4, 33.0 + 100 * k, k == 1 ? -1 : 1, 0.01};
        std::vector<uint8_t> frame(static_cast<size_t>(kW) * kH);
        std::mt19937 rng(9 + k);
        std::normal_distribution<double> N(0, 1);
        const double sky0 = 67 + 6;
        std::vector<float> img(frame.size());
        for (int y = 0; y < kH; ++y)
            for (int x = 0; x < kW; ++x)
            {
                const double dx = x - (kW - 1) / 2.0, dy = y - (kH - 1) / 2.0;
                const bool in   = dx * dx + dy * dy < 1160.0 * 1160.0;
                img[static_cast<size_t>(y) * kW + x] = static_cast<float>(67 + (in ? 6 : 0) + 2.0 * N(rng));
            }
        (void)sky0;
        for (const Px &p : render(cat, t))
        {
            const double peak = 250 * std::pow(10.0, -0.4 * (p.mag - 9)) * (1 + 0.2 * N(rng));
            const double sg   = 1.8;
            const double cx = p.x + (kW - 1) / 2.0, cy = p.y + (kH - 1) / 2.0;
            for (int y = static_cast<int>(cy) - 8; y <= static_cast<int>(cy) + 8; ++y)
                for (int x = static_cast<int>(cx) - 8; x <= static_cast<int>(cx) + 8; ++x)
                    if (x >= 0 && y >= 0 && x < kW && y < kH)
                        img[static_cast<size_t>(y) * kW + x] += static_cast<float>(
                            peak * std::exp(-((x - cx) * (x - cx) + (y - cy) * (y - cy)) / (2 * sg * sg)));
        }
        for (size_t i = 0; i < img.size(); ++i)
            frame[i] = static_cast<uint8_t>(std::lround(std::fmin(255.0f, std::fmax(0.0f, img[i]))));
        for (int h = 0; h < 200; ++h)  // hot pixels
            frame[(static_cast<size_t>(rng()) % kH) * kW + rng() % kW] = 255;
        const int bw = kW / kStackBin, bh = kH / kStackBin;
        std::vector<uint16_t> bin(static_cast<size_t>(bw) * bh);
        for (int by = 0; by < bh; ++by)
            stackBinRow(frame.data() + static_cast<size_t>(by) * kStackBin * kW, kW, kW, bin.data() + by * bw);
        Star stars[kSolveMaxImg];
        const int ns = stackFindStars(bin.data(), bw, bh, stars, kSolveMaxImg);
        SolveStar ss[kSolveMaxImg];
        const int n = solveStarsFromBinned(stars, ns, kW, kH, static_cast<float>(kMask), ss);
        const SolveResult r = plateSolve(ss, n, cat.data(), static_cast<int>(cat.size()), mount, params(), nullptr,
                                         nullptr);
        const double err = r.ok ? skySeparation(r.centre, t.centre) * 3600 : -1;
        std::printf("rendered frame %d: %d stars found, %d in the mask, %s, %.1f\" off, rms %.1f\", %d matched\n", k,
                    ns, n, r.ok ? "solved" : "FAILED", err, r.rmsArcsec, r.matched);
        if (r.ok && err < 5 && r.parity == t.parity)
            ++ok;
    }
    EXPECT_EQ(ok, 3);
}

// The real catalog, when OAFE_CATALOG names a stars.bin: random fields at the faint limits a few seconds may reach.
TEST(Solver, RealCatalogBench)
{
    const char *path = std::getenv("OAFE_CATALOG");
    if (!path)
        GTEST_SKIP() << "OAFE_CATALOG not set";
    FILE *f = std::fopen(path, "rb");
    ASSERT_NE(f, nullptr);
    std::fseek(f, 0, SEEK_END);
    std::vector<uint8_t> data(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    ASSERT_EQ(std::fread(data.data(), 1, data.size(), f), data.size());
    std::fclose(f);
    CatFile cf{};
    ASSERT_TRUE(catParseHeader(data.data(), data.size(), cf));
    std::vector<CatBand> bands(cf.bands);
    for (uint32_t b = 0; b < cf.bands; ++b)
    {
        const uint8_t *p = data.data() + catBandsOffset() + 8 * b;
        bands[b]         = {p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24,
                            p[4] | p[5] << 8 | p[6] << 16 | static_cast<uint32_t>(p[7]) << 24};
    }
    auto start = [&](uint32_t t) {
        const uint8_t *p = data.data() + catStartsOffset(cf) + 4 * t;
        return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
    };
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> U(0, 1);
    for (double lim : {9.5, 10.5, 11.5})
    {
        Stats s, n2;
        int few = 0;
        double narrowMs = 0;
        long maxPatches = 0;
        for (int k = 0; k < 40; ++k)
        {
            const RaDec mount{U(rng) * 360, std::asin(-0.5 + 1.5 * U(rng)) * R2D};
            std::vector<CatTile> tiles(4000);
            const int nt = catConeTiles(cf, bands.data(), mount, 6.5, tiles.data(), 4000);
            ASSERT_GT(nt, 0);
            std::vector<CatStar> cat;
            for (int i = 0; i < nt; ++i)
                for (uint32_t j = start(tiles[i].tile); j < start(tiles[i].tile + 1); ++j)
                    cat.push_back(catDecode(cf, bands.data(), tiles[i], data.data() + catStarsOffset(cf) + 8 * j));
            const Truth t{offset(mount, 4 * std::sqrt(U(rng)), U(rng) * 360), 1.4, U(rng) * 360, 1, 0.01};
            Noise nz;
            nz.magLimit = lim;
            const std::vector<SolveStar> img = detect(render(cat, t), nz, k);
            few += img.size() < 8;
            const auto t0 = std::chrono::steady_clock::now();
            const SolveResult r = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(),
                                             static_cast<int>(cat.size()), mount, params(), nullptr, nullptr);
            s.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            check(r, t, s);
            // The same field with the scale and parity a good solve stored (hw/Solve's first try).
            SolveParams q = params(1);
            q.scaleMin    = 1.4 / 1.08;
            q.scaleMax    = 1.4 * 1.08;
            const auto t1 = std::chrono::steady_clock::now();
            const SolveResult r2 = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(),
                                              static_cast<int>(cat.size()), mount, q, nullptr, nullptr);
            narrowMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
            check(r2, t, n2);
            maxPatches = std::max(maxPatches, r2.ok ? 0L : r2.tiles);
        }
        std::printf("real catalog, detected to mag %.1f: %d/%d solved, %d wrong, %d fields under 8 stars, worst "
                    "%.1f\", %.0f ms avg; known scale: %d solved, %d wrong, %.0f ms avg, %ld patches on a miss\n",
                    lim, s.ok, s.total, s.wrong, few, s.worstSec, s.ms / s.total, n2.ok, n2.wrong,
                    narrowMs / s.total, maxPatches);
        EXPECT_EQ(s.wrong, 0);
        EXPECT_EQ(n2.wrong, 0);
    }
}

// ---------------------------------------------------------------- polar alignment
namespace
{
using M3 = double[3][3];
void axisFromAltAz(double alt, double az, double lat, double v[3])
{
    const double N = std::cos(alt * D2R) * std::cos(az * D2R), E = std::cos(alt * D2R) * std::sin(az * D2R),
                 Up = std::sin(alt * D2R), l = lat * D2R;
    v[0] = -N * std::sin(l) + Up * std::cos(l);
    v[1] = E;
    v[2] = N * std::cos(l) + Up * std::sin(l);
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
// What a plate solve reports for an Earth-fixed camera frame at sidereal time lst: centre (JNow) and rot.
void asSolve(const Orient &o, double lst, RaDec &c, double &rot)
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
    double ra = std::atan2(cv[1], cv[0]) * R2D;
    c         = {ra < 0 ? ra + 360 : ra, std::asin(cv[2]) * R2D};
    const double a = c.ra * D2R, d = c.dec * D2R;
    const double e[3] = {-std::sin(a), std::cos(a), 0}, n[3] = {-std::sin(d) * std::cos(a), -std::sin(d) * std::sin(a),
                                                               std::cos(d)};
    rot = std::atan2(uv[0] * e[0] + uv[1] * e[1] + uv[2] * e[2], uv[0] * n[0] + uv[1] * n[1] + uv[2] * n[2]) * R2D;
}
}  // namespace

TEST(Polar, AxisFromTwoSolves)
{
    for (const double lat : {41.0, -33.9})
    {
        const double poleAz = lat > 0 ? 0 : 180;
        for (const auto &e : {std::pair<double, double>{30, -20}, {-75, 50}, {5, 0}})
        {
            const double altErr = e.first / 60, azErr = e.second / 60;  // deg
            const double alt = std::fabs(lat) + altErr;
            double A[3];
            axisFromAltAz(alt, poleAz + azErr / std::cos(alt * D2R), lat, A);
            // Camera somewhere near the pole region; RA turns 60 deg between the frames, 7 min of sidereal time pass.
            const Orient o0 = solveOrient({250, 70}, 15, 100);
            M3 r;
            rotAbout(A, 60, r);
            const Orient o1 = mul(r, o0);
            RaDec c0, c1;
            double r0, r1;
            asSolve(o0, 100, c0, r0);
            asSolve(o1, 101.75, c1, r1);
            double axis[3], ang = 0;
            ASSERT_TRUE(polarAxis(solveOrient(c0, r0, 100), solveOrient(c1, r1, 101.75), lat, axis, ang));
            EXPECT_NEAR(ang, 60, 1e-6);
            const PolarError pe = polarError(axis, lat);
            EXPECT_NEAR(pe.alt, e.first, 0.05) << lat;
            EXPECT_NEAR(pe.az, e.second, 0.05) << lat;
            // The knobs move the mount: the axis follows the frame (a rotation about a horizontal axis).
            double h[3];
            axisFromAltAz(0, 90, lat, h);  // east-west horizontal axis: tilts the polar axis in altitude
            M3 adj;
            rotAbout(h, -altErr * (lat > 0 ? 1 : -1), adj);
            const Orient o2 = mul(adj, o1);
            RaDec c2;
            double r2;
            asSolve(o2, 103, c2, r2);
            polarFollow(solveOrient(c1, r1, 101.75), solveOrient(c2, r2, 103), axis);
            const PolarError pf = polarError(axis, lat);
            EXPECT_NEAR(pf.alt, 0, 0.5) << lat;
        }
    }
    double axis[3], ang;
    const Orient o = solveOrient({10, 20}, 0, 0);
    EXPECT_FALSE(polarAxis(o, o, 40, axis, ang));
}

// ---------------------------------------------------------------- API bodies
namespace
{
SolvePost vpost(const std::string &b, SolveRequest &q)
{
    return solvePostVerdict(b.data(), b.size(), 5, q);
}
}  // namespace

TEST(SolveApi, Bodies)
{
    SolveRequest q{};
    ASSERT_EQ(vpost(R"({"exp":2,"gain":4,"radius":3,"time":"20261130T200000Z"})", q), SolvePost::Start);
    EXPECT_DOUBLE_EQ(q.exp, 2);
    EXPECT_EQ(q.gain, 4);
    EXPECT_DOUBLE_EQ(q.radius, 3);
    EXPECT_FALSE(q.hasHint);
    ASSERT_EQ(vpost(R"({"exp":1.5})", q), SolvePost::Start);
    EXPECT_EQ(q.gain, 1);
    EXPECT_DOUBLE_EQ(q.radius, 5);
    ASSERT_EQ(vpost(R"({"exp":1,"ra":83.8,"dec":-5.4})", q), SolvePost::Start);
    EXPECT_TRUE(q.hasHint);
    EXPECT_EQ(vpost(R"({"exp":1,"ra":83.8})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":1,"radius":20})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":0})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":1,"gain":17})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":1,"time":"bad"})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"gain":2})", q), SolvePost::BadRequest);
    ASSERT_EQ(vpost(R"({"source":"session","radius":4})", q), SolvePost::Session);
    EXPECT_EQ(vpost(R"({"source":"session","exp":1})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"source":"file"})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"sync":true})", q), SolvePost::Sync);
    EXPECT_EQ(vpost(R"({"stop":true})", q), SolvePost::Stop);
    EXPECT_EQ(vpost(R"({"stop":true,"exp":1})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"sync":false})", q), SolvePost::BadRequest);
    ASSERT_EQ(vpost(R"({"polar":true,"exp":2,"lat":41,"lon":29,"time":"20261130T200000Z"})", q), SolvePost::Polar);
    EXPECT_DOUBLE_EQ(q.angle, 60);
    EXPECT_TRUE(q.hasSite);
    ASSERT_EQ(vpost(R"({"polar":true,"exp":2,"lat":41,"lon":29,"time":"20261130T200000Z","angle":-45})", q),
              SolvePost::Polar);
    EXPECT_DOUBLE_EQ(q.angle, -45);
    EXPECT_EQ(vpost(R"({"polar":true,"exp":2,"lat":41,"lon":29,"time":"20261130T200000Z","angle":5})", q),
              SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"polar":true,"exp":2,"lat":41,"lon":29})", q), SolvePost::BadRequest);  // no time
    EXPECT_EQ(vpost(R"({"polar":true,"exp":2,"time":"20261130T200000Z"})", q), SolvePost::BadRequest);  // no site
    ASSERT_EQ(vpost(R"({"polar":true,"refresh":true,"exp":2,"lat":41,"lon":29,"time":"20261130T200000Z"})", q),
              SolvePost::PolarAgain);
    EXPECT_EQ(vpost(R"({"exp":2,"refresh":true})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":2,)", q), SolvePost::BadRequest);
}

TEST(SolveApi, StatusJson)
{
    SolveStatus s{};
    s.state = SolveState::Idle;
    char out[600];
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"idle","stars":0,"sync":"idle"})");
    s.state    = SolveState::Done;
    s.solved   = true;
    s.now      = {83.82208, -5.39111};
    s.rot      = 12.345;
    s.scale    = 1.4123;
    s.stars    = 31;
    s.matched  = 17;
    s.rms      = 1.234;
    s.hasMount = true;
    s.dRa      = -12.5;
    s.dDec     = 3.25;
    s.seconds  = 2.25;
    s.sync     = SyncState::Ok;
    s.polar    = true;
    s.polarStep  = 4;
    s.polarKnown = true;
    s.polarAlt   = 12.34;
    s.polarAz    = -5.5;
    s.polarAngle = 60.04;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"done","stars":31,"ra":"05:35:17","dec":"-05:23:28","raDeg":83.82208,)"
                      R"("decDeg":-5.39111,"rot":12.35,"scale":1.4123,"mirror":false,"matched":17,"rms":1.23,)"
                      R"("seconds":2.2,"dRa":-12.50,"dDec":3.25,"sync":"ok","polar":"done","polarAlt":12.3,)"
                      R"("polarAz":-5.5,"polarAngle":60.0,"polarRun":0,"altDone":false})");
    s.sync      = SyncState::Failed;
    s.syncError = "moved";
    s.polarRun  = 3;
    s.altDone   = true;
    s.solved    = false;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"done","stars":31,"sync":"failed","syncError":"moved","polar":"done",)"
                      R"("polarAlt":12.3,"polarAz":-5.5,"polarAngle":60.0,"polarRun":3,"altDone":true})");
    s.sync      = SyncState::Ok;
    s.syncError = nullptr;
    s.state = SolveState::Failed;
    s.error = "nomatch";
    s.solved = false;
    s.polar  = false;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"failed","error":"nomatch","stars":31,"sync":"ok"})");
    EXPECT_FALSE(solveStatusJson(s, out, 20));
}

// ---------------------------------------------------------------- the solver's LX200 commands
// A STOP between two steps of a polar run (after :XCA0#, before :MXr) must never let the move out.
TEST(SolveLinkTest, StopBetweenStepsSendsNoMove)
{
    SolveLink l;
    char out[32];
    ASSERT_TRUE(l.want(":XCA0#"));
    ASSERT_EQ(l.take(out, sizeof(out)), 6u);
    l.reply("r,1,1422.2,2|10#", 16);
    EXPECT_EQ(l.state(), SolveLink::State::Replied);
    l.release();
    l.stop();                         // STOP arrives here
    EXPECT_FALSE(l.want(":MXr85332#"));  // refused
    EXPECT_EQ(l.take(out, sizeof(out)), 0u);
    ASSERT_TRUE(l.want(":Q#"));       // a STOP still goes out
    EXPECT_EQ(l.take(out, sizeof(out)), 3u);
    l.clearStop();
    EXPECT_TRUE(l.want(":GR#"));
}

// A STOP after the move was queued but before the loop took it: dropped, the waiting task ends at once (Lost).
TEST(SolveLinkTest, StopDropsAQueuedMove)
{
    SolveLink l;
    char out[32];
    ASSERT_TRUE(l.want(":MXr100#"));
    l.stop();
    EXPECT_EQ(l.state(), SolveLink::State::Lost);
    EXPECT_EQ(l.take(out, sizeof(out)), 0u);
    // Sent before the STOP: its reply still lands, a late one after release is dropped.
    l.clearStop();
    ASSERT_TRUE(l.want(":GD#"));
    ASSERT_EQ(l.take(out, sizeof(out)), 4u);
    l.lost();
    EXPECT_EQ(l.state(), SolveLink::State::Lost);
    l.release();
    l.reply("+10*00'00#", 10);
    EXPECT_EQ(l.state(), SolveLink::State::Free);
}

// The polar frames are of date: a J2000 solve's angle precessed with the centre. Check against a frame built of date.
TEST(Polar, RotationOfDate)
{
    double jd = 0;
    ASSERT_TRUE(solveJd("20261130T200000Z", jd));
    for (const RaDec c : {RaDec{37.95, 89.26}, RaDec{279.2, 38.8}, RaDec{120, -60}, RaDec{0.5, 85}})
        for (const double rotNow : {0.0, 77.0, 200.0, 333.0})
        {
            // Of date -> J2000 as a solve would report it (centre, and a point along the up direction).
            const RaDec up = offset(c, 0.05, rotNow);
            const RaDec cJ = precessToJ2000(c, jd), uJ = precessToJ2000(up, jd);
            double xi, eta;
            ASSERT_TRUE(project(cJ, uJ, xi, eta));
            const double rotJ = std::atan2(xi, eta) * R2D;
            EXPECT_LT(angDiff(rotOfDate(cJ, rotJ, jd), rotNow), 0.5 / 60) << c.ra << " " << c.dec << " " << rotNow;
        }
}

// Small random star lists (minMatch is the binding rule there) against a dense catalog, whole range and stored scale.
TEST(Solver, NoFalsePositivesFewStars)
{
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> U(0, 1);
    int accepted = 0;
    long hyps    = 0;
    const int rounds = std::getenv("OAFE_SOLVE_LONG") ? 6 : 1;
    for (int k = 0; k < rounds; ++k)
        for (const int n : {8, 12, 16, 20})
        {
            const RaDec mount{U(rng) * 360, -60 + U(rng) * 140};
            const std::vector<CatStar> cat = sky(mount, 8, 100, 500 + 10 * k + n);
            std::vector<SolveStar> img;
            for (int i = 0; i < n; ++i)
            {
                const double r = kMask * std::sqrt(U(rng)), a = U(rng) * 2 * kPi;
                img.push_back({static_cast<float>(r * std::cos(a)),
                               static_cast<float>(std::fmax(-955.0, std::fmin(955.0, r * std::sin(a))))});
            }
            SolveParams narrow = params(1);
            narrow.scaleMin    = 1.4 / 1.08;
            narrow.scaleMax    = 1.4 * 1.08;
            for (const SolveParams &p : {params(), narrow})
            {
                const SolveResult r = plateSolve(img.data(), n, cat.data(), static_cast<int>(cat.size()), mount, p,
                                                 nullptr, nullptr);
                accepted += r.ok;
                hyps += r.hypotheses;
            }
        }
    std::printf("solver false-positive check, 8-20 stars: %d accepted, %ld hypotheses tried\n", accepted, hyps);
    EXPECT_EQ(accepted, 0);
}

// ---------------------------------------------------------------- the polar RA turn against the RA limits
TEST(PolarLimit, ParsesTheMountStatusAndTrackingSpeed)
{
    long ra = 0, trk = 0;
    const char *gx = "Tracking,--T---,-42667,1200,86164,053517,-052328,0,#";
    ASSERT_TRUE(lxParseGx(gx, std::strlen(gx), ra, trk));
    EXPECT_EQ(ra, -42667);
    EXPECT_EQ(trk, 86164);
    const char *gx2 = "SlewToTarget,RD----,123456789,-5,0,000000,+000000,,#";
    ASSERT_TRUE(lxParseGx(gx2, std::strlen(gx2), ra, trk));
    EXPECT_EQ(ra, 123456789);
    EXPECT_EQ(trk, 0);
    EXPECT_FALSE(lxParseGx("Idle,------,12,34#", std::strlen("Idle,------,12,34#"), ra, trk));       // too few fields
    EXPECT_FALSE(lxParseGx("Idle,------,x,1,2,3,4,5,#", std::strlen("Idle,------,x,1,2,3,4,5,#"), ra, trk));  // not a number
    EXPECT_FALSE(lxParseGx("Idle,------,1,1,2,3,4,5,", std::strlen("Idle,------,1,1,2,3,4,5,"), ra, trk));   // no '#'
    double v = -1;
    ASSERT_TRUE(lxParseTrackingSpeed("23.9345678#", std::strlen("23.9345678#"), v));
    EXPECT_NEAR(v, 23.9345678, 1e-9);
    ASSERT_TRUE(lxParseTrackingSpeed("0.0000000#", std::strlen("0.0000000#"), v));
    EXPECT_EQ(v, 0);
    EXPECT_FALSE(lxParseTrackingSpeed("#", std::strlen("#"), v));
    EXPECT_FALSE(lxParseTrackingSpeed("-1.0#", std::strlen("-1.0#"), v));
    EXPECT_FALSE(lxParseTrackingSpeed("12.5", std::strlen("12.5"), v));
}

TEST(PolarLimit, AxisHoursAsTheFirmwareCountsThem)
{
    const double spd = 1422.2;  // RA steps per degree
    // The firmware's own east limit target (Mount.cpp startSlewing: -sign * spd * 15 * (7 + tracked)) is -7 h.
    const double trkSpeed = 10.0;                      // steps/s
    const long trk        = static_cast<long>(3600 * trkSpeed * 1.5);  // 1.5 h tracked
    EXPECT_NEAR(raAxisHours(-std::lround(spd * 15 * (7 + 1.5)), spd, trk, trkSpeed, 41), -7, 1e-3);
    EXPECT_NEAR(raAxisHours(std::lround(spd * 15 * (7 - 1.5)), spd, trk, trkSpeed, 41), 7, 1e-3);    // west limit
    EXPECT_NEAR(raAxisHours(std::lround(spd * 15 * (7 + 1.5)), spd, trk, trkSpeed, -33), -7, 1e-3);  // south: mirrored
    EXPECT_NEAR(raAxisHours(0, spd, 12345, 0, 41), 0, 1e-12);  // no tracking speed: tracked hours unknown, 0
}

TEST(PolarLimit, TurnsTheOtherWayOrRefusesNearTheLimit)
{
    double use = 0;
    EXPECT_TRUE(polarTurnFits(0, 60, 41, 6.5, use));  // at home: 4 h either way
    EXPECT_DOUBLE_EQ(use, 60);
    EXPECT_TRUE(polarTurnFits(4, 60, 41, 6.5, use));  // +60 deg would end at 8 h: the other way, to 0 h
    EXPECT_DOUBLE_EQ(use, -60);
    EXPECT_TRUE(polarTurnFits(4, -60, 41, 6.5, use));
    EXPECT_DOUBLE_EQ(use, -60);
    EXPECT_TRUE(polarTurnFits(4, 60, -33, 6.5, use));  // south: steps up turn the axis the other way
    EXPECT_DOUBLE_EQ(use, 60);
    EXPECT_TRUE(polarTurnFits(-6, 90, 41, 6.5, use));  // 6 h toward home: to 0 h
    EXPECT_DOUBLE_EQ(use, 90);
    EXPECT_FALSE(polarTurnFits(1, 90, 41, 4.5, use));  // 7 h or -5 h: both past 4.5 h
    EXPECT_FALSE(polarTurnFits(9, 15, 41, 6.5, use));  // already past it (an unhomed mount): no turn at all
    EXPECT_FALSE(polarTurnFits(std::nan(""), 15, 41, 6.5, use));
}

// ---------------------------------------------------------------- a stale solve is never synced to
TEST(SyncCheck, MountMovedSinceTheSolve)
{
    const RaDec at{83.8, -5.4};
    EXPECT_FALSE(syncMountMoved(at, at, 30, 5));                   // tracking: the same RA
    EXPECT_FALSE(syncMountMoved(at, {83.8 + 0.1253, -5.4}, 30, 5));  // tracking off: RA follows the sky (15"/s)
    EXPECT_TRUE(syncMountMoved(at, {83.8 + 0.2, -5.4}, 0, 5));     // 12' in RA
    EXPECT_TRUE(syncMountMoved(at, {83.8, -5.3}, 0, 5));           // 6' in Dec
    EXPECT_FALSE(syncMountMoved(at, {83.8, -5.35}, 0, 5));         // 3': within
    EXPECT_FALSE(syncMountMoved({359.99, 10}, {0.01, 10}, 0, 5));  // across 0 h
    EXPECT_TRUE(syncMountMoved(at, {std::nan(""), -5.4}, 0, 5));
}

// ---------------------------------------------------------------- Correct ALT once per polar result
TEST(PolarAlt, OncePerResult)
{
    EXPECT_STREQ(polarAltVerdict(false, 0, false, 0), "nopolar");
    EXPECT_EQ(polarAltVerdict(true, 2, false, 2), nullptr);
    EXPECT_STREQ(polarAltVerdict(true, 2, true, 2), "altused");   // sent already
    EXPECT_STREQ(polarAltVerdict(true, 3, false, 2), "altused");  // the phone saw an older result
    char out[24];
    ASSERT_GT(lxBuildMal(12.34, 120, out, sizeof(out)), 0u);
    EXPECT_STREQ(out, ":MAL-12.3#");  // too high: lower
    lxBuildMal(-300, 120, out, sizeof(out));
    EXPECT_STREQ(out, ":MAL120.0#");  // clamped
    EXPECT_EQ(lxBuildMal(1, 120, out, 6), 0u);
    SolveRequest q{};
    ASSERT_EQ(vpost(R"({"alt":true,"run":4})", q), SolvePost::Alt);
    EXPECT_EQ(q.run, 4);
    EXPECT_EQ(vpost(R"({"alt":true})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"run":4})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"alt":false,"run":4})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"alt":true,"run":-1})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"alt":true,"run":4,"sync":true})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"alt":true,"run":4,"exp":1})", q), SolvePost::BadRequest);
}

// The RA turn's halt is one :Q#: a panel Stop or a timeout during the turn owes exactly one, and the bridge's own :Q#
// coming back as a STOP (Arbiter::stops -> stop()) owes none, so the loop never writes :Q# after :Q#.
TEST(SolveLinkTest, TurnHaltIsOneShot)
{
    SolveLink l;
    EXPECT_FALSE(l.takeHalt());
    l.turnStarted();
    l.stop();  // panel Stop during the turn
    EXPECT_TRUE(l.takeHalt());
    EXPECT_FALSE(l.takeHalt());
    l.stop();  // the bridge's own :Q# seen as a STOP
    l.haltTurn();  // and the task's own halt on its way out
    EXPECT_FALSE(l.takeHalt());

    l.clearStop();  // a new run: a timeout halts once
    l.turnStarted();
    l.haltTurn();
    l.stop();
    EXPECT_TRUE(l.takeHalt());
    EXPECT_FALSE(l.takeHalt());

    l.clearStop();  // a turn that ended normally owes nothing
    l.turnStarted();
    l.turnEnded();
    l.stop();
    EXPECT_FALSE(l.takeHalt());
    l.stop();  // no turn at all
    EXPECT_FALSE(l.takeHalt());
}
