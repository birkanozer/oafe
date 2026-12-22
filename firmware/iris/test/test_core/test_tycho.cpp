#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/Catalog.hpp"
#include "core/Tycho.hpp"
#include "tycho_fixture.inc"

using namespace iris;
using namespace iris::tycho;

namespace
{
struct Collect
{
    bool suppl;
    std::vector<Rec> recs;
    static void line(void *ctx, const char *l, size_t n)
    {
        auto *c = static_cast<Collect *>(ctx);
        Rec r{};
        if (parseLine(l, n, c->suppl, r))
            c->recs.push_back(r);
    }
};

std::vector<Rec> parseAll(const char *text, bool suppl, size_t piece)
{
    Collect c{suppl, {}};
    Lines lines;
    const size_t n = std::strlen(text);
    for (size_t i = 0; i < n; i += piece)
        lines.feed(reinterpret_cast<const uint8_t *>(text) + i, std::min(piece, n - i), Collect::line, &c);
    lines.flush(Collect::line, &c);
    return c.recs;
}

std::string hex(const uint8_t *p, size_t n)
{
    static const char *d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i)
    {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

unsigned long long fnv(const std::vector<uint8_t> &v)
{
    unsigned long long h = 0xCBF29CE484222325ULL;
    for (uint8_t x : v)
        h = (h ^ x) * 0x100000001B3ULL;
    return h;
}
}  // namespace

TEST(TychoTest, SameFileAsMakeCatalog)
{
    for (size_t piece : {size_t{100000}, size_t{1}, size_t{97}})
    {
        std::vector<Rec> recs = parseAll(kFixtureMain, false, piece);
        const std::vector<Rec> sup = parseAll(kFixtureSuppl, true, piece);
        recs.insert(recs.end(), sup.begin(), sup.end());
        ASSERT_EQ(recs.size(), kFixtureStars) << piece;
        std::vector<uint8_t> ids;
        const std::vector<uint8_t> f = buildInMemory(recs, &ids);
        EXPECT_EQ(hex(ids.data(), ids.size()), kFixtureIds);  // stars.ids: same order as stars.bin, ties by the ID
        uint32_t idStars = 0;
        EXPECT_TRUE(idsCheckHead(ids.data(), ids.size(), ids.size(), idStars));
        EXPECT_EQ(idStars, kFixtureStars);
        ASSERT_EQ(f.size(), kFixtureSize);
        EXPECT_EQ(hex(f.data(), 64), kFixtureHead);
        EXPECT_EQ(hex(f.data() + f.size() - 8 * kFixtureStars, 8 * kFixtureStars), kFixtureBody);
        EXPECT_EQ(fnv(f), kFixtureFnv);
        CatFile cf{};
        EXPECT_TRUE(catapi::checkHead(f.data(), f.size(), f.size(), cf));
    }
}

TEST(TychoTest, LayoutAsTheScript)
{
    const Layout &L = layout();
    EXPECT_EQ(L.bands.size(), 90u);
    EXPECT_EQ(L.tiles, 10536u);  // make_catalog.py's count
    EXPECT_EQ(L.bands[44].cells, 180u);
    EXPECT_EQ(L.bands[45].cells, 180u);
    EXPECT_EQ(L.bands[0].cells, 7u);
    EXPECT_EQ(L.bands[44].first, 5088u);
}

TEST(TychoTest, FieldsReadAsPythonFloat)
{
    double v = 0;
    ASSERT_TRUE(fieldNum("  83.82208333", 13, v));
    EXPECT_EQ(v, 83.82208333);
    ASSERT_TRUE(fieldNum(" -1223.1", 8, v));
    EXPECT_EQ(v, -1223.1);
    ASSERT_TRUE(fieldNum("12.000\n", 7, v));
    EXPECT_EQ(v, 12.0);
    EXPECT_FALSE(fieldNum("      ", 6, v));
    EXPECT_FALSE(fieldNum("1.2.3", 5, v));
    EXPECT_FALSE(fieldNum("-", 1, v));
    EXPECT_FALSE(fieldNum("1234567890.1234567", 18, v));  // more digits than a double holds exactly
}

TEST(TychoTest, RecordsPackBothWays)
{
    const Rec r{10535, -1088, 65535, 1, -32767, packTyc(9537, 12121, 4)};
    uint8_t b[kRecBytes];
    packRec(r, b);
    const Rec q = unpackRec(b);
    EXPECT_EQ(q.tile, r.tile);
    EXPECT_EQ(q.mag, r.mag);
    EXPECT_EQ(q.x, r.x);
    EXPECT_EQ(q.y, r.y);
    EXPECT_EQ(q.col, r.col);
    EXPECT_EQ(q.tyc, r.tyc);
    EXPECT_TRUE(recLess({1, 5, 4, 0, 0, 7}, {1, 5, 4, 0, 0, 8}));  // a full tie: the Tycho ID decides
    EXPECT_TRUE(recLess({1, 5, 0, 0, 0, 0}, {2, 1, 0, 0, 0, 0}));
    EXPECT_TRUE(recLess({1, 5, 0, 0, 0, 0}, {1, 6, 0, 0, 0, 0}));
    EXPECT_TRUE(recLess({1, 5, 3, 9, 0, 0}, {1, 5, 4, 0, 0, 0}));
    EXPECT_FALSE(recLess({1, 5, 4, 0, 0, 0}, {1, 5, 4, 0, 0, 0}));
}

TEST(TychoTest, LongLinesAreCut)
{
    std::string text(Lines::kMaxLine + 150, 'x');
    text += "\nab\n";
    struct C
    {
        std::vector<size_t> lens;
        static void f(void *c, const char *, size_t n) { static_cast<C *>(c)->lens.push_back(n); }
    } c;
    Lines l;
    l.feed(reinterpret_cast<const uint8_t *>(text.data()), text.size(), C::f, &c);
    ASSERT_EQ(c.lens.size(), 2u);
    EXPECT_EQ(c.lens[0], Lines::kMaxLine);
    EXPECT_EQ(c.lens[1], 2u);
}

TEST(TychoTest, GzipHeaders)
{
    const uint8_t plain[] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3, 0xAA};
    EXPECT_EQ(gzipHeader(plain, sizeof(plain)), 10);
    const uint8_t named[] = {0x1f, 0x8b, 8, 8, 0, 0, 0, 0, 0, 3, 't', 'y', 'c', 0, 0xAA};
    EXPECT_EQ(gzipHeader(named, sizeof(named)), 14);
    EXPECT_EQ(gzipHeader(named, 12), 0);  // the name goes on
    const uint8_t extra[] = {0x1f, 0x8b, 8, 4 | 2, 0, 0, 0, 0, 0, 3, 2, 0, 'a', 'b', 0x11, 0x22};
    EXPECT_EQ(gzipHeader(extra, sizeof(extra)), 16);
    const uint8_t notGz[] = {'P', 'K', 3, 4, 0, 0, 0, 0, 0, 0};
    EXPECT_EQ(gzipHeader(notGz, sizeof(notGz)), -1);
    EXPECT_EQ(gzipHeader(plain, 5), 0);
}

