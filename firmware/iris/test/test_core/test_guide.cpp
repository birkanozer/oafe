#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/Guide.hpp"
#include "core/ReplyShape.hpp"
#include "core/Session.hpp"
#include "core/Solve.hpp"

using namespace iris;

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

TEST(GuideTest, CalibrationMeasuresBacklashPastTheStep)
{
    // 7 s of DEC play, more than one 5 s step: the longer first South still comes out of it. The frames follow each
    // pulse by its length plus 3 s, so the long step takes longer and drifts more; the frame times take that off.
    EXPECT_EQ(guideCalPulse(4).decMs, -cfg::kGuideCalSouthMs);
    EXPECT_EQ(guideCalPulse(5).decMs, -cfg::kGuideCalMs);
    EXPECT_LE(cfg::kGuideCalSouthMs, kGuidePulseMax);
    const GuideCal want = calOf(-60, 4.8f, 5.1f);
    Sim s{want.raX, want.raY, want.decX, want.decY};
    s.backlashMs = 7000;
    s.driftX     = 0.25f;
    s.driftY     = 0.3f;
    float pos[kGuideCalSteps + 1][2];
    uint32_t tm[kGuideCalSteps + 1];
    uint32_t t = 1000;
    pos[0][0] = s.px(t), pos[0][1] = s.py(t);
    tm[0]     = t;
    for (int i = 0; i < kGuideCalSteps; ++i)
    {
        const GuidePulse p = guideCalPulse(i);
        s.pulse(p);
        t += static_cast<uint32_t>(std::abs(p.raMs) + std::abs(p.decMs)) + 3000;
        pos[i + 1][0] = s.px(t);
        pos[i + 1][1] = s.py(t);
        tm[i + 1]     = t;
    }
    GuideCal c{};
    ASSERT_EQ(guideCalibrate(pos, cfg::kGuideCalMs, c, tm), nullptr);
    EXPECT_NEAR(guideRateDec(c), 5.1, 0.05);
    EXPECT_NEAR(c.backlashMs, 7000, 20);
    // Without the times (equal steps assumed) the long step's extra drift would bias it.
    GuideCal e{};
    ASSERT_EQ(guideCalibrate(pos, cfg::kGuideCalMs, e), nullptr);
    EXPECT_GT(std::fabs(e.backlashMs - 7000), 100);
    // More play than the long step: its ceiling.
    Sim big{want.raX, want.raY, want.decX, want.decY};
    big.backlashMs = 12000;
    for (int i = 0; i < kGuideCalSteps; ++i)
    {
        big.pulse(guideCalPulse(i));
        pos[i + 1][0] = big.x;
        pos[i + 1][1] = big.y;
    }
    pos[0][0] = pos[0][1] = 0;
    ASSERT_EQ(guideCalibrate(pos, cfg::kGuideCalMs, c), nullptr);
    EXPECT_FLOAT_EQ(c.backlashMs, static_cast<float>(cfg::kGuideCalSouthMs));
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

TEST(GuideTest, CommandClasses)
{
    // Every motion command class: stop (waits for tracking on again), pause (resumes after the settle), none.
    const auto c = [](const char *s) { return guideCmdOf(s, std::strlen(s)); };
    EXPECT_EQ(c(":Q#"), GuideCmd::Stop);
    EXPECT_EQ(c(":Qq#"), GuideCmd::Stop);  // any other :Q spelling: conservative
    EXPECT_EQ(c(":Qa#"), GuideCmd::Pause);  // the directional stops end a jog and leave tracking on (Motus quit handlers)
    EXPECT_EQ(c(":Qe#"), GuideCmd::Pause);
    EXPECT_EQ(c(":Qw#"), GuideCmd::Pause);
    EXPECT_EQ(c(":Qn#"), GuideCmd::Pause);
    EXPECT_EQ(c(":Qs#"), GuideCmd::Pause);
    EXPECT_EQ(c(":MT0#"), GuideCmd::TrackOff);
    EXPECT_EQ(c(":MT1#"), GuideCmd::TrackOn);
    EXPECT_EQ(c(":hP#"), GuideCmd::Park);
    EXPECT_EQ(c(":hF#"), GuideCmd::Home);
    EXPECT_EQ(c(":MHRR#"), GuideCmd::Home);
    EXPECT_EQ(c(":MHDU#"), GuideCmd::Home);
    // Pause: GoTo, jogs, manual slew, step moves, move by angle, AZ/ALT, hold runs, drift alignment
    for (const char *m : {":MS#", ":Mn#", ":Ms#", ":Me#", ":Mw#", ":XSM1#", ":XSX0.5#", ":XSY-1#", ":MXr100#",
                          ":MXd-50#", ":MAZ+1.0#", ":MAL-0.5#", ":MAAH#", ":XCM0,5,1#", ":XCM4,-60,3#", ":XKS3#", ":XCR2+1#",
                          ":XD#", ":MSe#"})
        EXPECT_EQ(c(m), GuideCmd::Pause) << m;
    // None: guide pulses, the focuser, reads, sets, the silent hold-run stop, a zero speed
    for (const char *m : {":Mgw0100#", ":MGn0100#", ":F+#", ":FM100#", ":XCM3,500,2#", ":XCI0#", ":XSQ2#", ":XKR#", ":XKB#", ":GX#",
                          ":Sr12:00:00#", ":XSX0#", ":XLH#", ":CM#", ":XU#", ":GR#"})
        EXPECT_EQ(c(m), GuideCmd::None) << m;
    EXPECT_STREQ(guideCmdError(GuideCmd::Stop), "stopped");
    EXPECT_STREQ(guideCmdError(GuideCmd::TrackOff), "tracking");
    EXPECT_STREQ(guideCmdError(GuideCmd::Pause), "moved");
    EXPECT_STREQ(guideCmdError(GuideCmd::Park), "moved");
    EXPECT_STREQ(guideCmdError(GuideCmd::Home), "moved");
    EXPECT_EQ(guideCmdError(GuideCmd::None), nullptr);
    EXPECT_EQ(guideCmdError(GuideCmd::TrackOn), nullptr);
}

TEST(GuideTest, MountFromXu)
{
    const auto m = [](const char *s) { return guideXuMount(s, std::strlen(s)); };
    EXPECT_EQ(m("1,1,1,0,0,0,0,00000,11000,0,0,0#"), XuMount::Tracking);
    EXPECT_EQ(m("0,1,1,0,0,0,0,00000,11000,0,0,0#"), XuMount::Idle);
    EXPECT_EQ(m("2,1,1,1,0,0,0,00000,11110,1,45296,-163800#"), XuMount::Moving);
    EXPECT_EQ(m("3,1#"), XuMount::Moving);
    EXPECT_EQ(m("4,1#"), XuMount::Moving);
    EXPECT_EQ(m("5,1#"), XuMount::Moving);
    EXPECT_EQ(m("6,1#"), XuMount::Idle);
    EXPECT_EQ(m("7,1#"), XuMount::Idle);
    EXPECT_EQ(m("#"), XuMount::Unknown);
    // :XU# field 21: a move started from Motus's LCD, also in the start latch while the state still shows tracking
    EXPECT_EQ(m("1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,1#"), XuMount::Lcd);
    EXPECT_EQ(m("2,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,1#"), XuMount::Lcd);
    EXPECT_EQ(m("1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,0#"), XuMount::Tracking);
    EXPECT_EQ(m("1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123#"), XuMount::Tracking);  // an older Motus
    EXPECT_EQ(m("1,1,1,1,0,0,0,00000,11111,1,0,0,0,0,00000,1,0,12,7,123,0,9#"), XuMount::Tracking);  // field 22 alone is not a move
    EXPECT_EQ(m(""), XuMount::Unknown);
    EXPECT_EQ(guideXuMount(nullptr, 0), XuMount::Unknown);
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
    ASSERT_TRUE(g.start(GuideSource::Loop));  // the loop: no origin (a session run measures from its first frame)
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
    EXPECT_FLOAT_EQ(g.historyPeriodS(), 20.0f);  // the two counted frames ended at 10 s and 30 s
    char body[2048];
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body)));
    EXPECT_NE(std::strstr(body, "\"period\":20.0,"), nullptr) << body;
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
    EXPECT_NE(std::strstr(body, "\"period\":0.0,"), nullptr);  // no samples yet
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
    // Segments (a dither between them): each its own offset, one slope; the steps between them add nothing.
    DriftFit c;
    for (int i = 0; i < 100; ++i)
    {
        if (i && i % 7 == 0)
            c.cut();
        c.add(i * 3.0, 4 + 0.02 * i * 3.0 + 15.0 * (i / 7) + ((i % 2) ? 0.5 : -0.5));  // a 15 step every 7 samples
    }
    ASSERT_TRUE(c.slope(b, sigma));
    EXPECT_NEAR(b, 0.02, 0.002);
    EXPECT_EQ(c.n, 100);
    c.cut();
    c.cut();  // an empty segment counts nothing
    double b2 = 0, s2 = 0;
    ASSERT_TRUE(c.slope(b2, s2));
    EXPECT_DOUBLE_EQ(b2, b);
    // One sample per segment: no slope to see.
    DriftFit d;
    for (int i = 0; i < 5; ++i)
    {
        d.add(i, i);
        d.cut();
    }
    EXPECT_FALSE(d.slope(b, sigma));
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

