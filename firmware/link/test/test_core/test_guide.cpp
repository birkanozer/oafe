#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>

#include "core/Guide.hpp"
#include "core/ReplyShape.hpp"

using namespace bridge;

namespace
{
constexpr float kPi = 3.14159265f;

// A mount and camera: West moves the star along raDir, North along decDir (px per ms), DEC has `backlashMs` of play on
// each reversal, and tracking drifts by (driftX, driftY) px per second. A frame measures the star at its end.
struct Sim
{
    float raX, raY, decX, decY;
    float backlashMs = 0;
    float driftX = 0, driftY = 0;
    float x = 0, y = 0;   // pulses only
    int lastDecDir = 1;   // last DEC direction moved (the play is taken up that way)
    void pulse(const GuidePulse &p)
    {
        x += raX * p.raMs;
        y += raY * p.raMs;
        if (p.decMs)
        {
            const int dir = p.decMs > 0 ? 1 : -1;
            float ms      = std::fabs(static_cast<float>(p.decMs));
            if (dir != lastDecDir)
                ms = ms > backlashMs ? ms - backlashMs : 0;
            lastDecDir = dir;
            x += decX * ms * dir;
            y += decY * ms * dir;
        }
    }
    float px(uint32_t t) const { return x + driftX * t / 1000.0f; }
    float py(uint32_t t) const { return y + driftY * t / 1000.0f; }
};

GuideCal calOf(float angleDeg, float raRate, float decRate)  // rates px/s, DEC 90 degrees after RA
{
    const float a = angleDeg * kPi / 180;
    GuideCal c{};
    c.valid = true;
    c.raX   = std::cos(a) * raRate / 1000;
    c.raY   = std::sin(a) * raRate / 1000;
    c.decX  = -std::sin(a) * decRate / 1000;
    c.decY  = std::cos(a) * decRate / 1000;
    return c;
}

// Runs frames of `expMs` back to back; a requested pulse goes out 20 ms after the frame that asked for it. The frame's
// offset is the star's position (the reference is the origin at t = 0, pulses start from x = y = 0). Returns the time reached.
uint32_t run(Guider &g, Sim &s, uint32_t t, int frames, uint32_t expMs, bool tracking = true)
{
    for (int i = 0; i < frames; ++i)
    {
        const uint32_t end = t + expMs;
        GuideFrame f{true, s.px(end), s.py(end), 10, 10, t, end};
        g.onFrame(f);
        t = end;
        GuidePulse p;
        uint32_t id;
        if (g.ask(p, id))
        {
            if (!tracking)
            {
                g.refused(id, "notracking");
                continue;
            }
            s.pulse(p);
            g.sent(id, t + 20);
        }
    }
    return t;
}
}  // namespace

TEST(GuideTest, CalibrationMath)
{
    const GuideCal want = calOf(30, 5.4f, 5.2f);
    Sim s{want.raX, want.raY, want.decX, want.decY};
    s.backlashMs = 800;
    s.driftX     = 0.3f;  // drift cancels in (W - E) / 2
    s.driftY     = -0.2f;
    float pos[kGuideCalSteps + 1][2];
    uint32_t t = 0;
    pos[0][0] = s.px(t), pos[0][1] = s.py(t);
    for (int i = 0; i < kGuideCalSteps; ++i)
    {
        s.pulse(guideCalPulse(i));
        t += 8000;
        pos[i + 1][0] = s.px(t);
        pos[i + 1][1] = s.py(t);
    }
    GuideCal c{};
    ASSERT_EQ(guideCalibrate(pos, cfg::kGuideCalMs, c), nullptr);
    EXPECT_TRUE(c.valid);
    EXPECT_NEAR(guideAngle(c), 30, 0.5);
    EXPECT_NEAR(guideRateRa(c), 5.4, 0.05);
    EXPECT_NEAR(guideRateDec(c), 5.2, 0.05);
    EXPECT_NEAR(c.backlashMs, 800, 20);  // the drift is taken out
    // The arcsec scale from the DEC rate: 0.5 x sidereal over 5.2 px/s.
    EXPECT_NEAR(guideScale(c), 0.5 * 15.0411 / 5.2, 0.02);
    EXPECT_FLOAT_EQ(guideScale(GuideCal{}), 0);
    // The guider converts with the optics' scale when hw/Guide has set it, else with the calibration's.
    Guider g;
    g.cal = c;
    EXPECT_FLOAT_EQ(g.scale(), guideScale(c));
    g.arcsecPerPx = 1.43f;
    EXPECT_FLOAT_EQ(g.scale(), 1.43f);
}

