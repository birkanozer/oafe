#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "BridgeConfig.hpp"
#include "core/Arbiter.hpp"
#include "core/FocusApi.hpp"
#include "core/FocusStepper.hpp"
#include "core/JsonLite.hpp"
#include "core/ReplyShape.hpp"
#include "core/XnPoller.hpp"

using namespace bridge;

namespace
{
// ---------------------------------------------------------------- stepper helpers
struct Drive
{
    int steps    = 0;
    int calls    = 0;
    double us    = 0;  // time spent stepping
    uint32_t minWait = UINT32_MAX;
};

// Calls onTimer() as the esp_timer would until the timer stays off, or `limit` calls.
Drive drive(FocusStepper &m, int limit = 1000000)
{
    Drive r;
    int32_t last = m.position();
    for (; r.calls < limit; ++r.calls)
    {
        const FocusStepper::Tick t = m.onTimer();
        if (m.position() != last)
        {
            EXPECT_EQ(std::abs(m.position() - last), 1);
            ++r.steps;
            last = m.position();
            EXPECT_NE(t.coils, FocusStepper::kKeep);
            if (t.waitUs < r.minWait)
                r.minWait = t.waitUs;
            r.us += t.waitUs;
        }
        if (t.waitUs == 0)
            break;
    }
    return r;
}

// Half steps the coils make (slack included) until the timer stays off, or `limit` calls.
int coilSteps(FocusStepper &m, int limit = 1000000)
{
    int n      = 0;
    uint8_t ph = m.phase();
    for (int i = 0; i < limit; ++i)
    {
        const FocusStepper::Tick t = m.onTimer();
        if (m.phase() != ph)
        {
            ++n;
            ph = m.phase();
        }
        if (t.waitUs == 0)
            break;
    }
    return n;
}

FocusStepper motor(int32_t max = 100000, float speed = 800, float accel = 1000)
{
    FocusStepper m(max, speed, accel, 500000, false);
    m.restore(50000, 0);
    return m;
}

// ---------------------------------------------------------------- fake port
struct FakeFocus : FocusPort
{
    std::vector<std::string> calls;
    FocusState s{50000, 50000, false, 100000};
    void moveBy(int32_t n) override { calls.push_back("by " + std::to_string(n)); }
    void moveTo(int32_t p) override { calls.push_back("to " + std::to_string(p)); }
    void run(int8_t d) override { calls.push_back("run " + std::to_string(d)); }
    void stop() override { calls.push_back("stop"); }
    void setRate(int r) override { calls.push_back("rate " + std::to_string(r)); }
    void setPosition(int32_t p) override { calls.push_back("set " + std::to_string(p)); }
    void setBacklash(int32_t n) override { calls.push_back("bl " + std::to_string(n)); }
    void setScale(const FocusScale &x) override
    {
        s.scale = x;
        calls.push_back("scale " + std::to_string(x.turnSteps) + " " + std::to_string(x.gearX100) + " " + std::to_string(x.mmX100));
    }
    FocusState state() override { return s; }
};

std::pair<int, std::string> lx(FakeFocus &f, const char *cmd)
{
    char out[32];
    const int n = focusLx(cmd, std::strlen(cmd), f, out, sizeof(out));
    return {n, n > 0 ? std::string(out, static_cast<size_t>(n)) : std::string()};
}

using Calls = std::vector<std::string>;
}  // namespace

// ================================================================ FocusStepper

TEST(FocusStepperTest, MoveEndsOnTargetAtRest)
{
    FocusStepper m = motor();
    EXPECT_TRUE(m.moveBy(1000));
    EXPECT_TRUE(m.moving());
    EXPECT_EQ(m.target(), 51000);
    const Drive r = drive(m);
    EXPECT_EQ(m.position(), 51000);
    EXPECT_EQ(r.steps, 1000);
    EXPECT_FALSE(m.moving());
    EXPECT_TRUE(m.takeStopped());
    EXPECT_FALSE(m.takeStopped());
    // never faster than the speed (interval >= 1/800 s), and the ramp makes it slower than flat out
    EXPECT_GE(r.minWait, 1250u);
    EXPECT_GT(r.us, 1000.0 / 800 * 1e6);
}

TEST(FocusStepperTest, NegativeMoveAndPhase)
{
    FocusStepper m = motor();
    m.moveBy(-3);
    drive(m);
    EXPECT_EQ(m.position(), 49997);
    EXPECT_EQ(m.phase(), 5);  // 0 - 3 mod 8
}