// 2' per nudge, 20' per Iris boot: the total outlives a guiding restart; a nudge that moved nothing is refunded;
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

// The hour angle at the window's middle from Motus's LST and RA read later: back-dated at the sidereal rate.
TEST(GuideDrift, HourAngleFromMotus)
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

// ---------------------------------------------------------------- v0.21: frames before a start, the session origin
TEST(GuideTest, FramesThatBeganBeforeTheStartDoNotCount)
{
    const GuideCal truth = calOf(0, 5, 5);
    Guider g;
    g.cal       = truth;
    g.set.minPx = 0;
    ASSERT_TRUE(g.start(GuideSource::Loop, 5000));
    g.onFrame(GuideFrame{true, 20, 0, 10, 10, 4000, 6000});  // exposed across the start (during the settle)
    EXPECT_FALSE(g.hasLast());
    GuidePulse p;
    uint32_t id;
    EXPECT_FALSE(g.ask(p, id));
    g.onFrame(GuideFrame{true, 2, 0, 10, 10, 5000, 7000});  // began at the start: counts
    EXPECT_TRUE(g.hasLast());
}

TEST(GuideTest, SessionRunStartedAfterAMoveDoesNotPullBack)
{
    // The session's reference is frame 1; a nudge moved the field 30 px since. A run started then guides from where the
    // field is now: no pulse back to the session's start.
    const GuideCal truth = calOf(0, 5, 5);
    Guider g;
    g.cal       = truth;
    g.set.minPx = 0;
    ASSERT_TRUE(g.start(GuideSource::Session, 1000));
    uint32_t t = 1000;
    for (int i = 0; i < 5; ++i, t += 10000)
    {
        g.onFrame(GuideFrame{true, 30, -12, 10, 10, t, t + 10000});
        GuidePulse p;
        uint32_t id;
        EXPECT_FALSE(g.ask(p, id)) << i;  // still: nothing to correct
        EXPECT_EQ(g.state(), GuideState::Guiding);
    }
    // A real drift from there is corrected (the origin is only the first frame's offset).
    g.onFrame(GuideFrame{true, 34, -12, 10, 10, t, t + 10000});
    GuidePulse p;
    uint32_t id;
    ASSERT_TRUE(g.ask(p, id));
    EXPECT_LT(p.raMs, 0);  // the star went +x (the West direction): an East pulse brings it back
    // The loop source keeps its own rule (the loop re-references at each start): no origin there.
    Guider l;
    l.cal       = truth;
    l.set.minPx = 0;
    ASSERT_TRUE(l.start(GuideSource::Loop));
    l.onFrame(GuideFrame{true, 4, 0, 10, 10, 0, 1000});
    EXPECT_TRUE(l.ask(p, id));
}

// ---------------------------------------------------------------- v0.22: recalibrate hint from a plate solve
namespace
{
// The frame direction of sky east (degrees, x right, y down) in core/Solve's model: the image's up at PA rot, normal
// parity east left of north (rot 0: east at 180), mirrored east right (rot 0: east at 0).
float eastAngle(double rot, int par)
{
    return static_cast<float>(par > 0 ? rot - 180 : -rot);
}
}  // namespace

TEST(GuideRotation, ZeroForTheCalibratedCameraAndTheTurnOtherwise)
{
    for (const double dec : {-40.0, 5.0, 58.0})
        for (const int par : {1, -1})
            for (const double rot : {0.0, 33.0, 181.5, 300.0})
            {
                const RaDec c{83.8, dec};
                // A West pulse moves the star along sky east (or west: Motus's sign) on this frame.
                const GuideCal east = calOf(eastAngle(rot, par), 5, 5);
                EXPECT_NEAR(guideRotation(east, c, rot, 1.42, par), 0, 0.05) << dec << " " << par << " " << rot;
                const GuideCal west = calOf(eastAngle(rot, par) + 180, 5, 5);
                EXPECT_NEAR(std::fabs(guideRotation(west, c, rot, 1.42, par)), 180, 0.05);
                // The camera turned by 20 degrees since the calibration: the solve's rot moves, the stored axis does not.
                EXPECT_NEAR(std::fabs(guideRotation(east, c, rot + 20, 1.42, par)), 20, 0.05);
            }
    EXPECT_FALSE(guideAngleKnown(guideRotation(GuideCal{}, {10, 10}, 0, 1.4, 1)));  // no calibration
    EXPECT_FALSE(guideAngleKnown(guideRotation(calOf(0, 5, 5), {10, 10}, 0, 0, 1)));  // no scale
    // Near the pole (Align's solves): nothing measured, so neither a hint nor a baseline.
    EXPECT_FALSE(guideAngleKnown(guideRotation(calOf(eastAngle(0, 1), 5, 5), {10, 75}, 0, 1.42, 1)));
    EXPECT_FALSE(guideAngleKnown(guideRotation(calOf(eastAngle(0, 1), 5, 5), {10, -61}, 0, 1.42, 1)));
    float base = kGuideAngleNone;
    EXPECT_FALSE(guideRotated(guideRotation(calOf(40, 5, 5), {10, 80}, 0, 1.42, 1), base));
    EXPECT_FALSE(guideAngleKnown(base));
}

TEST(GuideRotation, FirstSolveSetsTheBaselineLaterOnesCompare)
{
    float base = kGuideAngleNone;
    EXPECT_FALSE(guideRotated(kGuideAngleNone, base));  // nothing measured: nothing said
    EXPECT_FALSE(guideAngleKnown(base));
    // First solve: within 10 degrees of the axis either way: fine, the baseline.
    EXPECT_FALSE(guideRotated(-177, base));
    EXPECT_FLOAT_EQ(base, -177);
    EXPECT_FALSE(guideRotated(178, base));   // 5 degrees on, across the wrap
    EXPECT_TRUE(guideRotated(-160, base));   // 17 on
    EXPECT_TRUE(guideRotated(3, base));      // upside down (a pier flip): the full circle counts now
    // A first solve off the axis: the hint, and no baseline from it.
    base = kGuideAngleNone;
    EXPECT_TRUE(guideRotated(25, base));
    EXPECT_FALSE(guideAngleKnown(base));
    EXPECT_TRUE(guideRotated(-115, base));  // 65 off 180
    EXPECT_FALSE(guideRotated(4, base));
    EXPECT_FLOAT_EQ(base, 4);
    EXPECT_FALSE(guideRotated(13.5, base));
    EXPECT_TRUE(guideRotated(14.5, base));
}

// ---------------------------------------------------------------- v0.22: dithering between session frames
TEST(GuideDither, PatternSpreadsInsideTheSquare)
{
    const float a = cfg::kGuideDitherPx;
    float px[16][2];
    for (int n = 1; n <= 16; ++n)
    {
        guideDitherOffset(n, px[n - 1][0], px[n - 1][1]);
        EXPECT_LE(std::fabs(px[n - 1][0]), a) << n;
        EXPECT_LE(std::fabs(px[n - 1][1]), a) << n;
        for (int m = 1; m < n; ++m)  // never the same place twice
            EXPECT_GT(std::hypot(px[n - 1][0] - px[m - 1][0], px[n - 1][1] - px[m - 1][1]), 0.5f) << n << " " << m;
    }
    // Halton (2, 3): the first points are fixed, so a session text can be checked by hand.
    EXPECT_NEAR(px[0][0], 0, 1e-5);
    EXPECT_NEAR(px[0][1], -a / 3, 1e-5);
    EXPECT_NEAR(px[1][0], -a / 2, 1e-5);
    EXPECT_NEAR(px[1][1], a / 3, 1e-5);
    // Each quadrant gets some of the first 8.
    int q[4] = {};
    for (int n = 0; n < 8; ++n)
        ++q[(px[n][0] >= 0 ? 1 : 0) + (px[n][1] >= 0 ? 2 : 0)];
    for (int k = 0; k < 4; ++k)
        EXPECT_GE(q[k], 1) << k;
    float x, y;
    guideDitherOffset(0, x, y);  // none
    EXPECT_FLOAT_EQ(x, 0);
    EXPECT_FLOAT_EQ(y, 0);
}