TEST(TychoTest, RangesFitTheBuffer)
{
    const std::vector<uint32_t> counts = {5, 5, 5, 20, 0, 1, 9};
    const auto r = planRanges(counts, 10);
    ASSERT_EQ(r.size(), 4u);
    EXPECT_EQ(r[0].first, 0u);
    EXPECT_EQ(r[0].end, 2u);
    EXPECT_EQ(r[1].first, 2u);
    EXPECT_EQ(r[1].end, 3u);
    EXPECT_EQ(r[2].first, 3u);  // bigger than the buffer: on its own
    EXPECT_EQ(r[2].end, 4u);
    EXPECT_EQ(r[3].first, 4u);
    EXPECT_EQ(r[3].end, 7u);
    EXPECT_EQ(r[3].stars, 10u);
    EXPECT_TRUE(planRanges({}, 10).empty());
}

TEST(TychoTest, TychoIds)
{
    EXPECT_EQ(packTyc(1, 1, 1), (1u << 17) | (1u << 3) | 1u);
    EXPECT_EQ(packTyc(9537, 12121, 4) >> 31, 0u);  // 31 bits
    EXPECT_EQ(packTyc(0, 1, 1), 0u);               // out of range: none
    EXPECT_EQ(packTyc(16384, 1, 1), 0u);
    EXPECT_EQ(packTyc(1, 1, 8), 0u);
    char t[24];
    tycText(packTyc(1234, 5678, 1), t);
    EXPECT_STREQ(t, "1234-5678-1");
    tycText(packTyc(9537, 12121, 4), t);
    EXPECT_STREQ(t, "9537-12121-4");
    tycText(0, t);
    EXPECT_STREQ(t, "");
    // From a record line: bytes 1-12 "TYC1 TYC2 TYC3".
    Rec r{};
    std::string line(206, ' ');
    line.replace(0, 12, "1234 05678 2");
    line.replace(15, 12, " 83.82208333");
    line.replace(28, 12, " -5.39111111");
    line.replace(123, 6, " 6.810");
    ASSERT_TRUE(parseLine(line.c_str(), line.size(), false, r));
    EXPECT_EQ(r.tyc, packTyc(1234, 5678, 2));
    line.replace(0, 12, "     05678 2");  // no TYC1: no ID, the star stays
    ASSERT_TRUE(parseLine(line.c_str(), line.size(), false, r));
    EXPECT_EQ(r.tyc, 0u);
}

TEST(TychoTest, IdsHeaderAddsUp)
{
    uint8_t h[kIdsHeadBytes];
    idsHeader(1000, h);
    uint32_t n = 0;
    EXPECT_TRUE(idsCheckHead(h, sizeof(h), kIdsHeadBytes + 4 * 1000, n));
    EXPECT_EQ(n, 1000u);
    EXPECT_FALSE(idsCheckHead(h, sizeof(h), kIdsHeadBytes + 4 * 1000 + 1, n));  // cut or padded
    EXPECT_FALSE(idsCheckHead(h, sizeof(h) - 1, kIdsHeadBytes + 4 * 1000, n));
    h[0] = 'X';
    EXPECT_FALSE(idsCheckHead(h, sizeof(h), kIdsHeadBytes + 4 * 1000, n));
}

TEST(TychoTest, RetiredIdsMagicIsRefused)
{
    uint8_t h[kIdsHeadBytes];
    idsHeader(1000, h);
    uint32_t n = 0;
    ASSERT_EQ(std::memcmp(h, "OACTYCID", 8), 0);
    std::memcpy(h, "OAETYCID", 8);
    EXPECT_FALSE(idsCheckHead(h, sizeof(h), kIdsHeadBytes + 4 * 1000, n));
}