TEST(FocusStepperTest, HalfStepSequenceAndCoilsOffAfterHold)
{
    FocusStepper m = motor();
    m.moveBy(8);
    std::vector<int> coils;
    FocusStepper::Tick t{};
    for (int i = 0; i < 8; ++i)
    {
        t = m.onTimer();
        coils.push_back(t.coils);
    }
    EXPECT_EQ(coils, (std::vector<int>{0x3, 0x2, 0x6, 0x4, 0xC, 0x8, 0x9, 0x1}));
    t = m.onTimer();  // on target: hold the coils
    EXPECT_EQ(t.waitUs, 500000u);
    EXPECT_EQ(t.coils, FocusStepper::kKeep);
    t = m.onTimer();  // hold over: all four low, timer off
    EXPECT_EQ(t.waitUs, 0u);
    EXPECT_EQ(t.coils, 0);
    t = m.onTimer();
    EXPECT_EQ(t.coils, FocusStepper::kKeep);
}

TEST(FocusStepperTest, InvertReversesSequence)
{
    FocusStepper m(100000, 800, 1000, 0, true);
    m.restore(0, 0);
    m.moveBy(2);
    EXPECT_EQ(m.onTimer().coils, 0x9);  // phase 1 read backwards = phase 7
    EXPECT_EQ(m.onTimer().coils, 0x8);
}

TEST(FocusStepperTest, KickOnlyWhenTimerNotStepping)
{
    FocusStepper m = motor();
    EXPECT_TRUE(m.moveBy(100));
    EXPECT_FALSE(m.moveBy(100));  // timer already scheduled
    m.onTimer();
    EXPECT_FALSE(m.moveTo(10));
    drive(m);
    EXPECT_EQ(m.position(), 10);
    EXPECT_TRUE(m.moveBy(5));  // the timer went off: start it again
}

TEST(FocusStepperTest, CommandDuringHoldKicks)
{
    FocusStepper m = motor();
    m.moveBy(2);
    m.onTimer();
    m.onTimer();
    EXPECT_EQ(m.onTimer().waitUs, 500000u);  // holding
    EXPECT_TRUE(m.moveBy(1));                // restart now, not after the hold
}

TEST(FocusStepperTest, MoveByAddsToTargetInProgress)
{
    FocusStepper m = motor();
    m.moveBy(100);
    for (int i = 0; i < 10; ++i)
        m.onTimer();
    m.moveBy(100);
    EXPECT_EQ(m.target(), 50200);
    drive(m);
    EXPECT_EQ(m.position(), 50200);
}

TEST(FocusStepperTest, LimitsClampEveryPath)
{
    FocusStepper m = motor(1000);
    m.restore(5000, 0);
    EXPECT_EQ(m.position(), 1000);
    m.moveTo(-20);
    EXPECT_EQ(m.target(), 0);
    m.moveTo(999999);
    EXPECT_EQ(m.target(), 1000);
    m.setPosition(-5);
    EXPECT_EQ(m.position(), 0);
    m.moveBy(-2147483647);
    EXPECT_EQ(m.target(), 0);
}

TEST(FocusStepperTest, RunStopsAtLimit)
{
    FocusStepper m = motor(2000);
    m.restore(1000, 0);
    m.run(1);
    EXPECT_EQ(m.target(), 2000);
    drive(m);
    EXPECT_EQ(m.position(), 2000);
    m.run(-1);
    drive(m);
    EXPECT_EQ(m.position(), 0);
}

TEST(FocusStepperTest, StopRampsDown)
{
    FocusStepper m = motor();
    m.run(1);
    for (int i = 0; i < 2000; ++i)
        m.onTimer();  // flat out by now (800^2 / 2000 = 320 steps of ramp)
    const int32_t at = m.position();
    m.stop();
    EXPECT_EQ(m.target(), at + 320);
    drive(m);
    EXPECT_EQ(m.position(), at + 320);
    EXPECT_FALSE(m.moving());
}

TEST(FocusStepperTest, StopBeforeFirstStep)
{
    FocusStepper m = motor();
    m.moveBy(500);
    m.stop();
    const Drive r = drive(m);
    EXPECT_EQ(r.steps, 0);
    EXPECT_EQ(m.position(), 50000);
}

TEST(FocusStepperTest, ReversalOvershootsThenReturns)
{
    FocusStepper m = motor();
    m.moveBy(5000);
    for (int i = 0; i < 1000; ++i)
        m.onTimer();
    const int32_t at = m.position();
    m.moveTo(at);  // behind the braking distance
    drive(m);
    EXPECT_EQ(m.position(), at);
}