namespace
{
// A guided session: frames of 10 s, the guider started at t = 0, `n` frames run (the star still). Returns the time.
uint32_t sessionGuided(Guider &g, Sim &s, int n)
{
    g.set.minPx = 0;
    EXPECT_TRUE(g.start(GuideSource::Session, 0));
    return run(g, s, 0, n, 10000);
}
}  // namespace

TEST(GuideDither, MovesTheSetpointWithTheNextFramesPulse)
{
    const GuideCal truth = calOf(20, 5, 4);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    Guider g;
    g.cal = truth;
    uint32_t t = sessionGuided(g, s, 3);
    EXPECT_FALSE(g.dithering(t));
    // Asked with frame 3: that frame's pulse carries the move to the first point.
    ASSERT_TRUE(g.ditherNext(1));
    EXPECT_TRUE(g.dithering(t));  // waits for its frame
    float tx, ty;
    guideDitherOffset(1, tx, ty);
    const uint32_t end = t + 10000;
    g.onFrame(GuideFrame{true, s.px(end), s.py(end), 10, 10, t, end});
    t = end;
    GuidePulse p;
    uint32_t id;
    ASSERT_TRUE(g.ask(p, id));
    EXPECT_TRUE(g.dithering(t));
    s.pulse(p);
    g.sent(id, t + 20);
    EXPECT_NEAR(s.x, tx, 0.05f * cfg::kGuideDitherPx);  // the star went to the dither point (ms rounding only)
    EXPECT_NEAR(s.y, ty, 0.05f * cfg::kGuideDitherPx);
    EXPECT_EQ(g.dithers(), 1);
    // Busy through the pulse and the settle after it, then done.
    const int longest = std::max(std::abs(p.raMs), std::abs(p.decMs));
    EXPECT_TRUE(g.dithering(t + 20 + longest + cfg::kGuideSettleMs + cfg::kGuideDitherSettleMs - 1));
    EXPECT_FALSE(g.dithering(t + 20 + longest + cfg::kGuideSettleMs + cfg::kGuideDitherSettleMs + 1));
    // The guider holds the star there: later frames ask nothing back toward the old place, and the graph shows no jump.
    t = run(g, s, t + 20 + longest + 3000, 4, 10000);
    EXPECT_NEAR(s.x, tx, 0.1f * cfg::kGuideDitherPx);
    EXPECT_NEAR(s.y, ty, 0.1f * cfg::kGuideDitherPx);
    EXPECT_EQ(g.state(), GuideState::Guiding);
    for (int i = 0; i < g.historyCount(); ++i)
    {
        float ra, dec;
        g.history(i, ra, dec);
        EXPECT_LT(std::hypot(ra, dec), 1.0f) << i;
    }
    // The next point moves from there (by the difference, not from the origin again).
    float t2x, t2y;
    guideDitherOffset(2, t2x, t2y);
    ASSERT_TRUE(g.ditherNext(2));
    t = run(g, s, t, 1, 10000);
    EXPECT_NEAR(s.x, t2x, 0.1f * cfg::kGuideDitherPx);
    EXPECT_NEAR(s.y, t2y, 0.1f * cfg::kGuideDitherPx);
    EXPECT_EQ(g.dithers(), 2);
}

TEST(GuideDither, DecTakeUpOnAReversalAndRaOnlyWithOneDecDirection)
{
    const GuideCal truth = calOf(0, 5, 5);  // RA along +x, DEC along +y
    Guider g;
    g.cal            = truth;
    g.cal.backlashMs = 300;
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    uint32_t t = sessionGuided(g, s, 2);
    // Point 1 is (0, -A/3): a South move. Point 2 (-A/2, +A/3): North, a reversal: the take-up comes on top.
    ASSERT_TRUE(g.ditherNext(1));
    const uint32_t e1 = t + 10000;
    g.onFrame(GuideFrame{true, s.px(e1), s.py(e1), 10, 10, t, e1});
    GuidePulse p;
    uint32_t id;
    ASSERT_TRUE(g.ask(p, id));
    EXPECT_LT(p.decMs, 0);
    s.pulse(p);
    g.sent(id, e1 + 20);
    t = e1 + 20 + 10000;
    ASSERT_TRUE(g.ditherNext(2));
    const uint32_t e2 = t + 10000;
    g.onFrame(GuideFrame{true, s.px(e2), s.py(e2), 10, 10, t, e2});
    ASSERT_TRUE(g.ask(p, id));
    const float dy = 2 * cfg::kGuideDitherPx / 3;  // from -A/3 to +A/3
    EXPECT_NEAR(p.decMs, dy / (5.0f / 1000) + 300, 3);
    g.sent(id, e2 + 20);
    // North only: the dither moves RA alone (a DEC move the guider could not hold).
    Guider n;
    n.cal         = truth;
    n.set.decMode = DecMode::North;
    Sim s2{truth.raX, truth.raY, truth.decX, truth.decY};
    t = sessionGuided(n, s2, 2);
    ASSERT_TRUE(n.ditherNext(2));
    t = run(n, s2, t, 1, 10000);
    EXPECT_NEAR(s2.x, -cfg::kGuideDitherPx / 2, 0.05f * cfg::kGuideDitherPx);
    EXPECT_NEAR(s2.y, 0, 0.01f);
    t = run(n, s2, t + 5000, 3, 10000);
    EXPECT_NEAR(s2.y, 0, 0.01f);  // and asks for no South afterwards
    EXPECT_EQ(n.state(), GuideState::Guiding);
}

TEST(GuideDither, OnlyWhileGuidingTheSessionAndDroppedWithAnUnusableFrame)
{
    const GuideCal truth = calOf(0, 5, 5);
    Guider g;
    g.cal = truth;
    EXPECT_FALSE(g.ditherNext(1));  // idle
    ASSERT_TRUE(g.start(GuideSource::Loop, 0));
    EXPECT_FALSE(g.ditherNext(1));  // the loop source: no session frames
    g.stop(nullptr);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    uint32_t t = sessionGuided(g, s, 2);
    // A frame with no match: the dither is dropped, nothing waits for it.
    ASSERT_TRUE(g.ditherNext(1));
    g.onFrame(GuideFrame{false, 0, 0, 0, 0, t, t + 10000});
    t += 10000;
    EXPECT_FALSE(g.dithering(t));
    EXPECT_EQ(g.dithers(), 0);
    GuidePulse p;
    uint32_t id;
    EXPECT_FALSE(g.ask(p, id));
    // Asked, then the run stops (a STOP, a pause): nothing waits either.
    t = run(g, s, t, 1, 10000);
    ASSERT_TRUE(g.ditherNext(2));
    g.stop(nullptr);
    EXPECT_FALSE(g.dithering(t));
    // A refused pulse ends the run: done.
    t = sessionGuided(g, s, 1);
    ASSERT_TRUE(g.ditherNext(3));
    const uint32_t e = t + 10000;
    g.onFrame(GuideFrame{true, s.px(e), s.py(e), 10, 10, t, e});
    ASSERT_TRUE(g.ask(p, id));
    g.refused(id, "notracking");
    EXPECT_FALSE(g.dithering(e + 100));
    // Calibrating: no.
    Guider c;
    ASSERT_TRUE(c.calibrate());
    EXPECT_FALSE(c.ditherNext(1));
}

TEST(GuideDither, AShortMoveIsTheNewReferenceNotAJump)
{
    // DEC play of 2 s and no take-up yet (the run's first DEC pulse): the first dither's South move is eaten. In a sparse
    // field (2 matches) the jump rule would refuse a star that sits off the planned point; the measured reference
    // keeps guiding, and the guider never chases the planned point.
    const GuideCal truth = calOf(0, 5, 5);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    s.backlashMs = 2000;
    Guider g;
    g.cal            = truth;
    g.cal.backlashMs = 2000;  // calibrated: later reversals get the take-up
    g.set.minPx      = 0;
    ASSERT_TRUE(g.start(GuideSource::Session, 0));
    uint32_t t = run(g, s, 0, 2, 10000, true, 2);
    ASSERT_TRUE(g.ditherNext(1));  // (0, -A/3): South, all of it inside the play
    t = run(g, s, t, 1, 10000, true, 2) + 3000;
    EXPECT_EQ(g.dithers(), 1);
    EXPECT_NEAR(s.y, 0, 0.01f);  // nothing moved
    for (int i = 0; i < 8; ++i)
    {
        const float y = s.y;
        t = run(g, s, t, 1, 10000, true, 2);
        EXPECT_EQ(g.state(), GuideState::Guiding) << i;
        EXPECT_NEAR(s.y, y, 0.01f) << i;  // no pulse toward the planned point
    }
    // The next point moves from where the star is (the measured step, here none).
    float t2x, t2y;
    guideDitherOffset(2, t2x, t2y);
    ASSERT_TRUE(g.ditherNext(2));
    run(g, s, t, 1, 10000, true, 2);
    EXPECT_NEAR(s.x, t2x, 0.05f * cfg::kGuideDitherPx);
    EXPECT_NEAR(s.y, t2y, 0.05f * cfg::kGuideDitherPx);  // North now, the play taken up first
}

