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

#include "core/Lease.hpp"
#include "core/Solve.hpp"
#include "core/Stack.hpp"

using namespace iris;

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
    const char magic[8] = {'O', 'A', 'C', 'S', 'T', 'A', 'R', '1'};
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
    EXPECT_NEAR(s.bv, 0.0, 1e-6);
    // BT-VT (bytes 6-7, mmag): 0.651 mag; -32768 = unknown, and -32767 in a file made before m29.
    const uint8_t rec2[8] = {0xFF, 0x7F, 0xFF, 0x3F, 0x1C, 0x25, 0x8B, 0x02};
    EXPECT_NEAR(catDecode(cf, bands.data(), tt, rec2).bv, 0.651, 1e-6);
    const uint8_t rec3[8] = {0xFF, 0x7F, 0xFF, 0x3F, 0x1C, 0x25, 0x00, 0x80};
    EXPECT_TRUE(std::isnan(catDecode(cf, bands.data(), tt, rec3).bv));
    const uint8_t rec4[8] = {0xFF, 0x7F, 0xFF, 0x3F, 0x1C, 0x25, 0x01, 0x80};
    EXPECT_TRUE(std::isnan(catDecode(cf, bands.data(), tt, rec4).bv));
}

TEST(SolveCatalog, BinnedStarsToPixels)
{
    const Star in[3] = {{319.0f, 239.5f, 10}, {0, 0, 9}, {600, 470, 8}};
    SolveStar out[3];
    ASSERT_EQ(solveStarsFromBinned(in, 3, kW, kH, 1100, out), 1);  // the corners are outside the mask
    EXPECT_NEAR(out[0].x, 0.0f, 1e-3);
    EXPECT_NEAR(out[0].y, 0.0f, 1e-3);
    // A binned session's stars: star image 640x474, sensor px 2560x1896; cell (320, 237) is the centre to half a cell.
    const Star mid{320.0f, 237.0f, 10};
    ASSERT_EQ(solveStarsFromBinned(&mid, 1, 2560, 1896, 1100, out), 1);
    EXPECT_NEAR(out[0].x, 0.0f, kStackBin / 2.0f);
    EXPECT_NEAR(out[0].y, 0.0f, kStackBin / 2.0f);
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

// The sky meter maps a solve's pixels back to the binned session's star image (= its luminance cells).
TEST(SolveCatalog, PixelsToBinnedRoundTrip)
{
    const Star in[2] = {{320.0f, 237.0f, 10}, {101.25f, 400.5f, 9}};
    SolveStar out[2];
    ASSERT_EQ(solveStarsFromBinned(in, 2, 2560, 1896, 1e6f, out), 2);
    for (int i = 0; i < 2; ++i)
    {
        float bx = 0, by = 0;
        solveBinnedOf(out[i].x, out[i].y, 2560, 1896, bx, by);
        EXPECT_NEAR(bx, in[i].x, 1e-4);
        EXPECT_NEAR(by, in[i].y, 1e-4);
    }
}

TEST(Solver, PairsBounded)
{
    const RaDec mount{83.8, -5.4};
    const std::vector<CatStar> cat = sky(mount, 8, 35, 9);
    const Truth t{offset(mount, 2, 40), 1.42, 200, -1, 0};
    const std::vector<SolveStar> img = detect(render(cat, t), Noise{}, 3);
    SolvePair pairs[kMaxPhotPairs + 1];
    for (SolvePair &p : pairs)
        p = {0, 0, -1};
    const SolveResult r = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(), static_cast<int>(cat.size()),
                                     mount, params(), nullptr, nullptr, pairs, kMaxPhotPairs);
    ASSERT_TRUE(r.ok);
    ASSERT_LE(r.matched, kMaxPhotPairs);  // a pair per image star at most
    EXPECT_EQ(pairs[kMaxPhotPairs].cat, -1);
    for (int i = 0; i < r.matched; ++i)
    {
        ASSERT_GE(pairs[i].cat, 0);
        ASSERT_LT(pairs[i].cat, static_cast<int>(cat.size()));
        // The catalog star of each pair, projected by the solution, lands on its image star (the detector's 0.7 px
        // scatter, no distortion in this field): the projection the photometry measures at.
        double x = 0, y = 0;
        ASSERT_TRUE(solvePixelOf(r.centre, r.rotDeg, r.scale, r.parity, {cat[pairs[i].cat].ra, cat[pairs[i].cat].dec}, x,
                                 y));
        EXPECT_LT(std::hypot(x - pairs[i].x, y - pairs[i].y), 4.0) << i;
    }
    // A smaller cap: only that many written.
    SolvePair few[3] = {{0, 0, -1}, {0, 0, -1}, {0, 0, -1}};
    const SolveResult r2 = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(),
                                      static_cast<int>(cat.size()), mount, params(), nullptr, nullptr, few, 2);
    ASSERT_TRUE(r2.ok);
    EXPECT_GE(few[1].cat, 0);
    EXPECT_EQ(few[2].cat, -1);
}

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
        if (std::getenv("OAC_SOLVE_VERBOSE"))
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

TEST(Solver, PixelOfASkyPoint)
{
    // The model the synthetic frames are rendered with, both parities, several rotations.
    const RaDec c{83.8, -5.4};
    const std::vector<CatStar> cat = sky(c, 1.2, 60, 21);
    for (const int par : {1, -1})
        for (const double rot : {0.0, 33.0, 181.5, 300.0})
        {
            const Truth t{c, 1.42, rot, par};
            int n = 0;
            for (const CatStar &s : cat)
            {
                double xi, eta;
                if (!project(c, {s.ra, s.dec}, xi, eta))
                    continue;
                const std::complex<double> z =
                    std::complex<double>(xi, eta) / std::polar(t.scale / 3600, kPi / 2 - rot * D2R + par * kPi / 2);
                double x = 0, y = 0;
                ASSERT_TRUE(solvePixelOf(c, rot, t.scale, par, {s.ra, s.dec}, x, y));
                EXPECT_NEAR(x, z.real(), 1e-3);
                EXPECT_NEAR(y, par * z.imag(), 1e-3);
                ++n;
            }
            EXPECT_GT(n, 50);
        }
    // Through a real solve: a catalog star lands where the frame shows it.
    const Truth t{offset(c, 0.4, 70), 1.42, 47, -1};
    const std::vector<Px> px = render(cat, t);
    const std::vector<SolveStar> img = detect(px, Noise{}, 9);
    const SolveResult r = plateSolve(img.data(), static_cast<int>(img.size()), cat.data(), static_cast<int>(cat.size()), c,
                                     params(), nullptr, nullptr);
    ASSERT_TRUE(r.ok);
    int checked = 0;
    for (const CatStar &s : cat)
    {
        double xi, eta;
        if (!project(t.centre, {s.ra, s.dec}, xi, eta))
            continue;
        const std::complex<double> z = std::complex<double>(xi, eta) / std::polar(t.scale / 3600, kPi / 2 - t.rot * D2R + t.parity * kPi / 2);
        const double tx = z.real(), ty = t.parity * z.imag();
        if (std::fabs(tx) > kW / 2.0 || std::fabs(ty) > kH / 2.0)
            continue;
        double x = 0, y = 0;
        ASSERT_TRUE(solvePixelOf(r.centre, r.rotDeg, r.scale, r.parity, {s.ra, s.dec}, x, y));
        EXPECT_LT(std::hypot(x - tx, y - ty), 3.0) << s.ra << " " << s.dec;
        ++checked;
    }
    EXPECT_GT(checked, 20);
    double x, y;
    EXPECT_FALSE(solvePixelOf(c, 0, 0, 1, c, x, y));                        // no scale
    EXPECT_FALSE(solvePixelOf(c, 0, 1.4, 1, {c.ra + 180, -c.dec}, x, y));  // the other side of the sky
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
        if (std::getenv("OAC_SOLVE_VERBOSE"))
            std::printf("  few %d: %zu stars, %s, matched %d\n", k, img.size(), r.ok ? "ok" : "no", r.matched);
    }
    std::printf("solver few stars (<= 9): %d/8 solved, %d wrong\n", ok, wrong);
    EXPECT_EQ(wrong, 0);
    EXPECT_GE(ok, 4);
}

