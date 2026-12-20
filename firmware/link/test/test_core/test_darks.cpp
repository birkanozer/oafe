#include <gtest/gtest.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "core/Darks.hpp"
#include "core/Session.hpp"

using namespace bridge;

namespace
{
std::string text(const DarkPlan &p)
{
    char out[256];
    return darkPairsText(p, out, sizeof(out)) ? std::string(out) : std::string("<fail>");
}

bool parse(const char *s, DarkPlan &p)
{
    darkPlanDefault(p);
    return darkPairsParse(s, p);
}

DarksPost post(const std::string &body, DarksReq &r)
{
    return darksPostVerdict(body.data(), body.size(), r);
}
}  // namespace

TEST(DarksTest, DefaultsAreSixPairsOfThirtyFrames)
{
    DarkPlan p;
    darkPlanDefault(p);
    EXPECT_EQ(p.n, 6);
    EXPECT_EQ(p.frames, 30);
    EXPECT_EQ(kDarkFramesDefault, 30);
    EXPECT_EQ(text(p), "10x2,10x4,20x2,20x4,25x2,25x4");
}

TEST(DarksTest, ParseAcceptsSeparatorsAndCase)
{
    DarkPlan p;
    ASSERT_TRUE(parse("10x1, 20X4;0.5x2\n26 x 8", p));
    EXPECT_EQ(text(p), "10x1,20x4,0.5x2,26x8");
    ASSERT_TRUE(parse("2.25x8", p));
    EXPECT_EQ(p.n, 1);
    EXPECT_DOUBLE_EQ(p.pair[0].exp, 2.25);
    EXPECT_EQ(p.pair[0].gain, 8);
    EXPECT_FALSE(parse("10x16", p));  // the sensor's gain stops at x8
    EXPECT_FALSE(parse("10x9", p));
}

TEST(DarksTest, StoredPairsAboveTheCapAreDropped)
{
    DarkPlan p;
    ASSERT_TRUE(darkPairsParse("10x1,10x16,20x8,30x12,30x2", p, true));
    EXPECT_EQ(text(p), "10x1,20x8");
    EXPECT_FALSE(darkPairsParse("10x1,30x2", p));  // refused without dropOver
    EXPECT_FALSE(darkPairsParse("30x2,40x4", p, true));  // none left
    EXPECT_FALSE(darkPairsParse("10x16,20x32", p, true));  // none left: the caller keeps its list
    EXPECT_FALSE(darkPairsParse("10x1,20x", p, true));      // malformed stays malformed
}

TEST(DarksTest, ParseBlankRestoresDefaults)
{
    DarkPlan p;
    ASSERT_TRUE(parse("5x1", p));
    EXPECT_EQ(p.n, 1);
    ASSERT_TRUE(darkPairsParse("  ", p));
    EXPECT_EQ(p.n, 6);
    ASSERT_TRUE(darkPairsParse("", p));
    EXPECT_EQ(p.n, 6);
}

TEST(DarksTest, ParseRefusesBadPairsAndKeepsThePlan)
{
    DarkPlan p;
    ASSERT_TRUE(parse("5x1", p));
    for (const char *bad : {"10", "x4", "10x", "10x0", "10x17", "10x1.5", "0.001x1", "26.5x1", "0x1", "-5x1", "1e1x1", "10x1x2",
                            "ten x 1", "10 4", "2.2345x1", "10x1,", ",10x1"})
    {
        EXPECT_FALSE(darkPairsParse(bad, p)) << bad;
        EXPECT_EQ(text(p), "5x1") << bad;  // unchanged
    }
}

TEST(DarksTest, ParseCapsTheCount)
{
    std::string many;
    for (int i = 0; i < kDarkPairsMax; ++i)
        many += std::to_string(i + 1) + "x1,";
    many.pop_back();
    DarkPlan p;
    ASSERT_TRUE(parse(many.c_str(), p));
    EXPECT_EQ(p.n, kDarkPairsMax);
    many += ",30x2";
    EXPECT_FALSE(darkPairsParse(many.c_str(), p));
}

