#include <gtest/gtest.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "core/Darks.hpp"
#include "core/Fits.hpp"
#include "core/Jpeg.hpp"
#include "core/Nights.hpp"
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
    EXPECT_FALSE(s.dither);
    // Dithering (v0.22): any light start; never a dark run or a stop.
    ASSERT_EQ(post(R"({"exp":20,"count":20,"dither":true})", s, stack), SessionPost::Start);
    EXPECT_TRUE(s.dither);
    ASSERT_EQ(post(R"({"preset":true,"exp":20,"gain":2,"count":10,"dither":false})", s, stack), SessionPost::Start);
    EXPECT_FALSE(s.dither);
    ASSERT_EQ(post(R"({"auto":true,"gain":2,"count":10,"dither":true})", s, stack), SessionPost::Start);
    EXPECT_TRUE(s.dither);
    EXPECT_EQ(post(R"({"exp":20,"count":20,"dark":true,"dither":true})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(post(R"({"exp":20,"count":20,"dither":1})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(post(R"({"stop":true,"dither":true})", s, stack), SessionPost::BadRequest);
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
                          R"({"exp":1,"count":3,"gain":9})", R"({"exp":1,"count":3,"gain":-1})",
                          R"({"exp":1,"count":3,"target":"M 42"})", R"({"exp":1,"count":3,"target":"M42/../x"})",
                          R"({"exp":1,"count":3,"target":"ABCDEFGHIJKLMNOPQ"})",
                          R"({"exp":1,"count":3,"time":"2026-11-29T21:03"})", R"({"exp":1,"count":3,"stack":false})",
                          R"({"exp":"1","count":3})", R"({"exp":1,"count":3.5})", "not json"})
        EXPECT_EQ(post(b, s, stack), SessionPost::BadRequest) << b;
}

