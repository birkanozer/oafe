#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/Fits.hpp"
#include "core/Jpeg.hpp"
#include "core/Session.hpp"
#include "core/Stack.hpp"

using namespace bridge;

namespace
{
SessionPost post(const std::string &body, SessionStart &s, bool &stack)
{
    return sessionPostVerdict(body.data(), body.size(), s, stack);
}

std::string id(const SessionStart &s, uint32_t seq = 1)
{
    char out[64];
    return sessionId(s, seq, out, sizeof(out)) ? std::string(out) : std::string("<fail>");
}
}  // namespace

TEST(SessionTest, StartBodies)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"exp":0.5,"count":20,"gain":4,"target":"M42","time":"20261129T210304Z"})", s, stack),
              SessionPost::Start);
    EXPECT_DOUBLE_EQ(s.exp, 0.5);
    EXPECT_EQ(s.count, 20);
    EXPECT_EQ(s.gain, 4);
    EXPECT_STREQ(s.target, "M42");
    EXPECT_STREQ(s.time, "20261129T210304Z");
    ASSERT_EQ(post(R"({"exp":8,"count":5})", s, stack), SessionPost::Start);
    EXPECT_EQ(s.gain, 1);
    EXPECT_STREQ(s.target, "");
    EXPECT_STREQ(s.time, "");
    ASSERT_EQ(post(R"({"exp":2,"count":1,"gain":0})", s, stack), SessionPost::Start);
    EXPECT_EQ(s.gain, 1);  // 0 is x1
}

