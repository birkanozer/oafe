#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>

#include "core/Optics.hpp"

using namespace iris;

namespace
{
const char *apply(Optics &o, const char *body)
{
    return opticsApply(o, body, std::strlen(body));
}

double scaleOf(const Optics &o)
{
    return opticsDerive(o, 1.5).scale;
}

// A 76/700 Newtonian with a small kit, built the way a user would: the firmware ships none (opticsDefaults is empty), the
// tests need something to edit. 25 / 12.5 / 8 mm eyepieces (50 deg), 2x / 3x Barlows and a 0.5x reducer, presets 25 / 12.5 / 8
// mm without a Barlow (12.5 active), OV5640 1.4 um behind a 3.6 mm lens, afocal.
Optics kit()
{
    Optics o = opticsDefaults();
    std::snprintf(o.telName, sizeof(o.telName), "76/700 Newtonian");
    o.telFl      = 700;
    o.telAp      = 76;
    o.eyes[0]    = {25, 50};
    o.eyes[1]    = {12.5f, 50};
    o.eyes[2]    = {8, 50};
    o.nEyes      = 3;
    o.barlows[0] = 2;
    o.barlows[1] = 3;
    o.barlows[2] = 0.5f;
    o.nBarlows   = 3;
    o.presets[0] = {0, -1, "", kOpticsEyepiece, 0};
    o.presets[1] = {1, -1, "", kOpticsEyepiece, 0};
    o.presets[2] = {2, -1, "", kOpticsEyepiece, 0};
    o.nPresets   = 3;
    o.activeIdx  = 1;
    return o;
}

// The stock kit as it was stored before the presets (OPT2): 25 / 12.5 / 8 mm, none / 2x / 3x / 0.5x.
OpticsV2 v2Defaults()
{
    OpticsV2 v{};
    v.telFl      = 700;
    v.telAp      = 76;
    v.eyes[0]    = {25, 50};
    v.eyes[1]    = {12.5f, 50};
    v.eyes[2]    = {8, 50};
    v.nEyes      = 3;
    v.eye        = 1;
    v.barlows[0] = 1;
    v.barlows[1] = 2;
    v.barlows[2] = 3;
    v.barlows[3] = 0.5f;
    v.nBarlows   = 4;
    v.barlow     = 0;
    v.pitch      = 1.4f;
    v.camFl      = 3.6f;
    return v;
}

// The OPT2 formulas, to check the migration keeps the scale.
double v2Scale(const OpticsV2 &v)
{
    const double F = v.telFl * v.barlows[v.barlow];
    return 206.264806 * v.pitch / (v.prime ? F : F / v.eyes[v.eye].fl * v.camFl);
}
}  // namespace

TEST(OpticsTest, DefaultsAreEmpty)
{
    // A fresh Iris ships no telescope, eyepieces, Barlows or presets; only the camera hardware's values.
    const Optics o = opticsDefaults();
    EXPECT_TRUE(opticsValid(o));
    EXPECT_STREQ(o.telName, "");
    EXPECT_EQ(o.telFl, 0);
    EXPECT_EQ(o.telAp, 0);
    EXPECT_EQ(o.nEyes, 0);
    EXPECT_EQ(o.nBarlows, 0);
    EXPECT_EQ(o.nPresets, 0);
    EXPECT_EQ(o.activeIdx, -1);
    EXPECT_FLOAT_EQ(o.pitch, 1.4f);
    EXPECT_FLOAT_EQ(o.camFl, 3.6f);
    EXPECT_FALSE(o.primeMode);
    EXPECT_EQ(o.wbR, 0);
    EXPECT_EQ(o.wbB, 0);
}

TEST(OpticsTest, EmptyConfigHasNoScaleAndNothingToUse)
{
    Optics o = opticsDefaults();
    const OpticsDerived d = opticsDerive(o, 1.5);
    EXPECT_EQ(d.efl, 0);
    EXPECT_EQ(d.scale, 0);
    EXPECT_EQ(d.fovW, 0);
    EXPECT_EQ(d.mag, 0);
    EXPECT_EQ(opticsDerivePreset(o, 0, 1.5).scale, 0);
    // The GET body is valid and says so: tel 0, no lists, nothing active, scale 0.
    char buf[1024];
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"name\":\"\",\"tel\":0,\"ap\":0,\"type\":\"mirror\",\"pitch\":1.4,\"lens\":3.6,\"fap\":0,\"mode\":\"\","
                                    "\"camMode\":\"afocal\",\"eyes\":[],\"barlows\":[],\"presets\":[],\"active\":-1,"),
              std::string::npos)
        << buf;
    EXPECT_NE(std::string(buf).find("\"scale\":0.000,"), std::string::npos) << buf;
    // FITS and session.txt carry no optics cards and name the cause.
    FitsOptics f;
    opticsFits(o, f);
    EXPECT_EQ(f.focalLen, 0);
    EXPECT_EQ(f.scale, 0);
    EXPECT_STREQ(f.telescope, "");
    EXPECT_STREQ(f.note, "no telescope set up");
    char line[160];
    opticsText(o, line, sizeof(line));
    EXPECT_STREQ(line, "optics: no telescope set up, pixel scale unknown\n");
    // A telescope with no preset says that instead.
    ASSERT_EQ(apply(o, "{\"name\":\"Dob\",\"tel\":1200,\"ap\":200}"), nullptr);
    opticsFits(o, f);
    EXPECT_STREQ(f.note, "no optics preset chosen");
    // No eyepiece preset to make, and the pixel scale cannot come from a measurement (lists and finder presets: below).
    Optics e = opticsDefaults();
    EXPECT_STREQ(apply(e, "{\"addPreset\":true,\"pe\":-1,\"pb\":-1}"), "notel");
    EXPECT_STREQ(apply(e, "{\"preset\":0}"), "notel");
    EXPECT_STREQ(apply(e, "{\"measured\":1.4}"), "nopreset");
    // The set-up path from nothing works: telescope, eyepiece, preset; the first preset is in use at once.
    ASSERT_EQ(apply(e, "{\"tel\":700,\"ap\":76}"), nullptr);
    ASSERT_EQ(apply(e, "{\"addEye\":12.5}"), nullptr);
    ASSERT_EQ(apply(e, "{\"addPreset\":true,\"pe\":0,\"pb\":-1}"), nullptr);
    EXPECT_EQ(e.activeIdx, 0);
    EXPECT_NEAR(scaleOf(e), 206.265 * 1.4 / 201.6, 1e-3);
}

TEST(OpticsTest, SolveNeedsAScale)
{
    EXPECT_STREQ(opticsScaleError(0), "nooptics");
    EXPECT_STREQ(opticsScaleError(-1), "nooptics");
    EXPECT_EQ(opticsScaleError(1.43), nullptr);
    Optics o = opticsDefaults();
    EXPECT_STREQ(opticsScaleError(opticsDerive(o, 1.5).scale), "nooptics");  // nothing set up
    o = kit();
    EXPECT_EQ(opticsScaleError(opticsDerive(o, 1.5).scale), nullptr);
    o.activeIdx = -1;  // a kit with no preset in use
    EXPECT_STREQ(opticsScaleError(opticsDerive(o, 1.5).scale), "nooptics");
}

TEST(OpticsTest, ResetIsGone)
{
    // The stock-kit request was removed with the kit: refused, nothing changes.
    Optics o = kit();
    const Optics before = o;
    EXPECT_STREQ(apply(o, "{\"reset\":true}"), "invalid");
    EXPECT_EQ(std::memcmp(&o, &before, sizeof(o)), 0);
    Optics e = opticsDefaults();
    EXPECT_STREQ(apply(e, "{\"reset\":true}"), "invalid");
    EXPECT_EQ(e.telFl, 0);
}