TEST(GuideTest, CalibrationRefusesNoMovementAndSkewedAxes)
{
    float pos[kGuideCalSteps + 1][2] = {};
    GuideCal c{};
    EXPECT_STREQ(guideCalibrate(pos, cfg::kGuideCalMs, c), "nora");  // tracking off: nothing moved
    EXPECT_FALSE(c.valid);
    // RA moves, DEC does not.
    const GuideCal r = calOf(0, 5, 5);
    Sim s{r.raX, r.raY, 0, 0};
    for (int i = 0; i < kGuideCalSteps; ++i)
    {
        s.pulse(guideCalPulse(i));
        pos[i + 1][0] = s.x;
        pos[i + 1][1] = s.y;
    }
    EXPECT_STREQ(guideCalibrate(pos, cfg::kGuideCalMs, c), "nodec");
    // DEC 20 degrees off RA.
    Sim k{r.raX, r.raY, std::cos(0.35f) * 0.005f, std::sin(0.35f) * 0.005f};
    for (int i = 0; i < kGuideCalSteps; ++i)
    {
        k.pulse(guideCalPulse(i));
        pos[i + 1][0] = k.x;
        pos[i + 1][1] = k.y;
    }
    EXPECT_STREQ(guideCalibrate(pos, cfg::kGuideCalMs, c), "axes");
}

TEST(GuideTest, AxesAndCorrectionSigns)
{
    const GuideCal c = calOf(40, 5, 5);  // 0.005 px/ms each
    GuideAxes a{};
    // The star 2 px along the West direction: the RA error is +400 ms of West, so the correction is East.
    ASSERT_TRUE(guideAxes(c, 2 * std::cos(40 * kPi / 180), 2 * std::sin(40 * kPi / 180), a));
    EXPECT_NEAR(a.ra, 400, 0.5);
    EXPECT_NEAR(a.dec, 0, 0.5);
    GuideSettings s{};
    s.aggrRa = 1;
    float mem = 400;  // steady error: the blend changes nothing
    GuidePulse p = guideCorrect(c, s, a, mem);
    EXPECT_EQ(p.raMs, -400);
    EXPECT_EQ(p.decMs, 0);
    // 1.5 px South (along -dec): a North correction scaled by aggressiveness 0.7.
    ASSERT_TRUE(guideAxes(c, 1.5f * std::sin(40 * kPi / 180), -1.5f * std::cos(40 * kPi / 180), a));
    mem = 0;
    p   = guideCorrect(c, GuideSettings{}, a, mem);
    EXPECT_EQ(p.raMs, 0);
    EXPECT_EQ(p.decMs, 210);  // 0.7 * 300
    // The same with DEC locked South: nothing; locked North: kept.
    GuideSettings south{};
    south.decMode = DecMode::South;
    EXPECT_EQ(guideCorrect(c, south, a, mem).decMs, 0);
    GuideSettings north{};
    north.decMode = DecMode::North;
    EXPECT_EQ(guideCorrect(c, north, a, mem).decMs, 210);
    // Clipped to maxMs; inside the deadband nothing; a tiny pulse is not sent.
    GuideSettings clip{};
    clip.maxMs = 500;
    ASSERT_TRUE(guideAxes(c, 0, -20, a));
    EXPECT_EQ(std::abs(guideCorrect(c, clip, a, mem).decMs), 500);
    ASSERT_TRUE(guideAxes(c, 0.2f, 0.2f, a));
    p = guideCorrect(c, GuideSettings{}, a, mem);  // 0.28 px < minPx 0.5
    EXPECT_EQ(p.raMs, 0);
    EXPECT_EQ(p.decMs, 0);
    GuideSettings fine{};
    fine.minPx = 0;
    ASSERT_TRUE(guideAxes(c, 0, 0.02f, a));  // 4 ms * 0.7 < kGuideMinPulseMs
    EXPECT_EQ(guideCorrect(c, fine, a, mem).decMs, 0);
    // No usable calibration: no axes.
    EXPECT_FALSE(guideAxes(GuideCal{}, 1, 1, a));
}

