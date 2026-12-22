#include <gtest/gtest.h>
#include <cstring>
#include <string>
#include "UiHarness.hpp"
#include "core/ui/UiProtocol.hpp"
#include "core/ui/UiSettings.hpp"
#include "core/ui/lang/de.hpp"
#include "core/ui/lang/en.hpp"
#include "core/ui/lang/es.hpp"
#include "core/ui/lang/fr.hpp"
#include "core/ui/lang/tr.hpp"

// The user's setup stored on the board (RA/DEC limits, System rows), the boot splash and Settings > System, and the
// five LCD languages of an official image.

namespace {

using core::SettingId;
using core::UiSettings;

std::string xcl(SettingId id, const UiSettings &s)
{
    char b[127];
    const size_t n = core::formatSettingRow(b, sizeof b, static_cast<uint8_t>(id), s);
    return std::string(b, n);
}

// Some drawn text contains s (list rows are label + padding + value in one string).
bool shows(const Ui &u, const char *s)
{
    for (const auto &x : u.c.texts)
        if (x.s.find(s) != std::string::npos)
            return true;
    return false;
}
bool selected(const Ui &u, const char *s)
{
    for (const auto &x : u.c.texts)
        if (x.inverted && x.s.find(s) != std::string::npos)
            return true;
    return false;
}

// Restores a row's default and maximum after a test changed them (the table is global).
struct RowGuard
{
    SettingId id;
    int def, max;
    explicit RowGuard(SettingId i) : id(i), def(core::settingRow(i).def), max(core::settingRow(i).max) {}
    ~RowGuard() { core::setRowDefault(id, def, max); }
};

}  // namespace

// A board in the field (an 0xA7 block with the 39 rows up to AltBacklash) keeps every saved row; the new setup rows
// start at this build's defaults.
TEST(UiSetupTest, OldBlockKeepsRowsAndNewRowsTakeTheBuildDefaults)
{
    RowGuard g1(SettingId::RaLimitL), g2(SettingId::TrackOnBoot);
    core::setRowDefault(SettingId::RaLimitL, 450, 900);  // a board configured with RA_LIMIT_LEFT 4.5
    core::setRowDefault(SettingId::TrackOnBoot, 1, 1);
    UiSettings s;
    s.set(SettingId::RaCurrent, 500);
    s.set(SettingId::AltBacklash, 321);
    s.set(SettingId::Language, 1);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    b[UiSettings::kCountByte] = UiSettings::kA6Rows;                      // as v0.15/v0.16 stored it
    memset(b + UiSettings::kCountByte + 1, 0xFF, UiSettings::kStoreBytes - UiSettings::kCountByte - 1);  // blank after
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_FALSE(UiSettings::needsMigration(b));  // same marker: the next change writes the longer block
    EXPECT_EQ(500, r.get(SettingId::RaCurrent));
    EXPECT_EQ(321, r.get(SettingId::AltBacklash));
    EXPECT_EQ(1, r.get(SettingId::Language));
    EXPECT_EQ(450, r.get(SettingId::RaLimitL));
    EXPECT_EQ(700, r.get(SettingId::RaLimitR));
    EXPECT_EQ(1, r.get(SettingId::TrackOnBoot));
    EXPECT_EQ(1, r.get(SettingId::RetiredMpu));  // retired: kept as stored

    // Once saved, a later boot of a build with other defaults keeps the user's values (an update never resets them).
    r.set(SettingId::RaLimitL, 600);
    r.save(b);
    core::setRowDefault(SettingId::RaLimitL, 500, 900);
    UiSettings again;
    ASSERT_TRUE(again.load(b));
    EXPECT_EQ(600, again.get(SettingId::RaLimitL));
    EXPECT_EQ(1, again.get(SettingId::TrackOnBoot));
}

TEST(UiSetupTest, LimitRowsAndTheirLocks)
{
    Ui u;
    u.m.state = MountState::Tracking;
    u.tick();
    EXPECT_TRUE(u.ui.applySetting(SettingId::RaLimitL, 525));  // limits change while tracking (not while slewing)
    EXPECT_EQ(525, u.ui.settings().get(SettingId::RaLimitL));
    EXPECT_FALSE(u.ui.applySetting(SettingId::RaLimitL, 950));  // out of range
    u.state(MountState::Slewing);
    EXPECT_FALSE(u.ui.applySetting(SettingId::RaTrackLimit, 600));
    EXPECT_FALSE(u.ui.applySetting(SettingId::RaCurrent, 600));
}