TEST(DarksTest, ParseDropsPairsThatMeetOneMasterDark)
{
    // Same file name (the exposure as the frames really had it): the second one adds nothing.
    DarkPlan p;
    ASSERT_TRUE(parse("10x1,10.000x1,10x4,10x1", p));
    EXPECT_EQ(text(p), "10x1,10x4");
}

TEST(DarksTest, NameIsTheOneALightLooksFor)
{
    char a[40], b[40];
    ASSERT_TRUE(darkNameFor(10, 4, a, sizeof(a)));
    EXPECT_STREQ(a, "10s_x4_b2ispB_notemp.fits");
    // The name of a session's stack is darkName(real exposure), and the real exposure is whole sensor lines.
    ASSERT_TRUE(darkName(sessionTiming(0.5).exposure, 1, kTempKeyNone, b, sizeof(b)));
    ASSERT_TRUE(darkNameFor(0.5, 1, a, sizeof(a)));
    EXPECT_STREQ(a, b);
    EXPECT_FALSE(darkNameFor(10, 0, a, sizeof(a)));
}

TEST(DarksTest, TodoSkipsPairsThatHaveAMaster)
{
    DarkPlan p;
    ASSERT_TRUE(parse("10x1,10x4,20x1,20x4", p));
    std::set<std::string> on{"10s_x4_b2ispB_notemp.fits", "20s_x1_b2ispB_notemp.fits", "10s_x1.fits"};  // an old master does not count
    uint8_t idx[kDarkPairsMax];
    auto have = [](void *c, const char *name) { return static_cast<std::set<std::string> *>(c)->count(name) > 0; };
    EXPECT_EQ(darkTodo(p, kTempKeyNone, have, &on, idx), 2);
    EXPECT_EQ(idx[0], 0);
    EXPECT_EQ(idx[1], 3);
    on.clear();
    EXPECT_EQ(darkTodo(p, kTempKeyNone, have, &on, idx), 4);
    on = {"10s_x1_b2ispB_notemp.fits", "10s_x4_b2ispB_notemp.fits", "20s_x1_b2ispB_notemp.fits",
          "20s_x4_b2ispB_notemp.fits"};
    EXPECT_EQ(darkTodo(p, kTempKeyNone, have, &on, idx), 0);
}

// m14 t03: with the sensor On a pair is skipped only for a master of the step read at the batch's start; the notemp
// masters or a neighbour step's never count (else a keyed library could never be built).
TEST(DarksTest, TodoChecksTheBatchStep)
{
    DarkPlan p;
    ASSERT_TRUE(parse("10x1,10x4,20x1,20x4", p));
    std::set<std::string> on{"10s_x1_b2ispB_notemp.fits", "10s_x4_b2ispB_t5.fits", "20s_x1_b2ispB_t10.fits",
                             "20s_x4_b2ispB_t-5.fits"};
    uint8_t idx[kDarkPairsMax];
    auto have = [](void *c, const char *name) { return static_cast<std::set<std::string> *>(c)->count(name) > 0; };
    EXPECT_EQ(darkTodo(p, "t5", have, &on, idx), 3);
    EXPECT_EQ(idx[0], 0);
    EXPECT_EQ(idx[1], 2);
    EXPECT_EQ(idx[2], 3);
    EXPECT_EQ(darkTodo(p, kTempKeyNone, have, &on, idx), 3);  // the sensor Off: the notemp names, as before
    EXPECT_EQ(idx[0], 1);
}