// No true match: random star lists, and a hint outside the radius. Nothing may be accepted. OAC_SOLVE_LONG=1 runs 12
// rounds (about 9.5 M tries; the gate's -O0 build runs 2).
TEST(Solver, NoFalsePositives)
{
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> U(0, 1);
    int accepted = 0;
    long hyps = 0;
    const int rounds = std::getenv("OAC_SOLVE_LONG") ? 12 : 2;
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

// The real catalog, when OAC_CATALOG names a stars.bin: random fields at the faint limits a few seconds may reach.
TEST(Solver, RealCatalogBench)
{
    const char *path = std::getenv("OAC_CATALOG");
    if (!path)
        GTEST_SKIP() << "OAC_CATALOG not set";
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

// Refraction: Saemundsson's lift (hand-computed at 45 deg: 1.02 / tan(45.2055 deg) = 1.0127'), a frame lifted whole
// toward the zenith, and the whole polar run on a sky that refracts: the solver reports each frame where its stars
// truly are (centre and up direction turned down from where the camera points). Lifting each frame gives the mount's
// real axis, measured against the refracted pole; frames 14-60 deg up and near the pole.
TEST(Polar, Refraction)
{
    EXPECT_NEAR(refractionArcmin(45), 1.0127, 1e-3);
    EXPECT_NEAR(refractionArcmin(0), 28.9, 0.2);
    EXPECT_DOUBLE_EQ(refractionArcmin(90), 0);  // never negative near the zenith
    EXPECT_DOUBLE_EQ(refractionArcmin(-5), 0);  // below the horizon: nothing to lift
    EXPECT_DOUBLE_EQ(refractionArcmin(std::nan("")), 0);
    const Orient pole = refractOrient(solveOrient({0, 90}, 30, 100), 45);  // toward the zenith: on the meridian
    EXPECT_NEAR(std::asin(pole.m[2][0]) * R2D, 90 - refractionArcmin(45) / 60, 1e-7);
    EXPECT_NEAR(pole.m[1][0], 0, 1e-12);
    EXPECT_GT(pole.m[0][0], 0);
    const Orient zen = refractOrient(solveOrient({100, 45}, 30, 100), 45);  // the zenith stays
    EXPECT_NEAR(std::asin(zen.m[2][0]) * R2D, 45, 1e-9);

    const auto zenith = [](double lat, double z[3]) {
        z[0] = std::cos(lat * D2R);
        z[1] = 0;
        z[2] = std::sin(lat * D2R);
    };
    const auto unlift = [&](const Orient &o, double lat) {  // what the solve of a pointing reports
        double z[3];
        zenith(lat, z);
        const double c[3] = {o.m[0][0], o.m[1][0], o.m[2][0]};
        double k[3] = {c[1] * z[2] - c[2] * z[1], c[2] * z[0] - c[0] * z[2], c[0] * z[1] - c[1] * z[0]};
        const double kn = std::sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2]);
        for (double &v : k)
            v /= kn;
        const double ha = std::asin(c[0] * z[0] + c[1] * z[1] + c[2] * z[2]) * R2D;
        double ht = ha;
        for (int i = 0; i < 30; ++i)
            ht = ha - refractionArcmin(ht) / 60;
        M3 r;
        rotAbout(k, -(ha - ht), r);
        return mul(r, o);
    };
    for (const double lat : {41.0, -33.9})
    {
        const double poleAz = lat > 0 ? 0 : 180, sg = lat > 0 ? 1 : -1;
        const double lift   = refractionArcmin(std::fabs(lat));
        for (const auto &e : {std::pair<double, double>{30, -20}, {0, 0}, {-8, 12}})
        {
            const double alt = std::fabs(lat) + (lift + e.first) / 60;  // the mount's real axis
            double A[3];
            axisFromAltAz(alt, poleAz + e.second / 60 / std::cos(alt * D2R), lat, A);
            // 20 deg west of the meridian at dec 10 (14-60 deg up after the turn), then near the pole.
            for (const double dec : {10.0, 85.0, 89.0})
                for (const double turn : {60.0, -60.0})
                {
                    const Orient p0 = solveOrient({100 - 20, dec * sg}, 15, 100);  // where the camera points
                    M3 r;
                    rotAbout(A, turn, r);
                    const Orient p1 = mul(r, p0);
                    RaDec c0, c1;
                    double r0, r1;
                    asSolve(unlift(p0, lat), 100, c0, r0);
                    asSolve(unlift(p1, lat), 101.75, c1, r1);
                    double axis[3], ang = 0;
                    ASSERT_TRUE(polarAxis(refractOrient(solveOrient(c0, r0, 100), lat),
                                          refractOrient(solveOrient(c1, r1, 101.75), lat), lat, axis, ang));
                    EXPECT_NEAR(ang, 60, 1e-6);
                    const PolarError pe = polarErrorRefracted(axis, lat);
                    EXPECT_NEAR(pe.alt, e.first, 0.02) << lat << " dec " << dec << " turn " << turn;
                    EXPECT_NEAR(pe.az, e.second, 0.02) << lat << " dec " << dec << " turn " << turn;
                    // The solved frames taken as they are (before the lift): 1.1-1.5' off near the pole (about the
                    // refraction there: they aimed near the true pole), 0.23' with both frames high, 1.7-1.9' with one
                    // at 14 deg.
                    ASSERT_TRUE(polarAxis(solveOrient(c0, r0, 100), solveOrient(c1, r1, 101.75), lat, axis, ang));
                    const PolarError raw = polarErrorRefracted(axis, lat);
                    EXPECT_GT(std::hypot(raw.alt - e.first, raw.az - e.second), 0.2)
                        << lat << " dec " << dec << " turn " << turn;
                }
        }
    }
}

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

// Motus counts latitude 0 as southern (Mount configureHemisphere(latitude > 0)); Iris's polar sign follows (m24).
TEST(PolarSolve, TheEquatorIsSouthernAsMotusCountsIt)
{
    const Orient o1 = solveOrient({10, 20}, 0, 0), o2 = solveOrient({60, 10}, 30, 1.75);
    double a0[3], as[3], ang = 0;
    ASSERT_TRUE(polarAxis(o1, o2, 0, a0, ang));
    ASSERT_TRUE(polarAxis(o1, o2, -33.9, as, ang));
    for (int k = 0; k < 3; ++k)
        EXPECT_DOUBLE_EQ(a0[k], as[k]);
    const PolarError e0 = polarError(a0, 0), es = polarError(a0, -1e-9);  // the pole azimuth 180, as just south of it
    EXPECT_NEAR(e0.alt, es.alt, 1e-6);
    EXPECT_NEAR(e0.az, es.az, 1e-6);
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
    EXPECT_EQ(q.gain, 0);  // no gain: Auto
    EXPECT_DOUBLE_EQ(q.radius, 5);
    ASSERT_EQ(vpost(R"({"exp":1,"ra":83.8,"dec":-5.4})", q), SolvePost::Start);
    EXPECT_TRUE(q.hasHint);
    EXPECT_EQ(vpost(R"({"exp":1,"ra":83.8})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":1,"radius":20})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":0})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":27})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":26})", q), SolvePost::Start);
    EXPECT_EQ(vpost(R"({"exp":1,"gain":9})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":1,"time":"bad"})", q), SolvePost::BadRequest);
    ASSERT_EQ(vpost(R"({"gain":2})", q), SolvePost::Start);  // no exp: Auto exposure, the typed gain
    EXPECT_EQ(q.exp, 0);
    EXPECT_EQ(q.gain, 2);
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