// The DEC limit rows mirror the mount's own limits (EEPROM), and a set goes to the mount.
TEST(UiSetupTest, DecLimitsMirrorTheMount)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.decLimitDeg[0] = 120.0f;
    u.m.decLimitDeg[1] = 100.4f;
    u.tick();
    EXPECT_EQ(120, u.ui.settings().get(SettingId::DecLimitUp));
    EXPECT_EQ(100, u.ui.settings().get(SettingId::DecLimitDown));
    u.acts();
    ASSERT_TRUE(u.ui.applySetting(SettingId::DecLimitDown, 90));
    UiAction a;
    ASSERT_TRUE(Ui::find(u.acts(), Kind::SetDecLimit, a));
    EXPECT_EQ(90, a.a);
    EXPECT_EQ(1, a.b);  // down
    u.tick();  // the mount has not taken it yet: the row keeps the new value, not the old mirror
    EXPECT_EQ(90, u.ui.settings().get(SettingId::DecLimitDown));
    u.m.decLimitDeg[1] = 90.0f;
    u.tick();
    EXPECT_EQ(90, u.ui.settings().get(SettingId::DecLimitDown));
}

TEST(UiSetupTest, MotorPageListsTheLimitRows)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.stepsPerDeg[0] = 881.24f;
    u.tick();
    u.click();     // menu
    u.turn(4);     // Settings
    u.click();
    u.turn(7);     // Motors (no Level page in this build)
    u.click();
    u.click();     // RA
    u.turn(8);     // past its 7 rows and Backlash: the first limit row
    EXPECT_TRUE(shows(u, "Limit L"));
    EXPECT_TRUE(shows(u, "5.00h"));
    u.turn(3);
    EXPECT_TRUE(shows(u, "Ring end"));
    u.turn(3);     // over the two load rows
    EXPECT_TRUE(selected(u, "Back"));  // the longest page keeps its Back row
    u.turn(-3);
    u.click();     // edit
    u.turn(2);     // 0.05 h per detent
    u.click();     // save
    EXPECT_EQ(710, u.ui.settings().get(SettingId::RaPhysLimit));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiSetupTest, SystemPageAndSplash)
{
    Ui u;
    u.ui.setFirmware("0.17.0-beta.1", "MKS Robin E3", false);
    u.m.state = MountState::Idle;
    u.tick();
    EXPECT_TRUE(shows(u, "OAC"));  // the boot splash
    EXPECT_TRUE(shows(u, "0.17.0-beta.1"));
    EXPECT_TRUE(shows(u, "MKS Robin E3"));
    EXPECT_TRUE(shows(u, "Custom build"));
    u.m.net.seen = true;  // Iris is up: no Connecting step
    u.tick(UiController::kSplashMs + 10);
    EXPECT_FALSE(shows(u, "Custom build"));  // then the status screen
    u.click();
    u.turn(4);
    u.click();     // Settings
    u.turn(8);     // System, after Motors
    EXPECT_TRUE(selected(u, "System"));
    u.click();
    EXPECT_TRUE(shows(u, "SYSTEM"));
    EXPECT_TRUE(shows(u, "Motus 0.17.0-beta.1"));
    u.turn(5);
    EXPECT_TRUE(shows(u, "Custom build"));  // the build line, below the version and the board
    u.turn(-5);
    EXPECT_EQ(0, u.ui.settings().get(SettingId::TrackOnBoot));
    u.click();  // Start track: Off -> On
    EXPECT_EQ(1, u.ui.settings().get(SettingId::TrackOnBoot));
    u.hold();
    EXPECT_TRUE(selected(u, "System"));  // back on its row
    EXPECT_EQ(0, u.c.violations);

    Ui r;  // after a watchdog reset: the REBOOTED page, and no splash behind it
    r.ui.setFirmware("0.17.0", "MKS Robin E3", true);
    r.m.rebooted = true;
    r.m.timeSet = r.m.dateSet = false;
    r.tick();
    EXPECT_TRUE(r.drew("REBOOTED - SET TIME"));
    r.hold();  // back to the status screen within the splash time
    EXPECT_FALSE(r.drew("OAC"));
    EXPECT_TRUE(r.inv("REBOOTED - SET TIME"));  // its warning bar

    Ui o;
    o.ui.setFirmware("0.17.0", "MKS Robin E3", true);
    o.tick();
    EXPECT_TRUE(shows(o, "Official build"));
}