TEST(GuideTest, PulseCommands)
{
    char b[16];
    ASSERT_EQ(guidePulseCmd(true, 500, b, sizeof(b)), 9u);
    EXPECT_STREQ(b, ":Mgw0500#");
    guidePulseCmd(true, -42, b, sizeof(b));
    EXPECT_STREQ(b, ":Mge0042#");
    guidePulseCmd(false, 9999, b, sizeof(b));
    EXPECT_STREQ(b, ":Mgn9999#");
    guidePulseCmd(false, -12000, b, sizeof(b));
    EXPECT_STREQ(b, ":Mgs9999#");
    EXPECT_EQ(guidePulseCmd(true, 0, b, sizeof(b)), 0u);
    EXPECT_EQ(guidePulseCmd(true, 5, b, 9), 0u);  // no room for the NUL
    // The arbiter's view: silent motion, never answered locally (well formed).
    guidePulseCmd(false, -250, b, sizeof(b));
    EXPECT_EQ(replyShape(b, std::strlen(b)), Shape::None);
    EXPECT_TRUE(isMotion(b, std::strlen(b)));
    EXPECT_EQ(localReply(b, std::strlen(b)), nullptr);
    EXPECT_EQ(replyShape(":XU#", 4), Shape::Hash);
}

TEST(GuideTest, StopReasons)
{
    const auto r = [](const char *c) {
        const char *s = guideStopReason(c, std::strlen(c));
        return std::string(s ? s : "-");
    };
    EXPECT_EQ(r(":Q#"), "stopped");
    EXPECT_EQ(r(":Qe#"), "stopped");
    EXPECT_EQ(r(":Qa#"), "stopped");
    EXPECT_EQ(r(":MT0#"), "tracking");
    EXPECT_EQ(r(":MS#"), "moved");
    EXPECT_EQ(r(":hP#"), "moved");
    EXPECT_EQ(r(":hF#"), "moved");
    EXPECT_EQ(r(":Mn#"), "moved");
    EXPECT_EQ(r(":XSM1#"), "moved");
    EXPECT_EQ(r(":XSX0.5#"), "moved");
    EXPECT_EQ(r(":MXr100#"), "moved");
    EXPECT_EQ(r(":XLH#"), "moved");
    EXPECT_EQ(r(":MAZ+1.0#"), "moved");
    EXPECT_EQ(r(":Mgw0100#"), "-");  // another guider's pulse
    EXPECT_EQ(r(":MGn0100#"), "-");
    EXPECT_EQ(r(":MT1#"), "-");
    EXPECT_EQ(r(":F+#"), "-");
    EXPECT_EQ(r(":FM100#"), "-");
    EXPECT_EQ(r(":GX#"), "-");
    EXPECT_EQ(r(":Sr12:00:00#"), "-");
    EXPECT_EQ(r(":XSX0#"), "-");  // a zero speed only halts
}