// v0.20: Auto exposure and gain (left out), the lease, the automatic alignment.
TEST(SolveApi, AutoLeaseAndAlignBodies)
{
    SolveRequest q{};
    ASSERT_EQ(vpost(R"({"time":"20261130T200000Z"})", q), SolvePost::Start);
    EXPECT_EQ(q.exp, 0);
    EXPECT_EQ(q.gain, 0);
    EXPECT_FALSE(q.lease);
    ASSERT_EQ(vpost(R"({})", q), SolvePost::Start);
    ASSERT_EQ(vpost(R"({"exp":3,"gain":0,"lease":true})", q), SolvePost::Start);
    EXPECT_DOUBLE_EQ(q.exp, 3);
    EXPECT_EQ(q.gain, 0);
    EXPECT_TRUE(q.lease);
    EXPECT_EQ(vpost(R"({"exp":0})", q), SolvePost::BadRequest);   // a typed exposure stays in range
    EXPECT_EQ(vpost(R"({"gain":-1})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"lease":1})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"stop":true,"lease":true})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"sync":true,"lease":true})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"alt":true,"run":1,"lease":true})", q), SolvePost::BadRequest);
    const char *site = R"("lat":41,"lon":29,"time":"20261130T200000Z")";
    auto body = [&](const char *head) { return std::string("{") + head + site + "}"; };
    ASSERT_EQ(vpost(body(R"("polar":true,"auto":true,"align":true,"lease":true,)").c_str(), q), SolvePost::Align);
    EXPECT_TRUE(q.lease);
    EXPECT_EQ(q.exp, 0);
    EXPECT_DOUBLE_EQ(q.angle, 60);
    ASSERT_EQ(vpost(body(R"("polar":true,"auto":true,"exp":2,"gain":8,)").c_str(), q), SolvePost::PolarAuto);
    EXPECT_EQ(vpost(body(R"("polar":true,"align":true,)").c_str(), q), SolvePost::BadRequest);  // align needs auto
    EXPECT_EQ(vpost(body(R"("polar":true,"auto":true,"align":false,)").c_str(), q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"align":true,"auto":true})", q), SolvePost::BadRequest);  // not polar
    EXPECT_EQ(vpost(R"({"source":"session","align":true})", q), SolvePost::BadRequest);
    // "since": the page's interventions snapshot, align only.
    ASSERT_EQ(vpost(body(R"("polar":true,"auto":true,"align":true,"since":7,)").c_str(), q), SolvePost::Align);
    EXPECT_TRUE(q.hasSince);
    EXPECT_EQ(q.since, 7);
    ASSERT_EQ(vpost(body(R"("polar":true,"auto":true,"align":true,)").c_str(), q), SolvePost::Align);
    EXPECT_FALSE(q.hasSince);
    EXPECT_EQ(vpost(body(R"("polar":true,"auto":true,"since":7,)").c_str(), q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(body(R"("polar":true,"auto":true,"align":true,"since":-1,)").c_str(), q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":2,"since":3})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"sync":true,"since":3})", q), SolvePost::BadRequest);
}

// The automatic run's gate before each of its own moves: a fresh :XU# must say Tracking, no client moved meanwhile.
TEST(AlignGate, TrackingAndNoInterventionBeforeEveryMove)
{
    EXPECT_EQ(alignMoveGate(true, 1, false), nullptr);
    EXPECT_STREQ(alignMoveGate(true, 0, false), "trackoff");  // the LCD's STOP (tracking off)
    EXPECT_STREQ(alignMoveGate(true, 3, false), "busy");
    EXPECT_STREQ(alignMoveGate(true, 5, false), "busy");
    EXPECT_STREQ(alignMoveGate(false, 1, false), "nomount");
    EXPECT_STREQ(alignMoveGate(true, 1, true), "moved");      // a client's move or STOP comes first
    EXPECT_STREQ(alignMoveGate(false, 0, true), "moved");
    // Motus's LCD runs a move (:XU# field 21): "lcd", before the state ("busy") says it; a client's move still first.
    EXPECT_STREQ(alignMoveGate(true, 1, false, true), "lcd");  // the start latch: the state still shows tracking
    EXPECT_STREQ(alignMoveGate(true, 2, false, true), "lcd");
    EXPECT_STREQ(alignMoveGate(true, 1, true, true), "moved");
    EXPECT_EQ(alignMoveGate(true, 1, false, false), nullptr);
}

TEST(AutoExposureTest, RaisesOnFewStarsLowersOnClippingAndStops)
{
    // Both Auto: 2 s x8, few stars: the exposure doubles to its cap, then the gain; four frames at most.
    AutoExposure a{2, 8, true, true};
    EXPECT_EQ(autoExposureNext(a, 3, 0), AutoExpStep::Again);
    EXPECT_DOUBLE_EQ(a.exp, 4);
    EXPECT_EQ(autoExposureNext(a, 6, 0), AutoExpStep::Again);
    EXPECT_DOUBLE_EQ(a.exp, 8);
    EXPECT_EQ(autoExposureNext(a, 9, 0), AutoExpStep::Again);
    EXPECT_DOUBLE_EQ(a.exp, 10);  // kAutoExpMax
    EXPECT_EQ(autoExposureNext(a, 9, 0), AutoExpStep::Use);  // the fourth frame: no more tries
    // Enough stars at once: used.
    AutoExposure b{2, 8, true, true};
    EXPECT_EQ(autoExposureNext(b, 25, 0), AutoExpStep::Use);
    EXPECT_DOUBLE_EQ(b.exp, 2);
    // Clipping halves the exposure and caps it there: few stars then raise the gain instead of the exposure.
    AutoExposure c{2, 4, true, true};
    EXPECT_EQ(autoExposureNext(c, 40, 5), AutoExpStep::Again);
    EXPECT_DOUBLE_EQ(c.exp, 1);
    EXPECT_EQ(autoExposureNext(c, 4, 0), AutoExpStep::Again);
    EXPECT_DOUBLE_EQ(c.exp, 1);  // never back above half of the 2 s that clipped
    EXPECT_EQ(c.gain, 8);
    // At the lowest exposure the gain comes down; at gain 1 it is used as it is.
    AutoExposure d{0.25, 2, true, true};
    EXPECT_EQ(autoExposureNext(d, 0, 30), AutoExpStep::Again);
    EXPECT_EQ(d.gain, 1);
    EXPECT_EQ(autoExposureNext(d, 0, 30), AutoExpStep::Use);
    // A typed exposure: only the gain moves; both typed: the first frame is used.
    AutoExposure e{5, 4, false, true};
    EXPECT_EQ(autoExposureNext(e, 2, 0), AutoExpStep::Again);
    EXPECT_DOUBLE_EQ(e.exp, 5);
    EXPECT_EQ(e.gain, 8);
    EXPECT_EQ(autoExposureNext(e, 2, 0), AutoExpStep::Use);  // the gain at the sensor's x8 and the exposure typed
    EXPECT_EQ(e.gain, 8);
    AutoExposure f{5, 4, false, false};
    EXPECT_EQ(autoExposureNext(f, 0, 50), AutoExpStep::Use);
}

TEST(LeaseTest, ExpiresOnlyWhenOnAndAcrossTheWrap)
{
    RunLease l;
    EXPECT_FALSE(l.expired(100000, 15000));  // off
    l.start(true, 1000);
    EXPECT_FALSE(l.expired(16000, 15000));
    EXPECT_TRUE(l.expired(16001, 15000));
    l.renew(16000);
    EXPECT_FALSE(l.expired(31000, 15000));
    l.renew(40000);                          // renewed after the loop read now (bench 2026-12-11: every Frame start died)
    EXPECT_FALSE(l.expired(39990, 15000));
    l.start(true, 50000);                    // started after the loop read now
    EXPECT_FALSE(l.expired(49995, 15000));
    l.renew(5);                              // renewed just past the wrap, now read just before it
    EXPECT_FALSE(l.expired(0xFFFFFFF0u, 15000));
    l.start(true, 0xFFFFF000u);  // millis() wraps 4 s later
    EXPECT_FALSE(l.expired(0x00002000u, 15000));  // 8 s
    EXPECT_TRUE(l.expired(0x00004000u, 15000));   // 20 s
    l.end();
    EXPECT_FALSE(l.expired(0x00004000u, 15000));
    l.start(false, 0);
    EXPECT_FALSE(l.expired(999999, 15000));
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
                      R"("polarAz":-5.5,"polarAngle":60.0,"polarRun":0,"altDone":false,"azDone":false})");
    s.sync      = SyncState::Failed;
    s.syncError = "moved";
    s.polarRun  = 3;
    s.altDone   = true;
    s.solved    = false;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"done","stars":31,"sync":"failed","syncError":"moved","polar":"done",)"
                      R"("polarAlt":12.3,"polarAz":-5.5,"polarAngle":60.0,"polarRun":3,"altDone":true,"azDone":false})");
    // The automatic loop: round k of n, the ALT/AZ motors moving.
    s.state      = SolveState::Moving;
    s.polarStep  = 7;
    s.azDone     = true;
    s.autoRound  = 2;
    s.autoRounds = 5;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"moving","stars":31,"sync":"failed","syncError":"moved","polar":"correcting",)"
                      R"("polarAlt":12.3,"polarAz":-5.5,"polarAngle":60.0,"polarRun":3,"altDone":true,"azDone":true,)"
                      R"("polarRound":2,"polarRounds":5})");
    // The longest body fits (hw/Solve getSolve's buffer is 1024 with the pm object: PmWire.StatusBodyWithPmFits).
    s.solved   = true;
    s.hasMount = true;
    s.error    = "diverging";
    s.now      = {359.99999, -89.99999};
    s.rot = 359.99;
    s.dRa = s.dDec = -9999.99;
    s.polarAlt = s.polarAz = -9999.9;
    s.polarAngle = -90;
    s.polarRun   = 4294967295u;
    s.autoRound  = 5;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    s.error = nullptr;
    s.sync      = SyncState::Ok;
    s.syncError = nullptr;
    s.state = SolveState::Failed;
    s.error = "nomatch";
    s.solved = false;
    s.polar  = false;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"failed","error":"nomatch","stars":31,"sync":"ok"})");
    EXPECT_FALSE(solveStatusJson(s, out, 20));
    // v0.20: the exposure used, the automatic alignment's steps, where it failed and the home shifts.
    s.exp   = 4;
    s.gain  = 8;
    s.polar = true;
    s.polarStep = 9;
    s.state     = SolveState::Moving;
    s.error     = nullptr;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"moving","stars":31,"exp":4.00,"gain":8,"sync":"ok","polar":"decturn",)"
                      R"("polarAlt":-9999.9,"polarAz":-9999.9,"polarAngle":-90.0,"polarRun":4294967295,"altDone":true,)"
                      R"("azDone":true,"polarRound":5,"polarRounds":5})");
    s.state     = SolveState::Failed;
    s.error     = "homeside";
    s.polarStep = 5;
    s.failStep  = 10;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("polar":"failed")"), nullptr);
    EXPECT_NE(std::strstr(out, R"("polarAt":"homesolve")"), nullptr);
    s.state     = SolveState::Done;
    s.error     = nullptr;
    s.failStep  = 0;
    s.polarStep = 4;
    s.homeFixed = true;
    s.homeRa    = 118;
    s.homeDec   = -34;
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("homeRa":118,"homeDec":-34})"), nullptr);
    s.iv = 42;  // the interventions count, for the align POST's "since"
    ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("homeDec":-34,"iv":42})"), nullptr);
    s.iv = 0;
    for (int k = 8; k <= 11; ++k)
    {
        s.polarStep = k;
        ASSERT_TRUE(solveStatusJson(s, out, sizeof(out)));
        EXPECT_EQ(std::strstr(out, R"("polar":"none")"), nullptr) << k;
    }
    // The longest body with every v0.20 field fits the GET buffer (hw/Solve getSolve: 700).
    char big[700];
    s.solved = s.hasMount = true;
    s.state  = SolveState::Failed;
    s.error  = "diverging";
    s.sync   = SyncState::Failed;
    s.syncError = "homerefused";
    s.now    = {359.99999, -89.99999};
    s.rot    = 359.99;
    s.dRa = s.dDec = -9999.99;
    s.polarAlt = s.polarAz = -9999.9;
    s.exp      = 10;
    s.gain     = 16;
    s.failStep = 10;
    s.homeRa = s.homeDec = -9999;
    s.iv     = 4294967295u;
    ASSERT_TRUE(solveStatusJson(s, big, sizeof(big)));
}

