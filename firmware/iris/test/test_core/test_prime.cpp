#include <gtest/gtest.h>

#include <cstring>
#include <set>
#include <string>

#include "core/Prime.hpp"
#include "core/ReplyShape.hpp"

using namespace iris::prime;

namespace
{
const char *const kA = "0123456789abcdef";
const char *const kB = "fedcba9876543210";
const char *const kC = "00112233445566aa";

bool watch(const char *c)
{
    return watchCmd(c, std::strlen(c));
}

std::string get(const State &s, const char *id, uint32_t now)
{
    char b[256];
    const size_t n = s.getBody(id, now, b, sizeof(b));
    return std::string(b, n);
}

std::string push(const State &s, uint32_t now)
{
    char b[256];
    const size_t n = s.pushBody(now, b, sizeof(b));
    return std::string(b, n);
}

// A prime A with a live socket at t=1000.
State primeA()
{
    State s;
    EXPECT_TRUE(s.claim(kA));
    s.primeLive(true, 1000);
    return s;
}
}  // namespace

TEST(PrimeTest, IdValidation)
{
    EXPECT_TRUE(idOk(kA, 16));
    EXPECT_FALSE(idOk("0123456789ABCDEF", 16));  // lowercase only
    EXPECT_FALSE(idOk("0123456789abcde", 15));
    EXPECT_FALSE(idOk("0123456789abcdef0", 17));
    EXPECT_FALSE(idOk("0123456789abcdeg", 16));
    EXPECT_FALSE(idOk(nullptr, 16));
}

TEST(PrimeTest, FirstClaimWinsAndNoneStoredMeansControl)
{
    State s;
    EXPECT_FALSE(s.has());
    EXPECT_TRUE(s.control(kB));  // P16: nobody to defer to
    EXPECT_TRUE(s.control(nullptr));
    EXPECT_FALSE(s.claim("bad"));
    EXPECT_TRUE(s.claim(kA));
    EXPECT_FALSE(s.claim(kB));
    EXPECT_TRUE(s.isPrime(kA));
    EXPECT_TRUE(s.control(kA));
    EXPECT_FALSE(s.control(kB));
    EXPECT_FALSE(s.control(nullptr));
    EXPECT_FALSE(s.control("0123456789abcdeF"));
    const uint32_t g = s.gen();
    s.clear();
    EXPECT_FALSE(s.has());
    EXPECT_NE(s.gen(), g);
}

TEST(PrimeTest, BlobRoundTripAndBadBlobs)
{
    State s;
    uint8_t b[kBlob];
    EXPECT_EQ(s.save(b, sizeof(b)), 0u);
    s.claim(kA);
    ASSERT_EQ(s.save(b, sizeof(b)), kBlob);
    State t;
    EXPECT_TRUE(t.load(b, sizeof(b)));
    EXPECT_TRUE(t.isPrime(kA));
    EXPECT_FALSE(t.load(b, sizeof(b) - 1));
    EXPECT_FALSE(t.has());
    uint8_t v[kBlob];
    std::memcpy(v, b, kBlob);
    v[0] = 2;
    EXPECT_FALSE(t.load(v, kBlob));
    std::memcpy(v, b, kBlob);
    v[5] = 'Z';
    EXPECT_FALSE(t.load(v, kBlob));
    EXPECT_FALSE(t.load(nullptr, 0));
}

TEST(PrimeTest, TakeWithLivePrimeWaitsThenHandsOver)
{
    State s = primeA();
    EXPECT_EQ(s.take(kA, 1000), Take::Control);
    EXPECT_EQ(s.take("nope", 1000), Take::Bad);
    EXPECT_EQ(s.take(kB, 1000), Take::Pending);
    EXPECT_EQ(s.take(kB, 1100), Take::Pending);  // asking again is the same request
    EXPECT_EQ(s.take(kC, 1100), Take::Busy);
    EXPECT_EQ(s.left(1000), 30u);
    const uint32_t h = s.handovers();
    for (uint32_t t = 1000; t < 1000 + State::kAskMs; t += 2000)
    {
        s.primeLive(true, t);
        s.renew(kB, t);
        EXPECT_FALSE(s.tick(t)) << t;
    }
    s.primeLive(true, 31000);
    s.renew(kB, 31000);
    EXPECT_TRUE(s.tick(31000));
    EXPECT_TRUE(s.isPrime(kB));
    EXPECT_FALSE(s.pending());
    EXPECT_EQ(s.handovers(), h + 1);
}

