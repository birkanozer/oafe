#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/Objects.hpp"
#include "core/Tycho.hpp"
#include "objects_fixture.inc"

using namespace iris;
using namespace iris::objects;

namespace
{
std::vector<std::string> fixtureLines()
{
    std::vector<std::string> out;
    std::string cur;
    for (const char *p = kObjFixture; *p; ++p)
    {
        if (*p == '\n')
        {
            out.push_back(cur);
            cur.clear();
        }
        else
            cur += *p;
    }
    return out;
}

std::vector<uint8_t> fixtureFile()
{
    const auto lines = fixtureLines();
    std::vector<const char *> ptrs;
    for (const auto &l : lines)
        ptrs.push_back(l.c_str());
    return buildInMemory(ptrs);
}

std::string hex(const std::vector<uint8_t> &v)
{
    static const char *d = "0123456789abcdef";
    std::string s;
    for (uint8_t x : v)
    {
        s += d[x >> 4];
        s += d[x & 15];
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

Obj row(const char *line)
{
    Obj o;
    EXPECT_TRUE(parseRow(line, std::strlen(line), o)) << line;
    return o;
}

// The records of the fixture file through a Scan in `piece`-byte reads, as Iris reads the card.
struct Result
{
    bool ok;
    uint32_t total;
    std::vector<std::string> ids;
};
Result search(const char *q, int limit, size_t piece = 7)
{
    const std::vector<uint8_t> f = fixtureFile();
    uint32_t count               = 0;
    EXPECT_TRUE(checkHead(f.data(), f.size(), f.size(), count));
    auto *s = new Scan(q, limit);
    bool ok = true;
    for (size_t i = kHeadBytes; ok && i < f.size(); i += piece)
        ok = s->feed(f.data() + i, std::min(piece, f.size() - i));
    ok = ok && s->finish(count);
    Result r{ok, s->total(), {}};
    char body[8192];
    const size_t n = s->json(body, sizeof(body));
    EXPECT_GT(n, 0u);
    for (const char *p = body; (p = std::strstr(p, "\"id\":\"")) != nullptr;)
    {
        p += 6;
        r.ids.push_back(std::string(p, static_cast<const char *>(std::strchr(p, '"'))));
    }
    delete s;
    return r;
}
}  // namespace

TEST(ObjectsTest, SameFileAsMakeObjects)
{
    const std::vector<uint8_t> f = fixtureFile();
    ASSERT_EQ(f.size(), kObjFixtureSize);
    EXPECT_EQ(hex(f), kObjFixtureHex);
    EXPECT_EQ(fnv(f), kObjFixtureFnv);
    uint32_t count = 0;
    ASSERT_TRUE(checkHead(f.data(), f.size(), f.size(), count));
    EXPECT_EQ(count, kObjFixtureCount);
    // Iris's way: the download in pieces of any size through the line splitter.
    for (size_t piece : {size_t{1}, size_t{97}, size_t{100000}})
    {
        struct C
        {
            std::vector<uint8_t> recs;
            uint32_t n = 0;
            static void line(void *ctx, const char *l, size_t len)
            {
                auto *c = static_cast<C *>(ctx);
                Obj o;
                uint8_t r[255];
                if (!parseRow(l, len, o))
                    return;
                const size_t k = packRec(o, r);
                c->recs.insert(c->recs.end(), r, r + k);
                ++c->n;
            }
        } c;
        tycho::Lines lines;
        const size_t n = std::strlen(kObjFixture);
        for (size_t i = 0; i < n; i += piece)
            lines.feed(reinterpret_cast<const uint8_t *>(kObjFixture) + i, std::min(piece, n - i), C::line, &c);
        lines.flush(C::line, &c);
        std::vector<uint8_t> g(kHeadBytes);
        header(c.n, static_cast<uint32_t>(kHeadBytes + c.recs.size()), g.data());
        g.insert(g.end(), c.recs.begin(), c.recs.end());
        EXPECT_EQ(g, f) << piece;
    }
}

TEST(ObjectsTest, RowsParse)
{
    const Obj a = row("NGC0042;Cl+N;05:12:34.56;-04:11:22.3;Xyz;70.00;;;5.10;5.20;;;;;;;;;;;;;;042;;;;;Big One,Other");
    EXPECT_STREQ(a.id, "NGC 42");
    EXPECT_EQ(a.ra, 1875456u);
    EXPECT_EQ(a.dec, -150823);
    EXPECT_EQ(a.mag, 520);  // V before B
    EXPECT_EQ(a.size, 700);
    EXPECT_STREQ(kTypes[a.type], "Cl+N");
    EXPECT_EQ(a.m, 42);
    EXPECT_STREQ(a.names, "Big One,Other");
    // Dec -0 deg keeps its sign; B when there is no V; rounding of a third decimal; a suffix after the number.
    EXPECT_EQ(row("IC0001;G;00:00:00.00;-00:27:13.6").dec, -(27 * 600 + 136));
    EXPECT_EQ(row("IC0002;G;00:00:00.00;+00:00:00.0;X;;;;13.10").mag, 1310);
    EXPECT_EQ(row("NGC0052A;G;12:00:00.125;-30:00:00;X;;;;;14.565").mag, 1457);
    EXPECT_EQ(row("NGC0052A;G;12:00:00.125;-30:00:00").ra, 4320013u);
    EXPECT_EQ(row("NGC0052A;G;12:00:00.125;-30:00:00").dec, -30 * 36000);
    EXPECT_STREQ(row("NGC0052A;G;12:00:00.00;+00:00:00.0").id, "NGC 52A");
    EXPECT_STREQ(row("IC0080 NED01;G;12:00:00.00;+00:00:00.0").id, "IC 80 NED01");
    EXPECT_STREQ(row("ESO056-115;G;12:00:00.00;+00:00:00.0").id, "ESO 56-115");
    EXPECT_STREQ(row("M040;**;12:00:00.00;+00:00:00.0").id, "M 40");
    EXPECT_STREQ(row("NGC0000;**;12:00:00.00;+00:00:00.0").id, "NGC 0");
    // A Dup keeps no Messier number; an unknown type is Other; junk in the number columns is "none".
    EXPECT_EQ(row("NGC0050;Dup;13:00:00.00;+54:00:00.0;X;;;;;;;;;;;;;;;;;;;010").m, 0);
    const Obj w = row("NGC0061;Weird;02:10:00.00;+02:10:00.0;X;abc;;;x;y;;;;;;;;;;;;;;xyz");
    EXPECT_STREQ(kTypes[w.type], "Other");
    EXPECT_EQ(w.size, 0);
    EXPECT_EQ(w.mag, kNoMag);
    EXPECT_EQ(w.m, 0);
    // Quoted fields: ';' inside, "" for a quote (sanitized to '?'), text after the closing quote dropped.
    const Obj q = row("\"NGC0060\";\"G\";\"02:00:00.00\";\"+02:00:00.0\"x;;;;;;;;;;;;;;;;;;;;;;;;;\"A; B,Say \"\"Hi\"\"\";\"n;\"");
    EXPECT_STREQ(q.id, "NGC 60");
    EXPECT_EQ(q.dec, 72000);
    EXPECT_STREQ(q.names, "A; B,Say ?Hi?");
    // Dropped: the header, NonEx, no or bad position, an id too long, fewer than four fields.
    Obj o;
    for (const char *bad : {"Name;Type;RA;Dec", "IC0006;NonEx;01:00:00.00;+10:00:00.0", "IC0007;G;;",
                            "IC0008;G;24:00:00.00;+10:00:00.0", "IC0009;G;10:00:00.00;+90:00:00.1",
                            "IC0010;G;10:60:00.00;+10:00:00.0", "IC0011;G;10:00:60.00;+10:00:00.0",
                            "IC0012;G;10:00;+10:00:00.0", "IC0013;G;+10:00:00.00;+10:00:00.0",
                            "IC0014;G;10:00:00.00;10:00:-1", "ABCDEFGHIJKLMNOPQRSTUVWXYZ1;G;10:00:00.00;+1:00:00",
                            "IC0015;G;10:00:00.00", ";G;10:00:00.00;+10:00:00.0", "IC0016;G;1x:00:00.00;+1:00:00"})
        EXPECT_FALSE(parseRow(bad, std::strlen(bad), o)) << bad;
    // A CR before the LF is ignored.
    EXPECT_EQ(row("IC0017;G;10:00:00.00;+10:00:00.0\r").dec, 360000);
    // Numbers that would not fit 32 bits once scaled are refused, never wrapped (make_objects.py has the same rule):
    // a seconds field of 8 digits drops the row, a magnitude of 8 digits is no magnitude.
    EXPECT_FALSE(parseRow("IC0099;G;10:00:42949673;+10:00:00.0", 35, o));
    EXPECT_FALSE(parseRow("IC0098;G;10:00:00.00;+10:00:4294967", 35, o));
    EXPECT_EQ(row("IC0097;G;10:00:00.00;+10:00:00.0;X;;;;;99999999").mag, kNoMag);
    EXPECT_EQ(row("IC0096;G;10:00:00.00;+10:00:00.0;X;;;;;9999999").mag, kNoMag);  // 9 digits scaled: past the i16 range
    EXPECT_EQ(row("IC0095;G;10:00:00.00;+10:00:00.0;X;9999999").size, 0);           // the same for the size
}

TEST(ObjectsTest, EveryParsedRowPacks)
{
    // The longest id and a names field far past the record's room: parseRow cuts, so packRec never refuses (the build
    // counts a row only with its bytes).
    std::string names;
    while (names.size() < 390)
        names += "Name Number,";
    const std::string l = "ABCDEFGHIJKLMNOPQRSTUVW;G;10:00:00.00;+10:00:00.0" + std::string(25, ';') + names;
    Obj o;
    ASSERT_TRUE(parseRow(l.c_str(), l.size(), o));
    EXPECT_EQ(std::strlen(o.id), kIdMax);
    uint8_t r[255];
    const size_t n = packRec(o, r);
    EXPECT_GT(n, kFixedBytesV2 + 1);
    EXPECT_LE(n, 255u);
    EXPECT_EQ(names.compare(0, std::strlen(o.names), o.names), 0);
    EXPECT_EQ(o.names[std::strlen(o.names) - 1], 'r');  // cut at a comma
}

TEST(ObjectsTest, CsvFields)
{
    char f[8];
    const char *l = "a;\"b;c\";;d";
    ASSERT_TRUE(csvField(l, std::strlen(l), 1, f, sizeof(f)));
    EXPECT_STREQ(f, "b;c");
    ASSERT_TRUE(csvField(l, std::strlen(l), 2, f, sizeof(f)));
    EXPECT_STREQ(f, "");
    ASSERT_TRUE(csvField(l, std::strlen(l), 3, f, sizeof(f)));
    EXPECT_STREQ(f, "d");
    EXPECT_FALSE(csvField(l, std::strlen(l), 4, f, sizeof(f)));
    EXPECT_FALSE(csvField("12345678", 8, 0, f, sizeof(f)));  // does not fit: missing
    ASSERT_TRUE(csvField("1234567;", 8, 1, f, sizeof(f)));    // a trailing ';' ends with an empty field
    EXPECT_STREQ(f, "");
    ASSERT_TRUE(csvField("\"open", 5, 0, f, sizeof(f)));  // an unclosed quote runs to the end
    EXPECT_STREQ(f, "open");
}

TEST(ObjectsTest, QueryAndLimitValidated)
{
    char q[kQueryMax + 1];
    ASSERT_TRUE(queryOk("  Orion Nebula ", q, sizeof(q)));
    EXPECT_STREQ(q, "Orion Nebula");
    EXPECT_TRUE(queryOk("Bode's h & chi M-31 .+", q, sizeof(q)));
    for (const char *bad : {"", "   ", "<script>", "a\"b", "50%", "x\\y", "tab\there", "\xc3\xa7"})
        EXPECT_FALSE(queryOk(bad, q, sizeof(q))) << bad;
    EXPECT_TRUE(queryOk(std::string(kQueryMax, 'a').c_str(), q, sizeof(q)));
    EXPECT_FALSE(queryOk(std::string(kQueryMax + 1, 'a').c_str(), q, sizeof(q)));
    int limit = 0;
    ASSERT_TRUE(limitOk("", false, limit));
    EXPECT_EQ(limit, kLimitDefault);
    ASSERT_TRUE(limitOk("50", true, limit));
    EXPECT_EQ(limit, 50);
    ASSERT_TRUE(limitOk("1", true, limit));
    EXPECT_EQ(limit, 1);
    for (const char *bad : {"", "0", "51", "-1", "abc", "1.5", "1000", "+5"})
        EXPECT_FALSE(limitOk(bad, true, limit)) << bad;
}

TEST(ObjectsTest, IdKeys)
{
    char k[32];
    idKey("ngc 0224", k, sizeof(k));
    EXPECT_STREQ(k, "NGC224");
    idKey("NGC 224", k, sizeof(k));
    EXPECT_STREQ(k, "NGC224");
    idKey("IC0080 NED01", k, sizeof(k));
    EXPECT_STREQ(k, "IC80NED1");
    idKey("IC 80 NED01", k, sizeof(k));
    EXPECT_STREQ(k, "IC80NED1");
    idKey("m 040", k, sizeof(k));
    EXPECT_STREQ(k, "M40");
    idKey("NGC0", k, sizeof(k));
    EXPECT_STREQ(k, "NGC0");
    idKey("1070", k, sizeof(k));
    EXPECT_STREQ(k, "1070");
}

TEST(ObjectsTest, RankingExactPrefixSubstringThenBrightness)
{
    Result r = search("test nebula", 20);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.ids, (std::vector<std::string>{"NGC 42", "NGC 43"}));  // exact name, then a prefix
    r = search("Test", 20);
    EXPECT_EQ(r.total, 6u);
    EXPECT_EQ(r.ids, (std::vector<std::string>{"Mel 22", "NGC 42", "NGC 51", "NGC 7", "NGC 43", "M 40"}));
    r = search("test", 2, 1);
    EXPECT_EQ(r.total, 6u);
    EXPECT_EQ(r.ids, (std::vector<std::string>{"Mel 22", "NGC 42"}));
    r = search("NGC 5", 20, 100000);
    EXPECT_EQ(r.ids, (std::vector<std::string>{"NGC 51", "NGC 52A", "NGC 50"}));  // prefixes, unknown mag last
    EXPECT_EQ(search("ngc0051", 20).ids, (std::vector<std::string>{"NGC 51"}));
    EXPECT_EQ(search("m40", 20).ids, (std::vector<std::string>{"M 40"}));
    EXPECT_EQ(search("M45", 20).ids, (std::vector<std::string>{"Mel 22"}));  // the Messier cross-id
    EXPECT_EQ(search("M10", 20).ids, (std::vector<std::string>{"NGC 51"}));  // the Dup NGC 50 has no M
    EXPECT_EQ(search("52a", 20).ids, (std::vector<std::string>{"NGC 52A"}));  // substring of an id
    EXPECT_EQ(search("sisters", 20).ids, (std::vector<std::string>{"Mel 22"}));  // substring of a name
    // An exact id beats a brighter prefix: "NGC 4" is no id here, "NGC 42" is; "M4" prefixes M40 and M42/M45 ids.
    EXPECT_EQ(search("ngc 42", 20).ids, (std::vector<std::string>{"NGC 42"}));
    EXPECT_EQ(search("M4", 20).ids, (std::vector<std::string>{"Mel 22", "NGC 42", "M 40"}));
    EXPECT_TRUE(search("nothing here", 20).ids.empty());
}

TEST(ObjectsTest, JsonBody)
{
    const std::vector<uint8_t> f = fixtureFile();
    Scan s("m42", 20);
    ASSERT_TRUE(s.feed(f.data() + kHeadBytes, f.size() - kHeadBytes));
    char body[1024];
    ASSERT_GT(s.json(body, sizeof(body)), 0u);
    EXPECT_STREQ(body, "{\"ok\":true,\"total\":1,\"results\":[{\"id\":\"NGC 42\",\"m\":42,\"type\":\"Cl+N\","
                       "\"ra\":78.14400,\"dec\":-4.18953,\"mag\":5.20,\"size\":70.0,"
                       "\"names\":[\"Great Test Nebula\",\"Test Nebula\"]}]}");
    EXPECT_EQ(s.json(body, 40), 0u);  // does not fit
    // A record from a card-reader copy with a quote, a backslash and a control byte: escaped at read time.
    Obj o;
    std::strcpy(o.id, "X\"1");
    std::strcpy(o.names, "a\\b,c\x01");
    uint8_t rec[255];
    const size_t n = packRec(o, rec);
    Scan t("x", 5);
    ASSERT_TRUE(t.feed(rec, n));
    ASSERT_GT(t.json(body, sizeof(body)), 0u);
    EXPECT_NE(std::strstr(body, "\"id\":\"X\\\"1\""), nullptr) << body;
    EXPECT_NE(std::strstr(body, "\"names\":[\"a\\\\b\",\"c\\u0001\"]"), nullptr) << body;
}

TEST(ObjectsTest, RetiredMagicIsRefused)
{
    std::vector<uint8_t> f = fixtureFile();
    uint32_t count         = 0;
    ASSERT_EQ(std::memcmp(f.data(), "OACNOBJ1", 8), 0);
    ASSERT_TRUE(checkHead(f.data(), f.size(), f.size(), count));
    std::memcpy(f.data(), "OAFEOBJ1", 8);
    EXPECT_FALSE(checkHead(f.data(), f.size(), f.size(), count));
}

TEST(ObjectsTest, BadFilesRefused)
{
    const std::vector<uint8_t> f = fixtureFile();
    uint32_t count = 0;
    EXPECT_FALSE(checkHead(f.data(), f.size(), f.size() + 1, count));
    EXPECT_FALSE(checkHead(f.data(), kHeadBytes - 1, f.size(), count));
    std::vector<uint8_t> g = f;
    g[0]                   = 'X';
    EXPECT_FALSE(checkHead(g.data(), g.size(), g.size(), count));
    g = f;
    g[12] = 0xff;  // more objects than the bytes can hold
    EXPECT_FALSE(checkHead(g.data(), g.size(), g.size(), count));
    // Cut short: finish refuses; one record fewer: refused too.
    {
        Scan s("", 0);
        ASSERT_TRUE(s.feed(f.data() + kHeadBytes, f.size() - kHeadBytes - 3));
        EXPECT_FALSE(s.finish(kObjFixtureCount));
    }
    {
        Scan s("", 0);
        ASSERT_TRUE(s.feed(f.data() + kHeadBytes, f.size() - kHeadBytes));
        EXPECT_TRUE(s.finish(kObjFixtureCount));
        EXPECT_FALSE(s.finish(kObjFixtureCount + 1));
        EXPECT_EQ(s.total(), 0u);  // an empty query matches nothing
    }
    // A broken record: too short a length, a type past the table, an id without its NUL, a bad position.
    for (int k = 0; k < 4; ++k)
    {
        g = f;
        uint8_t *r = g.data() + kHeadBytes;
        if (k == 0)
            r[0] = 5;
        else if (k == 1)
            r[17] = kTypeCount;
        else if (k == 2)
            std::memset(r + kFixedBytesV2, 'A', r[0] - kFixedBytesV2);
        else
            r[4] = 0xff;  // RA past 24 h
        Scan s("", 0);
        EXPECT_FALSE(s.feed(g.data() + kHeadBytes, g.size() - kHeadBytes)) << k;
    }
}

TEST(ObjectsTest, V2MinorAxisAndSurfaceBrightness)
{
    const Obj a = row("NGC0042;Cl+N;05:12:34.56;-04:11:22.3;Xyz;70.00;60.50;;5.10;5.20;;;;-3.20;;;;;;;;;;042;;;;;Big One");
    EXPECT_EQ(a.size, 700);
    EXPECT_EQ(a.minor, 605);
    EXPECT_EQ(a.surf, -320);
    // Empty or junk: no minor axis (0), no surface brightness (kNoMag); 25.125 rounds half up.
    const Obj b = row("NGC0043;G;05:12:34.56;-04:11:22.3;Xyz;1.00");
    EXPECT_EQ(b.minor, 0);
    EXPECT_EQ(b.surf, kNoMag);
    EXPECT_EQ(row("NGC0044;G;05:12:34.56;-04:11:22.3;Xyz;;x;;;;;;;25.125").surf, 2513);
    EXPECT_EQ(row("NGC0044;G;05:12:34.56;-04:11:22.3;Xyz;;x;;;;;;;25.125").minor, 0);
    // pack, then the Scan parse (version 2): the record keeps every field.
    uint8_t r[255];
    const size_t n = packRec(a, r);
    ASSERT_EQ(n, kFixedBytesV2 + std::strlen("NGC 42") + 1 + std::strlen("Big One"));
    EXPECT_EQ(r[0], n);
    EXPECT_EQ(r[17], a.type);
    EXPECT_EQ(r[18], 42);
    std::vector<uint8_t> f(kHeadBytes);
    header(1, static_cast<uint32_t>(kHeadBytes + n), f.data());
    f.insert(f.end(), r, r + n);
    EXPECT_EQ(f[8], 2);
    uint32_t count = 0, version = 0;
    ASSERT_TRUE(checkHead(f.data(), f.size(), f.size(), count, &version));
    EXPECT_EQ(version, 2u);
    Scan s("NGC 42", 5);
    ASSERT_TRUE(s.feed(f.data() + kHeadBytes, n));
    EXPECT_TRUE(s.finish(1));
    EXPECT_EQ(s.total(), 1u);
    // Packed with no minor axis and no surface brightness.
    packRec(b, r);
    EXPECT_EQ(r[13] | r[14] << 8, 0);
    EXPECT_EQ(static_cast<int16_t>(r[15] | r[16] << 8), kNoMag);
}

namespace
{
// The fixture's rows as a version 1 file (what an older Iris wrote): 15 fixed bytes, no minor axis, no surface
// brightness; built from the v2 records.
std::vector<uint8_t> asV1(const std::vector<uint8_t> &v2)
{
    std::vector<uint8_t> out(v2.begin(), v2.begin() + kHeadBytes);
    for (size_t at = kHeadBytes; at < v2.size(); at += v2[at])
    {
        const uint8_t *r = v2.data() + at;
        const size_t len = r[0] - 4;
        out.push_back(static_cast<uint8_t>(len));
        out.insert(out.end(), r + 1, r + 13);  // RA, Dec, mag, major axis
        out.push_back(r[17]);
        out.push_back(r[18]);
        out.insert(out.end(), r + kFixedBytesV2, r + r[0]);
    }
    out[8] = 1;
    const uint32_t bytes = static_cast<uint32_t>(out.size());
    for (int i = 0; i < 4; ++i)
        out[16 + i] = static_cast<uint8_t>(bytes >> (8 * i));
    return out;
}
}  // namespace

TEST(ObjectsTest, CheckHeadVersions)
{
    const std::vector<uint8_t> f2 = fixtureFile(), f1 = asV1(f2);
    uint32_t count = 0, version = 0;
    ASSERT_TRUE(checkHead(f1.data(), f1.size(), f1.size(), count, &version));
    EXPECT_EQ(version, 1u);
    EXPECT_EQ(count, kObjFixtureCount);
    ASSERT_TRUE(checkHead(f2.data(), f2.size(), f2.size(), count, &version));
    EXPECT_EQ(version, 2u);
    ASSERT_TRUE(checkHead(f2.data(), f2.size(), f2.size(), count));  // the old call
    for (uint8_t bad : {uint8_t{0}, uint8_t{3}})
    {
        std::vector<uint8_t> g = f2;
        g[8]                   = bad;
        EXPECT_FALSE(checkHead(g.data(), g.size(), g.size(), count)) << int(bad);
    }
    // Two records of 17 bytes fit version 1 only (version 2 needs 21 each).
    std::vector<uint8_t> g(kHeadBytes + 34);
    header(2, static_cast<uint32_t>(g.size()), g.data());
    EXPECT_FALSE(checkHead(g.data(), g.size(), g.size(), count));
    g[8] = 1;
    EXPECT_TRUE(checkHead(g.data(), g.size(), g.size(), count));
}

TEST(ObjectsTest, ScanSameHitsOnV1AndV2)
{
    const std::vector<uint8_t> f2 = fixtureFile(), f1 = asV1(f2);
    for (const char *q : {"NGC 42", "test", "m10", "ngc"})
    {
        std::string json[2];
        for (int k = 0; k < 2; ++k)
        {
            const std::vector<uint8_t> &f = k ? f2 : f1;
            uint32_t count = 0, version = 0;
            ASSERT_TRUE(checkHead(f.data(), f.size(), f.size(), count, &version));
            Scan s(q, 50);
            s.version(version);
            for (size_t i = kHeadBytes; i < f.size(); i += 13)
                ASSERT_TRUE(s.feed(f.data() + i, std::min<size_t>(13, f.size() - i))) << q;
            ASSERT_TRUE(s.finish(count));
            char body[8192];
            ASSERT_GT(s.json(body, sizeof(body)), 0u);
            json[k] = body;
            EXPECT_GT(s.total(), 0u) << q;
        }
        EXPECT_EQ(json[0], json[1]) << q;
    }
}

TEST(ObjectsTest, RecordWalkRefusesShortRecords)
{
    const std::vector<uint8_t> f2 = fixtureFile(), f1 = asV1(f2);
    // A v1 file walked as v2 (or any record under 21 bytes): refused.
    Scan s("", 0);
    EXPECT_FALSE(s.feed(f1.data() + kHeadBytes, f1.size() - kHeadBytes));
    // A v2 record of 19 + 1 = 20 bytes (id NUL only): refused; 21 with a one-letter id: accepted.
    uint8_t rec[21] = {};
    rec[0]          = 20;
    {
        Scan t("", 0);
        EXPECT_FALSE(t.feed(rec, 20));
    }
    rec[0]  = 21;
    rec[19] = 'X';
    Scan u("", 0);
    EXPECT_TRUE(u.feed(rec, 21));
    EXPECT_TRUE(u.finish(1));
    // A v1 record of 16 bytes under version 1: refused.
    uint8_t old[16] = {16};
    Scan w("", 0);
    w.version(1);
    EXPECT_FALSE(w.feed(old, sizeof(old)));
}

namespace
{
// The json of one-record file f (header version `version`) searched for q.
std::string oneRecordJson(const std::vector<uint8_t> &f, uint32_t version, const char *q)
{
    uint32_t count = 0, v = 0;
    EXPECT_TRUE(checkHead(f.data(), f.size(), f.size(), count, &v));
    EXPECT_EQ(v, version);
    Scan s(q, 5);
    s.version(v);
    EXPECT_TRUE(s.feed(f.data() + kHeadBytes, f.size() - kHeadBytes));
    EXPECT_TRUE(s.finish(1));
    static char body[8192];
    EXPECT_GT(s.json(body, sizeof(body)), 0u);
    return body;
}
std::vector<uint8_t> oneRecordFile(const uint8_t *rec, size_t n, uint32_t version)
{
    std::vector<uint8_t> f(kHeadBytes);
    header(1, static_cast<uint32_t>(kHeadBytes + n), f.data());
    f[8] = static_cast<uint8_t>(version);
    f.insert(f.end(), rec, rec + n);
    return f;
}
}  // namespace

TEST(ObjectsTest, V1RecordOf255BytesReads)
{
    // An older Iris's largest record: 15 fixed bytes, id "X" NUL, 238 name bytes, which fill Obj::names exactly.
    uint8_t r[255] = {};
    r[0]  = 255;
    r[13] = 7;  // G
    r[15] = 'X';
    std::memset(r + 17, 'a', 238);
    const std::string json = oneRecordJson(oneRecordFile(r, sizeof(r), 1), 1, "x");
    EXPECT_NE(json.find(std::string(238, 'a')), std::string::npos) << json;
    EXPECT_EQ(json.find(std::string(239, 'a')), std::string::npos);
}

TEST(ObjectsTest, V2LongestRecordPacksAndReads)
{
    // The fixture's 23-character id with a comma-free names field longer than fits (make_objects.py writes the same
    // bytes, SameFileAsMakeObjects): names cut to 255 - 19 - 2 - 23 = 211, a record of 254 bytes.
    std::string line;
    for (const auto &l : fixtureLines())
        if (l.rfind("LONGIDENTIFIERABCDEFGHI;", 0) == 0)
            line = l;
    ASSERT_FALSE(line.empty());
    const Obj o = row(line.c_str());
    EXPECT_EQ(std::strlen(o.id), 23u);
    EXPECT_EQ(std::strlen(o.names), 211u);
    uint8_t r[255];
    ASSERT_EQ(packRec(o, r), 254u);
    EXPECT_EQ(r[0], 254);
    std::string json = oneRecordJson(oneRecordFile(r, 254, 2), 2, "LONGIDENTIFIER");
    EXPECT_NE(json.find(std::string(211, 'N')), std::string::npos) << json;
    // A hand-built 255-byte v2 record (id "X", 234 name bytes) is accepted too.
    uint8_t h[255] = {};
    h[0]  = 255;
    h[17] = 7;  // G
    h[19] = 'X';
    std::memset(h + 21, 'a', 234);
    json = oneRecordJson(oneRecordFile(h, sizeof(h), 2), 2, "x");
    EXPECT_NE(json.find(std::string(234, 'a')), std::string::npos) << json;
}
