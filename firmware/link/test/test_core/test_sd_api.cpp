#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "core/Nights.hpp"
#include "core/SdApi.hpp"

using bridge::bytesToMB;
using bridge::sdAllocUnit;
using bridge::SdFormatVerdict;
using bridge::sdFormatVerdict;
using bridge::SdStatus;
using bridge::sdStatusJson;

namespace
{
std::string json(const SdStatus &s)
{
    char out[256];
    return sdStatusJson(s, out, sizeof(out)) ? std::string(out) : std::string("<no fit>");
}

SdFormatVerdict verdict(const std::string &body, bool present = true, bool busy = false, bool capture = false)
{
    return sdFormatVerdict(body.data(), body.size(), present, busy, capture);
}
}  // namespace

TEST(SdApiTest, StatusJsonWithoutError)
{
    EXPECT_EQ(json({true, 30436, 30420, false, nullptr, nullptr}),
              R"({"present":true,"sizeMB":30436,"freeMB":30420,"busy":false})");
    EXPECT_EQ(json({false, 0, 0, false, nullptr, nullptr}), R"({"present":false,"sizeMB":0,"freeMB":0,"busy":false})");
}

TEST(SdApiTest, StatusJsonWithError)
{
    EXPECT_EQ(json({true, 59640, 0, true, "unformatted", nullptr}),
              R"({"present":true,"sizeMB":59640,"freeMB":0,"busy":true,"error":"unformatted"})");
}

TEST(SdApiTest, StatusJsonCarriesTheCheck)
{
    EXPECT_EQ(json({true, 100, 50, false, nullptr, R"({"state":"ok"})"}),
              R"({"present":true,"sizeMB":100,"freeMB":50,"busy":false,"check":{"state":"ok"}})");
    // A card that answers but does not mount is reported unreadable, never formatted on its own.
    EXPECT_EQ(json({true, 100, 0, false, "mount failed", nullptr}),
              R"({"present":true,"sizeMB":100,"freeMB":0,"busy":false,"error":"mount failed","check":{"state":"unreadable"}})");
    // While a format runs the error is the format's business.
    EXPECT_EQ(json({true, 100, 0, true, "unformatted", nullptr}),
              R"({"present":true,"sizeMB":100,"freeMB":0,"busy":true,"error":"unformatted"})");
}

TEST(SdApiTest, StatusJsonTooSmallBufferFails)
{
    char out[20];
    EXPECT_FALSE(sdStatusJson({true, 30436, 30420, false, nullptr, nullptr}, out, sizeof(out)));
}

// Use anyway: the exact body first, then the card, a format running, and only while the layout is unknown.
TEST(SdApiTest, LayoutUseAnyway)
{
    using bridge::SdLayoutVerdict;
    using bridge::sdLayoutVerdict;
    const std::string ok = R"({"confirm":"use"})";
    EXPECT_EQ(sdLayoutVerdict(ok.c_str(), ok.size(), true, false, true), SdLayoutVerdict::Start);
    EXPECT_EQ(sdLayoutVerdict(ok.c_str(), ok.size(), true, false, false), SdLayoutVerdict::NotPending);
    EXPECT_EQ(sdLayoutVerdict(ok.c_str(), ok.size(), true, true, true), SdLayoutVerdict::Busy);
    EXPECT_EQ(sdLayoutVerdict(ok.c_str(), ok.size(), false, false, true), SdLayoutVerdict::NoCard);
    for (const char *bad : {"", "{}", R"({"confirm":"format"})", R"({"confirm":"Use"})", R"({"confirm":true})"})
        EXPECT_EQ(sdLayoutVerdict(bad, std::strlen(bad), true, false, true), SdLayoutVerdict::BadRequest) << bad;
}

TEST(SdApiTest, FormatStartsOnExactConfirm)
{
    EXPECT_EQ(verdict(R"({"confirm":"format"})"), SdFormatVerdict::Start);
    EXPECT_EQ(verdict(R"( { "confirm" : "format" } )"), SdFormatVerdict::Start);
}

