#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "IrisConfig.hpp"
#include "core/MountCheck.hpp"
#include "core/MotusFw.hpp"

using namespace iris;

namespace
{
bool xkr(const std::string &s, LoadReply &r) { return lxParseXkr(s.data(), s.size(), r); }
bool xkp(const std::string &s, LoadLeg &l) { return lxParseXkp(s.data(), s.size(), l); }

// 32 bins of `sg` counts; bins[i] = v for each {i, v}.
std::string bins(int sg, std::initializer_list<std::pair<int, int>> odd = {})
{
    std::string h;
    for (int i = 0; i < kLoadBins; ++i)
    {
        int v = sg + (i % 2 ? 2 : 0);  // a little noise
        for (const auto &o : odd)
            if (o.first == i)
                v = o.second;
        char b[3];
        std::snprintf(b, sizeof(b), "%02X", static_cast<unsigned>(v / 2) & 0xFFu);
        h += b;
    }
    return h;
}
LoadLeg leg(const std::string &h, int n = 300, int slack = 4)
{
    LoadLeg l;
    EXPECT_TRUE(xkp(std::to_string(n) + "," + std::to_string(slack) + "," + h + "#", l));
    return l;
}
LoadRun full()
{
    LoadRun u;
    EXPECT_TRUE(xkr("3,7,,1201,1183,702,698,1,2,0,0,0,-12,1102,1250#", u.r));
    u.ok   = true;
    u.utc  = 1797973200;  // 2026-12-22T21:00:00Z
    u.kind = LoadKind::Align;
    for (int i = 0; i < 4; ++i)
        u.leg[i] = leg(bins(i < 2 ? 120 : 70));
    return u;
}
constexpr int kRows[4] = {120, 118, 70, 70};  // Motus's rows after full() was saved
LoadBase baseOf(int32_t blMs, uint32_t utc)
{
    LoadBase b;
    loadBaseTake(b, full(), kRows, utc, Backlash{blMs, utc});
    return b;
}
Tension judged(int axis, int v, const LoadBase &b, const Backlash &now, bool ok = true)
{
    LoadRun u  = full();
    u.ok       = ok;
    u.r.v[axis] = v;
    loadJudge(u, b, kRows, now);
    return u.tension[axis];
}
}  // namespace

TEST(MountCheck, XkrFields)
{
    LoadReply r;
    ASSERT_TRUE(xkr("3,65535,,1201,1183,702,698,1,4,0,3,-905,12,1102,1250#", r));
    EXPECT_EQ(r.state, 3);
    EXPECT_EQ(r.seq, 65535);
    EXPECT_EQ(r.why, '\0');
    EXPECT_EQ(r.sg[2], 702);
    EXPECT_EQ(r.v[1], 4);
    EXPECT_EQ(r.bal[1], 3);
    EXPECT_EQ(r.pos[0], -905);
    EXPECT_EQ(r.fpd[1], 1250);
    ASSERT_TRUE(xkr("0,0,,,,,,,,,,,,,#", r));  // nothing since Motus's boot
    EXPECT_EQ(r.state, 0);
    EXPECT_EQ(r.sg[0], kLoadNone);
    EXPECT_EQ(r.pos[0], kLoadNone);
    EXPECT_EQ(r.v[0], 0);
    ASSERT_TRUE(xkr("4,2,s,1201,,,,0,0,0,0,,,1102,1250#", r));
    EXPECT_EQ(r.why, 's');
    // Motus's own bodies (firmware/motus/unit_tests/test_core/test_load_check.cpp) and '#'.
    for (const char *s : {"0,0,,,,,,0,0,0,0,,,,#", "1,0,,,,,,0,0,0,0,2,-1,1102,1250#", "2,0,,5100,5100,,,5,0,0,0,2,-1,1102,1250#",
                          "4,1,s,5100,5100,,,5,0,0,0,2,-1,1102,1250#", "3,5,,1217,1214,695,701,1,1,0,0,2,-1,1102,1250#"})
        EXPECT_TRUE(xkr(s, r)) << s;
    for (const char *bad : {"#", "", "1#", "3,1,,1,1,1,1,1,1,0,0,0,0,1102#", "3,1,,1,1,1,1,1,1,0,0,0,0,1102,1250,1#",
                            "3,1,,1,1,1,1,1,1,0,0,0,0,1102,1250", ",1,,1,1,1,1,1,1,0,0,0,0,1102,1250#",
                            "5,1,,1,1,1,1,1,1,0,0,0,0,1102,1250#", "3,1,\",1,1,1,1,1,1,0,0,0,0,1102,1250#",
                            "3,1,,1,1,1,1,8,1,0,0,0,0,1102,1250#", "3,1,,x,1,1,1,1,1,0,0,0,0,1102,1250#",
                            "3,1,,1,1,1,1,1,1,0,0,0,0,0,1250#"})
        EXPECT_FALSE(xkr(bad, r)) << bad;
}

