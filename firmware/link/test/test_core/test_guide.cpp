#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/Guide.hpp"
#include "core/ReplyShape.hpp"
#include "core/Solve.hpp"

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
uint32_t run(Guider &g, Sim &s, uint32_t t, int frames, uint32_t expMs, bool tracking = true, int matches = 10)
{
    for (int i = 0; i < frames; ++i)
    {
        const uint32_t end = t + expMs;
        GuideFrame f{true, s.px(end), s.py(end), matches, matches, t, end};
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
    EXPECT_EQ(r(":XLH#"), "-");  // the removed level run: the Drive answers "0#"
    EXPECT_EQ(r(":MAZ+1.0#"), "moved");
    EXPECT_EQ(r(":Mgw0100#"), "-");  // another guider's pulse
    EXPECT_EQ(r(":MGn0100#"), "-");
    EXPECT_EQ(r(":MT1#"), "-");
    EXPECT_EQ(r(":F+#"), "-");
    EXPECT_EQ(r(":FM100#"), "-");
    EXPECT_EQ(r(":XCM0,5,1#"), "moved");  // v0.20 move by angle: RA, DEC, AZ, ALT end guiding
    EXPECT_EQ(r(":XCM4,-60,3#"), "moved");
    EXPECT_EQ(r(":XCM3,500,2#"), "-");  // Focus by micrometres: the focuser, as :F...
    EXPECT_EQ(r(":XCI0#"), "-");
    EXPECT_EQ(r(":XCR2+1#"), "moved");  // an AZ/ALT hold run starts
    EXPECT_EQ(r(":XSQ2#"), "-");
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
    g.polarFix = true;  // the drift object at its longest too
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

// ---------------------------------------------------------------- polar correction from the DEC drift
namespace
{
constexpr double kD2R      = 3.14159265358979323846 / 180;
constexpr double kSidereal = 7.2921158553e-5;  // rad/s
constexpr double kArcsec   = 206264.806;

// The polar axis (Earth-fixed equatorial: x to the meridian at the equator, y east, z to the north pole) from its
// altitude and azimuth (from north through east), as test_solve.cpp builds it.
void axisAltAz(double alt, double az, double lat, double v[3])
{
    const double N = std::cos(alt * kD2R) * std::cos(az * kD2R), E = std::cos(alt * kD2R) * std::sin(az * kD2R),
                 Up = std::sin(alt * kD2R), l = lat * kD2R;
    v[0] = -N * std::sin(l) + Up * std::cos(l);
    v[1] = E;
    v[2] = N * std::cos(l) + Up * std::sin(l);
}

// A star drifting along the DEC axis in the frame: `southArcsecPerS` > 0 moves it as a North pulse does (the telescope
// gains on it northward: the star goes south against the mount), plus an RA drift that keeps the guider pulsing.
Sim driftSim(const GuideCal &c, double southArcsecPerS, float arcsecPerPx, float raPxPerS)
{
    Sim s{c.raX, c.raY, c.decX, c.decY};
    const float dl = std::hypot(c.decX, c.decY), rl = std::hypot(c.raX, c.raY);
    const float v  = static_cast<float>(southArcsecPerS) / arcsecPerPx;
    s.driftX       = c.decX / dl * v + c.raX / rl * raPxPerS;
    s.driftY       = c.decY / dl * v + c.raY / rl * raPxPerS;
    return s;
}

// Frames of expMs back to back as run(), until a nudge is due (at most `frames`). Returns the time reached.
uint32_t runToDue(Guider &g, Sim &s, uint32_t t, int frames, uint32_t expMs)
{
    for (int i = 0; i < frames && !g.nudgeDue(); ++i)
        t = run(g, s, t, 1, expMs);
    return t;
}

// Guides until a nudge is due (at most `frames`), then takes it past the last pulse and its settle.
bool guideToNudge(Guider &g, Sim &s, uint32_t &t, DriftNudge &n, int frames = 400)
{
    t = runToDue(g, s, t, frames, 2000);
    if (!g.nudgeDue())
        return false;
    t += 2500;
    return g.takeNudge(t, n);
}

// A new drift from time t on, the star where it is.
void redrift(Sim &s, const Sim &to, uint32_t t)
{
    s.x += (s.driftX - to.driftX) * t / 1000.0f;
    s.y += (s.driftY - to.driftY) * t / 1000.0f;
    s.driftX = to.driftX;
    s.driftY = to.driftY;
}

// The move for a nudge whose window's middle was at the meridian (RA 0, the LST that far on).
PolarError atMeridian(const DriftNudge &n, uint32_t now, double lat, double &ha)
{
    return driftNudge(n, 360.98564736629 / 86400000.0 * (now - n.midMs), 0, now, lat, ha);
}
}  // namespace

// The formula's signs and the cos(lat) factor against the polar axis geometry and core/Solve polarError's conventions:
// the star's angle from the axis' north end changes as dDec/dt, and driftPolarError gives back exactly the error's
// component along u = (s sin H, cos H), nothing across it.
TEST(GuideDrift, FormulaMatchesTheAxisGeometry)
{
    for (const double lat : {41.0, -33.9, 60.0})
        for (const auto &err : {std::pair<double, double>{10, 0}, {0, 10}, {6, -8}, {-12, 4}})
            for (const double h : {-80.0, -30.0, 0.0, 45.0, 90.0, 150.0})
                for (const double dec : {-20.0, 20.0, 70.0})
                {
                    const double sg = lat >= 0 ? 1 : -1;
                    const double alt = std::fabs(lat) + err.first / 60;
                    double a[3];
                    axisAltAz(alt, (lat >= 0 ? 0 : 180) + err.second / 60 / std::cos(alt * kD2R), lat, a);
                    const PolarError pe = polarError(a, lat);  // the reference convention (~err)
                    const double n[3] = {sg * a[0], sg * a[1], sg * a[2]};  // the axis' north end
                    const auto mountDec = [&](double hd) {
                        const double hr = hd * kD2R, d = dec * kD2R;
                        return std::asin(std::cos(d) * std::cos(hr) * n[0] - std::cos(d) * std::sin(hr) * n[1] +
                                         std::sin(d) * n[2]);
                    };
                    // dH/dt = the sidereal rate
                    const double rate = (mountDec(h + 0.01) - mountDec(h - 0.01)) / (0.02 * kD2R) * kSidereal * kArcsec;
                    const PolarError e = driftPolarError(rate, h, lat);
                    const double ux = sg * std::sin(h * kD2R), uy = std::cos(h * kD2R);
                    EXPECT_NEAR(e.alt * ux + e.az * uy, pe.alt * ux + pe.az * uy, 0.2)  // second order: error^2 tan(dec)
                        << lat << " " << err.first << "," << err.second << " H " << h << " dec " << dec;
                    EXPECT_NEAR(e.alt * uy - e.az * ux, 0, 1e-9);
                }
    // At the meridian the drift is the AZ error, 6 h from it the ALT error: 10' of AZ drifts 2.6"/min at H = 0.
    const PolarError az = driftPolarError(-10 * 60 * kSidereal, 0, 41);
    EXPECT_NEAR(az.az, 10, 1e-9);
    EXPECT_NEAR(az.alt, 0, 1e-9);
    const PolarError alt = driftPolarError(-10 * 60 * kSidereal, 90, 41);
    EXPECT_NEAR(alt.alt, 10, 1e-9);
    EXPECT_NEAR(alt.az, 0, 1e-9);
}

TEST(GuideDrift, FitSlopeAndItsError)
{
    DriftFit f;
    double b = 0, sigma = 0;
    EXPECT_FALSE(f.slope(b, sigma));
    f.add(0, 1);
    f.add(0, 2);
    f.add(0, 3);
    EXPECT_FALSE(f.slope(b, sigma));  // no spread in t
    DriftFit g;
    for (int i = 0; i < 100; ++i)
        g.add(i * 3.0, 4 + 0.02 * i * 3.0 + ((i % 2) ? 0.5 : -0.5));
    ASSERT_TRUE(g.slope(b, sigma));
    EXPECT_NEAR(b, 0.02, 0.001);
    EXPECT_GT(sigma, 0);
    EXPECT_LT(sigma, 0.002);
}

TEST(GuideDrift, NudgeCappedPerNudgeAndByWhatIsLeft)
{
    PolarError m = driftNudgeCap({3, 4}, 2, 20);
    EXPECT_NEAR(m.alt, 1.2, 1e-9);
    EXPECT_NEAR(m.az, 1.6, 1e-9);
    m = driftNudgeCap({3, 4}, 2, 0.5);
    EXPECT_NEAR(std::hypot(m.alt, m.az), 0.5, 1e-9);
    m = driftNudgeCap({1, -1}, 2, 20);  // under the cap: as it is
    EXPECT_NEAR(m.alt, 1, 1e-9);
    EXPECT_NEAR(m.az, -1, 1e-9);
    m = driftNudgeCap({3, 4}, 2, -1);  // nothing left
    EXPECT_EQ(m.alt, 0);
    EXPECT_EQ(m.az, 0);
    m = driftNudgeCap({std::nan(""), 1}, 2, 20);
    EXPECT_EQ(m.alt, 0);
    EXPECT_EQ(m.az, 0);
}

// Guiding cancels the drift, yet the fit sees it (offset minus the pulses sent): at the meridian a star falling south
// at 0.0219"/s is a 5' AZ error; the nudge is capped at 2', only between frames (never with a pulse settling: frames
// with one pending do not count, so none is pending once it is due), and frames during it do not count.
TEST(GuideDrift, GuidedDriftMakesANudgeDueBetweenFramesOnly)
{
    const GuideCal cal = calOf(30, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.5f);
    s.backlashMs       = 200;
    Guider g;
    g.cal            = cal;
    g.cal.backlashMs = 200;
    g.arcsecPerPx    = 1.4f;
    g.polarFix       = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    EXPECT_STREQ(g.driftState(), "collecting");
    uint32_t t = runToDue(g, s, 0, 400, 2000);
    ASSERT_TRUE(g.nudgeDue()) << g.lastRate();
    EXPECT_STREQ(g.driftState(), "due");
    EXPECT_NEAR(g.lastRate(), -5 * 60 * kSidereal, 0.1 * 5 * 60 * kSidereal);
    EXPECT_GE(t, cfg::kGuideDriftWindowMs);
    EXPECT_LT(std::hypot(s.px(t), s.py(t)), 2.5f);  // it was guided all along
    DriftNudge n{};
    EXPECT_FALSE(g.takeNudge(0, n));  // before the last pulse and its settle ended
    // Further frames ask no pulse while the nudge is due (the star still drifts: it would).
    GuidePulse p;
    uint32_t id;
    for (int i = 0; i < 3; ++i, t += 2000)
    {
        g.onFrame(GuideFrame{true, s.px(t + 2000), s.py(t + 2000), 10, 10, t, t + 2000});
        EXPECT_FALSE(g.ask(p, id));
    }
    t += 2500;
    ASSERT_TRUE(g.takeNudge(t, n));
    EXPECT_NEAR(n.cap, 2, 1e-9);
    EXPECT_NEAR(g.nightUsed(), 2, 1e-9);
    EXPECT_FALSE(g.takeNudge(t, n));  // once
    double ha     = 99;
    PolarError m = atMeridian(n, t, 41, ha);
    EXPECT_NEAR(ha, 0, 1e-6);
    EXPECT_NEAR(m.az, 2, 0.01);  // too far right: the axis turns left by the capped 2'
    EXPECT_NEAR(m.alt, 0, 1e-6);
    EXPECT_STREQ(g.driftState(), "nudging");
    const float lastDx = g.lastDx();
    g.onFrame(GuideFrame{true, 150, 150, 10, 10, t, t + 2000});  // the move shows: ignored
    EXPECT_FLOAT_EQ(g.lastDx(), lastDx);
    EXPECT_FALSE(g.ask(p, id));
    g.nudgeEnd(nullptr, true, m, ha);
    EXPECT_EQ(g.nudges(), 1);
    EXPECT_EQ(g.state(), GuideState::Guiding);
    EXPECT_STREQ(g.driftState(), "collecting");
    EXPECT_EQ(g.fit().n, 0);  // a new window

    // The 2' move shifted the field by up to ~85 px at 1.4"/px: here 60 px across and 40 px along DEC. The guider keeps
    // guiding and re-centres with ordinary pulses; the next window starts only once the star is back near the reference.
    s.x += 60;
    s.y -= 40;
    int frames = 0;
    for (; frames < 40 && std::hypot(s.px(t), s.py(t)) > cfg::kGuideJumpPx / 2; ++frames)
    {
        t = run(g, s, t, 1, 2000);
        ASSERT_EQ(g.state(), GuideState::Guiding) << frames;
        if (std::hypot(s.px(t), s.py(t)) > cfg::kGuideJumpPx)
        {
            EXPECT_EQ(g.fit().n, 0) << frames;  // no samples while re-centring
        }
    }
    EXPECT_LT(frames, 30);  // 2 s frames, pulses of at most cfg::kGuideMaxMs
    t = run(g, s, t, 20, 2000);
    EXPECT_GE(g.fit().n, 8);  // samples again (frames a pulse overlapped do not count)
    EXPECT_LT(std::hypot(s.px(t), s.py(t)), 2.5f);
    std::printf("re-centred after a 72 px nudge shift in %d frames of 2 s\n", frames);
}

// A sparse field: one matched star. The shifted star after a nudge (and each re-centring step, over kGuideJumpPx) is
// still accepted: guiding goes on.
TEST(GuideDrift, SparseFieldKeepsGuidingAfterANudge)
{
    const GuideCal cal = calOf(-40, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    DriftNudge n{};
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    double ha = 0;
    g.nudgeEnd(nullptr, true, atMeridian(n, t, 41, ha), ha);
    s.x -= 50;
    s.y += 30;
    int frames = 0;
    for (; frames < 40 && std::hypot(s.px(t), s.py(t)) > 2; ++frames)
    {
        t = run(g, s, t, 1, 2000, true, 1);  // one star matched
        ASSERT_EQ(g.state(), GuideState::Guiding) << frames;
    }
    EXPECT_LT(frames, 30);
    // Back in place: the jump rule holds again for a lone star (a 30 px jump is a false match).
    t = run(g, s, t, 5, 2000, true, 1);
    g.onFrame(GuideFrame{true, s.px(t) + 30, s.py(t), 1, 1, t, t + 2000});
    EXPECT_EQ(g.state(), GuideState::Lost);
}

// After a nudge in a sparse field, a detection that does not move with the mount (a hot cluster, glow) must never be
// guided on: the first frame is taken, the next one is not where the pulse should have put it, and guiding ends "lost"
// within the bound instead of pulsing the mount away.
TEST(GuideDrift, AStillDetectionAfterANudgeEndsLost)
{
    const GuideCal cal = calOf(20, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    DriftNudge n{};
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    double ha = 0;
    g.nudgeEnd(nullptr, true, atMeridian(n, t, 41, ha), ha);
    int frames  = 0;
    int pulses  = 0;
    for (; frames < 40 && g.running(); ++frames, t += 2000)
    {
        g.onFrame(GuideFrame{true, 60, -45, 1, 1, t, t + 2000});  // where it is, whatever the pulses do
        GuidePulse p;
        uint32_t id;
        if (g.ask(p, id))
        {
            ++pulses;
            g.sent(id, t + 2020);
        }
    }
    EXPECT_EQ(g.state(), GuideState::Failed);
    EXPECT_STREQ(g.error(), "lost");
    EXPECT_LE(frames, cfg::kGuideRecentreFrames);
    EXPECT_LE(pulses, 1);  // one pulse from the first frame, then nothing more
}

// The bound: even a detection the guider keeps accepting (3 matches: no prediction check) that never comes back near the
// reference ends "lost" after cfg::kGuideRecentreFrames frames.
TEST(GuideDrift, RecentringEndsAfterItsFrameBound)
{
    const GuideCal cal = calOf(20, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    DriftNudge n{};
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    double ha = 0;
    g.nudgeEnd(nullptr, true, atMeridian(n, t, 41, ha), ha);
    int frames = 0;
    for (; frames < 100 && g.running(); ++frames, t += 2000)
    {
        g.onFrame(GuideFrame{true, 60, -45, 3, 3, t, t + 2000});
        GuidePulse p;
        uint32_t id;
        if (g.ask(p, id))
            g.sent(id, t + 2020);
    }
    EXPECT_STREQ(g.error(), "lost");
    EXPECT_GE(frames, cfg::kGuideRecentreFrames / 2);  // pulse frames do not count, the rest do
    EXPECT_LE(frames, 2 * cfg::kGuideRecentreFrames + 2);
}

// A nudge timeout stops guiding with "nudge"; the solve task's own end ("stopped") comes later and keeps it.
TEST(GuideDrift, ALaterNudgeEndKeepsTheTimeoutError)
{
    const GuideCal cal = calOf(20, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    DriftNudge n{};
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    g.stop("nudge");
    g.nudgeEnd("stopped", true, {}, 0);
    EXPECT_STREQ(g.error(), "nudge");
    EXPECT_FALSE(g.nudging());
}

// At 0.5"/px 2' would shift the field 240 px, beyond kGuideMaxPx (a false match): the nudge is capped to half of it.
TEST(GuideDrift, FineImageScaleCapsTheNudge)
{
    const GuideCal cal = calOf(10, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 10 * 60 * kSidereal, 0.5f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 0.5f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    DriftNudge n{};
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    EXPECT_NEAR(n.cap, 0.5 * cfg::kGuideMaxPx * 0.5 / 60, 1e-6);  // 0.83'
    double ha = 0;
    const PolarError m = atMeridian(n, t, 41, ha);
    EXPECT_LE(std::hypot(m.alt, m.az) * 60 / 0.5, 0.5 * cfg::kGuideMaxPx + 1e-6);
}

// Session frames of 30 s: a 5 min window holds only ~10 frames, so it keeps collecting until it has 20.
TEST(GuideDrift, LongSessionFramesStillMakeAWindow)
{
    const GuideCal cal = calOf(30, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.05f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Session));
    const uint32_t t = runToDue(g, s, 0, 60, 30000);
    ASSERT_TRUE(g.nudgeDue()) << g.fit().n;
    EXPECT_GE(t, cfg::kGuideDriftMinSamples * 30000u);
    EXPECT_NEAR(g.lastRate(), -5 * 60 * kSidereal, 0.15 * 5 * 60 * kSidereal);
}

// A nudge that made the drift worse (a wrong motor sign, ALT direction or pier side): the next window shows a larger
// drift the same way and the correction turns off for the run; guiding goes on.
TEST(GuideDrift, ANudgeThatMadeItWorseTurnsTheCorrectionOff)
{
    const GuideCal cal = calOf(30, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    DriftNudge n{};
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    double ha = 0;
    g.nudgeEnd(nullptr, true, atMeridian(n, t, 41, ha), ha);
    redrift(s, driftSim(cal, 7 * 60 * kSidereal, 1.4f, 0.5f), t);  // the axis went the wrong way: 7' now
    t = runToDue(g, s, t, 400, 2000);
    EXPECT_FALSE(g.nudgeDue());
    EXPECT_STREQ(g.driftState(), "diverging");
    EXPECT_EQ(g.state(), GuideState::Guiding);

    Guider ok;  // a nudge that helped: the next window drifts less, the next nudge follows
    ok.cal         = cal;
    ok.arcsecPerPx = 1.4f;
    ok.polarFix    = true;
    s              = driftSim(cal, 5 * 60 * kSidereal, 1.4f, 0.5f);
    t              = 0;
    ASSERT_TRUE(ok.start(GuideSource::Loop));
    ASSERT_TRUE(guideToNudge(ok, s, t, n));
    ok.nudgeEnd(nullptr, true, atMeridian(n, t, 41, ha), ha);
    redrift(s, driftSim(cal, 3 * 60 * kSidereal, 1.4f, 0.5f), t);
    t = runToDue(ok, s, t, 400, 2000);
    EXPECT_TRUE(ok.nudgeDue());
}

TEST(GuideDrift, SwitchedOffWhileDueNeverHoldsThePulses)
{
    const GuideCal cal = calOf(30, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 10 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = runToDue(g, s, 0, 400, 2000);
    ASSERT_TRUE(g.nudgeDue());
    g.polarFix = false;  // the user turns it off before the camera took it
    t          = run(g, s, t, 60, 2000);
    EXPECT_FALSE(g.nudgeDue());
    DriftNudge n{};
    EXPECT_FALSE(g.takeNudge(t + 5000, n));
    EXPECT_LT(std::hypot(s.px(t), s.py(t)), 2.5f);  // still guided
    EXPECT_STREQ(g.driftState(), "off");
}

TEST(GuideDrift, NoNudgeWhenOffCalibratingOrLost)
{
    const GuideCal cal = calOf(-60, 5.4f, 5.4f);
    {
        Sim s = driftSim(cal, 20 * 60 * kSidereal, 1.4f, 0.5f);
        Guider g;
        g.cal         = cal;
        g.arcsecPerPx = 1.4f;
        ASSERT_TRUE(g.start(GuideSource::Loop));
        runToDue(g, s, 0, 400, 2000);
        EXPECT_FALSE(g.nudgeDue());
        EXPECT_STREQ(g.driftState(), "off");
    }
    // Lost: the due nudge is not taken while the star is lost.
    Sim s = driftSim(cal, 20 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = runToDue(g, s, 0, 400, 2000);
    ASSERT_TRUE(g.nudgeDue());
    g.onFrame(GuideFrame{false, 0, 0, 0, 0, t, t + 2000});
    ASSERT_EQ(g.state(), GuideState::Lost);
    DriftNudge n{};
    EXPECT_FALSE(g.takeNudge(t + 9000, n));
    g.stop(nullptr);  // any stop drops a due nudge
    EXPECT_FALSE(g.nudgeDue());
    EXPECT_STREQ(g.driftState(), "idle");
    ASSERT_TRUE(g.calibrate());
    EXPECT_STREQ(g.driftState(), "idle");
    EXPECT_FALSE(g.takeNudge(t + 9000, n));
}

// 2' per nudge, 20' per Link boot: the total outlives a guiding restart; a nudge that moved nothing is refunded;
// nomotor / noclock / nosite / altazlimit turn the correction off (guiding goes on); any other failure ends guiding (the move may
// have happened: it stays counted).
TEST(GuideDrift, NightTotalAndNudgeEnds)
{
    const GuideCal cal = calOf(15, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 30 * 60 * kSidereal, 1.4f, 0.5f);  // 30': every nudge is capped
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    uint32_t t    = 0;
    DriftNudge n{};
    double ha = 0;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    g.nudgeEnd(nullptr, false, {}, 0);  // the solve task was busy: never went
    EXPECT_NEAR(g.nightUsed(), 0, 1e-9);
    EXPECT_EQ(g.nudges(), 0);
    for (int k = 0; k < 10; ++k)
    {
        if (k == 4)  // a new guiding run the same night
        {
            g.stop(nullptr);
            ASSERT_TRUE(g.start(GuideSource::Loop));
        }
        ASSERT_TRUE(guideToNudge(g, s, t, n)) << k;
        const PolarError m = atMeridian(n, t, 41, ha);
        EXPECT_NEAR(std::hypot(m.alt, m.az), 2, 1e-6);
        g.nudgeEnd(nullptr, true, m, ha);
        // The sky drift does not change in this sim (the move is not simulated): skip the check of each nudge.
        g.stop(nullptr);
        ASSERT_TRUE(g.start(GuideSource::Loop));
    }
    EXPECT_NEAR(g.nightUsed(), 20, 1e-6);
    EXPECT_EQ(g.nudges(), 10);
    EXPECT_FALSE(guideToNudge(g, s, t, n));  // spent
    EXPECT_STREQ(g.driftState(), "budget");
    EXPECT_EQ(g.state(), GuideState::Guiding);

    for (const char *off : {"nomotor", "noclock", "nosite", "altazlimit"})
    {
        s = driftSim(cal, 30 * 60 * kSidereal, 1.4f, 0.5f);  // a fresh sky for each guider
        Guider o;
        o.cal         = cal;
        o.arcsecPerPx = 1.4f;
        o.polarFix    = true;
        t             = 0;
        ASSERT_TRUE(o.start(GuideSource::Loop));
        ASSERT_TRUE(guideToNudge(o, s, t, n));
        o.nudgeEnd(off, false, {}, 0);
        EXPECT_NEAR(o.nightUsed(), 0, 1e-9);
        EXPECT_STREQ(o.driftState(), off);
        EXPECT_EQ(o.state(), GuideState::Guiding);
        EXPECT_FALSE(guideToNudge(o, s, t, n));
    }

    s = driftSim(cal, 30 * 60 * kSidereal, 1.4f, 0.5f);
    Guider f;  // an LCD STOP during the move (or a timeout): guiding ends with it, the move stays counted
    f.cal         = cal;
    f.arcsecPerPx = 1.4f;
    f.polarFix    = true;
    t             = 0;
    ASSERT_TRUE(f.start(GuideSource::Loop));
    ASSERT_TRUE(guideToNudge(f, s, t, n));
    f.nudgeEnd("stopped", true, atMeridian(n, t, 41, ha), ha);
    EXPECT_EQ(f.state(), GuideState::Failed);
    EXPECT_STREQ(f.error(), "stopped");
    EXPECT_NEAR(f.nightUsed(), 2, 1e-6);
    Guider r = f;  // refused before anything went ("moved", "notracking"): refunded, guiding ends
    r.nudgeEnd("moved", false, {}, 0);
}

// The hour angle at the window's middle from the Drive's LST and RA read later: back-dated at the sidereal rate.
TEST(GuideDrift, HourAngleFromTheDrive)
{
    const DriftNudge n{-5 * 60 * kSidereal, 2, 100000};
    double ha = 0;
    // 10 min after the window's middle the LST is 2.507 deg further on.
    PolarError m = driftNudge(n, 30 + 360.98564736629 / 86400.0 * 600, 0, 700000, 41, ha);
    EXPECT_NEAR(ha, 30, 1e-6);  // LST - RA, west positive
    EXPECT_NEAR(std::hypot(m.alt, m.az), 2, 1e-9);
    EXPECT_GT(m.alt, 0);  // west of the meridian a southward drift is partly ALT (too high)
    driftNudge(n, 350, 10, 100000, 41, ha);
    EXPECT_NEAR(ha, -20, 1e-9);  // wrapped to -180..180
    driftNudge(n, 10, 200, 100000, -33, ha);
    EXPECT_NEAR(ha, 170, 1e-9);
}

TEST(GuideDrift, ParsePostAndStatus)
{
    const auto p = [](const char *b) { return parseGuidePost(b, std::strlen(b)); };
    GuideRequest r = p("{\"polarFix\":true}");
    ASSERT_EQ(r.op, GuideOp::Set);
    EXPECT_TRUE(r.hasPolarFix);
    EXPECT_TRUE(r.polarFix);
    for (const char *bad : {"{\"start\":true,\"polarFix\":true}", "{\"polarFix\":1}"})
        EXPECT_EQ(p(bad).op, GuideOp::Bad) << bad;

    Guider g;
    char body[2048];
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body)));
    EXPECT_NE(std::strstr(body, "\"polarFix\":false}"), nullptr) << body;
    EXPECT_NE(std::strstr(body, "\"drift\":{\"state\":\"off\",\"samples\":0,\"windowS\":0,"), nullptr) << body;
    EXPECT_NE(std::strstr(body, "\"used\":0.0,\"lastAlt\":0.00,"), nullptr) << body;
}