TEST(FocusStepperTest, OvershootNeverLeavesTheRange)
{
    FocusStepper m = motor(2000);
    m.restore(1000, 0);
    m.run(1);
    for (int i = 0; i < 950; ++i)
        m.onTimer();  // ~1950, fast
    m.moveTo(1990);    // too close to stop on: would overshoot past 2000
    int32_t hi = 0;
    for (int i = 0; i < 100000; ++i)
    {
        if (m.onTimer().waitUs == 0)
            break;
        hi = std::max(hi, m.position());
    }
    EXPECT_LE(hi, 2000);
    EXPECT_EQ(m.position(), 1990);
}

TEST(FocusStepperTest, SetPositionHaltsKeepsPhase)
{
    FocusStepper m = motor();
    m.moveBy(100);
    for (int i = 0; i < 5; ++i)
        m.onTimer();
    const uint8_t ph = m.phase();
    m.setPosition(0);
    EXPECT_FALSE(m.moving());
    EXPECT_EQ(m.position(), 0);
    EXPECT_EQ(m.target(), 0);
    EXPECT_EQ(m.phase(), ph);
    EXPECT_TRUE(m.takeStopped());
    const Drive r = drive(m);
    EXPECT_EQ(r.steps, 0);
}

TEST(FocusStepperTest, RateScalesTopSpeed)
{
    FocusStepper m = motor();
    m.setRate(1);  // 5 % of 800 = 40/s
    m.moveBy(200);
    const Drive r = drive(m);
    EXPECT_EQ(m.position(), 50200);
    EXPECT_GE(r.minWait, 25000u);
    m.setRate(9);  // clamped to 4
    m.moveBy(2000);
    EXPECT_LT(drive(m).minWait, 1300u);
}

TEST(FocusStepperTest, SingleStepMove)
{
    FocusStepper m = motor();
    m.moveBy(1);
    const Drive r = drive(m);
    EXPECT_EQ(r.steps, 1);
    EXPECT_EQ(m.position(), 50001);
}

// ---------------------------------------------------------------- backlash

TEST(FocusStepperTest, BacklashTakenUpOnlyOnAReversal)
{
    FocusStepper m = motor();
    m.setBacklash(40);
    m.moveBy(1000);
    EXPECT_EQ(coilSteps(m), 1000);  // first motion: the side was unknown, nothing added
    EXPECT_EQ(m.position(), 51000);
    EXPECT_EQ(m.lastDir(), 1);
    m.moveBy(-500);
    EXPECT_EQ(coilSteps(m), 540);
    EXPECT_EQ(m.position(), 50500);
    m.moveBy(-100);
    EXPECT_EQ(coilSteps(m), 100);
    m.moveBy(100);
    EXPECT_EQ(coilSteps(m), 140);
    EXPECT_EQ(m.position(), 50500);
    EXPECT_FALSE(m.moving());
}

TEST(FocusStepperTest, BacklashOffChangesNothing)
{
    FocusStepper m = motor();
    m.moveBy(100);
    coilSteps(m);
    m.moveBy(-100);
    EXPECT_EQ(coilSteps(m), 100);
    EXPECT_EQ(m.position(), 50000);
}

TEST(FocusStepperTest, StopDuringTheSlackKeepsThePosition)
{
    FocusStepper m = motor();
    m.moveBy(100);
    coilSteps(m);
    m.setBacklash(400);
    m.moveBy(-1000);
    const int before = coilSteps(m, 60);  // under way, still in the slack
    m.stop();
    const int taken = before + coilSteps(m);
    EXPECT_LT(taken, 400);
    EXPECT_EQ(m.position(), 50100);  // the shaft never turned
    EXPECT_FALSE(m.moving());
    m.moveBy(100);  // back: only what was taken
    EXPECT_EQ(coilSteps(m), 100 + taken);
    EXPECT_EQ(m.position(), 50200);
}

TEST(FocusStepperTest, RestoredDirectionAndTheLimits)
{
    FocusStepper m = motor();
    m.restore(0, 0, -1);  // stored: last moved inward, at 0
    m.setBacklash(40);
    m.moveTo(100);
    EXPECT_EQ(coilSteps(m), 140);
    EXPECT_EQ(m.position(), 100);
    m.run(-1);  // to the inner limit, through the slack first
    EXPECT_EQ(coilSteps(m), 140);
    EXPECT_EQ(m.position(), 0);
    FocusStepper n = motor(1000);
    n.restore(1000, 0, 1);
    n.setBacklash(40);
    n.moveTo(2000);  // clamped: already there
    EXPECT_EQ(coilSteps(n), 0);
    n.moveTo(900);
    EXPECT_EQ(coilSteps(n), 140);
    EXPECT_EQ(n.position(), 900);
}