TEST(MountCheck, EndedByTheStateAlone)
{
    LoadReply r;
    ASSERT_TRUE(xkr("1,4,s,1201,,,,0,0,0,0,2,-1,1102,1250#", r));  // cancelled, the driver not restored yet
    EXPECT_EQ(r.why, 's');
    EXPECT_FALSE(loadEnded(r, 4));
    ASSERT_TRUE(xkr("2,4,m,1201,1183,,,0,0,0,0,2,-1,1102,1250#", r));
    EXPECT_FALSE(loadEnded(r, 3));
    ASSERT_TRUE(xkr("4,5,s,1201,,,,0,0,0,0,2,-1,1102,1250#", r));
    EXPECT_TRUE(loadEnded(r, 4));
    EXPECT_FALSE(loadEnded(r, 5));  // the run before ours
    ASSERT_TRUE(xkr("3,0,,1201,1183,702,698,1,1,0,0,2,-1,1102,1250#", r));
    EXPECT_TRUE(loadEnded(r, 65535));  // the seq wraps
    ASSERT_TRUE(xkr("0,0,,,,,,0,0,0,0,,,,#", r));  // Motus restarted, during its first run too
    EXPECT_TRUE(loadEnded(r, 0));
    EXPECT_TRUE(loadEnded(r, 4));
}

TEST(MountCheck, XkpLeg)
{
    LoadLeg l;
    ASSERT_TRUE(xkp("312,5," + bins(120) + "#", l));
    EXPECT_EQ(l.n, 312);
    EXPECT_EQ(l.slack, 5);
    EXPECT_EQ(std::string(l.bins), bins(120));
    ASSERT_TRUE(xkp("0,0," + std::string(64, 'F') + "#", l));
    EXPECT_EQ(l.n, 0);
    for (const std::string &bad : {std::string("#"), std::string("1,2#"), "1,2," + std::string(63, 'F') + "#", "1,2," + std::string(65, 'F') + "#",
                                   "1,2," + std::string(63, 'F') + "G#", ",2," + bins(1) + "#", "1,," + bins(1) + "#", "1,2," + bins(1), std::string()})
        EXPECT_FALSE(xkp(bad, l)) << bad;
}

// Iris's link keeps the longest :XK reply whole (core/Solve SolveLink, 96 bytes with the NUL).
TEST(MountCheck, RepliesFitTheLink)
{
    EXPECT_LT(("65535,256," + std::string(64, 'F') + "#").size(), 95u);
    EXPECT_LT(std::strlen("4,65535,s,5110,5110,5110,5110,7,7,3,3,-1800,-1800,99999,99999#"), 95u);
}