// v0.20 boot: after the splash the screen waits for Iris (its first :XNM, at most kConnectMs), a click skips it, and
// with no Iris the old flow (Status with the setup bar) follows.
namespace {
Ui bootUi(bool official = true)
{
    Ui u;
    u.ui.setFirmware("0.20.0", "MKS Robin E3", official);
    u.m.state = MountState::Idle;
    u.m.dateSet = u.m.timeSet = false;
    return u;
}
}  // namespace

TEST(UiSetupTest, ConnectingToIrisUntilIrisAnswers)
{
    Ui u = bootUi();
    u.tick();
    EXPECT_TRUE(shows(u, "Official build"));  // the splash first
    EXPECT_FALSE(shows(u, "Connecting to Iris"));
    u.tick(UiController::kSplashMs + 10);
    EXPECT_TRUE(shows(u, "Connecting to Iris"));
    EXPECT_FALSE(shows(u, "SET DATE & TIME"));
    u.tick(UiController::kConnectMs / 2);
    EXPECT_TRUE(shows(u, "Connecting to Iris"));
    u.m.net.seen = true;  // the first :XNM
    u.tick(100);
    EXPECT_FALSE(shows(u, "Connecting to Iris"));
    EXPECT_TRUE(u.inv("SET DATE & TIME"));
    u.m.net.seen = false;  // Iris goes quiet later: the step does not come back
    u.tick(core::kNoIrisMs);
    EXPECT_FALSE(shows(u, "Connecting to Iris"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiSetupTest, ConnectingToIrisEndsAfterFifteenSeconds)
{
    Ui u = bootUi();
    u.tick();
    u.tick(UiController::kSplashMs + 10);
    u.tick(UiController::kConnectMs - 20);
    EXPECT_TRUE(shows(u, "Connecting to Iris"));
    u.tick(30);
    EXPECT_FALSE(shows(u, "Connecting to Iris"));
    EXPECT_TRUE(u.inv("SET DATE & TIME"));  // no Iris: today's flow
}

TEST(UiSetupTest, ConnectingToIrisIsSkippedByAClickOnly)
{
    Ui u = bootUi();
    u.tick();
    u.tick(UiController::kSplashMs + 10);
    u.acts();
    u.click();
    EXPECT_FALSE(shows(u, "Connecting to Iris"));
    EXPECT_TRUE(u.inv("SET DATE & TIME"));  // Status, the click did nothing else (no editor)
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Stop));
    u.tick(100);
    EXPECT_FALSE(shows(u, "Connecting to Iris"));

    Ui early = bootUi();  // an input during the splash ends it too
    early.tick();
    early.hold();
    early.tick(UiController::kSplashMs + 10);
    EXPECT_FALSE(shows(early, "Connecting to Iris"));
}

// B3: a click queued in the same tick as the first :XNM only ends the step, as it would a pass earlier (no editor).
TEST(UiSetupTest, AClickWithTheFirstXnmOnlySkipsTheStep)
{
    Ui u = bootUi();
    u.tick();
    u.tick(UiController::kSplashMs + 10);
    EXPECT_TRUE(shows(u, "Connecting to Iris"));
    u.acts();
    u.m.net.seen = true;
    u.t += 10;
    u.ui.onClick(u.t);
    u.tick();
    EXPECT_FALSE(shows(u, "Connecting to Iris"));
    EXPECT_TRUE(u.inv("SET DATE & TIME"));  // Status: the click opened no date editor
    EXPECT_FALSE(shows(u, "SETUP DATE"));
}

TEST(UiSetupTest, ConnectingToIrisNeverOverARebootOrIrisSeenInTheSplash)
{
    Ui r = bootUi();
    r.m.rebooted = true;
    r.tick();
    r.hold();  // off the REBOOTED page
    r.tick(UiController::kSplashMs + 10);
    EXPECT_FALSE(shows(r, "Connecting to Iris"));

    Ui seen = bootUi();
    seen.m.net.seen = true;
    seen.tick();
    seen.tick(UiController::kSplashMs + 10);
    EXPECT_FALSE(shows(seen, "Connecting to Iris"));

    Ui plain;  // no firmware set (the host tests): no boot screens
    plain.m.dateSet = plain.m.timeSet = false;
    plain.tick();
    plain.tick(UiController::kSplashMs + 10);
    EXPECT_FALSE(shows(plain, "Connecting to Iris"));
}

