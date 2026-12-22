#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "core/Catalog.hpp"
#include "core/UpdateApi.hpp"

using namespace iris;
using namespace iris::catapi;

namespace
{
void put32(std::vector<uint8_t> &v, size_t at, uint32_t x)
{
    for (int i = 0; i < 4; ++i)
        v[at + i] = static_cast<uint8_t>(x >> (8 * i));
}
void putf(std::vector<uint8_t> &v, size_t at, float f)
{
    uint32_t x;
    std::memcpy(&x, &f, 4);
    put32(v, at, x);
}
// A stars.bin header: 90 bands of 2 degrees, 100 tiles, `stars` stars.
std::vector<uint8_t> head(uint32_t stars, const char *source = "Tycho-2 (Hog+ 2000), CDS I/259")
{
    std::vector<uint8_t> v(64, 0);
    std::memcpy(v.data(), "OACSTAR1", 8);
    put32(v, 8, 1);
    put32(v, 12, stars);
    put32(v, 16, 90);
    put32(v, 20, 100);
    putf(v, 24, 2.0f);
    putf(v, 28, 12.0f);
    std::strncpy(reinterpret_cast<char *>(v.data()) + 32, source, 32);
    return v;
}
constexpr uint64_t kSize10 = 64 + 8 * 90 + 4 * 101 + 8 * 10;

const char *kHex = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
}  // namespace

TEST(CatalogTest, HeadMustAddUpToTheFileSize)
{
    const auto h = head(10);
    CatFile f{};
    EXPECT_TRUE(checkHead(h.data(), h.size(), kSize10, f));
    EXPECT_EQ(f.stars, 10u);
    EXPECT_EQ(expectedBytes(f), kSize10);
    EXPECT_FALSE(checkHead(h.data(), h.size(), kSize10 - 1, f));  // cut
    EXPECT_FALSE(checkHead(h.data(), h.size(), kSize10 + 8, f));  // padded
    auto bad = h;
    bad[0]   = 'X';
    EXPECT_FALSE(checkHead(bad.data(), bad.size(), kSize10, f));
    EXPECT_FALSE(checkHead(h.data(), 32, kSize10, f));  // not the whole header
}

// The header names the project: the magic of the files before the OAC rename is no catalog now.
TEST(CatalogTest, RetiredMagicIsRefused)
{
    auto h = head(10);
    CatFile f{};
    ASSERT_EQ(std::memcmp(h.data(), "OACSTAR1", 8), 0);
    std::memcpy(h.data(), "OAESTAR1", 8);
    EXPECT_FALSE(checkHead(h.data(), h.size(), kSize10, f));
}

TEST(CatalogTest, SourceIsMadeSafe)
{
    char s[33];
    auto h = head(1, "ab\"c\\d");
    h[38]  = 0x01;
    headSource(h.data(), h.size(), s, sizeof(s));
    EXPECT_STREQ(s, "ab?c?d?");
    h = head(1, "0123456789012345678901234567890123");  // 32 bytes, no NUL
    headSource(h.data(), h.size(), s, sizeof(s));
    EXPECT_EQ(std::strlen(s), 32u);
}

TEST(CatalogTest, ShaTextBothWays)
{
    uint8_t sha[32];
    ASSERT_TRUE(parseSha(kHex, std::strlen(kHex), sha));
    char back[65];
    shaHex(sha, back);
    EXPECT_STREQ(back, kHex);
    const std::string sum = std::string(kHex) + "  stars.bin\n";
    EXPECT_TRUE(parseSha(sum.data(), sum.size(), sha));
    const std::string upper = "  " + std::string("9F86D081884C7D659A2FEAA0C55AD015A3BF4F1B2B0B822CD15D6C15B0F00A08") + "\r\n";
    EXPECT_TRUE(parseSha(upper.data(), upper.size(), sha));
    EXPECT_FALSE(parseSha(kHex, 63, sha));
    const std::string longer = std::string(kHex) + "0";
    EXPECT_FALSE(parseSha(longer.data(), longer.size(), sha));
    const std::string notHex = "g" + std::string(kHex + 1);
    EXPECT_FALSE(parseSha(notHex.data(), notHex.size(), sha));
}