TEST(MountCheck, SavableAsMotusRules)
{
    LoadReply r = full().r;
    EXPECT_TRUE(loadSavable(r));
    r.v[1] = 0;  // one axis alone
    EXPECT_TRUE(loadSavable(r));
    r.v[0] = 5;  // the first run: no baseline yet
    EXPECT_TRUE(loadSavable(r));
    r.v[0] = 6;
    EXPECT_FALSE(loadSavable(r));
    r.v[0] = r.v[1] = 0;
    EXPECT_FALSE(loadSavable(r));
    for (int v = 0; v <= 7; ++v)  // near stall on one axis spoils the run, whatever the other says
    {
        r.v[0] = 4, r.v[1] = v;
        EXPECT_FALSE(loadSavable(r)) << v;
        r.v[0] = v, r.v[1] = 4;
        EXPECT_FALSE(loadSavable(r)) << v;
    }
    for (int v : {1, 2, 3, 5, 7})
    {
        r.v[0] = r.v[1] = v;
        EXPECT_TRUE(loadSavable(r)) << v;
    }
    r       = full().r;
    r.state = 4;
    EXPECT_FALSE(loadSavable(r));
}

TEST(MountCheck, TensionTable)
{
    const LoadBase b = baseOf(1000, 1000);
    const Backlash same{1000, 2000}, grown{1500, 2000};
    EXPECT_EQ(judged(1, 1, b, same), Tension::Ok);
    EXPECT_EQ(judged(1, 1, b, grown), Tension::Backlash);
    EXPECT_EQ(judged(1, 2, b, same), Tension::Tight);
    EXPECT_EQ(judged(1, 2, b, grown), Tension::Tight);
    EXPECT_EQ(judged(1, 3, b, same), Tension::Lighter);
    EXPECT_EQ(judged(1, 3, b, grown), Tension::Loose);
    EXPECT_EQ(judged(1, 4, b, grown), Tension::Stall);
    for (int v : {0, 5, 6, 7})
        EXPECT_EQ(judged(1, v, b, grown), Tension::None) << v;
    // RA has no backlash figure
    EXPECT_EQ(judged(0, 1, b, grown), Tension::Ok);
    EXPECT_EQ(judged(0, 2, b, grown), Tension::Tight);
    EXPECT_EQ(judged(0, 3, b, grown), Tension::Belt);
    EXPECT_EQ(judged(0, 4, b, grown), Tension::Stall);
    EXPECT_EQ(judged(0, 2, b, same, false), Tension::None);  // a cancelled run is not judged
    // Unknown is not grown: 1.4x, under 500 ms more, an older calibration, no dates, none at all.
    EXPECT_EQ(judged(1, 3, b, {1499, 2000}), Tension::Lighter);
    EXPECT_EQ(judged(1, 3, baseOf(200, 1000), {600, 2000}), Tension::Lighter);
    EXPECT_EQ(judged(1, 3, b, {3000, 999}), Tension::Lighter);
    EXPECT_EQ(judged(1, 3, baseOf(1000, 0), {3000, 2000}), Tension::Lighter);
    EXPECT_EQ(judged(1, 3, LoadBase{}, grown), Tension::Lighter);
    // The rows are no longer the ones saved with that backlash (a save on the LCD): nothing to compare it with.
    LoadBase other = b;
    other.rows[3]  = 71;
    EXPECT_EQ(judged(1, 3, other, grown), Tension::Lighter);
    EXPECT_EQ(judged(1, 3, baseOf(kLoadNone, 1000), grown), Tension::Lighter);
    EXPECT_EQ(judged(1, 3, b, Backlash{}), Tension::Lighter);
}

