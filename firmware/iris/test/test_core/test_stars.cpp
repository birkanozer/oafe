#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/Stars.hpp"
#include "core/Tycho.hpp"

using namespace iris;
using namespace iris::stars;

namespace
{
// A small stars.bin and stars.ids of made-up stars for the readers (the builders are app/catwork.js and make_catalog.py):
// 2 degree bands of 2 degree cells, the stars of a tile bright first, the Tycho ID "tyc1-1-1".
struct Rec
{
    uint32_t tile;
    int16_t mag;
    uint16_t x, y;
    uint32_t tyc;
};
std::vector<CatBand> bands()
{
    std::vector<CatBand> b;
    uint32_t first = 0;
    for (int d = -90; d < 90; d += 2)
    {
        const double edge = std::min(std::abs(d), std::abs(d + 2)) * M_PI / 180;
        b.push_back({first, static_cast<uint32_t>(std::max(1.0, std::ceil(180 * std::cos(edge))))});
        first += b.back().cells;
    }
    return b;
}
Rec star(double ra, double dec, double vt, int tyc1)
{
    const int b        = static_cast<int>((dec + 90) / 2);
    const CatBand band = bands()[b];
    const double w     = 360.0 / band.cells;
    const uint32_t c   = static_cast<uint32_t>(ra / w);
    return {band.first + c, static_cast<int16_t>(std::lround(vt * 1000)), static_cast<uint16_t>(std::lround((ra - c * w) / w * 65535)),
            static_cast<uint16_t>(std::lround((dec + 90 - 2 * b) / 2 * 65535)), static_cast<uint32_t>(tyc1) << 17 | 1u << 3 | 1u};
}
void put(std::vector<uint8_t> &v, uint32_t x, int n = 4)
{
    for (int i = 0; i < n; ++i)
        v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}
void put(std::vector<uint8_t> &v, float f)
{
    uint32_t x;
    std::memcpy(&x, &f, 4);
    put(v, x);
}
void put(std::vector<uint8_t> &v, const char *s, size_t n)
{
    v.insert(v.end(), s, s + std::strlen(s));
    v.resize(v.size() + n - std::strlen(s));
}
void write(std::vector<Rec> recs, std::vector<uint8_t> &bin, std::vector<uint8_t> &ids)
{
    std::sort(recs.begin(), recs.end(), [](const Rec &a, const Rec &b) { return a.tile != b.tile ? a.tile < b.tile : a.mag < b.mag; });
    const auto bs        = bands();
    const uint32_t n     = static_cast<uint32_t>(recs.size()), tiles = bs.back().first + bs.back().cells;
    put(bin, "OACSTAR1", 8);
    for (uint32_t x : {1u, n, static_cast<uint32_t>(bs.size()), tiles})
        put(bin, x);
    put(bin, 2.0f);
    put(bin, 12.0f);
    put(bin, "made up", 32);
    for (const CatBand &b : bs)
    {
        put(bin, b.first);
        put(bin, b.cells);
    }
    for (uint32_t t = 0, k = 0; t <= tiles; ++t)
    {
        while (k < n && recs[k].tile < t)
            ++k;
        put(bin, k);
    }
    put(ids, "OACTYCID", 8);
    put(ids, 1u);
    put(ids, n);
    for (const Rec &r : recs)
    {
        for (uint16_t x : {r.x, r.y, static_cast<uint16_t>(r.mag), uint16_t{0x8000}})  // no colour
            put(bin, x, 2);
        put(ids, r.tyc);
    }
}

struct Mem
{
    std::vector<uint8_t> bytes;
    static bool read(void *ctx, uint64_t off, uint8_t *buf, size_t n)
    {
        const auto *m = static_cast<const Mem *>(ctx);
        if (off > m->bytes.size() || n > m->bytes.size() - off)
            return false;
        std::memcpy(buf, m->bytes.data() + off, n);
        return true;
    }
};

struct Files
{
    Mem bin, ids;
    explicit Files(const std::vector<Rec> &recs) { write(recs, bin.bytes, ids.bytes); }
};

std::unique_ptr<Cone> run(Files &f, double ra, double dec, double r, bool ids = true)
{
    auto c = std::make_unique<Cone>();
    EXPECT_EQ(search(*c, Mem::read, &f.bin, f.bin.bytes.size(), {ra, dec}, r), nullptr);
    if (ids)
    {
        uint32_t stars = 0;
        std::memcpy(&stars, f.bin.bytes.data() + 12, 4);
        EXPECT_TRUE(readIds(*c, Mem::read, &f.ids, f.ids.bytes.size(), stars));
    }
    return c;
}
}  // namespace

