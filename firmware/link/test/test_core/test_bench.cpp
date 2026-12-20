// The sky test (m21 t02): core/Bench, the test session fields, GuideAuto's bench input.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "core/Bench.hpp"
#include "core/Darks.hpp"
#include "core/Guide.hpp"
#include "core/Optics.hpp"
#include "core/Session.hpp"
#include "core/Sky.hpp"

using namespace bridge;

namespace
{
bool sameSite(const OpticsSite &a, const OpticsSite &b)
{
    return a.hasLat == b.hasLat && a.hasLon == b.hasLon && a.lat == b.lat && a.lon == b.lon;
}
std::string line(const BenchInfo &b)
{
    char buf[160];
    return benchLine(b, buf, sizeof(buf)) ? std::string(buf) : std::string();
}
}  // namespace

TEST(Bench, LocNeverWidens)
{
    const double lat = 41.73, lon = 28.96;
    for (uint8_t run = kLocOff; run <= kLocExact; ++run)
        for (uint8_t global = kLocOff; global <= kLocExact; ++global)
        {
            const uint8_t eff     = benchLoc(run, global);
            const OpticsSite site = opticsSite(eff, true, lat, true, lon);
            // What the result lets out, filtered again by either mode, stays as it is: it holds no more than either.
            for (uint8_t side : {run, global})
                EXPECT_TRUE(sameSite(opticsSite(side, site.hasLat, site.lat, site.hasLon, site.lon), site))
                    << int(run) << " " << int(global);
        }
    // The widest mode that fits under both.
    EXPECT_EQ(benchLoc(kLocLat, kLocExact), kLocLat);
    EXPECT_EQ(benchLoc(kLocExact, kLocFuzzy), kLocFuzzy);
    EXPECT_EQ(benchLoc(kLocExact, kLocExact), kLocExact);
    EXPECT_EQ(benchLoc(kLocLat, kLocLat), kLocLat);
    EXPECT_EQ(benchLoc(kLocFuzzy, kLocLat), kLocOff);
    EXPECT_EQ(benchLoc(kLocLat, kLocFuzzy), kLocOff);
    EXPECT_EQ(benchLoc(kLocOff, kLocExact), kLocOff);
    EXPECT_EQ(benchLoc(kLocExact, kLocOff), kLocOff);
    // Unset: the global setting; a run value out of range (a card) fails closed.
    for (uint8_t g = kLocOff; g <= kLocExact; ++g)
        EXPECT_EQ(benchLoc(kLocUnset, g), g);
    EXPECT_EQ(benchLoc(7, kLocExact), kLocOff);
    EXPECT_FALSE(opticsSite(kLocUnset, true, lat, true, lon).hasLat);
}

TEST(Bench, LocNames)
{
    uint8_t m = 99;
    const char *names[] = {"off", "fuzzy", "lat", "exact"};
    for (uint8_t i = 0; i < 4; ++i)
    {
        EXPECT_TRUE(benchLocOf(names[i], m));
        EXPECT_EQ(m, i);
    }
    for (const char *bad : {"", "Off", "latitude", "exact ", "none"})
        EXPECT_FALSE(benchLocOf(bad, m)) << bad;
}

TEST(Bench, Pairs)
{
    const BenchPair *p = nullptr;
    ASSERT_EQ(benchPairs(BenchTest::Short, p), 1);
    EXPECT_EQ(p[0].exp, 10);
    EXPECT_EQ(p[0].gain, 2);
    ASSERT_EQ(benchPairs(BenchTest::Long, p), 6);
    const BenchPair want[] = {{10, 2}, {10, 4}, {20, 2}, {20, 4}, {25, 2}, {25, 4}};
    for (int i = 0; i < 6; ++i)
    {
        EXPECT_EQ(p[i].exp, want[i].exp) << i;
        EXPECT_EQ(p[i].gain, want[i].gain) << i;
    }
    EXPECT_EQ(kBenchCount, 10);
}