TEST(MountCheck, BaselineRecord)
{
    LoadBase b = baseOf(900, 1000);
    EXPECT_TRUE(loadBaseHolds(b, kRows));
    LoadBase back;
    ASSERT_TRUE(loadBaseLoad(&b, sizeof(b), back));
    EXPECT_EQ(std::memcmp(&b, &back, sizeof(b)), 0);
    EXPECT_FALSE(loadBaseLoad(&b, sizeof(b) - 1, back));
    EXPECT_FALSE(loadBaseHolds(back, kRows));
    LoadBase bad   = b;
    bad.prof[1][5] = '"';
    EXPECT_FALSE(loadBaseLoad(&bad, sizeof(bad), back));
    bad       = b;
    bad.magic = 1;
    EXPECT_FALSE(loadBaseLoad(&bad, sizeof(bad), back));
    // An RA-only run keeps the DEC profiles while the DEC rows are still theirs; a row Motus cleared takes its own along.
    LoadRun ra = full();
    ra.r.v[1]  = 0;
    ra.leg[0]  = leg(bins(130));
    ra.leg[2] = ra.leg[3] = LoadLeg{};
    const int after[4] = {130, 118, 70, 0};
    loadBaseTake(b, ra, after, 2000, Backlash{});
    EXPECT_TRUE(loadBaseHolds(b, after));
    EXPECT_FALSE(loadBaseHolds(b, kRows));
    EXPECT_EQ(std::string(b.prof[0]), bins(130));
    EXPECT_EQ(std::string(b.prof[2]), bins(70));
    EXPECT_EQ(std::string(b.prof[3]), std::string(64, 'F'));
    EXPECT_EQ(b.blMs, kLoadNone);
}

TEST(MountCheck, BaselineRowsFromMotus)
{
    int v = -1;
    auto row = [&](const std::string &s, int l) { return loadRowParse(s.data(), s.size(), l, v); };
    EXPECT_TRUE(row("50,I,0,510,0,120,M,raloadf,|RA Load +|RA Yuk +|||0#", 0));
    EXPECT_EQ(v, 120);
    EXPECT_TRUE(row("53,I,0,510,0,0,M,decloadr,|DEC Load -|DEC Yuk -|||0#", 3));
    EXPECT_EQ(v, 0);
    EXPECT_FALSE(row("50,I,0,510,0,120,M,raloadf,|RA Load +|RA Yuk +|||0#", 1));  // another row's reply
    EXPECT_FALSE(row("50,I,0,510,0,120,M,other,|||||0#", 0));
    EXPECT_FALSE(row("50,I,0,510,0,511,M,raloadf,|||||0#", 0));
    EXPECT_FALSE(row("#", 0));  // an older Motus
}

// base.sg is always Motus's rows; Iris's own part is null once they are not the ones it was saved with.
TEST(MountCheck, JsonBaseFollowsTheRows)
{
    char out[kLoadBody];
    const LoadBase b = baseOf(900, 1000);
    LoadView v;
    v.motus = 1;
    v.base  = &b;
    auto has = [&](const char *want) { return loadJson(v, false, out, sizeof(out)) && std::strstr(out, want) != nullptr; };
    EXPECT_TRUE(has("\"base\":null"));  // the rows are all 0: Motus has no baseline, whatever Iris kept
    std::copy(kRows, kRows + 4, v.rows);
    EXPECT_TRUE(has("\"base\":{\"utc\":1000,\"sg\":[120,118,70,70],\"blMs\":900,\"prof\":[\"")) << out;
    v.rows[2] = v.rows[3] = 0;  // Motus cleared DEC
    EXPECT_TRUE(has("\"base\":{\"utc\":null,\"sg\":[120,118,null,null],\"blMs\":null,\"prof\":null}}")) << out;
    v.base = nullptr;  // saved on the LCD, Iris never had a part
    EXPECT_TRUE(has("\"base\":{\"utc\":null,\"sg\":[120,118,null,null],\"blMs\":null,\"prof\":null}}")) << out;
}

TEST(MountCheck, JsonMotusAndRefusedSave)
{
    char out[kLoadBody];
    LoadView v;
    auto has = [&](const char *want) { return loadJson(v, false, out, sizeof(out)) && std::strstr(out, want) != nullptr; };
    EXPECT_TRUE(has("{\"motus\":null,"));  // not asked yet: never "false", which hides the page
    v.motus = 0;
    EXPECT_TRUE(has("{\"motus\":false,"));
    v.motus = 1;
    EXPECT_TRUE(has("{\"motus\":true,"));
    EXPECT_FALSE(has("baseErr"));
    v.baseErr = true;
    EXPECT_TRUE(has("\"base\":null,\"baseErr\":\"refused\"}")) << out;
}