TEST(SessionTest, StopBodies)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"stop":true})", s, stack), SessionPost::Stop);
    EXPECT_TRUE(stack);
    ASSERT_EQ(post(R"({"stop":true,"stack":false})", s, stack), SessionPost::Stop);
    EXPECT_FALSE(stack);
    EXPECT_EQ(post(R"({"stop":false})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(post(R"({"stop":true,"exp":1})", s, stack), SessionPost::BadRequest);
}

TEST(SessionTest, RefusesBadStarts)
{
    SessionStart s{};
    bool stack = false;
    for (const char *b : {R"({})", R"({"exp":1})", R"({"count":3})", R"({"exp":0.001,"count":3})",
                          R"({"exp":51,"count":3})", R"({"exp":1,"count":0})", R"({"exp":1,"count":1000})",
                          R"({"exp":1,"count":3,"gain":17})", R"({"exp":1,"count":3,"gain":-1})",
                          R"({"exp":1,"count":3,"target":"M 42"})", R"({"exp":1,"count":3,"target":"M42/../x"})",
                          R"({"exp":1,"count":3,"target":"ABCDEFGHIJKLMNOPQ"})",
                          R"({"exp":1,"count":3,"time":"2026-11-29T21:03"})", R"({"exp":1,"count":3,"stack":false})",
                          R"({"exp":"1","count":3})", R"({"exp":1,"count":3.5})", "not json"})
        EXPECT_EQ(post(b, s, stack), SessionPost::BadRequest) << b;
}

TEST(SessionTest, ExpText)
{
    char out[16];
    const auto t = [&](double e) { return sessionExpText(e, out, sizeof(out)) ? std::string(out) : "<fail>"; };
    EXPECT_EQ(t(0.5), "0.5");
    EXPECT_EQ(t(4), "4");
    EXPECT_EQ(t(30), "30");
    EXPECT_EQ(t(0.01), "0.01");
    EXPECT_EQ(t(2.25), "2.25");
    EXPECT_EQ(t(1.0 / 3), "0.333");
    EXPECT_EQ(t(0), "<fail>");
}

TEST(SessionTest, Ids)
{
    SessionStart s{0.5, 20, 1, "M42", "20261129T210304Z", false};
    EXPECT_EQ(id(s), "20261129-210304_M42_0.5s_x20");
    s.target[0] = '\0';
    EXPECT_EQ(id(s), "20261129-210304_0.5s_x20");
    SessionStart n{4, 10, 1, "NGC7000", "", false};
    EXPECT_EQ(id(n, 7), "S0007_NGC7000_4s_x10");
    EXPECT_EQ(id(n, 0), "<fail>");
    EXPECT_EQ(id(n, 10000), "<fail>");
    char small[8];
    EXPECT_FALSE(sessionId(n, 7, small, sizeof(small)));
}

TEST(SessionTest, SeqOf)
{
    EXPECT_EQ(sessionSeqOf("S0007_M42_4s_x10"), 7u);
    EXPECT_EQ(sessionSeqOf("S9999_4s_x1"), 9999u);
    EXPECT_EQ(sessionSeqOf("S0000_x"), 0u);
    EXPECT_EQ(sessionSeqOf("S007_x"), 0u);
    EXPECT_EQ(sessionSeqOf("20261129-210304_M42_0.5s_x20"), 0u);
    EXPECT_EQ(sessionSeqOf("S00071"), 0u);
    EXPECT_EQ(sessionSeqOf(nullptr), 0u);
}

TEST(SessionTest, TimingShortUsesDriverFrame)
{
    const SessionTiming t = sessionTiming(0.5);
    EXPECT_EQ(t.hts, 2844);
    EXPECT_EQ(t.lines, 1758);  // 0.5 s / 284.4 us
    EXPECT_EQ(t.vts, 1968);
    EXPECT_NEAR(t.exposure, 0.5, 0.0002);
    EXPECT_NEAR(t.frame, 0.5597, 0.001);
}

TEST(SessionTest, TimingLongStretchesVtsThenHts)
{
    SessionTiming t = sessionTiming(8);
    EXPECT_EQ(t.hts, 2844);
    EXPECT_EQ(t.lines, 28129);
    EXPECT_EQ(t.vts, 28137);
    EXPECT_NEAR(t.exposure, 8, 0.0003);
    t = sessionTiming(30);
    EXPECT_GT(t.hts, 2844);
    EXPECT_LE(t.lines, kOvLinesMax);
    EXPECT_NEAR(t.exposure, 30, 0.001);
    t = sessionTiming(kSessionExpMax);
    EXPECT_LE(t.hts, kOvHtsMax);
    EXPECT_LE(t.vts, 65535);
    EXPECT_NEAR(t.exposure, kSessionExpMax, 0.001);
    t = sessionTiming(0.01);
    EXPECT_EQ(t.lines, 35);
    EXPECT_EQ(t.vts, 1968);
}

TEST(SessionTest, GainReg)
{
    EXPECT_EQ(sessionGainReg(0), 16);
    EXPECT_EQ(sessionGainReg(1), 16);
    EXPECT_EQ(sessionGainReg(4), 64);
    EXPECT_EQ(sessionGainReg(16), 256);
    EXPECT_EQ(sessionGainReg(100), 1023);
}

TEST(SessionTest, StatusJson)
{
    char out[256];
    ASSERT_TRUE(sessionStatusJson({SessionState::Exposing, "S0001_0.5s_x20", 0.5, 20, 3, 0, nullptr, "", "", 0.5f}, out,
                                  sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"exposing","id":"S0001_0.5s_x20","exp":0.5,"count":20,"done":3,"stacked":0,"stack":"","fits":"","sat":0.50,"over":false})");
    ASSERT_TRUE(sessionStatusJson({SessionState::Failed, "x", 2, 1, 0, 0, "nocard", "", "OAFE/STACK/x_stack.fits", 0}, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"failed","id":"x","exp":2,"count":1,"done":0,"stacked":0,"error":"nocard","stack":"","fits":"OAFE/STACK/x_stack.fits","sat":0.00,"over":false})");
    ASSERT_TRUE(sessionStatusJson({SessionState::Idle, "", 0, 0, 0, 0, nullptr, "", "", 0}, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"idle","id":"","exp":0,"count":0,"done":0,"stacked":0,"stack":"","fits":"","sat":0.00,"over":false})");
    // More than kSessionOverPct of the frame at 250 ADU or more: overexposed.
    ASSERT_TRUE(sessionStatusJson({SessionState::Saving, "y", 30, 10, 2, 0, nullptr, "", "", 3.25f}, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("sat":3.25,"over":true})"), nullptr);
    ASSERT_TRUE(sessionStatusJson({SessionState::Saving, "y", 30, 10, 2, 0, nullptr, "", "", 1.0f}, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("over":false)"), nullptr);
}

TEST(SessionTest, FilePath)
{
    EXPECT_EQ(camFileType("OAFE/STACK/S0001_M42_4s_x10_stack.jpg"), CamFileType::Jpeg);
    EXPECT_EQ(camFileType("DCIM/OAE_0007.JPG"), CamFileType::Jpeg);
    EXPECT_EQ(camFileType("OAFE/STACK/x_stack.fits"), CamFileType::Fits);
    EXPECT_EQ(camFileType("OAFE/DARK/20s_g4_dark.fits"), CamFileType::Fits);
    EXPECT_EQ(camFileType("OAFE/RAW/S0001_M42_4s_x10/S0001_M42_4s_x10_0001.fits"), CamFileType::Fits);
    EXPECT_EQ(camFileType("OAFE/RAW/S0001_M42_4s_x10/session.txt"), CamFileType::Text);
    EXPECT_FALSE(camFilePathOk("OAFE/STACK/../RAW/x.jpg"));
    EXPECT_FALSE(camFilePathOk("OAFE/STACK/a/b.jpg"));
    EXPECT_FALSE(camFilePathOk("OAFE/RAW/x.fits"));          // no session folder
    EXPECT_FALSE(camFilePathOk("OAFE/RAW/a/b/c.fits"));      // one folder only
    EXPECT_FALSE(camFilePathOk("OAFE/RAW/../STACK/x.fits"));
    EXPECT_FALSE(camFilePathOk("OAFE/RAW/x/x.jpg"));         // RAW holds FITS and session.txt only
    EXPECT_FALSE(camFilePathOk("OAFE/DARK/x.jpg"));
    EXPECT_FALSE(camFilePathOk("OAFE/STACK/x.txt"));
    EXPECT_FALSE(camFilePathOk("DCIM/x.fits"));
    EXPECT_FALSE(camFilePathOk("/OAFE/STACK/x.jpg"));
    EXPECT_FALSE(camFilePathOk("DCIM/.jpg"));
    EXPECT_FALSE(camFilePathOk("DCIM/a b.jpg"));
    EXPECT_FALSE(camFilePathOk("DCIM/x..jpg"));
    EXPECT_FALSE(camFilePathOk("OAFE/RAW//x.fits"));
    EXPECT_FALSE(camFilePathOk(nullptr));
}

// ---- Stack math ----

namespace
{
// A binned image with a flat background, mild noise, a hot pixel and Gaussian stars.
std::vector<uint16_t> field(int w, int h, const std::vector<Star> &stars, float sx = 0, float sy = 0)
{
    std::vector<uint16_t> img(static_cast<size_t>(w) * h);
    uint32_t seed = 12345;
    for (auto &v : img)
    {
        seed = seed * 1103515245u + 12345u;
        v    = static_cast<uint16_t>(400 + (seed >> 16) % 9);
    }
    for (const Star &s : stars)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const float dx = x - (s.x + sx), dy = y - (s.y + sy);
                img[static_cast<size_t>(y) * w + x] += static_cast<uint16_t>(s.flux * std::exp(-(dx * dx + dy * dy) / 2.0f));
            }
    img[static_cast<size_t>(50) * w + 60] = 4000;  // hot pixel: one binned pixel
    return img;
}
}  // namespace

TEST(StackTest, BinRowSumsBlocks)
{
    std::vector<uint8_t> rows(4 * 8);
    for (int r = 0; r < 4; ++r)
        for (int x = 0; x < 8; ++x)
            rows[r * 8 + x] = static_cast<uint8_t>(x < 4 ? 1 : 10);
    uint16_t out[2];
    stackBinRow(rows.data(), 8, 8, out);
    EXPECT_EQ(out[0], 16);
    EXPECT_EQ(out[1], 160);
}

TEST(StackTest, FindsStarsNotHotPixels)
{
    const std::vector<Star> stars{{30.3f, 40.6f, 800}, {100.0f, 20.0f, 2000}, {70.5f, 90.2f, 400}};
    const auto img = field(160, 120, stars);
    Star out[10];
    const int n = stackFindStars(img.data(), 160, 120, out, 10);
    ASSERT_EQ(n, 3);
    EXPECT_NEAR(out[0].x, 100.0f, 0.1f);  // brightest first
    EXPECT_NEAR(out[1].x, 30.3f, 0.15f);
    EXPECT_NEAR(out[1].y, 40.6f, 0.15f);
    for (int i = 0; i < n; ++i)
        EXPECT_FALSE(std::fabs(out[i].x - 60) < 1 && std::fabs(out[i].y - 50) < 1);
}

TEST(StackTest, NoStarsInFlatField)
{
    const auto img = field(160, 120, {});
    Star out[10];
    EXPECT_EQ(stackFindStars(img.data(), 160, 120, out, 10), 0);
}

TEST(StackTest, OffsetFromShiftedField)
{
    const std::vector<Star> stars{{30, 40, 800}, {100, 20, 2000}, {70, 90, 400}, {130, 100, 600}};
    const auto a = field(160, 120, stars);
    const auto b = field(160, 120, stars, 3.5f, -2.25f);
    Star ra[10], rb[10];
    const int na = stackFindStars(a.data(), 160, 120, ra, 10);
    const int nb = stackFindStars(b.data(), 160, 120, rb, 10);
    float dx = 0, dy = 0;
    int m    = 0;
    ASSERT_TRUE(stackOffset(ra, na, rb, nb, 1.5f, dx, dy, m));
    EXPECT_EQ(m, 4);
    EXPECT_NEAR(dx, 3.5f, 0.15f);
    EXPECT_NEAR(dy, -2.25f, 0.15f);
    EXPECT_EQ(stackEvenShift(dx), 14);
    EXPECT_EQ(stackEvenShift(dy) % 2, 0);  // about -9: an even shift next to it
    EXPECT_LE(std::abs(stackEvenShift(dy) + 9), 1);
}

TEST(StackTest, AlignIsConfidentOrZero)
{
    const std::vector<Star> stars{{30, 40, 800}, {100, 20, 2000}, {70, 90, 400}, {130, 100, 600}};
    const auto a = field(160, 120, stars);
    const auto b = field(160, 120, stars, 3.5f, -2.25f);
    Star ra[10], rb[10];
    const int na = stackFindStars(a.data(), 160, 120, ra, 10);
    const int nb = stackFindStars(b.data(), 160, 120, rb, 10);
    int dx = 1, dy = 1;
    ASSERT_TRUE(stackAlign(ra, na, rb, nb, 160, 120, dx, dy));
    EXPECT_EQ(dx, 14);
    EXPECT_EQ(dx % 2, 0);
    EXPECT_EQ(dy % 2, 0);
    // Too few stars: zero offset.
    EXPECT_FALSE(stackAlign(ra, 2, rb, nb, 160, 120, dx, dy));
    EXPECT_EQ(dx, 0);
    EXPECT_EQ(dy, 0);
    // A shift over a tenth of the frame is not trusted.
    const auto c = field(160, 120, stars, 20.0f, 0.0f);
    Star rc[10];
    const int nc = stackFindStars(c.data(), 160, 120, rc, 10);
    EXPECT_FALSE(stackAlign(ra, na, rc, nc, 160, 120, dx, dy));
    EXPECT_EQ(dx, 0);
    // Random points (noise, a lit scene) do not agree: zero offset.
    const Star noiseA[4] = {{10, 10, 5}, {50, 70, 5}, {90, 20, 5}, {140, 100, 5}};
    const Star noiseB[4] = {{33, 81, 5}, {120, 5, 5}, {64, 44, 5}, {7, 111, 5}};
    EXPECT_FALSE(stackAlign(noiseA, 4, noiseB, 4, 160, 120, dx, dy));
    EXPECT_EQ(dx, 0);
    EXPECT_EQ(dy, 0);
}

TEST(StackTest, RowRange)
{
    int ra = 0, rb = 0;
    ASSERT_TRUE(stackRowRange(0, 128, 0, 1920, ra, rb));
    EXPECT_EQ(ra, 0);
    EXPECT_EQ(rb, 128);
    ASSERT_TRUE(stackRowRange(0, 128, -10, 1920, ra, rb));  // frame rows start at ref row 10
    EXPECT_EQ(ra, 10);
    EXPECT_EQ(rb, 128);
    ASSERT_TRUE(stackRowRange(1792, 128, 6, 1920, ra, rb));  // last strip: frame row r+6 must be < 1920
    EXPECT_EQ(ra, 1792);
    EXPECT_EQ(rb, 1914);
    EXPECT_FALSE(stackRowRange(0, 128, -200, 1920, ra, rb));  // whole strip outside the frame
}

TEST(StackTest, OffsetFailsWithoutAgreement)
{
    const Star ref[3] = {{10, 10, 1}, {50, 50, 1}, {90, 20, 1}};
    const Star frm[3] = {{11, 70, 1}, {80, 5, 1}, {33, 33, 1}};
    float dx = 0, dy = 0;
    int m    = 0;
    EXPECT_FALSE(stackOffset(ref, 3, frm, 3, 1.0f, dx, dy, m));
    EXPECT_FALSE(stackOffset(ref, 0, frm, 3, 1.0f, dx, dy, m));
}

TEST(StackTest, AddRowShifts)
{
    const uint8_t adu[6] = {1, 2, 3, 4, 5, 6};
    float sum[6]         = {};
    uint16_t cnt[6]      = {};
    stackAddRow(adu, 6, 2, sum, cnt);
    EXPECT_FLOAT_EQ(sum[0], 3);
    EXPECT_FLOAT_EQ(sum[3], 6);
    EXPECT_EQ(cnt[4], 0);
    stackAddRow(adu, 6, -2, sum, cnt);
    EXPECT_FLOAT_EQ(sum[0], 3);
    EXPECT_FLOAT_EQ(sum[2], 5 + 1);
    EXPECT_EQ(cnt[0], 1);
    EXPECT_EQ(cnt[3], 2);
    EXPECT_EQ(cnt[5], 1);
}

TEST(StackTest, AduRoundTrip16)
{
    const uint8_t be[6] = {0x80, 0x00, 0x81, 0x00, 0x7F, 0x00};
    uint8_t adu[3];
    stackAduFrom16(be, 3, adu);
    EXPECT_EQ(adu[0], 0);
    EXPECT_EQ(adu[1], 1);
    EXPECT_EQ(adu[2], 255);
}

TEST(StackTest, PreviewIsBggrSuperpixel)
{
    // 4x4 block: B=10 at even/even, R=40 at odd/odd, G=20 elsewhere.
    float m[16];
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            m[y * 4 + x] = (y % 2 == 0 && x % 2 == 0) ? 10.0f : (y % 2 == 1 && x % 2 == 1) ? 40.0f : 20.0f;
    uint16_t rgb[3];
    stackPreviewRow(m, 4, 4, rgb);
    EXPECT_EQ(rgb[0], 40 * 256);
    EXPECT_EQ(rgb[1], 20 * 256);
    EXPECT_EQ(rgb[2], 10 * 256);
}

TEST(StackTest, StretchIsMonotonicAndPutsMedianLow)
{
    std::vector<uint16_t> rgb(3 * 1000);
    for (int i = 0; i < 1000; ++i)
        rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = static_cast<uint16_t>(1000 + i * (i < 990 ? 2 : 50));
    const Stretch s = stackStretchFor(rgb.data(), 1000);
    EXPECT_LT(s.lo, s.hi);
    std::vector<uint8_t> out(3 * 1000);
    stackApplyStretch(rgb.data(), 1000, s, out.data());
    for (int i = 1; i < 1000; ++i)
        EXPECT_GE(out[3 * i], out[3 * (i - 1)]);
    EXPECT_EQ(out[0], 0);
    EXPECT_EQ(out[3 * 999], 255);
}

TEST(SessionTest, TimeAfter)
{
    char out[24];
    ASSERT_TRUE(sessionTimeAfter("20261129T210304Z", 0, out, sizeof(out)));
    EXPECT_STREQ(out, "2026-11-29T21:03:04");
    ASSERT_TRUE(sessionTimeAfter("20261231T235959Z", 2, out, sizeof(out)));
    EXPECT_STREQ(out, "2027-01-01T00:00:01");
    ASSERT_TRUE(sessionTimeAfter("20280228T230000Z", 3600, out, sizeof(out)));
    EXPECT_STREQ(out, "2028-02-29T00:00:00");
    ASSERT_TRUE(sessionTimeAfter("20261129T210304Z", 86400 * 3 + 61, out, sizeof(out)));
    EXPECT_STREQ(out, "2026-12-02T21:04:05");
    EXPECT_FALSE(sessionTimeAfter("2026-11-29", 0, out, sizeof(out)));
}

TEST(SessionTest, FitsCardCountsFramesStackAndMargin)
{
    constexpr uint64_t kMB    = 1024ull * 1024ull;
    constexpr uint64_t frame  = 9817920;  // a 2556x1920 16-bit FITS frame
    constexpr uint64_t stack  = 19632960 + 128 * 1024;
    const uint64_t needMB     = (20 * frame + stack + kMB - 1) / kMB + kSessionMarginMB;
    EXPECT_TRUE(sessionFitsCard(20, frame, stack, static_cast<uint32_t>(needMB)));
    EXPECT_FALSE(sessionFitsCard(20, frame, stack, static_cast<uint32_t>(needMB - 1)));
    EXPECT_FALSE(sessionFitsCard(1, frame, stack, 0));  // no card space known: refused
    // 999 frames (about 9.4 GB) must not wrap in 32 bits: a 4 GB card is refused, a 16 GB one is fine.
    EXPECT_FALSE(sessionFitsCard(999, frame, stack, 4096));
    EXPECT_TRUE(sessionFitsCard(999, frame, stack, 16384));
}

TEST(SessionTest, DarkBodies)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"exp":20,"count":10,"gain":4,"dark":true})", s, stack), SessionPost::Start);
    EXPECT_TRUE(s.dark);
    EXPECT_STREQ(s.target, "DARK");  // no target: the id says DARK
    EXPECT_EQ(id(s), "S0001_DARK_20s_x10");
    ASSERT_EQ(post(R"({"exp":20,"count":10,"dark":true,"target":"M42"})", s, stack), SessionPost::Start);
    EXPECT_STREQ(s.target, "M42");
    ASSERT_EQ(post(R"({"exp":20,"count":10,"dark":false})", s, stack), SessionPost::Start);
    EXPECT_FALSE(s.dark);
    EXPECT_STREQ(s.target, "");
    EXPECT_EQ(post(R"({"stop":true,"dark":true})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(post(R"({"exp":20,"count":10,"dark":1})", s, stack), SessionPost::BadRequest);
}

TEST(SessionTest, DarkNameFollowsTheRealExposure)
{
    char n[48];
    ASSERT_TRUE(darkName(sessionTiming(5).exposure, 1, n, sizeof(n)));
    EXPECT_STREQ(n, "5s_g1_dark.fits");
    ASSERT_TRUE(darkName(sessionTiming(20).exposure, 4, n, sizeof(n)));
    EXPECT_STREQ(n, "20s_g4_dark.fits");
    ASSERT_TRUE(darkName(sessionTiming(50).exposure, 16, n, sizeof(n)));
    EXPECT_STREQ(n, "50s_g16_dark.fits");
    ASSERT_TRUE(darkName(sessionTiming(0.5).exposure, 2, n, sizeof(n)));
    EXPECT_STREQ(n, "0.5s_g2_dark.fits");
    EXPECT_FALSE(darkName(5, 0, n, sizeof(n)));
    EXPECT_FALSE(darkName(5, 1, n, 8));
}

TEST(SessionTest, DarkMatchesOnlyItsSettings)
{
    static char hdr[kFitsBlock];
    auto make = [&](int bitpix, int w, double exp, int gain, const char *type) {
        FitsHeader h{bitpix, w, 1920, exp, gain, nullptr, "DARK", "BGGR", type, bitpix < 0 ? 10 : 0, nullptr, "t",
                     nullptr, nullptr};
        return fitsHeader(h, hdr, sizeof(hdr));
    };
    const double e = sessionTiming(20).exposure;
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_TRUE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920));
    EXPECT_TRUE(darkMatches(hdr, sizeof(hdr), e * 1.004, 4, 2556, 1920));
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e * 1.01, 4, 2556, 1920));  // other exposure
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 1, 2556, 1920));         // other gain
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2560, 1920));         // other size
    ASSERT_GT(make(-32, 2556, e, 4, "LIGHT"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920));  // a light stack is no dark
    ASSERT_GT(make(16, 2556, e, 4, "DARK"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920));  // a single dark frame, not the master
}