TEST(DarksTest, EstimateIsFramesTimesExposurePlusOverhead)
{
    // 10 frames of 10 s: at least the exposures (100 s) plus the settle (60 s) and the stack.
    const uint32_t a = darkPairSeconds(10, 10);
    EXPECT_GT(a, 100u + 60u);
    EXPECT_LT(a, 100u + 60u + 200u);
    EXPECT_NEAR(static_cast<double>(darkPairSeconds(10, 30)), 566, 30);  // bench t10, 30 darks at 10 s
    // A longer exposure or more frames never costs less.
    EXPECT_GT(darkPairSeconds(20, 10), a);
    EXPECT_GT(darkPairSeconds(10, 20), a);
    // A short exposure is dominated by the fixed part, never zero.
    EXPECT_GT(darkPairSeconds(0.5, 10), 60u);
    // Below the floor each frame costs its save and calibration (3 s, no master) plus its 5 s in the stack (m01 bench).
    EXPECT_EQ(darkPairSeconds(0.02, 20) - darkPairSeconds(0.02, 10), 10u * (3u + 5u));
    // The settle is whole frames: a 26 s frame cannot settle in less than two of them.
    EXPECT_GE(darkPairSeconds(26, 1), 3u * 26u);
}

TEST(DarksTest, EstimateForTheDefaultRunIsAbout47Minutes)
{
    // 4 pairs x 30 frames at the defaults: 10 s and 20 s at x2 and x4 (the estimate does not depend on the gain).
    DarkPlan p;
    darkPlanDefault(p);
    const uint8_t all[] = {0, 1, 2, 3};
    const uint32_t s    = darkRunSeconds(p, all, 4);
    EXPECT_GE(s, 45u * 60u);  // bench t10: one 10 s pair of 30 frames took 566 s
    EXPECT_LE(s, 50u * 60u);
}

TEST(DarksTest, MasterReplacesWhenNoneOrAtLeastAsManyFrames)
{
    EXPECT_TRUE(masterReplaces(0, 30));   // no master yet
    EXPECT_TRUE(masterReplaces(30, 30));  // the same count: tonight's temperature wins
    EXPECT_TRUE(masterReplaces(10, 30));
    EXPECT_FALSE(masterReplaces(30, 10));
}

// A dark run replaces its pair's master only when the card says it is missing (ENOENT) and no failed swap's part waits
// (the run would overwrite the only copy), or when it was read with at most as many frames. A stat that fails with
// another error (a card error) is no "missing": the master is kept unless its header reads and the count allows it.
TEST(DarksTest, MasterSwapNeverOverAPartOrACardError)
{
    MasterSeen m;
    m.statErr = ENOENT;
    EXPECT_TRUE(masterSwapOk(m, false, 10));
    EXPECT_FALSE(masterSwapOk(m, true, 10));  // no bias (a re-stack whose text has none) never replaces
    m.partWaits = true;
    EXPECT_FALSE(masterSwapOk(m, false, 10));
    m           = MasterSeen{};
    m.statErr   = EIO;  // a transient card error: read its header
    m.count     = 30;
    EXPECT_FALSE(masterSwapOk(m, false, 10));
    EXPECT_TRUE(masterSwapOk(m, false, 30));
    m.unreadable = true;
    EXPECT_FALSE(masterSwapOk(m, false, 99));
    m = MasterSeen{};
    m.count = 30;
    EXPECT_FALSE(masterSwapOk(m, false, 29));
    EXPECT_TRUE(masterSwapOk(m, false, 31));
    m.count = 0;  // too short or no END card: no master
    EXPECT_TRUE(masterSwapOk(m, false, 1));
}

// A dark re-stack makes the master only with the run's bias and every frame its name counts: a stopped pair (3 of 30
// frames, never stacked by its session) stays no master.
TEST(DarksTest, RestackMakesMasterOnlyFromAWholeRun)
{
    EXPECT_TRUE(restackMakesMaster("DARK_20s_x2_n30_20261206023000", 30, 16.5, false, 0));
    EXPECT_TRUE(restackMakesMaster("DARK_20s_x2_n30_S0003-2", 31, 0, false, 0));
    EXPECT_FALSE(restackMakesMaster("DARK_20s_x2_n30_20261206023000", 3, 16.5, false, 0));   // stopped after 3 frames
    EXPECT_FALSE(restackMakesMaster("DARK_20s_x2_n30_20261206023000", 30, -1, false, 0));    // no bias in its text
    EXPECT_FALSE(restackMakesMaster("notours", 30, 16.5, false, 0));
    EXPECT_FALSE(restackMakesMaster(nullptr, 30, 16.5, false, 0));
}

