#include <gtest/gtest.h>
#include <cstddef>
#include <cstring>
#include <initializer_list>
#include "core/ui/UiSettings.hpp"
#include "core/ui/UiText.hpp"
#include "core/ui/lang/de.hpp"
#include "core/ui/lang/en.hpp"
#include "core/ui/lang/es.hpp"
#include "core/ui/lang/fr.hpp"
#include "core/ui/lang/tr.hpp"

using core::TextId;
using I = core::TextId;

namespace {

const core::LangTable *const kAll[] = {&core::lang::en, &core::lang::tr, &core::lang::fr, &core::lang::de, &core::lang::es};

// Ids with more room on the LCD than their English or Turkish text uses (screen titles, the footer line, a row label
// with a short value...). Every other id gets the columns of the longer of its EN and TR texts, which the screen tests
// have proven to fit. Keep in step with the screens when a text moves.
struct Room
{
    int cols;
    std::initializer_list<TextId> ids;
};
const Room kRoomy[] = {
    {20,
     {I::FootMenu, I::FootStop, I::FootOk, I::FootSetTime, I::FootNextBack, I::FootCancel, I::FootEdit, I::FootCheck, I::FootSave,
      I::FootAxes, I::FootStep, I::FootMove, I::FootSkip, I::ConnectingIris, I::MsgStopFirst, I::MsgDateTimeFirst, I::MsgSiteFirst, I::MsgHomeFirst}},
    {18, {I::RefBelow, I::RefSun, I::RefInvalid}},
    {17, {I::FaultRa, I::FaultDec, I::FaultDriver, I::FaultAlt, I::FaultMount}},
    {15,
     {I::GoHome, I::Point, I::Adjust, I::Setup, I::Settings, I::StopTracking, I::TrackHere, I::SetHome, I::StatusRow, I::MotorsRow,
      I::NetworkRow, I::DriversRow, I::Back, I::SetHomeAll, I::AlertDate, I::AlertTime, I::AlertSite, I::AlertHome}},
    {14, {I::HdrSetup, I::HdrSettings, I::HdrNetwork, I::HdrDrivers, I::HdrMotors, I::HdrHome, I::HdrWarning}},
    {13,
     {I::SubHours, I::SubMinutes, I::SubSeconds, I::SubSign, I::SubDegrees, I::SubDay, I::SubMonth, I::SubYear, I::SubNorthSouth,
      I::SubEastWest}},
    {12,
     {I::DrvNotFitted, I::DrvTest, I::DrvNoUart, I::DrvOk, I::DrvNoSample, I::DrvHot, I::DrvOpenA, I::DrvOpenB, I::DrvOpenAB,
      I::DrvReset, I::DrvDrvErr, I::DrvOvertemp, I::DrvShortA, I::DrvShortB, I::UtcOffset, I::HdrIdle, I::HdrTracking, I::HdrGoto,
      I::HdrJogging, I::HdrParking, I::HdrHoming, I::HdrParked, I::HdrFault, I::HdrStopped, I::HdrArrived, I::HdrSynced,
      I::HdrHomeSet, I::NetNoIris, I::NetConnecting, I::NetOwnWifi, I::BeepRow}},
    {10, {I::PolarAlt, I::HdrConfirm}},
    {9, {I::MotStealth, I::MotSpread, I::TagSite, I::TagHome}},  // a tag shows only where the row has room
    {8,
     {I::MotCurrent, I::MotHold, I::MotChop, I::MotInvert, I::MotSpeed, I::MotAccel, I::MotBacklash, I::Time,
      I::LangName, I::HdrPoint, I::NetClients, I::TagTime}},
    {9, {I::LimLeft, I::LimRight, I::LimTrack, I::LimPhys, I::LimUp, I::LimDown}},  // label + ">9.00h" / ">180deg"
    {12, {I::TrackBootRow, I::KnobInvRow}},                                         // label + "Kapali", as Beep
    {15, {I::SystemRow, I::Official, I::CustomBuild}},                              // a whole row / splash line
    {14, {I::HdrSystem}},
    {6, {I::MotSteps}},  // RA Steps edits as ">999.9st/deg": 12 columns, a space, of the row's 19
    {6, {I::ModeRow}},
    {20, {I::NetJoinAsked, I::NetIrisOld}},  // footer messages
    {18, {I::NetSaved}},                     // the Network click bar, + ": 5"
    {17, {I::NetNoneSaved}},                 // a list row of its own
    {12, {I::UpdatesRow}},                   // label + "Kararli" / "Estable"
    {7, {I::UpdStable, I::UpdBeta}},
    {8, {I::LoadPlus, I::LoadMinus}},        // a Motors row whose value is a count of 3 digits
    {19, {I::LoadCheckRow, I::LoadSaveRow}},  // whole Drivers rows
    {20,                                      // the load check's lines and footers
     {I::Experimental, I::LoadNormal, I::LoadHigh, I::LoadLow, I::LoadStall, I::LoadNoBase, I::LoadProfile,
      I::LoadOtherSupply, I::LoadBalanced, I::LoadHeavyPlus, I::LoadHeavyMinus, I::LoadWhyStop, I::LoadWhyMotion,
      I::LoadWhyTime, I::LoadWhyLimit, I::LoadWhyFault, I::LoadRefused, I::LoadSaved, I::LoadNothing,
      I::LoadNewRun}},
    {21, {I::LoadAdvice}},                    // a centered 6x10 line, the screen's full width
    {18, {I::LoadSaveAsk}},                   // the confirm's 7x13 line
};

int cols(const char *s)
{
    int n = 0;
    for (; *s; ++s)
        n += (*s & 0xC0) != 0x80;
    return n;
}

int budget(TextId id)
{
    const int i = static_cast<int>(id);
    int b = cols(core::lang::en.text[i]);
    b = cols(core::lang::tr.text[i]) > b ? cols(core::lang::tr.text[i]) : b;
    for (const Room &r : kRoomy)
        for (TextId x : r.ids)
            if (x == id && r.cols > b)
                b = r.cols;
    return b;
}

// Well-formed UTF-8 of code points U+0020..U+00FF only: the LCD's _tf fonts carry exactly Latin-1.
bool latin1Utf8(const char *s)
{
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p; ++p)
    {
        if (*p >= 0x20 && *p <= 0x7E)
            continue;
        if ((*p == 0xC2 || *p == 0xC3) && (p[1] & 0xC0) == 0x80 && (*p == 0xC3 || p[1] >= 0xA0))
        {
            ++p;
            continue;
        }
        return false;
    }
    return true;
}