TEST(GuideTest, MountTrackingFromXu)
{
    const auto t = [](const char *s) { return guideMountTracking(s, std::strlen(s)); };
    EXPECT_TRUE(t("1,1,1,0,0,0,0,00000,11000,0,0,0#"));
    EXPECT_FALSE(t("0,1,1,0,0,0,0,00000,11000,0,0,0#"));
    EXPECT_FALSE(t("2,1,1,1,0,0,0,00000,11110,1,45296,-163800#"));
    EXPECT_FALSE(t("3,1,1,0,0,0,0,00000,11000,0,0,0#"));
    EXPECT_FALSE(t("#"));
    EXPECT_FALSE(t(""));
}

TEST(GuideTest, DecTakeUpOnlyOnAReversal)
{
    int8_t d = 0;
    EXPECT_EQ(guideDecTakeUp(200, d, 300, 2000), 200);  // first pulse of the run: side unknown
    EXPECT_EQ(d, 1);
    EXPECT_EQ(guideDecTakeUp(150, d, 300, 2000), 150);  // same direction
    EXPECT_EQ(guideDecTakeUp(-100, d, 300, 2000), -400);  // reversal: the slack first
    EXPECT_EQ(guideDecTakeUp(0, d, 300, 2000), 0);
    EXPECT_EQ(d, -1);  // no DEC pulse keeps the side
    EXPECT_EQ(guideDecTakeUp(100, d, 3000, 1000), 1100);  // capped (the longest correction)
    EXPECT_EQ(guideDecTakeUp(-9900, d, 300, 2000), -9999);  // never past :Mg's four digits
    EXPECT_EQ(guideDecTakeUp(50, d, 0, 2000), 50);  // no backlash measured
}

TEST(GuideTest, CalibratesThenGuidesOutDrift)
{
    const GuideCal truth = calOf(-25, 5.4f, 5.4f);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    s.backlashMs = 300;
    Guider g;
    EXPECT_FALSE(g.start(GuideSource::Loop));  // no calibration yet
    ASSERT_TRUE(g.calibrate());
    EXPECT_FALSE(g.calibrate());  // already running
    uint32_t t = run(g, s, 0, 80, 1000);  // each step waits for a frame begun after its pulse
    ASSERT_EQ(g.state(), GuideState::Idle) << (g.error() ? g.error() : "");
    ASSERT_TRUE(g.cal.valid);
    EXPECT_TRUE(g.takeNewCal());
    EXPECT_FALSE(g.takeNewCal());
    EXPECT_NEAR(guideAngle(g.cal), -25, 1);
    EXPECT_NEAR(guideRateDec(g.cal), 5.4, 0.1);
    EXPECT_NEAR(g.cal.backlashMs, 300, 60);

    // Guiding against a drift of 0.4 px/s along RA and -0.25 px/s along DEC, reference = where the star is now.
    Sim d   = s;
    d.x = d.y = 0;
    d.driftX = 0.4f * truth.raX / 0.0054f - 0.25f * truth.decX / 0.0054f;
    d.driftY = 0.4f * truth.raY / 0.0054f - 0.25f * truth.decY / 0.0054f;
    const uint32_t epoch = g.epoch();
    ASSERT_TRUE(g.start(GuideSource::Loop));
    EXPECT_NE(g.epoch(), epoch);
    t = run(g, d, 0, 120, 2000);
    ASSERT_EQ(g.state(), GuideState::Guiding);
    // Unguided the star would be 0.47 px/s * 240 s = 113 px away; guided it stays within a couple of pixels.
    EXPECT_LT(std::hypot(d.px(t), d.py(t)), 2.5f);
    float ra, dec, total;
    g.rms(ra, dec, total);
    EXPECT_GT(g.historyCount(), 20);
    EXPECT_LT(total, 3.0f);  // arcsec
    EXPECT_TRUE(g.hasLast());
}