TEST(MountCheck, WhyWords)
{
    for (const char *t : {"refused", "moved", "lcd", "busy", "nomount", "stopped", "lost"})
        EXPECT_STREQ(loadWhy(t), t);
    EXPECT_STREQ(loadWhy("notracking"), "refused");
    EXPECT_STREQ(loadWhy("move"), "refused");
}

TEST(MountCheck, BindingSpots)
{
    float s[kLoadSpots];
    const LoadLeg flat = leg(bins(120));
    EXPECT_EQ(loadSpots(flat, flat, 1102, s), 0);
    // More load is a LOWER reading: bin 10 of the + leg, and the same place on the way back (bin 21).
    ASSERT_EQ(loadSpots(leg(bins(120, {{10, 90}})), leg(bins(120, {{21, 90}})), 1000, s), 1);
    EXPECT_NEAR(s[0], 0.84, 0.001);  // (10 * 8 + 4) / 100
    EXPECT_EQ(loadSpots(leg(bins(120, {{10, 150}})), flat, 1000, s), 0);  // lighter is no spot
    EXPECT_EQ(loadSpots(leg(bins(120, {{10, 112}})), flat, 1000, s), 0);  // under 10 %
    EXPECT_EQ(loadSpots(leg(bins(120, {{1, 40}, {29, 40}})), flat, 1000, s), 0);  // slack and ramp-down
    // Neighbours are one spot, in the middle.
    ASSERT_EQ(loadSpots(leg(bins(120, {{10, 90}, {11, 80}, {20, 80}})), flat, 1000, s), 2);
    EXPECT_NEAR(s[0], 0.88, 0.001);
    EXPECT_NEAR(s[1], 1.64, 0.001);
    EXPECT_EQ(loadSpots(LoadLeg{}, LoadLeg{}, 1000, s), 0);
    EXPECT_EQ(loadSpots(leg(bins(120, {{10, 90}})), flat, kLoadNone, s), 0);  // no scale
}

TEST(MountCheck, CardLineRoundTrip)
{
    LoadRun u = full();
    loadJudge(u, baseOf(900, 1000), kRows, Backlash{900, 1000});
    u.temp10 = -35;
    char line[kLoadLine];
    ASSERT_GT(loadLine(u, line, sizeof(line)), 0u);
    const std::string s = line;
    EXPECT_EQ(s.rfind("load: utc=20261222T210000Z kind=align ok=1 why=- sg=120.1,118.3,70.2,69.8 v=1,2 bal=0,0 pos=0.0,-1.2 fpd=110.2,125.0 ", 0), 0u) << s;
    EXPECT_EQ(s.back(), '\n');
    LoadRun back;
    ASSERT_TRUE(loadLineParse(line, back));
    char again[kLoadLine];
    ASSERT_GT(loadLine(back, again, sizeof(again)), 0u);
    EXPECT_EQ(s, again);
    EXPECT_EQ(back.utc, u.utc);
    EXPECT_EQ(back.tension[1], Tension::Tight);
    // A cancelled run with little in it.
    LoadRun c;
    c.r.state = 4;
    std::strcpy(c.why, "s");
    ASSERT_GT(loadLine(c, line, sizeof(line)), 0u);
    ASSERT_TRUE(loadLineParse(line, back));
    EXPECT_STREQ(back.why, "s");
    EXPECT_FALSE(back.ok);
    EXPECT_EQ(back.blMs, kLoadNone);
    EXPECT_EQ(back.utc, 0u);
    EXPECT_EQ(loadLine(u, line, 100), 0u);
}