TEST(SolveApi, HomeFixShifts)
{
    double ra = 0, dec = 0;
    ASSERT_TRUE(homeFixShifts("1,118,-34#", 10, ra, dec));
    EXPECT_DOUBLE_EQ(ra, 118);
    EXPECT_DOUBLE_EQ(dec, -34);
    ASSERT_TRUE(homeFixShifts("1,0,0#", 6, ra, dec));
    EXPECT_FALSE(homeFixShifts("3,412,-35#", 10, ra, dec));  // refused: no shifts taken
    EXPECT_FALSE(homeFixShifts("1,12#", 5, ra, dec));
    EXPECT_FALSE(homeFixShifts("1,a,3#", 6, ra, dec));
    EXPECT_FALSE(homeFixShifts("", 0, ra, dec));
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
    const int rounds = std::getenv("OAC_SOLVE_LONG") ? 6 : 1;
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
    // Motus's ring ends carry one sign in both hemispheres (m24: Mount::raStepMoveAllowed's ends(), core::raRingEnds),
    // so the south, the equator (Motus counts it south) and the north read alike.
    for (const double lat : {-33.9, 0.0})
    {
        EXPECT_NEAR(raAxisHours(-std::lround(spd * 15 * (7 + 1.5)), spd, trk, trkSpeed, lat), -7, 1e-3) << lat;
        EXPECT_NEAR(raAxisHours(std::lround(spd * 15 * (7 - 1.5)), spd, trk, trkSpeed, lat), 7, 1e-3) << lat;
    }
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
    for (const double lat : {-33.0, 0.0})  // south and the equator: the same counter bookkeeping as the north (m24)
    {
        EXPECT_TRUE(polarTurnFits(4, 60, lat, 6.5, use));
        EXPECT_DOUBLE_EQ(use, -60) << lat;
        EXPECT_TRUE(polarTurnFits(-4, 60, lat, 6.5, use));
        EXPECT_DOUBLE_EQ(use, 60) << lat;
        EXPECT_FALSE(polarTurnFits(1, 90, lat, 4.5, use)) << lat;
    }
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
    EXPECT_STREQ(polarAltVerdict(false, 0, false, 0, false), "nopolar");
    EXPECT_EQ(polarAltVerdict(true, 2, false, 2, false), nullptr);
    EXPECT_STREQ(polarAltVerdict(true, 2, true, 2, false), "altused");   // sent already
    EXPECT_STREQ(polarAltVerdict(true, 3, false, 2, false), "altused");  // the phone saw an older result
    EXPECT_STREQ(polarAltVerdict(true, 2, true, 2, true), "azused");     // Correct AZ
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

// ---------------------------------------------------------------- Correct AZ once per polar result
TEST(PolarAz, BuildsMazInAzAxisArcmin)
{
    char out[24];
    // Right of the pole by 10' on the sky at latitude 60: the AZ axis turns left by 10 / cos 60 = 20'.
    ASSERT_GT(lxBuildMaz(10, 60, 120, out, sizeof(out)), 0u);
    EXPECT_STREQ(out, kMazRightSign > 0 ? ":MAZ-20.0#" : ":MAZ20.0#");
    lxBuildMaz(-10, -60, 120, out, sizeof(out));  // the southern hemisphere: the same rule facing the south pole
    EXPECT_STREQ(out, kMazRightSign > 0 ? ":MAZ20.0#" : ":MAZ-20.0#");
    lxBuildMaz(-500, 41, 120, out, sizeof(out));
    EXPECT_STREQ(out, kMazRightSign > 0 ? ":MAZ120.0#" : ":MAZ-120.0#");  // clamped
    EXPECT_EQ(lxBuildMaz(1, 41, 120, out, 6), 0u);
    EXPECT_EQ(lxBuildMaz(1, 90, 120, out, sizeof(out)), 0u);  // at a pole the AZ axis does not move the polar axis
}

TEST(PolarAz, ActionBodies)
{
    SolveRequest q{};
    ASSERT_EQ(vpost(R"({"az":true,"run":7})", q), SolvePost::Az);
    EXPECT_EQ(q.run, 7);
    EXPECT_EQ(vpost(R"({"az":true})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"az":false,"run":7})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"az":true,"alt":true,"run":7})", q), SolvePost::BadRequest);  // one action per POST
    EXPECT_EQ(vpost(R"({"az":true,"run":7,"exp":1})", q), SolvePost::BadRequest);
    // The automatic loop: a full polar run, then rounds of Correct ALT + AZ and a refresh.
    ASSERT_EQ(vpost(R"({"polar":true,"auto":true,"exp":2,"lat":41,"lon":29,"time":"20261130T200000Z","angle":45})", q),
              SolvePost::PolarAuto);
    EXPECT_DOUBLE_EQ(q.angle, 45);
    EXPECT_EQ(vpost(R"({"polar":true,"auto":true,"refresh":true,"exp":2,"lat":41,"lon":29,"time":"20261130T200000Z"})",
                    q),
              SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"polar":true,"auto":false,"exp":2,"lat":41,"lon":29,"time":"20261130T200000Z"})", q),
              SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"auto":true,"exp":2})", q), SolvePost::BadRequest);
}

TEST(PolarAz, ParsesTheMotorsAndTheClockFromXu)
{
    XuMotors x{};
    const char *a = "1,1,1,0,0,0,0,00000,11101,0,0,0,0#";  // tracking, clock set, AZ and ALT fitted
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.state, 1);
    EXPECT_TRUE(x.azOk);
    EXPECT_TRUE(x.altOk);
    EXPECT_TRUE(x.clock);
    const char *b = "3,1,0,0,0,0,3,00100,11111,0,0,0#";  // jogging, time not set, the AZ driver failed (12 fields)
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.state, 3);
    EXPECT_FALSE(x.azOk);
    EXPECT_TRUE(x.altOk);
    EXPECT_FALSE(x.clock);
    const char *c = "0,1,1,0,0,0,0,00000,11000,0,0,0,0#";  // RA and DEC only
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_FALSE(x.azOk);
    EXPECT_FALSE(x.altOk);
    EXPECT_FALSE(lxParseXuMotors("#", 1, x));  // no LCD UI (USE_LCD_UI 0): the ALT/AZ moves answer nomount
    EXPECT_FALSE(lxParseXuMotors("1,1,1,0,0,0,0,000", 17, x));
}

// :XU# field 21 (lcd, m15): 1 while a move started from Motus's LCD runs; absent (an older Motus) or anything else = 0.
// :XU# field 22 (lcdn): Motus's LCD-move starts, 0..255 wrapping like field 19; absent or malformed = no count (-1).
// A reply that stops at nets (20 fields: v0.22.0 with m03 and m08) is no LCD-move info: never an LCD move, no count.
TEST(PolarAz, ParsesTheLcdStartCountFromXu)
{
    XuMotors x{};
    const char *a = "1,1,1,1,0,0,0,00000,11111,1,45296,-163800,0,0,00000,1,0,12,7,123,0,255#";
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.lcdn, 255);
    EXPECT_FALSE(x.lcd);
    EXPECT_EQ(x.stops, 7);
    const char *b = "2,1,1,1,0,0,0,00000,11111,1,45296,-163800,0,0,00000,1,0,12,7,123,1,0#";
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.lcdn, 0);
    EXPECT_TRUE(x.lcd);
    const char *c = "1,1,1,1,0,0,0,00000,11111,1,45296,-163800,0,0,00000,1,0,12,7,123,1#";  // 21 fields: no count yet
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_EQ(x.lcdn, -1);
    EXPECT_TRUE(x.lcd);
    const char *d = "2,1,1,1,0,0,0,00000,11111,1,45296,-163800,0,0,00000,1,0,1,1,001#";  // 20 fields: nets 001, no LCD info
    ASSERT_TRUE(lxParseXuMotors(d, std::strlen(d), x));
    EXPECT_EQ(x.lcdn, -1);
    EXPECT_FALSE(x.lcd);
    EXPECT_EQ(x.nets, 1);
    EXPECT_EQ(x.stops, 1);
    EXPECT_EQ(x.pmEpoch, 1);
    EXPECT_FALSE(lxXuLcd(d, std::strlen(d)));
    for (const char *bad : {"1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,0,256#",
                            "1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,0,x#",
                            "1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,0,#"})
    {
        ASSERT_TRUE(lxParseXuMotors(bad, std::strlen(bad), x)) << bad;
        EXPECT_EQ(x.lcdn, -1) << bad;
    }
}