TEST(GuideDither, AFarSparseDetectionAfterADitherIsNotTheReference)
{
    // Sparse field (2 matches): after the dither a detection 60 px off (well inside kGuideMaxPx, far past the planned
    // step) is a false match: not taken as the reference; the next frame near the step is.
    const GuideCal truth = calOf(0, 5, 5);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    Guider g;
    g.cal       = truth;
    g.set.minPx = 0;
    ASSERT_TRUE(g.start(GuideSource::Session, 0));
    uint32_t t = run(g, s, 0, 2, 10000, true, 2);
    ASSERT_TRUE(g.ditherNext(2));  // (-A/2, +A/3): about 7 px
    t = run(g, s, t, 1, 10000, true, 2) + 3000;
    const float sx = s.x, sy = s.y;
    g.onFrame(GuideFrame{true, sx + 60, sy, 2, 2, t, t + 10000});  // the false match
    t += 10000;
    EXPECT_EQ(g.state(), GuideState::Lost);
    GuidePulse p;
    uint32_t id;
    EXPECT_FALSE(g.ask(p, id));  // nothing chased
    g.onFrame(GuideFrame{true, sx, sy, 2, 2, t, t + 10000});  // the real star, at the step: the reference
    t += 10000;
    EXPECT_EQ(g.state(), GuideState::Guiding);
    EXPECT_FALSE(g.ask(p, id));  // on the reference: nothing to correct
    // From there it guides as usual: a drift of 1 px is corrected (no jump from the old reference's last offset).
    g.onFrame(GuideFrame{true, sx + 1, sy, 2, 2, t, t + 10000});
    EXPECT_EQ(g.state(), GuideState::Guiding);
    ASSERT_TRUE(g.ask(p, id));
    EXPECT_LT(p.raMs, 0);
}

TEST(GuideDither, DriftRateKeepsAcrossDithers)
{
    // A DEC drift guided out, the same with dithers after every 3rd frame and DEC play: the drift fit's rate is the same
    // (each dither starts a new segment of the fit, so its step, short or not, adds nothing).
    const GuideCal truth = calOf(0, 5, 5);
    double rate[2] = {};
    for (int dither = 0; dither < 2; ++dither)
    {
        Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
        s.driftY     = 0.05f;
        s.backlashMs = dither ? 900 : 0;
        Guider g;
        g.cal            = truth;
        g.cal.backlashMs = s.backlashMs;  // calibrated: the corrections' reversals are taken up, the run's first is not
        g.polarFix       = true;
        g.set.minPx      = 0;
        ASSERT_TRUE(g.start(GuideSource::Session, 0));
        uint32_t t = 0;
        for (int k = 1; k <= 40; ++k)
        {
            if (dither && k % 3 == 0)
                (void)g.ditherNext(k / 3);  // refused once the fit makes a nudge due
            t = run(g, s, t, 1, 10000) + 3000;
        }
        ASSERT_NE(g.lastRate(), 0) << dither;
        EXPECT_GE(g.dithers(), dither ? 6 : 0);
        rate[dither] = g.lastRate();
    }
    EXPECT_NEAR(rate[1], rate[0], 0.1 * std::fabs(rate[0]));
}

TEST(GuideDither, StaysOutOfThePolarDriftFit)
{
    // A still star, dithers every frame: the drift fit sees no DEC rate (the moves cancel against the setpoint).
    const GuideCal truth = calOf(0, 5, 5);
    Guider g;
    g.cal      = truth;
    g.polarFix = true;
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    uint32_t t = sessionGuided(g, s, 1);
    for (int k = 1; k <= 40; ++k)
    {
        ASSERT_TRUE(g.ditherNext(k)) << k;
        t = run(g, s, t, 1, 10000) + 3000;
    }
    EXPECT_EQ(g.dithers(), 40);
    EXPECT_FALSE(g.nudgeDue());
    EXPECT_NEAR(g.lastRate(), 0, 0.01);
}

// ---------------------------------------------------------------- v0.21: one calibration per camera position
TEST(GuidePos, RescaleAtUseAndTheTooFarRule)
{
    GuidePosCal p{calOf(30, 10, 8), 1.5f, 1765000000};
    p.cal.backlashMs = 400;
    // 1.8"/px: each pixel covers more sky, so the star moves fewer pixels per ms: rates x 1.5 / 1.8.
    GuideCal c = guideCalAt(p, 1.8);
    ASSERT_TRUE(c.valid);
    EXPECT_NEAR(guideRateRa(c), 10 * 1.5 / 1.8, 1e-4);
    EXPECT_NEAR(guideRateDec(c), 8 * 1.5 / 1.8, 1e-4);
    EXPECT_NEAR(guideAngle(c), 30, 1e-3);
    EXPECT_FLOAT_EQ(c.backlashMs, 400);
    c = guideCalAt(p, 1.2);  // finer: more pixels per ms
    EXPECT_NEAR(guideRateRa(c), 10 * 1.5 / 1.2, 1e-4);
    c = guideCalAt(p, 1.5);
    EXPECT_NEAR(c.raX, p.cal.raX, 1e-9);
    // 30 % or more apart (the solve's offer rule): missing, a new calibration is needed.
    EXPECT_FALSE(guideCalAt(p, 1.5 * 1.3).valid);
    EXPECT_FALSE(guideCalAt(p, 1.5 * 0.7).valid);
    EXPECT_FALSE(guideCalAt(p, 7.9).valid);
    EXPECT_TRUE(guideCalAt(p, 1.5 * 1.29).valid);
    // A scale not known (made with no optics, or none now): as stored.
    c = guideCalAt(p, 0);
    ASSERT_TRUE(c.valid);
    EXPECT_NEAR(c.raX, p.cal.raX, 1e-9);
    GuidePosCal u = p;
    u.scale       = 0;
    EXPECT_NEAR(guideCalAt(u, 3.0).raX, p.cal.raX, 1e-9);
    // None: none.
    EXPECT_FALSE(guideCalAt(GuidePosCal{}, 1.5).valid);
}

TEST(GuidePos, RaRatesFollowCosDec)
{
    const auto cosd = [](double d) { return std::cos(d * 3.14159265358979 / 180); };
    GuidePosCal p{calOf(30, 10, 8), 1.5f, 1765000000};
    p.cal.backlashMs = 400;
    // Made on the equator, used at DEC +45: an RA pulse moves the star cos 45 times as far; DEC, angle, backlash stay.
    GuideCal c = guideCalAt(p, 1.5, 0, 45);
    ASSERT_TRUE(c.valid);
    EXPECT_NEAR(guideRateRa(c), 10 * cosd(45), 1e-4);
    EXPECT_NEAR(guideRateDec(c), 8, 1e-4);
    EXPECT_NEAR(guideAngle(c), 30, 1e-3);
    EXPECT_FLOAT_EQ(c.backlashMs, 400);
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, 0, -45)), guideRateRa(c), 1e-5);  // the southern sky alike
    // With the scale rescale too: both factors.
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.8, 0, 45)), 10 * 1.5 / 1.8 * cosd(45), 1e-4);
    // Made at +50, used at +20: faster (cos 20 / cos 50).
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, 50, 20)), 10 * cosd(20) / cosd(50), 1e-3);
    // Past cfg::kGuideDecCompMaxDeg (60) both sides count as 60: near the pole the RA rate never drops toward 0 (the
    // pulses would grow without bound); made at 70 and used at 85 is as stored.
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, 0, 85)), 10 * 0.5, 1e-4);
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, 0, 90)), 10 * 0.5, 1e-4);
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, 70, 85)), 10, 1e-4);
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, 70, 0)), 10 * 2, 1e-3);
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, -75, 60)), 10, 1e-4);
    // A DEC not known either side (a calibration from v0.21, no :GD# reply): today's numbers, never an assumed 0.
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, kGuideAngleNone, 45)), 10, 1e-4);
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5)), 10, 1e-4);
    EXPECT_NEAR(guideRateRa(guideCalAt(p, 1.5, 0, kGuideAngleNone)), 10, 1e-4);
    // The too-far scale rule still wins.
    EXPECT_FALSE(guideCalAt(p, 1.5 * 1.3, 0, 45).valid);
}