TEST(OpticsTest, AfocalDerivedValues)
{
    const Optics o        = kit();  // 700 / 12.5 * 3.6 = 201.6 mm
    const OpticsDerived d = opticsDerive(o, 1.5);
    EXPECT_NEAR(d.efl, 201.6, 1e-3);
    EXPECT_NEAR(d.scale, 206.265 * 1.4 / 201.6, 1e-4);  // ~1.432"/px
    EXPECT_NEAR(d.fovW, 2556 * d.scale / 3600, 1e-3);
    EXPECT_NEAR(d.fovH, 1920 * d.scale / 3600, 1e-3);
    EXPECT_NEAR(d.mag, 56, 1e-6);
    EXPECT_NEAR(d.exitPupil, 76 * 12.5 / 700, 1e-6);  // 1.36 mm
    EXPECT_NEAR(d.trueField, 50.0 / 56, 1e-6);
    EXPECT_NEAR(d.fRatio, 201.6 / 76, 1e-6);
    EXPECT_NEAR(d.circlePx, 2 * 3.6 * std::tan(25 * 3.14159265358979 / 180) / 0.0014, 0.5);  // ~2398 px
    EXPECT_FALSE(d.pupilWarn);  // 1.36 mm < 1.5 mm lens opening: full light
    EXPECT_FALSE(d.fieldWarn);  // the circle is wider than the frame height
}

TEST(OpticsTest, BarlowAndLongEyepieceAndPrime)
{
    Optics o = kit();
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":1}"), nullptr);  // 12.5 mm + 3x
    OpticsDerived d = opticsDerivePreset(o, 3, 1.5);
    EXPECT_NEAR(d.efl, 604.8, 1e-3);
    EXPECT_NEAR(d.mag, 168, 1e-6);
    d = opticsDerivePreset(o, 0, 1.5);  // 25 mm: exit pupil 2.7 mm, the 1.5 mm lens loses light
    EXPECT_NEAR(d.exitPupil, 76 * 25.0 / 700, 1e-6);
    EXPECT_TRUE(d.pupilWarn);
    o.eyes[0].afov = 30;  // a narrow eyepiece's circle cuts the frame height
    EXPECT_TRUE(opticsDerivePreset(o, 0, 1.5).fieldWarn);
    o.eyes[0].afov = 0;  // not known: no circle, no warning
    d              = opticsDerivePreset(o, 0, 1.5);
    EXPECT_EQ(d.circlePx, 0);
    EXPECT_EQ(d.trueField, 0);
    EXPECT_FALSE(d.fieldWarn);
    // Prime focus: a preset per Barlow, no eyepiece; 700 mm, 0.41"/px.
    o = kit();
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":-1,\"pb\":-1}"), nullptr);
    EXPECT_EQ(o.activeIdx, 1);  // an afocal preset stays active while the camera is afocal
    ASSERT_EQ(apply(o, "{\"mode\":\"prime\"}"), nullptr);
    EXPECT_EQ(o.activeIdx, 3);  // the mode's first preset
    d = opticsDerive(o, 1.5);
    EXPECT_NEAR(d.efl, 700, 1e-6);
    EXPECT_NEAR(d.scale, 206.265 * 1.4 / 700, 1e-4);
    EXPECT_FALSE(d.pupilWarn);
    EXPECT_EQ(d.circlePx, 0);
    EXPECT_EQ(d.mag, 0);
}

TEST(OpticsTest, MigratesTheOpt2Selection)
{
    OpticsV2 v = v2Defaults();
    for (int barlow = 0; barlow < 4; ++barlow)
        for (int prime = 0; prime < 2; ++prime)
        {
            v.barlow = static_cast<uint8_t>(barlow);
            v.prime  = prime;
            Optics o{};
            ASSERT_TRUE(opticsFromV2(v, o)) << barlow << prime;
            EXPECT_EQ(o.nBarlows, 3);  // the 1x entry dropped
            ASSERT_EQ(o.nPresets, 1);
            EXPECT_EQ(o.activeIdx, 0);
            EXPECT_EQ(o.presets[0].eyeIdx, prime ? -1 : 1);
            EXPECT_EQ(o.presets[0].barlowIdx, barlow - 1);  // none = -1, 2x = 0, 3x = 1, 0.5x = 2
            EXPECT_EQ(o.primeMode, prime != 0);
            EXPECT_NEAR(scaleOf(o), v2Scale(v), 1e-9) << barlow << prime;
        }
    // The 1x entry anywhere in the list, and white balance kept.
    v            = v2Defaults();
    v.barlows[0] = 2;
    v.barlows[1] = 1;
    v.barlow     = 0;
    v.wbR        = 1.5f;
    v.wbB        = 0.7f;
    Optics o{};
    ASSERT_TRUE(opticsFromV2(v, o));
    EXPECT_FLOAT_EQ(o.barlows[0], 2);
    EXPECT_FLOAT_EQ(o.barlows[1], 3);
    EXPECT_EQ(o.presets[0].barlowIdx, 0);
    EXPECT_FLOAT_EQ(o.wbR, 1.5f);
    // A broken copy keeps the caller's.
    v     = v2Defaults();
    v.eye = 5;
    const Optics before = kit();
    o                   = before;
    EXPECT_FALSE(opticsFromV2(v, o));
    EXPECT_EQ(std::memcmp(&o, &before, sizeof(o)), 0);
}

TEST(OpticsTest, EditLists)
{
    Optics o = kit();
    EXPECT_EQ(apply(o, "{\"addEye\":32,\"afov\":52}"), nullptr);
    ASSERT_EQ(o.nEyes, 4);
    EXPECT_FLOAT_EQ(o.eyes[3].fl, 32);
    EXPECT_FLOAT_EQ(o.eyes[3].afov, 52);
    EXPECT_EQ(apply(o, "{\"addEye\":6}"), nullptr);  // apparent field optional
    EXPECT_FLOAT_EQ(o.eyes[4].afov, 0);
    EXPECT_EQ(apply(o, "{\"setEye\":4,\"fl\":7,\"afov\":60}"), nullptr);
    EXPECT_FLOAT_EQ(o.eyes[4].fl, 7);
    EXPECT_FLOAT_EQ(o.eyes[4].afov, 60);
    EXPECT_EQ(apply(o, "{\"setBarlow\":0,\"factor\":2.5}"), nullptr);
    EXPECT_FLOAT_EQ(o.barlows[0], 2.5f);
    EXPECT_STREQ(apply(o, "{\"setBarlow\":0,\"factor\":1}"), "invalid");  // "none" is implicit
    EXPECT_STREQ(apply(o, "{\"addBarlow\":1}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"setEye\":4}"), "invalid");          // fl missing
    EXPECT_STREQ(apply(o, "{\"setEye\":9,\"fl\":7}"), "invalid");  // no such eyepiece
    // Editing the active preset's eyepiece changes the scale (the preset follows its entry).
    const double s = scaleOf(o);
    EXPECT_EQ(apply(o, "{\"setEye\":1,\"fl\":10}"), nullptr);
    EXPECT_NEAR(scaleOf(o), s * 10 / 12.5, 1e-9);
    // The telescope name.
    EXPECT_EQ(apply(o, "{\"name\":\"SkyWatcher \\u00c7\"}"), nullptr);  // UTF-8 kept
    EXPECT_STREQ(o.telName, "SkyWatcher \xc3\x87");
    EXPECT_STREQ(apply(o, "{\"name\":\"a\\nb\"}"), "invalid");  // no control bytes
    EXPECT_STREQ(apply(o, "{\"name\":\"123456789012345678901234\"}"), "invalid");  // 24 bytes: too long
}