TEST(StarsTest, BrightestToMag11WithinTheRadius)
{
    std::vector<Rec> recs = {
        star(83.80, -5.40, 10.9, 1), star(83.81, -5.40, 11.0, 2), star(83.82, -5.40, 11.1, 3),  // mag cut at 11.0
        star(83.80, -5.38, 2.5, 4), star(85.50, -5.40, 3.0, 5),  // the second is 1.7 deg away: outside r 1
    };
    Files f(recs);
    auto c = run(f, 83.80, -5.40, 1.0);
    ASSERT_EQ(c->n, 3);
    EXPECT_NEAR(c->stars[0].mag, 2.5f, 1e-4);  // bright first
    EXPECT_NEAR(c->stars[1].mag, 10.9f, 1e-4);
    EXPECT_NEAR(c->stars[2].mag, 11.0f, 1e-4);
    char t[24];
    tycho::tycText(c->stars[0].tyc, t);
    EXPECT_STREQ(t, "4-1-1");
    EXPECT_NEAR(c->stars[0].ra, 83.80f, 1e-4);
    EXPECT_NEAR(c->stars[0].dec, -5.38f, 1e-4);
}

TEST(StarsTest, AtMost300Brightest)
{
    std::vector<Rec> recs;
    for (int i = 0; i < 450; ++i)  // spread over several tiles, magnitudes not in tile order
        recs.push_back(star(100.0 + (i % 30) * 0.05, 20.0 + (i / 30) * 0.05, 4.0 + ((i * 37) % 450) * 0.01, i + 1));
    Files f(recs);
    auto c = run(f, 100.7, 20.35, 2.0);
    ASSERT_EQ(c->n, kMaxStars);
    for (int i = 1; i < c->n; ++i)
        EXPECT_LE(c->stars[i - 1].mag, c->stars[i].mag);
    EXPECT_NEAR(c->stars[0].mag, 4.0f, 1e-4);
    EXPECT_NEAR(c->stars[kMaxStars - 1].mag, 6.99f, 1e-4);  // the 300th of 4.00, 4.01, ...
    // Every kept star has its own ID, read from stars.ids at its index.
    for (int i = 0; i < c->n; ++i)
    {
        const int tyc1 = static_cast<int>(c->stars[i].tyc >> 17);
        ASSERT_GE(tyc1, 1);
        EXPECT_NEAR(recs[tyc1 - 1].mag / 1000.0, c->stars[i].mag, 1e-3);
    }
}

TEST(StarsTest, RaWrapsAndPoles)
{
    std::vector<Rec> recs = {
        star(359.8, 10.0, 5.0, 1), star(0.3, 10.0, 6.0, 2), star(2.0, 10.0, 7.0, 3),         // around RA 0
        star(200.0, 89.8, 5.0, 4), star(20.0, 89.6, 6.0, 5), star(180.0, 88.9, 7.0, 6),     // the north pole
        star(10.0, -89.9, 5.0, 7), star(190.0, -89.9, 6.0, 8),                               // the south pole
    };
    Files f(recs);
    auto c = run(f, 0.5, 10.0, 1.0);
    ASSERT_EQ(c->n, 2);  // 359.8 (0.69 deg) and 0.3; 2.0 is 1.48 deg away
    EXPECT_EQ(c->stars[0].tyc >> 17, 1u);
    EXPECT_EQ(c->stars[1].tyc >> 17, 2u);
    c = run(f, 0.0, 89.5, 1.0);
    ASSERT_EQ(c->n, 2);  // 89.8 at RA 200 (0.7 deg over the pole) and 89.6 at RA 20; 88.9 at RA 180 is 1.6 deg
    EXPECT_EQ(c->stars[0].tyc >> 17, 4u);
    EXPECT_EQ(c->stars[1].tyc >> 17, 5u);
    c = run(f, 100.0, -90.0, 0.5);
    EXPECT_EQ(c->n, 2);
}

