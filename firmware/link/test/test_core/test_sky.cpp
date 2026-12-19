// The sky meter's session end (m18 t03): core/Sky.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/Calib.hpp"
#include "core/Fits.hpp"
#include "core/Photometry.hpp"
#include "core/Session.hpp"
#include "core/Sky.hpp"
#include "core/Solve.hpp"

using namespace bridge;

namespace
{
PhotResult measured()
{
    PhotResult r{};
    r.ok     = true;
    r.sqm    = 20.414f;
    r.zp     = 18.321f;
    r.rms    = 0.118f;
    r.nStars = 14;
    r.flags  = kSkyMoon | kSkyFloor;
    return r;
}

// A light stack's header with the optics and the sky cards, as hw/Session writes it; "" when fitsHeader refuses it.
std::string stackHeader(const SkyCards *sky)
{
    FitsOptics o{100.8, 76, 1.4, 2.87, "76/700 mm", "afocal, eyepiece 25 mm, camera lens 3.6 mm"};
    o.telFocal = 700;
    o.eyepFl   = 25;
    o.camLens  = 3.6;
    std::snprintf(o.camPos, sizeof(o.camPos), "eyepiece");
    FitsHeader f{-32, 1280, 948, 10, 4, "2026-12-19T21:03:04", "M42", "GRBG", "LIGHT", 20, "OV5640", "OAFE Link",
                 "line one\nline two", &o, 1234, "b2ispB", "notemp"};
    f.bias    = 16.25;
    f.die     = 45;
    f.binning = 2;
    f.objRa   = "05 35 17.3";
    f.objDec  = "-05 23 28";
    f.sky     = sky;
    char buf[kFitsHeaderMax];
    const size_t n = fitsHeader(f, buf, sizeof(buf));
    return std::string(buf, n);
}

std::string card(const std::string &h, const char *key)
{
    char v[72];
    return fitsCard(h.data(), h.size(), key, v, sizeof(v)) ? v : "<none>";
}

std::string line(const SkyCards &c)
{
    char buf[200];
    const size_t n = skyLine(c, buf, sizeof(buf));
    return std::string(buf, n);
}
}  // namespace

TEST(SkyTest, LineRoundtrip)
{
    const SkyCards c = skyCardsOf(measured(), 43.4, true);
    const std::string l = line(c);
    EXPECT_EQ(l, "sky: sqm=20.41 zp=18.32 n=14 rms=0.12 alt=43 altb=40 flags=moon,floor meth=oafe-sky 1\n");
    SkyCards b;
    ASSERT_TRUE(skyLineParse(l.c_str(), true, b));
    EXPECT_EQ(line(b), l);
    EXPECT_EQ(card(stackHeader(&b), "SKYMAG"), "20.41");

    // No master dark: the zero point stays, no sky value, the reason said.
    PhotResult nd = measured();
    nd.sqm = nd.rms = NAN;
    nd.flags        = kSkyNoDark;
    std::snprintf(nd.reason, sizeof(nd.reason), "nodark");
    const std::string l2 = line(skyCardsOf(nd, NAN, true));
    EXPECT_EQ(l2, "sky: zp=18.32 n=14 flags= err=nodark meth=oafe-sky 1\n");
    ASSERT_TRUE(skyLineParse(l2.c_str(), true, b));
    EXPECT_EQ(line(b), l2);
    EXPECT_EQ(line(skyCardsErr("fewstars")), "sky: flags= err=fewstars meth=oafe-sky 1\n");

    // The text is untrusted: anything off is not copied.
    for (const char *bad : {"sky: flags=it's meth=oafe-sky 1", "sky: flags=sun meth=oafe-sky 1",
                            "sky: sqm=99 flags= meth=oafe-sky 1", "sky: sqm=abc flags= meth=oafe-sky 1",
                            "sky: flags= err=\"x\" meth=oafe-sky 1", "sky: flags= meth=oafe-sky 2",
                            "sky: n=3.5 flags= meth=oafe-sky 1", "sky: altb=45 flags= meth=oafe-sky 1",
                            "sky: zp=18 meth=oafe-sky 1", "sky meter: frame 0012: nomatch",
                            "sky: flags= meth=oafe-sky 1\nmore"})
        EXPECT_FALSE(skyLineParse(bad, true, b)) << bad;
    EXPECT_TRUE(skyLineParse("sky: flags=floor,moon meth=oafe-sky 1\r\n", true, b));
    EXPECT_STREQ(b.flags, "moon,floor");
}

