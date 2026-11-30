#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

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
    SessionStart s{0.5, 20, 1, "M42", "20261129T210304Z"};
    EXPECT_EQ(id(s), "20261129-210304_M42_0.5s_x20");
    s.target[0] = '\0';
    EXPECT_EQ(id(s), "20261129-210304_0.5s_x20");
    SessionStart n{4, 10, 1, "NGC7000", ""};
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
    ASSERT_TRUE(sessionStatusJson({SessionState::Exposing, "S0001_0.5s_x20", 0.5, 20, 3, 0, nullptr, ""}, out,
                                  sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"exposing","id":"S0001_0.5s_x20","exp":0.5,"count":20,"done":3,"stacked":0,"stack":""})");
    ASSERT_TRUE(sessionStatusJson({SessionState::Failed, "x", 2, 1, 0, 0, "nocard", ""}, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"failed","id":"x","exp":2,"count":1,"done":0,"stacked":0,"error":"nocard","stack":""})");
    ASSERT_TRUE(sessionStatusJson({SessionState::Idle, "", 0, 0, 0, 0, nullptr, ""}, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"idle","id":"","exp":0,"count":0,"done":0,"stacked":0,"stack":""})");
}

TEST(SessionTest, FilePath)
{
    EXPECT_TRUE(camFilePathOk("OAE/STACK/S0001_M42_4s_x10_stack.jpg"));
    EXPECT_TRUE(camFilePathOk("DCIM/OAE_0007.JPG"));
    EXPECT_FALSE(camFilePathOk("OAE/STACK/../RAW/x.jpg"));
    EXPECT_FALSE(camFilePathOk("OAE/STACK/a/b.jpg"));
    EXPECT_FALSE(camFilePathOk("OAE/RAW/x/x_0001.fits"));
    EXPECT_FALSE(camFilePathOk("OAE/STACK/x_stack.fits"));
    EXPECT_FALSE(camFilePathOk("/OAE/STACK/x.jpg"));
    EXPECT_FALSE(camFilePathOk("DCIM/.jpg"));
    EXPECT_FALSE(camFilePathOk("DCIM/a b.jpg"));
    EXPECT_FALSE(camFilePathOk("DCIM/x..jpg"));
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