TEST(FocusStepperTest, BacklashChangeKeepsTheFlank)
{
    FocusStepper m = motor();
    m.moveBy(-10);
    coilSteps(m);
    m.setBacklash(30);  // turned on after an inward move: against the inward flank
    m.moveBy(-10);
    EXPECT_EQ(coilSteps(m), 10);
    m.moveBy(10);
    EXPECT_EQ(coilSteps(m), 40);
    m.setBacklash(50);  // against the outward flank: stays there
    m.moveBy(10);
    EXPECT_EQ(coilSteps(m), 10);
    m.moveBy(-10);
    EXPECT_EQ(coilSteps(m), 60);
}

// ================================================================ LX200 focus commands

TEST(FocusLxTest, SilentMoveAndSpeedCommands)
{
    FakeFocus f;
    EXPECT_EQ(lx(f, ":F+#").first, 0);
    EXPECT_EQ(lx(f, ":F-#").first, 0);
    EXPECT_EQ(lx(f, ":FM-120#").first, 0);
    EXPECT_EQ(lx(f, ":F3#").first, 0);
    EXPECT_EQ(lx(f, ":FF#").first, 0);
    EXPECT_EQ(lx(f, ":FS#").first, 0);
    EXPECT_EQ(lx(f, ":FQ#").first, 0);
    EXPECT_EQ(f.calls, (Calls{"run -1", "run 1", "by -120", "rate 3", "rate 4", "rate 1", "stop"}));
}

TEST(FocusLxTest, Replies)
{
    FakeFocus f;
    f.s.pos = 1234;
    EXPECT_EQ(lx(f, ":Fp#"), (std::pair<int, std::string>{5, "1234#"}));
    EXPECT_EQ(lx(f, ":FB#").second, "0");
    f.s.moving = true;
    EXPECT_EQ(lx(f, ":FB#").second, "1");
    EXPECT_EQ(lx(f, ":FP777#").second, "1");
    EXPECT_EQ(lx(f, ":MXf-40#").second, "1");
    EXPECT_EQ(f.calls, (Calls{"set 777", "by -40"}));
}

TEST(FocusLxTest, FirmwareQuirks)
{
    FakeFocus f;
    EXPECT_EQ(lx(f, ":F1+#").first, 0);  // digit then '+': the switch moves (Focus.cpp:28-41)
    EXPECT_EQ(lx(f, ":F+x#").first, 0);  // one character only
    EXPECT_EQ(lx(f, ":F#").first, 0);    // empty: nothing
    EXPECT_EQ(lx(f, ":Fz#").first, 0);   // unknown: silent, never to the Robin
    EXPECT_EQ(lx(f, ":FMabc#").first, 0);  // strtol: 0
    EXPECT_EQ(lx(f, ":Fpx#").second, "50000#");
    EXPECT_EQ(lx(f, ":FM99999999999#").first, 0);  // clamped
    EXPECT_EQ(f.calls, (Calls{"run -1", "run -1", "by 0", "by 2147483647"}));
}

// v0.20 :XCM3,<um>,<rate># (move the focus by micrometres): the Link answers it with its own steps per mm; other axes go
// to the Drive; a malformed one is refused here ("0#"), as the Drive's parser would.
TEST(FocusLxTest, MoveByMicrometres)
{
    FakeFocus f;
    EXPECT_EQ(lx(f, ":XCM3,1000,2#").second, "1#");  // 1 mm = 819.2 -> 819 half steps, Find
    EXPECT_EQ(lx(f, ":XCM3,-100,0#").second, "1#");
    f.s.scale = FocusScale{2048, 400, 2000};  // 409.6 per mm
    EXPECT_EQ(lx(f, ":XCM3,5000,3#").second, "1#");
    EXPECT_EQ(f.calls, (Calls{"rate 3", "by 819", "rate 1", "by -82", "rate 4", "by 2048"}));
    f.calls.clear();
    for (const char *bad : {":XCM3#", ":XCM3,#", ":XCM3,0,1#", ":XCM3,5,4#", ":XCM3,1234567,1#", ":XCM3,5,1,#", ":XCM3,5x,1#",
                            ":XCM3,+5,1#", ":XCM3,5,#"})
        EXPECT_EQ(lx(f, bad).second, "0#") << bad;
    EXPECT_TRUE(f.calls.empty());
    for (const char *other : {":XCM0,5,1#", ":XCM4,-60,3#", ":XCI3#", ":XCM#"})
        EXPECT_EQ(lx(f, other).first, -1) << other;
}