TEST(StarsTest, IdsOnlyWhenTheSidecarMatches)
{
    Files f({star(50.0, 0.0, 5.0, 9), star(50.1, 0.0, 6.0, 10)});
    auto c = std::make_unique<Cone>();
    ASSERT_EQ(search(*c, Mem::read, &f.bin, f.bin.bytes.size(), {50.0, 0.0}, 1.0), nullptr);
    EXPECT_FALSE(readIds(*c, Mem::read, &f.ids, f.ids.bytes.size(), 3));  // another stars.bin's count
    EXPECT_EQ(c->stars[0].tyc, 0u);
    Mem cut = f.ids;
    cut.bytes.pop_back();
    EXPECT_FALSE(readIds(*c, Mem::read, &cut, cut.bytes.size(), 2));  // cut short
    EXPECT_TRUE(readIds(*c, Mem::read, &f.ids, f.ids.bytes.size(), 2));
    EXPECT_EQ(c->stars[0].tyc >> 17, 9u);
    EXPECT_EQ(c->stars[1].tyc >> 17, 10u);
    // A file that is not a stars.bin, or a read past its end, is refused.
    Mem bad = f.bin;
    bad.bytes[0] = 'X';
    EXPECT_STREQ(search(*c, Mem::read, &bad, bad.bytes.size(), {50.0, 0.0}, 1.0), "catalog");
    EXPECT_STREQ(search(*c, Mem::read, &f.bin, f.bin.bytes.size() + 8, {50.0, 0.0}, 1.0), "catalog");
}

TEST(StarsTest, ProperNamesByPosition)
{
    // A name 60" from a star of its magnitude, one 200" off, one whose magnitude is 2 off, two near one star.
    const double as = 1.0 / 3600;
    Files f({star(150.0, 30.0, 4.0, 1), star(150.3, 30.0, 6.0, 2), star(150.6, 30.0, 8.0, 3), star(150.6 + 30 * as, 30.0, 8.2, 4)});
    const ProperName names[] = {{"Near", 150.0 + 60 * as / std::cos(30 * M_PI / 180), 30.0, 4.3f, 0, 0},
                                {"Far", 150.3, 30.0 + 200 * as, 6.0f, 0, 0},
                                {"Dim", 150.0, 30.0, 6.1f, 0, 0},
                                {"Pair", 150.6 + 25 * as, 30.0, 8.1f, 0, 0}};
    auto c = run(f, 150.3, 30.0, 1.0);
    matchNames(*c, names, 4, {150.3, 30.0}, 1.0);
    ASSERT_EQ(c->n, 4);
    EXPECT_EQ(c->stars[0].name, 0);   // Near -> the mag 4 star
    EXPECT_EQ(c->stars[1].name, -1);  // Far is 200" off; Dim is 2 mag off the mag 4 star and too far from the others
    EXPECT_EQ(c->stars[2].name, -1);  // the 8.0 star at 150.6: Pair is nearer the 8.2 one
    EXPECT_EQ(c->stars[3].name, 3);
    // The real table: Vega is there.
    size_t n = 0;
    const ProperName *t = properNames(n);
    ASSERT_GT(n, 400u);
    bool vega = false;
    for (size_t i = 0; i < n; ++i)
        vega = vega || std::strcmp(t[i].name, "Vega") == 0;
    EXPECT_TRUE(vega);
}

// A fast mover is matched at stars.bin's epoch: Barnard's Star (10.4"/yr) from the real table, against a star at its
// 2027 position worked out from SIMBAD's J2000 position (269.452077, +4.693365) and proper motion, not from the
// table. Without the motion the name is 280" off (369" with the list's epoch-1991.25 row).
TEST(StarsTest, FastMoverMatchedAtTheCatalogEpoch)
{
    size_t n = 0;
    const ProperName *t = properNames(n);
    const ProperName *b = nullptr;
    for (size_t i = 0; i < n; ++i)
        if (std::strcmp(t[i].name, "Barnard's Star") == 0)
            b = &t[i];
    ASSERT_NE(b, nullptr);
    const double years = tycho::kEpoch - 2000.0;
    const double dec   = 4.693365 + 10362.394 * years / 3.6e6;
    const double ra    = 269.452077 - 801.551 * years / 3.6e6 / std::cos(4.693365 * M_PI / 180);
    Files f({star(ra, dec, 9.7, 1), star(ra + 0.05, dec, 9.6, 2)});
    auto c = run(f, ra, dec, 1.0);
    matchNames(*c, b, 1, {ra, dec}, 1.0);
    ASSERT_EQ(c->n, 2);
    for (int i = 0; i < c->n; ++i)
        EXPECT_EQ(c->stars[i].name, std::fabs(c->stars[i].ra - ra) < 1e-4 ? 0 : -1) << i;
}

