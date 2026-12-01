#include <gtest/gtest.h>
#include <string>
#include "UiHarness.hpp"
#include "core/ui/UiSettings.hpp"

// Settings > Level: the MPU-6050 page (readout, Home+level, Level ALT, Home RA, Calibrate, the level rows).

namespace {

const char kDeg[] = "\xC2\xB0";

std::string row(const std::string &label, const std::string &value)
{
    int vc = 0;
    for (char ch : value)
        vc += (ch & 0xC0) != 0x80;
    return label + std::string(19 - label.size() - vc, ' ') + value;
}

// An idle mount with the sensor reading 41.23 deg ALT and RA -0.44 deg.
Ui &idle(Ui &u)
{
    u.m.state = MountState::Idle;
    u.m.level.built = true;
    u.m.level.sensor = 1;
    u.m.level.altDeg = 41.23f;
    u.m.level.raDeg = -0.44f;
    u.tick();
    core::UiSettings s;  // calibrated (runs are locked before that)
    s.set(core::SettingId::LevelAltOfs, 120);
    s.setLevelCalibrated(true);
    uint8_t b[core::UiSettings::kStoreBytes];
    s.save(b);
    u.ui.loadSettings(b);
    u.tick();
    return u;
}

// Status -> Settings -> Level.
void levelPage(Ui &u)
{
    u.click();
    u.turn(3);
    u.click();
    u.turn(7);
    u.click();
}

UiAction first(Ui &u, Kind k, bool &found)
{
    UiAction a{};
    found = Ui::find(u.acts(), k, a);
    return a;
}

}  // namespace

TEST(UiLevelTest, LevelRowOnlyWhenBuilt)
{
    Ui u;
    idle(u);
    u.click();
    u.turn(3);
    u.click();
    u.turn(7);
    EXPECT_TRUE(u.inv("Level"));
    u.turn(1);
    EXPECT_TRUE(u.inv("Motors"));
    u.turn(1);
    EXPECT_TRUE(u.inv("System"));
    u.turn(1);
    EXPECT_TRUE(u.inv("Back"));
}

TEST(UiLevelTest, PageShowsTheReadingAndTheRows)
{
    Ui u;
    idle(u);
    levelPage(u);
    EXPECT_TRUE(u.drew("LEVEL"));
    EXPECT_TRUE(u.drew("OK"));  // no run yet: the sensor answers
    EXPECT_TRUE(u.inv("Home+level"));
    EXPECT_TRUE(u.drew(row("Level ALT", std::string("41.23") + kDeg).c_str()));
    EXPECT_TRUE(u.drew(row("Home RA", std::string("-0.4") + kDeg).c_str()));
    EXPECT_TRUE(u.drew("Calibrate"));
    u.turn(6);  // scroll to the rows
    EXPECT_TRUE(u.drew(row("Tolerance", std::string("0.10") + kDeg).c_str()));
    EXPECT_TRUE(u.drew(row("ALT offset", std::string("+1.20") + kDeg).c_str()));
    EXPECT_TRUE(u.inv(row("RA zero", std::string("0.0") + kDeg).c_str()));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiLevelTest, RowsStartTheirRuns)
{
    const uint8_t modes[3] = {3, 2, 1};  // Home+level = Sequence, Level ALT = Level, Home RA = HomeRa
    for (int r = 0; r < 3; ++r)
    {
        Ui u;
        idle(u);
        levelPage(u);
        u.acts();
        u.turn(static_cast<int8_t>(r));
        u.click();
        bool found = false;
        const UiAction a = first(u, Kind::LevelStart, found);
        ASSERT_TRUE(found) << r;
        EXPECT_EQ(modes[r], a.a) << r;
    }
}