TEST(PolarAz, LcdStartsCountsWhatTheReplyShowsAndWraps)
{
    LcdStarts c;
    EXPECT_FALSE(c.onXu(3));  // the baseline
    EXPECT_EQ(c.count(), 0u);
    EXPECT_FALSE(c.onXu(3));
    EXPECT_TRUE(c.onXu(4));
    EXPECT_EQ(c.count(), 1u);
    EXPECT_TRUE(c.onXu(6));  // two starts between two polls
    EXPECT_EQ(c.count(), 3u);
    EXPECT_TRUE(c.onXu(255));
    EXPECT_TRUE(c.onXu(1));  // wrapped: 255 -> 1 is two
    EXPECT_EQ(c.count(), 3u + 249 + 2);
    const uint32_t kept = c.count();
    EXPECT_FALSE(c.onXu(-1));  // a garbled reply: nothing counted, the baseline stays
    EXPECT_TRUE(c.onXu(2));    // a start between the bad reply and the next good one (1 -> 2) still counts
    EXPECT_EQ(c.count(), kept + 1);
    LcdStarts older;  // an older Motus sends no count: no baseline, nothing ever counted
    EXPECT_FALSE(older.onXu(-1));
    EXPECT_FALSE(older.onXu(-1));
    EXPECT_EQ(older.count(), 0u);
}

// A run taken over by Motus's LCD: lcd=1 at a read, or a start counted since the run's snapshot, also when the whole
// LCD step fell between two polls (its flag never read as 1). Then "lcd": no :Q#, never :XHS.
TEST(PolarAz, ALcdStepBetweenTwoPollsEndsTheRunLcdWithNoStopAndNoHomeFix)
{
    const char *r1 = "1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,0,3#";  // the run starts: tracking, lcd 0, 3 starts
    const char *r2 = "1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,0,4#";  // our :hF# was silently dropped; the step is over
    XuMotors x{};
    LcdStarts c;
    ASSERT_TRUE(lxParseXuMotors(r1, std::strlen(r1), x));
    c.onXu(x.lcdn);
    const uint32_t snap = c.count();
    EXPECT_FALSE(lcdTaken(x.lcd, c.count(), snap));
    ASSERT_TRUE(lxParseXuMotors(r2, std::strlen(r2), x));
    c.onXu(x.lcdn);
    EXPECT_FALSE(x.lcd);
    ASSERT_TRUE(lcdTaken(x.lcd, c.count(), snap));
    EXPECT_STREQ(alignMoveGate(true, 1, false, true), "lcd");  // the gate before :XHS says no
    const char *why = lxRefusalReason("move", true);
    EXPECT_STREQ(why, "lcd");
    EXPECT_FALSE(lxHaltOwed(why));  // no :Q#: the move is the LCD's
    // lcd=1 alone (an older Motus with field 21 but no count) counts too; nothing at all does not.
    EXPECT_TRUE(lcdTaken(true, 0, 0));
    EXPECT_FALSE(lcdTaken(false, 0, 0));
    // Not taken: the old reason and its stop.
    why = lxRefusalReason("move", false);
    EXPECT_STREQ(why, "move");
    EXPECT_TRUE(lxHaltOwed(why));
    EXPECT_TRUE(lxHaltOwed("stopped"));
    EXPECT_TRUE(lxHaltOwed("goto"));
    // An older Motus (20 fields, no lcd): never taken.
    const char *old = "1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123#";
    ASSERT_TRUE(lxParseXuMotors(old, std::strlen(old), x));
    LcdStarts o;
    o.onXu(x.lcdn);
    EXPECT_FALSE(lcdTaken(x.lcd, o.count(), 0));
}

// A wait during Iris's own move: an LCD STOP and a new LCD move in one poll end it "lcd" with no :Q# (the STOP count
// alone ends it "stopped", which owes the halt).
TEST(PolarAz, MoveWaitChecksTheLcdBeforeTheStopCount)
{
    EXPECT_STREQ(moveWaitInterrupt(true, true), "lcd");
    EXPECT_FALSE(lxHaltOwed(moveWaitInterrupt(true, true)));
    EXPECT_STREQ(moveWaitInterrupt(true, false), "lcd");
    EXPECT_STREQ(moveWaitInterrupt(false, true), "stopped");
    EXPECT_TRUE(lxHaltOwed(moveWaitInterrupt(false, true)));
    EXPECT_EQ(moveWaitInterrupt(false, false), nullptr);
}

TEST(PolarAz, ParsesTheLcdFlagFromXu)
{
    XuMotors x{};
    const char *a = "2,1,1,1,0,0,0,00000,11111,1,45296,-163800,0,0,00000,1,0,12,7,123,1#";
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_TRUE(x.lcd);
    EXPECT_EQ(x.nets, 123);  // the field before it still reads
    EXPECT_TRUE(lxXuLcd(a, std::strlen(a)));
    const char *b = "1,1,1,1,0,0,0,00000,11111,1,45296,-163800,0,0,00000,1,0,12,7,123,0#";
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_FALSE(x.lcd);
    EXPECT_FALSE(lxXuLcd(b, std::strlen(b)));
    const char *c = "1,1,1,1,0,0,0,00000,11111,1,45296,-163800,0,0,00000,1,0,12,7,123#";  // 20 fields: an older Motus
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_FALSE(x.lcd);
    for (const char *bad : {"1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,2#", "1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,11#",
                            "1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,#"})
    {
        ASSERT_TRUE(lxParseXuMotors(bad, std::strlen(bad), x)) << bad;
        EXPECT_FALSE(x.lcd) << bad;
    }
    EXPECT_FALSE(lxXuLcd("#", 1));
    EXPECT_FALSE(lxXuLcd(nullptr, 0));
}

// :XU field 14 (v0.20 Motus): how many AZ/ALT moves its software limit refused, 0..9 wrapping. :MAL/:MAZ are silent, so
// Iris compares the field before and after its move; an older Motus sends none (-1: it cannot tell).
TEST(PolarLimit, RefusedCountFromXuAndTheRefusalsOfAMove)
{
    XuMotors x{};
    const char *a = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7#";
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.refused, 7);
    const char *b = "1,1,1,0,0,0,0,00000,11111,0,0,0,0#";  // a v0.19 Motus: 13 fields
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.refused, -1);
    const char *c = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,x#";  // garbage: unknown, not a refusal
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_EQ(x.refused, -1);
    const char *d = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,0,0,0#";  // a 17-field reply: fields still to come
    ASSERT_TRUE(lxParseXuMotors(d, std::strlen(d), x));
    EXPECT_EQ(x.refused, 7);
    EXPECT_EQ(lxLimitRefusals(3, 3), 0);
    EXPECT_EQ(lxLimitRefusals(3, 4), 1);
    EXPECT_EQ(lxLimitRefusals(3, 5), 2);   // :MAL and :MAZ both refused
    EXPECT_EQ(lxLimitRefusals(9, 1), 2);   // the count wrapped
    EXPECT_EQ(lxLimitRefusals(-1, 4), -1); // a Motus that does not send it
    EXPECT_EQ(lxLimitRefusals(4, -1), -1);
}

// :XU field 19 (stops, after v0.22.0, appended after pmEpoch): Motus's STOPs since boot, 0..255. A v0.22.0 Motus
// (18 fields, pmEpoch last) and an older 17-field one have none (-1: no STOP info, the runs keep the tracking-state
// gates; a pmEpoch is never read as a STOP) and still give their lock and epoch.
TEST(PolarLimit, StopCountFromXuEveryForm)
{
    XuMotors x{};
    const char *a = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,h#";  // 17 fields
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.stops, -1);
    EXPECT_EQ(x.pmEpoch, -1);
    EXPECT_EQ(x.lock, 'h');
    EXPECT_EQ(x.siteSet, 1);
    const char *b = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,s,12#";  // 18: a v0.22.0 Motus, pmEpoch 12
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.stops, -1);
    EXPECT_EQ(x.pmEpoch, 12);
    EXPECT_EQ(x.lock, 's');
    const char *c = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,s,12,255#";  // 19
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_EQ(x.stops, 255);
    EXPECT_EQ(x.pmEpoch, 12);
    EXPECT_EQ(x.lock, 's');
    const char *d = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,300,7,9#";  // a field still to come
    ASSERT_TRUE(lxParseXuMotors(d, std::strlen(d), x));
    EXPECT_EQ(x.stops, 7);
    EXPECT_EQ(x.pmEpoch, 300);
    EXPECT_EQ(x.lock, '0');
    for (const char *bad : {"1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,4,256#", "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,4,x#",
                            "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,4,#", "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,4,1234#"})
    {
        ASSERT_TRUE(lxParseXuMotors(bad, std::strlen(bad), x)) << bad;
        EXPECT_EQ(x.stops, -1) << bad;  // unknown, never a count
        EXPECT_EQ(x.pmEpoch, 4) << bad;
    }
}