TEST(StarsTest, RadiusCappedByTheField)
{
    EXPECT_DOUBLE_EQ(coneCap(0), kFieldMaxRadius);  // no optics: the field cap
    // 1.5"/px over the 2556x1920 frame: a 1.33 deg diagonal is the cap.
    EXPECT_NEAR(coneCap(1.5), 1.5 * std::hypot(2556.0, 1920.0) / 3600, 1e-9);
    EXPECT_DOUBLE_EQ(coneCap(50), kFieldMaxRadius);  // a wide field never passes the field cap
    Files f({star(10.0, 0.0, 5.0, 1)});
    auto c = run(f, 10.0, 0.0, 1.0);
    EXPECT_EQ(c->fileStars, 1u);  // stars.bin's count, for the stars.ids check
}

TEST(StarsTest, QueryValidated)
{
    RaDec c{};
    double r = 0;
    ASSERT_TRUE(queryOk("83.82", "-5.39", "0.8", c, r));
    EXPECT_DOUBLE_EQ(c.ra, 83.82);
    EXPECT_DOUBLE_EQ(c.dec, -5.39);
    EXPECT_DOUBLE_EQ(r, 0.8);
    ASSERT_TRUE(queryOk("360", "90", "12", c, r));
    EXPECT_DOUBLE_EQ(c.ra, 0.0);        // 360 is 0
    EXPECT_DOUBLE_EQ(r, 10.0);          // capped at the Wide chart's radius
    EXPECT_DOUBLE_EQ(kMaxRadius, 10.0);
    ASSERT_TRUE(queryOk("0", "0", "9.5", c, r));
    EXPECT_DOUBLE_EQ(r, 9.5);
    for (const char *bad : {"", "abc", "1e2", "nan", "inf", "0x10", "-0.1", "360.01", "1.2.3", "12345678901234567"})
        EXPECT_FALSE(queryOk(bad, "0", "1", c, r)) << bad;
    for (const char *bad : {"-90.5", "91", ""})
        EXPECT_FALSE(queryOk("10", bad, "1", c, r)) << bad;
    for (const char *bad : {"0", "-1", ""})
        EXPECT_FALSE(queryOk("10", "0", bad, c, r)) << bad;
}

namespace
{
// A stars.bin of 90 bands of 2 deg with 90 RA cells each (make_catalog.py's cells are fewer toward the pole, so a real
// 10 deg cone needs under 200 tiles; this one is dense) and one star in the last tile: a Wide cone at the pole needs
// 540 tiles, over kMaxTiles.
Mem denseBands()
{
    const uint32_t bands = 90, cells = 90, tiles = bands * cells;
    Mem m;
    m.bytes.assign(kCatHeaderBytes + 8u * bands + 4u * (tiles + 1) + kCatStarBytes, 0);
    auto put32 = [&](size_t at, uint32_t v) { std::memcpy(&m.bytes[at], &v, 4); };
    const float deg = 2.0f, mag = 12.0f;
    std::memcpy(m.bytes.data(), "OACSTAR1", 8);
    put32(8, 1);
    put32(12, 1);
    put32(16, bands);
    put32(20, tiles);
    std::memcpy(&m.bytes[24], &deg, 4);
    std::memcpy(&m.bytes[28], &mag, 4);
    for (uint32_t b = 0; b < bands; ++b)
    {
        put32(kCatHeaderBytes + 8 * b, b * cells);
        put32(kCatHeaderBytes + 8 * b + 4, cells);
    }
    put32(kCatHeaderBytes + 8u * bands + 4u * tiles, 1);  // the last start: the one star is in the last tile
    return m;
}
}  // namespace

TEST(StarsTest, WideConeNearThePoleShrinksUntilItFits)
{
    Mem f = denseBands();
    auto c = std::make_unique<Cone>();
    ASSERT_STREQ(search(*c, Mem::read, &f, f.bytes.size(), {0.0, 89.0}, 10.0), "tiles");  // over kMaxTiles
    double r = 10.0;
    ASSERT_EQ(searchFit(*c, Mem::read, &f, f.bytes.size(), {0.0, 89.0}, r), nullptr);
    EXPECT_NEAR(r, 7.0, 1e-9);  // one shrink fits
    r = 3.0;  // a cone that fits is not touched
    ASSERT_EQ(searchFit(*c, Mem::read, &f, f.bytes.size(), {83.0, 0.0}, r), nullptr);
    EXPECT_DOUBLE_EQ(r, 3.0);
    r = 1e6;  // never fits within the tries: the error stays
    ASSERT_STREQ(searchFit(*c, Mem::read, &f, f.bytes.size(), {0.0, 89.0}, r), "tiles");
}

