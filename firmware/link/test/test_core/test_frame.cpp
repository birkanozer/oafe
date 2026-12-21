#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "core/Frame.hpp"

using namespace bridge;

namespace
{
FrameRequest post(const std::string &b)
{
    return parseFramePost(b.data(), b.size());
}

// A binned frame: background 20 ADU (binned 320) with a little noise and a few bright stars.
std::vector<uint16_t> fixture()
{
    std::vector<uint16_t> bin(static_cast<size_t>(kFrameW) * kFrameH);
    uint32_t seed = 1;
    for (auto &v : bin)
    {
        seed = seed * 1103515245u + 12345u;
        v    = static_cast<uint16_t>(320 + static_cast<int>((seed >> 16) % 33) - 16);
    }
    for (int s = 0; s < 12; ++s)
    {
        const int cx = 40 + s * 47, cy = 30 + s * 35;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                bin[static_cast<size_t>(cy + dy) * kFrameW + cx + dx] = static_cast<uint16_t>(dx || dy ? 1500 : 4080);
    }
    return bin;
}
}  // namespace

// ---- Preview ----

TEST(FrameTest, LevelsOnAFixture)
{
    const auto bin = fixture();
    std::vector<uint32_t> scratch(kFrameBinMax + 1);
    const FrameLevels lv = frameLevels(bin.data(), bin.size(), scratch.data());
    // Black near the background's low end, white above it (the stars are fewer than 0.05 %), both in ADU.
    EXPECT_GT(lv.black, 18.0f);
    EXPECT_LT(lv.black, 20.0f);
    EXPECT_GT(lv.white, lv.black);
    EXPECT_LT(lv.white, 22.0f);
    // 64 bins of 4 ADU: the background (19..21 ADU) fills bins 4 and 5; the fullest is 1000.
    uint16_t top = 0;
    int topAt    = -1;
    for (int b = 0; b < kFrameHistBins; ++b)
        if (lv.hist[b] > top)
        {
            top   = lv.hist[b];
            topAt = b;
        }
    EXPECT_EQ(top, 1000);
    EXPECT_TRUE(topAt == 4 || topAt == 5);
    EXPECT_EQ(scratch[4080], 12u);  // the saturated star cores counted at their value (the last bin), never past it
    // The table: dark at black, white at white, never falling.
    std::vector<uint8_t> lut(kFrameBinMax + 1);
    frameStretchLut(lv.stretch, lut.data());
    EXPECT_EQ(lut[0], 0);
    EXPECT_EQ(lut[static_cast<int>(lv.black * 16) - 1], 0);
    EXPECT_EQ(lut[static_cast<int>(lv.white * 16) + 16], 255);
    for (int b = 1; b <= kFrameBinMax; ++b)
        ASSERT_GE(lut[b], lut[b - 1]) << b;
}

TEST(FrameTest, PreviewJpegSizeAndHeader)
{
    const auto bin = fixture();
    std::vector<uint32_t> scratch(kFrameBinMax + 1);
    const FrameLevels lv = frameLevels(bin.data(), bin.size(), scratch.data());
    std::vector<uint8_t> lut(kFrameBinMax + 1), strip(static_cast<size_t>(kFrameW) * 24), stage(512),
        out(cfg::kFrameJpegCap);
    frameStretchLut(lv.stretch, lut.data());
    JpegWriter jw;
    const size_t len = frameJpeg(bin.data(), kFrameW, kFrameH, lut.data(), cfg::kFrameJpegQuality, strip.data(),
                                 stage.data(), stage.size(), jw, out.data(), out.size());
    ASSERT_GT(len, 1000u);
    EXPECT_LT(len, cfg::kFrameJpegCap);
    EXPECT_EQ(out[0], 0xFF);
    EXPECT_EQ(out[1], 0xD8);
    EXPECT_EQ(out[len - 2], 0xFF);
    EXPECT_EQ(out[len - 1], 0xD9);
    // SOF0: height, then width
    size_t i = 2;
    while (i + 9 < len && !(out[i] == 0xFF && out[i + 1] == 0xC0))
        ++i;
    ASSERT_LT(i + 9, len);
    EXPECT_EQ(kFrameW, 639);  // the 4x4 binned frame
    EXPECT_EQ(kFrameH, 480);
    EXPECT_EQ(out[i + 5] << 8 | out[i + 6], kFrameH);
    EXPECT_EQ(out[i + 7] << 8 | out[i + 8], kFrameW);
    // Too small a buffer: no preview (the next frame tries again), never an overrun.
    EXPECT_EQ(frameJpeg(bin.data(), kFrameW, kFrameH, lut.data(), cfg::kFrameJpegQuality, strip.data(), stage.data(),
                        stage.size(), jw, out.data(), 2000),
              0u);
}

// ---- Centre on target ----

