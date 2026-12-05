#include <gtest/gtest.h>
#include <cstring>
#include <set>
#include <string>
#include "UiHarness.hpp"
#include "core/MotorConfig.hpp"
#include "core/ui/UiProtocol.hpp"
#include "core/ui/UiSettings.hpp"

// The Motors rows of the settings table (group M): table, store migration, :XCS rules, the LCD's Motors pages.

namespace {

using core::SettingId;
using core::UiSettings;

std::string xcl(SettingId id, const UiSettings &s)
{
    char b[127];
    const size_t n = core::formatSettingRow(b, sizeof b, static_cast<uint8_t>(id), s);
    return std::string(b, n);
}

std::string row(const std::string &label, const std::string &value)
{
    return label + std::string(19 - label.size() - value.size(), ' ') + value;
}

// A block as v0.12.0 stored it: marker 0xA4, the eight rows up to the level tolerance, then the flags byte.
void oldBlock(uint8_t *b, const UiSettings &s, uint8_t flags)
{
    uint8_t now[UiSettings::kStoreBytes];
    s.save(now);
    memset(b, 0xFF, UiSettings::kStoreBytes);  // whatever followed the 18-byte block
    memcpy(b, now, 1 + 2 * UiSettings::kLevelRows);
    b[0] = UiSettings::kFlagsMarker;
    b[1 + 2 * UiSettings::kLevelRows] = flags;
}

// A block as v0.13.0 stored it: marker 0xA5, the rows up to lvldec, then the flags byte.
void decZeroBlock(uint8_t *b, const UiSettings &s, uint8_t flags)
{
    uint8_t now[UiSettings::kStoreBytes];
    s.save(now);
    memset(b, 0xFF, UiSettings::kStoreBytes);
    memcpy(b, now, 1 + 2 * UiSettings::kDecZeroRows);
    b[0] = UiSettings::kDecZeroMarker;
    b[1 + 2 * UiSettings::kDecZeroRows] = flags;
}

Ui &idleUi(Ui &u)
{
    u.m.state = MountState::Idle;
    u.m.stepsPerDeg[0] = 881.24f;
    u.m.stepsPerDeg[1] = 2000.0f;
    u.tick();
    return u;
}

// Status -> Settings -> Motors -> the motor on row `motor`.
void motorPage(Ui &u, int motor)
{
    u.click();
    u.turn(4);
    u.click();  // Settings
    u.turn(7);
    EXPECT_TRUE(u.inv("Motors"));
    u.click();
    EXPECT_TRUE(u.drew("MOTORS"));
    u.turn(static_cast<int8_t>(motor));
    u.click();
}

}  // namespace