TEST(PrimeTest, KeepRefusesAndOnlyThePrimeAnswers)
{
    State s = primeA();
    ASSERT_EQ(s.take(kB, 1000), Take::Pending);
    EXPECT_FALSE(s.keep(kB));
    EXPECT_FALSE(s.give(kC, 1000));
    EXPECT_TRUE(s.keep(kA));
    EXPECT_FALSE(s.pending());
    EXPECT_TRUE(s.isPrime(kA));
    EXPECT_FALSE(s.keep(kA));  // nothing pending any more
}

TEST(PrimeTest, GiveHandsOverNow)
{
    State s = primeA();
    ASSERT_EQ(s.take(kB, 1000), Take::Pending);
    EXPECT_TRUE(s.give(kA, 1200));
    EXPECT_TRUE(s.isPrime(kB));
    EXPECT_FALSE(s.isPrime(kA));
}

TEST(PrimeTest, CancelByTheRequesterOnly)
{
    State s = primeA();
    ASSERT_EQ(s.take(kB, 1000), Take::Pending);
    EXPECT_FALSE(s.cancel(kC));
    EXPECT_FALSE(s.cancel(kA));
    EXPECT_TRUE(s.cancel(kB));
    EXPECT_FALSE(s.pending());
}

TEST(PrimeTest, RequesterThatLeftLapses)
{
    State s = primeA();
    ASSERT_EQ(s.take(kB, 1000), Take::Pending);
    for (uint32_t t = 1000; t <= 1000 + State::kLeaseMs + 1000; t += 1000)
    {
        s.primeLive(true, t);
        EXPECT_FALSE(s.tick(t));
    }
    EXPECT_FALSE(s.pending());
    EXPECT_TRUE(s.isPrime(kA));
}

TEST(PrimeTest, NoPrimeSocketHandsOverAtOnce)
{
    State s;
    s.claim(kA);  // never connected since boot
    EXPECT_EQ(s.take(kB, 5000), Take::Handed);
    EXPECT_TRUE(s.isPrime(kB));

    State t = primeA();
    t.primeLive(false, 2000);
    EXPECT_TRUE(t.live(2000 + State::kGapMs - 1));  // a reconnect gap still counts
    EXPECT_EQ(t.take(kB, 2000 + State::kGapMs), Take::Handed);
}

TEST(PrimeTest, PrimeSocketGoneDuringTheWaitHandsOver)
{
    State s = primeA();
    ASSERT_EQ(s.take(kB, 1000), Take::Pending);
    s.primeLive(false, 3000);
    s.renew(kB, 3000);
    EXPECT_FALSE(s.tick(3000 + State::kGapMs - 1));
    s.renew(kB, 3000 + State::kGapMs);
    EXPECT_TRUE(s.tick(3000 + State::kGapMs));
    EXPECT_TRUE(s.isPrime(kB));
}

TEST(PrimeTest, BodiesNeverCarryThePrimeId)
{
    State s = primeA();
    s.take(kB, 1000);
    s.stellarium(Kind::Goto, 1000);
    for (const char *id : {kA, kB, kC, static_cast<const char *>(nullptr)})
    {
        const std::string g = get(s, id, 1000);
        ASSERT_FALSE(g.empty());
        EXPECT_EQ(g.find(kA), std::string::npos) << g;
        EXPECT_EQ(g.find(kB), std::string::npos) << g;
    }
    const std::string p = push(s, 1000);
    ASSERT_FALSE(p.empty());
    EXPECT_EQ(p.find(kA), std::string::npos);
    EXPECT_EQ(p.find(kB), std::string::npos);
}