TEST(OpticsTest, Presets)
{
    Optics o = kit();
    EXPECT_EQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":1,\"pname\":\"Moon close\"}"), nullptr);  // 12.5 + 3x
    ASSERT_EQ(o.nPresets, 4);
    EXPECT_STREQ(o.presets[3].name, "Moon close");
    EXPECT_EQ(o.activeIdx, 1);  // adding never switches
    EXPECT_STREQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":1}"), "dup");
    EXPECT_STREQ(apply(o, "{\"addPreset\":true,\"pe\":3,\"pb\":-1}"), "invalid");  // no such eyepiece
    EXPECT_STREQ(apply(o, "{\"addPreset\":true,\"pe\":0}"), "invalid");            // pb missing
    EXPECT_STREQ(apply(o, "{\"pe\":0,\"pb\":0}"), "invalid");                       // without addPreset
    EXPECT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    EXPECT_EQ(o.activeIdx, 3);
    EXPECT_NEAR(scaleOf(o), 206.264806 * 1.4 / 604.8, 1e-6);  // 0.477"/px
    EXPECT_EQ(apply(o, "{\"namePreset\":3,\"pname\":\"\"}"), nullptr);
    EXPECT_STREQ(o.presets[3].name, "");
    EXPECT_STREQ(apply(o, "{\"namePreset\":3}"), "invalid");
    // A prime preset is not one of the afocal camera's.
    EXPECT_EQ(apply(o, "{\"addPreset\":true,\"pe\":-1,\"pb\":0}"), nullptr);
    EXPECT_STREQ(apply(o, "{\"preset\":4}"), "invalid");
    // Removing a preset before the active one keeps the same preset active.
    EXPECT_EQ(apply(o, "{\"delPreset\":0}"), nullptr);
    EXPECT_EQ(o.activeIdx, 2);
    EXPECT_NEAR(scaleOf(o), 206.264806 * 1.4 / 604.8, 1e-6);
    // Removing the active one: the mode's first preset.
    EXPECT_EQ(apply(o, "{\"delPreset\":2}"), nullptr);
    EXPECT_EQ(o.activeIdx, 0);
    EXPECT_FLOAT_EQ(o.eyes[o.presets[0].eyeIdx].fl, 12.5f);
    // Full.
    Optics f = kit();
    for (int e = 0; e < 3; ++e)
        for (int b = 0; b < 3; ++b)
        {
            char body[64];
            std::snprintf(body, sizeof(body), "{\"addPreset\":true,\"pe\":%d,\"pb\":%d}", e, b);
            ASSERT_EQ(apply(f, body), nullptr);
        }
    for (int b = -1; b < 3; ++b)
    {
        char body[64];
        std::snprintf(body, sizeof(body), "{\"addPreset\":true,\"pe\":-1,\"pb\":%d}", b);
        ASSERT_EQ(apply(f, body), nullptr);
    }
    EXPECT_EQ(f.nPresets, kOpticsMaxPresets);
    EXPECT_STREQ(apply(f, "{\"addEye\":40}"), nullptr);
    EXPECT_STREQ(apply(f, "{\"addPreset\":true,\"pe\":3,\"pb\":-1}"), "full");
}

// Eyepiece + Barlow presets only: every eyepiece-alone preset can go (the active one too), the Barlow preset takes
// over and the state stays storable (begin() takes a stored copy only when opticsValid).
TEST(OpticsTest, OnlyEyepieceBarlowPresetsStayWhenTheAloneOnesGo)
{
    Optics o = kit();  // presets 25, 12.5 (active), 8 mm, no Barlow
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":1}"), nullptr);  // 12.5 mm + 3x
    for (int round = 0; round < 3; ++round)
    {
        int i = 0;
        while (o.presets[i].barlowIdx >= 0)
            ++i;
        char body[40];
        std::snprintf(body, sizeof(body), "{\"delPreset\":%d}", i);
        ASSERT_EQ(apply(o, body), nullptr);
        EXPECT_TRUE(opticsValid(o));
    }
    ASSERT_EQ(o.nPresets, 1);
    EXPECT_EQ(o.presets[0].barlowIdx, 1);
    EXPECT_EQ(o.activeIdx, 0);
    EXPECT_NEAR(scaleOf(o), 206.264806 * 1.4 / 604.8, 1e-6);
    EXPECT_STREQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":1}"), "dup");
}

TEST(OpticsTest, DeletingAnEntryRemovesItsPresets)
{
    Optics o = kit();  // presets 25, 12.5 (active), 8 mm
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":2,\"pb\":0}"), nullptr);  // 8 mm + 2x
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":1}"), nullptr);  // 12.5 mm + 3x
    // Below the active preset's entry: the same preset stays active, the scale does not move.
    const double s = scaleOf(o);
    EXPECT_EQ(apply(o, "{\"delEye\":0}"), nullptr);
    EXPECT_EQ(o.nEyes, 2);
    ASSERT_EQ(o.nPresets, 4);
    EXPECT_EQ(o.activeIdx, 0);
    EXPECT_NEAR(scaleOf(o), s, 1e-12);
    EXPECT_EQ(o.presets[1].eyeIdx, 1);  // 8 mm moved down with its entry
    EXPECT_EQ(o.presets[2].eyeIdx, 1);
    // Deleting a Barlow removes its presets and shifts the later Barlows.
    EXPECT_EQ(apply(o, "{\"delBarlow\":0}"), nullptr);  // 2x
    ASSERT_EQ(o.nPresets, 3);
    EXPECT_EQ(o.presets[2].barlowIdx, 0);  // the 3x is index 0 now
    EXPECT_FLOAT_EQ(o.barlows[0], 3);
    EXPECT_NEAR(scaleOf(o), s, 1e-12);
    // The entry the active preset uses: the mode's first preset.
    EXPECT_EQ(apply(o, "{\"delEye\":0}"), nullptr);  // 12.5 mm
    ASSERT_EQ(o.nPresets, 1);
    EXPECT_EQ(o.activeIdx, 0);
    EXPECT_FLOAT_EQ(o.eyes[o.presets[0].eyeIdx].fl, 8);
    // Until none remain: no preset, scale 0, FITS without optics.
    EXPECT_EQ(apply(o, "{\"delEye\":0}"), nullptr);
    EXPECT_EQ(o.nEyes, 0);
    EXPECT_EQ(o.nPresets, 0);
    EXPECT_EQ(o.activeIdx, -1);
    EXPECT_TRUE(opticsValid(o));
    EXPECT_EQ(scaleOf(o), 0);
    FitsOptics f;
    opticsFits(o, f);
    EXPECT_EQ(f.focalLen, 0);
    EXPECT_STREQ(f.note, "no optics preset chosen");
    char line[120];
    opticsText(o, line, sizeof(line));
    EXPECT_STREQ(line, "optics: no preset chosen, pixel scale unknown\n");
    EXPECT_STREQ(apply(o, "{\"measured\":1.4}"), "nopreset");
    // The first preset of the mode becomes active when none is.
    EXPECT_EQ(apply(o, "{\"addEye\":20}"), nullptr);
    EXPECT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":-1}"), nullptr);
    EXPECT_EQ(o.activeIdx, 0);
    EXPECT_GT(scaleOf(o), 0);
}

TEST(OpticsTest, ClearStartsWithNoTelescope)
{
    Optics o = kit();
    ASSERT_EQ(apply(o, "{\"wbR\":1.2,\"wbB\":0.9}"), nullptr);
    EXPECT_EQ(apply(o, "{\"clear\":true}"), nullptr);
    EXPECT_EQ(o.telFl, 0);
    EXPECT_EQ(o.nEyes + o.nBarlows + o.nPresets, 0);
    EXPECT_EQ(o.activeIdx, -1);
    EXPECT_FLOAT_EQ(o.wbR, 1.2f);  // the camera settings stay
    EXPECT_FLOAT_EQ(o.pitch, 1.4f);
    EXPECT_TRUE(opticsValid(o));
    EXPECT_EQ(scaleOf(o), 0);
    EXPECT_STREQ(apply(o, "{\"addPreset\":true,\"pe\":-1,\"pb\":-1}"), "notel");
    EXPECT_STREQ(apply(o, "{\"tel\":800}"), "invalid");  // aperture missing
    EXPECT_STREQ(apply(o, "{\"tel\":0}"), "invalid");
    EXPECT_EQ(apply(o, "{\"name\":\"Dob\",\"tel\":1200,\"ap\":200}"), nullptr);
    EXPECT_EQ(apply(o, "{\"addEye\":20}"), nullptr);
    char buf[512];
    Optics none = kit();
    ASSERT_EQ(apply(none, "{\"clear\":true}"), nullptr);
    ASSERT_TRUE(opticsJson(none, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"name\":\"\",\"tel\":0,\"ap\":0,"), std::string::npos) << buf;
    EXPECT_NE(std::string(buf).find("\"mode\":\"\",\"camMode\":\"afocal\",\"eyes\":[],\"barlows\":[],\"presets\":[],"
                                    "\"active\":-1,"),
              std::string::npos)
        << buf;
    EXPECT_NE(std::string(buf).find("\"scale\":0.000,"), std::string::npos) << buf;
}