TEST(Bench, LineFormatAndRoundTrip)
{
    BenchInfo b;
    b.test   = BenchTest::Long;
    b.tryN   = 1;
    b.pair   = 3;
    b.n      = 6;
    b.loc    = kLocLat;
    b.finder = true;
    b.end    = BenchEnd::Tracking;
    EXPECT_EQ(line(b), "bench: test=long try=1 pair=3/6 loc=lat field=NPS1 campos=finder end=tracking meth=oafe-bench 1\n");
    BenchInfo r;
    ASSERT_TRUE(parseBenchLine(line(b).c_str(), r));
    EXPECT_EQ(line(r), line(b));
    const char *ends[] = {"run", "ok", "tracking", "cancel", "error", "retried"};
    for (int e = 0; e < 6; ++e)
        for (uint8_t loc = kLocOff; loc <= kLocExact; ++loc)
        {
            BenchInfo s;
            s.tryN = 2;
            s.loc  = loc;
            s.end  = static_cast<BenchEnd>(e);
            const std::string l = line(s);
            ASSERT_NE(l.find(std::string("end=") + ends[e]), std::string::npos);
            BenchInfo back;
            ASSERT_TRUE(parseBenchLine(l.c_str(), back)) << l;
            EXPECT_EQ(line(back), l);
        }
    // Out of range: nothing written.
    BenchInfo bad;
    bad.pair = 2;  // of 1
    EXPECT_EQ(line(bad), "");
    bad      = BenchInfo{};
    bad.loc  = kLocUnset;
    EXPECT_EQ(line(bad), "");
    char tiny[20];
    EXPECT_EQ(benchLine(BenchInfo{}, tiny, sizeof(tiny)), 0u);
}

TEST(Bench, VersionInTheLine)
{
    EXPECT_STREQ(kBenchVer, "oafe-bench 1");
    EXPECT_LE(std::strlen("BENCHVER"), 8u);  // a FITS key
    BenchInfo b, r;
    EXPECT_EQ(b.ver, 1);
    ASSERT_TRUE(parseBenchLine(line(b).c_str(), r));
    EXPECT_EQ(r.ver, 1);
    // A later version is read as it is written; a line with no meth parses as version 0 and is written back without one.
    ASSERT_TRUE(parseBenchLine("bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok meth=oafe-bench 2\r\n", r));
    EXPECT_EQ(r.ver, 2);
    EXPECT_NE(line(r).find("meth=oafe-bench 2\n"), std::string::npos);
    ASSERT_TRUE(parseBenchLine("bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok\n", r));
    EXPECT_EQ(r.ver, 0);
    EXPECT_EQ(line(r).find("meth="), std::string::npos);
    // A meth that is not ours or out of range is refused whole.
    for (const char *m : {" meth=oafe-bench", " meth=oafe-bench 0", " meth=oafe-bench 256", " meth=oafe-bench x", " meth=other 1"})
        EXPECT_FALSE(parseBenchLine((std::string("bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok") + m + "\n").c_str(), r)) << m;
}

TEST(Bench, LastLineWinsAndResultLinesNever)
{
    const std::string text = "target=BENCH-NPS1\n"
                             "bench: test=short try=1 pair=1/1 loc=exact field=NPS1 campos=eyepiece end=run\n"
                             "frames: 10\n"
                             "bench: test=short try=1 pair=1/1 loc=off field=NPS1 campos=eyepiece end=retried\r\n"
                             "bench result: stars=12 fwhm=3.1 loc=exact end=ok\n"
                             "xbench: test=long try=2 pair=6/6 loc=exact field=NPS1 campos=finder end=ok\n";
    BenchInfo b;
    ASSERT_TRUE(parseBenchLine(text.c_str(), b));
    EXPECT_EQ(b.loc, kLocOff);
    EXPECT_EQ(b.end, BenchEnd::Retried);
    EXPECT_FALSE(b.finder);
    // A later key (versioning) is allowed after end=.
    ASSERT_TRUE(parseBenchLine(
        "bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok meth=oafe-bench 1\n", b));
    EXPECT_EQ(b.loc, kLocLat);
    EXPECT_FALSE(parseBenchLine("no lines here\n", b));
    EXPECT_FALSE(parseBenchLine("", b));
}