TEST(MountCheck, CardLineIsUntrusted)
{
    char line[kLoadLine];
    ASSERT_GT(loadLine(full(), line, sizeof(line)), 0u);
    const std::string s = line;
    LoadRun r;
    for (const auto &[from, to] : {std::pair<const char *, const char *>{"why=-", "why=\"x"}, {"kind=align", "kind=other"}, {"v=1,2", "v=1"},
                                   {"v=1,2", "v=9,2"}, {"sg=120.1", "sg=nan"}, {"fpd=110.2", "fpd=0"}, {"load: ", "sky: "}, {"prof=", "prof=G"},
                                   {"slack=4", "slack=-1"}, {"v=1,2", "v=-,2"}})
    {
        std::string b = s;
        b.replace(b.find(from), std::strlen(from), to);
        EXPECT_FALSE(loadLineParse(b.c_str(), r)) << b;
    }
    for (size_t n = 0; n < s.size() - 2; ++n)  // a line cut anywhere
        EXPECT_FALSE(loadLineParse(s.substr(0, n).c_str(), r)) << n;
}

TEST(MountCheck, PostBodies)
{
    int mask = 0;
    bool on  = false;
    char time[24];
    auto post = [&](const char *b) { return loadPostParse(b, std::strlen(b), mask, on, time, sizeof(time)); };
    EXPECT_EQ(post(R"({"start":3})"), LoadPost::Start);
    EXPECT_EQ(mask, 3);
    EXPECT_STREQ(time, "");
    EXPECT_EQ(post(R"({"start":1,"time":"20261222T210000Z"})"), LoadPost::Start);
    EXPECT_STREQ(time, "20261222T210000Z");
    EXPECT_EQ(post(R"({"start":1,"time":"19700101T000100Z"})"), LoadPost::Start);  // a phone clock never set
    EXPECT_STREQ(time, "");
    EXPECT_EQ(post(R"({"base":true})"), LoadPost::Base);
    EXPECT_EQ(post(R"({"auto":true})"), LoadPost::Auto);
    EXPECT_TRUE(on);
    EXPECT_EQ(post(R"({"auto":false})"), LoadPost::Auto);
    EXPECT_FALSE(on);
    for (const char *b : {"{}", R"({"start":0})", R"({"start":4})", R"({"start":true})", R"({"base":false})", R"({"start":3,"base":true})", "x"})
        EXPECT_EQ(post(b), LoadPost::Bad) << b;
}

TEST(MountCheck, Refusals)
{
    EXPECT_EQ(loadRefusal(false, true, 0, false), nullptr);
    EXPECT_EQ(loadRefusal(false, true, 1, false), nullptr);
    EXPECT_STREQ(loadRefusal(true, true, 1, false), "busy");
    EXPECT_STREQ(loadRefusal(false, false, 1, false), "refused");
    EXPECT_STREQ(loadRefusal(false, true, 1, true), "moving");
    for (int s : {2, 3, 4, 5})
        EXPECT_STREQ(loadRefusal(false, true, s, false), "moving");
    for (int s : {6, 7})
        EXPECT_STREQ(loadRefusal(false, true, s, false), "refused");
}