TEST(OpticsTest, RefusesAllOrNothing)
{
    Optics o            = kit();
    const Optics before = o;
    EXPECT_STREQ(apply(o, "{}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"tel\":50}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"tel\":800,\"ap\":900}"), "invalid");  // aperture over focal length
    EXPECT_STREQ(apply(o, "{\"preset\":3}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"preset\":-1}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"eye\":1}"), "invalid");  // the old selection key is gone
    EXPECT_STREQ(apply(o, "{\"addEye\":1}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"addEye\":10,\"afov\":5}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"afov\":50}"), "invalid");  // afov only with addEye or setEye
    EXPECT_STREQ(apply(o, "{\"addBarlow\":10}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"pitch\":0.1}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"lens\":200}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"mode\":\"visual\"}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"tel\":800,\"preset\":7}"), "invalid");  // the valid part is not applied either
    EXPECT_STREQ(apply(o, "{\"delEye\":0,\"preset\":2}"), "invalid");  // index 2 is gone after the removal
    EXPECT_STREQ(apply(o, "{\"preset\":[1]}"), "invalid");
    EXPECT_EQ(std::memcmp(&o, &before, sizeof(o)), 0);
    for (int i = 0; i < 5; ++i)
        EXPECT_EQ(apply(o, "{\"addEye\":20}"), nullptr);
    EXPECT_STREQ(apply(o, "{\"addEye\":20}"), "full");
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(apply(o, "{\"addBarlow\":1.5}"), nullptr);
    EXPECT_STREQ(apply(o, "{\"addBarlow\":1.5}"), "full");
    // Every Barlow can go ("none" stays).
    Optics nb = kit();
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(apply(nb, "{\"delBarlow\":0}"), nullptr);
    EXPECT_EQ(nb.nBarlows, 0);
    EXPECT_STREQ(apply(nb, "{\"delBarlow\":0}"), "invalid");
}

TEST(OpticsTest, SettingsAndMode)
{
    Optics o = kit();
    EXPECT_EQ(apply(o, "{\"tel\":900,\"ap\":114,\"pitch\":2.2,\"lens\":4.5}"), nullptr);
    EXPECT_FLOAT_EQ(o.telFl, 900);
    EXPECT_FLOAT_EQ(o.telAp, 114);
    EXPECT_FLOAT_EQ(o.pitch, 2.2f);
    EXPECT_FLOAT_EQ(o.camFl, 4.5f);
    // Prime focus with no prime preset: none active; back to afocal: the first afocal one.
    EXPECT_EQ(apply(o, "{\"mode\":\"prime\"}"), nullptr);
    EXPECT_TRUE(o.primeMode);
    EXPECT_EQ(o.activeIdx, -1);
    EXPECT_EQ(apply(o, "{\"mode\":\"prime\"}"), nullptr);  // the same mode again changes nothing
    EXPECT_EQ(apply(o, "{\"mode\":\"afocal\"}"), nullptr);
    EXPECT_EQ(o.activeIdx, 0);
    EXPECT_EQ(apply(o, "{\"clear\":true}"), nullptr);  // no telescope again; the camera settings stay
    EXPECT_EQ(o.telFl, 0);
    EXPECT_EQ(o.nPresets, 0);
    EXPECT_FLOAT_EQ(o.pitch, 2.2f);
}

TEST(OpticsTest, MeasuredScaleSetsTheCameraLens)
{
    Optics o = kit();
    EXPECT_EQ(apply(o, "{\"measured\":1.38}"), nullptr);
    EXPECT_NEAR(o.camFl, 206.265 * 1.4 * 12.5 / (1.38 * 700), 1e-4);  // ~3.74 mm
    EXPECT_NEAR(scaleOf(o), 1.38, 1e-4);
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":0}"), nullptr);  // with the 2x Barlow
    ASSERT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    EXPECT_EQ(apply(o, "{\"measured\":0.7}"), nullptr);
    EXPECT_NEAR(scaleOf(o), 0.7, 1e-4);
    o.primeMode = true;
    o.activeIdx = -1;
    EXPECT_STREQ(apply(o, "{\"measured\":0.41}"), "prime");
    o = kit();
    EXPECT_STREQ(apply(o, "{\"measured\":0.01}"), "invalid");  // a lens beyond 100 mm
    EXPECT_STREQ(apply(o, "{\"measured\":0}"), "invalid");
}

TEST(OpticsTest, WhiteBalance)
{
    Optics o = kit();
    EXPECT_EQ(o.wbR, 0.0f);
    EXPECT_STREQ(apply(o, "{\"wbR\":1.6,\"wbB\":0.8}"), nullptr);
    EXPECT_FLOAT_EQ(o.wbR, 1.6f);
    EXPECT_FLOAT_EQ(o.wbB, 0.8f);
    EXPECT_STREQ(apply(o, "{\"wbR\":0}"), "invalid");  // one automatic, one manual
    EXPECT_STREQ(apply(o, "{\"wbR\":5,\"wbB\":1}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"wbR\":0,\"wbB\":0}"), nullptr);  // back to grey world
    EXPECT_EQ(o.wbB, 0.0f);
    char buf[2048];
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"wbR\":0,\"wbB\":0,\"warn\""), std::string::npos) << buf;
}

TEST(OpticsTest, Json)
{
    char buf[4096];  // hw/Optics kMaxJson
    ASSERT_TRUE(opticsJson(kit(), 1.5, true, buf, sizeof(buf)));
    const std::string j = buf;
    EXPECT_NE(j.find("{\"name\":\"76/700 Newtonian\",\"tel\":700,\"ap\":76,\"type\":\"mirror\",\"pitch\":1.4,\"lens\":3.6,\"fap\":0,"
                     "\"mode\":\"afocal\",\"camMode\":\"afocal\",\"eyes\":[[25,50],[12.5,50],[8,50]],"
                     "\"barlows\":[2,3,0.5],\"presets\":[{\"e\":0,\"b\":-1,\"n\":\"\",\"pos\":\"eyepiece\",\"ffl\":0,\"scale\":2.865,"),
              std::string::npos)
        << j;
    EXPECT_NE(j.find("{\"e\":1,\"b\":-1,\"n\":\"\",\"pos\":\"eyepiece\",\"ffl\":0,\"scale\":1.432,\"fovW\":1.017,\"fovH\":0.764,\"mag\":56.0,"
                     "\"warn\":[]}"),
              std::string::npos)
        << j;
    EXPECT_NE(j.find("\"active\":1,\"position\":\"eyepiece\",\"busy\":true,\"opening\":1.5,\"w\":2556,\"h\":1920,\"efl\":201.6,\"scale\":1.432,"),
              std::string::npos)
        << j;
    EXPECT_NE(j.find("\"mag\":28.0,\"warn\":[\"pupil\"]}"), std::string::npos) << j;  // the 25 mm preset
    EXPECT_NE(j.find("\"warn\":[]}"), std::string::npos) << j;
    Optics o       = kit();
    o.activeIdx    = 0;
    o.eyes[0].afov = 30;
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"warn\":[\"pupil\",\"field\"]}"), std::string::npos) << buf;
    EXPECT_FALSE(opticsJson(o, 1.5, false, buf, 40));
    // Names are escaped.
    ASSERT_EQ(apply(o, "{\"namePreset\":0,\"pname\":\"a\\\"b\\\\c\"}"), nullptr);
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"n\":\"a\\\"b\\\\c\""), std::string::npos) << buf;
}