TEST(StackTest, DarkFrom32ScalesAndClamps)
{
    const float v[4] = {67.0f / 255, 0.0f, -0.1f, 2.0f};
    uint8_t be[16];
    fitsRowF32(v, 4, be);
    uint16_t d[4];
    stackDarkFrom32(be, 4, d);
    EXPECT_EQ(d[0], 67 * 256);
    EXPECT_EQ(d[1], 0);
    EXPECT_EQ(d[2], 0);
    EXPECT_EQ(d[3], 65535);
}

TEST(StackTest, DarkIsSubtractedAtTheSensorPixelBeforeTheShift)
{
    // A hot pixel at sensor x = 4 (200 ADU in the frame, 190 in the dark), black 67, sky 10 above it. With a shift of 2
    // the reference x = 2 takes sensor x = 4: the hot pixel goes away there, not at reference x = 4.
    uint8_t adu[8]   = {77, 77, 77, 77, 200, 77, 77, 77};
    uint16_t dark[8] = {};
    for (auto &d : dark)
        d = 67 * 256;
    dark[4]         = 190 * 256;  // the hot pixel's dark level (black included)
    float sum[8]    = {};
    uint16_t cnt[8] = {};
    stackAddRowDark(adu, dark, 8, 2, sum, cnt);
    for (int x = 0; x < 6; ++x)
        EXPECT_FLOAT_EQ(sum[x], 10) << x;
    EXPECT_EQ(cnt[6], 0);
    EXPECT_EQ(cnt[0], 1);
}