TEST(SkyTest, RestackCopiesSky)
{
    // The session text with a re-stack block after the first one (hw/Session reads it line by line, the last sky: wins).
    const char *text = "target=M42\nsky meter: frame 0020: nomatch, the frame before\n"
                       "sky: sqm=19.80 zp=18.00 n=9 rms=0.20 alt=61 altb=60 flags= meth=oafe-sky 1\n"
                       "stack=done\nrestack=2026-12-20T08:00:00\nstack=done\n";
    SkyCards got;
    bool any = false;
    for (const char *p = text; *p;)
    {
        const size_t n = std::strcspn(p, "\n");
        const std::string l(p, n + (p[n] == '\n'));
        SkyCards c;
        if (skyLineParse(l.c_str(), false, c))  // location Off today: the band only
            got = c, any = true;
        p += l.size();
    }
    ASSERT_TRUE(any);
    const std::string h = stackHeader(&got);
    ASSERT_EQ(h.size(), kFitsHeaderMax);
    EXPECT_EQ(card(h, "SKYMAG"), "19.80");
    EXPECT_EQ(card(h, "SKYZP"), "18.00");
    EXPECT_EQ(card(h, "SKYNSTAR"), "9");
    EXPECT_EQ(card(h, "SKYALT"), "<none>");
    EXPECT_EQ(card(h, "SKYALTB"), "60");
    EXPECT_EQ(card(h, "SKYMETH"), "oafe-sky 1");
    // A session from before m18: no line, no cards.
    EXPECT_EQ(card(stackHeader(nullptr), "SKYERR"), "<none>");
}

TEST(SkyTest, FailureNeverFailsStack)
{
    // Every way a measurement can end still gives a header the stack can write, with SKYERR and no SKYMAG.
    std::vector<SkyCards> fails;
    for (const char *r : {"nosolve", "nocat", "fewstars", "nodark", "noscale", "busy", "junk\"", ""})
        fails.push_back(skyCardsErr(r));
    PhotResult few{};
    std::snprintf(few.reason, sizeof(few.reason), "fewstars");
    few.flags = kSkyTwilight;
    fails.push_back(skyCardsOf(few, 12.0, false));
    PhotResult odd{};  // a result with an unknown reason never reaches a card as is
    std::snprintf(odd.reason, sizeof(odd.reason), "it's");
    fails.push_back(skyCardsOf(odd, NAN, true));
    PhotResult wild = measured();  // a wild value is dropped, as a re-stack's parse would drop it
    wild.sqm        = 1e30f;
    fails.push_back(skyCardsOf(wild, NAN, true));
    PhotResult wildZp = measured();
    wildZp.zp         = -1e30f;
    fails.push_back(skyCardsOf(wildZp, NAN, true));
    for (const SkyCards &c : fails)
    {
        const std::string h = stackHeader(&c);
        ASSERT_EQ(h.size(), kFitsHeaderMax) << c.err;
        EXPECT_NE(card(h, "SKYERR"), "<none>");
        EXPECT_EQ(card(h, "SKYMAG"), "<none>");
        EXPECT_EQ(card(h, "SKYMETH"), "oafe-sky 1");
        SkyCards back;
        EXPECT_TRUE(skyLineParse(line(c).c_str(), true, back)) << line(c);
    }
    EXPECT_STREQ(fails[4].err, "noscale");
    EXPECT_STREQ(fails[6].err, "nosolve");
    EXPECT_STREQ(fails[9].err, "nosolve");
    EXPECT_TRUE(std::isfinite(fails[10].zp));  // the zero point stays, the sky value goes
    EXPECT_FALSE(std::isfinite(fails[11].zp));
    EXPECT_EQ(card(stackHeader(&fails[0]), "APTDIA"), "76.");  // the aperture: the standard card, no APERTURE
    EXPECT_EQ(card(stackHeader(&fails[0]), "APERTURE"), "<none>");
    bool fallback = false;
    EXPECT_STREQ(skyReasonOf("nomatch", fallback), "nosolve");
    EXPECT_TRUE(fallback);
    EXPECT_STREQ(skyReasonOf("stars", fallback), "nosolve");
    EXPECT_TRUE(fallback);
    EXPECT_STREQ(skyReasonOf("nocatalog", fallback), "nocat");
    EXPECT_FALSE(fallback);
    EXPECT_STREQ(skyReasonOf("busy", fallback), "busy");
    EXPECT_FALSE(fallback);
    EXPECT_STREQ(skyReasonOf("noscale", fallback), "noscale");
    EXPECT_FALSE(fallback);
    EXPECT_STREQ(skyReasonOf("stopped", fallback), "nosolve");
    EXPECT_STREQ(skyCardsErr("noscale").err, "noscale");
}