TEST(CatalogTest, SidecarRoundTrip)
{
    uint8_t sha[32], got[32];
    parseSha(kHex, 64, sha);
    char text[160];
    const size_t n = sidecarText(sha, 20123456, 1764537600, text, sizeof(text));
    ASSERT_GT(n, 0u);
    EXPECT_EQ(std::string(text), std::string(kHex) + "  stars.bin\n20123456 1764537600\n");
    uint64_t size = 0;
    long long mtime = 0;
    ASSERT_TRUE(parseSidecar(text, n, got, size, mtime));
    EXPECT_EQ(std::memcmp(got, sha, 32), 0);
    EXPECT_EQ(size, 20123456u);
    EXPECT_EQ(mtime, 1764537600);
    // The release's own .sha256 (one line) is not our sidecar: it says nothing about which stars.bin it hashed.
    const std::string release = std::string(kHex) + "  stars.bin\n";
    EXPECT_FALSE(parseSidecar(release.data(), release.size(), got, size, mtime));
    const std::string junk = std::string(kHex) + "  stars.bin\n12x 5\n";
    EXPECT_FALSE(parseSidecar(junk.data(), junk.size(), got, size, mtime));
}

TEST(CatalogTest, UploadPieces)
{
    const size_t P   = 65536;
    const uint64_t M = 64ull << 20;
    const uint64_t T = 1000000;
    EXPECT_EQ(pieceVerdict(0, P, T, false, 0, 0, P, M), Piece::Start);
    EXPECT_EQ(pieceVerdict(0, P, T, true, T, 3 * P, P, M), Piece::Start);  // offset 0 starts over
    EXPECT_EQ(pieceVerdict(0, 32, T, false, 0, 0, P, M), Piece::Bad);     // no whole header
    EXPECT_EQ(pieceVerdict(0, 64, 64, false, 0, 0, P, M), Piece::Start);
    EXPECT_EQ(pieceVerdict(P, P, T, true, T, P, P, M), Piece::Next);
    EXPECT_EQ(pieceVerdict(P, P, T, true, T, 2 * P, P, M), Piece::Offset);  // not where Iris is
    EXPECT_EQ(pieceVerdict(P, P, T, false, 0, 0, P, M), Piece::Offset);     // nothing going
    EXPECT_EQ(pieceVerdict(P, P, T + 1, true, T, P, P, M), Piece::Offset);  // another file
    EXPECT_EQ(pieceVerdict(P, P + 1, T, true, T, P, P, M), Piece::Bad);     // piece too big
    EXPECT_EQ(pieceVerdict(T - 10, 11, T, true, T, T - 10, P, M), Piece::Bad);  // past the end
    EXPECT_EQ(pieceVerdict(T - 10, 10, T, true, T, T - 10, P, M), Piece::Next);
    EXPECT_EQ(pieceVerdict(0, 0, T, false, 0, 0, P, M), Piece::Bad);
    EXPECT_EQ(pieceVerdict(0, P, M + 1, false, 0, 0, P, M), Piece::Bad);  // too big a file
}

TEST(CatalogTest, StartRules)
{
    const Gate ok{true, false, false, true, true, 1000};
    EXPECT_EQ(startVerdict(ok, true, 20u << 20), nullptr);
    EXPECT_STREQ(startVerdict({false, false, false, true, true, 1000}, false, 0), "nocard");
    EXPECT_STREQ(startVerdict({true, true, true, true, true, 1000}, false, 0), "session");
    EXPECT_STREQ(startVerdict({true, true, false, true, true, 1000}, false, 0), "busy");
    EXPECT_STREQ(startVerdict({true, false, false, true, false, 1000}, true, 0), "offline");
    EXPECT_EQ(startVerdict({true, false, false, true, false, 1000}, false, 0), nullptr);  // an upload needs no internet
    EXPECT_STREQ(startVerdict({true, false, false, false, true, 1000}, true, 0), "mount busy");
    EXPECT_EQ(startVerdict({true, false, false, false, true, 1000}, false, 0), nullptr);  // an upload: the mount may move
    EXPECT_STREQ(startVerdict({true, false, false, true, true, 28}, false, 20u << 20), "space");
    EXPECT_EQ(startVerdict({true, false, false, true, true, 29}, false, 20u << 20), nullptr);
}

