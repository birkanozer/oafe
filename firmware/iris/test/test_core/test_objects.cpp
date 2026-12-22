#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/Objects.hpp"
#include "objects_fixture.inc"

using namespace iris;
using namespace iris::objects;

namespace
{
// make_objects.py's output (app/catwork.js: the same bytes, tools/tests/test_app_catwork.py).
std::vector<uint8_t> fixtureFile()
{
    std::vector<uint8_t> f;
    for (const char *p = kObjFixtureHex; *p; p += 2)
        f.push_back(static_cast<uint8_t>(std::stoi(std::string(p, 2), nullptr, 16)));
    return f;
}

void header(uint32_t objects, uint32_t bytes, uint8_t *out)
{
    std::memset(out, 0, kHeadBytes);
    std::memcpy(out, "OACNOBJ1", 8);
    out[8] = 2;
    std::memcpy(out + 12, &objects, 4);
    std::memcpy(out + 16, &bytes, 4);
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
    const char text[] = "X\"1\0a\\b,c\x01";
    uint8_t rec[kFixedBytesV2 + sizeof(text) - 1] = {sizeof(rec)};
    std::memcpy(rec + kFixedBytesV2, text, sizeof(text) - 1);
    Scan t("x", 5);
    ASSERT_TRUE(t.feed(rec, sizeof(rec)));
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

TEST(ObjectsTest, V2LongestRecordsRead)
{
    // The fixture's last record: a 23-character id with names cut to 255 - 19 - 2 - 23 = 211 bytes, 254 in all.
    const std::vector<uint8_t> f = fixtureFile();
    size_t at = kHeadBytes;
    while (at + f[at] < f.size())
        at += f[at];
    ASSERT_EQ(f[at], 254);
    std::string json = oneRecordJson(oneRecordFile(f.data() + at, 254, 2), 2, "LONGIDENTIFIER");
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