TEST(FrameTest, CentreRoundsStopWithinOneArcmin)
{
    CentreLoop s;
    EXPECT_EQ(centreNext(s, 0.8, 1, 3, 180), CentreStep::Done);
    EXPECT_EQ(s.round, 0);
    CentreLoop t;
    EXPECT_EQ(centreNext(t, 40, 1, 3, 180), CentreStep::Move);
    EXPECT_EQ(centreNext(t, 5, 1, 3, 180), CentreStep::Move);
    EXPECT_EQ(centreNext(t, 1.5, 1, 3, 180), CentreStep::Move);
    EXPECT_EQ(t.round, 3);
    EXPECT_EQ(centreNext(t, 1.2, 1, 3, 180), CentreStep::Rounds);  // three moves and still off
    CentreLoop u;
    EXPECT_EQ(centreNext(u, 10, 1, 3, 180), CentreStep::Move);
    EXPECT_EQ(centreNext(u, 12, 1, 3, 180), CentreStep::Diverging);  // grew: no second move
    CentreLoop n;  // near the tolerance the solver's noise is no divergence
    EXPECT_EQ(centreNext(n, 1.1, 1, 3, 180), CentreStep::Move);
    EXPECT_EQ(centreNext(n, 1.15, 1, 3, 180), CentreStep::Move);
    EXPECT_EQ(centreNext(n, 1.4, 1, 3, 180), CentreStep::Diverging);
    CentreLoop v;
    EXPECT_EQ(centreNext(v, 200, 1, 3, 180), CentreStep::Far);
    EXPECT_EQ(centreNext(v, std::nan(""), 1, 3, 180), CentreStep::Far);
    EXPECT_STREQ(centreStepError(CentreStep::Rounds), "rounds");
    EXPECT_EQ(centreStepError(CentreStep::Move), nullptr);
}

TEST(FrameTest, CentreOffsetAndPositionAngle)
{
    double off = 0, pa = 0;
    centreOffset({100, 20}, {100, 20.5}, off, pa);
    EXPECT_NEAR(off, 30, 1e-6);
    EXPECT_NEAR(pa, 0, 1e-6);  // north
    centreOffset({100, 0}, {100.25, 0}, off, pa);
    EXPECT_NEAR(off, 15, 1e-6);
    EXPECT_NEAR(pa, 90, 1e-6);  // east (RA up)
    centreOffset({100, 0}, {99.75, 0}, off, pa);
    EXPECT_NEAR(pa, 270, 1e-6);
}

TEST(FrameTest, CentreAimIsTheMountPlusTheTargetOffset)
{
    // The mount says 10.00/20.00 but the frame shows 10.30/19.90: the target 10.00/20.00 needs a GoTo to 9.70/20.10.
    const RaDec a = centreAim({10, 20}, {10.3, 19.9}, {10, 20});
    EXPECT_NEAR(a.ra, 9.7, 1e-9);
    EXPECT_NEAR(a.dec, 20.1, 1e-9);
    const RaDec w = centreAim({359.9, 0}, {0.1, 0}, {0.3, 0});  // across 0 h both ways
    EXPECT_NEAR(w.ra, 0.1, 1e-9);
    const RaDec p = centreAim({0, 89.9}, {0, 89.8}, {0, 90});
    EXPECT_DOUBLE_EQ(p.dec, 90);  // clamped
}

TEST(FrameTest, CentreTargetReadBackAfterOwnGoto)
{
    CentreMemo m;
    const RaDec read{50, 10};
    EXPECT_DOUBLE_EQ(centreTargetOf(read, m).ra, 50);  // nothing sent: as read
    m.on     = true;
    m.sent   = {50.002, 10.001};  // :Gr rounds to a second of RA
    m.target = {50.3, 9.9};
    EXPECT_DOUBLE_EQ(centreTargetOf(read, m).ra, 50.3);
    EXPECT_DOUBLE_EQ(centreTargetOf({60, 10}, m).ra, 60);  // a new GoTo since
}

namespace
{
// A sky where the mount's pointing is off by `err` (a constant model error) and each GoTo lands `resid` off its aim,
// resid shrinking by `factor` per move (or growing: a wrong sign).
struct FakeMount : CentrePort
{
    RaDec err{0.3, -0.2};
    RaDec resid{0.03, -0.02};
    double factor = 0.1;
    RaDec at{0, 0};  // where the mount's own coordinates point
    int solves = 0, gates = 0, moves = 0;
    const char *gateErr  = nullptr;
    int gateFailAt       = -1;
    int stopAfterSolve   = -1;
    bool stop            = false;
    const char *solve(RaDec &c, RaDec &m, double &rot) override
    {
        ++solves;
        m   = at;
        c   = {at.ra + err.ra, at.dec + err.dec};
        rot = 12;
        if (stopAfterSolve == solves)
            stop = true;
        return nullptr;
    }
    const char *gate() override { return ++gates == gateFailAt ? gateErr : nullptr; }
    const char *move(RaDec aim) override
    {
        ++moves;
        at = {aim.ra + resid.ra, aim.dec + resid.dec};
        resid.ra *= factor;
        resid.dec *= factor;
        return nullptr;
    }
    bool stopped() override { return stop; }
};
}  // namespace