TEST(PrimeTest, Bodies)
{
    State s = primeA();
    EXPECT_EQ(get(s, kA, 1000), "{\"role\":\"prime\",\"mine\":false,\"has\":true,\"live\":true,\"take\":0,\"stel\":null}");
    EXPECT_EQ(get(s, kB, 1000), "{\"role\":\"watch\",\"mine\":false,\"has\":true,\"live\":true,\"take\":0,\"stel\":null}");
    s.take(kB, 1000);
    EXPECT_EQ(get(s, kB, 1500), "{\"role\":\"watch\",\"mine\":true,\"has\":true,\"live\":true,\"take\":30,\"stel\":null}");
    s.stellarium(Kind::Sync, 2000);
    EXPECT_NE(get(s, kA, 2000).find("\"stel\":{\"n\":1,\"k\":\"sync\"}"), std::string::npos);
    EXPECT_NE(get(s, kA, 2000 + State::kStelMs).find("\"stel\":null"), std::string::npos);
    const uint32_t n = s.changes();
    EXPECT_EQ(push(s, 2000).rfind("{\"n\":" + std::to_string(n) + ",", 0), 0u);
    State none;
    EXPECT_EQ(get(none, nullptr, 0), "{\"role\":\"prime\",\"mine\":false,\"has\":false,\"live\":false,\"take\":0,\"stel\":null}");
}

TEST(PrimeTest, StopOnlyAndOpenPost)
{
    const char *stop = "{\"stop\":true}";
    for (const char *u : {"/api/guide", "/api/cam/solve", "/api/focus/auto", "/api/focus", "/api/focus?x=1"})
        EXPECT_TRUE(stopOnly(u, stop, std::strlen(stop))) << u;
    EXPECT_TRUE(stopOnly("/api/guide", "{ \"stop\" : true }\n", 18));
    for (const char *u : {"/api/cam/session", "/api/cam/frame", "/api/focusx", "/api/jobs/cancel"})
        EXPECT_FALSE(stopOnly(u, stop, std::strlen(stop))) << u;
    for (const char *b : {"{\"stop\":false}", "{\"stop\":true,\"x\":1}", "{\"move\":1}", "", "{\"stop\":true}x"})
        EXPECT_FALSE(stopOnly("/api/focus", b, std::strlen(b))) << b;

    EXPECT_TRUE(openPost("/api/prime"));
    EXPECT_TRUE(openPost("/api/stop"));
    EXPECT_TRUE(openPost("/api/update?target=app&sig=1.0.0:00"));  // P18: the built-in /update page
    EXPECT_FALSE(openPost("/api/update"));  // JSON commands (GitHub install, channel): control
    EXPECT_FALSE(openPost("/api/update?"));
    EXPECT_FALSE(openPost("/api/motus/update?sig=1"));
    EXPECT_FALSE(openPost("/api/primex"));
    EXPECT_FALSE(openPost(nullptr));
}

TEST(PrimeTest, StellariumKinds)
{
    auto k = [](const char *c) { return stelKind(c, std::strlen(c)); };
    EXPECT_EQ(k(":MS#"), Kind::Goto);
    EXPECT_EQ(k(":CM#"), Kind::Sync);
    EXPECT_EQ(k(":SY+45*00:00.12:00:00#"), Kind::Sync);
    EXPECT_EQ(k(":Me#"), Kind::Move);
    EXPECT_EQ(k(":MXr100#"), Kind::Move);
    EXPECT_EQ(k(":hF#"), Kind::Home);
    EXPECT_EQ(k(":MT1#"), Kind::Track);
    EXPECT_EQ(k(":F+#"), Kind::Focus);
    for (const char *c : {":GR#", ":GD#", ":Sr12:00:00#", ":Sd+45*00:00#", ":Q#", ":Qe#", ":MT0#", ":Mgn100#", ":SC01/02/26#"})
        EXPECT_EQ(k(c), Kind::None) << c;
}