TEST(UiMotorsTest, TableRowsAndWireFormat)
{
    UiSettings s;
    std::set<std::string> keys;
    int motors = 0;
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
    {
        const core::SettingRow &r = core::settingRow(static_cast<SettingId>(i));
        EXPECT_TRUE(keys.insert(r.key).second) << r.key;
        if (r.group == core::SettingGroup::Motors)
        {
            ++motors;
            EXPECT_TRUE(r.axis == 0 || r.axis == 1 || r.axis == 2 || r.axis == 4) << r.key;
        }
        EXPECT_LE(xcl(static_cast<SettingId>(i), s).size(), 126u);  // the bridge's kReply too (127 with the '#')
    }
    EXPECT_EQ(38, motors);  // + the RA (4), DEC (2), AZ (1) and ALT (1) limit rows
    EXPECT_EQ("9,I,100,707,707,707,M,racur,mA|RA Current|RA Akim|||0", xcl(SettingId::RaCurrent, s));
    EXPECT_EQ("8,I,1000,9999,8812,8812,M,rasteps,st/deg|RA Steps|RA Adim|||1", xcl(SettingId::RaSteps, s));
    EXPECT_EQ("18,E,0,1,0,0,M,decchop,|DEC Mode|DEC Mod|Stealth/Spread|Sessiz/Guclu|0", xcl(SettingId::DecChop, s));
    EXPECT_EQ("25,B,0,1,0,0,M,azinv,|AZ Invert|AZ Ters|Off/On|Kapali/Acik|0", xcl(SettingId::AzInvert, s));
    EXPECT_EQ("34,I,-1800,1800,0,0,L,lvldec,deg|||||1", xcl(SettingId::RetiredLvlDec, s));  // retired: no label
    EXPECT_EQ("35,I,0,2000,0,0,M,rabl,st|RA Backlash|RA Bosluk|||0", xcl(SettingId::RaBacklash, s));
    EXPECT_EQ("36,I,0,2000,0,0,M,decbl,st|DEC Backlash|DEC Bosluk|||0", xcl(SettingId::DecBacklash, s));
    EXPECT_EQ("37,I,0,9999,0,0,M,azbl,st|AZ Backlash|AZ Bosluk|||0", xcl(SettingId::AzBacklash, s));
    EXPECT_EQ("38,I,0,9999,0,0,M,altbl,st|ALT Backlash|ALT Bosluk|||0", xcl(SettingId::AltBacklash, s));
    // The user's setup rows (appended): RA limits in 0.01 h, DEC limits in degrees, the System rows (phone group S).
    EXPECT_EQ("39,I,100,900,500,500,M,raliml,h|RA Limit L|RA Sinir sol|||2", xcl(SettingId::RaLimitL, s));
    EXPECT_EQ("41,I,100,900,675,675,M,ratrklim,h|RA Track lim|RA Takip snr|||2", xcl(SettingId::RaTrackLimit, s));
    EXPECT_EQ("43,I,1,180,135,135,M,declimu,deg|DEC Limit up|DEC Sinir ust|||0", xcl(SettingId::DecLimitUp, s));
    EXPECT_EQ("45,B,0,1,0,0,S,trackboot,|Start track|Basta takip|Off/On|Kapali/Acik|0", xcl(SettingId::TrackOnBoot, s));
    EXPECT_EQ("47,B,0,1,1,1,L,mpu,|||Off/On|Kapali/Acik|0", xcl(SettingId::RetiredMpu, s));  // retired
    // AZ and ALT software limits, degrees from home (v0.20, appended).
    EXPECT_EQ("48,I,1,15,5,5,M,azlim,deg|AZ Limit|AZ Sinir|||0", xcl(SettingId::AzLimit, s));
    EXPECT_EQ("49,I,1,15,5,5,M,altlim,deg|ALT Limit|ALT Sinir|||0", xcl(SettingId::AltLimit, s));
    EXPECT_EQ(103, UiSettings::kStoreBytes);  // of the 182-byte EEPROM slot (UI_SETTINGS_BYTES): room for 39 more rows
}

TEST(UiMotorsTest, MotorConfigFollowsTheRows)
{
    UiSettings s;
    s.set(SettingId::DecCurrent, 600);
    s.set(SettingId::DecHold, 20);
    s.set(SettingId::DecChop, 1);
    s.set(SettingId::AltInvert, 1);
    s.set(SettingId::AzSpeed, 3000);
    s.set(SettingId::RaAccel, 4000);
    const core::MotorConfig c = core::motorConfigOf(s);
    EXPECT_EQ(707, c.m[0].currentMa);
    EXPECT_EQ(4000, c.m[0].accel);
    EXPECT_EQ(600, c.m[1].currentMa);
    EXPECT_EQ(20, c.m[1].holdPct);
    EXPECT_TRUE(c.m[1].spread);
    EXPECT_FALSE(c.m[1].invert);
    EXPECT_EQ(3000, c.m[2].speed);
    EXPECT_EQ(162, c.m[3].currentMa);
    EXPECT_TRUE(c.m[3].invert);
    EXPECT_EQ(0, c.m[1].backlash);
    s.set(SettingId::DecBacklash, 120);
    s.set(SettingId::AltBacklash, 3000);
    EXPECT_EQ(120, core::motorConfigOf(s).m[1].backlash);
    EXPECT_EQ(3000, core::motorConfigOf(s).m[3].backlash);
    EXPECT_FALSE(core::motorChange(c.m[0], c.m[0]).any());
    core::MotorAxisConfig w = c.m[0];
    w.holdPct = 10;
    const core::MotorChange ch = core::motorChange(c.m[0], w);
    EXPECT_TRUE(ch.current && !ch.spread && !ch.invert && !ch.motion);
}