TEST(UiLevelTest, RunsAreLockedWhileTrackingOrWithoutSensor)
{
    Ui u;
    idle(u);
    levelPage(u);
    u.state(MountState::Tracking);
    u.tick(600);  // row 0 of the menu changed: clicks are ignored for 500 ms
    u.acts();
    u.click();
    auto v = u.actions();
    EXPECT_FALSE(Ui::has(v, Kind::LevelStart));
    EXPECT_TRUE(Ui::has(v, Kind::BeepError));
    EXPECT_TRUE(u.drew("Stop the mount first"));

    Ui w;
    idle(w);
    w.m.level.sensor = 0;
    levelPage(w);
    w.acts();
    EXPECT_TRUE(w.drew("No sensor"));  // header
    EXPECT_TRUE(w.drew(row("Level ALT", "--").c_str()));
    w.turn(3);
    w.click();  // Calibrate
    EXPECT_FALSE(w.drew("POLAR ALT NOW"));
    EXPECT_TRUE(Ui::has(w.actions(), Kind::BeepError));
}

TEST(UiLevelTest, RunsAreLockedUntilCalibrated)
{
    Ui u;
    idle(u);
    core::UiSettings s;  // defaults: both offsets 0
    uint8_t b[core::UiSettings::kStoreBytes];
    s.save(b);
    u.ui.loadSettings(b);
    u.tick();
    levelPage(u);
    u.acts();
    u.click();  // Home+level
    auto v = u.actions();
    EXPECT_FALSE(Ui::has(v, Kind::LevelStart));
    EXPECT_TRUE(u.drew("Calibrate 1st"));
    u.tick(3000);
    u.turn(3);
    u.click();  // Calibrate stays open
    EXPECT_TRUE(u.drew("POLAR ALT NOW"));
}

// The lock is the stored calibration flag, not the offsets: lvlalt edited by hand (:XCS) does not unlock the runs,
// a calibration with both offsets 0 does.
TEST(UiLevelTest, HandEditedOffsetDoesNotUnlockRuns)
{
    Ui u;
    idle(u);
    core::UiSettings s;
    uint8_t b[core::UiSettings::kStoreBytes];
    s.save(b);
    u.ui.loadSettings(b);
    ASSERT_TRUE(u.ui.applySetting(core::SettingId::LevelAltOfs, 150));
    u.tick();
    levelPage(u);
    u.acts();
    u.click();  // Home+level
    EXPECT_FALSE(Ui::has(u.actions(), Kind::LevelStart));
    EXPECT_FALSE(u.ui.settings().levelCalibrated());
    u.tick(3000);
    ASSERT_TRUE(u.ui.applyLevelCalibration(0, 0));
    EXPECT_TRUE(u.ui.settings().levelCalibrated());
    u.tick();
    u.acts();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::LevelStart));
    EXPECT_FALSE(u.ui.applyLevelCalibration(5000, 0));  // out of range: nothing changes
    EXPECT_EQ(0, u.ui.settings().get(core::SettingId::LevelAltOfs));
}

TEST(UiLevelTest, CalibrateTakesTheKnownAngle)
{
    Ui u;
    idle(u);
    levelPage(u);
    u.turn(3);
    u.click();
    EXPECT_TRUE(u.drew("POLAR ALT NOW"));
    EXPECT_TRUE(u.inv("41"));  // starts from the reading, degrees selected
    EXPECT_TRUE(u.drew((std::string(".23") + kDeg).c_str()));
    u.turn(1);   // degrees
    u.click();
    u.turn(-3);  // hundredths
    u.acts();
    u.click();
    bool found = false;
    const UiAction a = first(u, Kind::LevelCalibrate, found);
    ASSERT_TRUE(found);
    EXPECT_EQ(4220, a.a);
    EXPECT_TRUE(u.drew("LEVEL"));  // back on the page
}

TEST(UiLevelTest, CalibrateCancelledWithALongPress)
{
    Ui u;
    idle(u);
    levelPage(u);
    u.turn(3);
    u.click();
    u.acts();
    u.hold();
    EXPECT_TRUE(u.drew("LEVEL"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::LevelCalibrate));
}

TEST(UiLevelTest, ToleranceCycles)
{
    Ui u;
    idle(u);
    levelPage(u);
    u.turn(4);
    const int16_t want[] = {20, 50, 100, 5, 10};
    for (int16_t w : want)
    {
        u.click();
        EXPECT_EQ(w, u.ui.settings().get(core::SettingId::LevelTol));
    }
}