TEST(Bench, UntrustedLinesRefused)
{
    const char *bad[] = {
        "bench: test=medium try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=3 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=0 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=1 pair=2/1 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=1 pair=1/7 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=1 pair=0/1 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=-1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=1 pair=1/1 loc=home field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=1 pair=1/1 loc=lat field=NPS2 campos=eyepiece end=ok",
        "bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=prime end=ok",
        "bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=done",
        "bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=okX",
        "bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece",
        "bench: test=short\ntry=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok",
        "bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok;\nmore",
    };
    for (const char *l : bad)
    {
        BenchInfo b;
        EXPECT_FALSE(parseBenchLine(l, b)) << l;
    }
    // An over-long line is refused, not cut.
    std::string longLine = "bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok ";
    longLine += std::string(200, 'x');
    BenchInfo b;
    EXPECT_FALSE(parseBenchLine(longLine.c_str(), b));
}

TEST(Bench, OffRunCarriesNoAltitude)
{
    PhotResult r{};
    r.ok     = true;
    r.sqm    = 20.4f;
    r.zp     = 18.3f;
    r.rms    = 0.1f;
    r.nStars = 14;
    char buf[200];
    // Shot: the test's own choice replaces the global setting (user 2026-12-20). Off: neither alt= nor altb=, whatever
    // the global.
    for (uint8_t global : {kLocOff, kLocLat, kLocFuzzy, kLocExact})
    {
        const uint8_t eff = benchShotLoc(kLocOff, global);
        ASSERT_GT(skyLine(skyCardsOf(r, benchAlt(true, eff, 43.4), skyWholeAlt(eff)), buf, sizeof(buf)), 0u);
        EXPECT_EQ(std::strstr(buf, "alt"), nullptr) << buf;
    }
    // Latitude only (the prompt's default) under the default global Off: the band, no whole altitude.
    const uint8_t lat = benchShotLoc(kLocLat, kLocOff);
    EXPECT_EQ(lat, kLocLat);
    ASSERT_GT(skyLine(skyCardsOf(r, benchAlt(true, lat, 43.4), skyWholeAlt(lat)), buf, sizeof(buf)), 0u);
    EXPECT_NE(std::strstr(buf, "altb=40"), nullptr) << buf;
    EXPECT_EQ(std::strstr(buf, " alt="), nullptr) << buf;
    // Exact under a global Off: the whole altitude too; unset: the global.
    EXPECT_EQ(benchShotLoc(kLocExact, kLocOff), kLocExact);
    EXPECT_EQ(benchShotLoc(kLocUnset, kLocFuzzy), kLocFuzzy);
    // A re-stack narrows: a Latitude only test re-stacked under a global Off loses its altitude.
    EXPECT_TRUE(std::isnan(benchAlt(true, benchLoc(kLocLat, kLocOff), 43.4)));
    // A normal session with the global Off keeps its band (m18).
    EXPECT_EQ(benchAlt(false, kLocOff, 43.4), 43.4);
    ASSERT_GT(skyLine(skyCardsOf(r, benchAlt(false, kLocOff, 43.4), skyWholeAlt(kLocOff)), buf, sizeof(buf)), 0u);
    EXPECT_NE(std::strstr(buf, "altb=40"), nullptr) << buf;
}

TEST(Bench, SessionPostNeverSetsBenchOrLoc)
{
    SessionStart q{};
    EXPECT_FALSE(q.bench);
    EXPECT_EQ(q.loc, kLocUnset);
    const char body[] = R"({"exp":10,"count":10,"gain":2,"bench":true,"loc":"exact"})";
    bool stack        = true;
    q.bench           = true;
    q.loc             = kLocExact;
    const SessionPost v = sessionPostVerdict(body, sizeof(body) - 1, q, stack);
    if (v == SessionPost::Start)
    {
        EXPECT_FALSE(q.bench);
        EXPECT_EQ(q.loc, kLocUnset);
    }
    else
        EXPECT_EQ(v, SessionPost::BadRequest);
}