TEST(FrameTest, CentreRunCentresInRounds)
{
    FakeMount f;
    f.at = {83.6, 22.0};
    CentreStatus st;
    EXPECT_EQ(centreRun(f, {83.6, 22.0}, 3, st), nullptr);
    EXPECT_EQ(f.moves, 2);  // 20.6' -> 2.1' -> 0.2'
    EXPECT_EQ(f.gates, 2);  // one gate before every move
    EXPECT_LT(st.off, 1.0);
    EXPECT_EQ(st.round, 2);
    EXPECT_EQ(st.rounds, 3);
    EXPECT_DOUBLE_EQ(st.rot, 12);
}

TEST(FrameTest, CentreRunEndsOnGateRefusalAndStop)
{
    FakeMount g;
    g.gateFailAt = 2;
    g.gateErr    = "moved";  // a client moved the mount between round 1 and 2
    CentreStatus st;
    EXPECT_STREQ(centreRun(g, {0, 0}, 3, st), "moved");
    EXPECT_EQ(g.moves, 1);
    FakeMount s;
    s.stopAfterSolve = 1;  // a STOP while the first frame was solved: no move
    CentreStatus st2;
    EXPECT_STREQ(centreRun(s, {0, 0}, 3, st2), "stopped");
    EXPECT_EQ(s.moves, 0);
    FakeMount d;
    d.resid = {0.4, -0.3};  // the first move lands farther off than it started
    CentreStatus st3;
    EXPECT_STREQ(centreRun(d, {0, 0}, 3, st3), "diverging");
    EXPECT_EQ(d.moves, 1);
    FakeMount r;
    r.factor = 0.9;  // slow: 2.1' 1.9' 1.7' after the three moves
    CentreStatus st4;
    EXPECT_STREQ(centreRun(r, {0, 0}, 3, st4), "rounds");
    EXPECT_EQ(r.moves, 3);
    FakeMount k;  // Keep centred's drift solve: one move at most
    CentreStatus st5;
    EXPECT_STREQ(centreRun(k, {0, 0}, 1, st5), "rounds");
    EXPECT_EQ(k.moves, 1);
}

// ---- Nudges ----

TEST(FrameTest, NudgeMapping)
{
    int axis = -1, sign = 0;
    char cmd[24];
    ASSERT_TRUE(frameNudgeParse("ra+", axis, sign));
    ASSERT_GT(frameNudgeCmd(axis, sign, cfg::kNudgeArcsec, cmd, sizeof(cmd)), 0u);
    EXPECT_STREQ(cmd, ":XCM0,5,0#");  // RA + = east = :Me# (the pad's sign: the Drive turns it per hemisphere)
    ASSERT_TRUE(frameNudgeParse("ra-", axis, sign));
    frameNudgeCmd(axis, sign, cfg::kNudgeArcsec, cmd, sizeof(cmd));
    EXPECT_STREQ(cmd, ":XCM0,-5,0#");
    ASSERT_TRUE(frameNudgeParse("dec+", axis, sign));
    frameNudgeCmd(axis, sign, cfg::kNudgeArcsec, cmd, sizeof(cmd));
    EXPECT_STREQ(cmd, ":XCM1,5,0#");  // DEC + = :Mn#
    ASSERT_TRUE(frameNudgeParse("dec-", axis, sign));
    frameNudgeCmd(axis, sign, cfg::kNudgeArcsec, cmd, sizeof(cmd));
    EXPECT_STREQ(cmd, ":XCM1,-5,0#");
    EXPECT_FALSE(frameNudgeParse("ra", axis, sign));
    EXPECT_FALSE(frameNudgeParse("az+", axis, sign));
    EXPECT_EQ(frameNudgeCmd(2, 1, 5, cmd, sizeof(cmd)), 0u);
    EXPECT_EQ(frameNudgeCmd(0, 1, 5, cmd, 6), 0u);
    // The size: the Drive's smallest angle size, never under :XCM's 1" floor
    EXPECT_EQ(cfg::kNudgeArcsec, 5);
    EXPECT_EQ(frameNudgeGate(true, 1), nullptr);
    EXPECT_EQ(frameNudgeGate(true, 0), nullptr);
    EXPECT_STREQ(frameNudgeGate(true, 2), "busy");
    EXPECT_STREQ(frameNudgeGate(true, 3), "busy");
    EXPECT_STREQ(frameNudgeGate(false, 1), "nomount");
    EXPECT_STREQ(frameNudgeGate(true, 1, true), "lcd");  // the Drive's LCD runs a move (:XU# field 21)
    EXPECT_STREQ(frameNudgeGate(true, 2, true), "lcd");
    EXPECT_EQ(frameNudgeVerdict("1#"), nullptr);
    EXPECT_STREQ(frameNudgeVerdict("0#"), "refused");
    EXPECT_STREQ(frameNudgeVerdict("#"), "nodrive");
}