TEST(GuideTest, FramesDuringOrBeforeAPulseDoNotCount)
{
    Guider g;
    g.cal = calOf(0, 5, 5);
    ASSERT_TRUE(g.start(GuideSource::Session));
    // 4 px West: an East pulse of 0.7 * 0.9 * 800 = 504 ms (the first RA error blends with a zero memory).
    g.onFrame(GuideFrame{true, 4, 0, 10, 10, 0, 10000});
    GuidePulse p;
    uint32_t id = 0;
    ASSERT_TRUE(g.ask(p, id));
    EXPECT_EQ(p.raMs, -504);
    EXPECT_FALSE(g.ask(p, id));  // asked once
    EXPECT_TRUE(g.pulsePending());
    // A frame while the pulse waits for the loop: ignored.
    g.onFrame(GuideFrame{true, 4, 0, 10, 10, 10000, 20000});
    EXPECT_EQ(g.historyCount(), 1);
    g.sent(id, 20100);  // out at 20.1 s, over at 20.96 s with the settle
    // A frame that ended before the pulse: ignored.
    g.onFrame(GuideFrame{true, 4, 0, 10, 10, 10000, 20050});
    EXPECT_EQ(g.historyCount(), 1);
    // A 2 s frame the pulse covered almost wholly: ignored; a 10 s one it covered < 25 %: counts.
    g.onFrame(GuideFrame{true, 1, 0, 10, 10, 20000, 22000});
    EXPECT_EQ(g.historyCount(), 1);
    g.onFrame(GuideFrame{true, 1, 0, 10, 10, 20000, 30000});
    EXPECT_EQ(g.historyCount(), 2);
    // A stale id changes nothing.
    g.sent(id, 40000);
    g.refused(id, "notracking");
    EXPECT_TRUE(g.running());
}

TEST(GuideTest, LostThenFailed)
{
    Guider g;
    g.cal = calOf(0, 5, 5);
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    const auto frame = [&](bool ok, float dx, int matches) {
        g.onFrame(GuideFrame{ok, dx, 0, matches, matches, t, t + 1000});
        t += 1000;
    };
    frame(true, 0.1f, 1);  // one star, close to the reference: fine
    EXPECT_EQ(g.state(), GuideState::Guiding);
    frame(true, 30, 2);  // two stars, a 30 px jump: a false match
    EXPECT_EQ(g.state(), GuideState::Lost);
    frame(true, 30, 5);  // five agreeing stars: believed
    EXPECT_EQ(g.state(), GuideState::Guiding);
    GuidePulse p;
    uint32_t id;
    ASSERT_TRUE(g.ask(p, id));
    g.sent(id, t);
    t += 5000;
    for (int i = 0; i < cfg::kGuideMaxFails - 1; ++i)
    {
        frame(false, 0, 0);
        EXPECT_EQ(g.state(), GuideState::Lost);
    }
    frame(false, 0, 0);
    EXPECT_EQ(g.state(), GuideState::Failed);
    EXPECT_STREQ(g.error(), "lost");
    EXPECT_FALSE(g.running());
    g.stop("stopped");  // nothing running: the error stays
    EXPECT_STREQ(g.error(), "lost");
    g.stop(nullptr);
    EXPECT_EQ(g.state(), GuideState::Idle);
    EXPECT_EQ(g.error(), nullptr);
}

TEST(GuideTest, RefusedPulseStopsAndStopDropsThePulse)
{
    const GuideCal truth = calOf(0, 5, 5);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    Guider g;
    ASSERT_TRUE(g.calibrate());
    run(g, s, 0, 3, 1000, false);  // the mount is not tracking
    EXPECT_EQ(g.state(), GuideState::Failed);
    EXPECT_STREQ(g.error(), "notracking");
    ASSERT_TRUE(g.calibrate());
    g.onFrame(GuideFrame{true, 0, 0, 5, 5, 0, 1000});
    EXPECT_TRUE(g.pulsePending());
    g.stop("stopped");
    EXPECT_FALSE(g.pulsePending());
    GuidePulse p;
    uint32_t id;
    EXPECT_FALSE(g.ask(p, id));
    EXPECT_STREQ(g.error(), "stopped");
    // Calibration with no star at all gives up.
    ASSERT_TRUE(g.calibrate());
    for (int i = 0; i < cfg::kGuideMaxFails; ++i)
        g.onFrame(GuideFrame{false, 0, 0, 0, 0, 0, 1000});
    EXPECT_STREQ(g.error(), "nostar");
}