// :XU field 20 (after stops): the saved-network list Motus holds (3 digits), '-' none; no field (an 18- or 19-field
// Motus): it takes no :XNS / :XNC, and its epoch or STOP count is never read as a list.
TEST(PolarLimit, NetsFieldFromXu)
{
    XuMotors x{};
    const char *a = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,12#";  // 18: v0.22.0
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.nets, -2);
    const char *b = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,12,042#";  // 19: stops, no list field
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.nets, -2);
    EXPECT_EQ(x.stops, 42);
    EXPECT_EQ(x.pmEpoch, 12);
    const char *c = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,12,7,-#";  // 20, no list held
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_EQ(x.nets, -1);
    EXPECT_EQ(x.stops, 7);
    EXPECT_EQ(x.pmEpoch, 12);
    const char *d = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,12,7,042,x#";  // a field still to come
    ASSERT_TRUE(lxParseXuMotors(d, std::strlen(d), x));
    EXPECT_EQ(x.nets, 42);
    EXPECT_EQ(x.stops, 7);
    for (const char *bad : {"1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,12,7,42#", "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,12,7,4x2#",
                            "1,1,1,0,0,0,0,00000,11111,0,0,0,0,0,11111,1,0,12,7,#"})
    {
        ASSERT_TRUE(lxParseXuMotors(bad, std::strlen(bad), x)) << bad;
        EXPECT_EQ(x.nets, -2) << bad;
        EXPECT_EQ(x.stops, 7) << bad;
    }
}

// Any refusal in the window ends the run "altazlimit". The count is global (another client's refusal counts too), so it
// never says "nothing moved": the result stays used and the user solves again.
TEST(PolarLimit, AMoveRefusedByTheLimit)
{
    EXPECT_EQ(altAzLimitVerdict(0), nullptr);                   // nothing refused
    EXPECT_EQ(altAzLimitVerdict(-1), nullptr);                  // an older Motus: unknown, as before
    EXPECT_STREQ(altAzLimitVerdict(1), "altazlimit");
    EXPECT_STREQ(altAzLimitVerdict(2), "altazlimit");
    EXPECT_STREQ(altAzLimitVerdict(lxLimitRefusals(9, 1)), "altazlimit");  // through the wrap
}

// Before every :MAL/:MAZ: a client's move since the snapshot, a missing motor, the mount's state.
TEST(PolarMove, GateBeforeEveryMove)
{
    const XuMotors track{1, true, true, true}, idle{0, true, true, true}, jog{3, true, true, true};
    const XuMotors noAz{1, false, true, true}, noClock{1, true, true, false};
    AltAzAsk correct{};  // Correct ALT / AZ: from idle or tracking
    correct.alt = true;
    EXPECT_EQ(altAzGate(track, correct, false), nullptr);
    EXPECT_EQ(altAzGate(idle, correct, false), nullptr);
    EXPECT_STREQ(altAzGate(jog, correct, false), "busy");
    EXPECT_STREQ(altAzGate(track, correct, true), "moved");
    correct.alt = false;
    correct.az  = true;
    EXPECT_STREQ(altAzGate(noAz, correct, false), "nomotor");
    AltAzAsk loop{true, true, true, true, false};  // the automatic loop's rounds: tracking was required at its start
    EXPECT_EQ(altAzGate(track, loop, false), nullptr);
    EXPECT_STREQ(altAzGate(idle, loop, false), "stopped");  // an LCD STOP between rounds (stopAll: tracking off)
    EXPECT_STREQ(altAzGate(track, loop, true), "moved");    // a client's GoTo or jog between rounds
    XuMotors lcd = track;  // Motus's LCD runs a move (field 21)
    lcd.lcd      = true;
    EXPECT_STREQ(altAzGate(lcd, correct, false), "lcd");
    EXPECT_STREQ(altAzGate(lcd, correct, true), "moved");
    EXPECT_STREQ(altAzGate(jog, loop, false), "busy");
    AltAzAsk first = loop;  // tracking asked for, never seen yet
    first.wasTracking = false;
    EXPECT_STREQ(altAzGate(idle, first, false), "notracking");
    AltAzAsk nudge{true, true, true, true, true};  // the guider's nudge also needs the clock (Motus's LST)
    EXPECT_STREQ(altAzGate(noClock, nudge, false), "noclock");
    EXPECT_EQ(altAzGate(track, nudge, false), nullptr);
    EXPECT_STREQ(altAzGate(noAz, nudge, true), "moved");  // a move since wins over everything
}

// The wait after a move: done once the state before it reads twice after 1.5 s; tracking -> idle read twice is the
// LCD's STOP; a single idle read is not; the timeout.
TEST(PolarMove, WaitAfterTheMove)
{
    MoveWait w{1, 120000};
    EXPECT_EQ(w.step(true, 3, 500), MoveWaitStep::Wait);  // jogging
    EXPECT_EQ(w.step(true, 1, 1000), MoveWaitStep::Wait);  // back, but inside the 1.5 s guard
    EXPECT_EQ(w.step(true, 1, 2000), MoveWaitStep::Wait);
    EXPECT_EQ(w.step(true, 1, 2500), MoveWaitStep::Done);
    MoveWait s{1, 120000};
    EXPECT_EQ(s.step(true, 3, 500), MoveWaitStep::Wait);
    EXPECT_EQ(s.step(true, 0, 1000), MoveWaitStep::Wait);  // one idle read: the instant a move hands back
    EXPECT_EQ(s.step(true, 1, 2000), MoveWaitStep::Wait);
    EXPECT_EQ(s.step(true, 0, 2500), MoveWaitStep::Wait);
    EXPECT_EQ(s.step(false, 0, 3000), MoveWaitStep::Wait);  // no reply: nothing known
    EXPECT_EQ(s.step(true, 0, 3500), MoveWaitStep::Stopped);  // idle twice in a row: the LCD's STOP
    MoveWait i{0, 120000};  // from idle an LCD STOP cannot be told from the end
    EXPECT_EQ(i.step(true, 3, 500), MoveWaitStep::Wait);
    EXPECT_EQ(i.step(true, 0, 2000), MoveWaitStep::Wait);
    EXPECT_EQ(i.step(true, 0, 2500), MoveWaitStep::Done);
    MoveWait any{-1, 120000};  // either idle or tracking
    any.step(true, 1, 2000);
    EXPECT_EQ(any.step(true, 0, 2500), MoveWaitStep::Done);
    MoveWait t{1, 120000};
    EXPECT_EQ(t.step(true, 3, 119000), MoveWaitStep::Wait);
    EXPECT_EQ(t.step(false, 0, 120001), MoveWaitStep::Timeout);
}

TEST(PolarMove, LstFromMotus)
{
    double d = 0;
    ASSERT_TRUE(lxParseCompactHms("123456#", 7, d));
    EXPECT_NEAR(d, (12 + 34 / 60.0 + 56 / 3600.0) * 15, 1e-9);
    ASSERT_TRUE(lxParseCompactHms("000000#", 7, d));
    EXPECT_EQ(d, 0);
    EXPECT_FALSE(lxParseCompactHms("12:34:56#", 9, d));
    EXPECT_FALSE(lxParseCompactHms("246000#", 7, d));
    EXPECT_FALSE(lxParseCompactHms("1234#", 5, d));
}

// ---------------------------------------------------------------- the automatic polar loop's verdict
TEST(PolarLoopTest, ConvergesStopsAfterRoundsOrWhenTheErrorGrowsTwice)
{
    PolarLoop s{};
    EXPECT_EQ(polarLoopNext(s, {12, -9}, 3, 5), PolarLoopStep::Correct);  // the first measurement
    EXPECT_EQ(s.round, 1);
    EXPECT_EQ(polarLoopNext(s, {4, -2}, 3, 5), PolarLoopStep::Correct);
    EXPECT_EQ(polarLoopNext(s, {2.9, -2.9}, 3, 5), PolarLoopStep::Done);  // both under 3'
    EXPECT_EQ(s.round, 2);

    PolarLoop g{};  // grows once: one more round; twice in a row: the sign may be wrong
    EXPECT_EQ(polarLoopNext(g, {10, 0}, 3, 5), PolarLoopStep::Correct);
    EXPECT_EQ(polarLoopNext(g, {11, 0}, 3, 5), PolarLoopStep::Correct);
    EXPECT_EQ(polarLoopNext(g, {9, 0}, 3, 5), PolarLoopStep::Correct);  // shrank: the count starts again
    EXPECT_EQ(polarLoopNext(g, {9, 5}, 3, 5), PolarLoopStep::Correct);
    EXPECT_EQ(polarLoopNext(g, {12, 5}, 3, 5), PolarLoopStep::Diverging);

    PolarLoop r{};  // slow: at most 5 corrections
    double e = 40;
    for (int k = 0; k < 5; ++k, e *= 0.8)
        EXPECT_EQ(polarLoopNext(r, {e, 0}, 3, 5), PolarLoopStep::Correct) << k;
    EXPECT_EQ(polarLoopNext(r, {e, 0}, 3, 5), PolarLoopStep::Rounds);
    EXPECT_EQ(r.round, 5);

    PolarLoop one{};  // one axis under the target is not enough
    EXPECT_EQ(polarLoopNext(one, {0.5, 3.5}, 3, 5), PolarLoopStep::Correct);
    PolarLoop nan{};
    EXPECT_EQ(polarLoopNext(nan, {std::nan(""), 0}, 3, 5), PolarLoopStep::Diverging);  // never a move from a NaN
}