// ---- Automatic Centre ----

TEST(FrameTest, GotoEndFromXuSequences)
{
    GotoWatch w;
    EXPECT_FALSE(w.onState(1, 0));
    EXPECT_FALSE(w.onState(2, 0));
    EXPECT_FALSE(w.onState(2, 0));
    EXPECT_TRUE(w.onState(1, 0));   // slewing -> tracking: arrived
    EXPECT_FALSE(w.onState(1, 0));  // once
    EXPECT_FALSE(w.onState(2, 0));
    EXPECT_FALSE(w.onState(0, 0));  // a STOP (idle): no arrival
    EXPECT_FALSE(w.onState(1, 0));
    EXPECT_FALSE(w.onState(2, 0));
    EXPECT_FALSE(w.onState(-1, 0));  // a lost poll keeps it
    EXPECT_TRUE(w.onState(1, 0));
    EXPECT_FALSE(w.onState(3, 0));  // a jog or a nudge (:XCM) is 3: never a GoTo end
    EXPECT_FALSE(w.onState(1, 0));
    EXPECT_FALSE(w.onState(2, 0));
    EXPECT_FALSE(w.onState(5, 0));  // homing after it
    EXPECT_FALSE(w.onState(1, 0));
    // A client's STOP or move after Slewing showed (a directional :Qe# leaves it tracking mid-slew): no arrival.
    GotoWatch q;
    EXPECT_FALSE(q.onState(2, 5));
    EXPECT_FALSE(q.onState(2, 5));
    EXPECT_FALSE(q.onState(1, 6));
    EXPECT_FALSE(q.onState(2, 6));  // the next GoTo counts from its own Slewing
    EXPECT_TRUE(q.onState(1, 6));
}

TEST(FrameTest, XuTargetFields)
{
    RaDec t{};
    const auto x = [&](const char *s) { return xuTarget(s, s ? std::strlen(s) : 0, t); };
    ASSERT_TRUE(x("2,1,1,1,0,0,0,00000,11110,1,45296,-163800,0,0,1111-,1,0#"));
    EXPECT_NEAR(t.ra, 45296 / 240.0, 1e-9);
    EXPECT_NEAR(t.dec, -163800 / 3600.0, 1e-9);
    ASSERT_TRUE(x("1,1,1,0,0,0,0,00000,11000,1,0,324000#"));  // a v0.17 Drive's 12 fields
    EXPECT_NEAR(t.dec, 90, 1e-9);
    EXPECT_FALSE(x("1,1,1,0,0,0,0,00000,11000,0,0,0,0,0,11---,1,0#"));  // no target
    EXPECT_FALSE(x("1,1,1,0,0,0,0,00000,11000,1,45296#"));               // short
    EXPECT_FALSE(x("1,1,1,0,0,0,0,00000,11000,1,4x296,10,0#"));          // malformed
    EXPECT_FALSE(x("1,1,1,0,0,0,0,00000,11000,1,86400,10,0#"));          // out of range
    EXPECT_FALSE(x("#"));                                                  // no LCD UI
    EXPECT_FALSE(x(nullptr));
}