TEST(SkyTest, AltBandByLocationMode)
{
    // Exact only: Latitude only gets the band like Off and Fuzzy (a whole altitude gives its longitude back).
    EXPECT_TRUE(skyWholeAlt(kLocExact));
    EXPECT_FALSE(skyWholeAlt(kLocLat));
    EXPECT_FALSE(skyWholeAlt(kLocFuzzy));
    EXPECT_FALSE(skyWholeAlt(kLocOff));
    for (const bool whole : {true, false})  // exact, off / fuzzy / lat
    {
        const SkyCards c = skyCardsOf(measured(), 37.6, whole);
        EXPECT_EQ(c.altBand, 30);
        EXPECT_EQ(c.alt, whole ? 38 : kSkyAltNone);
        const std::string h = stackHeader(&c);
        EXPECT_EQ(card(h, "SKYALT"), whole ? "38" : "<none>");
        EXPECT_EQ(card(h, "SKYALTB"), "30");
        EXPECT_EQ(card(h, "SITELAT"), "<none>");  // no site value in the new cards
        EXPECT_EQ(card(h, "SITELONG"), "<none>");
        EXPECT_EQ(line(c).find("alt=38") != std::string::npos, whole);
    }
    EXPECT_EQ(skyCardsOf(measured(), 89.9, true).altBand, 80);
    EXPECT_EQ(skyCardsOf(measured(), -3, true).altBand, -10);
    EXPECT_EQ(skyCardsOf(measured(), NAN, true).altBand, kSkyAltNone);
    // A re-stack narrows a whole altitude to its band when today's mode is off, never widens one.
    SkyCards b;
    ASSERT_TRUE(skyLineParse("sky: alt=38 flags= meth=oafe-sky 1", false, b));
    EXPECT_EQ(b.alt, kSkyAltNone);
    EXPECT_EQ(b.altBand, 30);
    ASSERT_TRUE(skyLineParse("sky: altb=30 flags= meth=oafe-sky 1", true, b));
    EXPECT_EQ(b.alt, kSkyAltNone);
}

TEST(SkyTest, LuminanceCells)
{
    constexpr int w = kCalibW;
    std::vector<uint8_t> raw(2 * w, 100);
    std::vector<float> cal(2 * w, 2.5f);
    std::vector<float> lum(w / 2);
    skyLumRows(raw.data(), cal.data(), w, 100, lum.data());
    EXPECT_TRUE(std::isnan(lum[0]));             // columns 0-63: outside the valid area
    EXPECT_FLOAT_EQ(lum[kCalibValidX0 / 2], 10);  // the sum of four
    raw[w + 201] = kPhotSatAdu;                   // a saturated raw pixel in the second row
    cal[w + 201] = -1;
    skyLumRows(raw.data(), cal.data(), w, 100, lum.data());
    EXPECT_TRUE(std::isnan(lum[100]));
    EXPECT_FLOAT_EQ(lum[101], 10);
    skyLumRows(raw.data(), cal.data(), w, 10, lum.data());  // rows 10-11: above the valid area
    EXPECT_TRUE(std::isnan(lum[300]));
}

TEST(SkyTest, PointingAndAltitude)
{
    const uint32_t utc = 1797800000;  // 2026-12
    char ra[kSessionPointingMax], dec[kSessionPointingMax];
    ASSERT_TRUE(sessionPointing("05:35:17", "-05*23:28", utc, ra, dec));
    RaDec p{};
    ASSERT_TRUE(skyPointing(ra, dec, p));
    RaDec now{};
    ASSERT_TRUE(lxParseRa("05:35:17", 8, now.ra));
    ASSERT_TRUE(lxParseDec("-05*23:28", 9, now.dec));
    const RaDec j = precessToJ2000(now, utc / 86400.0 + 2440587.5);
    EXPECT_LT(skySeparation(p, j) * 3600, 2);
    EXPECT_TRUE(skyPointing("00 00 00.0", "-00 30 00", p));
    EXPECT_NEAR(p.dec, -0.5, 1e-9);
    EXPECT_FALSE(skyPointing("05 35", "+01 00 00", p));
    EXPECT_FALSE(skyPointing("25 00 00", "+01 00 00", p));
    EXPECT_FALSE(skyPointing("05 35 17.3", "+01 61 00", p));
    // The celestial pole stands at the site's latitude; a star on the meridian at 90 - |lat - dec|.
    const double jd = 2461394.5;
    EXPECT_NEAR(skyAltDeg({0, 90}, jd, 41, 29), 41, 0.5);
    const RaDec mer = precessToJ2000({std::fmod(gmstDeg(jd) + 29 + 360, 360.0), 20}, jd);
    EXPECT_NEAR(skyAltDeg(mer, jd, 41, 29), 69, 0.01);
}