// A re-stack takes exposure and gain from a card frame's header: NaN, zero, over the caps or a gain outside 1..max is refused.
TEST(SessionTest, RestackHeaderValues)
{
    EXPECT_TRUE(sessionRestackOk(0.5, 1));
    EXPECT_TRUE(sessionRestackOk(kSessionExpMax, kSessionGainMax));
    for (double e : {0.0, -1.0, kSessionExpMax + 0.1, std::nan(""), HUGE_VAL})
        EXPECT_FALSE(sessionRestackOk(e, 1)) << e;
    for (int g : {0, -1, kSessionGainMax + 1})
        EXPECT_FALSE(sessionRestackOk(1, g)) << g;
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
    // The run folder in the nights tree, "<target>_<exp>s_x<gain>_n<count>_<UTC start>"; night noon to noon UTC
    // (core/Nights).
    SessionStart s{0.5, 20, 4, "M42", "20261129T210304Z", false};
    EXPECT_EQ(id(s), "M42_0.5s_x4_n20_20261129210304");
    s.target[0] = '\0';
    EXPECT_EQ(id(s), "NT_0.5s_x4_n20_20261129210304");  // no target: NT
    SessionStart n{4, 10, 1, "NGC7000", "", false};
    EXPECT_EQ(id(n, 7), "NGC7000_4s_x1_n10_S0007");  // no clock: the S number in the time's place
    EXPECT_EQ(id(n, 0), "<fail>");
    EXPECT_EQ(id(n, 10000), "<fail>");
    SessionStart d{20, 20, 2, "DARK", "20261206T023000Z", true};
    EXPECT_EQ(id(d), "DARK_20s_x2_n20_20261206023000");  // a dark run's target is DARK
    char small[8];
    EXPECT_FALSE(sessionId(n, 7, small, sizeof(small)));
    char dir[96];
    ASSERT_TRUE(sessionDir(s, 1, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/2026-11-29/RAWS/NT_0.5s_x4_n20_20261129210304");
    ASSERT_TRUE(sessionDir(d, 1, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/DARKS/RUNS/DARK_20s_x2_n20_20261206023000");  // beside the masters, no night
    ASSERT_TRUE(sessionDir(n, 7, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/NODATE/RAWS/NGC7000_4s_x1_n10_S0007");  // no clock
    EXPECT_FALSE(sessionDir(n, 0, dir, sizeof(dir)));
    EXPECT_FALSE(sessionDir(n, 7, dir, 20));
    // A site known: the local night (135 E switches at 01:00 UTC).
    SessionStart j{20, 20, 2, "M42", "20261206T013000Z", false};
    j.site = {135, true};
    ASSERT_TRUE(sessionDir(j, 1, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/2026-12-06/RAWS/M42_20s_x2_n20_20261206013000");
    // A dark run has no night folder: a batch's pairs all go to OAFE/DARKS/RUNS, each named by its own time.
    SessionStart k{20, 20, 2, "DARK", "20261206T013000Z", true};
    k.site     = {135, true};
    k.nightUtc = nights::utcOfCompact("20261206T005000Z");
    ASSERT_TRUE(sessionDir(k, 1, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/DARKS/RUNS/DARK_20s_x2_n20_20261206013000");
    k.time[0] = '\0';  // no clock: the S number
    ASSERT_TRUE(sessionDir(k, 3, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/DARKS/RUNS/DARK_20s_x2_n20_S0003");
}

// NT is the name's "no target", so a user target NT is refused; the frame count stops at 999, the three digits of a
// frame's name.
TEST(SessionTest, NtAndTheFrameLimit)
{
    SessionStart s{};
    bool stack = false;
    for (const char *b : {R"({"exp":1,"count":3,"target":"NT"})", R"({"exp":1,"count":3,"target":"nt"})",
                          R"({"auto":true,"gain":1,"count":10,"target":"NT"})"})
        EXPECT_EQ(post(b, s, stack), SessionPost::BadRequest) << b;
    ASSERT_EQ(post(R"({"exp":1,"count":3,"target":"NTX"})", s, stack), SessionPost::Start);
    EXPECT_EQ(id(s), "NTX_1s_x1_n3_S0001");
    ASSERT_EQ(post(R"({"exp":1,"count":999})", s, stack), SessionPost::Start);
    EXPECT_EQ(s.count, 999);
    EXPECT_EQ(post(R"({"exp":1,"count":1000})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(kSessionCountMax, 999);
    char f[96];
    EXPECT_TRUE(nights::runFile(nights::RunFile::Frame, "NT_1s_x1_n999_S0001", kSessionCountMax, f, sizeof(f)));
    EXPECT_FALSE(nights::runFile(nights::RunFile::Frame, "NT_1s_x1_n999_S0001", kSessionCountMax + 1, f, sizeof(f)));
}

// The session's files by its folder name (core/Nights runFile), one helper for the writers and the readers.
TEST(SessionTest, FilesFollowTheFolder)
{
    SessionStart s{20, 20, 1, "UMA", "20261207T031233Z", false, SessionMode::Auto};
    const std::string base = id(s);
    EXPECT_EQ(base, "UMA_auto20s_x1_n20_20261207031233");
    char f[96];
    ASSERT_TRUE(nights::runFile(nights::RunFile::Text, base.c_str(), 0, f, sizeof(f)));
    EXPECT_STREQ(f, "UMA_auto20s_x1_n20_20261207031233.txt");
    ASSERT_TRUE(nights::runFile(nights::RunFile::Frame, base.c_str(), 20, f, sizeof(f)));
    EXPECT_STREQ(f, "UMA_auto20s_x1_n20_20261207031233_020.fits");
}

TEST(SessionTest, SeqOf)
{
    EXPECT_EQ(sessionSeqOf("M42_4s_x1_n10_S0007"), 7u);  // the new form: at the end
    EXPECT_EQ(sessionSeqOf("DARK_4s_x1_n10_S0042-2"), 42u);
    EXPECT_EQ(sessionSeqOf("S0007_4s_x1_n10_20261205213000"), 0u);  // a target called S0007, with a clock
    EXPECT_EQ(sessionSeqOf("S0007_4s_x1_n10_S0003"), 3u);
    EXPECT_EQ(sessionSeqOf("M42_4s_x1_n10_20261205213000"), 0u);
    EXPECT_EQ(sessionSeqOf("S0007_M42_4s_x1_n10"), 7u);
    EXPECT_EQ(sessionSeqOf("S0012_SHOT.jpg"), 12u);
    EXPECT_EQ(sessionSeqOf("S9999_4s_x1"), 9999u);
    EXPECT_EQ(sessionSeqOf("S0000_x"), 0u);
    EXPECT_EQ(sessionSeqOf("S007_x"), 0u);
    EXPECT_EQ(sessionSeqOf("20261129-210304_M42_0.5s_x20"), 0u);
    EXPECT_EQ(sessionSeqOf("S00071"), 0u);
    EXPECT_EQ(sessionSeqOf(nullptr), 0u);
}

// Exposure slots lost between two kept frames, from their start times (bench t10: one slot of a 20-frame run went
// without a log line).
TEST(SessionTest, LostSlotsBetweenFrames)
{
    EXPECT_EQ(sessionLostSlots(0, 10'004'000, 10000, 4400), 0);  // the next slot (the sensor runs a few ms long)
    EXPECT_EQ(sessionLostSlots(0, 20'007'000, 10000, 4400), 1);  // bench t10: back after 4.4 s, one slot skipped
    EXPECT_EQ(sessionLostSlots(0, 30'000'000, 10000, 4400), 2);
    EXPECT_EQ(sessionLostSlots(0, 14'000'000, 10000, 4400), 0);  // under 1.5 periods: jitter, not a lost slot
    EXPECT_EQ(sessionLostSlots(0, 16'000'000, 10000, 4400), 1);
    EXPECT_EQ(sessionLostSlots(0, 20'007'000, 10000, 10000), 0);  // the task was busy a whole period: its own doing
    // The 0.56 s minimum frame: calibration and save (seconds) skip slots by design, never reported.
    EXPECT_EQ(sessionLostSlots(0, 4'480'000, 560, 3900), 0);
    EXPECT_EQ(sessionLostSlots(0, 1'680'000, 560, 100), 2);  // unless the task was back within a period
    EXPECT_EQ(sessionLostSlots(5'000'000, 5'000'000, 560, 0), 0);  // never negative
    EXPECT_EQ(sessionLostSlots(5'000'000, 1'000'000, 560, 0), 0);
    EXPECT_EQ(sessionLostSlots(0, 10'000'000, 0, 0), 0);  // no period known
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
    t = sessionTiming(20);
    EXPECT_GT(t.hts, 2844);
    EXPECT_LE(t.lines, kOvLinesMax);
    EXPECT_NEAR(t.exposure, 20, 0.001);
    t = sessionTiming(kSessionExpMax);
    EXPECT_LE(t.hts, kOvHtsMax);
    EXPECT_LE(t.vts, 32767);
    EXPECT_NEAR(t.exposure, kSessionExpMax, 0.001);
    t = sessionTiming(0.01);
    EXPECT_EQ(t.lines, 35);
    EXPECT_EQ(t.vts, 1968);
}

// The sensor's VTS saturates at 0x7FFF: a longer plan was cut (10 s gave 9.3 s, 20 s gave 10 s).
TEST(SessionTest, TimingNeverExceedsTheSensorVtsAndIsTrue)
{
    for (int c = 1; c <= 2600; ++c)
        EXPECT_LE(sessionTiming(c * 0.01).vts, 32767) << c * 0.01;
    for (double e : {10.0, 15.0, 20.0, 25.0, 26.0})
        EXPECT_NEAR(sessionTiming(e).exposure, e, 0.001) << e;
    EXPECT_EQ(sessionTiming(10).hts, 3053);
    EXPECT_EQ(sessionTiming(20).hts, 6106);
}

// Old frames named a longer exposure than they got: a re-stack must not pair them with a true-exposure master.
TEST(SessionTest, ExposureWasCutOnlyForOldLongFrames)
{
    EXPECT_TRUE(exposureWasCut(0, 20));
    EXPECT_TRUE(exposureWasCut(0, kExpCutBeforeFix + 0.001));
    EXPECT_FALSE(exposureWasCut(0, kExpCutBeforeFix));
    EXPECT_FALSE(exposureWasCut(0, 5));
    EXPECT_FALSE(exposureWasCut(32767, 20));  // the card is there: the exposure is true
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
    char out[512];
    ASSERT_TRUE(sessionStatusJson({SessionState::Exposing, "S0001_0.5s_x1_n20", 0.5, 20, 3, 0, nullptr, "", "", 0.5f}, out,
                                  sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"exposing","mode":"custom","id":"S0001_0.5s_x1_n20","dir":"","exp":0.5,"count":20,"done":3,"stacked":0,"stack":"","fits":"","sat":0.50,"over":false})");
    ASSERT_TRUE(sessionStatusJson({SessionState::Failed, "x", 2, 1, 0, 0, "nocard", "", "OAFE/DARKS/2s_x1.fits", 0}, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"failed","mode":"custom","id":"x","dir":"","exp":2,"count":1,"done":0,"stacked":0,"error":"nocard","stack":"","fits":"OAFE/DARKS/2s_x1.fits","sat":0.00,"over":false})");
    SessionStatus w{SessionState::Done, "213000_M42_20s_x2_n20", 20, 20, 20, 20, nullptr,
                    "OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20/stack.jpg", "", 0};
    w.dir = "OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20";
    ASSERT_TRUE(sessionStatusJson(w, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("id":"213000_M42_20s_x2_n20","dir":"OAFE/NIGHTS/2026-12-05/RAWS/213000_M42_20s_x2_n20","exp":20)"), nullptr) << out;
    ASSERT_TRUE(sessionStatusJson({SessionState::Idle, "", 0, 0, 0, 0, nullptr, "", "", 0}, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"idle","mode":"custom","id":"","dir":"","exp":0,"count":0,"done":0,"stacked":0,"stack":"","fits":"","sat":0.00,"over":false})");
    // More than kSessionOverPct of the frame at 250 ADU or more: overexposed.
    ASSERT_TRUE(sessionStatusJson({SessionState::Saving, "y", 30, 10, 2, 0, nullptr, "", "", 3.25f}, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("sat":3.25,"over":true})"), nullptr);
    ASSERT_TRUE(sessionStatusJson({SessionState::Saving, "y", 30, 10, 2, 0, nullptr, "", "", 1.0f}, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("over":false)"), nullptr);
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
    // A binned run's star image: 2x2 cells of the 1280-wide frame (one Bayer cell, 4x4 sensor pixels).
    uint16_t cells[4];
    stackBinRow(rows.data(), 8, 8, cells, 2);
    EXPECT_EQ(cells[0], 4);
    EXPECT_EQ(cells[1], 4);
    EXPECT_EQ(cells[2], 40);
    EXPECT_EQ(cells[3], 40);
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

TEST(StackTest, FindsStarsOnlyInTheWindow)
{
    // A binned run's star image: the sensor's border (here x < 40, y < 10) is left out of the search and the background,
    // with the usual 3-pixel margin inside the window; positions stay in whole-image pixels.
    const std::vector<Star> stars{{30.3f, 40.6f, 800}, {100.0f, 20.0f, 2000}, {70.5f, 90.2f, 400}, {80.0f, 11.0f, 900}};
    const auto img = field(160, 120, stars);
    Star out[10];
    const int n = stackFindStars(img.data(), 160, 120, out, 10, 40, 10, 160, 120);
    ASSERT_EQ(n, 2);
    EXPECT_NEAR(out[0].x, 100.0f, 0.1f);
    EXPECT_NEAR(out[0].y, 20.0f, 0.1f);
    EXPECT_NEAR(out[1].x, 70.5f, 0.15f);
    EXPECT_NEAR(out[1].y, 90.2f, 0.15f);
    EXPECT_EQ(stackFindStars(img.data(), 160, 120, out, 10), 4);  // the whole image: all of them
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
    // Binned frames: a star-image pixel is 2 frame pixels, the shift stays even (keeps the Bayer phase).
    EXPECT_EQ(stackEvenShift(3.6f, 2), 8);
    EXPECT_EQ(stackEvenShift(3.4f, 2), 6);
    EXPECT_EQ(stackEvenShift(-2.4f, 2), -4);
    EXPECT_EQ(stackEvenShift(dy, 2) % 2, 0);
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
    int bx = 0, by = 0;
    ASSERT_TRUE(stackAlign(ra, na, rb, nb, 160, 120, bx, by, 2));  // binned frame pixels
    EXPECT_EQ(std::abs(bx - 7), 1);  // 3.5 star-image px = 7 frame px: an even shift next to it
    EXPECT_EQ(by % 2, 0);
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

TEST(StackTest, AduRoundTrip16)
{
    const uint8_t be[6] = {0x80, 0x00, 0x81, 0x00, 0x7F, 0x00};
    uint8_t adu[3];
    stackAduFrom16(be, 3, adu);
    EXPECT_EQ(adu[0], 0);
    EXPECT_EQ(adu[1], 1);
    EXPECT_EQ(adu[2], 255);
}

TEST(StackTest, PreviewIsGrbgSuperpixel)
{
    // 4x4 block, GRBG: R=40 at even row / odd column, B=10 at odd row / even column, G=20 elsewhere.
    float m[16];
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            m[y * 4 + x] = (y % 2 == 1 && x % 2 == 0) ? 10.0f : (y % 2 == 0 && x % 2 == 1) ? 40.0f : 20.0f;
    uint16_t rgb[3];
    stackPreviewRow(m, 4, 4, rgb);
    EXPECT_EQ(rgb[0], 40 * 256);
    EXPECT_EQ(rgb[1], 20 * 256);
    EXPECT_EQ(rgb[2], 10 * 256);
    // 2x2 cells (a binned run): one Bayer cell each, two per row of 4.
    m[0] = 30;  // the first cell's top G
    uint16_t two[6];
    stackPreviewRow(m, 4, 4, two, 2);
    EXPECT_EQ(two[0], 40 * 256);
    EXPECT_EQ(two[1], 25 * 256);
    EXPECT_EQ(two[2], 10 * 256);
    EXPECT_EQ(two[4], 20 * 256);
}

TEST(StackTest, StretchIsMonotonicAndPutsMedianLow)
{
    std::vector<uint16_t> rgb(3 * 1000);
    std::vector<uint32_t> hist(4096, 0);
    for (int i = 0; i < 1000; ++i)
    {
        rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = static_cast<uint16_t>(1000 + i * (i < 990 ? 2 : 50));
        ++hist[rgb[3 * i] >> 4];
    }
    const Stretch s = stackStretchHist(hist.data(), 1000);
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

TEST(SessionTest, FitsCardCountsBinnedFrames)
{
    // hw/Session's card room for a binned run: a 1280x948 16-bit FITS frame (one header block + the data padded to a
    // block) is about 2.4 MB, a quarter of the full-resolution one; the stack's 32-bit FITS plus its colour JPEG.
    constexpr uint64_t kMB   = 1024ull * 1024ull;
    constexpr uint64_t frame = 2880 + (1280ull * 948 * 2 + 2879) / 2880 * 2880;
    constexpr uint64_t stack = 2880 + (1280ull * 948 * 4 + 2879) / 2880 * 2880 + 1280ull * 948 * 3;
    EXPECT_EQ(frame, 2430720u);
    const uint64_t needMB = (20 * frame + stack + kMB - 1) / kMB + kSessionMarginMB;
    EXPECT_TRUE(sessionFitsCard(20, frame, stack, static_cast<uint32_t>(needMB)));
    EXPECT_FALSE(sessionFitsCard(20, frame, stack, static_cast<uint32_t>(needMB - 1)));
    EXPECT_TRUE(sessionFitsCard(999, frame, stack, 4096));  // 999 binned frames fit a 4 GB card
}

TEST(SessionTest, DarkBodies)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"exp":20,"count":10,"gain":4,"dark":true})", s, stack), SessionPost::Start);
    EXPECT_TRUE(s.dark);
    EXPECT_STREQ(s.target, "DARK");  // no target: DARK (FITS OBJECT); a dark run's folder never names one
    EXPECT_EQ(id(s), "DARK_20s_x4_n10_S0001");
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
    // /OAFE/DARKS/<exp>s_x<gain>_<mode>_<temp>.fits, shared by every night.
    char n[48];
    ASSERT_TRUE(darkName(sessionTiming(5).exposure, 1, kTempKeyNone, n, sizeof(n)));
    EXPECT_STREQ(n, "5s_x1_b2ispB_notemp.fits");
    ASSERT_TRUE(darkName(sessionTiming(20).exposure, 4, kTempKeyNone, n, sizeof(n)));
    EXPECT_STREQ(n, "20s_x4_b2ispB_notemp.fits");
    ASSERT_TRUE(darkName(sessionTiming(26).exposure, 8, kTempKeyNone, n, sizeof(n)));
    EXPECT_STREQ(n, "26s_x8_b2ispB_notemp.fits");
    ASSERT_TRUE(darkName(sessionTiming(0.5).exposure, 2, kTempKeyNone, n, sizeof(n)));
    EXPECT_STREQ(n, "0.5s_x2_b2ispB_notemp.fits");
    EXPECT_FALSE(darkName(5, 0, kTempKeyNone, n, sizeof(n)));
    EXPECT_FALSE(darkName(5, 1, kTempKeyNone, n, 8));
    EXPECT_STREQ(kModeKey, "b2ispB");
    EXPECT_STREQ(kTempKeyNone, "notemp");
    ASSERT_TRUE(darkName(sessionTiming(10).exposure, 4, "t-5", n, sizeof(n)));
    EXPECT_STREQ(n, "10s_x4_b2ispB_t-5.fits");
}

namespace
{
const char *gHave[8];  // the master names the card "has"
int gProbes;           // how many names pickMaster asked for
bool haveName(void *, const char *name)
{
    ++gProbes;
    for (const char *h : gHave)
        if (h && std::strcmp(h, name) == 0)
            return true;
    return false;
}
MasterPick pick(const char *want, std::initializer_list<const char *> have)
{
    int i = 0;
    gProbes = 0;
    for (auto &h : gHave)
        h = nullptr;
    for (const char *h : have)
        gHave[i++] = h;
    return pickMaster(sessionTiming(10).exposure, 4, want, haveName, nullptr);
}
}  // namespace

TEST(SessionTest, PickMasterTakesOwnStepThenNearestThenNoTemp)
{
    MasterPick m = pick("t5", {"10s_x4_b2ispB_t5.fits", "10s_x4_b2ispB_t10.fits", "10s_x4_b2ispB_notemp.fits"});
    EXPECT_TRUE(m.found);
    EXPECT_STREQ(m.key, "t5");
    EXPECT_EQ(m.gapC, 0);
    m = pick("t5", {"10s_x4_b2ispB_t10.fits"});
    EXPECT_STREQ(m.key, "t10");
    EXPECT_EQ(m.gapC, 5);
    m = pick("t5", {"10s_x4_b2ispB_t0.fits", "10s_x4_b2ispB_t10.fits"});  // tie: the colder
    EXPECT_STREQ(m.key, "t0");
    EXPECT_EQ(m.gapC, 5);
    m = pick("t5", {"10s_x4_b2ispB_t-5.fits"});
    EXPECT_STREQ(m.key, "t-5");
    EXPECT_EQ(m.gapC, 10);
    m = pick("t5", {"10s_x4_b2ispB_t20.fits", "10s_x4_b2ispB_notemp.fits"});  // 15 C away: too far
    EXPECT_TRUE(m.found);
    EXPECT_STREQ(m.key, kTempKeyNone);
    EXPECT_EQ(m.gapC, 0);
    m = pick("t5", {"10s_x4_b2ispB_t20.fits"});
    EXPECT_FALSE(m.found);
    EXPECT_LE(gProbes, 6);  // 5 steps + notemp
    m = pick("t5", {"10s_x4_b2ispB_t15.fits"});  // +10 only
    EXPECT_STREQ(m.key, "t15");
    EXPECT_EQ(m.gapC, 10);
    m = pick("notemp", {"10s_x4_b2ispB_t0.fits"});
    EXPECT_FALSE(m.found);
    m = pick("notemp", {"10s_x4_b2ispB_t0.fits", "10s_x4_b2ispB_notemp.fits"});
    EXPECT_TRUE(m.found);
    EXPECT_STREQ(m.key, kTempKeyNone);
    m = pick("t-5", {"10s_x4_b2ispB_t-15.fits"});  // -5 -> -15 is 10 C
    EXPECT_STREQ(m.key, "t-15");
    EXPECT_EQ(m.gapC, 10);
    EXPECT_FALSE(pickMaster(sessionTiming(10).exposure, 0, "t5", haveName, nullptr).found);  // no such gain: no name, no probe
}

TEST(SessionTest, LogHeadIsKeyValue)
{
    SessionStart s{20, 20, 2, "M42", "20261205T213000Z", false};
    SessionLog l{&s, 20.000146, "2026-12-05T21:30:00Z", "05:35:17", "-05*23:28",
                 "optics: Finder, eyepiece 25 mm, pixels 1.4 um: focal length 400.0 mm\n", "0.21.0"};
    char out[512];
    ASSERT_TRUE(sessionLogHead(l, out, sizeof(out)));
    EXPECT_STREQ(out, "mode=custom\ntype=light\ntarget=M42\nexposure=20\nexposure_set=20.000146\ngain=2\ncount=20\n"
                      "start_utc=2026-12-05T21:30:00Z\nnight_noon_utc=2026-12-05T12:00:00Z\nmount_ra=05:35:17\n"
                      "mount_dec=-05*23:28\noptics=Finder, eyepiece 25 mm, pixels 1.4 um: focal length 400.0 mm\n"
                      "link=0.21.0\n");
    s.dither = true;  // only when on
    ASSERT_TRUE(sessionLogHead(l, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, "count=20\ndither=on\nstart_utc="), nullptr) << out;
    s.dither = false;
    // A site known: the night's local solar noon (135 E: 06:30 local on the 6th is the night of the 5th, whose noon was
    // 03:00 UTC); the site lines only as the location setting lets them out (m04: Off writes none).
    s.site = {135, true, 35.5, true};
    SessionLog j{&s, 20.000146, "2026-12-05T21:30:00Z", nullptr, nullptr, nullptr, nullptr};
    ASSERT_TRUE(sessionLogHead(j, out, sizeof(out)));
    // Off: no night noon either (12:00 UTC minus the longitude would give the longitude away).
    EXPECT_STREQ(out, "mode=custom\ntype=light\ntarget=M42\nexposure=20\nexposure_set=20.000146\ngain=2\ncount=20\n"
                      "start_utc=2026-12-05T21:30:00Z\n");
    const bridge::OpticsSite latOnly = bridge::opticsSite(bridge::kLocLat, true, 35.5, true, 135);
    j.site                           = &latOnly;
    ASSERT_TRUE(sessionLogHead(j, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, "site_lat=35.5000\n"), nullptr) << out;
    EXPECT_EQ(std::strstr(out, "site_lon="), nullptr) << out;
    EXPECT_EQ(std::strstr(out, "night_noon_utc="), nullptr) << out;  // latitude only: none
    // Fuzzy: the noon from the whole-degree longitude (135.7 E -> 135 E: 03:00 UTC, not 02:57:12).
    s.site                         = {135.7, true, 35.5, true};
    const bridge::OpticsSite fuzzy = bridge::opticsSite(bridge::kLocFuzzy, true, 35.5, true, 135.7);
    j.site                         = &fuzzy;
    ASSERT_TRUE(sessionLogHead(j, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, "night_noon_utc=2026-12-05T03:00:00Z\nsite_lat=35.0000\nsite_lon=135.0000\n"), nullptr)
        << out;
    s.site = {135, true, 35.5, true};
    // m04 t05: the page's offset gives the local start, the common name, the camera position, the Drive version.
    const bridge::OpticsSite exact = bridge::opticsSite(bridge::kLocExact, true, 35.5, true, 135);
    j.site                         = &exact;
    j.camera                       = "finder";
    j.drive                        = "0.22.0";
    s.tzMin                        = 540;
    std::snprintf(s.name, sizeof(s.name), "Orion Nebula");
    ASSERT_TRUE(sessionLogHead(j, out, sizeof(out)));
    EXPECT_STREQ(out, "mode=custom\ntype=light\ntarget=M42\nexposure=20\nexposure_set=20.000146\ngain=2\ncount=20\n"
                      "start_utc=2026-12-05T21:30:00Z\nnight_noon_utc=2026-12-05T03:00:00Z\n"
                      "start_local=2026-12-06T06:30:00+09:00\ntarget_name=Orion Nebula\nsite_lat=35.5000\n"
                      "site_lon=135.0000\ncamera=finder\ndrive=0.22.0\n");
    s.tzMin   = bridge::kSessionTzNone;
    s.name[0] = '\0';
    s.nightUtc = nights::utcOfCompact("20261204T230000Z");  // a dark batch's first pair, the night before
    ASSERT_TRUE(sessionLogHead(j, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, "night_noon_utc=2026-12-04T03:00:00Z\n"), nullptr) << out;
    // Only what is known: no clock (no night noon, no site either), no mount reply, a dark run.
    SessionStart d{0.5, 3, 1, "DARK", "", true};
    d.site = {135, true};
    SessionLog m{&d, 0.5, nullptr, nullptr, nullptr, nullptr, "0.21.0"};
    ASSERT_TRUE(sessionLogHead(m, out, sizeof(out)));
    EXPECT_STREQ(out, "mode=custom\ntype=dark\ntarget=DARK\nexposure=0.5\nexposure_set=0.500000\ngain=1\ncount=3\n"
                      "link=0.21.0\n");
    EXPECT_FALSE(sessionLogHead(l, out, 40));
    // The stop's own reason: "cancel" (the page), "nudge" (the guide's halt).
    EXPECT_STREQ(sessionEndReason(nullptr, nullptr), "done");
    EXPECT_STREQ(sessionEndReason(nullptr, "cancel"), "cancel");
    EXPECT_STREQ(sessionEndReason(nullptr, "nudge"), "nudge");
    EXPECT_STREQ(sessionEndReason("card", "cancel"), "card");
    EXPECT_STREQ(sessionEndReason("frame", nullptr), "frame");
}

// A re-stack must not write over (or remove) a run's part that is its stack's only copy after a failed swap.
TEST(SessionTest, StackPartWaitsOnlyWhenItsFileIsGone)
{
    EXPECT_TRUE(stackPartWaits(5000, 0, -1));       // the part, no file: the only copy
    EXPECT_FALSE(stackPartWaits(5000, 0, 4000));    // the file is there: the part is a cut one
    EXPECT_FALSE(stackPartWaits(-1, ENOENT, -1));   // no part: a first stack
    EXPECT_FALSE(stackPartWaits(-1, ENOENT, 4000));
    EXPECT_TRUE(stackPartWaits(-1, EIO, -1));       // a card error: it may be there
}

TEST(SessionTest, DarkMatchesOnlyItsSettings)
{
    static char hdr[kFitsBlock];
    int vts           = 0;
    const char *mode  = kModeKey;
    const char *temp  = kTempKeyNone;
    auto make = [&](int bitpix, int w, double exp, int gain, const char *type) {
        FitsHeader h{bitpix, w, 1920, exp, gain, nullptr, "DARK", "BGGR", type, bitpix < 0 ? 10 : 0, nullptr, "t",
                     nullptr, nullptr, vts, mode, temp};
        return fitsHeader(h, hdr, sizeof(hdr));
    };
    const double e = sessionTiming(20).exposure;
    // A 20 s master with no OAFEVTS was cut by the old VTS limit: it is no dark for a true 20 s light.
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_FALSE(darkCurrent(hdr, sizeof(hdr)));
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));
    vts = 32767;
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_TRUE(darkCurrent(hdr, sizeof(hdr)));
    EXPECT_TRUE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));
    vts = 0;
    const double e5 = sessionTiming(5).exposure;  // under 9.3 s the old masters are fine
    ASSERT_GT(make(-32, 2556, e5, 4, "DARK"), 0u);
    EXPECT_TRUE(darkCurrent(hdr, sizeof(hdr)));
    EXPECT_TRUE(darkMatches(hdr, sizeof(hdr), e5, 4, 2556, 1920, kTempKeyNone));
    // The boundary: exactly kExpCutBeforeFix is still true, just above it is not (without OAFEVTS).
    vts = 0;
    ASSERT_GT(make(-32, 2556, kExpCutBeforeFix, 4, "DARK"), 0u);
    EXPECT_TRUE(darkCurrent(hdr, sizeof(hdr)));
    ASSERT_GT(make(-32, 2556, kExpCutBeforeFix + 0.001, 4, "DARK"), 0u);
    EXPECT_FALSE(darkCurrent(hdr, sizeof(hdr)));
    vts = 32767;
    ASSERT_GT(make(-32, 2556, kExpCutBeforeFix + 0.001, 4, "DARK"), 0u);
    EXPECT_TRUE(darkCurrent(hdr, sizeof(hdr)));
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_TRUE(darkMatches(hdr, sizeof(hdr), e * 1.004, 4, 2556, 1920, kTempKeyNone));
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e * 1.01, 4, 2556, 1920, kTempKeyNone));  // other exposure
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 1, 2556, 1920, kTempKeyNone));         // other gain
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2560, 1920, kTempKeyNone));         // other size
    ASSERT_GT(make(-32, 2556, e, 4, "LIGHT"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));  // a light stack is no dark
    ASSERT_GT(make(16, 2556, e, 4, "DARK"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));  // a single dark frame, not the master
    // The register-set key and the temperature key are matched exactly; a master without them (an old one) never is.
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_TRUE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));
    mode = nullptr;
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));  // no OAFEMODE
    mode = "b2ispA";
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));
    mode = kModeKey;
    temp = "t5";
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));
    EXPECT_TRUE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, "t5"));  // a keyed master matches its own key only
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, "t10"));
    temp = nullptr;
    ASSERT_GT(make(-32, 2556, e, 4, "DARK"), 0u);
    EXPECT_FALSE(darkMatches(hdr, sizeof(hdr), e, 4, 2556, 1920, kTempKeyNone));  // no OAFETEMP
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
    // GRBG mosaic of one colour: B 1000, G 2000, R 3000 everywhere -> every output pixel (3000, 2000, 1000).
    const int w = 8, h = 4;
    std::vector<float> m(w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            m[y * w + x] = (y % 2 == 0) ? (x % 2 == 0 ? 2000 : 3000) : (x % 2 == 0 ? 1000 : 2000);
    std::vector<float> rgb(3 * w);
    for (int y = 0; y < h; ++y)
    {
        const float *up   = &m[(y > 0 ? y - 1 : y + 1) * w];
        const float *down = &m[(y < h - 1 ? y + 1 : y - 1) * w];
        stackDebayerRowF(up, &m[y * w], down, w, y, rgb.data());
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
    // GRBG. Row 1 (B G B G ...): B at even x = 100 * x + 100, G = 7; rows 0 and 2 (G R ...): R at odd x = 50, -20 at
    // x = 5 (a mean after a dark may be negative: kept, not clamped).
    const int w = 6;
    float r0[w], r1[w];
    for (int x = 0; x < w; ++x)
    {
        r1[x] = x % 2 == 0 ? static_cast<float>(100 * x + 100) : 7;
        r0[x] = x % 2 == 0 ? 7 : x == 5 ? -20 : 50;
    }
    float rgb[3 * w];
    stackDebayerRowF(r0, r1, r0, w, 1, rgb);
    EXPECT_EQ(rgb[3 * 1 + 2], (100 + 300) / 2);  // B at the green x = 1: mean of its left and right blues
    EXPECT_EQ(rgb[3 * 1], 50);                   // R there: mean of the reds above and below
    EXPECT_EQ(rgb[3 * 2 + 1], 7);                // G at the blue x = 2: its four greens
    EXPECT_EQ(rgb[3 * 2], 50);                   // R there: the diagonals
    EXPECT_EQ(rgb[3 * 5 + 2], 500);              // right edge mirrors: the blue at x = 4 on both sides
    EXPECT_EQ(rgb[3 * 5], -20);                  // a negative red stays
    EXPECT_EQ(rgb[3 * 4], (50 - 20) / 2.0f);     // diagonals of x = 4: x = 3 and 5 above and below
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

// 4:2:0 (the stack JPEG): Y 2x2 in SOF, sixteen rows a call but the last, a marker-free stream to EOI.
TEST(JpegTest, Chroma420StructureAndBands)
{
    const int w = 37, h = 21;  // not multiples of 16: padded MCUs
    std::vector<uint8_t> img(3 * w * h);
    for (int i = 0; i < w * h; ++i)
        img[3 * i] = static_cast<uint8_t>(i % 251), img[3 * i + 1] = static_cast<uint8_t>(i * 7 % 256), img[3 * i + 2] = 90;
    std::vector<uint8_t> out;
    uint8_t buf[100];
    JpegWriter j;
    ASSERT_TRUE(j.begin(w, h, 90, buf, sizeof(buf), toVector, &out, true));
    EXPECT_FALSE(JpegWriter(j).addRows(img.data(), 3 * w, 8));  // 8 rows that are not the last: refused
    ASSERT_TRUE(j.addRows(img.data(), 3 * w, 16));
    ASSERT_TRUE(j.addRows(img.data() + 3 * w * 16, 3 * w, 5));
    ASSERT_TRUE(j.end());
    size_t sof = 0, sos = 0;
    for (size_t i = 0; i + 1 < out.size(); ++i)
    {
        if (!sof && out[i] == 0xFF && out[i + 1] == 0xC0)
            sof = i;
        if (!sos && out[i] == 0xFF && out[i + 1] == 0xDA)
            sos = i;
    }
    ASSERT_GT(sof, 0u);
    ASSERT_GT(sos, sof);
    EXPECT_EQ(out[sof + 11], 0x22);  // Y 2x2
    EXPECT_EQ(out[sof + 14], 0x11);  // Cb 1x1
    EXPECT_EQ(out[sof + 17], 0x11);  // Cr 1x1
    for (size_t i = sos + 14; i + 2 < out.size(); ++i)
    {
        if (out[i] == 0xFF)
        {
            EXPECT_EQ(out[i + 1], 0x00) << i;
        }
    }
    EXPECT_EQ(out[out.size() - 1], 0xD9);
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
    // Applied above the blacks (StackLook: medians off, then the gains): a star comes out grey (R ~ G ~ B).
    const float raw[3] = {(68 + 3.0f) * 256, (69 + 6.0f) * 256, (64 + 12.0f) * 256};
    float px[3];
    for (int c = 0; c < 3; ++c)
        px[c] = (raw[c] - wb.black[c]) * wb.gain[c];
    EXPECT_NEAR(px[0], px[1], 0.3 * 256);
    EXPECT_NEAR(px[2], px[1], 0.3 * 256);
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
    EXPECT_FLOAT_EQ(wb.gain[2], 1.0f);  // no change
    std::vector<uint16_t> clipped(3 * kN, 255 * 256);  // all clipped
    EXPECT_FALSE(stackWhiteBalance(clipped.data(), kN, 250 * 256).fromStack);
    wb = stackWhiteBalance(flat.data(), kN, 250 * 256, 1.5f, 9.0f);  // manual, B clamped
    EXPECT_FALSE(wb.fromStack);
    EXPECT_FLOAT_EQ(wb.gain[0], 1.5f);
    EXPECT_FLOAT_EQ(wb.gain[2], kWbGainMax);
    EXPECT_NEAR(wb.black[1] / 256, 67, 0.1);
}

TEST(SessionTest, PhoneTimeBefore2020IsInvalid)
{
    SessionStart s{};
    bool stack = false;
    EXPECT_EQ(post(R"({"exp":1,"count":1,"time":"20191231T235959Z"})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(post(R"({"exp":1,"count":1,"time":"20200101T000000Z"})", s, stack), SessionPost::Start);
}

// ---- Session modes (round v0.21: Frame preset, Auto with a locked exposure, custom) ----

TEST(SessionModeTest, PresetAutoAndCustomBodies)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"preset":true,"exp":20,"gain":2,"count":10,"target":"M42","time":"20261205T213000Z"})", s, stack),
              SessionPost::Start);
    EXPECT_EQ(s.mode, SessionMode::Preset);
    EXPECT_DOUBLE_EQ(s.exp, 20);
    EXPECT_EQ(s.gain, 2);
    EXPECT_EQ(s.count, 10);
    EXPECT_STREQ(s.target, "M42");
    // Not in the Frame presets list: still a preset (the list only decides the dark box, decision 0002).
    ASSERT_EQ(post(R"({"preset":true,"exp":12.5,"gain":3,"count":20})", s, stack), SessionPost::Start);
    EXPECT_EQ(s.mode, SessionMode::Preset);
    EXPECT_DOUBLE_EQ(s.exp, 12.5);
    ASSERT_EQ(post(R"({"auto":true,"gain":4,"count":20,"target":"M31","time":"20261205T213000Z"})", s, stack),
              SessionPost::Start);
    EXPECT_EQ(s.mode, SessionMode::Auto);
    EXPECT_EQ(s.exp, 0);  // chosen by the probe, then locked
    EXPECT_EQ(s.gain, 4);
    EXPECT_EQ(s.count, 20);
    EXPECT_STREQ(s.target, "M31");
    // Today's page sends the typed request: custom.
    ASSERT_EQ(post(R"({"exp":0.5,"count":999,"gain":8})", s, stack), SessionPost::Start);
    EXPECT_EQ(post(R"({"exp":0.5,"count":999,"gain":16})", s, stack), SessionPost::BadRequest);  // an old page's x16: refused
    EXPECT_EQ(post(R"({"exp":0.5,"count":999,"gain":9})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(s.mode, SessionMode::Custom);
    EXPECT_STREQ(sessionModeName(SessionMode::Custom), "custom");
    EXPECT_STREQ(sessionModeName(SessionMode::Preset), "preset");
    EXPECT_STREQ(sessionModeName(SessionMode::Auto), "auto");
    SessionStart zero{};
    EXPECT_EQ(zero.mode, SessionMode::Custom);  // darkStart, the guide loop, every SessionStart{}
}

// A single shot is a session of one frame in any mode: the same body with count 1, the name "..._n1_<ts>", the dark
// advice of a whole run.
TEST(SessionModeTest, SingleShotIsAOneFrameSession)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"preset":true,"exp":20,"gain":2,"count":1,"target":"M42","time":"20261205T213000Z"})", s, stack),
              SessionPost::Start);
    EXPECT_EQ(s.mode, SessionMode::Preset);
    EXPECT_EQ(s.count, 1);
    EXPECT_EQ(id(s), "M42_20s_x2_n1_20261205213000");
    char dir[96];
    ASSERT_TRUE(sessionDir(s, 0, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n1_20261205213000");
    ASSERT_EQ(post(R"({"auto":true,"gain":1,"count":1,"time":"20261205T213000Z"})", s, stack), SessionPost::Start);
    EXPECT_EQ(s.count, 1);
    EXPECT_EQ(id(s), "<fail>");  // no name before the Auto lock
    ASSERT_TRUE(sessionAutoLock(s, kAutoProbeExp, kAutoTargetAdu));
    EXPECT_EQ(id(s), "NT_auto5s_x1_n1_20261205213000");
    ASSERT_EQ(post(R"({"exp":0.5,"count":1,"gain":4})", s, stack), SessionPost::Start);
    EXPECT_EQ(id(s, 7), "NT_0.5s_x4_n1_S0007");  // no clock: the S number, as any session
    // Done with its one frame stacked: the dark advice as for any whole run; a stop before the frame: none.
    EXPECT_TRUE(sessionDarkAdvice(SessionMode::Auto, false, false, SessionState::Done, 1, 1, 1, false));
    EXPECT_FALSE(sessionDarkAdvice(SessionMode::Auto, false, false, SessionState::Failed, 1, 0, 0, false));
    for (const char *b : {R"({"preset":true,"exp":20,"gain":2,"count":2})", R"({"auto":true,"gain":1,"count":0})"})
        EXPECT_EQ(post(b, s, stack), SessionPost::BadRequest) << b;
}

TEST(SessionModeTest, RefusesMalformedAndMixedModes)
{
    SessionStart s{};
    bool stack = false;
    for (const char *b : {
             R"({"auto":true,"exp":5,"gain":1,"count":10})",               // Auto never takes an exposure
             R"({"auto":true,"preset":true,"gain":1,"count":10})",          // two modes
             R"({"preset":true,"auto":true,"exp":20,"gain":1,"count":10})", // two modes
             R"({"auto":true,"gain":3,"count":10})",                        // Auto gain x1, x2 or x4
             R"({"auto":true,"gain":0,"count":10})",
             R"({"auto":true,"gain":8,"count":10})",
             R"({"auto":true,"gain":1,"count":15})",                        // shots 1, 10 or 20
             R"({"auto":true,"count":10})",                                 // the gain is the user's pick
             R"({"auto":true,"gain":1})",
             R"({"auto":false,"gain":1,"count":10})",                       // a flag is true or absent
             R"({"auto":"yes","gain":1,"count":10})",
             R"({"auto":true,"gain":1,"count":10,"dark":true})",            // darks are custom requests
             R"({"auto":true,"gain":1,"count":10,"dark":false})",
             R"({"auto":true,"gain":1,"count":10,"stack":false})",
             R"({"preset":false,"exp":20,"gain":1,"count":10})",
             R"({"preset":true,"gain":1,"count":10})",                      // a preset names exp and gain
             R"({"preset":true,"exp":20,"count":10})",
             R"({"preset":true,"exp":20,"gain":1,"count":12})",
             R"({"preset":true,"exp":20,"gain":1})",
             R"({"preset":true,"exp":27,"gain":1,"count":10})",
             R"({"preset":true,"exp":20,"gain":9,"count":10})",
             R"({"preset":true,"exp":20,"gain":1,"count":10,"dark":true})",
             R"({"stop":true,"auto":true})", R"({"stop":true,"preset":true})"})
        EXPECT_EQ(post(b, s, stack), SessionPost::BadRequest) << b;
}

TEST(SessionModeTest, AutoExposureScalesToTheTargetAboveBlack)
{
    // Linear in the signal above the raw black (kAutoBlackAdu), to kAutoTargetAdu, then down to the ladder.
    EXPECT_DOUBLE_EQ(sessionAutoExposure(5, kAutoTargetAdu), 5);  // the probe already sits at the target
    EXPECT_DOUBLE_EQ(sessionAutoExposure(10, kAutoTargetAdu), 10);  // an exact rung stays
    EXPECT_DOUBLE_EQ(sessionAutoExposure(5, 120), 5);     // 9.7 s -> 5
    EXPECT_DOUBLE_EQ(sessionAutoExposure(5, 100), 10);    // 15.6 s -> 10
    EXPECT_DOUBLE_EQ(sessionAutoExposure(5, 80), 20);     // 39.6 s -> 20, the top rung
    EXPECT_DOUBLE_EQ(sessionAutoExposure(5, 77), 20);     // 51.5 s -> 20
    EXPECT_DOUBLE_EQ(sessionAutoExposure(5, 200), 2);     // 3.9 s -> 2 (down, never up)
    EXPECT_DOUBLE_EQ(sessionAutoExposure(5, 249), 2);     // 2.8 s -> 2
    EXPECT_DOUBLE_EQ(sessionAutoExposure(0.5, 200), 1);   // under the shortest rung: the shortest
    // Every answer is a rung.
    for (int m = 0; m <= 255; ++m)
    {
        const double e = sessionAutoExposure(kAutoProbeExp, m);
        bool rung      = false;
        for (double r : kAutoLadder)
            rung = rung || e == r;
        EXPECT_TRUE(rung) << m << " -> " << e;
    }
}

TEST(SessionModeTest, AutoExposureSaturatedAndBlackProbes)
{
    EXPECT_DOUBLE_EQ(sessionAutoExposure(kAutoProbeExp, kAutoSatAdu), 1);  // saturated: the shortest rung
    EXPECT_DOUBLE_EQ(sessionAutoExposure(kAutoProbeExp, 255), 1);
    EXPECT_DOUBLE_EQ(sessionAutoExposure(kAutoProbeExp, kAutoBlackAdu), 20);  // nothing above black: the longest
    EXPECT_DOUBLE_EQ(sessionAutoExposure(kAutoProbeExp, 40), 20);
    EXPECT_DOUBLE_EQ(sessionAutoExposure(kAutoProbeExp, 0), 20);
    EXPECT_DOUBLE_EQ(sessionAutoExposure(kAutoProbeExp, kAutoBlackAdu + 1), 20);
}

TEST(SessionModeTest, AutoLockIsOnceAndNamesTheRunOnlyThen)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"auto":true,"gain":4,"count":20,"target":"M42","time":"20261205T213000Z"})", s, stack),
              SessionPost::Start);
    // No folder, no frame name before the lock: nothing can reach the card with the probe's exposure.
    char dir[nights::kRunDirMax];
    EXPECT_EQ(id(s, 0), "<fail>");
    EXPECT_FALSE(sessionDir(s, 0, dir, sizeof(dir)));
    ASSERT_TRUE(sessionAutoLock(s, kAutoProbeExp, 80));
    EXPECT_DOUBLE_EQ(s.exp, 20);
    EXPECT_EQ(id(s, 0), "M42_auto20s_x4_n20_20261205213000");  // Auto says so
    // Locked for the whole run: a later probe (a brighter sky) changes nothing.
    EXPECT_FALSE(sessionAutoLock(s, kAutoProbeExp, 200));
    EXPECT_DOUBLE_EQ(s.exp, 20);
    EXPECT_FALSE(sessionAutoLock(s, kAutoProbeExp, kAutoSatAdu));
    EXPECT_DOUBLE_EQ(s.exp, 20);
    // Preset and custom runs are never metered.
    ASSERT_EQ(post(R"({"exp":2,"count":3})", s, stack), SessionPost::Start);
    EXPECT_FALSE(sessionAutoLock(s, kAutoProbeExp, 80));
    EXPECT_DOUBLE_EQ(s.exp, 2);
    ASSERT_EQ(post(R"({"preset":true,"exp":20,"gain":1,"count":10})", s, stack), SessionPost::Start);
    EXPECT_FALSE(sessionAutoLock(s, kAutoProbeExp, 80));
    EXPECT_DOUBLE_EQ(s.exp, 20);
}