TEST(FrameTest, ShortGotoSeenByItsTarget)
{
    const RaDec a{10, 20}, b{10.5, 20.2};
    // A client's GoTo that ends within one poll: the target changes, tracking on both polls, one intervention and it is
    // an accepted client :MS# (Arbiter::gotos).
    GotoWatch w;
    EXPECT_FALSE(w.onState(1, 3, &a, 0));
    EXPECT_TRUE(w.onState(1, 4, &b, 1));
    EXPECT_FALSE(w.onState(1, 4, &b, 1));  // once
    // A Sync (LCD SYNC, :CM#, :XHS) changes the target with no intervention: never an arrival.
    EXPECT_FALSE(w.onState(1, 4, &a, 1));
    // A Sync with another move in the same poll (a guide pulse, :XCM, :MT1: one intervention, no GoTo): none.
    EXPECT_FALSE(w.onState(1, 5, &b, 1));
    // A GoTo and a STOP inside one poll (two interventions): no arrival.
    EXPECT_FALSE(w.onState(1, 7, &a, 2));
    // A target change with a jog and a GoTo (two): no arrival either; one with no target known: none.
    EXPECT_FALSE(w.onState(1, 9, &b, 3));
    EXPECT_FALSE(w.onState(1, 10, nullptr, 4));
    // The first target since the Drive's boot counts as a change.
    GotoWatch f;
    EXPECT_FALSE(f.onState(1, 0, nullptr, 0));
    EXPECT_TRUE(f.onState(1, 1, &a, 1));
    // From idle (a Sync plus start tracking could look the same): no arrival.
    GotoWatch i;
    EXPECT_FALSE(i.onState(0, 0, &a, 0));
    EXPECT_FALSE(i.onState(1, 1, &b, 1));
    // A lost poll in between keeps the last known reply.
    GotoWatch l;
    EXPECT_FALSE(l.onState(1, 0, &a, 0));
    EXPECT_FALSE(l.onState(-1, 1, nullptr, 1));
    EXPECT_TRUE(l.onState(1, 1, &b, 1));
    // A slew seen as usual still arrives once (the target changed at its start, not at its end).
    GotoWatch s;
    EXPECT_FALSE(s.onState(1, 0, &a, 0));
    EXPECT_FALSE(s.onState(2, 1, &b, 1));
    EXPECT_TRUE(s.onState(1, 1, &b, 1));
    EXPECT_FALSE(s.onState(1, 1, &b, 1));
}

TEST(FrameTest, OwnArrivalIsTheLinksCentreAim)
{
    CentreMemo m{true, {100, 30}, {100.01, 30.01}};
    const RaDec aim{100 + 10.0 / 3600, 30}, other{101, 30};
    EXPECT_TRUE(centreOwnArrival(true, m, &aim));     // the Centre's own GoTo (within 20")
    EXPECT_FALSE(centreOwnArrival(true, m, &other));  // someone else's GoTo while a Centre runs
    EXPECT_FALSE(centreOwnArrival(false, m, &aim));   // no Centre runs: an arrival there is a client's or the LCD's
    CentreMemo none{};
    EXPECT_FALSE(centreOwnArrival(true, none, &aim)); // the Centre has sent no GoTo yet
    EXPECT_TRUE(centreOwnArrival(true, none, nullptr));  // no target known (an old Drive): as before, the Centre's
}

TEST(FrameTest, ArrivalWaitsForTheSolveTask)
{
    ArrivalWait w;
    EXPECT_EQ(w.tick(false, 100, 15000), ArrivalWait::Step::None);  // nothing pending
    w.start(1000, 42);
    EXPECT_EQ(w.iv, 42u);  // the interventions at the arrival: the Centre's move gate counts from there
    EXPECT_EQ(w.tick(true, 2000, 15000), ArrivalWait::Step::None);   // the stopped Centre still ends
    EXPECT_EQ(w.tick(false, 3000, 15000), ArrivalWait::Step::Go);
    EXPECT_EQ(w.tick(false, 3100, 15000), ArrivalWait::Step::None);  // once
    w.start(0xFFFFF000u, 0);                                             // across the millis() wrap
    EXPECT_EQ(w.tick(true, 0x00000100u, 15000), ArrivalWait::Step::None);
    EXPECT_EQ(w.tick(true, 0xFFFFF000u + 15001, 15000), ArrivalWait::Step::Skip);
    EXPECT_EQ(w.tick(false, 0xFFFFF000u + 15002, 15000), ArrivalWait::Step::None);
}

TEST(FrameTest, AutoCentreSkipReasons)
{
    AutoCentreIn in{true, false, true, false, false};
    EXPECT_EQ(autoCentreSkip(in), nullptr);
    AutoCentreIn b = in;
    b.busy         = true;
    EXPECT_STREQ(autoCentreSkip(b), "busy");
    b.session = true;
    EXPECT_STREQ(autoCentreSkip(b), "session");
    b.camera = false;
    EXPECT_STREQ(autoCentreSkip(b), "nocam");
    b.finder = true;
    EXPECT_STREQ(autoCentreSkip(b), "finder");
    b.on = false;
    EXPECT_STREQ(autoCentreSkip(b), "off");
}

TEST(FrameTest, MarkSkipsOnlyItsOwnGoto)
{
    FrameMark m;
    m.kind = TargetMark::Solar;
    m.at   = {120, 15};
    m.ms   = 1000;
    EXPECT_STREQ(markSkip(m, {120.005, 15.005}, 5000, 1, 600000), "solar");
    EXPECT_EQ(markSkip(m, {121, 15}, 5000, 1, 600000), nullptr);  // another client's GoTo elsewhere
    EXPECT_EQ(markSkip(m, {120, 15}, 1000 + 600001, 1, 600000), nullptr);  // too old
    m.kind = TargetMark::Typed;
    EXPECT_STREQ(markSkip(m, {120, 15}, 5000, 1, 600000), "typed");
    m.kind = TargetMark::Object;
    EXPECT_EQ(markSkip(m, {120, 15}, 5000, 1, 600000), nullptr);
}