TEST(GuidePos, MetaBelongsToItsCalibrationAndAGde2StoreHasNone)
{
    GuideStore st{};
    st.pos[kGuidePosEyepiece] = GuidePosCal{calOf(10, 5, 5), 1.4f, 1765000000};
    st.pos[kGuidePosFinder]   = GuidePosCal{calOf(80, 0.6f, 0.55f), 7.8f, 1765001000};
    // A GDE2 store alone (v0.21, or no meta written yet): every DEC and baseline unknown, keyed to today's calibrations.
    for (const GuideMeta &m : {guideMetaLoad(nullptr, 0, st), guideMetaLoad("xx", 2, st)})
        for (int i = 0; i < 2; ++i)
        {
            EXPECT_FALSE(guideAngleKnown(m.pos[i].dec)) << i;
            EXPECT_FALSE(guideAngleKnown(m.pos[i].rot)) << i;
            EXPECT_EQ(m.pos[i].utc, st.pos[i].utc);
            EXPECT_FLOAT_EQ(m.pos[i].raX, st.pos[i].cal.raX);
        }
    EXPECT_NEAR(guideCalAt(st.pos[0], 1.4, guideMetaLoad(nullptr, 0, st).pos[0].dec, 50).raX, st.pos[0].cal.raX, 1e-9);
    // Written with its calibrations: read back.
    GuideMeta w{};
    w.pos[0]     = guideMetaOf(st.pos[0], 12.5);
    w.pos[0].rot = -3;
    w.pos[1]     = guideMetaOf(st.pos[1], kGuideAngleNone);
    GuideMeta r  = guideMetaLoad(&w, sizeof(w), st);
    EXPECT_FLOAT_EQ(r.pos[0].dec, 12.5f);
    EXPECT_FLOAT_EQ(r.pos[0].rot, -3);
    EXPECT_FALSE(guideAngleKnown(r.pos[1].dec));
    // The eyepiece recalibrated since (a v0.21 Iris after a downgrade writes "guide" only): its entry is stale, unknown.
    GuideStore again = st;
    again.pos[0]     = GuidePosCal{calOf(14, 5, 5), 1.4f, 1765009000};
    r                = guideMetaLoad(&w, sizeof(w), again);
    EXPECT_FALSE(guideAngleKnown(r.pos[0].dec));
    EXPECT_FALSE(guideAngleKnown(r.pos[0].rot));
    EXPECT_EQ(r.pos[0].utc, 1765009000u);
    again.pos[0].utc = st.pos[0].utc;  // same date, another rate: stale too
    EXPECT_FALSE(guideAngleKnown(guideMetaLoad(&w, sizeof(w), again).pos[0].dec));
    // Another magic or size: unknown.
    w.magic = 0x12345678;
    EXPECT_FALSE(guideAngleKnown(guideMetaLoad(&w, sizeof(w), st).pos[0].dec));
    EXPECT_FALSE(guideAngleKnown(guideMetaLoad(&w, sizeof(w) - 1, st).pos[0].dec));
    // No calibration at a position: nothing known there.
    st.pos[1] = GuidePosCal{};
    w.magic   = kGuideMetaMagic;
    EXPECT_FALSE(guideAngleKnown(guideMetaLoad(&w, sizeof(w), st).pos[1].dec));
}

TEST(GuidePos, StoreMigratesTheSingleCalibrationToTheEyepiece)
{
    GuideStoreV1 v{};
    v.magic       = kGuideStoreV1;
    v.cal         = calOf(12, 3.1f, 2.9f);
    v.cal.backlashMs = 250;
    v.set.aggrRa  = 0.4f;
    v.set.maxMs   = 1500;
    v.set.decMode = DecMode::North;
    GuideStore s{};
    ASSERT_EQ(guideStoreLoad(&v, sizeof(v), 1.45, s), GuideLoad::Migrated);
    EXPECT_EQ(s.magic, kGuideStoreV2);
    const GuideCal &m = s.pos[kGuidePosEyepiece].cal;
    EXPECT_TRUE(m.valid);
    EXPECT_FLOAT_EQ(m.raX, v.cal.raX);
    EXPECT_FLOAT_EQ(m.raY, v.cal.raY);
    EXPECT_FLOAT_EQ(m.decX, v.cal.decX);
    EXPECT_FLOAT_EQ(m.decY, v.cal.decY);
    EXPECT_FLOAT_EQ(m.backlashMs, 250);
    EXPECT_FLOAT_EQ(s.pos[kGuidePosEyepiece].scale, 1.45f);  // the optics at the upgrade's boot: still usable there
    EXPECT_EQ(s.pos[kGuidePosEyepiece].utc, 0u);
    EXPECT_TRUE(guideCalAt(s.pos[kGuidePosEyepiece], 1.45).valid);
    EXPECT_FALSE(s.pos[kGuidePosFinder].cal.valid);
    EXPECT_FLOAT_EQ(s.set.aggrRa, 0.4f);
    EXPECT_EQ(s.set.maxMs, 1500);
    EXPECT_EQ(s.set.decMode, DecMode::North);
    EXPECT_TRUE(s.prefs.autoOn);
    EXPECT_TRUE(s.prefs.centreGoto);
    EXPECT_EQ(s.prefs.settleS, cfg::kGuideAutoSettleS);
    // No calibration in the old record: no scale either.
    v.cal = GuideCal{};
    ASSERT_EQ(guideStoreLoad(&v, sizeof(v), 1.45, s), GuideLoad::Migrated);
    EXPECT_FALSE(s.pos[kGuidePosEyepiece].cal.valid);
    EXPECT_FLOAT_EQ(s.pos[kGuidePosEyepiece].scale, 0);
}

TEST(GuidePos, StoreCurrentAndBroken)
{
    GuideStore w{};
    w.pos[kGuidePosFinder] = GuidePosCal{calOf(80, 0.6f, 0.55f), 7.8f, 1765000000};
    w.prefs.settleS        = 9;
    w.prefs.autoOn         = false;
    GuideStore r{};
    ASSERT_EQ(guideStoreLoad(&w, sizeof(w), 1.0, r), GuideLoad::Current);
    EXPECT_EQ(std::memcmp(&r, &w, sizeof(r)), 0);
    // Prefs out of range: their defaults, the calibrations kept.
    w.prefs.settleS = 0;
    ASSERT_EQ(guideStoreLoad(&w, sizeof(w), 1.0, r), GuideLoad::Current);
    EXPECT_EQ(r.prefs.settleS, cfg::kGuideAutoSettleS);
    EXPECT_TRUE(r.prefs.autoOn);
    EXPECT_TRUE(r.pos[kGuidePosFinder].cal.valid);
    // A loop gain stored before the sensor's x8 cap: the cap, the other prefs kept.
    w.prefs.settleS = 9;
    w.prefs.loopGain = 16;
    ASSERT_EQ(guideStoreLoad(&w, sizeof(w), 1.0, r), GuideLoad::Current);
    EXPECT_EQ(r.prefs.loopGain, iris::kSessionGainMax);
    EXPECT_EQ(r.prefs.settleS, 9);
    EXPECT_FALSE(r.prefs.autoOn);
    // Wrong size or magic: nothing, the defaults.
    EXPECT_EQ(guideStoreLoad(&w, sizeof(w) - 1, 1.0, r), GuideLoad::None);
    EXPECT_EQ(r.magic, kGuideStoreV2);
    EXPECT_FALSE(r.pos[kGuidePosFinder].cal.valid);
    EXPECT_EQ(r.prefs.settleS, cfg::kGuideAutoSettleS);
    EXPECT_FLOAT_EQ(r.set.aggrRa, cfg::kGuideAggrRa);
    w.magic = 0x12345678;
    EXPECT_EQ(guideStoreLoad(&w, sizeof(w), 1.0, r), GuideLoad::None);
    GuideStoreV1 v{};
    v.magic = kGuideStoreV2;  // a V2 magic on a V1 size
    EXPECT_EQ(guideStoreLoad(&v, sizeof(v), 1.0, r), GuideLoad::None);
    EXPECT_EQ(guideStoreLoad(nullptr, 0, 1.0, r), GuideLoad::None);
    EXPECT_TRUE(guidePrefsValid(GuidePrefs{}));
}