TEST(OpticsTest, JsonFullest)
{
    // Every list full, every name 23 bytes of quotes (each escaped to two): the handler's buffer still holds it.
    Optics o = kit();
    std::memset(o.telName, '"', kOpticsNameLen - 1);
    while (o.nEyes < kOpticsMaxEyes)
        o.eyes[o.nEyes++] = {12.345f, 100.5f};
    o.nBarlows = 0;
    for (; o.nBarlows < kOpticsMaxBarlows; ++o.nBarlows)
        o.barlows[o.nBarlows] = 0.333f + o.nBarlows;
    o.nPresets = 0;
    for (int e = 0; e < kOpticsMaxEyes && o.nPresets < kOpticsMaxPresets; ++e)
        for (int b = -1; b < kOpticsMaxBarlows && o.nPresets < kOpticsMaxPresets; ++b)
        {
            OpticsPreset &p = o.presets[o.nPresets++];
            p.eyeIdx        = static_cast<int8_t>(e);
            p.barlowIdx     = static_cast<int8_t>(b);
            std::memset(p.name, '"', kOpticsNameLen - 1);
        }
    o.activeIdx = 0;
    o.wbR       = 3.333f;
    o.wbB       = 0.333f;
    o.type      = kTelCatadioptric;  // the longest type value
    ASSERT_TRUE(opticsValid(o));
    char buf[4096];
    ASSERT_TRUE(opticsJson(o, 1.5, true, buf, sizeof(buf)));
    EXPECT_LT(std::strlen(buf), 3600u);
    EXPECT_NE(std::string(buf).find("\"type\":\"catadioptric\""), std::string::npos);
}

TEST(OpticsTest, FitsAndText)
{
    Optics o = kit();
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":1,\"pb\":1}"), nullptr);
    ASSERT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    FitsOptics f;
    opticsFits(o, f);
    EXPECT_NEAR(f.focalLen, 604.8, 1e-3);
    EXPECT_NEAR(f.scale, 206.265 * 1.4 / 604.8, 1e-4);
    EXPECT_DOUBLE_EQ(f.pixelUm, 1.4f);
    EXPECT_STREQ(f.telescope, "76/700 mm Newtonian");
    EXPECT_STREQ(f.note, "afocal, eyepiece 12.5 mm, Barlow 3x, camera lens 3.60 mm");
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":-1,\"pb\":2}"), nullptr);
    ASSERT_EQ(apply(o, "{\"mode\":\"prime\"}"), nullptr);
    opticsFits(o, f);
    EXPECT_STREQ(f.note, "prime focus, reducer 0.5x");
    char line[200];
    opticsText(kit(), line, sizeof(line));
    EXPECT_STREQ(line, "optics: 76/700 mm Newtonian, afocal, eyepiece 12.5 mm, no Barlow, camera lens 3.60 mm, pixels 1.4 um: "
                       "focal length 201.6 mm (f/2.65), 1.432 arcsec/px, field 1.017 x 0.764 deg\n");
}

TEST(OpticsTest, SolveWindow)
{
    // No stored solve: the optics scale +-15 %, the fixed range around it.
    SolveWindow w = opticsSolveWindow(1.432, 0, 0, 0.7, 3.0);
    EXPECT_FALSE(w.fromSolve);
    EXPECT_NEAR(w.lo, 1.432 / 1.15, 1e-9);
    EXPECT_NEAR(w.hi, 1.432 * 1.15, 1e-9);
    EXPECT_DOUBLE_EQ(w.wideLo, 0.7);
    EXPECT_DOUBLE_EQ(w.wideHi, 3.0);
    // A solve under the same optics: its scale +-8 %.
    w = opticsSolveWindow(1.432, 1.38, 1.432, 0.7, 3.0);
    EXPECT_TRUE(w.fromSolve);
    EXPECT_NEAR(w.lo, 1.38 / 1.08, 1e-9);
    // The optics changed since (12.5 mm + 3x Barlow): the optics scale, and the wide search reaches it.
    w = opticsSolveWindow(0.477, 1.38, 1.432, 0.7, 3.0);
    EXPECT_FALSE(w.fromSolve);
    EXPECT_NEAR(w.lo, 0.477 / 1.15, 1e-9);
    EXPECT_NEAR(w.wideLo, 0.477 / 1.15, 1e-9);
    EXPECT_DOUBLE_EQ(w.wideHi, 3.0);
    w = opticsSolveWindow(6.0, 0, 0, 0.7, 3.0);  // 0.5x reducer and 25 mm
    EXPECT_NEAR(w.wideHi, 6.9, 1e-9);
    // An untagged scale from before the optics settings: kept while it lies within the optics window.
    EXPECT_TRUE(opticsSolveWindow(1.432, 1.40, 0, 0.7, 3.0).fromSolve);
    EXPECT_FALSE(opticsSolveWindow(0.477, 1.40, 0, 0.7, 3.0).fromSolve);
    // No active preset (scale 0): the fixed range.
    w = opticsSolveWindow(0, 0, 0, 0.7, 3.0);
    EXPECT_DOUBLE_EQ(w.lo, 0.7);
    EXPECT_DOUBLE_EQ(w.hi, 3.0);
}

TEST(OpticsTest, LegacyKitIsTheV016Kit)
{
    // What v0.16.0 shipped and never stored: an upgraded Iris that never edited its optics keeps exactly this.
    const Optics k = opticsLegacyKit();
    EXPECT_TRUE(opticsValid(k));
    EXPECT_STREQ(k.telName, "76/700 Newtonian");
    EXPECT_EQ(k.telFl, 700);
    EXPECT_EQ(k.telAp, 76);
    ASSERT_EQ(k.nEyes, 3);
    EXPECT_FLOAT_EQ(k.eyes[1].fl, 12.5f);
    ASSERT_EQ(k.nBarlows, 3);
    EXPECT_FLOAT_EQ(k.barlows[2], 0.5f);
    ASSERT_EQ(k.nPresets, 3);
    EXPECT_EQ(k.activeIdx, 1);
    EXPECT_FALSE(k.primeMode);
    const Optics q = kit();
    EXPECT_EQ(std::memcmp(&k, &q, sizeof(Optics)), 0);
}

TEST(OpticsTest, BootChoice)
{
    // stored, decided, upgraded
    EXPECT_EQ(opticsBootChoice(true, false, true), OpticsBoot::Stored);
    EXPECT_EQ(opticsBootChoice(true, true, true), OpticsBoot::Stored);
    EXPECT_EQ(opticsBootChoice(false, false, true), OpticsBoot::LegacyKit);  // upgraded, never edited the optics
    EXPECT_EQ(opticsBootChoice(false, false, false), OpticsBoot::Empty);     // a fresh Iris
    EXPECT_EQ(opticsBootChoice(false, true, true), OpticsBoot::Empty);       // settled on an earlier boot (user cleared the lists)
    EXPECT_EQ(opticsBootChoice(false, true, false), OpticsBoot::Empty);
}

// The focuser's focal ratio for the autofocus sweep: the telescope's cone with the preset's Barlow, not the camera's.
TEST(OpticsTest, FocusRatioAtTheFocuser)
{
    Optics o = kit();
    EXPECT_NEAR(opticsFocusRatio(o), 700.0 / 76, 1e-9);  // 12.5 mm, no Barlow (afocal: the camera's fRatio differs)
    EXPECT_GT(std::fabs(opticsDerive(o, 1.5).fRatio - 700.0 / 76), 1);
    o.presets[3] = {1, 0, "", kOpticsEyepiece, 0};  // 12.5 mm with the 2x Barlow
    o.nPresets   = 4;
    o.activeIdx  = 3;
    EXPECT_NEAR(opticsFocusRatio(o), 1400.0 / 76, 1e-9);
    o.activeIdx = -1;
    EXPECT_EQ(opticsFocusRatio(o), 0);
    EXPECT_EQ(opticsFocusRatio(opticsDefaults()), 0);
}