// ---- Keep centred ----

TEST(FrameTest, KeepDriftSolveEveryFiveMinutes)
{
    KeepTimer t;
    EXPECT_FALSE(t.due(true, 1000, cfg::kKeepSolveMs));
    EXPECT_FALSE(t.due(true, 1000 + cfg::kKeepSolveMs - 1, cfg::kKeepSolveMs));
    EXPECT_TRUE(t.due(true, 1000 + cfg::kKeepSolveMs, cfg::kKeepSolveMs));
    EXPECT_FALSE(t.due(true, 1000 + cfg::kKeepSolveMs + 10, cfg::kKeepSolveMs));
    EXPECT_FALSE(t.due(false, 1000 + 3 * cfg::kKeepSolveMs, cfg::kKeepSolveMs));  // paused or off: starts again
    EXPECT_FALSE(t.due(true, 1000 + 3 * cfg::kKeepSolveMs, cfg::kKeepSolveMs));
    EXPECT_TRUE(t.due(true, 1000 + 4 * cfg::kKeepSolveMs, cfg::kKeepSolveMs));
    EXPECT_EQ(cfg::kKeepSolveMs, 300000u);
}

TEST(FrameTest, KeepCentredGuidesAtTheEyepieceWithoutASession)
{
    GuideAuto a;
    a.mount(XuMount::Tracking, 10, 20, false);
    GuideAutoIn in{true, true, false, true, false, false, false, false, false};
    EXPECT_FALSE(a.decide(in, 6000, 5000));  // after the boot's settle
    EXPECT_EQ(a.state(), GuideAutoState::NoSession);
    in.keep = true;
    EXPECT_TRUE(a.decide(in, 6100, 5000));
    EXPECT_EQ(a.state(), GuideAutoState::Guiding);
    // A nudge or a Centre move pauses it; it comes back after the settle with a new reference (a new run).
    a.command(GuideCmd::Pause, 6200);
    EXPECT_FALSE(a.decide(in, 6210, 5000));
    a.mount(XuMount::Tracking, 6300, 6310, false);
    EXPECT_FALSE(a.decide(in, 6320, 5000));
    EXPECT_EQ(a.state(), GuideAutoState::Paused);
    EXPECT_TRUE(a.decide(in, 6320 + 5000, 5000));
    in.cal = false;  // no calibration of the eyepiece: Keep centred is off with "nocal"
    EXPECT_FALSE(a.decide(in, 12000, 5000));
    const char *state = nullptr, *why = nullptr;
    keepStatus(true, true, false, a.state(), a.reason(), state, why);
    EXPECT_STREQ(state, "off");
    EXPECT_STREQ(why, "nocal");
}

TEST(FrameTest, KeepStatusMapping)
{
    const char *s = nullptr, *w = nullptr;
    keepStatus(false, true, false, GuideAutoState::Guiding, "", s, w);
    EXPECT_STREQ(s, "off");
    keepStatus(true, false, false, GuideAutoState::Guiding, "", s, w);
    EXPECT_STREQ(s, "off");
    keepStatus(true, true, true, GuideAutoState::Guiding, "", s, w);
    EXPECT_STREQ(w, "session");
    keepStatus(true, true, false, GuideAutoState::Guiding, "", s, w);
    EXPECT_STREQ(s, "on");
    keepStatus(true, true, false, GuideAutoState::Paused, "settling", s, w);
    EXPECT_STREQ(s, "paused");
    EXPECT_STREQ(w, "settling");
    keepStatus(true, true, false, GuideAutoState::Waiting, "stop", s, w);
    EXPECT_STREQ(s, "waiting");
}

// ---- API ----