// Guiding and dither are off for a test session: GuideAuto never guides while one runs, at either position, with or
// without Keep centred; a dither rides only on a running guider, so none goes either.
TEST(Bench, GuideAutoNeverGuidesATestSession)
{
    constexpr uint32_t kSettle = 5000;
    for (int finder = 0; finder < 2; ++finder)
        for (int keep = 0; keep < 2; ++keep)
            for (int live = 0; live < 2; ++live)
            {
                GuideAuto a;
                a.mount(XuMount::Tracking, 100, 150, false);
                GuideAutoIn in{};
                in.on      = true;
                in.camera  = true;
                in.cal     = true;
                in.session = true;
                in.finder  = finder;
                in.keep    = keep;
                in.live    = live;
                // The same input without the test guides (or is live at the finder): only the flag stops it.
                GuideAuto b = a;
                EXPECT_EQ(b.decide(in, 150 + kSettle, kSettle), !(finder && live));
                in.bench = true;
                EXPECT_FALSE(a.decide(in, 150 + kSettle, kSettle));
                EXPECT_NE(a.state(), GuideAutoState::Guiding);
                EXPECT_FALSE(a.decide(in, 150 + 10 * kSettle, kSettle));
            }
    // When the test ends, guiding comes back after the settle time, as after any other job.
    GuideAuto a;
    a.mount(XuMount::Tracking, 100, 150, false);
    GuideAutoIn in{};
    in.on = in.camera = in.cal = in.session = in.bench = true;
    EXPECT_FALSE(a.decide(in, 10000, kSettle));
    EXPECT_EQ(a.state(), GuideAutoState::Busy);
    in.bench = false;
    EXPECT_FALSE(a.decide(in, 11000, kSettle));
    EXPECT_TRUE(a.decide(in, 11000 + kSettle, kSettle));
}

// ---- t03: the batch, the repeat and the result ----

namespace
{
LastFix fixAt(double raOffDeg, double decOffArcmin)
{
    LastFix f;
    f.have   = true;
    f.centre = RaDec{kBenchRa + raOffDeg, kBenchDec + decOffArcmin / 60};
    f.ageMs  = 30000;
    return f;
}
BenchPost post(const std::string &b, BenchReq &r) { return benchPostVerdict(b.c_str(), b.size(), r); }
const char *kId = "BENCH-NPS1_10s_x2_n10_20261220213000";
std::string result(const std::string &meas, const std::string &night = "2026-12-20", const std::string &id = kId)
{
    return "{\"result\":{\"night\":\"" + night + "\",\"id\":\"" + id + "\",\"meas\":{" + meas + "}}}";
}
const std::string kMeasOk =
    "\"stars\":120,\"fwhm\":3.25,\"fwhmpx\":2.1,\"bg\":12.5,\"noise\":1.75,\"snr\":40.5,\"lim\":0.031,\"limmag\":12.4,"
    "\"sqm\":20.41,\"limz\":12.54,\"sqmz\":20.55,\"am\":1.55";
const std::string kZ = ",\"sqm\":20,\"limz\":12,\"sqmz\":20,\"am\":1.5";  // the zenith keys of the refusal bodies
}  // namespace

TEST(Bench, PointedNeedsAFreshUnmovedFixNearTheField)
{
    EXPECT_TRUE(benchPointed(fixAt(0, 0)));
    EXPECT_TRUE(benchPointed(fixAt(0, 4.5)));
    EXPECT_TRUE(benchPointed(fixAt(1.0, 0)));   // 1 deg of RA at Dec +89 is ~1' on the sky
    EXPECT_FALSE(benchPointed(fixAt(0, 6)));    // 6' off
    EXPECT_FALSE(benchPointed(fixAt(10.0, 0)));  // ~10' off along the RA circle
    LastFix f = fixAt(0, 0);
    f.ageMs   = kBenchFixMaxMs + 1;  // older than 2 min
    EXPECT_FALSE(benchPointed(f));
    f       = fixAt(0, 0);
    f.moved = true;  // a client move or STOP since
    EXPECT_FALSE(benchPointed(f));
    EXPECT_FALSE(benchPointed(LastFix{}));  // no fix
    f.moved = false;
    f.centre = RaDec{NAN, NAN};
    EXPECT_FALSE(benchPointed(f));
}

TEST(Bench, PointedAfterACentre)
{
    LastFix f = fixAt(0, 3);
    for (const char *ok : {"done", "rounds", "diverging"})
    {
        f.centreEnd = ok;
        EXPECT_TRUE(benchPointed(f)) << ok;
    }
    for (const char *no : {"run", "stopped", "trackoff", "far", "move"})
    {
        f.centreEnd = no;
        EXPECT_FALSE(benchPointed(f)) << no;
    }
    f           = fixAt(0, 6);
    f.centreEnd = "rounds";
    EXPECT_FALSE(benchPointed(f));  // rounds, but not close by
}