// RA and DEC hold 30 % by default (v0.20: 50 % ran the motors hot on the bench). A block stored before keeps its 50.
TEST(UiMotorsTest, HoldDefaultsTo30ButAStoredHoldStays)
{
    UiSettings fresh;
    EXPECT_EQ(30, fresh.get(SettingId::RaHold));
    EXPECT_EQ(30, fresh.get(SettingId::DecHold));
    EXPECT_EQ(30, core::settingRow(SettingId::RaHold).def);
    EXPECT_EQ(30, core::settingRow(SettingId::DecHold).def);
    EXPECT_EQ("10,I,0,100,30,30,M,rahold,%|RA Hold|RA Tutma|||0", xcl(SettingId::RaHold, fresh));
    UiSettings was;  // a board in the field: 50 stored
    was.set(SettingId::RaHold, 50);
    was.set(SettingId::DecHold, 50);
    uint8_t b[UiSettings::kStoreBytes];
    was.save(b);
    UiSettings loaded;
    ASSERT_TRUE(loaded.load(b));
    EXPECT_EQ(50, loaded.get(SettingId::RaHold));
    EXPECT_EQ(50, loaded.get(SettingId::DecHold));
}

TEST(UiMotorsTest, BoardDefaultsReplaceTheTableOnes)
{
    const core::SettingRow saved = core::settingRow(SettingId::AzCurrent);
    core::setRowDefault(SettingId::AzCurrent, 120, 120);  // a board configured lower: its value is also the ceiling
    UiSettings s;
    uint8_t blank[UiSettings::kStoreBytes] = {};
    s.load(blank);
    EXPECT_EQ(120, s.get(SettingId::AzCurrent));
    EXPECT_EQ(120, core::settingRow(SettingId::AzCurrent).max);
    EXPECT_FALSE(UiSettings::inRange(SettingId::AzCurrent, 121));
    core::setRowDefault(SettingId::AzCurrent, 20, 30000);  // default under min: clamped; max capped at 9999
    EXPECT_EQ(50, core::settingRow(SettingId::AzCurrent).def);
    EXPECT_EQ(9999, core::settingRow(SettingId::AzCurrent).max);
    core::setRowDefault(SettingId::AzCurrent, saved.def, saved.max);
    EXPECT_EQ(saved.def, core::settingRow(SettingId::AzCurrent).def);
    EXPECT_EQ(saved.max, core::settingRow(SettingId::AzCurrent).max);
}

// v0.12.0's 0xA4 block keeps its eight rows; the Motors rows and the DEC zero start at defaults.
TEST(UiMotorsTest, OldFlagsBlockLoadsWithMotorDefaults)
{
    UiSettings old, d;
    old.set(SettingId::MinAlt, 12);
    old.set(SettingId::RetiredLvlRa, -33);
    uint8_t b[UiSettings::kStoreBytes];
    oldBlock(b, old, 1);
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(12, r.get(SettingId::MinAlt));
    EXPECT_EQ(-33, r.get(SettingId::RetiredLvlRa));
    for (uint8_t i = UiSettings::kLevelRows; i < static_cast<uint8_t>(SettingId::Count); ++i)
        EXPECT_EQ(d.get(static_cast<SettingId>(i)), r.get(static_cast<SettingId>(i))) << int(i);
}

// The flags byte (the retired level calibration) is written 0 and read by nothing.
TEST(UiMotorsTest, FullBlockRoundTripsFlagsIgnored)
{
    UiSettings s;
    s.set(SettingId::RaCurrent, 500);
    s.set(SettingId::AltAccel, 900);
    s.set(SettingId::RetiredLvlDec, -1234);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    EXPECT_EQ(UiSettings::kStoreMarker, b[0]);
    EXPECT_EQ(0, b[UiSettings::kFlagsByte]);
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(500, r.get(SettingId::RaCurrent));
    EXPECT_EQ(900, r.get(SettingId::AltAccel));
    EXPECT_EQ(-1234, r.get(SettingId::RetiredLvlDec));
    for (uint8_t f : {uint8_t(0xFF), uint8_t(2)})
    {
        b[UiSettings::kFlagsByte] = f;
        UiSettings g;
        ASSERT_TRUE(g.load(b));
        EXPECT_EQ(500, g.get(SettingId::RaCurrent));
        EXPECT_EQ(-1234, g.get(SettingId::RetiredLvlDec));
    }
}