TEST(StarsTest, JsonBody)
{
    Files f({star(279.2347, 38.7837, 0.1, 9537)});
    const ProperName names[] = {{"Vega", 279.234735, 38.783689, 0.03f, 0, 0}};
    auto c = run(f, 279.0, 38.5, 1.0);
    matchNames(*c, names, 1, {279.0, 38.5}, 1.0);
    char out[512];
    ASSERT_GT(json(*c, {279.0, 38.5}, 1.0, true, names, out, sizeof(out)), 0u);
    char want[256];
    std::snprintf(want, sizeof(want),
                  "{\"ok\":true,\"ra\":279.00000,\"dec\":38.50000,\"r\":1.000,\"ids\":true,\"count\":1,\"stars\":["
                  "{\"ra\":%.4f,\"dec\":%.4f,\"mag\":0.10,\"tyc\":\"9537-1-1\",\"name\":\"Vega\"}]}",
                  c->stars[0].ra, c->stars[0].dec);
    EXPECT_STREQ(out, want);
    EXPECT_NE(std::strstr(out, "\"ra\":279.234"), nullptr) << out;  // 0.36" steps (stars.bin holds about 0.1")
    ASSERT_GT(json(*c, {279.0, 38.5}, 1.0, false, names, out, sizeof(out)), 0u);
    EXPECT_EQ(std::strstr(out, "tyc"), nullptr);  // no stars.ids: no IDs
    EXPECT_EQ(json(*c, {279.0, 38.5}, 1.0, true, names, out, 60), 0u);
    // The worst case fits Iris's body buffer.
    Cone big{};
    big.n = kMaxStars;
    for (int i = 0; i < kMaxStars; ++i)
        big.stars[i] = {-359.99999f, -89.99999f, -10.0f, 0, 9537u << 17 | 12121u << 3 | 4u, 0};
    const ProperName longName[] = {{"Polaris Australis", 0, 0, 0, 0, 0}};
    std::vector<char> body(kBodyMax);
    EXPECT_GT(json(big, {0, 0}, 5, true, longName, body.data(), body.size()), 0u);
}

// The plate solver loads its catalog through the same walk (hw/Solve catJob): a per-tile cap reads only the brightest
// records of each tile, in file order (brightest first), and a visitor may end the walk ("stop": catstars).
TEST(StarsTest, CatWalkPerTileCapAndStop)
{
    std::vector<Rec> recs = {star(83.80, -5.40, 9.0, 1), star(83.81, -5.41, 4.0, 2), star(83.82, -5.42, 7.0, 3),
                                    star(83.83, -5.43, 6.0, 4)};
    Files f(recs);
    CatFile cf{};
    ASSERT_TRUE(catParseHeader(f.bin.bytes.data(), f.bin.bytes.size(), cf));
    struct Take : CatVisit
    {
        uint32_t limit = 2;
        int abortAt    = -1;
        std::vector<float> mags;
        uint32_t cap(const CatTile &) override { return limit; }
        int star(const CatTile &, const CatStar &s, uint32_t) override
        {
            if (static_cast<int>(mags.size()) == abortAt)
                return -1;
            mags.push_back(s.mag);
            return 1;
        }
    } take;
    std::vector<CatBand> bands(cf.bands);
    std::vector<CatTile> tiles(64);
    uint8_t io[64];
    int nt = 0;
    ASSERT_EQ(catWalk(cf, Mem::read, &f.bin, bands.data(), cf.bands, tiles.data(), 64, nt, io, sizeof(io), {83.8, -5.4},
                      0.2, take),
              nullptr);
    ASSERT_GE(nt, 1);
    ASSERT_EQ(take.mags.size(), 2u);  // one tile holds all four: its two brightest
    EXPECT_NEAR(take.mags[0], 4.0f, 1e-3);
    EXPECT_NEAR(take.mags[1], 6.0f, 1e-3);
    Take stop;
    stop.limit   = UINT32_MAX;
    stop.abortAt = 3;
    EXPECT_STREQ(catWalk(cf, Mem::read, &f.bin, bands.data(), cf.bands, tiles.data(), 64, nt, io, sizeof(io),
                         {83.8, -5.4}, 0.2, stop),
                 "stop");
    EXPECT_EQ(stop.mags.size(), 3u);
    EXPECT_STREQ(catWalk(cf, Mem::read, &f.bin, bands.data(), cf.bands - 1, tiles.data(), 64, nt, io, sizeof(io),
                         {83.8, -5.4}, 0.2, take),
                 "catalog");  // more bands than room
}