TEST(StackTest, PreviewClampsNegativeMeans)
{
    std::vector<float> m(4 * 4, -3.0f);
    uint16_t rgb[3];
    stackPreviewRow(m.data(), 4, 4, rgb);
    EXPECT_EQ(rgb[0], 0);
    EXPECT_EQ(rgb[1], 0);
    EXPECT_EQ(rgb[2], 0);
}

TEST(StackTest, DebayerFlatColourIsExact)
{
    // BGGR mosaic of one colour: B 1000, G 2000, R 3000 everywhere -> every output pixel (3000, 2000, 1000).
    const int w = 8, h = 4;
    std::vector<uint16_t> m(w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            m[y * w + x] = (y % 2 == 0) ? (x % 2 == 0 ? 1000 : 2000) : (x % 2 == 0 ? 2000 : 3000);
    std::vector<uint16_t> rgb(3 * w);
    for (int y = 0; y < h; ++y)
    {
        const uint16_t *up   = &m[(y > 0 ? y - 1 : y + 1) * w];
        const uint16_t *down = &m[(y < h - 1 ? y + 1 : y - 1) * w];
        stackDebayerRow(up, &m[y * w], down, w, y, rgb.data());
        for (int x = 0; x < w; ++x)
        {
            EXPECT_EQ(rgb[3 * x], 3000) << x << "," << y;
            EXPECT_EQ(rgb[3 * x + 1], 2000) << x << "," << y;
            EXPECT_EQ(rgb[3 * x + 2], 1000) << x << "," << y;
        }
    }
}

TEST(StackTest, DebayerInterpolatesNeighbours)
{
    // Row 0 (B G B G ...): B at even x = 100 * x, G = 7; rows 1 (G R ...): R at odd x = 50.
    const int w = 6;
    uint16_t r0[w], r1[w];
    for (int x = 0; x < w; ++x)
    {
        r0[x] = x % 2 == 0 ? static_cast<uint16_t>(100 * x + 100) : 7;
        r1[x] = x % 2 == 0 ? 7 : 50;
    }
    uint16_t rgb[3 * w];
    stackDebayerRow(r1, r0, r1, w, 0, rgb);
    EXPECT_EQ(rgb[3 * 1 + 2], (100 + 300) / 2);  // B at the green x = 1: mean of its left and right blues
    EXPECT_EQ(rgb[3 * 1], 50);                   // R there: mean of the reds above and below
    EXPECT_EQ(rgb[3 * 2 + 1], 7);                // G at the blue x = 2: its four greens
    EXPECT_EQ(rgb[3 * 2], 50);                   // R there: the diagonals
    EXPECT_EQ(rgb[3 * 5 + 2], 500);              // right edge mirrors: the blue at x = 4 on both sides
}

TEST(StackTest, StretchLutMatchesApply)
{
    std::vector<uint16_t> rgb(3 * 1000);
    for (int i = 0; i < 3000; ++i)
        rgb[i] = static_cast<uint16_t>(500 + i * 13);
    const Stretch s = stackStretchFor(rgb.data(), 1000);
    std::vector<uint8_t> lut(65536), out(3000);
    stackStretchLut(s, lut.data());
    stackApplyStretch(rgb.data(), 1000, s, out.data());
    for (int i = 0; i < 3000; ++i)
        EXPECT_EQ(lut[rgb[i]], out[i]) << i;
    EXPECT_EQ(lut[0], 0);
    EXPECT_EQ(lut[65535], 255);
}

namespace
{
bool toVector(void *ctx, const uint8_t *d, size_t n)
{
    static_cast<std::vector<uint8_t> *>(ctx)->insert(static_cast<std::vector<uint8_t> *>(ctx)->end(), d, d + n);
    return true;
}
bool failSink(void *, const uint8_t *, size_t) { return false; }
}  // namespace

TEST(JpegTest, BaselineStructureAndSize)
{
    // 37 x 21 (not multiples of 8): a colour gradient, fed in bands of 8 rows and a last band of 5.
    const int w = 37, h = 21;
    std::vector<uint8_t> img(3 * w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            img[3 * (y * w + x)]     = static_cast<uint8_t>(x * 255 / (w - 1));
            img[3 * (y * w + x) + 1] = static_cast<uint8_t>(y * 255 / (h - 1));
            img[3 * (y * w + x) + 2] = 128;
        }
    std::vector<uint8_t> out;
    uint8_t buf[100];
    JpegWriter j;
    ASSERT_TRUE(j.begin(w, h, 90, buf, sizeof(buf), toVector, &out));
    ASSERT_TRUE(j.addRows(img.data(), 3 * w, 8));
    ASSERT_TRUE(j.addRows(img.data() + 3 * w * 8, 3 * w, 8));
    ASSERT_TRUE(j.addRows(img.data() + 3 * w * 16, 3 * w, 5));
    ASSERT_TRUE(j.end());
    ASSERT_GT(out.size(), 600u);
    EXPECT_EQ(out[0], 0xFF);
    EXPECT_EQ(out[1], 0xD8);
    EXPECT_EQ(out[out.size() - 2], 0xFF);
    EXPECT_EQ(out[out.size() - 1], 0xD9);
    // SOF0 carries the size.
    size_t sof = 0;
    for (size_t i = 0; i + 1 < out.size(); ++i)
        if (out[i] == 0xFF && out[i + 1] == 0xC0)
        {
            sof = i;
            break;
        }
    ASSERT_GT(sof, 0u);
    EXPECT_EQ(out[sof + 5] << 8 | out[sof + 6], h);
    EXPECT_EQ(out[sof + 7] << 8 | out[sof + 8], w);
    // Entropy data never holds a marker: every FF is followed by 00, up to EOI.
    size_t sos = 0;
    for (size_t i = sof; i + 1 < out.size(); ++i)
        if (out[i] == 0xFF && out[i + 1] == 0xDA)
        {
            sos = i;
            break;
        }
    ASSERT_GT(sos, 0u);
    for (size_t i = sos + 14; i + 2 < out.size(); ++i)
    {
        if (out[i] == 0xFF)
        {
            EXPECT_EQ(out[i + 1], 0x00) << i;
        }
    }
    // For a look with a real decoder (bench): OAFE_JPEG_OUT=path writes the file.
    const char *path = std::getenv("OAFE_JPEG_OUT");
    FILE *f          = path ? std::fopen(path, "wb") : nullptr;
    if (f)
    {
        std::fwrite(out.data(), 1, out.size(), f);
        std::fclose(f);
    }
}

TEST(JpegTest, RefusesBadUse)
{
    std::vector<uint8_t> out;
    uint8_t buf[100], px[3 * 16 * 8] = {};
    JpegWriter j;
    EXPECT_FALSE(j.begin(0, 8, 90, buf, sizeof(buf), toVector, &out));
    ASSERT_TRUE(j.begin(16, 16, 90, buf, sizeof(buf), toVector, &out));
    EXPECT_FALSE(j.addRows(px, 3 * 16, 5));  // not the last band: a multiple of 8 needed
    JpegWriter k;
    ASSERT_TRUE(k.begin(16, 8, 90, buf, sizeof(buf), toVector, &out));
    ASSERT_TRUE(k.addRows(px, 3 * 16, 8));
    EXPECT_TRUE(k.end());
    JpegWriter m;
    ASSERT_TRUE(m.begin(16, 16, 90, buf, sizeof(buf), toVector, &out));
    ASSERT_TRUE(m.addRows(px, 3 * 16, 8));
    EXPECT_FALSE(m.end());  // 8 of 16 rows
    JpegWriter f;
    uint8_t small[64];
    EXPECT_FALSE(f.begin(16, 8, 90, small, sizeof(small), failSink, nullptr));  // the sink refuses the headers
}

TEST(JpegTest, NoiseAndEdgesEncode)
{
    // Noise and hard edges (large coefficients, long zero runs) at quality 100 and 50: whole, marker-free streams.
    const int w = 64, h = 48;
    std::vector<uint8_t> img(3 * w * h);
    uint32_t seed = 12345;
    for (int i = 0; i < w * h; ++i)
    {
        seed     = seed * 1103515245u + 12345u;
        const int x = i % w, y = i / w;
        const bool edge = ((x / 8) + (y / 8)) % 2 == 0;
        img[3 * i]     = static_cast<uint8_t>(y < h / 2 ? (seed >> 16) & 0xFF : edge ? 255 : 0);
        img[3 * i + 1] = static_cast<uint8_t>(y < h / 2 ? (seed >> 8) & 0xFF : edge ? 0 : 255);
        img[3 * i + 2] = static_cast<uint8_t>(y < h / 2 ? seed & 0xFF : 40);
    }
    for (int q : {100, 50})
    {
        std::vector<uint8_t> out;
        uint8_t buf[256];
        JpegWriter j;
        ASSERT_TRUE(j.begin(w, h, q, buf, sizeof(buf), toVector, &out));
        ASSERT_TRUE(j.addRows(img.data(), 3 * w, h));
        ASSERT_TRUE(j.end());
        EXPECT_EQ(out[out.size() - 1], 0xD9);
        const char *dir = std::getenv("OAFE_JPEG_DIR");
        if (dir)
        {
            char path[512];
            std::snprintf(path, sizeof(path), "%s/noise_q%d.jpg", dir, q);
            FILE *f = std::fopen(path, "wb");
            if (f)
            {
                std::fwrite(out.data(), 1, out.size(), f);
                std::fclose(f);
            }
            std::snprintf(path, sizeof(path), "%s/noise.rgb", dir);
            f = std::fopen(path, "wb");
            if (f)
            {
                std::fwrite(img.data(), 1, img.size(), f);
                std::fclose(f);
            }
        }
    }
}

// White balance: a sky at a 67 ADU pedestal with a colour cast (R weak, B strong, B's black lower), stars with the
// same cast on 5 % of the blocks and a clipped star. The gains undo the cast above each channel's median; the clipped
// block does not count.
TEST(StackTest, WhiteBalanceGreyWorldAbovePerChannelBlack)
{
    constexpr size_t kN = 10000;
    std::vector<uint16_t> rgb(3 * kN);
    for (size_t i = 0; i < kN; ++i)
    {
        const float star = i % 20 == 7 ? 4.0f + static_cast<float>(i % 7) : 0.0f;  // ADU above the sky, as G sees it
        rgb[3 * i]     = static_cast<uint16_t>((68 + 0.5f * star) * 256);
        rgb[3 * i + 1] = static_cast<uint16_t>((69 + 1.0f * star) * 256);
        rgb[3 * i + 2] = static_cast<uint16_t>((64 + 2.0f * star) * 256);
    }
    for (size_t i = 0; i < 20; ++i)  // a clipped star: red full, others not (it would pull R up)
    {
        rgb[3 * i]     = 255 * 256;
        rgb[3 * i + 1] = 200 * 256;
        rgb[3 * i + 2] = 100 * 256;
    }
    const WhiteBal wb = stackWhiteBalance(rgb.data(), kN, 250 * 256);
    ASSERT_TRUE(wb.fromStack);
    EXPECT_NEAR(wb.black[0] / 256, 68, 0.1);
    EXPECT_NEAR(wb.black[2] / 256, 64, 0.1);
    EXPECT_FLOAT_EQ(wb.gain[1], 1.0f);
    EXPECT_NEAR(wb.gain[0], 2.0, 0.05);
    EXPECT_NEAR(wb.gain[2], 0.5, 0.02);
    // Applied: a star comes out grey (R ~ G ~ B), the sky at G's black.
    const uint16_t raw[3] = {static_cast<uint16_t>((68 + 3.0f) * 256), static_cast<uint16_t>((69 + 6.0f) * 256),
                             static_cast<uint16_t>((64 + 12.0f) * 256)};
    uint16_t px[3] = {raw[0], raw[1], raw[2]};
    stackApplyWhiteBal(px, 1, wb);
    EXPECT_NEAR(px[0], px[1], 0.3 * 256);
    EXPECT_NEAR(px[2], px[1], 0.3 * 256);
    // The tables give what the stretch of the balanced value gives.
    std::vector<uint8_t> lut(3 * 65536);
    const Stretch st{67.0f * 256, 80.0f * 256, 0.3f};
    stackWhiteBalLut(st, wb, lut.data());
    uint8_t want[3];
    stackApplyStretch(px, 1, st, want);
    for (int c = 0; c < 3; ++c)
        EXPECT_NEAR(lut[c * 65536 + raw[c]], want[c], 1);
}

// The binned preview's R and B noise is sqrt(2) wider than G's (a 4x4 block holds 4 R, 8 G, 4 B pixels). A neutral
// field with neutral stars must not turn green or magenta.
TEST(StackTest, WhiteBalanceIgnoresWiderRedBlueNoise)
{
    constexpr size_t kN = 40000;
    std::vector<uint16_t> rgb(3 * kN);
    uint32_t seed = 12345;
    const auto uni = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return (static_cast<double>(seed >> 8) + 0.5) / 16777216.0;
    };
    const auto gauss = [&]() { return std::sqrt(-2 * std::log(uni())) * std::cos(6.283185307179586 * uni()); };
    const double sg = 0.5, srb = 0.5 * std::sqrt(2.0);  // ADU
    for (size_t i = 0; i < kN; ++i)
    {
        const double star = i % 25 == 3 ? 3.0 : 0.0;
        rgb[3 * i]     = static_cast<uint16_t>(std::lround((70 + star + srb * gauss()) * 256));
        rgb[3 * i + 1] = static_cast<uint16_t>(std::lround((70 + star + sg * gauss()) * 256));
        rgb[3 * i + 2] = static_cast<uint16_t>(std::lround((70 + star + srb * gauss()) * 256));
    }
    const WhiteBal wb = stackWhiteBalance(rgb.data(), kN, 250 * 256);
    ASSERT_TRUE(wb.fromStack);  // the stars are 8 sigma in R + 2G + B
    EXPECT_NEAR(wb.gain[0], 1.0, 0.05);
    EXPECT_NEAR(wb.gain[2], 1.0, 0.05);
}