TEST(MountCheck, JsonBody)
{
    char out[kLoadBody];
    LoadView v;
    ASSERT_TRUE(loadJson(v, true, out, sizeof(out)));
    EXPECT_STREQ(out, R"({"motus":null,"state":"idle","axis":"","auto":false,"last":null,"base":null,"runs":[]})");
    LoadRun u = full();
    u.leg[0]  = leg(bins(120, {{10, 90}}));
    u.leg[3]  = LoadLeg{};
    loadJudge(u, LoadBase{}, kRows, Backlash{});
    const LoadBase b = baseOf(900, 1000);
    v.motus = 1;
    v.run   = true;
    v.axis  = "dec";
    std::copy(kRows, kRows + 4, v.rows);
    v.last    = &u;
    v.base    = &b;
    v.runs[0] = &u;
    v.nRuns   = 1;
    ASSERT_TRUE(loadJson(v, true, out, sizeof(out)));
    const std::string s   = out;
    const std::string run = R"({"utc":1797973200,"kind":"align","ok":true,"why":"","sg":[120.1,118.3,70.2,69.8],"v":[1,2],"bal":[0,0],"pos":[0.0,-1.2],)"
                            R"("fpd":[110.2,125.0],"tension":["ok","tight"],"spots":[[0.8],[]],"slack":[4,4,4,null],"blMs":null,"tempC":null)";
    EXPECT_NE(s.find("\"state\":\"run\",\"axis\":\"dec\",\"auto\":false,\"last\":" + run + ",\"prof\":[\""), std::string::npos) << s;
    EXPECT_NE(s.find("\"runs\":[" + run + "}]}"), std::string::npos) << s;
    EXPECT_NE(s.find(R"("base":{"utc":1000,"sg":[120,118,70,70],"blMs":900,"prof":[")"), std::string::npos) << s;
    // A run that did not start: nothing measured.
    LoadRun no;
    std::strcpy(no.why, "refused");
    v.last = &no;
    ASSERT_TRUE(loadJson(v, false, out, sizeof(out)));
    EXPECT_NE(std::strstr(out, R"("ok":false,"why":"refused","sg":[null,null,null,null],"v":[0,0],"bal":[0,0],"pos":null,"fpd":[null,null])"), nullptr) << out;
    EXPECT_EQ(std::strstr(out, "\"runs\""), nullptr);
}

// Every value at its longest: the GET fits kLoadBody, the push its frame buffer (a longer one would silently never go).
TEST(MountCheck, WorstCaseFits)
{
    LoadRun u;
    ASSERT_TRUE(xkr("4,65535,m,5110,5110,5110,5110,7,7,3,3,-3600,-3600,99999,99999#", u.r));
    u.utc = 4294967295u;
    std::strcpy(u.why, "notracking");
    u.blMs   = 100000;
    u.temp10 = -1000;
    u.tension[0] = u.tension[1] = Tension::Backlash;
    std::string h;
    for (int i = 0; i < kLoadBins; ++i)
        h += i % 3 ? "7F" : "10";  // as many separate spots as there can be
    for (LoadLeg &l : u.leg)
        l = leg(h, 65535, 256);
    LoadBase b;
    const int kTop[4] = {510, 510, 510, 510};
    loadBaseTake(b, u, kTop, 4294967295u, Backlash{100000, 1});
    LoadView v;
    v.motus = v.run = v.baseErr = true;
    v.axis = "dec";
    std::copy(kTop, kTop + 4, v.rows);
    v.last = &u;
    v.base = &b;
    v.nRuns = kLoadRuns;
    for (const LoadRun *&r : v.runs)
        r = &u;
    char out[kLoadBody];
    ASSERT_TRUE(loadJson(v, true, out, sizeof(out)));
    ASSERT_TRUE(loadJson(v, false, out, sizeof(out)));
    EXPECT_LT(std::strlen(out), cfg::kWsPushBytes - 16);
    char line[kLoadLine];
    EXPECT_GT(loadLine(u, line, sizeof(line)), 0u);
    EXPECT_FALSE(loadJson(v, true, out, 500));
}

// The five settings rows the check appends to Motus's table pass Iris's backup and restore as any other row.
TEST(MountCheck, SettingsRowsPassTheBackup)
{
    using namespace motusfw;
    std::vector<Row> rows;
    const char *const keys[] = {"raloadf", "raloadr", "decloadf", "decloadr", "loadsupply"};
    for (int i = 0; i < 5; ++i)
    {
        const std::string s = std::to_string(50 + i) + ",I,0,510,0," + std::to_string(120 + i) + ",M," + keys[i] + ",,Load|Load,0#";
        Row r;
        ASSERT_TRUE(parseRow(s.data(), s.size(), r));
        rows.push_back(r);
    }
    const std::string j = backupJson(nullptr, "", rows);
    std::vector<Row> back, now = rows;
    ASSERT_TRUE(parseBackup(j.data(), j.size(), back));
    for (Row &r : now)
        r.value = 0;  // cleared since
    const RestorePlan p = restorePlan(back, now);
    ASSERT_EQ(p.sets.size(), 5u);
    EXPECT_TRUE(p.skipped.empty());
    EXPECT_EQ(p.sets[4], std::make_pair(54, 124L));
    EXPECT_EQ(restorePlan(back, {}).skipped.size(), 5u);  // an older Motus: listed, never sent
}