// 0xA4 to 0xA5 cut after any number of byte writes: the old settings, the defaults or the new ones, never a mix.
TEST(UiMotorsTest, MigrationFromTheOldBlockIsPowerCutSafe)
{
    UiSettings old, defaults;
    old.set(SettingId::Beep, 0);
    old.set(SettingId::RetiredLvlAlt, 250);
    uint8_t before[UiSettings::kStoreBytes];
    oldBlock(before, old, 1);
    UiSettings was;
    ASSERT_TRUE(was.load(before));
    UiSettings after = was;
    after.set(SettingId::DecSpeed, 900);
    uint8_t next[UiSettings::kStoreBytes];
    after.save(next);
    auto same = [](const UiSettings &a, const UiSettings &b) {
        for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
            if (a.get(static_cast<SettingId>(i)) != b.get(static_cast<SettingId>(i)))
                return false;
        return true;
    };
    for (int cut = 0; cut <= UiSettings::kStoreBytes + 1; ++cut)
    {
        uint8_t mem[UiSettings::kStoreBytes];
        memcpy(mem, before, sizeof mem);
        int budget = cut;
        core::storeSettingsBlock(mem[0], next, UiSettings::kStoreBytes, [&](uint8_t i, uint8_t v) {
            if (budget-- > 0)
                mem[i] = v;
        });
        UiSettings got;
        got.load(mem);
        EXPECT_TRUE(same(got, was) || same(got, defaults) || same(got, after)) << "cut " << cut;
    }
}

// v0.13.0's 0xA5 block keeps every row; the backlash rows start at 0 (off).
TEST(UiMotorsTest, DecZeroBlockLoadsWithBacklashOff)
{
    UiSettings old;
    old.set(SettingId::RaCurrent, 500);
    old.set(SettingId::RetiredLvlDec, -77);
    uint8_t b[UiSettings::kStoreBytes];
    decZeroBlock(b, old, 3);
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(500, r.get(SettingId::RaCurrent));
    EXPECT_EQ(-77, r.get(SettingId::RetiredLvlDec));
    for (SettingId id : core::kMotorBacklash)
        EXPECT_EQ(0, r.get(id));
}

// 0xA5 to 0xA6 cut after any number of byte writes: the old settings, the defaults or the new ones, never a mix.
TEST(UiMotorsTest, MigrationToTheBacklashBlockIsPowerCutSafe)
{
    UiSettings old, defaults;
    old.set(SettingId::DecAccel, 4000);
    uint8_t before[UiSettings::kStoreBytes];
    decZeroBlock(before, old, 1);
    UiSettings was;
    ASSERT_TRUE(was.load(before));
    UiSettings after = was;
    after.set(SettingId::DecBacklash, 150);
    uint8_t next[UiSettings::kStoreBytes];
    after.save(next);
    auto same = [](const UiSettings &a, const UiSettings &b) {
        for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
            if (a.get(static_cast<SettingId>(i)) != b.get(static_cast<SettingId>(i)))
                return false;
        return true;
    };
    for (int cut = 0; cut <= UiSettings::kStoreBytes + 1; ++cut)
    {
        uint8_t mem[UiSettings::kStoreBytes];
        memcpy(mem, before, sizeof mem);
        int budget = cut;
        core::storeSettingsBlock(mem[0], next, UiSettings::kStoreBytes, [&](uint8_t i, uint8_t v) {
            if (budget-- > 0)
                mem[i] = v;
        });
        UiSettings got;
        got.load(mem);
        EXPECT_TRUE(same(got, was) || same(got, defaults) || same(got, after)) << "cut " << cut;
    }
}