TEST(Bench, TargetMovedSinceTheFix)
{
    LastFix f = fixAt(0, 0);
    f.tgtKnown = true;
    f.tgt      = RaDec{189.5, 88.7};  // the mount's own frame: never compared with NPS1
    EXPECT_FALSE(benchTargetMoved(f, true, RaDec{189.5, 88.7}));
    EXPECT_FALSE(benchTargetMoved(f, true, RaDec{189.5 + 0.5 / 3600, 88.7}));  // under an arcsecond at +88.7
    EXPECT_TRUE(benchTargetMoved(f, true, RaDec{83.8, -5.4}));                  // an LCD GoTo elsewhere
    EXPECT_TRUE(benchTargetMoved(f, true, RaDec{189.5, 88.7 + 2.0 / 3600}));    // 2"
    EXPECT_TRUE(benchTargetMoved(f, true, RaDec{NAN, 88.7}));
    EXPECT_FALSE(benchTargetMoved(f, false, RaDec{83.8, -5.4}));  // no reply now: not known
    f.tgtKnown = false;
    EXPECT_FALSE(benchTargetMoved(f, true, RaDec{83.8, -5.4}));   // none at the fix (an older Drive)
}

TEST(Bench, EndVerdict)
{
    EXPECT_TRUE(benchTrackingLost(true, false, false));   // an LCD STOP: idle
    EXPECT_TRUE(benchTrackingLost(false, false, true));   // a client move or STOP since the start
    EXPECT_FALSE(benchTrackingLost(true, true, false));   // tracking
    EXPECT_FALSE(benchTrackingLost(false, false, false)); // no reply says nothing
    // hw/Bench's own stop sets the hold's cancel too: tracking wins.
    EXPECT_EQ(benchRunEnd(true, true, false), BenchEnd::Tracking);
    EXPECT_EQ(benchRunEnd(false, true, false), BenchEnd::Cancel);
    EXPECT_EQ(benchRunEnd(false, false, false), BenchEnd::Error);
    EXPECT_EQ(benchRunEnd(false, false, true), BenchEnd::Ok);
}

TEST(Bench, RepeatOnceForTheShortTestOnly)
{
    EXPECT_TRUE(benchRepeat(BenchTest::Short, 1, BenchEnd::Ok, "fewstars"));
    EXPECT_FALSE(benchRepeat(BenchTest::Short, 2, BenchEnd::Ok, "fewstars"));  // once
    EXPECT_FALSE(benchRepeat(BenchTest::Long, 1, BenchEnd::Ok, "fewstars"));
    EXPECT_FALSE(benchRepeat(BenchTest::Short, 1, BenchEnd::Ok, ""));
    EXPECT_FALSE(benchRepeat(BenchTest::Short, 1, BenchEnd::Ok, "nodark"));
    EXPECT_FALSE(benchRepeat(BenchTest::Short, 1, BenchEnd::Ok, nullptr));
    EXPECT_FALSE(benchRepeat(BenchTest::Short, 1, BenchEnd::Tracking, "fewstars"));
    EXPECT_FALSE(benchRepeat(BenchTest::Short, 1, BenchEnd::Cancel, "fewstars"));
}

TEST(Bench, StartBody)
{
    BenchReq r;
    ASSERT_EQ(post("{\"test\":\"long\",\"loc\":\"exact\",\"time\":\"20261220T213000Z\",\"tz\":60}", r), BenchPost::Start);
    EXPECT_EQ(r.test, BenchTest::Long);
    EXPECT_EQ(r.loc, kLocExact);
    EXPECT_STREQ(r.time, "20261220T213000Z");
    EXPECT_EQ(r.tzMin, 60);
    ASSERT_EQ(post("{\"test\":\"short\",\"loc\":\"lat\"}", r), BenchPost::Start);
    EXPECT_EQ(r.test, BenchTest::Short);
    EXPECT_EQ(r.loc, kLocLat);
    EXPECT_STREQ(r.time, "");
    EXPECT_EQ(r.tzMin, kSessionTzNone);
    for (const char *bad : {"{\"test\":\"mid\",\"loc\":\"lat\"}", "{\"test\":\"short\"}", "{\"loc\":\"lat\"}",
                            "{\"test\":\"short\",\"loc\":\"home\"}", "{\"test\":\"short\",\"loc\":\"lat\",\"time\":\"x\"}",
                            "{\"test\":\"short\",\"loc\":\"lat\",\"tz\":900}", "{\"test\":1,\"loc\":\"lat\"}",
                            "{\"test\":\"short\",\"loc\":\"lat\",\"tz\":1.5}", "{}", "", "[]"})
        EXPECT_EQ(post(bad, r), BenchPost::BadRequest) << bad;
}