// ---------------------------------------------------------------- camera position (v0.21: the finder is a preset)
TEST(OpticsTest, PresetPositionDefaultsToEyepieceAndPicksTheCameraPosition)
{
    Optics o = kit();
    EXPECT_FALSE(opticsFinder(o));  // every preset an eyepiece one by default
    EXPECT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":0,\"pos\":\"finder\",\"ffl\":200,\"pname\":\"Finder\"}"), nullptr);
    ASSERT_EQ(o.nPresets, 4);
    EXPECT_EQ(o.presets[3].pos, kOpticsFinder);
    EXPECT_FALSE(opticsFinder(o));  // added, not active
    EXPECT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    EXPECT_TRUE(opticsFinder(o));
    EXPECT_EQ(apply(o, "{\"posPreset\":3,\"pos\":\"eyepiece\"}"), nullptr);
    EXPECT_FALSE(opticsFinder(o));
    EXPECT_EQ(apply(o, "{\"posPreset\":3,\"pos\":\"finder\",\"ffl\":180}"), nullptr);
    EXPECT_TRUE(opticsFinder(o));
    EXPECT_EQ(apply(o, "{\"addPreset\":true,\"pe\":2,\"pb\":1}"), nullptr);  // no "pos": eyepiece
    EXPECT_EQ(o.presets[4].pos, kOpticsEyepiece);
    // Validated: the value, the index, "pos" only with addPreset or posPreset, posPreset needs "pos".
    for (const char *bad : {"{\"posPreset\":3,\"pos\":\"sky\"}", "{\"posPreset\":9,\"pos\":\"finder\"}",
                            "{\"posPreset\":3}", "{\"pos\":\"finder\"}", "{\"preset\":0,\"pos\":\"finder\"}",
                            "{\"addPreset\":true,\"pe\":2,\"pb\":2,\"pos\":1}",
                            "{\"addPreset\":true,\"pe\":2,\"pb\":2,\"pos\":\"finder\"}",       // no focal length
                            "{\"posPreset\":0,\"pos\":\"finder\"}",
                            "{\"posPreset\":0,\"pos\":\"finder\",\"ffl\":10}",               // out of range
                            "{\"posPreset\":0,\"pos\":\"finder\",\"ffl\":3000}",
                            "{\"addPreset\":true,\"pe\":2,\"pb\":2,\"ffl\":200}",             // ffl on an eyepiece preset
                            "{\"posPreset\":0,\"pos\":\"eyepiece\",\"ffl\":200}", "{\"ffl\":200}"})
        EXPECT_STREQ(apply(o, bad), "invalid") << bad;
    Optics broken = o;
    broken.presets[0].pos = 2;
    EXPECT_FALSE(opticsValid(broken));
    // No preset: the eyepiece.
    o.activeIdx = -1;
    EXPECT_FALSE(opticsFinder(o));
}

TEST(OpticsTest, JsonHasThePositions)
{
    Optics o = kit();
    ASSERT_EQ(apply(o, "{\"posPreset\":1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    char buf[4096];
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    const std::string j = buf;
    EXPECT_NE(j.find("{\"e\":0,\"b\":-1,\"n\":\"\",\"pos\":\"eyepiece\",\"ffl\":0,\"scale\":2.865,"), std::string::npos) << j;
    // 200 mm finder behind the 12.5 mm eyepiece and the 3.6 mm lens: 206.265 * 1.4 / (200 / 12.5 * 3.6)
    EXPECT_NE(j.find("{\"e\":1,\"b\":-1,\"n\":\"\",\"pos\":\"finder\",\"ffl\":200,\"scale\":5.013,"), std::string::npos) << j;
    EXPECT_NE(j.find("\"active\":1,\"position\":\"finder\",\"busy\":false,"), std::string::npos) << j;
}

TEST(OpticsTest, MigratesTheOpt3PresetsToEyepiece)
{
    // An OPT3 copy as v0.20 stored it: every preset becomes an eyepiece one, everything else kept.
    const Optics k = kit();
    OpticsV3 v{};
    std::memcpy(v.telName, k.telName, sizeof(v.telName));
    v.telFl = k.telFl;
    v.telAp = k.telAp;
    std::memcpy(v.eyes, k.eyes, sizeof(v.eyes));
    v.nEyes = k.nEyes;
    std::memcpy(v.barlows, k.barlows, sizeof(v.barlows));
    v.nBarlows = k.nBarlows;
    for (int i = 0; i < k.nPresets; ++i)
    {
        v.presets[i].eyeIdx    = k.presets[i].eyeIdx;
        v.presets[i].barlowIdx = k.presets[i].barlowIdx;
    }
    std::snprintf(v.presets[2].name, sizeof(v.presets[2].name), "Deep");
    v.nPresets  = k.nPresets;
    v.activeIdx = 2;
    v.pitch     = 1.4f;
    v.camFl     = 3.6f;
    v.wbR       = 1.5f;
    v.wbB       = 0.75f;
    Optics o{};
    ASSERT_TRUE(opticsFromV3(v, o));
    EXPECT_EQ(o.nPresets, 3);
    EXPECT_EQ(o.activeIdx, 2);
    EXPECT_STREQ(o.presets[2].name, "Deep");
    for (int i = 0; i < o.nPresets; ++i)
        EXPECT_EQ(o.presets[i].pos, kOpticsEyepiece) << i;
    EXPECT_FLOAT_EQ(o.wbB, 0.75f);
    EXPECT_FALSE(opticsFinder(o));
    Optics same = kit();
    same.activeIdx = 2;
    EXPECT_NEAR(scaleOf(o), scaleOf(same), 1e-12);
    // A broken copy keeps the caller's.
    v.activeIdx         = 7;
    const Optics before = kit();
    o                   = before;
    EXPECT_FALSE(opticsFromV3(v, o));
    EXPECT_EQ(std::memcmp(&o, &before, sizeof(o)), 0);
}

TEST(OpticsTest, ScaleOfferRuleBounds)
{
    // The 1-30 % rule of the solve's scale offer (app/solve.js): kept here for the guide calibration's rescale.
    EXPECT_DOUBLE_EQ(kOpticsScaleOfferMax, 0.30);
    EXPECT_TRUE(opticsScaleNear(1.0, 1.29));
    EXPECT_TRUE(opticsScaleNear(1.0, 0.71));
    EXPECT_FALSE(opticsScaleNear(1.0, 1.30));
    EXPECT_FALSE(opticsScaleNear(1.0, 0.70));
    EXPECT_FALSE(opticsScaleNear(1.0, 2.0));
    EXPECT_FALSE(opticsScaleNear(0, 1.0));
}

// m26: the finder's own aperture, one for every finder preset, becomes the finder's APTDIA (the CI needs one at the finder too).
TEST(OpticsTest, FinderApertureIsItsAptdia)
{
    Optics o = kit();
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":-1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    ASSERT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    FitsOptics f{};
    opticsFits(o, f);
    EXPECT_DOUBLE_EQ(f.aperture, 0);  // not set: no APTDIA card
    EXPECT_STREQ(apply(o, "{\"fap\":10}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"fap\":1001}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"fap\":-5}"), "invalid");
    EXPECT_EQ(o.finderAp, 0);
    ASSERT_EQ(apply(o, "{\"fap\":50.4,\"lens\":4}"), nullptr);  // beside another camera value
    EXPECT_EQ(o.finderAp, 50);
    opticsFits(o, f);
    EXPECT_DOUBLE_EQ(f.aperture, 50);
    char buf[4096];
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"lens\":4,\"fap\":50,"), std::string::npos) << buf;
    ASSERT_EQ(apply(o, "{\"preset\":0}"), nullptr);
    opticsFits(o, f);
    EXPECT_DOUBLE_EQ(f.aperture, 76);  // an eyepiece preset: the telescope's own
    ASSERT_EQ(apply(o, "{\"clear\":true}"), nullptr);
    EXPECT_EQ(o.finderAp, 50);  // stays with the camera settings
    ASSERT_EQ(apply(o, "{\"fap\":0}"), nullptr);  // back to not set
    EXPECT_EQ(o.finderAp, 0);
    o.finderAp = 19;
    EXPECT_FALSE(opticsValid(o));
}

TEST(OpticsTest, MigratesTheOpt6WithoutAFinderAperture)
{
    Optics k   = kit();
    k.finderAp = 0xFFFF;  // never in an OPT6 blob: the bytes were padding (any value)
    Optics o{};
    ASSERT_TRUE(opticsFromV6(k, o));
    EXPECT_EQ(o.finderAp, 0);
    EXPECT_EQ(std::memcmp(&o, &k, offsetof(Optics, finderAp)), 0);
    k.nPresets = kOpticsMaxPresets + 1;  // not a valid copy: the caller keeps its own
    EXPECT_FALSE(opticsFromV6(k, o));
}