int count(const char *s, char c)
{
    int n = 0;
    for (; *s; ++s)
        n += *s == c;
    return n;
}

}  // namespace

TEST(UiTextTest, EveryLanguageHasEveryTextWithinItsRoom)
{
    for (const core::LangTable *t : kAll)
    {
        for (size_t i = 0; i < static_cast<size_t>(TextId::Count); ++i)
        {
            const char *s = t->text[i];
            const auto lang = static_cast<int>(t->lang);
            ASSERT_NE(nullptr, s) << lang << " " << i;
            ASSERT_GT(strlen(s), 0u) << lang << " " << i;
            EXPECT_TRUE(latin1Utf8(s)) << lang << " " << i << " " << s;
            EXPECT_LE(cols(s), budget(static_cast<TextId>(i))) << lang << " " << i << " " << s;
            EXPECT_LE(strlen(s), 22u) << lang << " " << i << " " << s;  // a 24-byte line buffer with room for a format
            EXPECT_EQ(count(core::lang::en.text[i], '%'), count(s, '%')) << lang << " " << i << " " << s;
            EXPECT_EQ(nullptr, strpbrk(s, "|#")) << lang << " " << i;
        }
        // Wire and single-letter texts stay ASCII: the language names are :XCL choices; the letters are chars.
        for (TextId id : {I::LangName, I::LtrNorth, I::LtrSouth, I::LtrEast, I::LtrWest})
            for (const char *p = t->text[static_cast<int>(id)]; *p; ++p)
                EXPECT_TRUE(*p >= 0x20 && *p <= 0x7E) << static_cast<int>(t->lang) << " " << static_cast<int>(id);
        for (TextId id : {I::LtrNorth, I::LtrSouth, I::LtrEast, I::LtrWest})
            EXPECT_EQ(1u, strlen(t->text[static_cast<int>(id)]));
    }
}