// With a master on the card a re-stack replaces it only from a strictly newer run (its name's UTC start against the
// master's DATE-OBS): the same run, an older one or an unknown time keeps it.
TEST(DarksTest, RestackReplacesOnlyAnOlderRunsMaster)
{
    const uint32_t made = nights::utcOfCompact("20261206T023000Z");  // the master's DATE-OBS: that run's start
    const char *run     = "DARK_20s_x2_n30_20261206023000";
    EXPECT_FALSE(restackMakesMaster(run, 30, 16.5, true, made));                               // the same run
    EXPECT_FALSE(restackMakesMaster(run, 30, 16.5, true, made + 4));                           // its re-stack's master
    EXPECT_FALSE(restackMakesMaster("DARK_20s_x2_n30_20261205230000", 30, 16.5, true, made));  // an older run
    EXPECT_TRUE(restackMakesMaster("DARK_20s_x2_n30_20261207013000", 30, 16.5, true, made));   // a newer run
    EXPECT_FALSE(restackMakesMaster("DARK_20s_x2_n30_20261207013000", 30, 16.5, true, 0));     // master with no date
    EXPECT_FALSE(restackMakesMaster("DARK_20s_x2_n30_S0007", 30, 16.5, true, made));           // run with no clock
    EXPECT_FALSE(restackMakesMaster("DARK_20s_x2_n30_20261207013000", 3, 16.5, true, made));   // newer but stopped
}

// The plan's "have": a current master with data, or one a card error hides (never a dark run over it).
TEST(DarksTest, MasterHaveCountsACardErrorAsThere)
{
    EXPECT_TRUE(masterHave(0, 100, true));
    EXPECT_FALSE(masterHave(0, 100, false));  // made before the exposure fix
    EXPECT_FALSE(masterHave(0, 0, true));
    EXPECT_FALSE(masterHave(ENOENT, -1, false));
    EXPECT_TRUE(masterHave(EIO, -1, false));
}

TEST(DarksTest, RunEstimateSumsTheTodoPairs)
{
    DarkPlan p;
    ASSERT_TRUE(parse("10x1,20x1,26x1", p));
    const uint8_t all[] = {0, 1, 2}, two[] = {0, 2};
    const int f = p.frames;
    EXPECT_EQ(darkRunSeconds(p, all, 3), darkPairSeconds(10, f) + darkPairSeconds(20, f) + darkPairSeconds(26, f));
    EXPECT_EQ(darkRunSeconds(p, two, 2), darkPairSeconds(10, f) + darkPairSeconds(26, f));
    EXPECT_EQ(darkRunSeconds(p, two, 0), 0u);
}

TEST(DarksTest, StartRequestIsADarkSession)
{
    const SessionStart s = darkStart({20, 4}, 10);
    EXPECT_TRUE(s.dark);
    EXPECT_DOUBLE_EQ(s.exp, 20);
    EXPECT_EQ(s.gain, 4);
    EXPECT_EQ(s.count, 10);
    EXPECT_STREQ(s.target, "DARK");
    EXPECT_STREQ(s.time, "");  // hw/Session fills in the Link's clock (SNTP), else NODATE
    // The same request through the session's own body check.
    SessionStart q{};
    bool stack = false;
    const char *body = R"({"exp":20,"count":10,"gain":4,"dark":true})";
    ASSERT_EQ(sessionPostVerdict(body, std::strlen(body), q, stack), SessionPost::Start);
    EXPECT_EQ(q.dark, s.dark);
    EXPECT_STREQ(q.target, s.target);
}