TEST(UiLevelTest, RunningShowsTheModeAndAClickStops)
{
    Ui u;
    idle(u);
    levelPage(u);
    u.m.level.mode = 2;  // Level ALT
    u.m.level.result = 1;
    u.state(MountState::Homing);
    EXPECT_TRUE(u.drew("Levelling"));
    u.m.level.mode = 1;
    u.tick();
    EXPECT_TRUE(u.drew("Homing RA"));
    u.tick(600);
    u.acts();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Stop));
}

TEST(UiLevelTest, OutcomeShowsOnce)
{
    Ui u;
    idle(u);
    u.m.level.outcomes = 4;  // seen at the first tick: nothing shown
    u.tick();
    u.acts();
    EXPECT_FALSE(u.drew("Done"));
    u.m.level.result = 2;  // Done
    u.m.level.outcomes = 5;
    u.tick();
    EXPECT_TRUE(u.drew("Done"));
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Beep));
    u.m.level.result = 6;  // NoProgress
    u.m.level.outcomes = 6;
    u.tick(3000);
    EXPECT_TRUE(u.drew("No move"));
    EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError));
}

TEST(UiLevelTest, TurkishFitsTheRows)
{
    Ui u;
    idle(u);
    core::UiSettings s;
    s.set(core::SettingId::Language, 1);
    s.set(core::SettingId::LevelAltOfs, 120);
    s.setLevelCalibrated(true);
    uint8_t b[core::UiSettings::kStoreBytes];
    s.save(b);
    u.ui.loadSettings(b);
    u.tick();
    levelPage(u);
    EXPECT_TRUE(u.drew("SEVIYE"));
    EXPECT_TRUE(u.drew(row("ALT ayarla", std::string("41.23") + kDeg).c_str()));
    u.turn(8);
    EXPECT_EQ(0, u.c.violations);
}

// ---- the optional DEC sensor: Home DEC, Calibrate DEC, DEC zero after the RA rows ----

TEST(UiLevelTest, DecRowsLockedWithoutTheDecSensor)
{
    Ui u;
    idle(u);  // no DEC sensor
    levelPage(u);
    u.turn(7);
    EXPECT_TRUE(u.inv(row("Home DEC", "--").c_str()));
    u.acts();
    u.click();
    auto v = u.actions();
    EXPECT_FALSE(Ui::has(v, Kind::LevelStart));
    EXPECT_TRUE(Ui::has(v, Kind::BeepError));
    EXPECT_TRUE(u.drew("No DEC sensor"));
    u.turn(1);
    u.click();  // Calibrate DEC
    EXPECT_FALSE(Ui::has(u.actions(), Kind::LevelCalibrateDec));
    u.turn(1);
    EXPECT_TRUE(u.inv(row("DEC zero", std::string("0.0") + kDeg).c_str()));
}

TEST(UiLevelTest, DecRowsStartHomeDecAndCalibrate)
{
    Ui u;
    idle(u);
    u.m.level.decSensor = 1;
    u.m.level.decDeg = -12.34f;
    u.tick();
    levelPage(u);
    u.turn(7);
    EXPECT_TRUE(u.inv(row("Home DEC", std::string("-12.3") + kDeg).c_str()));
    u.acts();
    u.click();  // never calibrated: refused
    EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError));
    u.turn(1);
    u.click();  // Calibrate DEC
    EXPECT_TRUE(Ui::has(u.actions(), Kind::LevelCalibrateDec));
    ASSERT_TRUE(u.ui.applyDecCalibration(123));  // what the adapter does when the calibration is done
    EXPECT_TRUE(u.ui.settings().decCalibrated());
    EXPECT_EQ(123, u.ui.settings().get(core::SettingId::LevelDecZero));
    u.turn(-1);
    u.click();  // Home DEC
    bool found = false;
    const UiAction a = first(u, Kind::LevelStart, found);
    ASSERT_TRUE(found);
    EXPECT_EQ(4, a.a);
    EXPECT_FALSE(u.ui.applyDecCalibration(5000));  // out of range
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiLevelTest, HomingDecShowsInTheHeader)
{
    Ui u;
    idle(u);
    u.m.level.decSensor = 1;
    levelPage(u);
    u.m.level.mode = 4;
    u.m.state = MountState::Homing;
    u.tick();
    EXPECT_TRUE(u.drew("Homing DEC"));
}