// Default deny: every ReplyShape row is classified here; a new row nobody listed fails until it is.
TEST(PrimeTest, WatchListWalksEveryReplyShapeRow)
{
    const std::set<std::string> allowed = {"D#",   "FB#",  "Fp#",  "GC#", "GD#", "GG#", "GIG#", "GIS#", "GIT#", "GL#",
                                           "GM#",  "GN#",  "GO#",  "GP#", "GR#", "GT#", "GVN#", "GVP#", "GX#",  "Ga#",
                                           "Gc#",  "Gd#",  "Gg#",  "Gr#", "Gt#", "Q",   "Q#",   "XU"};
    std::set<std::string> seen;
    for (size_t i = 0; i < iris::replyShapeRows(); ++i)
    {
        const std::string key = iris::replyShapeKey(i);
        const std::string cmd = ":" + key + (key.back() == '#' ? "" : "#");
        EXPECT_EQ(watch(cmd.c_str()), allowed.count(key) == 1) << cmd;
        seen.insert(key);
    }
    for (const std::string &k : allowed)
        EXPECT_EQ(seen.count(k), 1u) << k << " is no row any more";
    EXPECT_EQ(iris::replyShapeKey(iris::replyShapeRows()), nullptr);
}

TEST(PrimeTest, WatchListAppCommands)
{
    for (const char *c : {":GVP#", ":GR#", ":XU#", ":XGAA#", ":XCN#", ":XCL0#", ":XCG1#", ":XCA4#", ":XCD0#", ":XCI0#", ":XKR#", ":XKPR+#",
                          ":Q#", ":Gr#", "\x06"})
        EXPECT_TRUE(watch(c)) << c;
    for (const char *c : {":MS#", ":CM#", ":SY+45*00:00.12:00:00#", ":Me#", ":MXr100#", ":SHP#", ":hF#", ":hP#", ":hZ#",
                          ":XCS1,-10#", ":XCM0,5,1#", ":XCR2+1#", ":XKS3#", ":XKB#", ":XSQ2#", ":XHS1,2#", ":XHP0#", ":XFR#", ":MT0#",
                          ":MT1#", ":SC01/02/26#", ":Sr12:00:00#", ":F+#", ":FQ#", ":Qa#", ":Qe#", ":Qw#", ":Qn#", ":Qs#", ":gT#", ":XNV#", "GR#", ":GR"})
        EXPECT_FALSE(watch(c)) << c;
}

TEST(PrimeTest, QueryId)
{
    auto q = [](const char *r) {
        char out[kIdLen + 1];
        queryId(r, std::strlen(r), out);
        return std::string(out);
    };
    EXPECT_EQ(q("GET /stream?id=0123456789abcdef HTTP/1.1\r\nHost: x\r\n\r\n"), kA);
    EXPECT_EQ(q("GET /stream?a=1&id=0123456789abcdef&b HTTP/1.1"), kA);
    EXPECT_EQ(q("GET /stream HTTP/1.1\r\n\r\n"), "");
    EXPECT_EQ(q("GET /stream?id=0123456789abcdeff HTTP/1.1"), "");
    EXPECT_EQ(q("GET /stream?xid=0123456789abcdef HTTP/1.1"), "");
    EXPECT_EQ(q("GET /stream HTTP/1.1\r\nX: ?id=0123456789abcdef\r\n"), "");  // never past the request line
    EXPECT_EQ(q("GET /s?id=0123456789abcdef"), kA);  // n ends it
}

TEST(PrimeTest, HandoverKeepsTheNewPrimeLiveForTheGap)
{
    State s = primeA();
    ASSERT_EQ(s.take(kB, 1000), Take::Pending);
    ASSERT_TRUE(s.give(kA, 1500));
    EXPECT_TRUE(s.live(1500));                       // B's socket is reported only from the next pass
    EXPECT_EQ(s.take(kC, 1600), Take::Pending);      // a third phone waits for B's answer, never at once
    State t;
    const uint32_t h = t.handovers();
    t.claim(kA);
    EXPECT_EQ(t.handovers(), h + 1);  // a claim demotes the clients that controlled while none was stored
}

TEST(PrimeTest, LivenessAndStellariumDoNotForceARefetch)
{
    State s = primeA();
    const uint32_t c = s.changes();
    s.primeLive(false, 2000);
    s.primeLive(true, 2100);
    s.stellarium(Kind::Goto, 2200);
    EXPECT_EQ(s.changes(), c);  // the push body changes (live, stel); n, which makes the page GET its role, does not
}