TEST(CatalogTest, StatusBody)
{
    Status s{};
    s.card    = true;
    s.present = true;
    s.stars   = 2500000;
    s.bytes   = 20123456;
    s.mag     = 12.0f;
    std::strcpy(s.source, "Tycho-2");
    std::strcpy(s.sha, kHex);
    s.phase = Phase::Idle;
    char out[kStatusMax];
    ASSERT_GT(statusJson(s, 65536, out, sizeof(out)), 0u);
    EXPECT_EQ(std::string(out),
              std::string(R"({"card":true,"present":true,"stars":2500000,"bytes":20123456,"mag":12.0,"source":"Tycho-2","sha":")") +
                  kHex +
                  R"(","phase":"idle","got":0,"total":0,"step":"download","file":0,"files":0,"found":0,"eta":0,"internet":false,"piece":65536,"what":"stars","objects":{"present":false,"count":0,"bytes":0,"source":"","sha":"","time":0,"ver":0},"ids":{"present":false,"stars":0}})");
    s.phase = Phase::Failed;
    s.error = "sha";
    ASSERT_GT(statusJson(s, 65536, out, sizeof(out)), 0u);
    EXPECT_NE(std::string(out).find(R"("phase":"failed")"), std::string::npos);
    EXPECT_NE(std::string(out).find(R"(,"error":"sha","what")"), std::string::npos);
    s.phase      = Phase::Waiting;
    s.error      = "mount busy";
    s.assembling = true;
    s.file       = 21;
    s.files      = 21;
    ASSERT_GT(statusJson(s, 65536, out, sizeof(out)), 0u);
    EXPECT_NE(std::string(out).find(R"("phase":"waiting")"), std::string::npos);
    EXPECT_NE(std::string(out).find(R"("step":"assemble","file":21,"files":21)"), std::string::npos);
    EXPECT_NE(std::string(out).find(R"(,"error":"mount busy","what")"), std::string::npos);
    char small[40];
    EXPECT_EQ(statusJson(s, 65536, small, sizeof(small)), 0u);
    // The object catalog's own status, and the job's file.
    s.what       = "objects";
    s.objPresent = true;
    s.objCount   = 14023;
    s.objBytes   = 334032;
    s.objTime    = 1765000000;
    s.objVer     = 2;
    std::strcpy(s.objSource, "OpenNGC v20260501");
    std::strcpy(s.objSha, kHex);
    ASSERT_GT(statusJson(s, 65536, out, sizeof(out)), 0u);
    EXPECT_NE(std::string(out).find(std::string(R"("what":"objects","objects":{"present":true,"count":14023,"bytes":334032,"source":"OpenNGC v20260501","sha":")") +
                                    kHex + R"(","time":1765000000,"ver":2})"),
              std::string::npos)
        << out;
    s.idsPresent = true;  // stars.ids beside stars.bin, same count
    s.idsStars   = 2500000;
    ASSERT_GT(statusJson(s, 65536, out, sizeof(out)), 0u);
    EXPECT_NE(std::string(out).find(R"(,"ids":{"present":true,"stars":2500000}})"), std::string::npos) << out;
}

TEST(CatalogTest, StatusBodyWorstCaseFits)
{
    Status s{};
    s.card = s.present = s.objPresent = s.idsPresent = s.internet = true;
    s.idsStars = 0xFFFFFFFFu;
    s.stars = s.objCount = 0xFFFFFFFFu;
    s.bytes = s.objBytes = s.got = s.total = 0xFFFFFFFFull;
    s.found = s.etaS = 0xFFFFFFFFu;
    s.objTime = -9223372036854775807LL;
    s.objVer  = 0xFFFFFFFFu;
    s.mag     = -1e30f;
    std::memset(s.source, 'x', sizeof(s.source) - 1);
    std::memset(s.objSource, 'x', sizeof(s.objSource) - 1);
    std::memset(s.sha, 'f', sizeof(s.sha) - 1);
    std::memset(s.objSha, 'f', sizeof(s.objSha) - 1);
    s.phase = Phase::Waiting;
    s.error = "mount busy";
    s.what  = "objects";
    s.file = s.files = 255;
    char out[kStatusMax];
    EXPECT_GT(statusJson(s, 65536, out, sizeof(out)), 0u);
}