TEST(GuideTest, ParsePost)
{
    const auto p = [](const char *b) { return parseGuidePost(b, std::strlen(b)); };
    EXPECT_EQ(p("{\"calibrate\":true}").op, GuideOp::Calibrate);
    GuideRequest r = p("{\"calibrate\":true,\"exp\":1.5,\"gain\":8}");
    EXPECT_EQ(r.op, GuideOp::Calibrate);
    EXPECT_DOUBLE_EQ(r.exp, 1.5);
    EXPECT_EQ(r.gain, 8);
    r = p("{\"start\":true,\"source\":\"session\"}");
    EXPECT_EQ(r.op, GuideOp::Start);
    EXPECT_EQ(r.source, GuideSource::Session);
    r = p("{\"start\":true}");
    EXPECT_EQ(r.source, GuideSource::Loop);
    EXPECT_DOUBLE_EQ(r.exp, cfg::kGuideLoopExp);
    EXPECT_EQ(r.gain, cfg::kGuideLoopGain);
    EXPECT_EQ(p("{\"stop\":true}").op, GuideOp::Stop);
    r = p("{\"aggrRa\":0.5,\"maxMs\":1500,\"decMode\":\"north\"}");
    ASSERT_EQ(r.op, GuideOp::Set);
    GuideSettings s{};
    guideApply(r, s);
    EXPECT_FLOAT_EQ(s.aggrRa, 0.5f);
    EXPECT_FLOAT_EQ(s.aggrDec, cfg::kGuideAggrDec);
    EXPECT_EQ(s.maxMs, 1500);
    EXPECT_EQ(s.decMode, DecMode::North);
    for (const char *bad : {"{}", "{\"stop\":false}", "{\"start\":true,\"stop\":true}", "{\"start\":true,\"source\":\"x\"}",
                            "{\"calibrate\":true,\"source\":\"loop\"}", "{\"start\":true,\"exp\":0.05}",
                            "{\"start\":true,\"gain\":17}", "{\"start\":true,\"aggrRa\":0.5}", "{\"aggrRa\":1.5}",
                            "{\"maxMs\":10}", "{\"maxMs\":10000}", "{\"decMode\":\"up\"}", "{\"minPx\":11}",
                            "{\"stop\":true,\"exp\":1}", "{\"start\":\"yes\"}", "nonsense"})
        EXPECT_EQ(p(bad).op, GuideOp::Bad) << bad;
}

TEST(GuideTest, StatusJsonFitsAFullHistory)
{
    const GuideCal truth = calOf(10, 5.4f, 5.4f);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    s.driftX = -2;  // fast drift: a pulse every frame
    s.driftY = 1.5f;
    Guider g;
    g.cal = truth;
    g.set.minPx = 0;
    char body[2048];
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body)));
    EXPECT_NE(std::strstr(body, "\"state\":\"idle\""), nullptr);
    EXPECT_NE(std::strstr(body, "\"last\":null"), nullptr);
    ASSERT_TRUE(g.start(GuideSource::Session));
    run(g, s, 0, 200, 2000);
    ASSERT_EQ(g.historyCount(), cfg::kGuideHistory);
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body))) << body;
    EXPECT_NE(std::strstr(body, "\"source\":\"session\""), nullptr);
    EXPECT_NE(std::strstr(body, "\"calibrated\":true"), nullptr);
    EXPECT_NE(std::strstr(body, "\"history\":[["), nullptr);
    EXPECT_NE(std::strstr(body, "\"decMode\":\"auto\""), nullptr);
    g.stop("lost");
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body)));
    EXPECT_NE(std::strstr(body, "\"error\":\"lost\""), nullptr);
    EXPECT_FALSE(guideStatusJson(g, body, 64));
}