// Backlash rows: no driver write, so they may change while the mount tracks (guiding); never while it slews.
TEST(UiMotorsTest, XcsBacklashRowsWhileTrackingNotWhileSlewing)
{
    Ui u;
    u.tick();  // tracking
    EXPECT_TRUE(u.ui.applySetting(SettingId::DecBacklash, 140));
    EXPECT_EQ(140, u.ui.settings().get(SettingId::DecBacklash));
    EXPECT_FALSE(u.ui.applySetting(SettingId::DecBacklash, 2001));
    u.state(MountState::Slewing);
    EXPECT_FALSE(u.ui.applySetting(SettingId::RaBacklash, 10));
    EXPECT_EQ(0, u.ui.settings().get(SettingId::RaBacklash));
}

TEST(UiMotorsTest, LcdBacklashIsTheRowAfterTheMotorRows)
{
    Ui u;
    idleUi(u);
    motorPage(u, 3);  // ALT: six rows, then Backlash, then its limit row
    u.state(MountState::Tracking);
    u.tick(600);
    u.turn(6);
    EXPECT_TRUE(u.inv(row("Backlash", "0st").c_str()));
    u.click();  // edit: allowed while tracking
    u.turn(4);
    EXPECT_TRUE(u.drew(row("Backlash", ">20st").c_str()));
    u.click();
    EXPECT_EQ(20, u.ui.settings().get(SettingId::AltBacklash));
    u.turn(2);  // the limit row, then Back
    EXPECT_TRUE(u.inv("Back"));
    EXPECT_TRUE(u.drew(row("Backlash", "20st").c_str()));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiMotorsTest, AzAltLimitIsTheRowAfterBacklashOnTheirPages)
{
    for (const int motor : {2, 3})  // AZ, ALT
    {
        Ui u;
        idleUi(u);
        motorPage(u, motor);
        u.state(MountState::Tracking);
        u.tick(600);
        u.turn(7);  // six rows, Backlash, then the limit row
        EXPECT_TRUE(u.inv(row("Limit", "5deg").c_str())) << motor;
        u.click();  // edit: allowed while tracking
        u.turn(2);
        u.click();
        EXPECT_EQ(7, u.ui.settings().get(motor == 2 ? SettingId::AzLimit : SettingId::AltLimit)) << motor;
        u.turn(1);  // then only Back
        EXPECT_TRUE(u.inv("Back")) << motor;
        EXPECT_EQ(0, u.c.violations);
    }
    Ui v;
    idleUi(v);
    EXPECT_TRUE(v.ui.applySetting(SettingId::AzLimit, 15));
    EXPECT_FALSE(v.ui.applySetting(SettingId::AzLimit, 16));
    EXPECT_FALSE(v.ui.applySetting(SettingId::AltLimit, 0));
    v.state(MountState::Slewing);
    EXPECT_FALSE(v.ui.applySetting(SettingId::AltLimit, 6));  // limits change at rest or while tracking, not while moving
}

TEST(UiMotorsTest, XcsMotorRowsOnlyWhileIdle)
{
    Ui u;
    u.tick();  // tracking
    EXPECT_FALSE(u.ui.applySetting(SettingId::RaCurrent, 600));
    EXPECT_EQ(707, u.ui.settings().get(SettingId::RaCurrent));
    u.state(MountState::Slewing);
    EXPECT_FALSE(u.ui.applySetting(SettingId::DecChop, 1));
    u.state(MountState::Idle);
    EXPECT_TRUE(u.ui.applySetting(SettingId::RaCurrent, 600));
    EXPECT_EQ(600, u.ui.settings().get(SettingId::RaCurrent));
    EXPECT_FALSE(u.ui.applySetting(SettingId::AzCurrent, 200));  // over the 28BYJ-48 ceiling
    EXPECT_FALSE(u.ui.applySetting(SettingId::RaCurrent, 708));  // over the configured (rated) current
    EXPECT_TRUE(u.ui.applySetting(SettingId::MinAlt, 5));        // other rows as before, tracking or not
}