TEST(DarksTest, SessionIdsOfTwoGainsDiffer)
{
    const SessionStart a = darkStart({10, 1}, 10), b = darkStart({10, 4}, 10);
    char x[64], y[64];
    ASSERT_TRUE(sessionId(a, 7, x, sizeof(x)));
    ASSERT_TRUE(sessionId(b, 8, y, sizeof(y)));
    EXPECT_STREQ(x, "DARK_10s_x1_n10_S0007");
    EXPECT_STRNE(x, y);
    SessionStart c = a, e = b;  // the same second: the gain in the name keeps them apart
    std::snprintf(c.time, sizeof(c.time), "20261205T213000Z");
    std::snprintf(e.time, sizeof(e.time), "20261205T213000Z");
    ASSERT_TRUE(sessionId(c, 0, x, sizeof(x)));
    ASSERT_TRUE(sessionId(e, 0, y, sizeof(y)));
    EXPECT_STREQ(x, "DARK_10s_x1_n10_20261205213000");
    EXPECT_STRNE(x, y);
}

TEST(DarksTest, PostBodies)
{
    DarksReq r{};
    ASSERT_EQ(post(R"({"start":true})", r), DarksPost::Start);
    EXPECT_FALSE(r.hasPair);
    ASSERT_EQ(post(R"({"start":true,"exp":2.5,"gain":4})", r), DarksPost::Start);
    EXPECT_TRUE(r.hasPair);
    EXPECT_DOUBLE_EQ(r.pair.exp, 2.5);
    EXPECT_EQ(r.pair.gain, 4);
    ASSERT_EQ(post(R"({"check":true})", r), DarksPost::Check);
    EXPECT_FALSE(r.hasPair);
    ASSERT_EQ(post(R"({"check":true,"exp":10,"gain":1})", r), DarksPost::Check);
    EXPECT_TRUE(r.hasPair);
    ASSERT_EQ(post(R"({"stop":true})", r), DarksPost::Stop);
    ASSERT_EQ(post(R"({"pairs":"10x1, 20x4","frames":12})", r), DarksPost::Set);
    EXPECT_STREQ(r.pairs, "10x1, 20x4");
    EXPECT_TRUE(r.hasPairs);
    EXPECT_EQ(r.frames, 12);
    ASSERT_EQ(post(R"({"frames":5})", r), DarksPost::Set);
    EXPECT_FALSE(r.hasPairs);
    EXPECT_EQ(r.frames, 5);
    ASSERT_EQ(post(R"({"pairs":""})", r), DarksPost::Set);  // blank: the defaults again
    EXPECT_TRUE(r.hasPairs);
    // A start may carry the phone's UTC time: the dark runs' folder names.
    ASSERT_EQ(post(R"({"start":true,"time":"20261205T213000Z"})", r), DarksPost::Start);
    EXPECT_STREQ(r.time, "20261205T213000Z");
    ASSERT_EQ(post(R"({"start":true})", r), DarksPost::Start);
    EXPECT_STREQ(r.time, "");
    for (const char *bad : {R"({"start":true,"time":"20191231T235959Z"})", R"({"start":true,"time":"x"})",
                            R"({"check":true,"time":"20261205T213000Z"})", R"({"stop":true,"time":"20261205T213000Z"})",
                            R"({"frames":5,"time":"20261205T213000Z"})"})
        EXPECT_EQ(post(bad, r), DarksPost::BadRequest) << bad;
}