TEST(FrameTest, PostValidation)
{
    FrameRequest r = post("{\"start\":true}");
    EXPECT_EQ(r.op, FrameOp::Start);
    EXPECT_DOUBLE_EQ(r.exp, cfg::kFrameExpDefault);
    EXPECT_EQ(r.gain, cfg::kFrameGainDefault);
    EXPECT_TRUE(r.keep);  // Keep centred on by default
    r = post("{\"start\":true,\"exp\":0.5,\"gain\":4,\"keep\":false}");
    EXPECT_EQ(r.op, FrameOp::Start);
    EXPECT_DOUBLE_EQ(r.exp, 0.5);
    EXPECT_EQ(r.gain, 4);
    EXPECT_FALSE(r.keep);
    EXPECT_EQ(post("{\"start\":true,\"exp\":0.01}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"start\":true,\"exp\":11}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"start\":true,\"gain\":0}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"start\":true,\"gain\":9}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"start\":false}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"stop\":true}").op, FrameOp::Stop);
    EXPECT_EQ(post("{\"stop\":true,\"keep\":true}").op, FrameOp::Bad);  // one op
    r = post("{\"keep\":false}");
    EXPECT_EQ(r.op, FrameOp::Keep);
    EXPECT_FALSE(r.keep);
    // No Save image any more (a single shot is a session of one frame): a body with only that key has no op.
    EXPECT_EQ(post("{\"save\":true,\"time\":\"20261206T213000Z\"}").op, FrameOp::Bad);
    r = post("{\"nudge\":\"dec-\"}");
    EXPECT_EQ(r.op, FrameOp::Nudge);
    EXPECT_EQ(r.axis, 1);
    EXPECT_EQ(r.sign, -1);
    EXPECT_EQ(post("{\"nudge\":\"up\"}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"nudge\":\"ra+\",\"exp\":1}").op, FrameOp::Bad);
    r = post("{\"centre\":true,\"ra\":83.82,\"dec\":-5.39,\"lease\":true}");
    EXPECT_EQ(r.op, FrameOp::Centre);
    EXPECT_TRUE(r.hasTarget);
    EXPECT_TRUE(r.lease);
    EXPECT_DOUBLE_EQ(r.dec, -5.39);
    r = post("{\"centre\":true}");
    EXPECT_EQ(r.op, FrameOp::Centre);
    EXPECT_FALSE(r.hasTarget);
    EXPECT_EQ(post("{\"centre\":true,\"ra\":83}").op, FrameOp::Bad);  // both or none
    EXPECT_EQ(post("{\"centre\":true,\"ra\":360,\"dec\":0}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"centre\":true,\"ra\":10,\"dec\":91}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"centre\":false}").op, FrameOp::CentreStop);
    r = post("{\"mark\":\"solar\",\"ra\":10,\"dec\":5}");
    EXPECT_EQ(r.op, FrameOp::Mark);
    EXPECT_EQ(r.mark, TargetMark::Solar);
    EXPECT_EQ(post("{\"mark\":\"solar\"}").op, FrameOp::Bad);
    EXPECT_EQ(post("{\"mark\":\"comet\",\"ra\":10,\"dec\":5}").op, FrameOp::Bad);
    EXPECT_EQ(post("{}").op, FrameOp::Bad);
    EXPECT_EQ(post("").op, FrameOp::Bad);
    EXPECT_EQ(post("[1]").op, FrameOp::Bad);
}

TEST(FrameTest, StarSnrFromItsRing)
{
    // A flat background of 400 (binned sums) with +-6 noise in a fixed pattern, one star of 900 over 5x5 at (50, 40).
    const int w = 100, h = 80;
    std::vector<uint16_t> img(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            img[static_cast<size_t>(y) * w + x] = static_cast<uint16_t>(400 + ((x * 7 + y * 13) % 5 - 2) * 3);
    const float flat = frameStarSnr(img.data(), w, h, 50, 40);
    EXPECT_LT(std::fabs(flat), 2.0f);  // no star: about zero
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x)
            img[static_cast<size_t>(40 + y) * w + 50 + x] += 36;  // 25 x 36 = 900 above the background
    const float snr = frameStarSnr(img.data(), w, h, 50.2f, 39.8f);
    // ring sigma: MAD of the -6..+6 pattern is 3, x1.4826 ~ 4.45; 900 / (5 x 4.45) ~ 40
    EXPECT_GT(snr, 30.0f);
    EXPECT_LT(snr, 50.0f);
    EXPECT_EQ(frameStarSnr(img.data(), w, h, 3, 40), 0.0f);   // the 11x11 box leaves the image
    EXPECT_EQ(frameStarSnr(img.data(), w, h, 50, 76), 0.0f);
    // A perfectly flat ring: sigma floors at 1, never a division by zero.
    std::vector<uint16_t> flatImg(static_cast<size_t>(w) * h, 100);
    flatImg[static_cast<size_t>(40) * w + 50] = 150;
    EXPECT_NEAR(frameStarSnr(flatImg.data(), w, h, 50, 40), 50.0f / 5, 0.01f);
}