TEST(SessionModeTest, LogHeadCarriesTheModeAndTheProbe)
{
    SessionStart a{30, 20, 4, "M42", "20261205T213000Z", false};
    a.mode = SessionMode::Auto;
    SessionLog l{&a, 30.000102, nullptr, nullptr, nullptr, nullptr, "0.21.0"};
    l.probeExp    = 5;
    l.probeMedian = 80;
    char out[512];
    ASSERT_TRUE(sessionLogHead(l, out, sizeof(out)));
    EXPECT_STREQ(out, "mode=auto\ntype=light\ntarget=M42\nexposure=30\nexposure_set=30.000102\nprobe_exposure=5\n"
                      "probe_median=80\nexposure_locked=30\ngain=4\ncount=20\nnight_noon_utc=2026-12-05T12:00:00Z\n"
                      "link=0.21.0\n");
    SessionStart p{20, 10, 2, "", "", false};
    p.mode = SessionMode::Preset;
    SessionLog m{&p, 20.000146, nullptr, nullptr, nullptr, nullptr, nullptr};
    ASSERT_TRUE(sessionLogHead(m, out, sizeof(out)));
    EXPECT_STREQ(out, "mode=preset\ntype=light\ntarget=\nexposure=20\nexposure_set=20.000146\ngain=2\ncount=10\n");
}