TEST(SdApiTest, FormatRefusesBadBodies)
{
    EXPECT_EQ(verdict(""), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict("{}"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict(R"({"confirm":"Format"})"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict(R"({"confirm":"formatx"})"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict(R"({"confirm":"formatting"})"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict(R"({"confirm":true})"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict(R"({"confirm":"format")"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict(R"({"confirm":"format","confirm":"format"})"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict(R"({"confirm":{"x":"format"}})"), SdFormatVerdict::BadRequest);
    EXPECT_EQ(verdict("format"), SdFormatVerdict::BadRequest);
}

TEST(SdApiTest, BadBodyWinsOverCardState)
{
    EXPECT_EQ(verdict("{}", false, true, true), SdFormatVerdict::BadRequest);
}

TEST(SdApiTest, BusyOrCaptureIsConflict)
{
    EXPECT_EQ(verdict(R"({"confirm":"format"})", true, true, false), SdFormatVerdict::Busy);
    EXPECT_EQ(verdict(R"({"confirm":"format"})", true, false, true), SdFormatVerdict::Busy);
    EXPECT_EQ(verdict(R"({"confirm":"format"})", false, true, false), SdFormatVerdict::Busy);
}

TEST(SdApiTest, NoCard)
{
    EXPECT_EQ(verdict(R"({"confirm":"format"})", false), SdFormatVerdict::NoCard);
}

TEST(SdApiTest, BytesToMBUses64Bits)
{
    EXPECT_EQ(bytesToMB(0), 0u);
    EXPECT_EQ(bytesToMB((1ull << 20) - 1), 0u);
    EXPECT_EQ(bytesToMB(1ull << 20), 1u);
    EXPECT_EQ(bytesToMB(62333952ull * 512), 30436u);    // a "32 GB" card: past 32 bits in bytes
    EXPECT_EQ(bytesToMB(3906250000ull * 512), 1907348u);  // 2 TB SDXC
}

TEST(SdApiTest, AllocUnitKeepsFat32ClusterCount)
{
    EXPECT_EQ(sdAllocUnit(62333952ull * 512, 32768), 32768u);  // 32 GB
    EXPECT_EQ(sdAllocUnit(72000ull * 32768, 32768), 32768u);   // just enough clusters, with headroom
    EXPECT_EQ(sdAllocUnit(71999ull * 32768, 32768), 16384u);   // one short: halve
    EXPECT_EQ(sdAllocUnit(65526ull * 32768, 32768), 16384u);   // FatFs minimum, but no headroom
    EXPECT_EQ(sdAllocUnit(3862528ull * 512, 32768), 16384u);   // a "2 GB" card
    EXPECT_EQ(sdAllocUnit(1ull << 30, 32768), 8192u);          // 1 GiB
    EXPECT_EQ(sdAllocUnit(512ull << 20, 32768), 4096u);        // 512 MiB
    EXPECT_EQ(sdAllocUnit(16ull << 20, 32768), 512u);          // tiny: floor at one sector
    EXPECT_EQ(sdAllocUnit(62333952ull * 512, 65536), 65536u);
}

TEST(SdApiTest, CaptureVerdict)
{
    using bridge::CaptureVerdict;
    using bridge::sdCaptureVerdict;
    // nextSeq: the next S nnnn (0 = no FAT mounted); it names a shot only when there is no clock (NODATE).
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 1, false), CaptureVerdict::Start);
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 9999, false), CaptureVerdict::Start);
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 10000, false), CaptureVerdict::Full);
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 10000, true), CaptureVerdict::Start);  // dated: no number needed
    EXPECT_EQ(sdCaptureVerdict(true, true, true, false, 1, true), CaptureVerdict::Busy);   // a format runs
    EXPECT_EQ(sdCaptureVerdict(true, true, false, true, 1, true), CaptureVerdict::Busy);   // a capture runs
    EXPECT_EQ(sdCaptureVerdict(false, false, true, false, 0, true), CaptureVerdict::Busy); // busy first, as the format verdict
    EXPECT_EQ(sdCaptureVerdict(false, false, false, false, 0, true), CaptureVerdict::NoCard);
    EXPECT_EQ(sdCaptureVerdict(true, false, false, false, 1, true), CaptureVerdict::NoCard);  // unformatted / mount failed
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 0, true), CaptureVerdict::NoCard);   // not scanned yet
}

TEST(SdApiTest, CapturePaths)
{
    using bridge::nights::Stamp;
    Stamp d{}, n{};
    ASSERT_TRUE(bridge::nights::stampOf(1796506212u, 0, bridge::nights::Site{}, d));  // 2026-12-05T21:30:12Z
    ASSERT_TRUE(bridge::nights::stampOf(0, 7, bridge::nights::Site{}, n));
    char out[bridge::kShotPathMax];
    ASSERT_TRUE(bridge::capturePath(d, "", out, sizeof(out)));
    EXPECT_STREQ(out, "OAFE/NIGHTS/2026-12-05/SHOTS/20261205213012_SHOT.jpg");
    ASSERT_TRUE(bridge::capturePath(d, "MOON", out, sizeof(out)));
    EXPECT_STREQ(out, "OAFE/NIGHTS/2026-12-05/SHOTS/20261205213012_MOON.jpg");
    ASSERT_TRUE(bridge::capturePath(n, nullptr, out, sizeof(out)));
    EXPECT_STREQ(out, "OAFE/NIGHTS/NODATE/SHOTS/S0007_SHOT.jpg");
    EXPECT_FALSE(bridge::capturePath(d, "", out, 20));
    ASSERT_TRUE(bridge::capturePath(d, "", out, sizeof(out), "fits"));  // the Frame loop's Save image
    EXPECT_STREQ(out, "OAFE/NIGHTS/2026-12-05/SHOTS/20261205213012_SHOT.fits");
    // The longest: a 16-character target with the full UTC time, FITS, room left for a "-99" clash suffix.
    ASSERT_TRUE(bridge::capturePath(d, "ABCDEFGHIJKLMNOP", out, sizeof(out), "fits"));
    EXPECT_STREQ(out, "OAFE/NIGHTS/2026-12-05/SHOTS/20261205213012_ABCDEFGHIJKLMNOP.fits");
    EXPECT_LT(std::strlen(out) + 3, sizeof(out));
}