TEST(DarksTest, PostRefusals)
{
    DarksReq r{};
    for (const char *bad : {"{}", "[]", "x", R"({"start":false})", R"({"stop":false})", R"({"start":true,"stop":true})",
                            R"({"start":true,"exp":2})", R"({"start":true,"gain":2})", R"({"start":true,"exp":0,"gain":1})",
                            R"({"start":true,"exp":51,"gain":1})", R"({"start":true,"exp":5,"gain":9})",
                            R"({"start":true,"exp":5,"gain":0})", R"({"stop":true,"exp":5})", R"({"frames":0})",
                            R"({"frames":100})", R"({"frames":2.5})", R"({"start":true,"pairs":"10x1"})",
                            R"({"pairs":"10x"})", R"({"check":true,"exp":10})",
                            R"({"pairs":"1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"})"})
        EXPECT_EQ(post(bad, r), DarksPost::BadRequest) << bad;
}

TEST(DarksTest, StatusJson)
{
    char out[512];
    DarksStatus s{};
    s.state  = "idle";
    s.pairs  = "10x1,20x4";
    s.frames = 10;
    ASSERT_TRUE(darksStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"idle","pairs":"10x1,20x4","frames":10,"todo":0,"made":0,"skipped":0,"chk":{"seq":0,"todo":0,"skip":0,"secs":0,"have":""}})");
    s.state   = "failed";
    s.todo    = 12;
    s.made    = 3;
    s.skipped = 2;
    s.error   = "lowmem";
    s.chkSeq  = 5;
    s.chkTodo = 1;
    s.chkSkip = 0;
    s.chkSecs = 321;
    s.chkHave = "01";
    ASSERT_TRUE(darksStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"state":"failed","pairs":"10x1,20x4","frames":10,"todo":12,"made":3,"skipped":2,"error":"lowmem","chk":{"seq":5,"todo":1,"skip":0,"secs":321,"have":"01"}})");
    char tiny[20];
    EXPECT_FALSE(darksStatusJson(s, tiny, sizeof(tiny)));
}

TEST(DarksTest, StatusJsonLongestPlanFits)
{
    DarkPlan p;
    std::string many;
    for (int i = 0; i < kDarkPairsMax; ++i)
        many += std::to_string(10 + i % 16) + (i < 16 ? ".25x" : ".75x") + std::to_string(1 + i % 8) + ",";
    many.pop_back();
    ASSERT_TRUE(parse(many.c_str(), p));
    char t[kDarkPairsTextMax];
    ASSERT_TRUE(darkPairsText(p, t, sizeof(t)));
    DarksStatus s{};
    s.state  = "running";
    s.pairs  = t;
    s.frames = 99;
    s.error  = "lowmem";
    const std::string have(kDarkPairsMax, '1');
    s.chkHave = have.c_str();
    s.chkSeq  = 4294967295u;
    s.chkSecs = 4294967295u;
    char out[kDarksJsonMax];
    EXPECT_TRUE(darksStatusJson(s, out, sizeof(out)));
}

// Whether a session's exposure and gain is one of the Frame presets: the same master dark as a listed pair.
TEST(DarksTest, PlanHasMatchesByMasterDark)
{
    DarkPlan p;
    ASSERT_TRUE(parse("10x1,20x2,0.5x4", p));
    EXPECT_TRUE(darkPlanHas(p, 20, 2));
    EXPECT_TRUE(darkPlanHas(p, 0.5, 4));
    EXPECT_TRUE(darkPlanHas(p, 20.00004, 2));  // whole sensor lines: the same master dark
    EXPECT_FALSE(darkPlanHas(p, 20, 4));
    EXPECT_FALSE(darkPlanHas(p, 12.5, 3));
    EXPECT_FALSE(darkPlanHas(p, 0, 1));
    // The index a written master marks in "have": a stack names it by the real exposure (whole sensor lines).
    EXPECT_EQ(darkPlanIndex(p, sessionTiming(20).exposure, 2), 1);
    EXPECT_EQ(darkPlanIndex(p, 10, 1), 0);
    EXPECT_EQ(darkPlanIndex(p, sessionTiming(0.5).exposure, 4), 2);
    EXPECT_EQ(darkPlanIndex(p, 30, 1), -1);
}