TEST(OpticsTest, FinderFocalLengthReplacesTheTelescopes)
{
    Optics o = kit();
    // The finder: a 50/200 mm finder behind the 25 mm eyepiece (afocal), and a prime focus one at 180 mm.
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":-1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    ASSERT_EQ(apply(o, "{\"preset\":3}"), nullptr);  // same eyepiece and Barlow as preset 0, another position: no "dup"
    const OpticsDerived d = opticsDerive(o, 1.5);
    EXPECT_NEAR(d.efl, 200.0 / 25 * 3.6, 1e-5);  // camFl and pitch are floats
    EXPECT_NEAR(d.scale, 206.264806 * 1.4 / (200.0 / 25 * 3.6), 1e-5);
    EXPECT_NEAR(d.mag, 8, 1e-9);
    EXPECT_DOUBLE_EQ(d.fRatio, 0);  // the finder's aperture is not known: nothing derived from it
    EXPECT_DOUBLE_EQ(d.exitPupil, 0);
    EXPECT_FALSE(d.pupilWarn);
    EXPECT_DOUBLE_EQ(opticsFocusRatio(o), 0);
    // The telescope's focal length no longer moves it.
    Optics t = o;
    ASSERT_EQ(apply(t, "{\"tel\":1200}"), nullptr);
    EXPECT_NEAR(opticsDerive(t, 1.5).scale, d.scale, 1e-12);
    EXPECT_STREQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":-1,\"pos\":\"finder\",\"ffl\":250}"), "dup");
    // FITS: the finder's focal length, no aperture.
    FitsOptics f{};
    opticsFits(o, f);
    EXPECT_NEAR(f.focalLen, d.efl, 1e-12);
    EXPECT_DOUBLE_EQ(f.aperture, 0);  // the finder's aperture is not set yet: no APTDIA card
    EXPECT_STREQ(f.telescope, "finder 200 mm");
    EXPECT_NE(std::string(f.note).find("finder 200 mm"), std::string::npos) << f.note;
    // Back on the eyepiece it would duplicate preset 0: refused. Another one goes back, dropping its focal length.
    EXPECT_STREQ(apply(o, "{\"posPreset\":3,\"pos\":\"eyepiece\"}"), "invalid");
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":2,\"pb\":1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    ASSERT_EQ(apply(o, "{\"posPreset\":4,\"pos\":\"eyepiece\"}"), nullptr);
    EXPECT_FLOAT_EQ(o.presets[4].ffl, 0);
    // Prime focus at the finder: efl = the finder's focal length times the Barlow.
    Optics p = kit();
    ASSERT_EQ(apply(p, "{\"mode\":\"prime\"}"), nullptr);
    ASSERT_EQ(apply(p, "{\"addPreset\":true,\"pe\":-1,\"pb\":0,\"pos\":\"finder\",\"ffl\":180}"), nullptr);
    EXPECT_NEAR(opticsDerive(p, 1.5).efl, 360, 1e-9);
    // Validation of a stored copy.
    Optics bad = p;
    bad.presets[bad.activeIdx].ffl = 0;
    EXPECT_FALSE(opticsValid(bad));
    bad.presets[bad.activeIdx].ffl = 5000;
    EXPECT_FALSE(opticsValid(bad));
}

TEST(OpticsTest, MeasuredScaleIsRefusedOnAFinderPreset)
{
    Optics o = kit();
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":-1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    ASSERT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    const Optics before = o;
    EXPECT_STREQ(apply(o, "{\"measured\":5.2}"), "finder");
    EXPECT_FLOAT_EQ(o.camFl, before.camFl);  // the shared camera lens stays
    ASSERT_EQ(apply(o, "{\"preset\":1}"), nullptr);
    EXPECT_EQ(apply(o, "{\"measured\":1.5}"), nullptr);  // an eyepiece preset still takes it
}

TEST(OpticsTest, AFinderPresetNeedsNoTelescope)
{
    // The finder before the telescope: its eyepiece and preset, the scale from its own focal length.
    Optics o = opticsDefaults();
    ASSERT_EQ(apply(o, "{\"addEye\":20}"), nullptr);
    ASSERT_EQ(apply(o, "{\"addBarlow\":2}"), nullptr);
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":-1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    EXPECT_EQ(o.activeIdx, 0);  // the mode's first preset is in use at once
    EXPECT_TRUE(opticsFinder(o));
    EXPECT_NEAR(scaleOf(o), 206.264806 * 1.4 / (200.0 / 20 * 3.6), 1e-5);
    EXPECT_STREQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":0}"), "notel");  // an eyepiece preset still needs one
    EXPECT_STREQ(apply(o, "{\"posPreset\":0,\"pos\":\"eyepiece\"}"), "notel");
    EXPECT_EQ(apply(o, "{\"preset\":0}"), nullptr);
    EXPECT_TRUE(opticsValid(o));
    char buf[4096];
    EXPECT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    FitsOptics f{};
    opticsFits(o, f);
    EXPECT_STREQ(f.telescope, "finder 200 mm");
    // Then the telescope: its presets come too.
    ASSERT_EQ(apply(o, "{\"tel\":700,\"ap\":76}"), nullptr);
    EXPECT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":0}"), nullptr);
    // A stored copy with an eyepiece preset and no telescope is not valid.
    Optics bad = opticsDefaults();
    bad.eyes[0] = {20, 0};
    bad.nEyes   = 1;
    bad.presets[0] = {0, -1, "", kOpticsEyepiece, 0};
    bad.nPresets   = 1;
    EXPECT_FALSE(opticsValid(bad));
}

// m04 t03: the location setting, Off by default, kept by "clear"; the site filter for the images.
TEST(OpticsTest, LocationSetting)
{
    Optics o = opticsDefaults();
    EXPECT_EQ(o.location, kLocOff);
    char buf[4096];
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"location\":\"off\""), std::string::npos) << buf;
    for (const char *m : {"fuzzy", "lat", "exact", "off"})
    {
        const std::string body = std::string("{\"location\":\"") + m + "\"}";
        EXPECT_STREQ(apply(o, body.c_str()), nullptr) << m;
        EXPECT_STREQ(opticsLocName(o.location), m);
    }
    EXPECT_STREQ(apply(o, "{\"location\":\"home\"}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"location\":3}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"location\":\"exact\",\"lens\":4}"), nullptr);  // beside another camera setting
    EXPECT_EQ(o.location, kLocExact);
    o = kit();
    EXPECT_STREQ(apply(o, "{\"location\":\"lat\"}"), nullptr);
    EXPECT_STREQ(apply(o, "{\"clear\":true}"), nullptr);  // a camera setting: kept
    EXPECT_EQ(o.location, kLocLat);
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"location\":\"lat\""), std::string::npos) << buf;
    o.location = 4;
    EXPECT_FALSE(opticsValid(o));
}

TEST(OpticsTest, MigratesTheOpt4WithLocationOff)
{
    Optics k = kit();
    k.location = kLocExact;  // never in an OPT4 blob: the field is past its end
    OpticsV4 v;
    std::memcpy(&v, &k, sizeof(v));
    Optics o{};
    ASSERT_TRUE(opticsFromV4(v, o));
    EXPECT_EQ(o.location, kLocOff);
    EXPECT_EQ(std::memcmp(&o, &k, sizeof(v)), 0);
    v.nPresets = kOpticsMaxPresets + 1;  // not a valid copy: the caller keeps its own
    EXPECT_FALSE(opticsFromV4(v, o));
}

TEST(OpticsTest, TelescopeTypeInTheJsonTheFitsAndTheClear)
{
    Optics o = kit();
    char buf[4096];
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"type\":\"mirror\""), std::string::npos) << buf;  // the default
    ASSERT_EQ(apply(o, "{\"type\":\"refractor\"}"), nullptr);
    EXPECT_EQ(o.type, kTelRefractor);
    ASSERT_TRUE(opticsJson(o, 1.5, false, buf, sizeof(buf)));
    EXPECT_NE(std::string(buf).find("\"type\":\"refractor\""), std::string::npos) << buf;
    FitsOptics f;
    opticsFits(o, f);
    EXPECT_STREQ(f.telescope, "76/700 mm refractor");
    ASSERT_EQ(apply(o, "{\"type\":\"catadioptric\",\"tel\":1500,\"ap\":127}"), nullptr);  // beside the telescope's values
    opticsFits(o, f);
    EXPECT_STREQ(f.telescope, "127/1500 mm catadioptric");
    // Refused like any bad value, nothing changes; a missing "type" keeps the stored one.
    EXPECT_STREQ(apply(o, "{\"type\":\"dobson\"}"), "invalid");
    EXPECT_STREQ(apply(o, "{\"type\":2}"), "invalid");
    EXPECT_EQ(o.type, kTelCatadioptric);
    ASSERT_EQ(apply(o, "{\"tel\":1200}"), nullptr);
    EXPECT_EQ(o.type, kTelCatadioptric);
    // A finder preset keeps its own telescope text.
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":-1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    ASSERT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    opticsFits(o, f);
    EXPECT_STREQ(f.telescope, "finder 200 mm");
    // "clear" resets it to a mirror, and no telescope has no other type.
    ASSERT_EQ(apply(o, "{\"clear\":true}"), nullptr);
    EXPECT_EQ(o.type, kTelMirror);
    EXPECT_STREQ(apply(o, "{\"type\":\"refractor\"}"), "invalid");
    o.type = 3;
    EXPECT_FALSE(opticsValid(o));
}