TEST(SessionModeTest, DarkAdviceAfterACompleteAutoOrCustomRun)
{
    using S = SessionState;
    constexpr auto A = SessionMode::Auto, C = SessionMode::Custom, P = SessionMode::Preset;
    EXPECT_TRUE(sessionDarkAdvice(A, false, false, S::Done, 10, 10, 10, false));
    EXPECT_TRUE(sessionDarkAdvice(C, false, false, S::Done, 20, 20, 20, false));
    EXPECT_FALSE(sessionDarkAdvice(A, false, false, S::Done, 10, 10, 10, true));   // the master is there
    EXPECT_FALSE(sessionDarkAdvice(P, true, false, S::Done, 10, 10, 10, false));   // a listed preset: the box before
    EXPECT_TRUE(sessionDarkAdvice(P, false, false, S::Done, 10, 10, 10, false));   // a preset not in the list: as custom
    EXPECT_FALSE(sessionDarkAdvice(C, false, true, S::Done, 10, 10, 10, false));   // a dark run itself
    EXPECT_FALSE(sessionDarkAdvice(A, false, false, S::Done, 10, 7, 7, false));    // Cancel: frames kept, no advice
    EXPECT_FALSE(sessionDarkAdvice(A, false, false, S::Stacking, 10, 10, 4, false));
    EXPECT_FALSE(sessionDarkAdvice(A, false, false, S::Failed, 10, 10, 0, false));
    EXPECT_FALSE(sessionDarkAdvice(C, false, false, S::Done, 0, 0, 12, false));    // a re-stack
}