// ---------------------------------------------------------------- v0.21: automatic guiding (GuideAuto)
namespace
{
constexpr uint32_t kSettle = 5000;

GuideAutoIn eyepieceIn()
{
    GuideAutoIn in{};
    in.on      = true;
    in.camera  = true;
    in.cal     = true;
    in.session = true;
    return in;
}

// A supervisor that already guides: the mount tracked at 100 ms and the settle time passed.
GuideAuto guidingAuto(const GuideAutoIn &in, uint32_t &t)
{
    GuideAuto a;
    a.mount(XuMount::Tracking, 100, 150, false);
    t = 150 + kSettle;
    EXPECT_TRUE(a.decide(in, t, kSettle));
    EXPECT_EQ(a.state(), GuideAutoState::Guiding);
    return a;
}

std::string said(const GuideAuto &a)
{
    const std::string r = a.reason();
    return std::string(guideAutoName(a.state())) + (r.empty() ? "" : ":" + r);
}
}  // namespace

TEST(GuideAuto, BootWaitsForTheMountThenSettles)
{
    GuideAuto a;
    const GuideAutoIn in = eyepieceIn();
    EXPECT_FALSE(a.decide(in, 0, kSettle));
    EXPECT_EQ(said(a), "waiting:nomount");
    a.mount(XuMount::Tracking, 100, 150, false);
    EXPECT_FALSE(a.decide(in, 150, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_FALSE(a.decide(in, 150 + kSettle - 1, kSettle));
    EXPECT_TRUE(a.decide(in, 150 + kSettle, kSettle));
    EXPECT_EQ(said(a), "guiding");
}

TEST(GuideAuto, MovePausesThenSettlesThenResumes)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.command(GuideCmd::Pause, 10000);  // a GoTo
    EXPECT_FALSE(a.decide(in, 10000, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, 9990, 10100, false);  // the poll in flight at the GoTo: still says Tracking
    EXPECT_FALSE(a.decide(in, 10100, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, 10000, 10200, false);  // sent in the same ms: does not count either
    EXPECT_EQ(a.decide(in, 10200, kSettle), false);
    a.mount(XuMount::Moving, 11000, 11100, false);
    EXPECT_FALSE(a.decide(in, 11100, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, 30000, 30100, false);  // arrived, tracking
    EXPECT_FALSE(a.decide(in, 30100, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_FALSE(a.decide(in, 30100 + kSettle - 1, kSettle));
    EXPECT_TRUE(a.decide(in, 30100 + kSettle, kSettle));
    EXPECT_EQ(said(a), "guiding");
}

TEST(GuideAuto, AMoveWhileSettlingStartsItAgain)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.command(GuideCmd::Pause, 10000);
    a.mount(XuMount::Tracking, 11000, 11100, false);
    EXPECT_FALSE(a.decide(in, 12000, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    a.command(GuideCmd::Pause, 13000);  // a nudge (hold to repeat)
    EXPECT_FALSE(a.decide(in, 11100 + kSettle, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, 14000, 14100, false);
    EXPECT_FALSE(a.decide(in, 14100 + kSettle - 1, kSettle));
    EXPECT_TRUE(a.decide(in, 14100 + kSettle, kSettle));
    // An :XU# that shows a move while settling: the same.
    a.command(GuideCmd::Pause, 20000);
    a.mount(XuMount::Tracking, 21000, 21100, false);
    a.mount(XuMount::Moving, 22000, 22100, false);
    EXPECT_FALSE(a.decide(in, 21100 + kSettle, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
}

TEST(GuideAuto, TheLcdsMovesShowOnlyInXu)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.mount(XuMount::Moving, 10000, 10100, false);  // an LCD GoTo or Adjust step
    EXPECT_FALSE(a.decide(in, 10100, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, 11000, 11100, false);
    EXPECT_FALSE(a.decide(in, 11100, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_TRUE(a.decide(in, 11100 + kSettle, kSettle));
}

// Motus's LCD moves the mount while the guider's own nudge runs (nudging), or a whole LCD step falls between two polls
// (main.cpp hands Lcd for a changed :XU# field 22 count though lcd was never read as 1): guiding pauses and resumes after
// the settle time, never Failed.
TEST(GuideAuto, AnLcdMoveDuringANudgePausesAndResumes)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.mount(XuMount::Lcd, 10000, 10100, true);  // nudging: Lcd still sets the Pause (Moving would be ignored)
    a.failed("lcd");                            // the nudge ended "lcd" (the guide task may still report it)
    EXPECT_FALSE(a.decide(in, 10100, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, 11000, 11100, false);
    EXPECT_FALSE(a.decide(in, 11100, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_TRUE(a.decide(in, 11100 + kSettle, kSettle));
    EXPECT_EQ(said(a), "guiding");
    a.mount(XuMount::Moving, 20000, 20100, true);  // the guider's own move while nudging: still ignored
    EXPECT_TRUE(a.decide(in, 20100, kSettle));
}

// A nudge that ends "lcd" does not end the run (the pause does): the run stays Guiding for the guide task to pause it.
TEST(GuideDrift, ANudgeEndedByTheLcdKeepsTheRun)
{
    const GuideCal cal = calOf(20, 5.4f, 5.4f);
    Sim s              = driftSim(cal, 30 * 60 * kSidereal, 1.4f, 0.5f);
    Guider g;
    g.cal         = cal;
    g.arcsecPerPx = 1.4f;
    g.polarFix    = true;
    ASSERT_TRUE(g.start(GuideSource::Loop));
    uint32_t t = 0;
    DriftNudge n{};
    ASSERT_TRUE(guideToNudge(g, s, t, n));
    g.nudgeEnd("lcd", false, {}, 0);
    EXPECT_EQ(g.state(), GuideState::Guiding);
    EXPECT_EQ(g.error(), nullptr);
    EXPECT_NEAR(g.nightUsed(), 0, 1e-9);  // refunded
}

TEST(GuideAuto, StopWaitsUntilTrackingIsOnAgain)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.command(GuideCmd::Stop, 10000);
    EXPECT_FALSE(a.decide(in, 10000, kSettle));
    EXPECT_EQ(said(a), "waiting:stop");
    a.mount(XuMount::Tracking, 11000, 11100, false);  // a STOP that left tracking on: it still waits
    EXPECT_FALSE(a.decide(in, 11100 + 10 * kSettle, kSettle));
    EXPECT_EQ(said(a), "waiting:stop");
    a.mount(XuMount::Idle, 60000, 60100, false);  // :Q# stopped tracking
    EXPECT_FALSE(a.decide(in, 60100, kSettle));
    EXPECT_EQ(said(a), "waiting:stop");
    a.mount(XuMount::Tracking, 90000, 90100, false);  // tracking on again (the phone, the LCD)
    EXPECT_FALSE(a.decide(in, 90100, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_FALSE(a.decide(in, 90100 + kSettle - 1, kSettle));
    EXPECT_TRUE(a.decide(in, 90100 + kSettle, kSettle));
}

TEST(GuideAuto, ClientTrackingOnEndsAStopWait)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.command(GuideCmd::Stop, 10000);
    a.command(GuideCmd::TrackOn, 12000);  // :MT1#
    a.mount(XuMount::Tracking, 11000, 12100, false);  // its poll went out before the :MT1#: not yet
    EXPECT_FALSE(a.decide(in, 12100, kSettle));
    EXPECT_EQ(said(a), "waiting:stop");
    a.mount(XuMount::Tracking, 13000, 13100, false);
    EXPECT_FALSE(a.decide(in, 13100, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_TRUE(a.decide(in, 13100 + kSettle, kSettle));
    // A :MT1# with nothing to end changes nothing.
    a.command(GuideCmd::TrackOn, 20000);
    EXPECT_TRUE(a.decide(in, 20000, kSettle));
}

TEST(GuideAuto, ParkHomeAndTrackingOffAreStops)
{
    const GuideAutoIn in = eyepieceIn();
    for (const auto &c : {std::make_pair(GuideCmd::TrackOff, "waiting:tracking-off"), std::make_pair(GuideCmd::Park, "waiting:park"),
                          std::make_pair(GuideCmd::Home, "waiting:home")})
    {
        uint32_t t;
        GuideAuto a = guidingAuto(in, t);
        a.command(c.first, 10000);
        EXPECT_FALSE(a.decide(in, 10000, kSettle));
        EXPECT_EQ(said(a), c.second);
        a.mount(XuMount::Moving, 11000, 11100, false);  // going home: not tracking
        EXPECT_FALSE(a.decide(in, 11100, kSettle));
        EXPECT_EQ(said(a), c.second);
        a.mount(XuMount::Tracking, 40000, 40100, false);  // Motus tracks again on arrival
        EXPECT_FALSE(a.decide(in, 40100, kSettle));
        EXPECT_EQ(said(a), "paused:settling");
        EXPECT_TRUE(a.decide(in, 40100 + kSettle, kSettle));
    }
    // A move while waiting does not end the wait.
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.command(GuideCmd::TrackOff, 10000);
    a.command(GuideCmd::Pause, 11000);
    EXPECT_FALSE(a.decide(in, 11000, kSettle));
    EXPECT_EQ(said(a), "waiting:tracking-off");
}

TEST(GuideAuto, TheLcdsStopAndALostReply)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.mount(XuMount::Idle, 10000, 10100, false);  // the LCD's STOP: tracking off
    EXPECT_FALSE(a.decide(in, 10100, kSettle));
    EXPECT_EQ(said(a), "waiting:tracking-off");
    a.mount(XuMount::Tracking, 20000, 20100, false);
    EXPECT_FALSE(a.decide(in, 20100, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_TRUE(a.decide(in, 20100 + kSettle, kSettle));
    a.mount(XuMount::Unknown, 30000, 33000, false);  // no reply: nothing known
    EXPECT_FALSE(a.decide(in, 33000, kSettle));
    EXPECT_EQ(said(a), "waiting:nomount");
    a.mount(XuMount::Tracking, 34000, 34100, false);
    EXPECT_FALSE(a.decide(in, 34100, kSettle));
    EXPECT_TRUE(a.decide(in, 34100 + kSettle, kSettle));
}

TEST(GuideAuto, OwnPolarNudgeIsNotAMove)
{
    const GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.mount(XuMount::Moving, 10000, 10100, true);  // ALT/AZ jogging for the nudge
    EXPECT_TRUE(a.decide(in, 10100, kSettle));
    EXPECT_EQ(said(a), "guiding");
    a.mount(XuMount::Idle, 11000, 11100, true);  // but tracking off during it is a real stop
    EXPECT_FALSE(a.decide(in, 11100, kSettle));
    EXPECT_EQ(said(a), "waiting:tracking-off");
}

TEST(GuideAuto, NeedsThePositionsCalibration)
{
    GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    in.cal = false;
    EXPECT_FALSE(a.decide(in, t, kSettle));
    EXPECT_EQ(said(a), "nocal");
    in.calStale = true;
    EXPECT_FALSE(a.decide(in, t, kSettle));
    EXPECT_EQ(said(a), "nocal:scale");
    in.cal      = true;
    in.calStale = false;
    EXPECT_TRUE(a.decide(in, t, kSettle));
}

TEST(GuideAuto, EyepieceGuidesDuringSessionsOnly)
{
    GuideAutoIn in = eyepieceIn();
    in.session     = false;
    uint32_t t;
    GuideAuto a;
    a.mount(XuMount::Tracking, 100, 150, false);
    t = 150 + kSettle;
    EXPECT_FALSE(a.decide(in, t, kSettle));
    EXPECT_EQ(said(a), "nosession");
    in.session = true;  // a session starts
    EXPECT_TRUE(a.decide(in, t + 1, kSettle));
    in.session = false;  // it ends
    EXPECT_FALSE(a.decide(in, t + 2, kSettle));
    EXPECT_EQ(said(a), "nosession");
}

TEST(GuideAuto, FinderGuidesWhenTrackingAndYieldsToLive)
{
    GuideAutoIn in = eyepieceIn();
    in.finder      = true;
    in.session     = false;  // no session needed at the finder
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    in.live = true;
    EXPECT_FALSE(a.decide(in, t + 1, kSettle));
    EXPECT_EQ(said(a), "live");
    in.live = false;  // Live ended: the loop comes back after the settle time
    EXPECT_FALSE(a.decide(in, t + 2, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_FALSE(a.decide(in, t + 2 + kSettle - 1, kSettle));
    EXPECT_TRUE(a.decide(in, t + 2 + kSettle, kSettle));
}

TEST(GuideAuto, ACameraJobPreemptsThenSettles)
{
    // A solve, capture, autofocus or update at the finder: paused:busy while it runs, then the settle time.
    GuideAutoIn in = eyepieceIn();
    in.finder      = true;
    in.session     = false;
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    in.busy = true;
    EXPECT_FALSE(a.decide(in, t + 1, kSettle));
    EXPECT_EQ(said(a), "paused:busy");
    EXPECT_FALSE(a.decide(in, t + 60000, kSettle));
    in.busy = false;  // the job ended
    EXPECT_FALSE(a.decide(in, t + 60001, kSettle));
    EXPECT_EQ(said(a), "paused:settling");
    EXPECT_FALSE(a.decide(in, t + 60001 + kSettle - 1, kSettle));
    EXPECT_TRUE(a.decide(in, t + 60001 + kSettle, kSettle));
    // A job that moved the mount (a solve's RA turn) shows as a move, and the settle runs from its end.
    in.busy = true;
    EXPECT_FALSE(a.decide(in, t + 70000, kSettle));
    a.mount(XuMount::Moving, t + 71000, t + 71100, false);
    EXPECT_FALSE(a.decide(in, t + 71100, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, t + 80000, t + 80100, false);
    EXPECT_FALSE(a.decide(in, t + 80100 + kSettle, kSettle));
    EXPECT_EQ(said(a), "paused:busy");  // settled, but the job still runs
    in.busy = false;
    EXPECT_FALSE(a.decide(in, t + 90000, kSettle));
    EXPECT_TRUE(a.decide(in, t + 90000 + kSettle, kSettle));
}

TEST(GuideAuto, NeverResumesAfterAJobWhileNotTracking)
{
    GuideAutoIn in = eyepieceIn();
    in.finder      = true;
    in.session     = false;
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    in.busy = true;
    EXPECT_FALSE(a.decide(in, t + 1, kSettle));
    a.mount(XuMount::Idle, t + 2000, t + 2100, false);  // tracking went off during the job
    in.busy = false;
    for (uint32_t k = 0; k < 10; ++k)
    {
        EXPECT_FALSE(a.decide(in, t + 3000 + k * kSettle, kSettle));
        EXPECT_EQ(said(a), "waiting:tracking-off");
    }
    a.mount(XuMount::Tracking, t + 100000, t + 100100, false);
    EXPECT_FALSE(a.decide(in, t + 100100, kSettle));
    EXPECT_TRUE(a.decide(in, t + 100100 + kSettle, kSettle));
    // Live ending while not tracking: the same.
    in.live = true;
    EXPECT_FALSE(a.decide(in, t + 200000, kSettle));
    a.mount(XuMount::Idle, t + 201000, t + 201100, false);
    in.live = false;
    EXPECT_FALSE(a.decide(in, t + 300000, kSettle));
    EXPECT_EQ(said(a), "waiting:tracking-off");
}

TEST(GuideAuto, SettingOffNeverGuides)
{
    GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    in.on = false;
    EXPECT_FALSE(a.decide(in, t + 1, kSettle));
    EXPECT_EQ(said(a), "off");
    a.command(GuideCmd::Stop, t + 2);
    EXPECT_FALSE(a.decide(in, t + 3, kSettle));
    EXPECT_EQ(said(a), "off");  // off wins over every other reason
    in.on = true;
    EXPECT_FALSE(a.decide(in, t + 4, kSettle));
    EXPECT_EQ(said(a), "waiting:stop");
}

TEST(GuideAuto, PrecedenceOfTheOtherReasons)
{
    GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    in.calibrating = true;
    EXPECT_FALSE(a.decide(in, t, kSettle));
    EXPECT_EQ(said(a), "calibrating");
    in.calibrating = false;
    in.camera      = false;
    in.cal         = false;
    EXPECT_FALSE(a.decide(in, t, kSettle));
    EXPECT_EQ(said(a), "nocamera");
    in.camera = true;
    EXPECT_FALSE(a.decide(in, t, kSettle));
    EXPECT_EQ(said(a), "nocal");
    in.cal = true;
    a.command(GuideCmd::Pause, t + 1);
    in.session = false;
    EXPECT_FALSE(a.decide(in, t + 1, kSettle));
    EXPECT_EQ(said(a), "paused:moving");  // a move shows over "no session"
}

TEST(GuideAuto, AFailedRunWaitsForTheNextInterruption)
{
    GuideAutoIn in = eyepieceIn();
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    a.failed("lost");
    EXPECT_FALSE(a.decide(in, t + 1, kSettle));
    EXPECT_EQ(said(a), "failed:lost");
    EXPECT_FALSE(a.decide(in, t + 100000, kSettle));  // never restarted by itself
    a.command(GuideCmd::Pause, t + 100001);
    EXPECT_FALSE(a.decide(in, t + 100001, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    a.mount(XuMount::Tracking, t + 101000, t + 101100, false);
    EXPECT_TRUE(a.decide(in, t + 101100 + kSettle, kSettle));
    // The session's end clears it too.
    a.failed("nostar");
    EXPECT_FALSE(a.decide(in, t + 200000, kSettle));
    in.session = false;
    EXPECT_FALSE(a.decide(in, t + 200001, kSettle));
    in.session = true;
    EXPECT_TRUE(a.decide(in, t + 200002, kSettle));
}

// ---------------------------------------------------------------- v0.21: API
TEST(GuidePos, ParsePostPrefsAndCalibrationTime)
{
    const auto p = [](const char *b) { return parseGuidePost(b, std::strlen(b)); };
    GuideRequest r = p("{\"auto\":false,\"settle\":8,\"centreGoto\":false,\"exp\":3.5,\"gain\":8}");
    ASSERT_EQ(r.op, GuideOp::Set);
    GuidePrefs pr{};
    guideApplyPrefs(r, pr);
    EXPECT_FALSE(pr.autoOn);
    EXPECT_EQ(pr.settleS, 8);
    EXPECT_FALSE(pr.centreGoto);
    EXPECT_FLOAT_EQ(pr.loopExp, 3.5f);
    EXPECT_EQ(pr.loopGain, 8);
    EXPECT_TRUE(guidePrefsValid(pr));
    r = p("{\"settle\":2}");
    ASSERT_EQ(r.op, GuideOp::Set);
    GuidePrefs q{};
    guideApplyPrefs(r, q);
    EXPECT_EQ(q.settleS, 2);
    EXPECT_TRUE(q.autoOn);  // untouched
    GuideSettings s{};
    guideApply(r, s);  // prefs only: the guide settings stay
    EXPECT_FLOAT_EQ(s.aggrRa, cfg::kGuideAggrRa);
    r = p("{\"calibrate\":true,\"time\":\"20261206T213000Z\"}");
    ASSERT_EQ(r.op, GuideOp::Calibrate);
    EXPECT_EQ(r.utc, 1796592600u);
    EXPECT_EQ(p("{\"calibrate\":true}").utc, 0u);
    for (const char *bad : {"{\"settle\":1}", "{\"settle\":121}", "{\"settle\":2.5}", "{\"auto\":1}",
                            "{\"centreGoto\":\"yes\"}", "{\"exp\":0.05}", "{\"gain\":17}", "{\"source\":\"loop\"}",
                            "{\"calibrate\":true,\"time\":\"20191231T235959Z\"}", "{\"calibrate\":true,\"time\":\"x\"}",
                            "{\"time\":\"20261206T213000Z\"}", "{\"stop\":true,\"auto\":true}",
                            "{\"start\":true,\"time\":\"20261206T213000Z\"}"})
        EXPECT_EQ(p(bad).op, GuideOp::Bad) << bad;
}

TEST(GuidePos, StatusJsonWithTheAutomaticState)
{
    Guider g;
    g.cal = calOf(10, 5.4f, 5.4f);
    GuideInfo info{};
    info.state            = GuideAutoState::Paused;
    info.reason           = "settling";
    info.finder           = true;
    info.cal[kGuidePosEyepiece] = GuidePosCal{calOf(12, 3, 3), 1.452f, 1796592600};
    info.meta[kGuidePosEyepiece].dec = 41.3f;
    info.cal[kGuidePosFinder]   = GuidePosCal{};
    info.prefs.settleS    = 7;
    info.rotated[kGuidePosEyepiece] = true;
    info.rotated[kGuidePosFinder]   = true;  // no calibration there: never
    char body[2048];
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body), &info)) << body;
    const std::string j = body;
    EXPECT_NE(j.find("\"auto\":{\"state\":\"paused\",\"reason\":\"settling\"},\"position\":\"finder\","
                     "\"cals\":{\"eyepiece\":{\"present\":true,\"date\":\"2026-12-06T21:30:00Z\",\"scale\":1.452,"
                     "\"dec\":41.3,\"rotated\":true},\"finder\":{\"present\":false,\"date\":\"\",\"scale\":0.000,\"dec\":null,"
                     "\"rotated\":false}}"),
              std::string::npos)
        << j;
    EXPECT_NE(j.find("\"polarFix\":false,\"exp\":2.0,\"gain\":8,\"auto\":true,\"settle\":7,\"centreGoto\":true}"),
              std::string::npos)
        << j;
    EXPECT_NE(j.find("\"state\":\"idle\""), std::string::npos) << j;  // the old page's keys stay
    EXPECT_NE(j.find("\"calibrated\":true"), std::string::npos) << j;
    // Without info: as before.
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body)));
    EXPECT_EQ(std::string(body).find("\"auto\":{"), std::string::npos);
    EXPECT_EQ(std::string(body).find("\"cals\""), std::string::npos);
}

TEST(GuidePos, StatusJsonFitsAFullHistoryWithTheAutomaticState)
{
    const GuideCal truth = calOf(10, 5.4f, 5.4f);
    Sim s{truth.raX, truth.raY, truth.decX, truth.decY};
    s.driftX = -2;
    s.driftY = 1.5f;
    Guider g;
    g.cal       = truth;
    g.set.minPx = 0;
    g.set.aggrRa = g.set.aggrDec = 0.123f;
    g.set.minPx = 9.99f;
    g.set.minPx = 0;
    ASSERT_TRUE(g.start(GuideSource::Session));
    g.polarFix = true;
    run(g, s, 0, 200, 2000);
    ASSERT_EQ(g.historyCount(), cfg::kGuideHistory);
    GuideInfo info{};
    info.state  = GuideAutoState::Waiting;
    info.reason = "tracking-off";
    for (auto &c : info.cal)
        c = GuidePosCal{calOf(-179.9f, 99.99f, 99.99f), 999.999f, 4000000000u};
    for (auto &m : info.meta)
        m.dec = -89.99f;
    info.rotated[0] = info.rotated[1] = true;
    info.prefs.loopExp = 9.9f;
    info.prefs.settleS = 120;
    info.mountHint     = "raPeriod";
    char body[2048];  // hw/Guide's GET buffer; the push frame (cfg::kWsPushBytes) holds it with its header
    ASSERT_TRUE(guideStatusJson(g, body, sizeof(body), &info)) << body;
    EXPECT_NE(std::strstr(body, "\"mountHint\":\"raPeriod\""), nullptr);
    std::printf("guide status, full history and the automatic state: %zu bytes of %zu\n", std::strlen(body), sizeof(body));
}

TEST(GuideAuto, TheLoopYieldsToAJobOrLiveEvenWhilePaused)
{
    // After a GoTo the state is paused (moving or settling), which outranks busy and live: the loop must still give the
    // camera to a solve, capture, autofocus or live view at once.
    GuideAutoIn in = eyepieceIn();
    in.finder      = true;
    in.session     = false;
    uint32_t t;
    GuideAuto a = guidingAuto(in, t);
    EXPECT_TRUE(guideKeepLoop(true, true, false, false, a.state()));
    a.command(GuideCmd::Pause, t + 1);
    in.busy = true;
    EXPECT_FALSE(a.decide(in, t + 1, kSettle));
    EXPECT_EQ(said(a), "paused:moving");
    EXPECT_FALSE(guideKeepLoop(true, true, in.busy, false, a.state()));
    in.busy = false;
    EXPECT_FALSE(a.decide(in, t + 2, kSettle));
    EXPECT_TRUE(guideKeepLoop(true, true, false, false, a.state()));  // paused alone: keep exposing
    EXPECT_FALSE(guideKeepLoop(true, true, false, true, a.state()));   // live wants it
    // Never at the eyepiece, without a loop, or waiting / off / live / busy states.
    EXPECT_FALSE(guideKeepLoop(true, false, false, false, GuideAutoState::Guiding));
    EXPECT_FALSE(guideKeepLoop(false, true, false, false, GuideAutoState::Guiding));
    for (GuideAutoState s : {GuideAutoState::Waiting, GuideAutoState::Off, GuideAutoState::Live, GuideAutoState::Busy,
                             GuideAutoState::Failed, GuideAutoState::NoCal, GuideAutoState::Calibrating})
        EXPECT_FALSE(guideKeepLoop(true, true, false, false, s));
}