TEST(Bench, ResultBody)
{
    BenchReq r;
    ASSERT_EQ(post(result(kMeasOk), r), BenchPost::Result);
    EXPECT_STREQ(r.night, "2026-12-20");
    EXPECT_STREQ(r.id, kId);
    EXPECT_EQ(r.meas[kMeasStars], 120);
    EXPECT_DOUBLE_EQ(r.meas[kMeasLimMag], 12.4);
    // null and an exponent are fine; keys in any order, spaces between tokens.
    ASSERT_EQ(post(" { \"result\" : { \"meas\" : { \"limmag\" : null , \"lim\":3.1e-2,\"snr\":null,\"noise\":1,\"bg\":-0.5,"
                   "\"fwhmpx\":2,\"fwhm\":null,\"stars\":0,\"am\":null,\"sqmz\":null,\"limz\":null,\"sqm\":19 }, "
                   "\"id\":\"" + std::string(kId) + "\",\"night\":\"NODATE\" } } ",
                   r),
              BenchPost::Result);
    EXPECT_TRUE(std::isnan(r.meas[kMeasLimMag]));
    EXPECT_TRUE(std::isnan(r.meas[kMeasAm]));
    EXPECT_DOUBLE_EQ(r.meas[kMeasSqm], 19);
    EXPECT_DOUBLE_EQ(r.meas[kMeasLim], 0.031);
    EXPECT_STREQ(r.night, "NODATE");
}

