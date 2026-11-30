#include <gtest/gtest.h>

#include <cstring>
#include <string>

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
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 1), CaptureVerdict::Start);
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 9999), CaptureVerdict::Start);
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 10000), CaptureVerdict::Full);
    EXPECT_EQ(sdCaptureVerdict(true, true, true, false, 1), CaptureVerdict::Busy);   // a format runs
    EXPECT_EQ(sdCaptureVerdict(true, true, false, true, 1), CaptureVerdict::Busy);   // a capture runs
    EXPECT_EQ(sdCaptureVerdict(false, false, true, false, 0), CaptureVerdict::Busy); // busy first, as the format verdict
    EXPECT_EQ(sdCaptureVerdict(false, false, false, false, 0), CaptureVerdict::NoCard);
    EXPECT_EQ(sdCaptureVerdict(true, false, false, false, 1), CaptureVerdict::NoCard);  // unformatted / mount failed
    EXPECT_EQ(sdCaptureVerdict(true, true, false, false, 0), CaptureVerdict::NoCard);   // index not scanned yet
}

TEST(SdApiTest, CaptureFileNames)
{
    char out[24];
    ASSERT_TRUE(bridge::captureFileName(7, out, sizeof(out)));
    EXPECT_STREQ(out, "DCIM/OAE_0007.jpg");
    ASSERT_TRUE(bridge::captureFileName(9999, out, sizeof(out)));
    EXPECT_STREQ(out, "DCIM/OAE_9999.jpg");
    EXPECT_FALSE(bridge::captureFileName(7, out, 17));  // 17 chars need 18 bytes
    EXPECT_TRUE(bridge::captureFileName(7, out, 18));
}

TEST(SdApiTest, CaptureIndexOfName)
{
    using bridge::captureIndexOf;
    EXPECT_EQ(captureIndexOf("OAE_0007.jpg"), 7u);
    EXPECT_EQ(captureIndexOf("OAE_0007.JPG"), 7u);  // FAT short name
    EXPECT_EQ(captureIndexOf("oae_9999.Jpg"), 9999u);
    EXPECT_EQ(captureIndexOf("OAE_0000.jpg"), 0u);
    EXPECT_EQ(captureIndexOf("OAE_007.jpg"), 0u);
    EXPECT_EQ(captureIndexOf("OAE_00071.jpg"), 0u);
    EXPECT_EQ(captureIndexOf("OAE_00a7.jpg"), 0u);
    EXPECT_EQ(captureIndexOf("IMG_0007.jpg"), 0u);
    EXPECT_EQ(captureIndexOf("OAE_0007.png"), 0u);
    EXPECT_EQ(captureIndexOf(""), 0u);
    EXPECT_EQ(captureIndexOf(nullptr), 0u);
}

TEST(SdApiTest, CaptureStateNames)
{
    using bridge::CaptureState;
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Idle), "idle");
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Busy), "busy");
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Saved), "saved");
    EXPECT_STREQ(bridge::captureStateName(CaptureState::Failed), "failed");
}