TEST(FocusLxTest, NotFocus)
{
    FakeFocus f;
    EXPECT_EQ(lx(f, ":GR#").first, -1);
    EXPECT_EQ(lx(f, ":MXr100#").first, -1);
    EXPECT_EQ(lx(f, ":Q#").first, -1);
    EXPECT_EQ(lx(f, "\x06").first, -1);
    EXPECT_TRUE(f.calls.empty());
}

// ================================================================ /api/focus

TEST(FocusApiTest, StatusJson)
{
    char out[128];
    ASSERT_TRUE(focusStatusJson({1200, 1500, true, 100000, 35}, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"pos":1200,"moving":true,"target":1500,"max":100000,"backlash":35,"turnSteps":4096,"gear":4.00,)"
                      R"("mmTurn":20.00,"perMm":819.2})");
    EXPECT_FALSE(focusStatusJson({1200, 1500, true, 100000}, out, 20));
    FocusState w{100000, 100000, false, 100000, 2000, {100000, 100000, 1}};  // the widest body fits the routes' 192
    char big[192];
    ASSERT_TRUE(focusStatusJson(w, big, sizeof(big)));
    EXPECT_NE(std::strstr(big, R"("gear":1000.00,"mmTurn":0.01,"perMm":999999.9})"), nullptr) << big;
}

// v0.20 focus mm: half steps per motor turn * gear / drawtube mm per knob turn, * 10; 819.2 by default.
TEST(FocusApiTest, StepsPerMm)
{
    EXPECT_EQ(focusPerMmX10(FocusScale{}), 8192);
    EXPECT_EQ(focusPerMmX10(FocusScale{4096, 350, 1885}), 7605);  // 4096 * 3.5 / 18.85 = 760.5
    EXPECT_EQ(focusPerMmX10(FocusScale{100000, 100000, 1}), 9999999);  // clamped: :XNP takes seven digits
    EXPECT_EQ(focusPerMmX10(FocusScale{1, 1, 100000}), 1);  // never 0
}

TEST(FocusApiTest, ParsesOneOrder)
{
    auto p = [](const char *b) { return parseFocusPost(b, std::strlen(b)); };
    EXPECT_EQ(p(R"({"move":-250})").op, FocusOp::Move);
    EXPECT_EQ(p(R"({"move":-250})").value, -250);
    EXPECT_EQ(p(R"({"to":4096})").op, FocusOp::To);
    EXPECT_EQ(p(R"({"to":4096})").value, 4096);
    EXPECT_EQ(p(R"({"stop":true})").op, FocusOp::Stop);
    EXPECT_EQ(p(R"({ "zero" : true })").op, FocusOp::Zero);
    EXPECT_EQ(p(R"({"move":5,"other":"x"})").op, FocusOp::Move);
    EXPECT_EQ(p(R"({"backlash":60})").op, FocusOp::Backlash);
    EXPECT_EQ(p(R"({"backlash":60})").value, 60);
    EXPECT_EQ(p(R"({"backlash":0})").op, FocusOp::Backlash);
}

TEST(FocusApiTest, ParsesTheScaleFields)
{
    auto p = [](const char *b) { return parseFocusPost(b, std::strlen(b)); };
    FocusRequest r = p(R"({"turnSteps":2048})");
    EXPECT_EQ(r.op, FocusOp::Scale);
    EXPECT_EQ(r.turnSteps, 2048);
    EXPECT_EQ(r.gearX100, -1);  // unchanged
    EXPECT_EQ(r.mmX100, -1);
    r = p(R"({"gear":3.5,"mmTurn":18.85})");
    EXPECT_EQ(r.op, FocusOp::Scale);
    EXPECT_EQ(r.turnSteps, -1);
    EXPECT_EQ(r.gearX100, 350);
    EXPECT_EQ(r.mmX100, 1885);
    r = p(R"({"turnSteps":4096,"gear":4,"mmTurn":20})");
    EXPECT_EQ(r.gearX100, 400);
    EXPECT_EQ(r.mmX100, 2000);
    auto bad = [&](const char *b) { return p(b).op == FocusOp::Bad; };
    for (const char *b : {R"({"turnSteps":0})", R"({"turnSteps":100001})", R"({"turnSteps":4.5})", R"({"gear":0})",
                          R"({"gear":0.001})", R"({"gear":1000.01})", R"({"mmTurn":-20})", R"({"mmTurn":"20"})",
                          R"({"gear":4,"move":5})", R"({"mmTurn":20,"zero":true})"})
        EXPECT_TRUE(bad(b)) << b;
}