TEST(Bench, ResultBodyRefusals)
{
    BenchReq r;
    const std::vector<std::string> bad = {
        result(kMeasOk + ",\"extra\":1"),                                     // an extra measure key
        "{\"result\":{\"night\":\"2026-12-20\",\"id\":\"" + std::string(kId) + "\",\"meas\":{" + kMeasOk + "},\"x\":1}}",
        "{\"result\":{\"night\":\"2026-12-20\",\"id\":\"" + std::string(kId) + "\",\"meas\":{" + kMeasOk + "}},\"x\":1}",
        result("\"stars\":120,\"fwhm\":3.25,\"fwhmpx\":2.1,\"bg\":12.5,\"noise\":1.75,\"snr\":40.5,\"lim\":0.031"),  // one missing
        result(kMeasOk + ",\"stars\":1"),                                     // a duplicate
        result("\"stars\":NaN,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":120,\"fwhm\":Infinity,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":120,\"fwhm\":1e999,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":120,\"fwhm\":0x10,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":\"120\",\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":12.5,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":120,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":99" + kZ),  // range
        result("\"stars\":-1,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":120,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":+0.1,\"limmag\":12" + kZ),
        result("\"stars\":120,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":.1,\"limmag\":12" + kZ),
        result(kMeasOk, "2026-12-20", "../BENCH-NPS1_10s_x2_n10_20261220213000"),  // a path
        result(kMeasOk, "2026-12-20", "BENCH-NPS1_10s_x2_n10_20261220213000/x"),
        result(kMeasOk, "2026-12-20", "M42_10s_x2_n10_20261220213000"),            // not a test run
        result(kMeasOk, "2026-12-20", "DARK_10s_x2_n10_20261220213000"),
        result(kMeasOk, "2026-13-40"),                                            // not a night
        result(kMeasOk, "../OAFE"),
        result(kMeasOk, "2026-12-20", "BENCH-NPS1_10s_x2_n10_2026122\\u0030213000"),  // an escape
        result(kMeasOk) + "x",                                                    // trailing text
        result(kMeasOk).substr(0, result(kMeasOk).size() - 1),                    // cut short
        "{\"result\":1}",
        // Tokens longer than the parser's buffer: refused, never written past it.
        result("\"stars\":120,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0." +
               std::string(70, '1') + ",\"limmag\":12" + kZ),
        result("\"stars\":" + std::string(64, '1') + ",\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,"
               "\"lim\":0.1,\"limmag\":12" + kZ),
        result("\"stars\":120,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":1." +
               std::string(36, '0') + "e-" + std::string(30, '0') + "1,\"limmag\":12" + kZ),
        "{\"result\":{\"night\":\"2026-12-20\",\"id\":\"" + std::string(kId) + "\"}}",  // no meas
        result("\"stars\":120,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12"),  // no zenith
        result("\"stars\":120,\"fwhm\":3,\"fwhmpx\":2,\"bg\":1,\"noise\":1,\"snr\":4,\"lim\":0.1,\"limmag\":12,"
               "\"sqm\":20,\"limz\":12,\"sqmz\":20,\"am\":0.5"),  // an airmass under 1
    };
    for (const auto &b : bad)
        EXPECT_EQ(post(b, r), BenchPost::BadRequest) << b;
}

TEST(Bench, ResultLine)
{
    double m[kBenchMeasN] = {120, 3.25, 2.1, 12.5, 1.75, 40.5, 0.031, NAN, 20.41, NAN, NAN, 1.55};
    char out[320];
    const size_t n = benchResultLine(m, out, sizeof(out));
    ASSERT_GT(n, 0u);
    EXPECT_STREQ(out, "bench result: stars=120 fwhm=3.25 fwhmpx=2.1 bg=12.5 noise=1.75 snr=40.5 lim=0.031 limmag=- "
                      "sqm=20.41 limz=- sqmz=- am=1.55 meas=oafe-measure 1\n");
    EXPECT_EQ(n, std::strlen(out));
    // Never a bench: line.
    BenchInfo b;
    EXPECT_FALSE(parseBenchLine(out, b));
    EXPECT_EQ(benchResultLine(m, out, 40), 0u);  // does not fit
    // The widest values still fit the Link's 320-byte line (hw/Bench).
    double w[kBenchMeasN];
    for (double &v : w)
        v = -1.23456789e-300;
    EXPECT_GT(benchResultLine(w, out, sizeof(out)), 0u);
}

TEST(Bench, StatusJson)
{
    const char *ids[] = {"BENCH-NPS1_10s_x2_n10_20261220213000", "BENCH-NPS1_10s_x2_n10_20261220213500"};
    BenchStatus s;
    s.state     = "done";
    s.tryN      = 2;
    s.pair      = 1;
    s.sessions  = ids;
    s.nSessions = 2;
    s.end       = BenchEnd::Ok;
    char out[512];
    ASSERT_TRUE(benchStatusJson(s, out, sizeof(out)));
    EXPECT_STREQ(out, "{\"state\":\"done\",\"test\":\"short\",\"try\":2,\"pair\":1,\"n\":1,\"sessions\":["
                      "\"BENCH-NPS1_10s_x2_n10_20261220213000\",\"BENCH-NPS1_10s_x2_n10_20261220213500\"],\"end\":\"ok\"}");
    BenchStatus f;
    f.state   = "failed";
    f.test    = BenchTest::Long;
    f.n       = 6;
    f.err     = "nodark";
    f.missing = "25x2,25x4";
    ASSERT_TRUE(benchStatusJson(f, out, sizeof(out)));
    EXPECT_STREQ(out, "{\"state\":\"failed\",\"test\":\"long\",\"try\":1,\"pair\":0,\"n\":6,\"sessions\":[],\"end\":\"run\","
                      "\"err\":\"nodark\",\"missing\":\"25x2,25x4\"}");
    EXPECT_FALSE(benchStatusJson(f, out, 40));
}

TEST(Bench, DarksBenchKeepsTheListAndItsMarks)
{
    DarksReq q{};
    const std::string chk = "{\"check\":true,\"bench\":\"long\"}", st = "{\"start\":true,\"bench\":\"short\"}";
    ASSERT_EQ(darksPostVerdict(chk.c_str(), chk.size(), q), DarksPost::Check);
    EXPECT_TRUE(q.hasBench);
    EXPECT_EQ(q.bench, BenchTest::Long);
    ASSERT_EQ(darksPostVerdict(st.c_str(), st.size(), q), DarksPost::Start);
    EXPECT_TRUE(q.hasBench);
    EXPECT_EQ(q.bench, BenchTest::Short);
    for (const char *bad : {"{\"check\":true,\"bench\":\"mid\"}", "{\"check\":true,\"bench\":\"long\",\"exp\":10,\"gain\":2}",
                            "{\"stop\":true,\"bench\":\"long\"}", "{\"frames\":10,\"bench\":\"long\"}",
                            "{\"bench\":\"long\"}", "{\"check\":true,\"bench\":1}", "{\"start\":true,\"bench\":1}",
                            "{\"start\":true,\"bench\":true}", "{\"check\":true,\"bench\":null}",
                            "{\"check\":true,\"bench\":1.5}"})
    {
        const std::string b = bad;
        EXPECT_EQ(darksPostVerdict(b.c_str(), b.size(), q), DarksPost::BadRequest) << bad;
    }
    DarkPlan list{}, out{};
    ASSERT_TRUE(darkPairsParse("5x1,15x8", list));  // the user's own list
    list.frames = 12;
    const DarkPlan before = list;
    EXPECT_FALSE(darkPlanOf(list, false, DarkPair{}, true, BenchTest::Long, out));  // the marks stay
    ASSERT_EQ(out.n, kBenchPairsMax);
    EXPECT_EQ(out.pair[4].exp, 25);
    EXPECT_EQ(out.pair[4].gain, 2);
    EXPECT_EQ(out.frames, 12);
    EXPECT_FALSE(darkPlanOf(list, false, DarkPair{}, true, BenchTest::Short, out));
    ASSERT_EQ(out.n, 1);
    EXPECT_EQ(out.pair[0].exp, 10);
    EXPECT_FALSE(darkPlanOf(list, true, DarkPair{20, 4}, false, BenchTest::Short, out));
    EXPECT_TRUE(darkPlanOf(list, false, DarkPair{}, false, BenchTest::Short, out));  // the whole list: its marks
    EXPECT_EQ(out.n, 2);
    char a[kDarkPairsTextMax], b[kDarkPairsTextMax];
    ASSERT_TRUE(darkPairsText(before, a, sizeof(a)) && darkPairsText(list, b, sizeof(b)));
    EXPECT_STREQ(a, b);  // the user's list unchanged
    DarkChecks c;
    const uint32_t s = c.add(false, DarkPair{}, true, BenchTest::Long);
    DarkCheckReq got{};
    ASSERT_TRUE(c.take(got));
    EXPECT_EQ(got.seq, s);
    EXPECT_TRUE(got.hasBench);
    EXPECT_EQ(got.bench, BenchTest::Long);
}

TEST(Bench, RestackKeepsTheRunsOwnVersion)
{
    // A re-stack stamps BENCHVER from the run's own `bench:` line, never today's kBenchVer; no meth= means none.
    char buf[24];
    BenchInfo b;
    ASSERT_TRUE(parseBenchLine("bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok\n", b));
    EXPECT_EQ(benchVerText(b.ver, buf, sizeof(buf)), nullptr);
    ASSERT_TRUE(parseBenchLine("bench: test=short try=1 pair=1/1 loc=lat field=NPS1 campos=eyepiece end=ok "
                               "meth=oafe-bench 7\n", b));
    EXPECT_STREQ(benchVerText(b.ver, buf, sizeof(buf)), "oafe-bench 7");
    EXPECT_STREQ(benchVerText(BenchInfo{}.ver, buf, sizeof(buf)), kBenchVer);  // a fresh run: today's version
    EXPECT_EQ(benchVerText(1, buf, 4), nullptr);                               // does not fit
}

TEST(Bench, FirstTryStaysTheResultUnlessTheRepeatIsWhole)
{
    EXPECT_EQ(benchFirstTryEnd(BenchEnd::Ok), BenchEnd::Retried);
    for (BenchEnd e : {BenchEnd::Tracking, BenchEnd::Cancel, BenchEnd::Error})
        EXPECT_EQ(benchFirstTryEnd(e), BenchEnd::Ok);
}