TEST(OpticsTest, MigratesTheOpt5WithAMirror)
{
    Optics k = kit();
    k.type   = kTelRefractor;  // never in an OPT5 blob: the byte was padding (any value)
    OpticsV5 v;
    for (const uint16_t pad : {uint16_t{0xFFFF}, uint16_t{500}})  // ... and the two after it (finderAp, m26)
    {
        k.finderAp = pad;
        std::memcpy(&v, &k, sizeof(v));
        Optics o{};
        ASSERT_TRUE(opticsFromV5(v, o)) << pad;
        EXPECT_EQ(o.finderAp, 0) << pad;
    }
    Optics o{};
    ASSERT_TRUE(opticsFromV5(v, o));
    EXPECT_EQ(o.type, kTelMirror);
    EXPECT_EQ(std::memcmp(&o, &k, offsetof(Optics, type)), 0);
    v.nPresets = kOpticsMaxPresets + 1;  // not a valid copy: the caller keeps its own
    EXPECT_FALSE(opticsFromV5(v, o));
    // An older layout reads as a mirror too.
    k.location = kLocExact;
    OpticsV4 v4;
    std::memcpy(&v4, &k, sizeof(v4));
    ASSERT_TRUE(opticsFromV4(v4, o));
    EXPECT_EQ(o.type, kTelMirror);
    EXPECT_EQ(o.finderAp, 0);
}

TEST(OpticsTest, SiteByTheLocationSetting)
{
    const double lat = -33.8569, lon = 151.2153;
    OpticsSite s = opticsSite(kLocOff, true, lat, true, lon);
    EXPECT_FALSE(s.hasLat);
    EXPECT_FALSE(s.hasLon);
    s = opticsSite(kLocExact, true, lat, true, lon);
    EXPECT_TRUE(s.hasLat && s.hasLon);
    EXPECT_DOUBLE_EQ(s.lat, lat);
    EXPECT_DOUBLE_EQ(s.lon, lon);
    s = opticsSite(kLocLat, true, lat, true, lon);
    EXPECT_TRUE(s.hasLat);
    EXPECT_FALSE(s.hasLon);  // never the longitude
    EXPECT_DOUBLE_EQ(s.lat, lat);
    s = opticsSite(kLocFuzzy, true, lat, true, lon);  // decimals dropped
    EXPECT_DOUBLE_EQ(s.lat, -33);
    EXPECT_DOUBLE_EQ(s.lon, 151);
    s = opticsSite(kLocFuzzy, true, -0.6, true, 0.4);
    EXPECT_FALSE(std::signbit(s.lat));  // 0, never "-0"
    EXPECT_DOUBLE_EQ(s.lon, 0);
    // A part not known stays out; out of range or not a number: out.
    s = opticsSite(kLocExact, false, lat, true, lon);
    EXPECT_FALSE(s.hasLat);
    EXPECT_TRUE(s.hasLon);
    s = opticsSite(kLocExact, true, 91, true, NAN);
    EXPECT_FALSE(s.hasLat || s.hasLon);
    // A re-stack filters the frame's own (already cut) values again: only ever narrower.
    s = opticsSite(kLocExact, true, -33, true, 151);
    EXPECT_DOUBLE_EQ(s.lat, -33);
    s = opticsSite(9, true, lat, true, lon);
    EXPECT_FALSE(s.hasLat || s.hasLon);
}

// test_optics_cards (m18): the optics as separate values for the FITS and EXIF, per preset kind: the telescope's own
// focal length (the finder's with a finder preset), the eyepiece and its field, the Barlow (1 = none), the camera lens
// (afocal only) and the camera position; nothing without an active preset.
TEST(OpticsTest, SeparateCardsPerPresetKind)
{
    Optics o = kit();  // afocal, 12.5 mm (50 deg) active, no Barlow, 3.6 mm lens
    FitsOptics f;
    opticsFits(o, f);
    EXPECT_DOUBLE_EQ(f.telFocal, 700);
    EXPECT_DOUBLE_EQ(f.eyepFl, 12.5);
    EXPECT_DOUBLE_EQ(f.eyepAfov, 50);
    EXPECT_DOUBLE_EQ(f.barlow, 1);
    EXPECT_NEAR(f.camLens, 3.6, 1e-6);
    EXPECT_STREQ(f.camPos, "eyepiece");
    // Afocal with a Barlow.
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":0,\"pb\":1}"), nullptr);
    ASSERT_EQ(apply(o, "{\"preset\":3}"), nullptr);
    opticsFits(o, f);
    EXPECT_DOUBLE_EQ(f.eyepFl, 25);
    EXPECT_DOUBLE_EQ(f.barlow, 3);
    // An eyepiece with no known field: no EYEPAFOV.
    o.eyes[0].afov = 0;
    opticsFits(o, f);
    EXPECT_DOUBLE_EQ(f.eyepAfov, 0);
    // The finder (afocal): its own focal length.
    ASSERT_EQ(apply(o, "{\"addPreset\":true,\"pe\":2,\"pb\":-1,\"pos\":\"finder\",\"ffl\":200}"), nullptr);
    ASSERT_EQ(apply(o, "{\"preset\":4}"), nullptr);
    opticsFits(o, f);
    EXPECT_DOUBLE_EQ(f.telFocal, 200);
    EXPECT_DOUBLE_EQ(f.eyepFl, 8);
    EXPECT_NEAR(f.camLens, 3.6, 1e-6);
    EXPECT_STREQ(f.camPos, "finder");
    // Prime focus with the reducer: no eyepiece, no camera lens.
    Optics p = kit();
    ASSERT_EQ(apply(p, "{\"addPreset\":true,\"pe\":-1,\"pb\":2}"), nullptr);
    ASSERT_EQ(apply(p, "{\"mode\":\"prime\"}"), nullptr);
    opticsFits(p, f);
    EXPECT_DOUBLE_EQ(f.telFocal, 700);
    EXPECT_DOUBLE_EQ(f.eyepFl, 0);
    EXPECT_DOUBLE_EQ(f.eyepAfov, 0);
    EXPECT_DOUBLE_EQ(f.camLens, 0);
    EXPECT_DOUBLE_EQ(f.barlow, 0.5);
    EXPECT_STREQ(f.camPos, "prime");
    // The FITS header carries them, two blocks.
    FitsHeader h{16, 1280, 948, 2.0, 4, nullptr, nullptr, "GRBG", "LIGHT", 0, nullptr, nullptr, nullptr, &f, 0};
    char buf[kFitsHeaderMax], v[24];
    ASSERT_EQ(fitsHeader(h, buf, sizeof(buf)), kFitsHeaderMax);
    ASSERT_TRUE(fitsCard(buf, sizeof(buf), "CAMPOS", v, sizeof(v)));
    EXPECT_STREQ(v, "prime");
    ASSERT_TRUE(fitsCard(buf, sizeof(buf), "BARLOW", v, sizeof(v)));
    EXPECT_STREQ(v, "0.5");
    // No active preset: no optics cards at all.
    Optics none = kit();
    none.activeIdx = -1;
    opticsFits(none, f);
    EXPECT_DOUBLE_EQ(f.focalLen, 0);
    EXPECT_DOUBLE_EQ(f.telFocal, 0);
    EXPECT_STREQ(f.camPos, "");
}