// A click is still STOP the moment anything moves, with the step shown.
TEST(UiSetupTest, ConnectingToIrisClickStopsAMove)
{
    Ui u = bootUi();
    u.tick();
    u.tick(UiController::kSplashMs + 10);
    u.m.state = MountState::Slewing;  // a GoTo from a client
    u.tick(10);
    EXPECT_FALSE(shows(u, "Connecting to Iris"));  // the STOP bar, not "click: skip"
    EXPECT_TRUE(u.inv("click: STOP"));
    u.acts();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Stop));
}

// Item 4: Iris's clock arrives (an LX200 :SC/:SL sets the snapshot's date and time) while on Status: the bar clears by itself and
// the B2 bar order shows the next setup step.
TEST(UiSetupTest, ClockFromIrisClearsTheDateTimeBar)
{
    Ui u = bootUi();
    u.m.net.seen = true;
    u.m.siteSet = false;
    u.m.homeSet = 0;
    u.tick();
    u.tick(UiController::kSplashMs + 10);
    EXPECT_TRUE(u.inv("SET DATE & TIME"));
    u.m.dateSet = true;  // :SC
    u.tick(100);
    EXPECT_TRUE(u.inv("SET TIME"));
    u.m.timeSet = true;  // :SL
    u.tick(100);
    EXPECT_FALSE(shows(u, "SET DATE"));
    EXPECT_FALSE(shows(u, "SET TIME"));
    EXPECT_TRUE(u.inv("SET SITE"));
    u.m.siteSet = true;
    u.tick(100);
    EXPECT_TRUE(u.inv("SET HOME"));
}

// The retired MPU-6050 row (SettingId::RetiredMpu) is on no page.
TEST(UiSetupTest, RetiredMpuRowIsNotOnTheSystemPage)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    u.click();
    u.turn(4);
    u.click();
    u.turn(8);
    u.click();  // System
    EXPECT_FALSE(shows(u, "MPU-6050"));
    EXPECT_TRUE(shows(u, "Knob invert"));
}

// Official images link all five languages; slots 0 and 1 keep their meaning, so a stored Language value survives.
TEST(UiSetupTest, FiveLanguages)
{
    const core::LangTable *const all[] = {&core::lang::en, &core::lang::tr, &core::lang::fr, &core::lang::de, &core::lang::es};
    core::setLcdLanguages(all, 5);
    EXPECT_EQ(5, core::lcdLangCount());
    EXPECT_EQ(4, core::settingRow(SettingId::Language).max);
    EXPECT_EQ(core::Lang::TR, core::lcdLang(1));
    EXPECT_EQ(core::Lang::ES, core::lcdLang(4));
    EXPECT_STREQ("Francais", core::settingChoice(SettingId::Language, 2, core::Lang::EN));
    UiSettings s;
    const std::string row = xcl(SettingId::Language, s);
    EXPECT_LE(row.size(), 126u) << row;  // the :XCL body (127 with the '#')
    EXPECT_NE(std::string::npos, row.find("English/Turkce/Francais/Deutsch/Espanol")) << row;
    Ui u;  // the LCD in German from the stored value
    UiSettings st;
    st.set(SettingId::Language, 3);
    uint8_t b[UiSettings::kStoreBytes];
    st.save(b);
    u.ui.loadSettings(b);
    u.tick();
    u.click();
    EXPECT_TRUE(u.drew("MENÜ") || u.drew("MENU"));
    // Repeats and gaps are skipped; none at all keeps English.
    const core::LangTable *const odd[] = {&core::lang::de, nullptr, &core::lang::de, &core::lang::fr};
    core::setLcdLanguages(odd, 4);
    EXPECT_EQ(2, core::lcdLangCount());
    EXPECT_EQ(core::Lang::FR, core::lcdLang(1));
    core::setLcdLanguages(&core::lang::en, &core::lang::tr);
    EXPECT_EQ(2, core::lcdLangCount());
}

TEST(UiSetupTest, RaLimitsNeverPastTheRingEnd)
{
    // A ring shorter than built (Ring end 5.00 h) with the GoTo rows left at 5.00 / 7.00 h and tracking at 6.75 h.
    const core::RaLimits r = core::clampRaLimits(500, 700, 675, 500);
    EXPECT_EQ(500, r.left);
    EXPECT_EQ(500, r.right);
    EXPECT_EQ(500, r.tracking);
    EXPECT_EQ(500, r.physical);
    const core::RaLimits k = core::clampRaLimits(450, 650, 600, 700);  // inside the ring: unchanged
    EXPECT_EQ(450, k.left);
    EXPECT_EQ(650, k.right);
    EXPECT_EQ(600, k.tracking);
}