TEST(FrameTest, AimDistanceFollowsTheField)
{
    FrameAim a;
    a.on    = true;
    a.scale = 1.5;   // "/px
    a.x     = 400;   // the target, full-resolution px right of the centre
    a.y     = -300;  // and up: 500 px = 750" = 12.5'
    const float sx[6] = {100, 220, 330, 450, 510, 600}, sy[6] = {50, 300, 120, 410, 222, 90};
    for (int i = 0; i < 6; ++i)
        a.ref[i] = Star{sx[i], sy[i], 1000.0f - i};
    a.n = 6;
    Star cur[6];
    double d = 0;
    for (int i = 0; i < 6; ++i)
        cur[i] = a.ref[i];
    ASSERT_TRUE(frameAimDist(a, cur, 6, d));
    EXPECT_NEAR(d, 12.5, 1e-6);
    // The field moved 25 binned px left and 18.75 down (a nudge, drift): the target is 100 px left, 75 px down of where it was.
    for (int i = 0; i < 6; ++i)
        cur[i] = Star{sx[i] - 25, sy[i] + 18.75f, 1000.0f - i};
    ASSERT_TRUE(frameAimDist(a, cur, 6, d));
    EXPECT_NEAR(d, std::hypot(300.0, -225.0) * 1.5 / 60, 1e-3);
    // Another field (a GoTo elsewhere): no distance.
    for (int i = 0; i < 6; ++i)
        cur[i] = Star{sy[i] + 7, sx[i] * 0.5f, 1000.0f - i};
    EXPECT_FALSE(frameAimDist(a, cur, 6, d));
    // One pair agreeing out of six is not enough (stackOffset accepts a single pair).
    cur[0] = a.ref[0];
    EXPECT_FALSE(frameAimDist(a, cur, 6, d));
    // Off, no stars, no scale: none.
    for (int i = 0; i < 6; ++i)
        cur[i] = a.ref[i];
    EXPECT_FALSE(frameAimDist(a, cur, 0, d));
    FrameAim off = a;
    off.on = false;
    EXPECT_FALSE(frameAimDist(off, cur, 6, d));
    FrameAim noScale = a;
    noScale.scale = 0;
    EXPECT_FALSE(frameAimDist(noScale, cur, 6, d));
}

TEST(FrameTest, AimEpochRefusesAStaleArm)
{
    AimEpoch e;
    const uint32_t taken = e.n;  // a Centre's solve starts
    EXPECT_TRUE(e.fresh(taken));
    e.drop();                    // another GoTo or Sync during the solve
    EXPECT_FALSE(e.fresh(taken));
    EXPECT_TRUE(e.fresh(e.n));   // the next solve arms again
}

TEST(FrameTest, StatusJsonFits)
{
    FrameStatus s{};
    s.loop   = FrameLoopState::Running;
    s.run    = 7;
    s.frame  = 123456;
    s.error  = "interrupted";  // the worst case below: the longest tokens and counters
    s.exp    = 2;
    s.gain   = 8;
    s.levels = true;
    for (int b = 0; b < kFrameHistBins; ++b)
        s.lv.hist[b] = 1000;
    s.lv.black  = 19.5f;
    s.lv.white  = 240.2f;
    s.keepOn    = true;
    s.keepState = "paused";
    s.keepWhy   = "settling";
    s.centre.state  = "failed";
    s.centre.error  = "diverging";
    s.centre.hasOff = true;
    s.centre.off    = 12.345;
    s.centre.pa     = 271.2;
    s.centre.seq    = 4;
    s.centreRun     = 3;
    s.nudgeError    = "refused";
    s.hasStar       = true;
    s.starX         = 318.25f;
    s.starY         = 240.5f;
    s.starSnr       = 23.04f;
    s.hasDist       = true;
    s.dist          = 3.456;
    char out[1100];  // hw/Frame getFrame's body
    ASSERT_TRUE(frameStatusJson(s, out, sizeof(out)));
    const std::string j(out);
    EXPECT_NE(j.find("\"loop\":\"running\""), std::string::npos);
    EXPECT_NE(j.find("\"w\":639,\"h\":480"), std::string::npos);
    EXPECT_NE(j.find("\"preview\":\"ok\""), std::string::npos);
    EXPECT_NE(j.find("\"keep\":{\"on\":true,\"state\":\"paused\",\"reason\":\"settling\"}"), std::string::npos);
    EXPECT_NE(j.find("\"error\":\"diverging\""), std::string::npos);
    EXPECT_NE(j.find("\"off\":12.35,\"pa\":271.2"), std::string::npos);
    EXPECT_NE(j.find("\"run\":3"), std::string::npos);
    EXPECT_NE(j.find("\"star\":{\"x\":318.2,\"y\":240.5,\"snr\":23.0}"), std::string::npos);
    EXPECT_NE(j.find("\"dist\":3.46"), std::string::npos);
    // Every counter at its widest and a far offset still fit hw/Frame's 1100-byte body.
    s.run = s.frame = s.centre.seq = s.centreRun = 4294967295u;
    s.exp = 10;
    s.centre.off = 9999.99;
    s.centre.pa = 359.9;
    s.centre.rot = 359.9;
    s.centre.round = s.centre.rounds = 99;
    s.starSnr = 99999.9f;
    s.dist    = 9999.99;
    EXPECT_TRUE(frameStatusJson(s, out, sizeof(out)));
    EXPECT_EQ(j.find("\"shot\""), std::string::npos);
    EXPECT_EQ(j.back(), '}');
    char small[64];
    EXPECT_FALSE(frameStatusJson(s, small, sizeof(small)));
}