// A name already taken gets "-<n>" (before the extension of a file): nothing is ever overwritten.
TEST(SdApiTest, ClashNames)
{
    using bridge::clashName;
    char out[64];
    ASSERT_TRUE(clashName("213012_SHOT.jpg", 1, true, out, sizeof(out)));
    EXPECT_STREQ(out, "213012_SHOT-1.jpg");
    ASSERT_TRUE(clashName("0.5s_x1.fits", 12, true, out, sizeof(out)));
    EXPECT_STREQ(out, "0.5s_x1-12.fits");
    ASSERT_TRUE(clashName("213000_M42_0.5s_x1_n20", 2, false, out, sizeof(out)));
    EXPECT_STREQ(out, "213000_M42_0.5s_x1_n20-2");  // a folder: at the end (its exposure has a dot)
    ASSERT_TRUE(clashName("noext", 3, true, out, sizeof(out)));
    EXPECT_STREQ(out, "noext-3");
    EXPECT_FALSE(clashName("213012_SHOT.jpg", 1, true, out, 10));
}

TEST(SdApiTest, ShotsLog)
{
    char out[160];
    ASSERT_TRUE(bridge::shotLine("2026-12-05T21:30:12Z", "213012_SHOT.jpg", "auto", "auto", "", out, sizeof(out)));
    EXPECT_STREQ(out, "time=2026-12-05T21:30:12Z file=213012_SHOT.jpg exposure=auto gain=auto target=\n");
    ASSERT_TRUE(bridge::shotLine(nullptr, "S0007_M42.jpg", "300", "12", "M42", out, sizeof(out)));
    EXPECT_STREQ(out, "time=none file=S0007_M42.jpg exposure=300 gain=12 target=M42\n");
    EXPECT_FALSE(bridge::shotLine(nullptr, "S0007_M42.jpg", "300", "12", "M42", out, 20));
}

TEST(SdApiTest, CaptureStateNames)
{
    using bridge::CaptureState;
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Idle), "idle");
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Busy), "busy");
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Saved), "saved");
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Failed), "failed");
}

// POST /api/cam/capture: {} or {"time":"<phone UTC>","target":"M42"}; time and target name the shot like a session's.
TEST(SdApiTest, CaptureBody)
{
    char t[17] = "x", g[17] = "x";
    auto body = [&](const char *b) { return bridge::captureBody(b, std::strlen(b), t, sizeof(t), g, sizeof(g)); };
    ASSERT_TRUE(body("{}"));
    EXPECT_STREQ(t, "");
    EXPECT_STREQ(g, "");
    ASSERT_TRUE(body(R"({"time":"20261205T213012Z"})"));
    EXPECT_STREQ(t, "20261205T213012Z");
    ASSERT_TRUE(body(R"({"time":"20261205T213012Z","target":"NGC2024-a"})"));
    EXPECT_STREQ(g, "NGC2024-a");
    ASSERT_TRUE(body(R"({"target":""})"));  // empty: SHOT
    EXPECT_STREQ(g, "");
    ASSERT_TRUE(body(R"({"target":"ABCDEFGHIJKLMNOP"})"));  // 16, the longest
    for (const char *bad : {R"({"time":"20191231T235959Z"})", R"({"time":"2026-12-05"})", R"({"time":1})",
                            R"({"time":"20261205T213012Z1"})", "x", R"({"target":"M 42"})", R"({"target":"M42/x"})",
                            R"({"target":"ABCDEFGHIJKLMNOPQ"})", R"({"target":42})"})
        EXPECT_FALSE(body(bad)) << bad;
    // the name it gives
    bridge::nights::Stamp st;
    ASSERT_TRUE(bridge::nights::stampOf(1796592612u, 0, bridge::nights::Site{}, st));
    char path[96];
    ASSERT_TRUE(bridge::capturePath(st, "M42", path, sizeof(path), "fits"));
    EXPECT_NE(std::strstr(path, "_M42.fits"), nullptr) << path;
    ASSERT_TRUE(bridge::capturePath(st, "", path, sizeof(path), "jpg"));
    EXPECT_NE(std::strstr(path, "_SHOT.jpg"), nullptr) << path;
}