// The steps rows are the mount's (EEPROM): a set goes to the mount, the row follows the mount's value.
TEST(UiMotorsTest, StepsRowsMirrorTheMount)
{
    Ui u;
    idleUi(u);
    EXPECT_EQ(8812, u.ui.settings().get(SettingId::RaSteps));
    EXPECT_EQ(2000, u.ui.settings().get(SettingId::DecSteps));
    u.acts();
    ASSERT_TRUE(u.ui.applySetting(SettingId::RaSteps, 8800));
    UiAction a;
    ASSERT_TRUE(Ui::find(u.acts(), Kind::SetStepsPerDeg, a));
    EXPECT_EQ(8800, a.a);
    EXPECT_EQ(0, a.b);
    u.tick();  // the mount has not taken it yet: the row keeps the new value
    EXPECT_EQ(8800, u.ui.settings().get(SettingId::RaSteps));
    u.m.stepsPerDeg[0] = 880.0f;
    u.tick();
    EXPECT_EQ(8800, u.ui.settings().get(SettingId::RaSteps));
    u.m.stepsPerDeg[1] = 2133.4f;  // :XSD from another client
    u.tick();
    EXPECT_EQ(2133, u.ui.settings().get(SettingId::DecSteps));
    ASSERT_TRUE(u.ui.applySetting(SettingId::DecSteps, 2000));
    ASSERT_TRUE(Ui::find(u.acts(), Kind::SetStepsPerDeg, a));
    EXPECT_EQ(2000, a.a);
    EXPECT_EQ(1, a.b);
}

TEST(UiMotorsTest, LcdEditsACurrentAndCyclesAChoice)
{
    Ui u;
    idleUi(u);
    motorPage(u, 1);  // DEC
    EXPECT_TRUE(u.drew("MOTORS"));
    EXPECT_TRUE(u.drew("DEC"));
    EXPECT_TRUE(u.drew(row("Steps", "2000st/deg").c_str()));
    u.turn(1);
    EXPECT_TRUE(u.inv(row("Current", "707mA").c_str()));
    u.click();  // edit
    u.turn(-2);
    EXPECT_TRUE(u.drew(row("Current", ">687mA").c_str()));
    EXPECT_EQ(707, u.ui.settings().get(SettingId::DecCurrent));
    u.click();  // save
    EXPECT_EQ(687, u.ui.settings().get(SettingId::DecCurrent));
    u.click();  // edit again: never past the configured current
    u.turn(5);
    EXPECT_TRUE(u.drew(row("Current", ">707mA").c_str()));
    u.click();
    EXPECT_EQ(707, u.ui.settings().get(SettingId::DecCurrent));
    u.acts();
    u.turn(-1);  // Steps: click, click without a turn writes nothing to the mount
    u.click();
    u.click();
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetStepsPerDeg));
    u.turn(1);
    u.turn(2);  // Mode
    u.click();
    EXPECT_EQ(1, u.ui.settings().get(SettingId::DecChop));
    EXPECT_TRUE(u.drew(row("Mode", "Spread").c_str()));
    u.turn(-1);  // Hold: edit, then a long press cancels it
    u.click();
    u.turn(-3);
    u.hold();
    EXPECT_EQ(30, u.ui.settings().get(SettingId::DecHold));
    EXPECT_TRUE(u.drew("MOTORS"));
    u.hold();  // back to the motor list, then Settings
    EXPECT_TRUE(u.inv("DEC"));
    u.hold();
    EXPECT_TRUE(u.inv("Motors"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiMotorsTest, LcdRowsLockedWhileTracking)
{
    Ui u;
    idleUi(u);
    motorPage(u, 0);
    u.state(MountState::Tracking);
    u.tick(600);  // past the click ignore that a state change arms
    u.turn(1);
    u.click();
    EXPECT_TRUE(u.drew("Stop the mount first"));
    EXPECT_EQ(707, u.ui.settings().get(SettingId::RaCurrent));
    UiAction a;
    EXPECT_TRUE(Ui::find(u.acts(), Kind::BeepError, a));
}