// The RA turn's halt is one :Q#: a panel Stop or a timeout during the turn owes exactly one, and Iris's own :Q#
// coming back as a STOP (Arbiter::stops -> stop()) owes none, so the loop never writes :Q# after :Q#.
TEST(SolveLinkTest, TurnHaltIsOneShot)
{
    SolveLink l;
    EXPECT_FALSE(l.takeHalt());
    l.turnStarted();
    l.stop();  // panel Stop during the turn
    EXPECT_TRUE(l.takeHalt());
    EXPECT_FALSE(l.takeHalt());
    l.stop();  // Iris's own :Q# seen as a STOP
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

// Set home from the solve: {"sync":true,"home":true} is the Sync job sending Motus's :XHS instead of :Sr/:Sd/:CM.
TEST(SolveApi, HomeFromSolve)
{
    SolveRequest q{};
    ASSERT_EQ(vpost(R"({"sync":true,"home":true})", q), SolvePost::Sync);
    EXPECT_TRUE(q.home);
    ASSERT_EQ(vpost(R"({"sync":true})", q), SolvePost::Sync);
    EXPECT_FALSE(q.home);
    EXPECT_EQ(vpost(R"({"home":true})", q), SolvePost::BadRequest);  // only with sync
    EXPECT_EQ(vpost(R"({"sync":true,"home":false})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"stop":true,"home":true})", q), SolvePost::BadRequest);
    EXPECT_EQ(vpost(R"({"exp":1,"home":true})", q), SolvePost::BadRequest);

    char cmd[32];
    ASSERT_EQ(lxBuildHomeFix(83.8221, -5.3911, cmd, sizeof(cmd)), 17u);
    EXPECT_STREQ(cmd, ":XHS20117,-19408#");
    ASSERT_GT(lxBuildHomeFix(359.9999, 90, cmd, sizeof(cmd)), 0u);
    EXPECT_STREQ(cmd, ":XHS0,324000#");  // RA rounds into the next day
    EXPECT_EQ(lxBuildHomeFix(1, 1, cmd, 8), 0u);

    EXPECT_EQ(homeFixVerdict("1,118,-34#", 10), nullptr);
    EXPECT_STREQ(homeFixVerdict("0,0,0#", 6), "homerefused");
    EXPECT_STREQ(homeFixVerdict("2,0,0#", 6), "homefar");
    EXPECT_STREQ(homeFixVerdict("3,412,-35#", 10), "homepole");
    EXPECT_STREQ(homeFixVerdict("4,600,0#", 8), "homebig");
    EXPECT_STREQ(homeFixVerdict("5,10,10#", 8), "homeside");
    EXPECT_STREQ(homeFixVerdict("6,0,0#", 6), "hometrack");
    EXPECT_STREQ(homeFixVerdict("", 0), "nohome");  // a Motus before v0.19: no reply
    EXPECT_STREQ(homeFixVerdict("#", 1), "nohome");
    EXPECT_STREQ(homeFixVerdict("9,0,0#", 6), "nohome");
}

// The true-home stage runs at every site: the verdict has no site input and the :XHS text only carries the solved
// position, so a southern Dec (-70 deg: 5 h 5 m, -252000") builds like a northern one and the replies map the same.
TEST(SolveApi, HomeFixAtASouthernSite)
{
    char cmd[32];
    ASSERT_EQ(lxBuildHomeFix(76.25, -70, cmd, sizeof(cmd)), 18u);
    EXPECT_STREQ(cmd, ":XHS18300,-252000#");
    EXPECT_EQ(homeFixVerdict("1,-40,25#", 9), nullptr);
    EXPECT_STREQ(homeFixVerdict("5,10,10#", 8), "homeside");
    EXPECT_STREQ(homeFixVerdict("4,600,0#", 8), "homebig");
}

// :XU fields 15-17 (v0.20 Motus): home per axis, site, the setup lock (0 ready, c date/time, s site, h home). A shorter
// reply (a v0.19 Motus) has no lock info: lock stays '\0' and nothing is refused for it.
TEST(PolarLock, SetupLockFromXuAndItsVerdict)
{
    XuMotors x{};
    const char *a = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0#";
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.refused, 7);
    EXPECT_EQ(x.lock, '0');
    EXPECT_EQ(lxLockVerdict(x.lock), nullptr);
    const char *b = "0,1,1,0,0,0,0,00000,11111,0,0,0,0,0,10111,1,h#";
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.lock, 'h');
    EXPECT_STREQ(lxLockVerdict(x.lock), "lockhome");
    EXPECT_STREQ(lxLockVerdict('s'), "locksite");
    EXPECT_STREQ(lxLockVerdict('c'), "noclock");  // the existing token (the ALT/AZ gate's)
    EXPECT_EQ(lxLockVerdict('x'), nullptr);  // unknown: no refusal of its own
    const char *c = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7#";  // v0.19: 14 fields
    x = XuMotors{};
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_EQ(x.refused, 7);
    EXPECT_EQ(x.lock, '\0');
    EXPECT_EQ(lxLockVerdict(x.lock), nullptr);
    const char *d = "1,1,1,0,0,0,0,00000,11111,0,0,0#";  // 12 fields
    ASSERT_TRUE(lxParseXuMotors(d, std::strlen(d), x));
    EXPECT_EQ(x.refused, -1);
    EXPECT_EQ(x.lock, '\0');
    const char *e = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,h,9,9#";  // later fields still to come
    ASSERT_TRUE(lxParseXuMotors(e, std::strlen(e), x));
    EXPECT_EQ(x.lock, 'h');
    const char *f = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,hh#";  // not one character: no lock info
    ASSERT_TRUE(lxParseXuMotors(f, std::strlen(f), x));
    EXPECT_EQ(x.lock, '\0');
}

// :XU field 16: a site set (or confirmed) since Motus's boot; the night rule trusts the longitude only then.
TEST(PolarLock, SiteSetFromXu)
{
    XuMotors x{};
    const char *a = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0#";
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.siteSet, 1);
    const char *b = "0,1,1,0,0,0,0,00000,11111,0,0,0,0,0,10111,0,s#";
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.siteSet, 0);
    const char *c = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7#";  // v0.19: no such field
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_EQ(x.siteSet, -1);
    const char *d = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,x,0#";
    ASSERT_TRUE(lxParseXuMotors(d, std::strlen(d), x));
    EXPECT_EQ(x.siteSet, -1);
}

// ---- m25 pointing model: Iris's side of :XP (docs/lx200-extensions.md) ----
// :XU field 18 (v0.22): the geometry epoch. Without it (an older Motus) no epoch is known: no :XP, no points.
TEST(PmWire, EpochFromXu)
{
    XuMotors x{};
    const char *a = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0,4#";
    ASSERT_TRUE(lxParseXuMotors(a, std::strlen(a), x));
    EXPECT_EQ(x.pmEpoch, 4);
    EXPECT_EQ(x.lock, '0');  // field 17 still read with a field after it
    EXPECT_EQ(x.siteSet, 1);
    const char *b = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,h#";  // 17 fields: no epoch
    ASSERT_TRUE(lxParseXuMotors(b, std::strlen(b), x));
    EXPECT_EQ(x.pmEpoch, -1);
    EXPECT_EQ(x.lock, 'h');
    const char *c = "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0,65535,9,9,9#";  // 21 fields: later ones ignored
    ASSERT_TRUE(lxParseXuMotors(c, std::strlen(c), x));
    EXPECT_EQ(x.pmEpoch, 65535);
    EXPECT_EQ(x.lock, '0');
    for (const char *bad : {"1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0,65536#", "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0,#",
                            "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0,-1#", "1,1,1,0,0,0,0,00000,11111,0,0,0,0,7,11111,1,0,4x#"})
    {
        ASSERT_TRUE(lxParseXuMotors(bad, std::strlen(bad), x)) << bad;
        EXPECT_EQ(x.pmEpoch, -1) << bad;
    }
}