TEST(FocusApiTest, RefusesBadBodies)
{
    auto bad = [](const char *b) { return parseFocusPost(b, std::strlen(b)).op == FocusOp::Bad; };
    EXPECT_TRUE(bad("{}"));
    EXPECT_TRUE(bad(R"({"move":1,"to":2})"));
    EXPECT_TRUE(bad(R"({"stop":false})"));
    EXPECT_TRUE(bad(R"({"zero":1})"));
    EXPECT_TRUE(bad(R"({"move":1.5})"));
    EXPECT_TRUE(bad(R"({"move":"5"})"));
    EXPECT_TRUE(bad(R"({"move":1e3})"));
    EXPECT_TRUE(bad(R"({"move":2147483648})"));
    EXPECT_TRUE(bad(R"({"move":5,"move":6})"));
    EXPECT_TRUE(bad("move=5"));
    EXPECT_TRUE(bad(R"({"backlash":-1})"));
    EXPECT_TRUE(bad(R"({"backlash":2001})"));
    EXPECT_TRUE(bad(R"({"backlash":10,"move":1})"));
}

TEST(FocusApiTest, Apply)
{
    FakeFocus f;
    applyFocus({FocusOp::Move, 7}, f);
    applyFocus({FocusOp::To, 9}, f);
    applyFocus({FocusOp::Stop, 0}, f);
    applyFocus({FocusOp::Zero, 0}, f);
    applyFocus({FocusOp::Backlash, 25}, f);
    applyFocus({FocusOp::Bad, 0}, f);
    EXPECT_EQ(f.calls, (Calls{"by 7", "to 9", "stop", "set 0", "bl 25"}));
    f.calls.clear();
    FocusRequest r{FocusOp::Scale, 0};
    r.gearX100 = 350;  // the others stay as they are
    applyFocus(r, f);
    EXPECT_EQ(f.calls, (Calls{"scale 4096 350 2000"}));
}

TEST(JsonLiteTest, IntAndBool)
{
    long v  = 0;
    bool b  = false, found = false;
    const char *j = R"({"a":-12,"b":true,"c":"s"})";
    ASSERT_TRUE(jsonFlatInt(j, std::strlen(j), "a", v, found));
    EXPECT_TRUE(found);
    EXPECT_EQ(v, -12);
    ASSERT_TRUE(jsonFlatBool(j, std::strlen(j), "b", b, found));
    EXPECT_TRUE(b);
    ASSERT_TRUE(jsonFlatInt(j, std::strlen(j), "zz", v, found));
    EXPECT_FALSE(found);
    EXPECT_FALSE(jsonFlatInt(j, std::strlen(j), "c", v, found));
    EXPECT_FALSE(jsonFlatBool(j, std::strlen(j), "a", b, found));
    char s[8];
    EXPECT_FALSE(jsonFlatString(j, std::strlen(j), "a", s, sizeof(s), found));  // still strings only
    ASSERT_TRUE(jsonFlatString(j, std::strlen(j), "c", s, sizeof(s), found));
    EXPECT_STREQ(s, "s");
}

// ================================================================ :XNF

TEST(XnfTest, Build)
{
    char buf[40];
    EXPECT_EQ(std::string(buf, buildXnf(50000, false, buf, sizeof(buf))), ":XNF50000,0#");
    EXPECT_EQ(std::string(buf, buildXnf(-5, true, buf, sizeof(buf))), ":XNF-5,1#");
    EXPECT_EQ(std::string(buf, buildXnf(2000000000, true, buf, sizeof(buf))), ":XNF99999999,1#");
    EXPECT_EQ(buildXnf(1, true, buf, 5), 0u);
    EXPECT_EQ(replyShape(":XNF1,0#", 8), Shape::Hash);
}

TEST(XnfTest, Parse)
{
    FocusOrders o{};
    auto ok = [&](const char *r) { return parseXnf(r, std::strlen(r), o); };
    ASSERT_TRUE(ok("0#"));
    EXPECT_FALSE(o.stop);
    EXPECT_FALSE(o.zero);
    EXPECT_EQ(o.move, 0);
    ASSERT_TRUE(ok("-120#"));
    EXPECT_EQ(o.move, -120);
    ASSERT_TRUE(ok("SZ40#"));
    EXPECT_TRUE(o.stop);
    EXPECT_TRUE(o.zero);
    EXPECT_EQ(o.move, 40);
    ASSERT_TRUE(ok("S0#"));
    EXPECT_TRUE(o.stop);
    EXPECT_FALSE(o.zero);
    for (const char *r : {"#", "", "S#", "ZS0#", "1", "12a#", "--1#", "123456789#", "0##"})
        EXPECT_FALSE(ok(r)) << r;
}