TEST(OnlineTimerTest, DueOnEachConnectionThenByPeriod)
{
    updapi::OnlineTimer t(1000, 100, 10);
    using R = updapi::OnlineTimer::Result;
    EXPECT_FALSE(t.due(false, 0));
    EXPECT_TRUE(t.due(true, 5));
    t.ran(R::Ok, 5);
    EXPECT_FALSE(t.due(true, 500));
    EXPECT_TRUE(t.due(true, 1005));
    t.ran(R::Busy, 1005);
    EXPECT_FALSE(t.due(true, 1010));
    EXPECT_TRUE(t.due(true, 1015));
    t.ran(R::Soft, 1015);
    EXPECT_FALSE(t.due(true, 1100));
    EXPECT_TRUE(t.due(true, 1115));
    t.ran(R::Hard, 1115);
    EXPECT_FALSE(t.due(true, 999999));  // not again on this connection
    EXPECT_FALSE(t.due(false, 1000000));
    EXPECT_TRUE(t.due(true, 1000001));  // a new connection
}

TEST(OnlineTimerTest, NoPeriodMeansOncePerConnection)
{
    updapi::OnlineTimer t(0, 100, 10);
    EXPECT_TRUE(t.due(true, 0));
    t.ran(updapi::OnlineTimer::Result::Ok, 0);
    EXPECT_FALSE(t.due(true, 0xFFFFFF));
    // Wraparound of the millisecond clock does not make it due early.
    updapi::OnlineTimer w(1000, 100, 10);
    EXPECT_TRUE(w.due(true, 0xFFFFFF00u));
    w.ran(updapi::OnlineTimer::Result::Ok, 0xFFFFFF00u);
    EXPECT_FALSE(w.due(true, 0x100u));
    EXPECT_TRUE(w.due(true, 0x300u));
}

TEST(OnlineTimerTest, ErrorClasses)
{
    using R = updapi::OnlineTimer::Result;
    EXPECT_EQ(updapi::resultOf(nullptr), R::Ok);
    EXPECT_EQ(updapi::resultOf("busy"), R::Busy);
    EXPECT_EQ(updapi::resultOf("mount busy"), R::Busy);
    EXPECT_EQ(updapi::resultOf("net"), R::Soft);
    EXPECT_EQ(updapi::resultOf("ratelimit"), R::Soft);
    EXPECT_EQ(updapi::resultOf("tlsmem"), R::Soft);  // the background check retries; a catalog build waits
    EXPECT_EQ(updapi::resultOf("notfound"), R::Hard);
    EXPECT_EQ(updapi::resultOf("sha"), R::Hard);
}

TEST(TagScanTest, NewestFirmwareTagSkipsOtherTags)
{
    const std::string feed =
        R"(<entry><link rel="alternate" type="text/html" href="https://github.com/o/r/releases/tag/catalog-tycho2-v1"/></entry>)"
        R"(<entry><link href="https://github.com/o/r/releases/tag/v0.13.0"/></entry>)"
        R"(<entry><link href="https://github.com/o/r/releases/tag/v0.14.0-rc1"/></entry>)"
        R"(<entry><link href="https://github.com/o/r/releases/tag/v0.9.12"/></entry>)";
    char tag[16];
    for (size_t piece : {feed.size(), size_t{1}, size_t{7}, size_t{40}})
    {
        updapi::TagScan s;
        for (size_t i = 0; i < feed.size(); i += piece)
            s.feed(feed.data() + i, std::min(piece, feed.size() - i));
        ASSERT_TRUE(s.best(tag, sizeof(tag))) << piece;
        EXPECT_STREQ(tag, "v0.13.0") << piece;
    }
    updapi::TagScan none;
    none.feed(feed.data(), 120);  // the catalog entry only
    EXPECT_FALSE(none.best(tag, sizeof(tag)));
    char url[64];
    EXPECT_GT(updapi::feedUrl("o/r", url, sizeof(url)), 0u);
    EXPECT_STREQ(url, "https://github.com/o/r/releases.atom");
}