TEST(StackTest, WhiteBalanceNoneOrManual)
{
    constexpr size_t kN = 1000;
    std::vector<uint16_t> flat(3 * kN, 67 * 256);  // nothing above black (a dark or a cap-on stack)
    WhiteBal wb = stackWhiteBalance(flat.data(), kN, 250 * 256);
    EXPECT_FALSE(wb.fromStack);
    EXPECT_FLOAT_EQ(wb.gain[0], 1.0f);
    EXPECT_FLOAT_EQ(wb.black[0], 0.0f);
    uint16_t px[3] = {1000, 2000, 3000};
    stackApplyWhiteBal(px, 1, wb);  // no change
    EXPECT_EQ(px[0], 1000);
    EXPECT_EQ(px[2], 3000);
    std::vector<uint16_t> clipped(3 * kN, 255 * 256);  // all clipped
    EXPECT_FALSE(stackWhiteBalance(clipped.data(), kN, 250 * 256).fromStack);
    wb = stackWhiteBalance(flat.data(), kN, 250 * 256, 1.5f, 9.0f);  // manual, B clamped
    EXPECT_FALSE(wb.fromStack);
    EXPECT_FLOAT_EQ(wb.gain[0], 1.5f);
    EXPECT_FLOAT_EQ(wb.gain[2], kWbGainMax);
    EXPECT_NEAR(wb.black[1] / 256, 67, 0.1);
}