TEST(SessionModeTest, StatusShowsTheProbeThenTheLockedExposureAndTheAdvice)
{
    char out[768];
    SessionStatus m{SessionState::Metering, "", 0, 20, 0, 0, nullptr, "", "", 0};
    m.mode = SessionMode::Auto;
    ASSERT_TRUE(sessionStatusJson(m, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"({"state":"metering","mode":"auto","id":"","dir":"","exp":0,"count":20,)"), nullptr) << out;
    EXPECT_EQ(std::strstr(out, "darkAdvice"), nullptr);
    SessionStatus d{SessionState::Done, "213000_M42_30s_x4_n20", 30, 20, 20, 20, nullptr, "", "", 0};
    d.mode       = SessionMode::Auto;
    d.darkAdvice = true;
    d.adviceGain = 4;
    ASSERT_TRUE(sessionStatusJson(d, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("exp":30,)"), nullptr) << out;
    EXPECT_NE(std::strstr(out, R"("over":false,"darkAdvice":{"exp":30,"gain":4}})"), nullptr) << out;
    EXPECT_STREQ(sessionStateName(SessionState::Metering), "metering");
}

// GET /api/cam/session's body (hw/Session getSession, char[768]) with every field at its longest, mode and darkAdvice too.
TEST(SessionModeTest, StatusLongestBodyFits)
{
    const std::string id(nights::kLeafMax - 1, 'I');
    const std::string dir(nights::kRunDirMax - 1, 'D');
    const std::string file(nights::kRunDirMax + nights::kLeafMax + 4, 'F');  // the longest "<dir>/<leaf>.fits"
    SessionStatus s{SessionState::Stacking, id.c_str(), 12.345, kSessionCountMax, kSessionCountMax, kSessionCountMax,
                    "stopped", file.c_str(), file.c_str(), 100.0f};
    s.dir        = dir.c_str();
    s.pair       = kDarkPairsMax;
    s.pairs      = kDarkPairsMax;
    s.gain       = kSessionGainMax;
    s.mode       = SessionMode::Preset;
    s.darkAdvice = true;
    s.adviceGain = kSessionGainMax;
    s.adviceKey  = "t-100";  // the widest steps (core/Session pickMaster clamps a key to -100..100)
    s.adviceUsed = "t-90";
    s.adviceGap  = 10;
    char out[768];
    ASSERT_TRUE(sessionStatusJson(s, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("darkAdvice":{"exp":12.345,"gain":8,"temp":"t-100","used":"t-90","gap":10}})"), nullptr)
        << out;
    EXPECT_LT(std::strlen(out), 730u) << std::strlen(out);  // room left for a longer error token
}

TEST(SessionTest, CalibTextPerFrame)
{
    char b[kSessionCalibTextMax];
    ASSERT_TRUE(sessionCalibText(true, 0.98768f, false, 1.234f, 58.31f, b, sizeof(b)));
    EXPECT_STREQ(b, " k=0.9877 sigma=1.23 die=58.3");
    ASSERT_TRUE(sessionCalibText(true, 1.0f, true, 2.5f, -1, b, sizeof(b)));
    EXPECT_STREQ(b, " k=fallback sigma=2.50");  // no die reading: left out
    ASSERT_TRUE(sessionCalibText(false, 0, false, 1.5f, 40, b, sizeof(b)));
    EXPECT_STREQ(b, " sigma=1.50 die=40.0");  // no master: no k
    // The widest values fit kSessionCalibTextMax; a smaller buffer is refused.
    EXPECT_TRUE(sessionCalibText(true, 1, true, 99999.99f, 999.9f, b, sizeof(b)));
    EXPECT_FALSE(sessionCalibText(true, 1, true, 99999.99f, 999.9f, b, 20));
}

TEST(SessionTest, StackHistoryCards)
{
    char b[2 * (kFitsHistoryMax + 1) + 1];
    StackHistory h{false, "20s_x4_b2ispB_notemp.fits", 67.123, 0.912f, 0.98f, 1.054f, 412, StackComb::Clip, 1.234, 123, 45};
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    EXPECT_STREQ(b, "20s_x4_b2ispB_notemp bias 67.1 k 0.91/0.98/1.05 list 412/frame\n"
                    "sigma-clip kappa 3, 1.23 % rejected; repairs hot 123 cold 45");
    h.off = "drift 70 rows";  // a matching master not applied
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    EXPECT_STREQ(b, "20s_x4_b2ispB_notemp not applied: drift 70 rows\n"
                    "sigma-clip kappa 3, 1.23 % rejected; repairs hot 123 cold 45");
    h.off    = nullptr;
    h.master = nullptr;
    h.comb   = StackComb::Small;
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    EXPECT_STREQ(b, "no matching master dark: no bias, dark or list repair\nmean, N <= 4; repairs hot 123 cold 45");
    h.comb = StackComb::NoSigma;
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    EXPECT_NE(std::strstr(b, "\nmean, no temporal sigma; repairs"), nullptr) << b;
    h.dark = true;  // a master: the combiner alone
    h.comb = StackComb::Clip;
    h.rejectedPct = 0.5;
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    EXPECT_STREQ(b, "sigma-clip kappa 3, 0.50 % rejected");
    EXPECT_FALSE(sessionStackHistory(h, b, 10));
}

// m23: a Moon stack's cards: the disc alignment with its counts (a re-stack does not know the skips), then the plain
// mean with no repairs; no master line.
TEST(SessionTest, StackHistoryMoon)
{
    char b[2 * (kFitsHistoryMax + 1) + 1];
    StackHistory h{false, nullptr, 0, 0, 0, 0, 0, StackComb::NoSigma, 0, 0, 0};
    h.moon        = true;
    h.moonFrames  = 47;
    h.moonSkipped = 3;
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    EXPECT_STREQ(b, "moon: disc centroid alignment, 47 frames, 3 skipped\nplain mean; repairs off (moon)");
    h.moonSkipped = -1;  // a re-stack
    h.comb        = StackComb::Small;
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    EXPECT_STREQ(b, "moon: disc centroid alignment, 47 frames\nplain mean; repairs off (moon)");
    h.moonFrames  = 999;
    h.moonSkipped = 999999;
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    const char *nl = std::strchr(b, '\n');
    ASSERT_NE(nl, nullptr);
    EXPECT_LE(static_cast<size_t>(nl - b), kFitsHistoryMax);
    EXPECT_FALSE(sessionStackHistory(h, b, 20));
}

// The widest cards (the longest master name, every count at its most) stay within a FITS HISTORY card each.
TEST(SessionTest, StackHistoryWorstCaseFitsCards)
{
    char b[2 * (kFitsHistoryMax + 1) + 1];
    const StackHistory h{false, "12.345s_x8_b2ispB_notemp.fits", 255.0, 5.0f, 5.0f, 5.0f, 12135, StackComb::Clip,
                         100.0, 1213440, 1213440};
    ASSERT_TRUE(sessionStackHistory(h, b, sizeof(b)));
    const char *nl = std::strchr(b, '\n');
    ASSERT_NE(nl, nullptr);
    EXPECT_LE(static_cast<size_t>(nl - b), kFitsHistoryMax);
    EXPECT_LE(std::strlen(nl + 1), kFitsHistoryMax);
}

// m04 t04: the FITS pointing from the mount's JNow replies, precessed to J2000 at the start time.
TEST(SessionTest, PointingCardsFromTheMount)
{
    char ra[bridge::kSessionPointingMax], dec[bridge::kSessionPointingMax];
    // 2000-01-01T12:00:00Z (J2000.0 itself): no precession.
    ASSERT_TRUE(bridge::sessionPointing("05:35:17#", "-05*23'28#", 946728000, ra, dec));
    EXPECT_STREQ(ra, "05 35 17.0");
    EXPECT_STREQ(dec, "-05 23 28");
    // 2026-12-05: about 26 years of precession, RA moves ~+1.3 min near Orion, Dec a few arcmin.
    ASSERT_TRUE(bridge::sessionPointing("05:36:40", "-05*22'00", 1796515200, ra, dec));
    EXPECT_EQ(std::string(ra).substr(0, 5), "05 35");
    EXPECT_EQ(std::string(dec).substr(0, 4), "-05 ");
    // Near 24 h and the pole: never a 24 or 60 field.
    ASSERT_TRUE(bridge::sessionPointing("23:59:59", "+89*59'59", 946728000, ra, dec));
    EXPECT_STREQ(ra, "23 59 59.0");
    EXPECT_STREQ(dec, "+89 59 59");
    EXPECT_FALSE(bridge::sessionPointing("05:35:17", "-05*23'28", 0, ra, dec));  // no date: no epoch
    EXPECT_FALSE(bridge::sessionPointing("garbage", "-05*23'28", 946728000, ra, dec));
    EXPECT_FALSE(bridge::sessionPointing(nullptr, "-05*23'28", 946728000, ra, dec));
}

// m04 t05: local times with the page's offset, and the end keys (guiding RMS, saturation).
TEST(SessionTest, LocalTimesAndTail)
{
    char out[256];
    const uint32_t utc = nights::utcOfCompact("20261205T213000Z");
    ASSERT_TRUE(bridge::sessionLocalIso(utc, -300, out, sizeof(out)));
    EXPECT_STREQ(out, "2026-12-05T16:30:00-05:00");
    ASSERT_TRUE(bridge::sessionLocalIso(utc, 345, out, sizeof(out)));
    EXPECT_STREQ(out, "2026-12-06T03:15:00+05:45");
    EXPECT_FALSE(bridge::sessionLocalIso(utc, bridge::kSessionTzNone, out, sizeof(out)));
    EXPECT_FALSE(bridge::sessionLocalIso(0, 60, out, sizeof(out)));
    bridge::SessionTail t{utc, 60, 42, 0.81f, 0.65f, 1.04f, 2.5f, 3};
    ASSERT_TRUE(bridge::sessionLogTail(t, out, sizeof(out)));
    EXPECT_STREQ(out, "end_local=2026-12-05T22:30:00+01:00\nguide_rms=0.81/0.65/1.04\nguide_rms_n=42\n"
                      "sat_max_pct=2.50\nsat_frames=3\n");
    t = bridge::SessionTail{0, bridge::kSessionTzNone, 0, 0, 0, 0, 0, 0};
    ASSERT_TRUE(bridge::sessionLogTail(t, out, sizeof(out)));
    EXPECT_STREQ(out, "guide_rms=none\nsat_max_pct=0.00\nsat_frames=0\n");
    EXPECT_FALSE(bridge::sessionLogTail(t, out, 10));
}

// m04 t05: "tz" and "name" for the session text, checked at the door.
TEST(SessionTest, StartBodyOffsetAndName)
{
    SessionStart s{};
    bool stack = true;
    auto post  = [&](const char *b) { return bridge::sessionPostVerdict(b, std::strlen(b), s, stack); };
    ASSERT_EQ(post("{\"preset\":true,\"exp\":20,\"gain\":2,\"count\":10,\"target\":\"M42\",\"tz\":-300,"
                   "\"name\":\"Orion Nebula\"}"),
              bridge::SessionPost::Start);
    EXPECT_EQ(s.tzMin, -300);
    EXPECT_STREQ(s.name, "Orion Nebula");
    ASSERT_EQ(post("{\"exp\":1,\"count\":1}"), bridge::SessionPost::Start);
    EXPECT_EQ(s.tzMin, bridge::kSessionTzNone);  // not sent: no local times (never UTC+0 by accident)
    EXPECT_STREQ(s.name, "");
    EXPECT_EQ(SessionStart{}.tzMin, bridge::kSessionTzNone);  // dark runs and the guide loop
    for (const char *bad : {"{\"exp\":1,\"count\":1,\"tz\":900}", "{\"exp\":1,\"count\":1,\"tz\":1.5}",
                            "{\"exp\":1,\"count\":1,\"name\":\"\"}",
                            "{\"exp\":1,\"count\":1,\"name\":\"a\\\"b\"}",
                            "{\"exp\":1,\"count\":1,\"name\":\"Sat\xc3\xbcrn\"}",
                            "{\"exp\":1,\"count\":1,\"name\":\"0123456789012345678901234567890123456789X\"}",
                            "{\"stop\":true,\"tz\":60}"})
        EXPECT_EQ(post(bad), bridge::SessionPost::BadRequest) << bad;
}

// A re-stack keeps the run's date: frame 1's DATE-OBS back to the phone's form; anything else from a card is refused.
TEST(SessionTest, RestackTimeFromDateObs)
{
    char c[17];
    ASSERT_TRUE(sessionTimeOfFits("2026-12-06T02:30:04", c, sizeof(c)));
    EXPECT_STREQ(c, "20261206T023004Z");
    ASSERT_TRUE(sessionTimeOfFits("2026-12-06T02:30:04.250", c, sizeof(c)));  // a fraction after it
    EXPECT_STREQ(c, "20261206T023004Z");
    for (const char *bad : {"", "2026-12-06", "2026-12-06 02:30:04", "2026-13-06T02:30:04", "2026-12-06T25:30:04",
                            "1999-12-06T02:30:04", "2126-12-06T02:30:04", "2026-12-0xT02:30:04", "20261206T023004Z"})
    {
        EXPECT_FALSE(sessionTimeOfFits(bad, c, sizeof(c))) << bad;
        EXPECT_STREQ(c, "");
    }
    EXPECT_FALSE(sessionTimeOfFits(nullptr, c, sizeof(c)));
    EXPECT_FALSE(sessionTimeOfFits("2026-12-06T02:30:04", c, 16));
}

// The bias a dark re-stack reads back: "bias=<ADU>" lines only, finite and in range; "none" and garbage are bias lines
// with no value (the last one wins, so a later bad line hides an earlier value).
TEST(SessionTest, BiasLineOfTheRunText)
{
    double b = -1;
    EXPECT_EQ(sessionBiasLine("bias=16.25\n", b), 1);
    EXPECT_DOUBLE_EQ(b, 16.25);
    EXPECT_EQ(sessionBiasLine("bias=0", b), 1);
    EXPECT_EQ(sessionBiasLine("bias=255\r\n", b), 1);
    EXPECT_DOUBLE_EQ(b, 255);
    for (const char *bad : {"bias=none\n", "bias=\n", "bias=nan", "bias=inf", "bias=-1", "bias=256", "bias=12x",
                            "bias=1e999", "bias=12 13"})
    {
        b = 7;
        EXPECT_EQ(sessionBiasLine(bad, b), -1) << bad;
        EXPECT_DOUBLE_EQ(b, 7);
    }
    for (const char *other : {"dark: OAFE/DARKS/x has no OAFEBIAS, bias 64 ADU assumed\n", " bias=12", "BIAS=12",
                              "biasx=12", "master=OAFE/DARKS/20s_x2.fits", ""})
        EXPECT_EQ(sessionBiasLine(other, b), 0) << other;
    EXPECT_EQ(sessionBiasLine(nullptr, b), 0);
}

// m14 t03: session.txt's temperature lines at the stack's end; nothing at all with the sensor Off (the text as before).
TEST(SessionTest, TempTextAtTheStackEnd)
{
    char b[kSessionTempTextMax];
    const TempStats none{0, 0, 0, 0};
    ASSERT_TRUE(sessionTempText(none, kTempKeyNone, 0, b, sizeof(b)));
    EXPECT_STREQ(b, "");
    ASSERT_TRUE(sessionTempText(none, kTempKeyNone, -1, b, sizeof(b)));
    EXPECT_STREQ(b, "");
    const TempStats st{20, -3.04f, -1.25f, 0.31f};
    ASSERT_TRUE(sessionTempText(st, "t0", 5, b, sizeof(b)));  // a light that used the t5 master
    EXPECT_STREQ(b, "ccd_temp=-3.0/-1.2/0.3\ntemp_key=t0\ndark_gap_c=5\n");
    ASSERT_TRUE(sessionTempText(st, "t0", -1, b, sizeof(b)));  // a dark run, or a light with no master
    EXPECT_STREQ(b, "ccd_temp=-3.0/-1.2/0.3\ntemp_key=t0\n");
    ASSERT_TRUE(sessionTempText(none, "t5", 0, b, sizeof(b)));  // keyed at the start, no frame with a reading
    EXPECT_STREQ(b, "ccd_temp=none\ntemp_key=t5\ndark_gap_c=0\n");
    const TempStats wide{999, -99.9f, -99.9f, -99.9f};
    EXPECT_TRUE(sessionTempText(wide, "t-100", 10, b, sizeof(b)));
    EXPECT_FALSE(sessionTempText(wide, "t-100", 10, b, 20));
}

// m14 t03: a dark run's master from its session text's last master= line (the tail of the file), checked against the
// name the run's exposure and gain make; anything else (none, another pair, a path, junk) is false: the notemp name.
TEST(SessionTest, MasterKeyFromTheRunTextTail)
{
    const double e = sessionTiming(20).exposure;
    char key[12];
    const std::string t = "frames_kept=20\nmaster=OAFE/DARKS/20s_x4_b2ispB_notemp.fits\nx=1\n"
                          "restack=none\nmaster=kept:OAFE/DARKS/20s_x4_b2ispB_t-5.fits\nframes_kept=20\nstack=done\n";
    ASSERT_TRUE(sessionMasterKey(t.c_str(), t.size(), e, 4, key, sizeof(key)));
    EXPECT_STREQ(key, "t-5");  // the last line wins, kept: or not
    const std::string one = "...frame log\nmaster=OAFE/DARKS/20s_x4_b2ispB_t10.fits\nstack=done\n";
    ASSERT_TRUE(sessionMasterKey(one.c_str(), one.size(), e, 4, key, sizeof(key)));
    EXPECT_STREQ(key, "t10");
    for (const char *bad : {"master=OAFE/DARKS/20s_x1_b2ispB_t10.fits\n",   // another gain
                            "master=OAFE/DARKS/10s_x4_b2ispB_t10.fits\n",   // another exposure
                            "master=OAFE/DARKS/../20s_x4_b2ispB_t10.fits\n", "master=OAFE/DARKS/20s_x4_b2ispB_t1x.fits\n",
                            "master=OAFE/DARKS/20s_x4_b2ispB_.fits\n", "xmaster=OAFE/DARKS/20s_x4_b2ispB_t10.fits\n",
                            "dark=OAFE/DARKS/20s_x4_b2ispB_t10.fits\n", "stack=done\n", ""})
    {
        const std::string s = std::string("x\n") + bad;
        EXPECT_FALSE(sessionMasterKey(s.c_str(), s.size(), e, 4, key, sizeof(key))) << bad;
    }
    // A cut tail: the line must start after a newline, so a line's cut end never passes for one.
    const std::string cut = "ster=OAFE/DARKS/20s_x4_b2ispB_t10.fits\n";
    EXPECT_FALSE(sessionMasterKey(cut.c_str(), cut.size(), e, 4, key, sizeof(key)));
    EXPECT_FALSE(sessionMasterKey(nullptr, 0, e, 4, key, sizeof(key)));
}

// m14 t03: the dark advice says which step it wants and which master was used instead (the sensor On only).
TEST(SessionModeTest, StatusAdviceCarriesTheTemperatureStep)
{
    char out[768];
    SessionStatus d{SessionState::Done, "M42_30s_x4_n20", 30, 20, 20, 20, nullptr, "", "", 0};
    d.darkAdvice = true;
    d.adviceGain = 4;
    d.adviceKey  = kTempKeyNone;  // the sensor Off: as before
    ASSERT_TRUE(sessionStatusJson(d, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("darkAdvice":{"exp":30,"gain":4}})"), nullptr) << out;
    d.adviceKey = "";  // start() until the camera task's pick: none
    ASSERT_TRUE(sessionStatusJson(d, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("darkAdvice":{"exp":30,"gain":4}})"), nullptr) << out;
    d.adviceKey = "t5";
    ASSERT_TRUE(sessionStatusJson(d, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("darkAdvice":{"exp":30,"gain":4,"temp":"t5"}})"), nullptr) << out;
    d.adviceUsed = "t5";  // its own step's master (one from before the exposure fix): no "used"
    ASSERT_TRUE(sessionStatusJson(d, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("darkAdvice":{"exp":30,"gain":4,"temp":"t5"}})"), nullptr) << out;
    d.adviceUsed = "t10";
    d.adviceGap  = 5;
    ASSERT_TRUE(sessionStatusJson(d, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("darkAdvice":{"exp":30,"gain":4,"temp":"t5","used":"t10","gap":5}})"), nullptr) << out;
}

// m23: the Moon session mode (body, exposure text, names, text, status).
TEST(SessionMoonTest, Body)
{
    SessionStart s{};
    bool stack = true;
    for (int n : {1, 50, 100})
    {
        const std::string b = "{\"moon\":true,\"count\":" + std::to_string(n) + "}";
        ASSERT_EQ(post(b, s, stack), SessionPost::Start) << b;
        EXPECT_EQ(s.mode, SessionMode::Moon);
        EXPECT_EQ(s.count, n);
        EXPECT_EQ(s.gain, 1);
        EXPECT_EQ(s.exp, 0);  // metered, then locked
        EXPECT_STREQ(s.target, "MOON");
        EXPECT_FALSE(s.dark);
        EXPECT_FALSE(s.dither);
    }
    ASSERT_EQ(post(R"({"moon":true,"count":50,"time":"20261220T213000Z","tz":120,"name":"Moon"})", s, stack),
              SessionPost::Start);
    EXPECT_STREQ(s.time, "20261220T213000Z");
    EXPECT_EQ(s.tzMin, 120);
    EXPECT_STREQ(s.name, "Moon");
    EXPECT_EQ(post(R"({"moon":true,"count":50,"tz":900})", s, stack), SessionPost::BadRequest);
    EXPECT_EQ(post(R"({"moon":true,"count":50,"time":"20190101T000000Z"})", s, stack), SessionPost::BadRequest);
    for (const char *b : {R"({"moon":true,"count":0})", R"({"moon":true,"count":2})", R"({"moon":true,"count":10})",
                          R"({"moon":true,"count":49})", R"({"moon":true,"count":101})", R"({"moon":true,"count":20})",
                          R"({"moon":true})", R"({"moon":false,"count":50})", R"({"moon":"yes","count":50})",
                          R"({"count":50,"moon":1})"})
        EXPECT_EQ(post(b, s, stack), SessionPost::BadRequest) << b;
    // Nothing the Link decides may come from the body.
    for (const char *b : {R"({"moon":true,"count":50,"exp":0.005})", R"({"moon":true,"count":50,"gain":1})",
                          R"({"moon":true,"count":50,"target":"M42"})", R"({"moon":true,"count":50,"dark":false})",
                          R"({"moon":true,"count":50,"dither":false})", R"({"moon":true,"count":50,"stack":true})",
                          R"({"moon":true,"count":50,"preset":true})", R"({"moon":true,"count":50,"auto":true})",
                          R"({"moon":true,"stop":true})", R"({"stop":true,"moon":true})"})
        EXPECT_EQ(post(b, s, stack), SessionPost::BadRequest) << b;
    EXPECT_STREQ(sessionModeName(SessionMode::Moon), "moon");
}

// A Moon run that lost the disc after some frames (hw/Session: StackJob ended -> curError at the stack's Done): the
// status stays done with its frames and carries the reason, which app/ses.js shows on a done state.
TEST(SessionMoonTest, StatusDoneKeepsTheEndReason)
{
    char out[768];
    SessionStatus s{SessionState::Done, "Moon_4.55ms_x1_n50_20261220213000", 0.00455, 50, 37, 37, "moonlost", "", "", 0};
    s.mode = SessionMode::Moon;
    ASSERT_TRUE(sessionStatusJson(s, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"({"state":"done","mode":"moon",)"), nullptr) << out;
    EXPECT_NE(std::strstr(out, R"("done":37,"stacked":37,"error":"moonlost",)"), nullptr) << out;
}

TEST(SessionMoonTest, ExpTextKeepsItsBytesAboveTenMilliseconds)
{
    char out[16];
    const auto t = [&](double e) { return sessionExpText(e, out, sizeof(out)) ? std::string(out) : "<fail>"; };
    EXPECT_EQ(t(0.009954), "0.01");  // today's 10 ms master (35 lines)
    EXPECT_EQ(t(0.01), "0.01");
    EXPECT_EQ(t(0.5), "0.5");
    EXPECT_EQ(t(26), "26");
    EXPECT_EQ(t(1.0 / 3), "0.333");
    // Byte for byte the old three-decimal text for every value of 10 ms or more (milli rounded as before), over the
    // sensor's whole lines and a few typed values.
    const auto old = [](double e) {
        char b[40];
        const long milli = std::lround(e * 1000);
        if (milli % 1000 == 0)
            std::snprintf(b, sizeof(b), "%ld", milli / 1000);
        else
        {
            int n = std::snprintf(b, sizeof(b), "%ld.%03ld", milli / 1000, milli % 1000);
            while (n > 0 && b[n - 1] == '0')
                b[--n] = '\0';
        }
        return std::string(b);
    };
    std::vector<double> vals = {0.0105, 0.011, 0.0125, 0.02, 0.05, 1.5, 2.25, 12.345, 20, 25.9996};
    for (int lines = 35; lines < 32759; lines += 7)
        vals.push_back(sessionTiming(lines * 2844 / 1e7).exposure);
    for (double e : vals)
        ASSERT_EQ(t(e), old(e)) << e;
    // Below 10 ms: up to five decimals, trailing zeros dropped. The sensor's whole lines at HTS 2844.
    EXPECT_EQ(t(sessionTiming(0.00028).exposure), "0.00028");  // 1 line
    EXPECT_EQ(t(16 * 2844 / 1e7), "0.00455");
    EXPECT_EQ(t(32 * 2844 / 1e7), "0.0091");
    EXPECT_EQ(t(64 * 2844 / 1e7), "0.018");
    EXPECT_EQ(t(256 * 2844 / 1e7), "0.073");  // 72.8 ms: the old three decimals
    EXPECT_EQ(t(1e-9), "<fail>");  // under half a unit of the fifth decimal
    EXPECT_EQ(t(0), "<fail>");
}

TEST(SessionMoonTest, NamesAndFolder)
{
    SessionStart s{};
    bool stack = false;
    ASSERT_EQ(post(R"({"moon":true,"count":100,"time":"20261229T213000Z"})", s, stack), SessionPost::Start);
    EXPECT_EQ(id(s), "<fail>");  // no name before the meter locks the exposure
    char dir[nights::kRunDirMax];
    EXPECT_FALSE(sessionDir(s, 0, dir, sizeof(dir)));
    s.exp = 16 * 2844 / 1e7;
    EXPECT_EQ(id(s), "MOON_0.00455s_x1_n100_20261229213000");  // a light run, no "auto"
    ASSERT_TRUE(sessionDir(s, 0, dir, sizeof(dir)));
    EXPECT_STREQ(dir, "OAFE/NIGHTS/2026-12-29/RAWS/MOON_0.00455s_x1_n100_20261229213000");
    nights::Leaf l;
    ASSERT_TRUE(nights::parseLeaf("MOON_0.00455s_x1_n100_20261229213000", l));
    EXPECT_FALSE(l.legacy);
    EXPECT_FALSE(l.autoExp);
    EXPECT_STREQ(l.target, "MOON");
    EXPECT_STREQ(l.exp, "0.00455");
    EXPECT_EQ(l.gain, 1);
    EXPECT_EQ(l.count, 100);
    s.exp = 1 * 2844 / 1e7;  // the shortest
    EXPECT_EQ(id(s, 0), "MOON_0.00028s_x1_n100_20261229213000");
    ASSERT_TRUE(nights::parseLeaf("MOON_0.00028s_x1_n100_20261229213000", l));
    EXPECT_STREQ(l.exp, "0.00028");
    ASSERT_TRUE(nights::parseLeaf("MOON_0.0091s_x1_n1_S0007", l));
    s.time[0] = '\0';
    s.exp     = 32 * 2844 / 1e7;
    EXPECT_EQ(id(s, 7), "MOON_0.0091s_x1_n100_S0007");
}

TEST(SessionMoonTest, LogHeadCarriesTheMeterAndTheDisc)
{
    SessionStart m{16 * 2844 / 1e7, 50, 1, "MOON", "20261220T213000Z", false};
    m.mode = SessionMode::Moon;
    SessionLog l{&m, 16 * 2844 / 1e7, nullptr, nullptr, nullptr, nullptr, "0.22.0"};
    l.lines                     = 16;
    l.nProbes                   = 3;
    l.probes[0]                 = {16, 251};
    l.probes[1]                 = {4, 180};
    l.probes[2]                 = {5, 198};
    l.disc                      = true;
    l.discCx                    = 640.25f;
    l.discCy                    = 474.5f;
    l.discN                     = 61234;
    char out[768];
    ASSERT_TRUE(sessionLogHead(l, out, sizeof(out)));
    EXPECT_STREQ(out, "mode=moon\ntype=light\ntarget=MOON\nexposure=0.00455\nexposure_set=0.004550\nexposure_locked=0.00455\n"
                      "exposure_lines=16\nmoon_probes=16:251/4:180/5:198\ndisc=640.2,474.5,61234\ngain=1\ncount=50\n"
                      "night_noon_utc=2026-12-20T12:00:00Z\nlink=0.22.0\n");
    // No probe_exposure / probe_median for the Moon, and the other modes get nothing new.
    EXPECT_EQ(std::strstr(out, "probe_"), nullptr);
    SessionStart a{30, 20, 4, "M42", "20261205T213000Z", false};
    a.mode = SessionMode::Auto;
    SessionLog al{&a, 30.000102, nullptr, nullptr, nullptr, nullptr, "0.21.0"};
    al.probeExp    = 5;
    al.probeMedian = 80;
    ASSERT_TRUE(sessionLogHead(al, out, sizeof(out)));
    EXPECT_EQ(std::strstr(out, "exposure_lines"), nullptr);
    EXPECT_EQ(std::strstr(out, "moon_probes"), nullptr);
    EXPECT_EQ(std::strstr(out, "disc="), nullptr);
}

TEST(SessionMoonTest, TailLine)
{
    char out[96];
    ASSERT_TRUE(sessionMoonLine(out, sizeof(out), 47, 3, 0.0123f, 0.0187f, 0.0241f, 61234));
    EXPECT_STREQ(out, "moon: frames=47 skipped=3 sharp=0.01230/0.01870/0.02410 disc_n=61234\n");
    EXPECT_FALSE(sessionMoonLine(out, 20, 47, 3, 0.0123f, 0.0187f, 0.0241f, 61234));
    ASSERT_TRUE(sessionMoonLine(out, sizeof(out), 0, 10, 0, 0, 0, 0));  // no frame saved: zeros
    EXPECT_STREQ(out, "moon: frames=0 skipped=10 sharp=0.00000/0.00000/0.00000 disc_n=0\n");
}

TEST(SessionMoonTest, ModeOfText)
{
    const auto of = [](const std::string &t, SessionMode &m) { return sessionModeOfText(t.data(), t.size(), m); };
    SessionMode m = SessionMode::Custom;
    ASSERT_TRUE(of("mode=moon\ntype=light\ntarget=MOON\n", m));
    EXPECT_EQ(m, SessionMode::Moon);
    ASSERT_TRUE(of("mode=auto\ntype=light\nmode=preset\ngain=1\n", m));  // the last wins (a re-stack appends)
    EXPECT_EQ(m, SessionMode::Preset);
    ASSERT_TRUE(of("mode=custom\nmode=moon\nframes_saved=3\n", m));
    EXPECT_EQ(m, SessionMode::Moon);
    ASSERT_TRUE(of("mode=moon\r\ntype=light\r\n", m));
    EXPECT_EQ(m, SessionMode::Moon);
    ASSERT_TRUE(of("mode=auto\nxmode=moon\nsubmode=moon\n", m));  // only a key at a line start
    EXPECT_EQ(m, SessionMode::Auto);
    EXPECT_FALSE(of("", m));
    EXPECT_FALSE(of("type=light\n", m));  // no mode line (an old text)
    EXPECT_FALSE(of("mode=banana\n", m));
    EXPECT_FALSE(of("mode=moon\nmode=banana\n", m));  // the last decides, and it is junk
    EXPECT_FALSE(of("mode=moon", m));  // a cut line is not a line
    EXPECT_FALSE(sessionModeOfText(nullptr, 0, m));
}

TEST(SessionMoonTest, AdviceAndStatus)
{
    using S = SessionState;
    EXPECT_FALSE(sessionDarkAdvice(SessionMode::Moon, false, false, S::Done, 50, 50, 50, false));  // no dark for the Moon
    char out[768];
    SessionStatus m{SessionState::Metering, "", 0, 50, 0, 0, nullptr, "", "", 0};
    m.mode = SessionMode::Moon;
    ASSERT_TRUE(sessionStatusJson(m, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"({"state":"metering","mode":"moon","id":"","dir":"","exp":0,"count":50,)"), nullptr) << out;
    EXPECT_NE(std::strstr(out, R"("over":false,"skipped":0})"), nullptr) << out;
    SessionStatus e{SessionState::Exposing, "MOON_0.00455s_x1_n50_20261220213000", 16 * 2844 / 1e7, 50, 37, 0, nullptr, "", "", 0};
    e.mode    = SessionMode::Moon;
    e.skipped = 1;
    ASSERT_TRUE(sessionStatusJson(e, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("exp":0.00455,"count":50,"done":37,)"), nullptr) << out;
    EXPECT_NE(std::strstr(out, R"("over":false,"skipped":1})"), nullptr) << out;
    // Only a Moon run says "skipped".
    SessionStatus c{SessionState::Exposing, "x", 1, 5, 2, 0, nullptr, "", "", 0};
    c.skipped = 4;
    ASSERT_TRUE(sessionStatusJson(c, out, sizeof(out)));
    EXPECT_EQ(std::strstr(out, "skipped"), nullptr) << out;
    // The error tokens the page maps fit the status.
    for (const char *tok : {"nomoon", "moonedge", "moonbig", "moonlost"})
    {
        m.error = tok;
        m.state = SessionState::Failed;
        ASSERT_TRUE(sessionStatusJson(m, out, sizeof(out)));
        EXPECT_NE(std::strstr(out, tok), nullptr);
    }
}