TEST(PmWire, ParsesXprAndConvertsTheSide)
{
    XprRead r{};
    const char *a = "786405,195322,0,4,73810#";  // the doc's example: RA 14:33:47.0, Dec +54:15:22, home side
    ASSERT_TRUE(lxParseXpr(a, std::strlen(a), r));
    EXPECT_NEAR(r.raDeg, 786405 / 3600.0, 1e-12);
    EXPECT_NEAR(r.decDeg, 195322 / 3600.0, 1e-12);
    EXPECT_EQ(r.side, 1);  // wire 0 = home side = +1
    EXPECT_EQ(r.epoch, 4);
    EXPECT_NEAR(r.lstDeg, 73810 / 240.0, 1e-12);
    const char *b = "0,-324000,1,65535,0#";
    ASSERT_TRUE(lxParseXpr(b, std::strlen(b), r));
    EXPECT_EQ(r.side, -1);  // wire 1 = flipped = -1, never 0/1 into oac_pointing
    EXPECT_DOUBLE_EQ(r.decDeg, -90);
    EXPECT_EQ(r.epoch, 65535);
    for (const char *bad : {"", "#", "0#", "1296000,0,0,0,0#", "0,324001,0,0,0#", "0,0,2,0,0#", "0,0,0,65536,0#",
                            "0,0,0,0,86400#", "0,0,0,0,0", "0,0,0,0,0#x", "-1,0,0,0,0#", "0,0,-0,0,0#", "0,+5,0,0,0#",
                            "0,,0,0,0#", "0,0,0,0#", "0,0,0,0,0,0#", "0 ,0,0,0,0#", "0,0,0,0,1.5#"})
        EXPECT_FALSE(lxParseXpr(bad, std::strlen(bad), r)) << bad;
}

TEST(PmWire, PointFromARawReadAndASolve)
{
    // LST 1 h, RA_raw 23 h: H = +2 h (30 deg), across the 0/24 h wrap; solved 36" east in RA and 18" north.
    const XprRead raw{345.0, 41.0, -1, 7, 15.0};
    const PmPoint p = pmPointOf(raw, RaDec{345.01, 41.005}, 1234);
    EXPECT_NEAR(p.haDeg, 30.0, 1e-9);
    EXPECT_NEAR(p.decDeg, 41.0, 1e-12);
    EXPECT_EQ(p.side, -1);
    EXPECT_NEAR(p.dRaDeg, 0.01, 1e-9);
    EXPECT_NEAR(p.dDecDeg, 0.005, 1e-9);
    EXPECT_EQ(p.epoch, 7);
    EXPECT_EQ(p.ms, 1234u);
    const PmPoint q = pmPointOf(XprRead{359.99, -33.9, 1, 0, 0.0}, RaDec{0.01, -33.9}, 0);  // RA across 0/360
    EXPECT_NEAR(q.dRaDeg, 0.02, 1e-9);
    EXPECT_NEAR(q.haDeg, 0.01, 1e-9);
    EXPECT_EQ(q.side, 1);
}

TEST(PmWire, BuildsTermsAndTheCommit)
{
    char b[32];
    const char *want[] = {":XPT0,-312#", ":XPT1,45#", ":XPT2,0#", ":XPT3,7200#", ":XPT4,-7200#", ":XPT5,13#"};
    const double v[]   = {-312.4, 44.5, -0.4, 7199.6, -7200.4, 12.5};
    for (int k = 0; k < 6; ++k)
    {
        ASSERT_GT(lxBuildXpt(k, v[k], b, sizeof(b)), 0u) << k;
        EXPECT_STREQ(b, want[k]);
    }
    EXPECT_EQ(lxBuildXpt(6, 1, b, sizeof(b)), 0u);
    EXPECT_EQ(lxBuildXpt(-1, 1, b, sizeof(b)), 0u);
    EXPECT_EQ(lxBuildXpt(0, 7200.5, b, sizeof(b)), 0u);  // rounds past the cap
    EXPECT_EQ(lxBuildXpt(0, NAN, b, sizeof(b)), 0u);
    EXPECT_EQ(lxBuildXpt(5, -7200, b, 12), 0u);  // ":XPT5,-7200#" needs 13 bytes
    EXPECT_EQ(lxBuildXpt(5, -7200, b, 13), 12u);
    EXPECT_EQ(lxBuildXpa(65535, 3, b, sizeof(b)), 12u);
    EXPECT_STREQ(b, ":XPA65535,3#");
    EXPECT_GT(lxBuildXpa(4, 1, b, sizeof(b)), 0u);
    EXPECT_STREQ(b, ":XPA4,1#");
    EXPECT_EQ(lxBuildXpa(4, 0, b, sizeof(b)), 0u);  // no side: never sent, keep collecting
    EXPECT_EQ(lxBuildXpa(4, 4, b, sizeof(b)), 0u);
}

TEST(PmWire, PushOnlyWhenMotusLacksIt)
{
    Pointing::Fit f{};
    f.ok    = true;
    f.group = 'A';
    f.sides = 1;
    f.t.v[0] = 100;
    f.t.v[1] = -50;
    oac_pointing::Terms sent{};
    sent.v[0] = 100;
    sent.v[1] = -50;
    EXPECT_TRUE(pmPushDue(f, false, false, sent, 1));   // Motus holds none of ours
    EXPECT_FALSE(pmPushDue(f, false, true, sent, 1));   // the same
    EXPECT_FALSE(pmPushDue(f, true, false, sent, 1));   // Off
    EXPECT_TRUE(pmPushDue(f, false, true, sent, 3));    // another side mask
    f.t.v[1] = -55;
    EXPECT_FALSE(pmPushDue(f, false, true, sent, 1));   // 5": not more than the threshold
    f.t.v[1] = -56;
    EXPECT_TRUE(pmPushDue(f, false, true, sent, 1));
    f.sides = 0;
    EXPECT_FALSE(pmPushDue(f, false, false, sent, 0));  // no side: never
    f.sides = 1;
    f.ok    = false;
    EXPECT_FALSE(pmPushDue(f, false, false, sent, 1));  // no fit: Motus keeps what it has
}

TEST(PmWire, PostActions)
{
    SolveRequest q{};
    ASSERT_EQ(vpost(R"({"pm":"on"})", q), SolvePost::Pm);
    EXPECT_EQ(q.pm, 'n');
    ASSERT_EQ(vpost(R"({"pm":"off"})", q), SolvePost::Pm);
    EXPECT_EQ(q.pm, 'f');
    ASSERT_EQ(vpost(R"({"pm":"clear"})", q), SolvePost::Pm);
    EXPECT_EQ(q.pm, 'c');
    for (const char *bad : {R"({"pm":"On"})", R"({"pm":""})", R"({"pm":true})", R"({"pm":"clear","stop":true})",
                            R"({"pm":"on","sync":true})", R"({"pm":"off","exp":2})", R"({"pm":"on","alt":true,"run":1})",
                            R"({"pm":"on","lease":true})", R"({"pm":"averyverylongvalue"})", R"({"pm":"on","pm":"off"})"})
        EXPECT_EQ(vpost(bad, q), SolvePost::BadRequest) << bad;
}

// The GET /api/cam/solve body with the pm object: the fullest status and the fullest pm fit hw/Solve getSolve's buffer.
TEST(PmWire, StatusBodyWithPmFits)
{
    SolveStatus s{};
    s.state      = SolveState::Failed;
    s.error      = "diverging";
    s.solved     = true;
    s.hasMount   = true;
    s.now        = {359.99999, -89.99999};
    s.rot        = 359.99;
    s.scale      = 99.9999;
    s.stars      = 99999;
    s.matched    = 99999;
    s.rms        = 9999.99;
    s.seconds    = 9999.9;
    s.dRa        = s.dDec = -9999.99;
    s.sync       = SyncState::Failed;
    s.syncError  = "homerefused";
    s.polar      = true;
    s.polarStep  = 11;
    s.failStep   = 11;
    s.polarKnown = true;
    s.polarAlt = s.polarAz = -9999.9;
    s.polarAngle = -90;
    s.polarRun   = 4294967295u;
    s.autoRound  = 5;
    s.autoRounds = 5;
    s.exp        = 26.8;
    s.gain       = 64;
    s.homeFixed  = true;
    s.homeRa = s.homeDec = -9999.9;
    s.iv         = 4294967295u;
    PmStatus pm{};
    pm.on      = true;
    pm.finder  = true;
    pm.points  = 64;
    pm.epoch   = 65535;
    pm.fit.ok  = true;
    pm.fit.group = 'C';
    pm.fit.used  = 64;
    pm.fit.sides = 3;
    for (float &t : pm.fit.t.v)
        t = -7200;
    pm.fit.rms0 = pm.fit.rms1 = 999.99;
    char out[1024];
    ASSERT_TRUE(solveStatusPmJson(s, &pm, out, sizeof(out)));
    const std::string j = out;
    EXPECT_NE(j.find(R"(,"pm":{"on":true,"state":"fit")"), std::string::npos) << j;
    EXPECT_EQ(j.substr(j.size() - 2), "}}");
    EXPECT_LT(j.size() + 64, sizeof(out)) << j.size();  // room to spare
    s = SolveStatus{};
    ASSERT_TRUE(solveStatusPmJson(s, nullptr, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"idle","stars":0,"sync":"idle"})");
    // No room for the pm object: the plain status, not a failed body.
    ASSERT_TRUE(solveStatusPmJson(s, &pm, out, 60));
    EXPECT_STREQ(out, R"({"state":"idle","stars":0,"sync":"idle"})");
}