TEST(XnfTest, PollPeriodAndBackoff)
{
    // The motor moves: the fast period.
    XnPoller p;
    char buf[40];
    EXPECT_GT(p.nextFocus(1, true, 1000, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextFocus(1, true, 1100, buf, sizeof(buf)), 0u);
    EXPECT_GT(p.nextFocus(1, true, 1250, buf, sizeof(buf)), 0u);
    p.focusUnanswered(1260);  // one or two misses: the poll keeps its period
    EXPECT_GT(p.nextFocus(1, true, 1500, buf, sizeof(buf)), 0u);
    p.focusUnanswered(1510);
    p.focusAnswered(false, 1515);  // a reply resets the count
    p.focusUnanswered(1520);
    p.focusUnanswered(1530);
    EXPECT_GT(p.nextFocus(1, true, 1750, buf, sizeof(buf)), 0u);
    p.focusUnanswered(1760);  // the third in a row backs off
    EXPECT_EQ(p.nextFocus(1, true, 2000, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextFocus(1, true, 31759, buf, sizeof(buf)), 0u);
    EXPECT_GT(p.nextFocus(1, true, 31760, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextFocus(1, true, 31860, buf, sizeof(buf)), 0u);  // back to the normal period
    EXPECT_GT(p.nextFocus(1, true, 32010, buf, sizeof(buf)), 0u);
    p.focusUnanswered(32020);  // the count started over after the backoff
    EXPECT_GT(p.nextFocus(1, true, 32260, buf, sizeof(buf)), 0u);
}

// Idle the poll is slow; it is fast while the motor moves (decided at each call: a run that starts just after an idle
// poll is reported at the fast period) and for kXnFocusBusyMs after a reply that carried an order (S, Z, a move).
TEST(XnfTest, IdleSlowBusyFast)
{
    XnPoller p;
    char buf[40];
    EXPECT_GT(p.nextFocus(1, false, 1000, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextFocus(1, false, 1000 + cfg::kXnFocusPollMs, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextFocus(1, false, 1000 + cfg::kXnFocusIdleMs - 1, buf, sizeof(buf)), 0u);
    EXPECT_GT(p.nextFocus(1, false, 1000 + cfg::kXnFocusIdleMs, buf, sizeof(buf)), 0u);  // 2000
    EXPECT_EQ(p.nextFocus(1, true, 2100, buf, sizeof(buf)), 0u);  // the motor started 100 ms after an idle poll
    EXPECT_GT(p.nextFocus(1, true, 2250, buf, sizeof(buf)), 0u);
    EXPECT_GT(p.nextFocus(1, true, 2500, buf, sizeof(buf)), 0u);
    EXPECT_EQ(p.nextFocus(1, false, 2700, buf, sizeof(buf)), 0u);
    EXPECT_GT(p.nextFocus(1, false, 2750, buf, sizeof(buf)), 0u);  // stopped: the m=0 goes out at the fast period
    EXPECT_EQ(p.nextFocus(1, false, 3000, buf, sizeof(buf)), 0u);  // then slow again
    EXPECT_GT(p.nextFocus(1, false, 3750, buf, sizeof(buf)), 0u);
    p.focusAnswered(true, 3760);  // the LCD sent an order
    uint32_t t = 4000;
    for (; t - 3760 < cfg::kXnFocusBusyMs; t += cfg::kXnFocusPollMs)
    {
        EXPECT_GT(p.nextFocus(1, false, t, buf, sizeof(buf)), 0u) << t;
        p.focusAnswered(false, t + 10);  // a plain "0#" does not end the fast time early
    }
    const uint32_t last = t - cfg::kXnFocusPollMs;
    EXPECT_EQ(p.nextFocus(1, false, t, buf, sizeof(buf)), 0u);  // the order is old now: slow
    EXPECT_GT(p.nextFocus(1, false, last + cfg::kXnFocusIdleMs, buf, sizeof(buf)), 0u);
}

// ================================================================ arbiter + local responder

namespace
{
struct Port : RobinPort
{
    std::vector<std::string> writes;
    void write(const char *p, size_t n) override { writes.emplace_back(p, n); }
};
struct Sink : ClientSink
{
    std::vector<std::pair<int, std::string>> got;
    void reply(ClientId c, const char *p, size_t n) override { got.emplace_back(c, std::string(p, n)); }
    void kick(ClientId) override {}
};
using Replies = std::vector<std::pair<int, std::string>>;
using Writes  = std::vector<std::string>;

class LocalArbiterTest : public ::testing::Test
{
  protected:
    Port port;
    Sink sink;
    FakeFocus focus;
    FocusResponder responder{focus};
    Arbiter arb{port, sink};
    uint32_t now = 1000;
    void SetUp() override { arb.setLocal(&responder); }
    void submit(ClientId c, const char *cmd) { arb.submit(c, cmd, std::strlen(cmd)); }
    void robin(const char *b) { arb.onRobinBytes(reinterpret_cast<const uint8_t *>(b), std::strlen(b), now); }
    void tick(uint32_t ms = 0) { arb.tick(now += ms); }
};
}  // namespace

TEST_F(LocalArbiterTest, FocusNeverReachesRobin)
{
    submit(1, ":FM100#");
    submit(1, ":Fz#");
    submit(1, ":MXf5#");
    tick();
    EXPECT_TRUE(port.writes.empty());
    EXPECT_EQ(sink.got, (Replies{{1, "1"}}));
    EXPECT_EQ(focus.calls, (Calls{"by 100", "by 5"}));
}

TEST_F(LocalArbiterTest, ReplyWaitsBehindEarlierRobinReply)
{
    submit(1, ":GR#");
    tick();
    submit(1, ":Fp#");
    submit(2, ":FB#");
    tick();
    EXPECT_EQ(sink.got, (Replies{{2, "0"}}));  // client 2 has nothing ahead of it
    robin("12:00:00#");
    EXPECT_EQ(sink.got, (Replies{{2, "0"}, {1, "12:00:00#"}, {1, "50000#"}}));
    EXPECT_EQ(port.writes, (Writes{":GR#"}));
}

TEST_F(LocalArbiterTest, EffectIsImmediateEvenBehindAReply)
{
    submit(1, ":GR#");
    tick();
    submit(1, ":FQ#");
    EXPECT_EQ(focus.calls, (Calls{"stop"}));  // not held behind the 3 s reply cap
}

TEST_F(LocalArbiterTest, QStopsFocusOtherStopsDoNot)
{
    submit(2, ":Qe#");
    EXPECT_TRUE(focus.calls.empty());
    submit(2, ":Q#");
    EXPECT_EQ(focus.calls, (Calls{"stop"}));
    EXPECT_EQ(port.writes, (Writes{":Qe#", ":Q#"}));
}

TEST_F(LocalArbiterTest, RobinCommandsStillGo)
{
    submit(1, ":GVP#");
    tick();
    EXPECT_EQ(port.writes, (Writes{":GVP#"}));
}

TEST(ArbiterNoLocal, FocusGoesToRobinWithoutResponder)
{
    Port port;
    Sink sink;
    Arbiter arb{port, sink};
    arb.submit(1, ":FB#", 4);
    arb.tick(1000);
    EXPECT_EQ(port.writes, (Writes{":FB#"}));
}

// ---- a client's focus run is halted when it goes ----

TEST_F(LocalArbiterTest, FocusRunThenDisconnectStopsFocus)
{
    submit(1, ":F+#");
    arb.disconnect(1);
    EXPECT_EQ(focus.calls, (Calls{"run -1", "stop"}));
    arb.disconnect(1);
    EXPECT_EQ(focus.calls.size(), 2u);
    EXPECT_TRUE(port.writes.empty());
}

TEST_F(LocalArbiterTest, FocusRunWithRateDigitTracked)
{
    submit(1, ":F2-#");
    arb.disconnect(1);
    EXPECT_EQ(focus.calls, (Calls{"run 1", "stop"}));
}

TEST_F(LocalArbiterTest, FocusHaltsClearTheRun)
{
    submit(1, ":F+#");
    submit(1, ":FQ#");
    arb.disconnect(1);
    submit(2, ":F-#");
    submit(3, ":Q#");  // another client's stop-all ends it too
    arb.disconnect(2);
    EXPECT_EQ(focus.calls, (Calls{"run -1", "stop", "run 1", "stop"}));
}

TEST_F(LocalArbiterTest, OnlyTheLastRunnerOwnsTheFocus)
{
    submit(1, ":F+#");
    submit(2, ":F-#");
    arb.disconnect(1);
    EXPECT_EQ(focus.calls, (Calls{"run -1", "run 1"}));
    arb.disconnect(2);
    EXPECT_EQ(focus.calls, (Calls{"run -1", "run 1", "stop"}));
}

TEST(ArbiterNoLocal, FocusRunOnRobinStoppedOnDisconnect)
{
    Port port;
    Sink sink;
    Arbiter arb{port, sink};
    arb.submit(1, ":F+#", 4);
    arb.tick(1000);
    arb.disconnect(1);
    EXPECT_EQ(port.writes, (Writes{":F+#", ":FQ#"}));
}