// The menu's setup lock tag (S6) shows right-aligned at column 19 only when label, a space and tag fit: every language
// keeps it on both rows that carry one (renderMenu), except Turkish "Burayi takip et" (user 2026-12-10: the label
// stays, its row shows no tag; Point below it carries them).
TEST(UiTextTest, EveryLockTagFitsItsMenuRow)
{
    for (const core::LangTable *t : kAll)
        for (TextId row : {I::TrackHere, I::Point})
            for (TextId tag : {I::TagTime, I::TagSite, I::TagHome})
            {
                if (t->lang == core::Lang::TR && row == I::TrackHere)
                    continue;
                const char *l = t->text[static_cast<int>(row)], *g = t->text[static_cast<int>(tag)];
                EXPECT_LE(cols(l) + 1 + cols(g), 19) << static_cast<int>(t->lang) << " " << l << " " << g;
            }
}

TEST(UiTextTest, TurkishExamples)
{
    EXPECT_STREQ("Burayi takip et", core::uiText(TextId::TrackHere, core::Lang::TR));
    EXPECT_STREQ("Ayarlar", core::uiText(TextId::Settings, core::Lang::TR));
    EXPECT_STREQ("DUR", core::uiText(TextId::Stop, core::Lang::TR));
    EXPECT_STREQ("STOP", core::uiText(TextId::Stop, core::Lang::EN));
    EXPECT_STREQ("Settings", core::uiText(TextId::Settings, core::Lang::EN));
    EXPECT_STREQ("Tarih", core::uiText(TextId::Date, core::Lang::TR));
    EXPECT_STREQ("K", core::uiText(TextId::LtrNorth, core::Lang::TR));
    EXPECT_STREQ("N", core::uiText(TextId::LtrNorth, core::Lang::EN));
    EXPECT_STREQ("", core::uiText(TextId::Count, core::Lang::EN));
}

TEST(UiTextTest, ALanguageNotBuiltFallsBackToEnglish)
{
    EXPECT_STREQ("Settings", core::uiText(TextId::Settings, core::Lang::FR));  // the default build: en + tr
    core::setLcdLanguages(&core::lang::fr, &core::lang::de);
    EXPECT_STREQ("Options", core::uiText(TextId::Settings, core::Lang::FR));
    EXPECT_STREQ("Optionen", core::uiText(TextId::Settings, core::Lang::DE));
    EXPECT_STREQ("Settings", core::uiText(TextId::Settings, core::Lang::TR));  // TR not built: English
    EXPECT_STREQ("Settings", core::uiText(TextId::Settings, core::Lang::EN));  // English is always there (:XCL)
    EXPECT_EQ(core::Lang::FR, core::lcdLang(0));
    EXPECT_EQ(core::Lang::DE, core::lcdLang(1));
    EXPECT_EQ(core::Lang::FR, core::lcdLang(7));
    core::setLcdLanguages(&core::lang::en, &core::lang::tr);
}

TEST(UiTextTest, OneLanguageNarrowsTheLanguageRow)
{
    core::setLcdLanguages(&core::lang::de, nullptr);
    EXPECT_EQ(1, core::lcdLangCount());
    EXPECT_EQ(0, core::settingRow(core::SettingId::Language).max);
    EXPECT_EQ(core::Lang::DE, core::lcdLang(1));
    EXPECT_STREQ("Deutsch", core::settingChoice(core::SettingId::Language, 0, core::Lang::EN));
    core::setLcdLanguages(&core::lang::de, &core::lang::de);  // the same table twice is one language
    EXPECT_EQ(1, core::lcdLangCount());
    core::setLcdLanguages(&core::lang::en, &core::lang::tr);
    EXPECT_EQ(2, core::lcdLangCount());
    EXPECT_EQ(1, core::settingRow(core::SettingId::Language).max);
    EXPECT_STREQ("Turkce", core::settingChoice(core::SettingId::Language, 1, core::Lang::EN));
}