// Which Frame presets have their master dark ("have" in the check's answer): one character per pair in list order.
TEST(DarksTest, HaveTextMarksThePresetsWithAMaster)
{
    DarkPlan p;
    ASSERT_TRUE(parse("10x1,10x4,20x1,20x4", p));
    const uint8_t todo[] = {0, 3};  // darkTodo: no master for 10x1 and 20x4
    char out[kDarkPairsMax + 1];
    ASSERT_TRUE(darkHaveText(p, todo, 2, out, sizeof(out)));
    EXPECT_STREQ(out, "0110");
    ASSERT_TRUE(darkHaveText(p, todo, 0, out, sizeof(out)));
    EXPECT_STREQ(out, "1111");
    EXPECT_FALSE(darkHaveText(p, todo, 2, out, 4));  // no room for the NUL
}

TEST(SessionTest, StatusJsonCarriesTheDarkRunsPair)
{
    char out[320];
    SessionStatus s{SessionState::Exposing, "S0007_10s_x4_n10", 10, 10, 3, 0, nullptr, "", "", 0.1f};
    s.pair  = 2;
    s.pairs = 9;
    s.gain  = 4;
    ASSERT_TRUE(sessionStatusJson(s, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("sat":0.10,"over":false,"pair":2,"pairs":9,"gain":4})"), nullptr) << out;
    s.pairs = 0;  // no dark run: the keys are not there
    ASSERT_TRUE(sessionStatusJson(s, out, sizeof(out)));
    EXPECT_EQ(std::strstr(out, "pair"), nullptr);
}

// Each phone's check has its own seq and answer: first in, first answered; four wait at most; an answer is kept until
// four newer ones came.
TEST(DarksTest, ChecksPerPhone)
{
    DarkChecks c;
    EXPECT_EQ(c.find(0), nullptr);  // none answered yet
    const DarkPair p{20, 2};
    const uint32_t a = c.add(false, p), b = c.add(true, p);
    EXPECT_EQ(a, 1u);
    EXPECT_EQ(b, 2u);
    EXPECT_EQ(c.find(a), nullptr);  // waiting
    DarkCheckReq r{};
    ASSERT_TRUE(c.take(r));
    EXPECT_EQ(r.seq, a);
    EXPECT_FALSE(r.hasPair);
    c.answer({a, 3, 1, 600});
    ASSERT_NE(c.find(a), nullptr);
    EXPECT_EQ(c.find(a)->todo, 3);
    EXPECT_EQ(c.find(b), nullptr);  // the other phone's is not this one
    ASSERT_TRUE(c.take(r));
    EXPECT_EQ(r.seq, b);
    EXPECT_TRUE(r.hasPair);
    EXPECT_DOUBLE_EQ(r.pair.exp, 20);
    c.answer({b, 0, 1, 0});
    EXPECT_EQ(c.find(a)->todo, 3);  // still there
    EXPECT_EQ(c.find(0)->seq, b);   // the newest
    EXPECT_FALSE(c.take(r));
    for (int i = 0; i < DarkChecks::kSlots; ++i)
        EXPECT_NE(c.add(false, p), 0u);
    EXPECT_EQ(c.add(false, p), 0u);  // full: refused
    c.drop(4);
    EXPECT_EQ(c.n, DarkChecks::kSlots - 1);
    ASSERT_TRUE(c.take(r));
    EXPECT_EQ(r.seq, 3u);
    ASSERT_TRUE(c.take(r));
    EXPECT_EQ(r.seq, 5u);  // 4 was dropped
    for (uint32_t s = 3; s <= 6; ++s)
        c.answer({s, 0, 0, 0});
    EXPECT_EQ(c.find(a), nullptr);  // four newer answers: gone
    EXPECT_EQ(c.find(b), nullptr);
    EXPECT_NE(c.find(6), nullptr);
}
