#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include "UiHarness.hpp"
#include "core/ui/SkyMath.hpp"
#include "core/ui/lang/de.hpp"
#include "core/ui/lang/en.hpp"
#include "core/ui/lang/es.hpp"
#include "core/ui/lang/fr.hpp"
#include "core/ui/lang/tr.hpp"

// L3/L4 + point-adjust: menu tree, Point, Setup, Settings, long press = back, Turkish, width lint.

namespace {

const char kDeg[] = "\xC2\xB0";

// From the status screen: open the menu, move to `row`, click it.
void menu(Ui &u, int row)
{
    u.click();
    if (row)
        u.turn(static_cast<int8_t>(row));
    u.click();
}

void clicks(Ui &u, int n)
{
    for (int i = 0; i < n; ++i)
        u.click();
}

// The inverted line starting with `p` (Pos in Move, Step in Step).
bool invLine(const Ui &u, const std::string &p)
{
    for (const auto &x : u.c.texts)
        if (x.inverted && x.s.compare(0, p.size(), p) == 0)
            return true;
    return false;
}

// Adjust shows the Step or the Move state (a line inverted), not Axes (the strip's cell is).
bool inStepOrMove(const Ui &u)
{
    return invLine(u, "Step") || invLine(u, "Pos") || invLine(u, "Adim") || invLine(u, "Konum");
}

// On Adjust, from any state: back to Axes, the cursor to the options cell (the strip stops there), open the options
// list (cursor on the Axis row).
void openOptions(Ui &u)
{
    u.tick(400);  // a step move's latch would turn the click into a STOP
    for (int i = 0; i < 2 && inStepOrMove(u); ++i)
        u.hold();
    u.turn(9);
    u.click();
}

// Status -> Adjust, in Axes on the axis last selected (RA at first).
void adjust(Ui &u)
{
    menu(u, 2);
}

// In Axes: the cursor on the n-th strip cell (0 RA, 1 DEC, ...; one past the last axis is the options cell).
void cursorTo(Ui &u, int n)
{
    u.turn(-9);
    if (n)
        u.turn(static_cast<int8_t>(n));
}

// In Axes: select the n-th axis and go on to Move (its step size as it is).
void moveOn(Ui &u, int n = 0)
{
    cursorTo(u, n);
    u.click();  // Step
    u.click();  // Move
}

// Status -> Adjust -> Move on RA.
void adjustMove(Ui &u)
{
    adjust(u);
    moveOn(u);
}

// In Axes: set the n-th axis's step size by index 0..4 into its list (default 2), ending in Move on that axis.
void setStep(Ui &u, int idx, int n = 0)
{
    cursorTo(u, n);
    u.click();  // Step
    u.turn(-9);
    if (idx)
        u.turn(static_cast<int8_t>(idx));
    u.click();  // Move
}

// Adjust options list with the cursor on `row` (0 Axis, 1 Set <AXIS> home, 2 Set home all, 3 Go home).
void options(Ui &u, int row)
{
    openOptions(u);
    if (row)
        u.turn(static_cast<int8_t>(row));
}

// Status -> Settings -> Setup list.
void setup(Ui &u)
{
    menu(u, 4);
    u.click();
}

// Label + value right-aligned at column 19 (value may hold the 2-byte degree sign).
std::string row(const std::string &label, const std::string &value)
{
    int vc = 0;
    for (char ch : value)
        vc += (ch & 0xC0) != 0x80;
    return label + std::string(19 - label.size() - vc, ' ') + value;
}

std::string deg(int d)
{
    return std::to_string(d) + kDeg;
}

bool starts(const Ui &u, const std::string &p)
{
    for (const auto &x : u.c.texts)
        if (x.s.compare(0, p.size(), p) == 0)
            return true;
    return false;
}

UiAction get(Ui &u, Kind k, bool &found)
{
    UiAction a{};
    found = Ui::find(u.acts(), k, a);
    return a;
}

// Status -> Settings -> toggle language -> status.
void toggleLang(Ui &u)
{
    menu(u, 4);
    u.turn(1);
    u.click();
    u.hold();
    u.hold();
}

// Point through both editors to the confirm screen (GO selected), with the prefilled values.
void gotoConfirm(Ui &u)
{
    menu(u, 1);
    clicks(u, 3);  // RA
    clicks(u, 4);  // Dec
}

}  // namespace

// ---------------- Menu tree ----------------

// The six rows (Track here, Point, Adjust, Set home | Go home, Settings, Status): MainMenuSixRowsScrollsToStatus (v0.20).

TEST(UiFlowsTest, SetupIsUnderSettings)
{
    Ui u;
    u.tick();
    menu(u, 4);
    EXPECT_TRUE(u.drew("SETTINGS"));
    EXPECT_TRUE(u.inv("Setup"));
    u.click();
    EXPECT_TRUE(u.drew("SETUP"));
    EXPECT_TRUE(starts(u, "Date"));
    EXPECT_TRUE(starts(u, "Time"));
    EXPECT_TRUE(starts(u, "UTC offset"));
    EXPECT_TRUE(starts(u, "Latitude"));
    EXPECT_TRUE(u.drew(row("Polar alt", std::string("41.0") + kDeg).c_str()));  // |latitude| 41 01' to 0.1 degree
    u.turn(5);  // the list scrolls: Longitude is the sixth row
    EXPECT_TRUE(starts(u, "Longitude"));
    u.hold();  // back to Settings, cursor on Setup
    EXPECT_TRUE(u.drew("SETTINGS"));
    EXPECT_TRUE(u.inv("Setup"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LongPressBacksOutOfEveryScreen)
{
    // Setup -> Settings -> menu -> status.
    Ui s;
    s.tick();
    setup(s);
    s.hold();
    EXPECT_TRUE(s.drew("SETTINGS"));
    s.hold();
    EXPECT_TRUE(s.drew("MENU"));
    s.hold();
    EXPECT_TRUE(s.drew("click: menu"));
    s.actions();
    s.hold();  // the top: nothing changes
    EXPECT_TRUE(s.drew("click: menu"));
    EXPECT_TRUE(s.actions().empty());

    // Every Setup editor on its first group cancels to the Setup list; Min alt to Settings. Row 4 (Polar alt) has none.
    for (int r : {0, 1, 2, 3, 5})
    {
        Ui v;
        v.tick();
        setup(v);
        v.turn(static_cast<int8_t>(r));
        v.click();
        EXPECT_TRUE(v.c.has("SETUP DATE") || v.c.has("SETUP TIME") || v.c.has("SETUP UTC") || v.c.has("SETUP LAT") || v.c.has("SETUP LON")) << r;
        v.hold();
        EXPECT_TRUE(v.drew("SETUP")) << r;
        EXPECT_EQ(0, v.c.violations) << r;
    }
    Ui w;
    w.tick();
    menu(w, 4);
    w.turn(2);
    w.click();
    EXPECT_TRUE(w.drew("MIN ALT"));
    w.hold();
    EXPECT_TRUE(w.drew("SETTINGS"));

    // PointConfirm and Refused go back to the menu.
    Ui p;
    p.tick();
    gotoConfirm(p);
    EXPECT_TRUE(p.drew("CONFIRM"));
    p.hold();
    EXPECT_TRUE(p.drew("MENU"));
    Ui q;
    q.m.targetDecArcSec = -60 * 3600;
    q.tick();
    gotoConfirm(q);
    q.click(700);
    EXPECT_TRUE(q.drew("REFUSED"));
    q.hold();
    EXPECT_TRUE(q.drew("MENU"));
    EXPECT_EQ(0, s.c.violations + w.c.violations + p.c.violations + q.c.violations);
}

TEST(UiFlowsTest, LongPressInEditorGoesToPreviousField)
{
    Ui u;
    u.m.targetRaSeconds = 10 * 3600 + 20 * 60 + 30;
    u.tick();
    menu(u, 1);
    u.click();
    EXPECT_TRUE(u.inv("20"));
    u.hold();
    EXPECT_TRUE(u.inv("10"));
    clicks(u, 3);  // Dec editor, sign group
    EXPECT_TRUE(u.drew("POINT DEC"));
    u.hold();  // first group: back to the RA editor's last group
    EXPECT_TRUE(u.drew("POINT RA"));
    EXPECT_TRUE(u.inv("30"));
    u.hold();
    u.hold();
    u.hold();  // first group of the first editor: cancel
    EXPECT_TRUE(u.drew("MENU"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Goto));
}

TEST(UiFlowsTest, LongPressWhileMovingIsStop)
{
    for (MountState s : {MountState::Slewing, MountState::Jogging, MountState::Homing})
    {
        Ui u;
        u.tick();
        menu(u, 4);
        EXPECT_TRUE(u.drew("SETTINGS"));
        u.actions();
        u.state(s);
        u.hold();
        const auto a = u.actions();
        EXPECT_TRUE(Ui::has(a, Kind::Stop));
        EXPECT_TRUE(Ui::has(a, Kind::BeepLong));
        EXPECT_FALSE(u.drew("SETTINGS"));  // STOP lands on the status screen, not "back"
    }
}

// ---------------- Point ----------------

TEST(UiFlowsTest, PointEditorsPrefilledWithLastTarget)
{
    Ui u;
    u.m.targetRaSeconds = 10 * 3600 + 20 * 60 + 30;
    u.m.targetDecArcSec = 12 * 3600 + 34 * 60 + 56;
    u.tick();
    menu(u, 1);
    EXPECT_TRUE(u.drew("POINT RA"));
    EXPECT_TRUE(u.inv("10"));
    EXPECT_TRUE(u.drew(":20:30"));
    clicks(u, 3);
    EXPECT_TRUE(u.drew("POINT DEC"));
    EXPECT_TRUE(u.inv("+"));
    EXPECT_TRUE(u.drew("12\xC2\xB0"
                       "34'56\""));

    // The adapter reports the target only while slewing: the UI keeps it latched.
    Ui v;
    v.m.targetRaSeconds = 10 * 3600;
    v.tick();
    v.m.hasTarget = false;
    v.m.targetRaSeconds = 0;
    v.tick(10);
    menu(v, 1);
    EXPECT_TRUE(v.inv("10"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, PointConfirmShowsAltAzSunAndSelector)
{
    Ui u;
    u.tick();
    gotoConfirm(u);
    EXPECT_TRUE(u.drew("POINT"));
    EXPECT_TRUE(u.drew("CONFIRM"));
    EXPECT_TRUE(u.drew("RA 05:35:17"));
    EXPECT_TRUE(u.drew("DE -05\xC2\xB0"
                       "23'28\""));
    const core::AltAz h = core::equatorialToHorizontal((u.m.lstSeconds - u.m.raSeconds) / 3600.0f, u.m.decArcSec / 3600.0f,
                                                       u.m.latArcSec / 3600.0f);
    float sra, sdec;
    core::sunRaDec(2026, 11, 10, (u.m.localSeconds - 3 * 3600) / 3600.0f, sra, sdec);
    const int sun = (int)lroundf(core::angularSeparationDeg(u.m.raSeconds / 3600.0f, u.m.decArcSec / 3600.0f, sra, sdec));
    char l[48];
    const int alt = (int)lroundf(h.altDeg), az = (int)lroundf(h.azDeg) % 360;
    snprintf(l, sizeof l, "Alt%c%02d%s Az%03d%s Sun%d", alt < 0 ? '-' : '+', alt < 0 ? -alt : alt, kDeg, az, kDeg, sun);
    EXPECT_TRUE(u.drew(l)) << l;
    EXPECT_TRUE(u.inv("GO"));  // GO is selected first
    EXPECT_TRUE(u.drew("SYNC"));
    EXPECT_FALSE(u.inv("SYNC"));
    EXPECT_TRUE(u.drew("hold: cancel"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, PointConfirmNotArmedBefore600ms)
{
    Ui u;
    u.tick();
    gotoConfirm(u);
    u.actions();
    EXPECT_FALSE(u.drew("CLICK = GO"));
    u.click(300);
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Goto));
    EXPECT_TRUE(u.drew("CONFIRM"));
    u.click(299);  // 599 ms after the screen appeared
    EXPECT_TRUE(u.actions().empty());
    EXPECT_FALSE(u.drew("CLICK = GO"));
    u.tick(1);
    EXPECT_TRUE(u.inv("CLICK = GO"));
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Goto));

    Ui v;  // SYNC is armed the same way
    v.tick();
    gotoConfirm(v);
    v.turn(1);
    v.actions();
    v.click(100);
    EXPECT_FALSE(Ui::has(v.actions(), Kind::Sync));
    EXPECT_FALSE(v.drew("CLICK = SYNC"));
    v.click(600);
    EXPECT_TRUE(Ui::has(v.actions(), Kind::Sync));
}

TEST(UiFlowsTest, PointConfirmTurnSelectsGoOrSync)
{
    Ui u;
    u.m.targetRaSeconds = 6 * 3600 + 1;
    u.m.targetDecArcSec = 10 * 3600 + 2;
    u.tick();
    gotoConfirm(u);
    EXPECT_TRUE(u.inv("GO"));
    u.turn(1);
    EXPECT_TRUE(u.inv("SYNC"));
    EXPECT_FALSE(u.inv("GO"));
    u.turn(1);  // clamps
    EXPECT_TRUE(u.inv("SYNC"));
    u.turn(-1);
    EXPECT_TRUE(u.inv("GO"));
    u.turn(1);
    u.tick(700);
    EXPECT_TRUE(u.inv("CLICK = SYNC"));
    u.actions();
    u.click();
    bool f;
    UiAction a = get(u, Kind::Sync, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(6 * 3600 + 1, a.a);
    EXPECT_EQ(10 * 3600 + 2, a.b);
    EXPECT_TRUE(u.drew("SYNCED"));
    EXPECT_TRUE(u.drew("click: menu"));  // status screen

    Ui v;  // GO with the same values
    v.m.targetRaSeconds = 6 * 3600 + 1;
    v.m.targetDecArcSec = 10 * 3600 + 2;
    v.tick();
    gotoConfirm(v);
    v.actions();
    v.click(700);
    const auto acts = v.acts();
    ASSERT_TRUE(Ui::find(acts, Kind::Goto, a));
    EXPECT_EQ(6 * 3600 + 1, a.a);
    EXPECT_EQ(10 * 3600 + 2, a.b);
    UiAction none{};
    EXPECT_FALSE(Ui::find(acts, Kind::Sync, none));
    EXPECT_TRUE(v.drew("TRACKING"));
}

TEST(UiFlowsTest, PointSyncShowsOffset)
{
    Ui u;
    u.tick();
    menu(u, 1);
    EXPECT_TRUE(u.drew("POINT RA"));
    EXPECT_TRUE(u.inv("05"));  // prefilled with the current position
    u.click();
    u.turn(12);  // minutes 35 -> 47
    u.click();
    u.click();
    EXPECT_TRUE(u.drew("POINT DEC"));
    u.click();
    u.turn(1);  // degrees 5 -> 6 (south)
    clicks(u, 3);
    u.turn(1);  // SYNC
    EXPECT_TRUE(u.drew("POINT"));
    EXPECT_TRUE(u.drew("CONFIRM"));
    EXPECT_TRUE(u.drew("RA 05:47:17"));
    EXPECT_TRUE(u.drew((std::string("Move dRA+0:12 dDE-1") + kDeg).c_str()));
    EXPECT_FALSE(u.drew("BIG JUMP - CHECK"));
    u.tick(600);  // armed
    EXPECT_TRUE(u.inv("CLICK = SYNC"));
    u.actions();
    u.click();
    bool f;
    const UiAction a = get(u, Kind::Sync, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(5 * 3600 + 47 * 60 + 17, a.a);
    EXPECT_EQ(-(6 * 3600 + 23 * 60 + 28), a.b);
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, PointSyncBigJumpFrameAbove5deg)
{
    Ui u;
    u.tick();
    menu(u, 1);
    clicks(u, 4);
    u.turn(6);  // degrees 5 -> 11: 6 degrees
    clicks(u, 3);
    EXPECT_FALSE(u.drew("BIG JUMP - CHECK"));  // GO selected: no frame
    u.turn(1);  // SYNC
    EXPECT_TRUE(u.drew("BIG JUMP - CHECK"));
    u.tick(600);  // armed
    EXPECT_TRUE(u.inv("CLICK = SYNC"));
    EXPECT_TRUE(u.inv("SYNC"));
    EXPECT_EQ(0, u.c.violations);

    Ui v;
    v.tick();
    menu(v, 1);
    clicks(v, 4);
    v.turn(4);  // 4 degrees: no frame
    clicks(v, 3);
    v.turn(1);
    EXPECT_TRUE(v.drew("CONFIRM"));
    EXPECT_FALSE(v.drew("BIG JUMP - CHECK"));
}

TEST(UiFlowsTest, PointConfirmedCoordinatesBecomeTheTarget)
{
    Ui u;
    u.m.hasTarget = false;
    u.tick();
    menu(u, 1);
    u.click();
    u.turn(12);  // minutes 35 -> 47
    clicks(u, 6);
    u.turn(1);  // SYNC
    u.actions();
    u.click(700);
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Sync));
    u.tick(2600);
    menu(u, 1);  // the editors open on the confirmed values
    EXPECT_TRUE(u.drew("POINT RA"));
    u.click();
    EXPECT_TRUE(u.inv("47"));
}

TEST(UiFlowsTest, PointRefusedBelowMinAltKeepsValues)
{
    Ui u;
    u.m.targetDecArcSec = -60 * 3600;  // far south from 41 N
    u.tick();
    gotoConfirm(u);
    u.actions();
    u.click(700);
    EXPECT_TRUE(u.drew("GOTO"));
    EXPECT_TRUE(u.drew("REFUSED"));
    EXPECT_TRUE(u.drew("BELOW HORIZON"));
    EXPECT_TRUE(starts(u, "Alt -"));
    EXPECT_TRUE(u.drew("click: edit"));
    u.click(1000);
    EXPECT_TRUE(u.drew("POINT RA"));
    EXPECT_TRUE(u.inv("05"));
    clicks(u, 3);
    EXPECT_TRUE(u.drew("60\xC2\xB0"
                       "00'00\""));  // value kept
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Goto));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, PointRefusedNearSun)
{
    Ui u;
    float sra, sdec;
    core::sunRaDec(2026, 11, 10, (u.m.localSeconds - 3 * 3600) / 3600.0f, sra, sdec);
    u.m.targetRaSeconds = (int32_t)(sra * 3600);
    u.m.targetDecArcSec = (int32_t)(sdec * 3600);
    u.tick();
    gotoConfirm(u);
    u.click(700);
    EXPECT_TRUE(u.drew("REFUSED"));
    EXPECT_TRUE(u.drew("TOO CLOSE TO SUN"));
    EXPECT_TRUE(starts(u, "Sun 0"));
    EXPECT_TRUE(u.drew("click: edit"));
    u.click(1000);
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Goto));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, PointRefusedInvalid)
{
    Ui u;
    u.m.year = 2150;  // impossible for the sun model: fail closed
    u.tick();
    gotoConfirm(u);
    u.click(700);
    EXPECT_TRUE(u.drew("REFUSED"));
    EXPECT_TRUE(u.drew("INVALID INPUT"));
    u.click(1000);
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Goto));
}

TEST(UiFlowsTest, PointLockedWithoutDateTime)
{
    for (int missing = 0; missing < 3; ++missing)  // date, time, both
    {
        Ui u;
        u.m.state = MountState::Idle;
        u.m.dateSet = missing == 1;
        u.m.timeSet = missing == 0;
        u.tick();
        u.click();  // the alert goes to the date editor
        u.hold();   // cancel: menu
        EXPECT_TRUE(u.drew("MENU")) << missing;
        u.turn(1);
        u.actions();
        u.click(1000);
        const auto a = u.actions();
        EXPECT_EQ(1u, a.size()) << missing;
        EXPECT_TRUE(Ui::has(a, Kind::BeepError)) << missing;
        EXPECT_TRUE(u.drew("MENU")) << missing;
        EXPECT_TRUE(u.inv("Set date+time first")) << missing;
        EXPECT_EQ(0, u.c.violations) << missing;
    }
}

TEST(UiFlowsTest, PointLockedOnFault)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.faultCode = 1;
    u.tick();
    u.click();  // fault page
    u.click();  // menu
    u.turn(1);
    u.actions();
    u.click(1000);
    const auto a = u.actions();
    EXPECT_EQ(1u, a.size());
    EXPECT_TRUE(Ui::has(a, Kind::BeepError));
    EXPECT_TRUE(u.inv("RA DRIVER FAULT"));
    EXPECT_TRUE(u.drew("MENU"));
}

TEST(UiFlowsTest, SyncedHeader2s)
{
    Ui u;
    u.tick();
    gotoConfirm(u);
    u.turn(1);
    u.click(700);
    EXPECT_TRUE(u.drew("SYNCED"));
    u.tick(1990);
    EXPECT_TRUE(u.drew("SYNCED"));
    u.tick(20);
    EXPECT_FALSE(u.drew("SYNCED"));
    EXPECT_TRUE(u.drew("TRACKING"));
}

// ---------------- L3: Setup ----------------

TEST(UiFlowsTest, FastPathDateThenTime)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.dateSet = false;
    u.m.timeSet = false;
    u.ui.setLastSavedDate(20261110);
    u.tick();
    u.click();  // alert
    EXPECT_TRUE(u.drew("SETUP DATE"));
    u.click();
    u.click();
    u.turn(2);  // day 12
    u.click();
    EXPECT_TRUE(u.drew("SETUP TIME"));
    EXPECT_TRUE(u.inv("23"));
    EXPECT_TRUE(u.drew(":41:07"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetDate));  // applied together at the end
    clicks(u, 2);
    EXPECT_TRUE(u.drew("seconds"));
    EXPECT_TRUE(u.drew("click: save"));
    u.turn(1);
    u.click();
    const auto a = u.acts();
    UiAction d{}, t{};
    ASSERT_TRUE(Ui::find(a, Kind::SetDate, d));
    ASSERT_TRUE(Ui::find(a, Kind::SetTime, t));
    EXPECT_EQ(20261112, d.a);
    EXPECT_EQ(23 * 3600 + 41 * 60 + 8, t.a);
    EXPECT_TRUE(u.drew("click: menu") || u.drew("SET DATE & TIME"));  // status
    EXPECT_FALSE(u.drew("SETUP TIME"));

    Ui v;  // hold on the time editor's first group returns to the date
    v.m.state = MountState::Idle;
    v.m.timeSet = false;
    v.tick();
    v.click();
    clicks(v, 3);
    v.hold();
    EXPECT_TRUE(v.drew("SETUP DATE"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, TimeSecondsEdited)
{
    Ui u;
    u.m.localSeconds = 10 * 3600 + 5 * 60 + 59;
    u.tick();
    setup(u);
    EXPECT_TRUE(u.drew("SETUP"));
    u.turn(1);
    u.click();  // Time
    EXPECT_TRUE(u.drew("SETUP TIME"));
    u.click();
    u.turn(1);
    u.click();  // seconds: the third group
    EXPECT_TRUE(u.drew("seconds"));
    EXPECT_TRUE(u.drew("3/3"));
    EXPECT_TRUE(u.drew("SETUP TIME"));
    u.actions();
    u.turn(-4);
    u.click();
    bool f;
    const UiAction a = get(u, Kind::SetTime, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(10 * 3600 + 6 * 60 + 55, a.a);  // the edited seconds reach SetTime
    EXPECT_TRUE(u.drew("SETUP"));  // back on the list
}

TEST(UiFlowsTest, DatePrefilledFromLastSaved)
{
    Ui u;  // date not set this boot: the alert opens the date editor with the last saved date
    u.m.state = MountState::Idle;
    u.m.dateSet = false;
    u.ui.setLastSavedDate(20250102);
    u.tick();
    u.click();
    EXPECT_TRUE(u.drew("SETUP DATE"));
    EXPECT_TRUE(u.inv("2025"));
    EXPECT_TRUE(u.drew("-01-02"));
    clicks(u, 6);  // date, then time
    bool f;
    const UiAction a = get(u, Kind::SetDate, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(20250102, a.a);

    Ui v;  // date set this boot: the Setup list prefills from the mount
    v.ui.setLastSavedDate(20250102);
    v.tick();
    setup(v);
    v.click();
    EXPECT_TRUE(v.inv("2026"));
    EXPECT_TRUE(v.drew("-11-10"));
}

TEST(UiFlowsTest, ClearsSyncConfirmBeforeTimeChange)
{
    Ui u;
    u.m.synced = true;
    u.tick();
    setup(u);
    u.turn(1);
    u.click();  // Time
    clicks(u, 3);
    EXPECT_TRUE(u.drew("Clears Sync. Sure?"));
    EXPECT_TRUE(u.inv("click = yes"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetTime));
    u.hold();  // no
    EXPECT_TRUE(u.drew("SETUP"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetTime));
    u.click();  // Time again
    clicks(u, 3);
    u.click();  // yes
    EXPECT_TRUE(Ui::has(u.actions(), Kind::SetTime));

    // Date, UTC offset and longitude ask too; latitude does not.
    for (int r : {0, 2, 5})
    {
        Ui v;
        v.m.synced = true;
        v.tick();
        setup(v);
        v.turn(static_cast<int8_t>(r));
        v.click();
        clicks(v, r == 2 ? 2 : 3);  // the UTC editor has two groups
        EXPECT_TRUE(v.drew("Clears Sync. Sure?")) << r;
    }
    Ui w;
    w.m.synced = true;
    w.tick();
    setup(w);
    w.turn(3);
    w.click();
    clicks(w, 3);
    EXPECT_FALSE(w.drew("Clears Sync. Sure?"));
    EXPECT_TRUE(Ui::has(w.actions(), Kind::SetLatitude));

    // Fast path with a Sync: both values wait for the confirm.
    Ui f;
    f.m.state = MountState::Idle;
    f.m.synced = true;
    f.m.timeSet = false;
    f.tick();
    f.click();
    clicks(f, 6);
    EXPECT_TRUE(f.drew("Clears Sync. Sure?"));
    auto a = f.actions();
    EXPECT_FALSE(Ui::has(a, Kind::SetDate));
    EXPECT_FALSE(Ui::has(a, Kind::SetTime));
    f.click();
    a = f.actions();
    EXPECT_TRUE(Ui::has(a, Kind::SetDate));
    EXPECT_TRUE(Ui::has(a, Kind::SetTime));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, AbandonedSureNeverRidesAlong)
{
    // "Sure?" left by STOP: the pending SetTime must not go out with the next edit.
    Ui u;
    u.m.synced = true;
    u.tick();
    setup(u);
    u.turn(1);
    u.click();  // Time
    clicks(u, 3);
    EXPECT_TRUE(u.drew("Clears Sync. Sure?"));
    u.state(MountState::Slewing);
    u.click();  // STOP
    u.state(MountState::Tracking, 1000);
    u.m.synced = false;
    u.tick(600);  // past the row-0 click ignore
    setup(u);
    u.turn(3);
    u.click();  // Latitude
    u.actions();
    clicks(u, 3);
    const auto a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::SetLatitude));
    EXPECT_FALSE(Ui::has(a, Kind::SetTime));
}

TEST(UiFlowsTest, SetupTimeRowShowsSeconds)
{
    Ui u;
    u.tick();
    setup(u);
    EXPECT_TRUE(u.drew(row("Time", "23:41:07").c_str()));
    Ui v;
    v.tick();
    setup(v);
    v.m.timeSet = false;
    v.tick(10);
    EXPECT_TRUE(v.drew(row("Time", "--:--:--").c_str()));
}

TEST(UiFlowsTest, LatLonUseHemisphereLetters)
{
    Ui u;
    u.tick();
    setup(u);
    EXPECT_TRUE(u.drew(row("Latitude", std::string("41") + kDeg + "01'N").c_str()));
    u.turn(5);
    EXPECT_TRUE(u.drew(row("Longitude", std::string("028") + kDeg + "58'E").c_str()));
    u.turn(-2);
    u.click();
    EXPECT_TRUE(u.drew("SETUP LAT"));
    clicks(u, 2);
    EXPECT_TRUE(u.inv("N"));
    EXPECT_TRUE(u.drew("north / south"));
    u.turn(1);
    EXPECT_TRUE(u.inv("S"));
    u.click();
    bool f;
    UiAction a = get(u, Kind::SetLatitude, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(-(41 * 3600 + 60), a.a);

    u.turn(2);  // over Polar alt
    u.click();  // Longitude
    EXPECT_TRUE(u.drew("SETUP LON"));
    clicks(u, 2);
    EXPECT_TRUE(u.inv("E"));
    u.turn(1);
    EXPECT_TRUE(u.inv("W"));
    u.click();
    a = get(u, Kind::SetLongitude, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(-(28 * 3600 + 58 * 60), a.a);

    Ui t;  // Turkish letters: K/G, D/B
    t.tick();
    toggleLang(t);
    setup(t);
    EXPECT_TRUE(t.drew(row("Enlem", std::string("41") + kDeg + "01'K").c_str()));
    EXPECT_TRUE(t.drew(row("Kutup yuk.", std::string("41.0") + kDeg).c_str()));
    t.turn(5);
    EXPECT_TRUE(t.drew(row("Boylam", std::string("028") + kDeg + "58'D").c_str()));
    t.turn(-2);
    t.click();
    clicks(t, 2);
    t.turn(1);
    EXPECT_TRUE(t.inv("G"));
    t.click();
    t.turn(2);
    t.click();
    clicks(t, 2);
    t.turn(1);
    EXPECT_TRUE(t.inv("B"));
    EXPECT_EQ(0, u.c.violations + t.c.violations);
}

TEST(UiFlowsTest, UtcOffsetRange)
{
    Ui u;
    u.tick();
    setup(u);
    u.turn(2);
    u.click();
    EXPECT_TRUE(u.drew("SETUP UTC"));
    EXPECT_TRUE(u.inv("+"));
    EXPECT_TRUE(u.drew("3"));
    u.turn(1);  // sign -
    u.click();
    u.turn(9);  // -12
    EXPECT_TRUE(u.inv("12"));
    u.turn(1);  // -13 is out of range: clamped
    EXPECT_TRUE(u.inv("12"));
    u.click();
    bool f;
    UiAction a = get(u, Kind::SetUtcOffset, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(-12, a.a);

    u.click();  // the cursor stayed on UTC offset
    u.click();
    u.turn(11);  // +14
    EXPECT_TRUE(u.inv("14"));
    u.click();
    a = get(u, Kind::SetUtcOffset, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(14, a.a);
}

// ---------------- Status while parking / homing ----------------

TEST(UiFlowsTest, StatusShowsParkingAndHomingAndStopWorks)
{
    Ui u;
    u.state(MountState::Parking);
    EXPECT_TRUE(u.drew("PARKING"));
    EXPECT_TRUE(u.drew("> park position"));
    EXPECT_TRUE(u.inv("click: STOP"));
    u.actions();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Stop));

    Ui v;
    v.m.state = MountState::Homing;
    v.tick();
    EXPECT_TRUE(v.drew("HOMING"));
    EXPECT_TRUE(v.drew("> home position"));
    EXPECT_EQ(0, u.c.violations + v.c.violations);
}

// ---------------- L4: Settings ----------------

TEST(UiFlowsTest, SettingsFromTable)
{
    Ui u;
    u.tick();
    menu(u, 4);
    EXPECT_TRUE(u.drew("SETTINGS"));
    EXPECT_TRUE(u.inv("Setup"));
    EXPECT_TRUE(u.drew(row("Dil/Lang", "English").c_str()));
    EXPECT_TRUE(u.drew(row("Min alt", deg(0)).c_str()));
    EXPECT_TRUE(u.drew(row("Beep", "On").c_str()));
    u.turn(4);
    EXPECT_TRUE(u.drew(row("Supply", "24 V").c_str()));
    u.turn(5);  // Back, with the Network, Drivers, Motors and System rows above it
    EXPECT_TRUE(u.drew("Network"));
    EXPECT_TRUE(u.drew("Drivers"));
    EXPECT_TRUE(u.drew("Motors"));
    EXPECT_TRUE(u.drew("System"));
    EXPECT_TRUE(u.drew("Back"));
    u.click();  // Back
    EXPECT_TRUE(u.drew("MENU"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LanguageSwitchRedrawsTurkish)
{
    Ui u;
    u.tick();
    menu(u, 4);
    u.turn(1);
    u.click();
    EXPECT_TRUE(u.drew("AYARLAR"));
    EXPECT_TRUE(u.inv(row("Dil/Lang", "Turkce").c_str()));
    EXPECT_TRUE(u.drew(row("Bip", "Acik").c_str()));
    EXPECT_TRUE(u.drew("Kurulum"));
    u.hold();
    EXPECT_TRUE(u.drew("Ayarlar"));
    u.turn(-3);
    EXPECT_TRUE(u.drew("Hedef"));
    EXPECT_TRUE(u.drew("Hareket"));
    u.hold();
    EXPECT_TRUE(u.drew("TAKIPTE"));
    EXPECT_TRUE(u.drew("tikla: menu"));
    toggleLang(u);
    EXPECT_TRUE(u.drew("TRACKING"));
}

TEST(UiFlowsTest, MinAltUsedByPoint)
{
    Ui u;
    u.m.targetDecArcSec = -40 * 3600;  // about +9 degrees from 41 N near the meridian
    u.tick();
    gotoConfirm(u);
    EXPECT_TRUE(u.drew("CONFIRM"));
    u.hold();
    u.hold();  // status
    menu(u, 4);
    u.turn(2);
    u.click();  // Min alt editor
    EXPECT_TRUE(u.drew("MIN ALT"));
    u.click();
    u.turn(30);
    u.click();
    EXPECT_TRUE(u.drew(row("Min alt", deg(30)).c_str()));
    u.hold();
    u.hold();
    gotoConfirm(u);
    u.click(700);
    EXPECT_TRUE(u.drew("BELOW HORIZON"));
    EXPECT_TRUE(u.drew((std::string("Alt +9") + kDeg + " (min 30" + kDeg + ")").c_str()));
}

TEST(UiFlowsTest, BeepOffSilencesTicksOnly)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.timeSet = false;
    u.tick();
    u.click();  // alert -> date editor
    u.hold();   // menu
    u.turn(4);
    u.click();  // Settings
    u.turn(3);
    u.click();  // Beep -> Off
    EXPECT_TRUE(u.inv(row("Beep", "Off").c_str()));
    u.actions();
    u.hold();
    u.click(1000);  // locked Track here: the error beep stays
    auto a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::BeepError));
    u.turn(5, 2100);
    u.click();  // Settings: no click tick
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Beep));
    u.state(MountState::Slewing);
    u.click();  // STOP keeps its long beep
    a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::Stop));
    EXPECT_TRUE(Ui::has(a, Kind::BeepLong));
    u.m.timeSet = true;
    u.state(MountState::Tracking, 3000);  // not an arrival (stopped), but the alarm beeps stay:
    u.m.decArcSec = -60 * 3600;
    u.tick(10);
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Beep));  // BELOW MIN ALT beeps
}

TEST(UiFlowsTest, SupplyRowEmitsAction)
{
    Ui u;
    u.tick();
    menu(u, 4);
    u.turn(4);
    u.actions();
    u.click();
    bool f;
    UiAction a = get(u, Kind::SetSupplyVoltage, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(12, a.a);  // from the default 24 V it wraps to 12 V
    // 12 -> 15 -> 20 -> 24 -> 12, each step from the value the firmware reports
    const int volts[] = {12, 15, 20, 24};
    for (int i = 0; i < 4; ++i)
    {
        u.m.supplyVoltage = static_cast<uint8_t>(volts[i]);
        u.tick(10);
        EXPECT_TRUE(u.drew(row("Supply", std::to_string(volts[i]) + " V").c_str())) << volts[i];
        u.click();
        a = get(u, Kind::SetSupplyVoltage, f);
        ASSERT_TRUE(f);
        EXPECT_EQ(volts[(i + 1) % 4], a.a);
    }
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, SupplyRowUnknownVoltageGoesTo12)
{
    Ui u;
    u.m.supplyVoltage = 18;  // not a choice: treated as 24, the next is 12
    u.tick();
    menu(u, 4);
    u.turn(4);
    u.actions();
    u.click();
    bool f;
    const UiAction a = get(u, Kind::SetSupplyVoltage, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(12, a.a);
}

TEST(UiFlowsTest, SupplyRowShowsSnapshotValue)
{
    Ui u;
    u.m.supplyVoltage = 12;
    u.tick();
    menu(u, 4);
    u.turn(4);
    EXPECT_TRUE(u.drew(row("Supply", "12 V").c_str()));
    u.click();  // asks for 24 V; the row waits for the firmware
    EXPECT_TRUE(u.inv(row("Supply", "12 V").c_str()));
    u.m.supplyVoltage = 24;
    u.tick(10);
    EXPECT_TRUE(u.inv(row("Supply", "24 V").c_str()));
}

// ---------------- persistent settings ----------------

using core::SettingId;
using core::UiSettings;

TEST(UiFlowsTest, SettingsBlockRoundTrip)
{
    UiSettings s;
    s.set(SettingId::Language, 1);
    s.set(SettingId::MinAlt, -10);
    s.set(SettingId::Beep, 0);
    s.set(SettingId::Supply, 1);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    EXPECT_EQ(UiSettings::kStoreMarker, b[0]);
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
        EXPECT_EQ(s.get(static_cast<SettingId>(i)), r.get(static_cast<SettingId>(i))) << int(i);
}

// The retired level rows keep their values in the block (a board updated from v0.18 stores the same bytes).
TEST(UiFlowsTest, RetiredRowsRoundTripWide)
{
    UiSettings s;
    s.set(SettingId::RetiredLvlAlt, -1999);
    s.set(SettingId::RetiredLvlRa, 1800);
    s.set(SettingId::RetiredLvlTol, 25);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(-1999, r.get(SettingId::RetiredLvlAlt));
    EXPECT_EQ(1800, r.get(SettingId::RetiredLvlRa));
    EXPECT_EQ(25, r.get(SettingId::RetiredLvlTol));
    b[1 + 2 * static_cast<uint8_t>(SettingId::RetiredLvlTol)] = 0xE8;  // 1000: out of range, default
    b[2 + 2 * static_cast<uint8_t>(SettingId::RetiredLvlTol)] = 0x03;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(10, r.get(SettingId::RetiredLvlTol));
}

// Blocks stored before the level rows (one byte per row) keep their five values; the new rows start at their defaults.
TEST(UiFlowsTest, OlderNarrowBlocksStillLoad)
{
    uint8_t b[UiSettings::kStoreBytes];
    memset(b, 0xFF, sizeof b);  // whatever followed the old 6-byte block
    const uint8_t narrow[] = {UiSettings::kNarrowMarker, 1, static_cast<uint8_t>(-5), 0, 2, 2};
    memcpy(b, narrow, sizeof narrow);
    UiSettings r, d;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(1, r.get(SettingId::Language));
    EXPECT_EQ(-5, r.get(SettingId::MinAlt));
    EXPECT_EQ(0, r.get(SettingId::Beep));
    EXPECT_EQ(2, r.get(SettingId::Supply));
    EXPECT_EQ(2, r.get(SettingId::OwnWifi));
    for (SettingId id : {SettingId::RetiredLvlAlt, SettingId::RetiredLvlRa, SettingId::RetiredLvlTol})
        EXPECT_EQ(d.get(id), r.get(id));
    b[0] = UiSettings::kLegacyMarker;  // before Auto: Supply 0..3 loads as 1..4
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(3, r.get(SettingId::Supply));
    EXPECT_EQ(-5, r.get(SettingId::MinAlt));
    EXPECT_EQ(d.get(SettingId::RetiredLvlTol), r.get(SettingId::RetiredLvlTol));
}

// v0.19 retired the MPU-6050 level: a stored block with the level rows set and either calibration flag (0xA7, and the
// older 0xA5 / 0xA4 / 0xA3 layouts, whose flags followed the level rows) loads every other row unchanged; the flags byte
// is no longer read and is written 0.
TEST(UiFlowsTest, OldStoreWithLevelRowsLoadsEveryOtherRow)
{
    UiSettings s;
    s.set(SettingId::Language, 1);
    s.set(SettingId::MinAlt, -7);
    s.set(SettingId::OwnWifi, 2);
    s.set(SettingId::RetiredLvlAlt, -1234);
    s.set(SettingId::RetiredLvlRa, 321);
    s.set(SettingId::RetiredLvlTol, 25);
    s.set(SettingId::RaSteps, 9000);
    s.set(SettingId::AltAccel, 1000);
    s.set(SettingId::RetiredLvlDec, 77);
    s.set(SettingId::RaBacklash, 120);
    s.set(SettingId::RaLimitL, 450);
    s.set(SettingId::KnobInvert, 0);
    s.set(SettingId::RetiredMpu, 0);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    EXPECT_EQ(0, b[UiSettings::kFlagsByte]);
    for (uint8_t flags : {uint8_t(1), uint8_t(2), uint8_t(3), uint8_t(0xFF)})
    {
        b[UiSettings::kFlagsByte] = flags;  // as v0.17 / v0.18 wrote it after a Calibrate
        UiSettings r;
        ASSERT_TRUE(r.load(b));
        for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
            EXPECT_EQ(s.get(static_cast<SettingId>(i)), r.get(static_cast<SettingId>(i))) << int(flags) << " row " << int(i);
    }
    // Older layouts: the rows they held (up to the level rows, or up to lvldec), the flags byte right after them.
    UiSettings d;
    for (uint8_t marker : {UiSettings::kDecZeroMarker, UiSettings::kFlagsMarker, UiSettings::kWideMarker})
    {
        const uint8_t rows = marker == UiSettings::kDecZeroMarker ? UiSettings::kDecZeroRows : UiSettings::kLevelRows;
        uint8_t old[UiSettings::kStoreBytes];
        memset(old, 0xFF, sizeof old);
        memcpy(old, b, 1 + 2 * rows);
        old[0] = marker;
        old[1 + 2 * rows] = 3;  // both calibration flags
        UiSettings r;
        ASSERT_TRUE(r.load(old)) << int(marker);
        for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
        {
            const auto id = static_cast<SettingId>(i);
            EXPECT_EQ(i < rows ? s.get(id) : d.get(id), r.get(id)) << int(marker) << " row " << int(i);
        }
    }
}

// A literal block as v0.18 stored it (0xA7: rows 0..38 two bytes each low first, the flags byte 79 at 3 = level and DEC
// calibrated, the row count 48 at byte 80, rows 39..47): independent of today's save(). Every row loads with its value,
// the retired ones included (they keep their place and range).
TEST(UiFlowsTest, LiteralV018BlockLoads)
{
    const int16_t want[48] = {0, -7, 0, 2, 2, -1234, 321, 25, 9000, 500, 40, 1, 1, 1100, 5000, 2100, 600, 45, 1, 0, 1200, 5500, 150, 25, 1, 1, 6000, 3000, 140, 20, 0, 1, 3000, 1500, 77, 120, 80, 500, 600, 450, 650, 600, 650, 120, 110, 1, 0, 1};
    const uint8_t v018[99] = {
        0xA7, 0x00, 0x00, 0xF9, 0xFF, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x2E, 0xFB, 0x41, 0x01, 0x19,
        0x00, 0x28, 0x23, 0xF4, 0x01, 0x28, 0x00, 0x01, 0x00, 0x01, 0x00, 0x4C, 0x04, 0x88, 0x13, 0x34,
        0x08, 0x58, 0x02, 0x2D, 0x00, 0x01, 0x00, 0x00, 0x00, 0xB0, 0x04, 0x7C, 0x15, 0x96, 0x00, 0x19,
        0x00, 0x01, 0x00, 0x01, 0x00, 0x70, 0x17, 0xB8, 0x0B, 0x8C, 0x00, 0x14, 0x00, 0x00, 0x00, 0x01,
        0x00, 0xB8, 0x0B, 0xDC, 0x05, 0x4D, 0x00, 0x78, 0x00, 0x50, 0x00, 0xF4, 0x01, 0x58, 0x02, 0x03,
        0x30, 0xC2, 0x01, 0x8A, 0x02, 0x58, 0x02, 0x8A, 0x02, 0x78, 0x00, 0x6E, 0x00, 0x01, 0x00, 0x00,
        0x00, 0x01, 0x00,
    };
    UiSettings r;
    ASSERT_TRUE(r.load(v018));
    EXPECT_FALSE(UiSettings::needsMigration(v018));
    for (uint8_t i = 0; i < 48; ++i)
        EXPECT_EQ(want[i], r.get(static_cast<SettingId>(i))) << "row " << int(i);
}

namespace {

// The EEPROM block as storeSettingsBlock writes it, cut after `budget` byte writes (a power cut).
struct CutStore
{
    uint8_t mem[UiSettings::kStoreBytes];
    int budget;
    void write(const uint8_t *in)
    {
        core::storeSettingsBlock(mem[0], in, UiSettings::kStoreBytes, [this](uint8_t i, uint8_t v) {
            if (budget-- > 0)
                mem[i] = v;
        });
    }
};

bool sameSettings(const UiSettings &a, const UiSettings &b)
{
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
        if (a.get(static_cast<SettingId>(i)) != b.get(static_cast<SettingId>(i)))
            return false;
    return true;
}

}  // namespace

// A layout change (narrow 0xA2 or wide 0xA3 to the current block) cut after any number of bytes loads as the old
// settings, the defaults or the new ones, never a mix of layouts.
TEST(UiFlowsTest, LayoutMigrationIsPowerCutSafe)
{
    UiSettings defaults;
    for (uint8_t marker : {UiSettings::kNarrowMarker, UiSettings::kWideMarker})
    {
        uint8_t old[UiSettings::kStoreBytes];
        memset(old, 0xFF, sizeof old);
        UiSettings before;
        if (marker == UiSettings::kNarrowMarker)
        {
            const uint8_t narrow[] = {UiSettings::kNarrowMarker, 1, static_cast<uint8_t>(-5), 0, 2, 2};
            memcpy(old, narrow, sizeof narrow);
        }
        else
        {
            UiSettings w;
            w.set(SettingId::MinAlt, 7);
            w.set(SettingId::RetiredLvlAlt, 300);
            w.save(old);
            old[0] = UiSettings::kWideMarker;
        }
        ASSERT_TRUE(before.load(old));
        UiSettings after = before;
        after.set(SettingId::Beep, 1 - after.get(SettingId::Beep));
        after.set(SettingId::RetiredLvlTol, 33);
        uint8_t next[UiSettings::kStoreBytes];
        after.save(next);
        for (int cut = 0; cut <= UiSettings::kStoreBytes + 1; ++cut)
        {
            CutStore st{{}, cut};
            memcpy(st.mem, old, sizeof old);
            st.write(next);
            UiSettings got;
            got.load(st.mem);
            EXPECT_TRUE(sameSettings(got, before) || sameSettings(got, defaults) || sameSettings(got, after))
                << int(marker) << " cut " << cut;
        }
        CutStore full{{}, 1000};
        memcpy(full.mem, old, sizeof old);
        full.write(next);
        UiSettings got;
        ASSERT_TRUE(got.load(full.mem));
        EXPECT_TRUE(sameSettings(got, after));
    }
}

namespace {

// An 0xA6 block (boards in the field before the row count): the first 80 bytes of today's block under the old marker.
void a6Block(const UiSettings &s, uint8_t *out)
{
    memset(out, 0xFF, UiSettings::kStoreBytes);  // past byte 79: never written by the 0xA6 layout
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    memcpy(out, b, UiSettings::kCountByte);
    out[0] = UiSettings::kA6Marker;
}

}  // namespace

TEST(UiFlowsTest, SettingsBlockLayout)
{
    EXPECT_EQ(0xA7, UiSettings::kStoreMarker);
    EXPECT_EQ(55, static_cast<int>(SettingId::Count));  // a new row: bump this and check the rows below still load
    EXPECT_EQ(79, UiSettings::kFlagsByte);
    EXPECT_EQ(80, UiSettings::kCountByte);
    EXPECT_EQ(113, UiSettings::kStoreBytes);  // of the 182-byte EEPROM slot
    UiSettings s;
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    EXPECT_EQ(static_cast<int>(SettingId::Count), b[UiSettings::kCountByte]);
}

// Boards in the field keep every saved value across the 0xA6 -> 0xA7 change.
TEST(UiFlowsTest, A6BlockLoadsAndMigrates)
{
    UiSettings s;
    s.set(SettingId::Language, 1);
    s.set(SettingId::MinAlt, -7);
    s.set(SettingId::RetiredLvlAlt, -1234);
    s.set(SettingId::RetiredLvlDec, 77);
    s.set(SettingId::RaCurrent, 500);
    s.set(SettingId::AltBacklash, 4321);
    uint8_t old[UiSettings::kStoreBytes];
    a6Block(s, old);
    EXPECT_TRUE(UiSettings::needsMigration(old));
    UiSettings r;
    ASSERT_TRUE(r.load(old));
    EXPECT_TRUE(sameSettings(r, s));
    uint8_t next[UiSettings::kStoreBytes];
    r.save(next);
    EXPECT_FALSE(UiSettings::needsMigration(next));
    EXPECT_EQ(0, memcmp(old + 1, next + 1, UiSettings::kCountByte - 1));  // rows and flags stay where they were

    // The migration write, cut after any number of bytes: an 0xA6 or 0xA7 block with the same values, never defaults.
    for (int cut = 0; cut <= UiSettings::kStoreBytes + 1; ++cut)
    {
        CutStore st{{}, cut};
        memcpy(st.mem, old, sizeof old);
        st.write(next);
        UiSettings got;
        ASSERT_TRUE(got.load(st.mem)) << cut;
        EXPECT_TRUE(sameSettings(got, s)) << cut;
    }
    // A user change written over an 0xA6 block, cut anywhere: per row the old value or the new one (or, cut between a
    // row's two bytes, whatever the range check makes of it: as for any store of a changed value).
    UiSettings after = s;
    after.set(SettingId::MinAlt, 12);
    after.set(SettingId::DecBacklash, 99);
    after.save(next);
    for (int cut = 0; cut <= UiSettings::kStoreBytes + 1; ++cut)
    {
        CutStore st{{}, cut};
        memcpy(st.mem, old, sizeof old);
        st.write(next);
        UiSettings got;
        ASSERT_TRUE(got.load(st.mem)) << cut;
        for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
        {
            const auto id = static_cast<SettingId>(i);
            const int v = got.get(id);
            EXPECT_TRUE(v == s.get(id) || v == after.get(id) || v == core::settingRow(id).def) << cut << " " << int(i);
        }
    }
}

// The row count: a block from a newer firmware (more rows) loads the rows this one knows; a count below the 0xA6 part
// (a damaged byte) still reads that part.
TEST(UiFlowsTest, A7RowCountBounds)
{
    UiSettings s;
    s.set(SettingId::AltBacklash, 1234);
    s.set(SettingId::MinAlt, 5);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    for (uint8_t count : {uint8_t(39), uint8_t(60), uint8_t(255), uint8_t(0), uint8_t(10)})
    {
        b[UiSettings::kCountByte] = count;
        UiSettings r;
        ASSERT_TRUE(r.load(b)) << int(count);
        EXPECT_TRUE(sameSettings(r, s)) << int(count);
    }
    for (uint8_t m : {uint8_t(0x00), uint8_t(0xFF), UiSettings::kStoreMarker})
    {
        b[0] = m;
        EXPECT_FALSE(UiSettings::needsMigration(b)) << int(m);
    }
    for (uint8_t m = UiSettings::kLegacyMarker; m <= UiSettings::kA6Marker; ++m)
    {
        b[0] = m;
        EXPECT_TRUE(UiSettings::needsMigration(b)) << int(m);
    }
}

// A plain change keeps the marker: no clearing write first.
TEST(UiFlowsTest, SameLayoutStoreWritesNoInterimMarker)
{
    UiSettings s;
    uint8_t mem[UiSettings::kStoreBytes];
    s.save(mem);
    s.set(SettingId::Beep, 0);
    uint8_t next[UiSettings::kStoreBytes];
    s.save(next);
    int zeros = 0;
    core::storeSettingsBlock(mem[0], next, UiSettings::kStoreBytes, [&](uint8_t i, uint8_t v) {
        zeros += i == 0 && v == 0;
        mem[i] = v;
    });
    EXPECT_EQ(0, zeros);
    EXPECT_EQ(0, memcmp(mem, next, sizeof next));
}

TEST(UiFlowsTest, BlankOrClearedStoreKeepsDefaults)
{
    for (uint8_t fill : {uint8_t(0x00), uint8_t(0xFF)})  // cleared store, blank chip (or a failed read)
    {
        uint8_t b[UiSettings::kStoreBytes];
        memset(b, fill, sizeof b);
        UiSettings s, d;
        EXPECT_FALSE(s.load(b)) << int(fill);
        for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
            EXPECT_EQ(d.get(static_cast<SettingId>(i)), s.get(static_cast<SettingId>(i))) << int(fill) << " " << int(i);
    }
}

TEST(UiFlowsTest, StoredValueOutOfRangeKeepsItsDefault)
{
    UiSettings s;
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    b[1 + 2 * static_cast<uint8_t>(SettingId::Language)] = 1;
    b[1 + 2 * static_cast<uint8_t>(SettingId::MinAlt)] = 100;
    b[1 + 2 * static_cast<uint8_t>(SettingId::Supply)] = 9;
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(1, r.get(SettingId::Language));
    EXPECT_EQ(0, r.get(SettingId::MinAlt));
    EXPECT_EQ(0, r.get(SettingId::Supply));  // Auto
}

TEST(UiFlowsTest, LoadedSettingsApplyBeforeTheFirstFrame)
{
    UiSettings s;
    s.set(SettingId::Language, 1);
    s.set(SettingId::Supply, 1);  // 12 V
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    Ui u;
    EXPECT_EQ(12, u.ui.loadSettings(b));  // the stored voltage, for the adapter to apply
    u.m.supplyVoltage = 12;
    u.tick();
    EXPECT_TRUE(u.drew("TAKIPTE"));
    EXPECT_EQ(1, u.ui.settings().get(SettingId::Language));
    b[1 + 2 * static_cast<uint8_t>(SettingId::Supply)] = 7;  // invalid: keep SUPPLY_VOLTAGE
    EXPECT_EQ(0, u.ui.loadSettings(b));
    s.save(b);
    b[0] = 0xFF;  // no block
    EXPECT_EQ(0, u.ui.loadSettings(b));
}

TEST(UiFlowsTest, SupplySettingFollowsTheFirmware)
{
    // The stored Supply is the firmware's voltage, not the row's default: a 12 V build must not store 24 V.
    Ui u;
    u.m.supplyVoltage = 15;
    u.tick();
    EXPECT_EQ(2, u.ui.settings().get(SettingId::Supply));
    u.m.supplyVoltage = 18;  // not a choice: unchanged
    u.tick(10);
    EXPECT_EQ(2, u.ui.settings().get(SettingId::Supply));
}

// ---------------- Supply Auto (supply sense) ----------------

namespace {

// Status -> Settings, cursor on the Supply row.
void supplyRow(Ui &u)
{
    menu(u, 4);
    u.turn(4);
}

void loadBlock(Ui &u, int lang, int supply)
{
    UiSettings s;
    s.set(SettingId::Language, lang);
    s.set(SettingId::Supply, supply);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    u.ui.loadSettings(b);
}

}  // namespace

TEST(UiFlowsTest, SupplyDefaultsToAutoWithSense)
{
    Ui u;
    u.m.supplySense = true;
    u.tick();
    EXPECT_EQ(0, u.ui.settings().get(SettingId::Supply));  // not mirrored from the firmware's 24 V
    supplyRow(u);
    EXPECT_TRUE(u.inv(row("Supply", "Auto 24 --").c_str()));  // no reading yet: the applied value only
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, SupplyWithoutSenseMirrorsTheFirmware)
{
    Ui u;  // no sense: the Auto default turns into the firmware's voltage on the first tick
    u.m.supplyVoltage = 12;
    u.tick();
    EXPECT_EQ(1, u.ui.settings().get(SettingId::Supply));
}

TEST(UiFlowsTest, SupplyCyclesAutoAndTheVoltages)
{
    Ui u;
    u.m.supplySense = true;
    u.m.supplyVoltage = 12;
    u.tick();
    supplyRow(u);
    u.actions();
    bool f;
    const int volts[] = {12, 15, 20, 24};
    for (int i = 0; i < 4; ++i)  // Auto -> 12 (the applied value) -> 15 -> 20 -> 24
    {
        u.click();
        const UiAction a = get(u, Kind::SetSupplyVoltage, f);
        EXPECT_EQ(i > 0, f) << i;  // leaving Auto applies nothing new
        if (f)
        {
            EXPECT_EQ(volts[i], a.a);
        }
        EXPECT_EQ(i + 1, u.ui.settings().get(SettingId::Supply));
        u.m.supplyVoltage = static_cast<uint8_t>(volts[i]);
        u.tick(10);
        EXPECT_TRUE(u.inv(row("Supply", std::to_string(volts[i]) + " V").c_str())) << volts[i];
    }
    u.click();  // 24 -> Auto: nothing to apply until a reading is stable
    get(u, Kind::SetSupplyVoltage, f);
    EXPECT_FALSE(f);
    EXPECT_EQ(0, u.ui.settings().get(SettingId::Supply));
    EXPECT_TRUE(u.inv(row("Supply", "Auto 24 --").c_str()));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LeavingAutoStartsAtTheAppliedVoltage)
{
    Ui u;
    u.m.supplySense = true;
    u.m.supplyVoltage = 15;
    u.tick();
    supplyRow(u);
    u.actions();
    bool f;
    // Auto -> 15 (nothing applied) -> 20 -> 24 -> 12 -> Auto: every value is reachable, a full lap
    const int volts[] = {15, 20, 24, 12};
    for (int i = 0; i < 4; ++i)
    {
        u.click();
        const UiAction a = get(u, Kind::SetSupplyVoltage, f);
        EXPECT_EQ(i > 0, f) << i;
        if (f)
        {
            EXPECT_EQ(volts[i], a.a) << i;
        }
        u.m.supplyVoltage = static_cast<uint8_t>(volts[i]);
        u.tick(10);
        EXPECT_TRUE(u.inv(row("Supply", std::to_string(volts[i]) + " V").c_str())) << volts[i];
    }
    u.click();
    get(u, Kind::SetSupplyVoltage, f);
    EXPECT_FALSE(f);
    EXPECT_EQ(0, u.ui.settings().get(SettingId::Supply));
}

TEST(UiFlowsTest, SupplyRowShowsTheMeasuredVoltage)
{
    for (int lang : {0, 1})
    {
        Ui u;
        u.m.supplySense = true;
        u.m.supplyVoltage = 15;
        loadBlock(u, lang, 0);
        u.m.supplyMv = 15149;
        u.tick();
        supplyRow(u);
        const char *label = lang ? "Besleme" : "Supply";
        EXPECT_TRUE(u.inv(row(label, lang ? "Oto 15 15.1" : "Auto 15 15.1").c_str())) << lang;
        u.m.supplyVoltage = 24;
        u.m.supplyMv = 20049;  // the applied choice is shown next to the measurement
        u.tick(10);
        EXPECT_TRUE(u.inv(row(label, lang ? "Oto 24 20.0" : "Auto 24 20.0").c_str())) << lang;
        u.m.supplyVoltage = 15;
        u.m.supplyMv = 0;
        u.tick(10);
        EXPECT_TRUE(u.inv(row(label, lang ? "Oto 15 --" : "Auto 15 --").c_str())) << lang;
        u.m.supplyVoltage = 0;  // applied value unknown
        u.tick(10);
        EXPECT_TRUE(u.inv(row(label, lang ? "Oto --" : "Auto --").c_str())) << lang;
        u.m.supplyVoltage = 12;
        u.click();  // manual 12 V
        u.m.supplyMv = 29960;
        u.tick(10);
        EXPECT_TRUE(u.inv(row(label, "12 V (30.0)").c_str())) << lang;
        u.m.supplyVoltage = 24;
        loadBlock(u, lang, 4);
        u.tick(10);
        EXPECT_TRUE(u.inv(row(label, "24 V (30.0)").c_str())) << lang;
        EXPECT_EQ(0, u.c.violations) << lang;
    }
}

TEST(UiFlowsTest, SupplyAutoWaitsForTheMoveItsOwnClickStarted)
{
    Ui u;
    u.m.supplySense = true;
    u.tick();
    gotoConfirm(u);
    u.actions();
    u.m.supplyAuto = 15;  // becomes stable in the very tick of the GO click
    u.click(700);
    const auto acts = u.acts();
    UiAction g;
    ASSERT_TRUE(Ui::find(acts, Kind::Goto, g));
    for (const UiAction &a : acts)
        EXPECT_NE(Kind::SetSupplyVoltage, a.kind);
    u.m.state = MountState::Slewing;  // the mount reports the slew: still not applied
    u.tick(10);
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetSupplyVoltage));
    u.m.state = MountState::Tracking;
    u.tick(10);
    EXPECT_TRUE(Ui::has(u.actions(), Kind::SetSupplyVoltage));
}

TEST(UiFlowsTest, SupplyAutoAppliesOnlyWhileNotMoving)
{
    Ui u;
    u.m.supplySense = true;
    u.m.supplyAuto = 15;
    u.m.state = MountState::Slewing;
    u.tick();
    bool f;
    for (MountState s : {MountState::Slewing, MountState::Jogging, MountState::Homing, MountState::Parking})
    {
        u.state(s);
        get(u, Kind::SetSupplyVoltage, f);
        EXPECT_FALSE(f) << static_cast<int>(s);
    }
    u.state(MountState::Tracking);  // tracking is fine
    UiAction a = get(u, Kind::SetSupplyVoltage, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(15, a.a);
    u.m.supplyVoltage = 15;  // applied
    u.tick(10);
    get(u, Kind::SetSupplyVoltage, f);
    EXPECT_FALSE(f);
    EXPECT_EQ(0, u.ui.settings().get(SettingId::Supply));  // still Auto: switching sources stores nothing
    u.m.supplyAuto = 0;  // no stable reading: keep 15 V
    u.state(MountState::Idle);
    get(u, Kind::SetSupplyVoltage, f);
    EXPECT_FALSE(f);
}

TEST(UiFlowsTest, SupplyManualIgnoresTheSense)
{
    Ui u;
    u.m.supplySense = true;
    loadBlock(u, 0, 3);  // 20 V
    u.m.supplyVoltage = 20;
    u.m.supplyAuto = 15;
    u.state(MountState::Idle);
    bool f;
    get(u, Kind::SetSupplyVoltage, f);
    EXPECT_FALSE(f);
    EXPECT_EQ(3, u.ui.settings().get(SettingId::Supply));
}

TEST(UiFlowsTest, LegacySettingsBlockStillLoads)
{
    // Before Auto: marker 0xA1 and Supply stored as an index into 12/15/20/24.
    const int volts[] = {12, 15, 20, 24};
    for (uint8_t old = 0; old < 4; ++old)
    {
        uint8_t b[UiSettings::kStoreBytes];
        b[0] = 0xA1;
        b[1 + static_cast<uint8_t>(SettingId::Language)] = 1;
        b[1 + static_cast<uint8_t>(SettingId::MinAlt)] = static_cast<uint8_t>(-5);
        b[1 + static_cast<uint8_t>(SettingId::Beep)] = 0;
        b[1 + static_cast<uint8_t>(SettingId::Supply)] = old;
        b[1 + static_cast<uint8_t>(SettingId::OwnWifi)] = 2;
        Ui u;
        EXPECT_EQ(volts[old], u.ui.loadSettings(b)) << int(old);
        const UiSettings &s = u.ui.settings();
        EXPECT_EQ(old + 1, s.get(SettingId::Supply));
        EXPECT_EQ(1, s.get(SettingId::Language));
        EXPECT_EQ(-5, s.get(SettingId::MinAlt));
        EXPECT_EQ(0, s.get(SettingId::Beep));
        EXPECT_EQ(2, s.get(SettingId::OwnWifi));
        uint8_t n[UiSettings::kStoreBytes];
        s.save(n);
        EXPECT_EQ(UiSettings::kStoreMarker, n[0]);  // stored again in the new layout on the next change
        EXPECT_NE(0xA1, n[0]);
    }
}

TEST(UiFlowsTest, StoredAutoAppliesNoVoltageAtBoot)
{
    Ui u;
    UiSettings s;
    s.set(SettingId::Supply, 0);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    EXPECT_EQ(0, u.ui.loadSettings(b));  // keeps SUPPLY_VOLTAGE until a reading is stable
    u.m.supplySense = true;
    u.tick();
    EXPECT_EQ(0, u.ui.settings().get(SettingId::Supply));
}

// ---------------- Settings > Network ----------------

namespace {

// Status -> Settings -> Network page.
void network(Ui &u)
{
    menu(u, 4);
    u.turn(5);
    u.click();
}

// Iris reported now (the adapter copies what the :XN commands stored).
void iris(Ui &u, uint8_t mode, const char *ssid)
{
    u.m.net.seen = true;
    u.m.net.atMs = u.t;
    u.m.net.mode = mode;
    u.m.net.clients = 2;
    u.m.net.rssi = -58;
    const uint8_t ip[4] = {172, 20, 10, 2};
    memcpy(u.m.net.ip, ip, 4);
    snprintf(u.m.net.ssid, sizeof u.m.net.ssid, "%s", ssid);
}

}  // namespace

TEST(UiFlowsTest, NetworkRowSitsAboveDrivers)
{
    Ui u;
    u.tick();
    menu(u, 4);
    u.turn(5);
    EXPECT_TRUE(u.inv("Network"));
    u.turn(1);
    EXPECT_TRUE(u.inv("Drivers"));
    u.turn(1);
    EXPECT_TRUE(u.inv("Motors"));
    u.turn(1);
    EXPECT_TRUE(u.inv("System"));
    u.turn(1);
    EXPECT_TRUE(u.inv("Back"));
}

TEST(UiFlowsTest, NetworkPageWithoutIris)
{
    Ui u;
    u.tick();
    network(u);
    EXPECT_TRUE(u.drew("NETWORK"));
    EXPECT_TRUE(u.drew("Mode: No Iris"));
    EXPECT_FALSE(starts(u, "IP"));
    EXPECT_FALSE(starts(u, "Clients"));
    EXPECT_TRUE(u.inv("Own WiFi: Auto"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, NetworkPageShowsWhatIrisReports)
{
    Ui u;
    iris(u, 1, "My iPhone");
    u.tick();
    network(u);
    EXPECT_TRUE(u.drew("Mode: Hotspot"));
    EXPECT_TRUE(u.drew("My iPhone"));
    EXPECT_TRUE(u.drew("IP: 172.20.10.2"));
    EXPECT_TRUE(u.drew("Clients: 2  -58 dBm"));  // the signal only in Hotspot mode
    u.m.net.mode = 2;
    u.tick(10);
    EXPECT_TRUE(u.drew("Mode: Own WiFi"));
    EXPECT_TRUE(u.drew("Clients: 2"));
    u.m.net.mode = 3;
    u.tick(10);
    EXPECT_TRUE(u.drew("Mode: Connecting"));
    u.m.net.mode = 0;
    memset(u.m.net.ip, 0, 4);
    u.tick(10);
    EXPECT_TRUE(u.drew("Mode: Off"));
    EXPECT_TRUE(u.drew("IP: -"));
    u.m.net.mode = 9;  // never from the parser: shown as Off
    u.tick(10);
    EXPECT_TRUE(u.drew("Mode: Off"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, NetworkPageShowsNoIrisAfterFiveSeconds)
{
    Ui u;
    u.tick();
    network(u);
    iris(u, 1, "My iPhone");
    u.tick(4990);
    EXPECT_TRUE(u.drew("Mode: Hotspot"));
    u.tick(10);  // 5 s without a status
    EXPECT_TRUE(u.drew("Mode: No Iris"));
    EXPECT_FALSE(u.drew("My iPhone"));
    EXPECT_FALSE(starts(u, "IP"));
    u.m.net.atMs = u.t;
    u.tick(10);
    EXPECT_TRUE(u.drew("Mode: Hotspot"));
}

TEST(UiFlowsTest, NetworkOwnWifiCyclesAndLongPressGoesBack)
{
    Ui u;
    u.tick();
    network(u);
    u.actions();
    EXPECT_TRUE(u.inv("Own WiFi: Auto"));  // the default
    u.click();
    EXPECT_TRUE(u.inv("Own WiFi: On"));
    EXPECT_EQ(1, u.ui.settings().get(SettingId::OwnWifi));
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Beep));  // the click tick
    u.click();
    EXPECT_TRUE(u.inv("Own WiFi: Off"));
    EXPECT_EQ(2, u.ui.settings().get(SettingId::OwnWifi));
    u.click();
    EXPECT_TRUE(u.inv("Own WiFi: Auto"));
    EXPECT_EQ(0, u.ui.settings().get(SettingId::OwnWifi));
    u.hold();
    EXPECT_TRUE(u.drew("SETTINGS"));
    EXPECT_TRUE(u.inv("Network"));  // back on the row it came from
}

TEST(UiFlowsTest, NetworkPageClickWhileMovingStops)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    network(u);
    u.state(MountState::Slewing);
    EXPECT_TRUE(u.inv("click: STOP"));
    u.actions();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Stop));
    EXPECT_EQ(0, u.ui.settings().get(SettingId::OwnWifi));  // not changed
    EXPECT_TRUE(u.drew("STOPPED"));
}

namespace {
// Iris reports its channel (:XNC) and a saved list of two, the second one joined.
void savedList(Ui &u)
{
    u.m.net.channel = 0;
    u.m.net.chanAtMs = u.t;
    u.m.net.tag = 42;
    u.m.net.nets = 2;
    u.m.net.joinedBits = 0x2;
    snprintf(u.m.net.net[0], sizeof u.m.net.net[0], "Home Net");
    snprintf(u.m.net.net[1], sizeof u.m.net.net[1], "Phone");
}
}  // namespace

// The knob picks the Network page's click bar: Own WiFi or, while Iris reports its list, Saved networks. A name's
// click is a JoinNet order; hold goes back one level each time.
TEST(UiFlowsTest, NetworkSavedNetworksJoinOne)
{
    Ui u;
    iris(u, 1, "Phone");
    u.tick();
    network(u);
    u.turn(1);  // no list from Iris yet: the bar stays Own WiFi
    EXPECT_TRUE(u.inv("Own WiFi: Auto"));
    savedList(u);
    u.turn(1);
    EXPECT_TRUE(u.inv("Saved networks: 2"));
    u.actions();
    u.click();
    EXPECT_TRUE(u.drew("NETWORK"));
    EXPECT_TRUE(u.inv("Home Net"));
    EXPECT_TRUE(u.drew("*Phone"));  // the joined one
    EXPECT_TRUE(u.drew("Back"));
    EXPECT_EQ(0, u.ui.settings().get(SettingId::OwnWifi));  // not cycled
    u.actions();
    u.click();
    UiAction a{};
    EXPECT_TRUE(Ui::find(u.acts(), Kind::JoinNet, a));
    EXPECT_EQ(0, a.a);
    EXPECT_TRUE(u.drew("Join asked"));
    u.tick(2100);  // the message goes
    u.hold();
    EXPECT_TRUE(u.inv("Saved networks: 2"));  // back on the Network page, same bar
    u.turn(-1);
    EXPECT_TRUE(u.inv("Own WiFi: Auto"));
    u.hold();
    EXPECT_TRUE(u.inv("Network"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, NetworkSavedListEmptyAndIrisGone)
{
    Ui u;
    iris(u, 2, "OAC-Iris");
    savedList(u);
    u.m.net.nets = 0;
    u.tick();
    network(u);
    u.turn(1);
    u.click();
    EXPECT_TRUE(u.inv("None saved"));
    u.actions();
    u.click();  // nothing to join
    EXPECT_FALSE(Ui::has(u.actions(), Kind::JoinNet));
    u.m.net.channel = -1;  // Iris stopped reporting: the bar stays, a click says why and changes nothing
    u.hold();
    EXPECT_TRUE(u.inv("Saved networks: -"));
    u.actions();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError));
    EXPECT_TRUE(u.drew("Iris too old"));  // :XNM still comes: an older Iris
    EXPECT_EQ(0, u.ui.settings().get(SettingId::OwnWifi));
    u.m.net.seen = false;  // no Iris at all
    u.tick(2100);
    u.click();
    EXPECT_TRUE(u.drew("No Iris"));
    u.tick(2100);
    u.turn(-1);  // back to Own WiFi: only now a click cycles it
    EXPECT_TRUE(u.inv("Own WiFi: Auto"));
    u.click();
    EXPECT_EQ(1, u.ui.settings().get(SettingId::OwnWifi));
}

// A name of 20 characters (the most :XNS carries) fills the row's 19 columns; the joined one gives a column to its mark.
TEST(UiFlowsTest, NetworkSavedListShowsLongNames)
{
    Ui u;
    iris(u, 1, "x");
    savedList(u);
    snprintf(u.m.net.net[0], sizeof u.m.net.net[0], "ABCDEFGHIJKLMNOPQRST");
    snprintf(u.m.net.net[1], sizeof u.m.net.net[1], "abcdefghijklmnopqrst");
    u.tick();
    network(u);
    u.turn(1);
    u.click();
    EXPECT_TRUE(u.inv("ABCDEFGHIJKLMNOPQRS"));
    EXPECT_TRUE(u.drew("*abcdefghijklmnopqr"));
    EXPECT_EQ(0, u.c.violations);
}

// Settings > System: Iris's update channel; locked ("No Iris") until Iris reports it, a click switches it.
TEST(UiFlowsTest, SystemUpdatesRowSwitchesTheIrisChannel)
{
    Ui u;
    u.tick();
    menu(u, 4);
    u.turn(8);  // System
    u.click();
    EXPECT_TRUE(u.drew("SYSTEM"));
    u.turn(2);  // after Start track and Knob invert
    EXPECT_TRUE(u.inv("Updates           -"));
    u.actions();
    u.click();
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetChannel));
    EXPECT_TRUE(u.drew("No Iris"));
    u.m.net.seen = true;  // Iris sends :XNM but no :XNC: older than this Motus
    u.m.net.atMs = u.t;
    u.tick(2100);
    u.click();
    EXPECT_TRUE(u.drew("Iris too old"));
    savedList(u);
    u.tick(3000);
    EXPECT_TRUE(u.inv("Updates      Stable"));
    u.actions();
    u.click();
    UiAction a{};
    EXPECT_TRUE(Ui::find(u.acts(), Kind::SetChannel, a));
    EXPECT_EQ(1, a.a);
    u.m.net.chanOrder = 1;  // the adapter took it: shown at once
    u.tick(10);
    EXPECT_TRUE(u.inv("Updates        Beta"));
    EXPECT_EQ(0, u.c.violations);
}

// Auto since v0.20 (was On): a fresh store and a reset load it, a stored choice is kept.
TEST(UiFlowsTest, OwnWifiDefaultsToAuto)
{
    UiSettings s;
    EXPECT_EQ(0, s.get(SettingId::OwnWifi));
    uint8_t blank[UiSettings::kStoreBytes];
    memset(blank, 0, sizeof blank);  // blank / cleared store (:XFR)
    EXPECT_FALSE(s.load(blank));
    EXPECT_EQ(0, s.get(SettingId::OwnWifi));
    UiSettings on;
    on.set(SettingId::OwnWifi, 1);  // a board that stored On keeps it
    uint8_t b[UiSettings::kStoreBytes];
    on.save(b);
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(1, r.get(SettingId::OwnWifi));
}

TEST(UiFlowsTest, OwnWifiIsStored)
{
    Ui u;
    u.tick();
    network(u);
    u.click();  // Auto -> On
    u.click();  // On -> Off
    uint8_t b[UiSettings::kStoreBytes];
    u.ui.settings().save(b);
    UiSettings r;
    ASSERT_TRUE(r.load(b));
    EXPECT_EQ(2, r.get(SettingId::OwnWifi));
}

// ---------------- width lint ----------------

namespace {

int walk(Ui &u)
{
    // Worst-case values everywhere.
    u.m = base();
    u.m.state = MountState::Idle;
    u.m.utcOffsetHours = -12;
    u.m.latArcSec = -(89 * 3600 + 59 * 60);
    u.m.lonArcSec = -(179 * 3600 + 59 * 60);
    u.m.decArcSec = -(89 * 3600 + 59 * 60 + 59);
    u.m.raSeconds = 23 * 3600 + 59 * 60 + 59;
    u.m.targetRaSeconds = 11 * 3600 + 59 * 60 + 59;
    u.m.targetDecArcSec = 89 * 3600 + 59 * 60 + 59;
    u.m.supplyVoltage = 24;
    u.m.synced = true;
    u.tick(1000);
    for (MountState s : {MountState::Slewing, MountState::Jogging, MountState::Parking, MountState::Homing, MountState::Parked,
                         MountState::Tracking, MountState::Idle})
        u.state(s, 1000);
    u.m.timeSet = false;
    u.tick(10);
    u.m.timeSet = true;
    u.tick(10);

    for (int r = 0; r < 6; ++r)  // menu, every row in view (it scrolls to Status)
    {
        u.click(1000);
        u.turn(static_cast<int8_t>(r));
        u.hold();
    }

    // Point: editors, confirm (armed) with GO and SYNC, back. Latitude 89:59 S: a southern target is up.
    u.m.targetDecArcSec = -60 * 3600;
    u.tick(10);
    menu(u, 1);
    for (int i = 0; i < 7; ++i)
        u.click();
    u.tick(700);
    u.turn(1);  // SYNC
    u.tick(10);
    u.hold();
    u.hold();
    // Refusals.
    u.m.targetDecArcSec = 89 * 3600;
    u.m.targetRaSeconds = 0;
    u.tick(10);
    gotoConfirm(u);  // below
    u.click(700);
    u.hold();
    u.hold();
    float sra, sdec;
    core::sunRaDec(2026, 11, 10, 20.0f, sra, sdec);
    u.m.targetRaSeconds = (int32_t)(sra * 3600);
    u.m.targetDecArcSec = (int32_t)(sdec * 3600) + 14 * 3600;  // 14 degrees away: two digits
    u.m.utcOffsetHours = 3;
    u.m.localSeconds = 23 * 3600;
    u.tick(10);
    gotoConfirm(u);
    u.click(700);
    u.hold();
    u.hold();
    u.m.year = 2150;
    u.tick(10);
    gotoConfirm(u);  // invalid
    u.click(700);
    u.hold();
    u.hold();
    u.m.year = 2026;
    u.m.utcOffsetHours = -12;

    // Sync with the largest offset: RA +12 h, Dec -89:59:59 -> +89:59:59.
    menu(u, 1);
    u.turn(12);
    clicks(u, 3);
    u.turn(1);
    clicks(u, 4);
    u.turn(1);  // SYNC
    u.click(700);  // armed

    // Setup list and every editor, Clears Sync.
    u.tick(10);
    setup(u);
    for (int r = 0; r < 6; ++r)  // row 4, Polar alt, is read-only: its clicks do nothing
    {
        u.click();
        for (int i = 0; i < 3; ++i)
            u.click();
        if (u.drew("Clears Sync. Sure?") || u.drew("Esitleme silinsin?"))
            u.hold();
        u.turn(1);
    }
    u.hold();  // settings
    u.hold();  // menu
    u.hold();  // status

    // Settings with min alt -10, its editor.
    menu(u, 4);
    u.turn(2);
    u.click();
    u.turn(1);
    u.click();
    u.turn(10);
    u.click();
    u.turn(1);
    u.click();  // beep off
    u.click();  // beep on
    u.hold();  // menu
    u.hold();  // status

    // Network: no Iris, every mode with the longest name, address and signal, Own WiFi through its values, the STOP bar.
    menu(u, 4);
    u.turn(5);
    u.click();
    u.m.net.seen = true;
    u.m.net.clients = 9;
    u.m.net.rssi = -127;
    memset(u.m.net.ip, 255, 4);
    snprintf(u.m.net.ssid, sizeof u.m.net.ssid, "%s", "WWWWWWWWWWWWWWWWWWWW");
    for (uint8_t md = 0; md < 4; ++md)
    {
        u.m.net.mode = md;
        u.m.net.atMs = u.t;
        u.tick(10);
    }
    clicks(u, 3);
    u.state(MountState::Slewing);
    u.click();  // STOP: status
    u.state(MountState::Idle);
    u.tick(600);

    // Adjust: every axis with every step size, the options, Set home confirm, locks, moving, a failed driver.
    u.m.hasAz = u.m.hasFocus = true;
    u.m.stepsPerDeg[0] = 1000.0f;  // 1 step = 0.001 deg: arc-seconds
    u.m.stepsPerDeg[1] = 100000.0f;
    u.m.stepsPerDeg[2] = 0.5f;  // 10000 steps = 20000 deg: no hint
    u.m.axisPos[0] = -2147483647;
    u.m.axisPos[1] = 2147483647;
    u.m.axisPos[2] = -123456;
    u.m.axisPos[3] = 7;
    u.tick(10);
    menu(u, 2);
    for (int ax = 0; ax < 4; ++ax)
    {
        cursorTo(u, ax);
        u.click();  // Step
        for (int i = 0; i < 6; ++i)
            u.turn(1);  // every size
        u.click();  // Move
        u.turn(1);
        u.tick(400);
        u.hold();  // Axes
    }
    openOptions(u);
    u.turn(1);
    u.click();  // Set <AXIS> home: confirm
    u.hold();
    u.state(MountState::Tracking);
    u.tick(600);  // past the row 0 click ignore
    u.click();  // locked: stop first
    u.turn(2);
    u.click();  // Go home: emits, status
    u.state(MountState::Idle);
    u.tick(600);
    menu(u, 2);
    openOptions(u);
    for (int i = 0; i < 4 && !u.drew("Axis: AZ") && !u.drew("Eksen: AZ"); ++i)
        u.click();
    u.hold();  // Axes, on the options cell
    moveOn(u, 2);  // AZ
    u.m.azFault = true;
    u.turn(1);  // refused: DRIVER FAULT
    u.m.azFault = false;
    u.tick(2100);
    u.hold();  // Axes
    u.hold();  // menu
    u.hold();  // status
    menu(u, 2);
    u.state(MountState::Slewing);  // STOP bar on Adjust
    u.click();
    u.state(MountState::Idle);
    u.tick(600);
    openOptions(u);
    u.state(MountState::Slewing);  // and on the options
    u.click();
    u.state(MountState::Idle);
    u.tick(600);

    // Locked rows and messages.
    u.click(2100);  // menu
    u.m.timeSet = false;
    u.tick(10);
    for (int r = 0; r < 3; ++r)
    {
        u.click(2100);
        u.turn(1);
    }
    u.hold();
    u.m.timeSet = true;
    u.state(MountState::Idle);
    // v0.20: the SET SITE bar and its editors (Clears Sync first: synced), the menu's (site) and (home) tags and messages,
    // the Set home row, the SET HOME bar and its Adjust.
    for (int i = 0; i < 3; ++i)
        u.hold(2100);  // the status screen, from whatever the locked rows opened
    u.m.siteSet = false;
    u.tick(10);
    u.click();  // latitude
    u.click();  // longitude
    u.click();  // both
    if (u.drew("Clears Sync. Sure?") || u.drew("Esitleme silinsin?"))
        u.click();
    u.m.siteSet = true;
    u.tick(10);
    u.click(2100);  // menu
    u.m.siteSet = false;
    u.tick(10);
    u.click(2100);  // locked: Set the site first
    u.m.siteSet = true;
    u.m.homeSet = 0;
    u.tick(2100);
    u.click(2100);  // locked: Set home first
    u.turn(3);
    u.tick(2100);
    u.hold();  // status: SET HOME
    u.click();  // Adjust
    u.hold();
    u.hold();
    u.m.homeSet = 0x1F;
    u.m.rebooted = true;
    u.m.dateSet = false;
    u.tick(10);  // rebooted page
    u.hold();
    u.m.dateSet = true;
    u.m.faultCode = 2;
    u.tick(10);  // fault page
    u.click();
    menu(u, 1);  // locked: fault message
    u.hold();
    u.m.faultCode = 0;
    u.m.rebooted = false;
    u.tick(200000);  // saver
    u.click();
    return u.c.violations;
}

}  // namespace

TEST(UiFlowsTest, AllScreensFit)
{
    Ui u;
    u.tick();
    EXPECT_EQ(0, walk(u));
    // The walk really reached every screen.
    for (const char *s : {"POINT RA", "POINT DEC", "CLICK = GO", "CLICK = SYNC", "BELOW HORIZON", "TOO CLOSE TO SUN", "INVALID INPUT",
                          "BIG JUMP - CHECK", "SYNCED", "SETUP", "SETUP DATE", "SETUP TIME", "SETUP UTC", "SETUP LAT", "SETUP LON",
                          "Clears Sync. Sure?", "SETTINGS", "MIN ALT", "PARKING", "HOMING", "> park position",
                          "Set date+time first", "REBOOTED - SET TIME", "DEC DRIVER FAULT", "turn to wake", "click: STOP", "ADJUST", "FOCUS",
                          "Set FOCUS home?", "Stop the mount first", "click:pick hold:menu", "click:move hold:axes", "click:step hold:axes", "DRIVER FAULT", "NETWORK", "OPTIONS",
                          "Axis: AZ", "Go home", "Set home", "Status", "SET SITE", "SET HOME",
                          "Set the site first", "Set home first",
                          "Mode: No Iris", "Mode: Connecting", "Own WiFi: Off", "IP: 255.255.255.255", "Clients: 9  -127 dBm"})
        EXPECT_EQ(1u, u.c.seen.count(s)) << s;
    u.c.seen.clear();
    toggleLang(u);
    EXPECT_TRUE(u.drew("tikla: menu") || u.drew("TARIH/SAAT GIR"));
    EXPECT_EQ(0, walk(u));
    for (const char *s : {"HEDEF RA", "HEDEF DEC", "TIKLA = GIT", "TIKLA = ESITLE", "UFKUN ALTINDA", "GUNESE COK YAKIN", "GECERSIZ",
                          "BUYUK FARK-KONTROL", "ESITLENDI", "KURULUM BOYLAM", "Esitleme silinsin?", "AYARLAR", "MIN YUKS",
                          "PARK EDIYOR", "EVE GIDIYOR", "Once tarih/saat gir", "cevir: uyan", "tikla: DURDUR", "HAREKET", "ODAK",
                          "ODAK evini ayarla?", "Once durdur", "tikla:sec tut:menu", "tikla:git tut:eksen", "tikla:adim tut:eksen", "SURUCU HATASI", "AG", "SECENEKLER",
                          "Eksen: AZ", "Eve git", "Evi ayarla", "Durum", "KONUM GIR", "EVI AYARLA",
                          "Mod: Iris yok", "Mod: Baglaniyor", "Kendi WiFi: Otomatik", "Istemci: 9  -127 dBm"})
        EXPECT_EQ(1u, u.c.seen.count(s)) << s;

    // The selector cells and menu rows in both languages.
    for (int lang = 0; lang < 2; ++lang)
    {
        Ui v;
        v.tick();
        if (lang)
            toggleLang(v);
        gotoConfirm(v);
        EXPECT_TRUE(v.inv(lang ? "GIT" : "GO"));
        EXPECT_TRUE(v.drew(lang ? "ESITLE" : "SYNC"));
        v.turn(1);
        EXPECT_TRUE(v.inv(lang ? "ESITLE" : "SYNC"));
        v.hold();
        EXPECT_TRUE(v.drew(lang ? "Hedef" : "Point"));
        EXPECT_TRUE(v.drew(lang ? "Hareket" : "Adjust"));
        EXPECT_EQ(0, v.c.violations);
    }

    // A header state can never run into the clock: FakeCanvas flags same-row overlap.
    FakeCanvas c;
    c.text(core::Font::F6x10, 1, 1, "KAYDIRILIYOR!", false);
    c.text(core::Font::F6x10, 78, 1, "23:41:07", false);
    EXPECT_EQ(1, c.violations);
    c.text(core::Font::F6x10, 2, 13, "12345678901234567890", false);  // 20 cols in a menu row
    EXPECT_EQ(2, c.violations);
}

// Every screen of the walk fits in each LCD language, as the first language and as the second (switched on the LCD).
TEST(UiFlowsTest, AllScreensFitInEveryLanguage)
{
    for (const core::LangTable *xx : {&core::lang::fr, &core::lang::de, &core::lang::es})
    {
        const int lang = static_cast<int>(xx->lang);
        core::setLcdLanguages(&core::lang::en, xx);
        Ui u;
        u.tick();
        toggleLang(u);
        EXPECT_EQ(1, u.ui.settings().get(core::SettingId::Language)) << lang;
        EXPECT_EQ(0, walk(u)) << lang;
        EXPECT_EQ(1u, u.c.seen.count(xx->text[static_cast<int>(core::TextId::HdrSettings)])) << lang;
        EXPECT_EQ(1u, u.c.seen.count(xx->text[static_cast<int>(core::TextId::RefBelow)])) << lang;
        core::setLcdLanguages(xx, &core::lang::tr);
        Ui v;
        v.tick();
        EXPECT_EQ(0, walk(v)) << lang;
        EXPECT_EQ(1u, v.c.seen.count(xx->text[static_cast<int>(core::TextId::FootMenu)])) << lang;
    }
    core::setLcdLanguages(&core::lang::en, &core::lang::tr);
}

// One LCD language: no Language row, and the rows after it still open their own screens.
TEST(UiFlowsTest, OneLanguageHidesTheLanguageRow)
{
    core::setLcdLanguages(&core::lang::de, nullptr);
    Ui u;
    u.tick();
    menu(u, 4);  // Settings
    EXPECT_FALSE(u.drew(row("Sprache", "Deutsch").c_str()));
    EXPECT_TRUE(u.drew(row("Piep", "An").c_str()));
    u.turn(4);  // Setup, Min alt, Beep, Supply, Netzwerk: one row less than with two languages
    EXPECT_TRUE(u.inv("Netzwerk"));
    u.click();
    EXPECT_TRUE(u.drew("NETZWERK"));
    u.hold();  // back on its row
    u.click();
    EXPECT_TRUE(u.drew("NETZWERK"));
    EXPECT_EQ(0, u.c.violations);
    core::setLcdLanguages(&core::lang::en, &core::lang::tr);
}

// ---------------- final review fixes ----------------

TEST(UiFlowsTest, FaultWhileTrackingLocksMotionRowsButNotStop)
{
    Ui u;  // tracking, driver fault
    u.m.faultCode = 1;
    u.tick();
    u.click();  // fault page
    u.click();  // menu
    u.actions();
    for (int i = 1; i <= 2; ++i)  // Point, Adjust
    {
        u.turn(1, 2100);
        u.click();
        const auto a = u.actions();
        EXPECT_TRUE(Ui::has(a, Kind::BeepError)) << i;
        EXPECT_EQ(1u, a.size()) << i;
        EXPECT_TRUE(u.inv("RA DRIVER FAULT")) << i;
    }
    Ui v;
    v.m.faultCode = 1;
    v.tick();
    v.click();
    v.click();
    v.actions();
    v.click();  // row 0: Stop tracking stays usable
    EXPECT_TRUE(Ui::has(v.actions(), Kind::TrackOff));
}

TEST(UiFlowsTest, GoRechecksTargetAtClick)
{
    Ui u;
    u.tick();
    gotoConfirm(u);
    EXPECT_TRUE(u.drew("CONFIRM"));
    u.actions();
    u.m.lstSeconds = (u.m.lstSeconds + 12 * 3600) % 86400;  // time passes: the target is now far below the horizon
    u.tick(10);
    u.click(700);
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Goto));
    EXPECT_TRUE(u.drew("REFUSED"));
    EXPECT_TRUE(u.drew("BELOW HORIZON"));
    EXPECT_EQ(0, u.c.violations);
}

// ---------------- Adjust ----------------

namespace {

bool contains(const Ui &u, const std::string &p)
{
    for (const auto &x : u.c.texts)
        if (x.s.find(p) != std::string::npos)
            return true;
    return false;
}

}  // namespace

TEST(UiFlowsTest, AdjustTurnEmitsMoveAngle)
{
    Ui u;
    u.tick();
    adjustMove(u);
    EXPECT_TRUE(u.drew("ADJUST"));
    u.actions();
    u.turn(1);
    bool f;
    UiAction a = get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(120, a.a);  // 2', in arc-seconds (v0.20: the LCD moves by angles)
    EXPECT_EQ(0, a.b);
    u.turn(-1);
    a = get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(-120, a.a);
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, ARefusedGotoShowsThePastLimitMessageAndKeepsTheLastTarget)  // RA target past a ring end
{
    Ui u;
    u.m.hasTarget = false;  // the adapter reports a target only while slewing
    u.tick();
    gotoConfirm(u);  // Point on the snapshot's RA 05:35:17
    u.ui.noteTarget(3600, 7200);  // an earlier accepted GoTo (an LX200 one, while the LCD sat on Point)
    u.tick(600);
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Goto));
    int32_t ra = 0, dec = 0;
    ASSERT_TRUE(u.ui.lastTarget(ra, dec));
    EXPECT_NE(3600, ra);  // latched at GO
    u.ui.gotoRefused(u.t);
    u.tick();
    EXPECT_TRUE(u.drew("Past the limit"));
    ASSERT_TRUE(u.ui.lastTarget(ra, dec));
    EXPECT_EQ(3600, ra);
    EXPECT_EQ(7200, dec);
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, ARefusedAdjustStepShowsThePastLimitMessage)  // Motus refused it (AZ/ALT software limit)
{
    Ui u;
    u.tick();
    adjustMove(u);
    u.turn(1);  // the step was queued, the STOP bar waits for the mount to move
    u.ui.moveRefused(u.t);
    u.tick();
    EXPECT_FALSE(u.drew("STOP"));  // the latch is released: nothing moves
    EXPECT_TRUE(u.drew("Past the limit"));
    u.tick(2100);
    EXPECT_FALSE(u.drew("Past the limit"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, AdjustDetentsCoalescePerTick)
{
    Ui u;
    u.tick();
    adjust(u);
    setStep(u, 3);  // RA 10'(600")
    u.actions();
    for (int i = 0; i < 7; ++i)
    {
        u.t += 10;
        u.ui.onTurn(1, u.t);
    }
    u.tick();
    const auto v = u.acts();
    int n = 0;
    for (const UiAction &a : v)
        if (a.kind == Kind::MoveAngle)
        {
            ++n;
            EXPECT_EQ(7 * 600, a.a);
        }
    EXPECT_EQ(1, n);
}

TEST(UiFlowsTest, AdjustStopIsNeverDroppedUnderTurnFlood)
{
    Ui u;
    u.tick();
    adjustMove(u);
    u.state(MountState::Slewing);
    u.actions();
    u.click();  // STOP
    for (int i = 0; i < 20; ++i)
        u.ui.onTurn(1, u.t);
    u.tick();
    EXPECT_TRUE(u.drew("STOPPED"));
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Stop));
}

// Axes: a turn walks the fitted axes and the options cell both ways, stops at the ends, and moves no motor.
TEST(UiFlowsTest, AdjustTurnWalksTheStripInAxes)
{
    Ui u;
    u.m.hasAz = u.m.hasFocus = true;
    u.tick();
    adjust(u);
    EXPECT_TRUE(u.inv("RA"));
    u.actions();
    u.turn(-1);  // the start end
    EXPECT_TRUE(u.inv("RA"));
    for (const char *ax : {"DEC", "AZ", "FOCUS"})
    {
        u.turn(1);
        EXPECT_TRUE(u.inv(ax)) << ax;
    }
    u.turn(1);  // after the last fitted axis: the options cell
    EXPECT_TRUE(u.drew("OPTIONS"));
    EXPECT_FALSE(u.inv("FOCUS"));
    u.turn(5);  // the far end
    EXPECT_TRUE(u.drew("OPTIONS"));
    u.turn(-1);  // back onto the last axis
    EXPECT_TRUE(u.inv("FOCUS"));
    u.turn(-2);
    EXPECT_TRUE(u.inv("DEC"));
    u.turn(7);  // several detents in one tick stop at the cell
    EXPECT_TRUE(u.drew("OPTIONS"));
    u.turn(-127);
    EXPECT_TRUE(u.inv("RA"));
    const auto a = u.actions();
    EXPECT_FALSE(Ui::has(a, Kind::MoveAngle));  // nothing moved, nothing but the page
    EXPECT_TRUE(u.drew("click:pick hold:menu"));
    Ui v;
    v.tick();
    adjust(v);
    v.turn(1);
    EXPECT_TRUE(v.inv("DEC"));
    EXPECT_FALSE(v.drew("AZ"));
    v.turn(1);
    EXPECT_TRUE(v.drew("OPTIONS"));
}

// The angle lists per axis id (0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT): arc-seconds, Focus micrometres (five sizes).
const int32_t kLists[5][6] = {{5, 30, 120, 600, 3600, 36000},
                              {5, 30, 120, 600, 3600, 36000},
                              {1, 10, 60, 600, 3600, 7200},
                              {100, 500, 1000, 2000, 5000, 0},
                              {1, 10, 60, 600, 3600, 7200}};
const int kSizes[5] = {6, 6, 6, 5, 6};

// One detent on the current axis: the MoveAngle size (0 = none emitted for that axis).
int32_t oneDetent(Ui &u, int axis)
{
    u.actions();
    u.turn(1);
    bool f;
    const UiAction a = get(u, Kind::MoveAngle, f);
    u.tick(400);  // the step latch expires
    return f && a.b == axis ? a.a : 0;
}

TEST(UiFlowsTest, AdjustStepListsPerAxisDefaultMiddle)
{
    Ui u;
    u.m.hasAz = u.m.hasFocus = u.m.hasAlt = true;
    u.tick();
    adjust(u);
    const int order[5] = {0, 1, 2, 4, 3};  // display order
    for (int i = 0; i < 5; ++i)
    {
        const int ax = order[i];
        moveOn(u, i);
        EXPECT_EQ(kLists[ax][2], oneDetent(u, ax)) << ax;  // every axis starts at the middle entry
        for (int k = 3; k < kSizes[ax]; ++k)  // Step: a turn goes one size on for this axis only
        {
            u.click();  // Step
            u.turn(1);
            u.click();  // Move
            EXPECT_EQ(kLists[ax][k], oneDetent(u, ax)) << ax << " " << k;
        }
        u.click();  // Step: stops at the end of the list
        u.turn(5);
        u.click();
        EXPECT_EQ(kLists[ax][kSizes[ax] - 1], oneDetent(u, ax)) << ax;
        u.click();
        u.turn(-9);  // and at the start
        u.click();
        EXPECT_EQ(kLists[ax][0], oneDetent(u, ax)) << ax;
        u.hold();  // Axes
    }
}

TEST(UiFlowsTest, AdjustStepSizeIsKeptPerAxis)
{
    Ui u;
    u.m.hasAz = true;
    u.tick();
    adjust(u);
    setStep(u, 4);  // RA 1 deg
    u.hold();
    moveOn(u, 1);  // DEC still 2'
    EXPECT_EQ(120, oneDetent(u, 1));
    u.hold();
    setStep(u, 0, 2);  // AZ 1"
    EXPECT_EQ(1, oneDetent(u, 2));
    u.hold();
    moveOn(u, 0);  // RA again: still 1 deg
    EXPECT_EQ(3600, oneDetent(u, 0));
    u.hold();  // leave Adjust (main menu, status) and come back: still kept, on the axis last selected
    u.hold();
    u.hold();
    menu(u, 2);
    EXPECT_TRUE(u.inv("RA"));
    u.click();
    EXPECT_TRUE(u.inv(("Step 1" + std::string(kDeg)).c_str()));
    u.click();
    EXPECT_EQ(3600, oneDetent(u, 0));
    u.hold();
    moveOn(u, 2);
    EXPECT_EQ(1, oneDetent(u, 2));
}

TEST(UiFlowsTest, AdjustLargestMoveFitsInt32)
{
    Ui u;
    u.m.hasAz = true;
    u.tick();
    adjust(u);
    setStep(u, 5, 2);  // AZ, 2 deg
    u.actions();
    u.t += 10;
    u.ui.onTurn(127, u.t);
    u.tick();
    bool f;
    const UiAction a = get(u, Kind::MoveAngle, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(127 * 7200, a.a);
    EXPECT_EQ(2, a.b);
}

TEST(UiFlowsTest, AdjustOptionsStopOpensTheOptionsList)
{
    Ui u;
    u.tick();
    adjust(u);
    u.hold();  // a long press is the main menu
    EXPECT_TRUE(u.drew("MENU"));
    u.turn(2);
    u.click();  // Adjust again
    openOptions(u);
    EXPECT_TRUE(starts(u, "Axis:"));
    EXPECT_FALSE(starts(u, "Step"));  // the size is set in Axes now
    EXPECT_TRUE(u.drew("Set RA home"));
    EXPECT_TRUE(u.drew("Set home all"));
    u.hold();  // long press returns to Axes on the options cell, not the main menu
    EXPECT_TRUE(u.drew("ADJUST"));
    EXPECT_TRUE(u.drew("OPTIONS"));
    EXPECT_FALSE(u.drew("MENU"));
    EXPECT_EQ(0, u.c.violations);
}

// The STOP counter (:XU field 19) counts STOP actions: an Adjust step and one click while it runs is exactly one Stop
// (the adapter's stopAll counts it); the same click once the snapshot shows the step ended is an axis click, no Stop.
// Counts Kind::Stop: Mount (stopAll's ++_stops) and the adapter are not in the host build.
TEST(UiFlowsTest, AdjustStepClickIsOneStopAction)
{
    Ui u;
    u.tick();
    adjustMove(u);
    u.turn(1);  // an RA step: the 300 ms latch counts it as moving before the snapshot does
    u.actions();
    u.click();
    auto a = u.actions();
    EXPECT_EQ(1, std::count(a.begin(), a.end(), Kind::Stop));
    u.tick(2100);
    u.turn(1);
    u.state(MountState::Slewing);
    u.actions();
    u.click();
    a = u.actions();
    EXPECT_EQ(1, std::count(a.begin(), a.end(), Kind::Stop));
    u.state(MountState::Idle);
    u.tick(2100);
    u.actions();
    u.click();  // the step is over: Move goes to Step
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Stop));
    EXPECT_TRUE(invLine(u, "Step"));
}

// Bench 1B.3b: a DEC step with tracking on (a guide pulse no longer hides it: Mount::slewStatus) reads Slewing, so one
// click is exactly one STOP action and the axis stays DEC, never an axis cycle. The UI half only: Mount is not in the host
// build, so slewStatus' wiring (its rule is ManualSlewGateTest.AStepUnderAGuidePulseStillSlews) is a bench check.
TEST(UiFlowsTest, AdjustDecStepWhileTrackingClickIsOneStop)
{
    Ui u;
    u.state(MountState::Tracking);
    adjust(u);
    moveOn(u, 1);  // DEC
    u.tick(2100);
    u.turn(1);  // a DEC step from tracking
    u.state(MountState::Slewing);
    u.actions();
    u.click();
    const auto a = u.actions();
    EXPECT_EQ(1, std::count(a.begin(), a.end(), Kind::Stop));
    EXPECT_TRUE(invLine(u, "Pos"));  // still in Move, never an axis cycle
}

// STOP (a click or a hold) while moving, in each Adjust state: the page and the state stay, the next click is the state's own.
TEST(UiFlowsTest, AdjustStopStaysOnAdjust)
{
    for (int st = 0; st < 3; ++st)  // Axes, Step, Move
        for (int hold = 0; hold < 2; ++hold)
            for (MountState s : {MountState::Slewing, MountState::Jogging, MountState::Homing})
            {
                Ui u;
                u.tick();
                adjust(u);
                cursorTo(u, 1);  // DEC
                for (int i = 0; i < st; ++i)
                    u.click();
                u.state(s);
                u.actions();
                if (hold)
                    u.hold();
                else
                    u.click();
                const auto a = u.actions();
                EXPECT_TRUE(Ui::has(a, Kind::Stop)) << st;
                EXPECT_TRUE(Ui::has(a, Kind::BeepLong)) << st;
                EXPECT_FALSE(Ui::has(a, Kind::MoveAngle)) << st;  // no MoveAngle from Axes or Step
                EXPECT_TRUE(u.drew("STOPPED")) << st;  // the transient shows in the Adjust header
                EXPECT_TRUE(contains(u, "Pos")) << st;
                EXPECT_EQ(st == 0, u.inv("DEC")) << st;
                EXPECT_EQ(st == 1, invLine(u, "Step")) << st;
                EXPECT_EQ(st == 2, invLine(u, "Pos")) << st;
                u.state(MountState::Idle);
                u.click();  // the next click is the state's own, not swallowed by the M2 ignore window
                EXPECT_EQ(st != 1, invLine(u, "Step")) << st;  // Axes > Step, Step > Move, Move > Step
                EXPECT_EQ(st == 1, invLine(u, "Pos")) << st;
                u.tick(2100);
                EXPECT_FALSE(u.drew("STOPPED")) << st;
                EXPECT_TRUE(u.drew("ADJUST")) << st;
            }
}

TEST(UiFlowsTest, AdjustTurnDuringStopDecelerationIsIgnored)
{
    Ui u;
    u.tick();
    adjustMove(u);
    u.state(MountState::Slewing);
    u.click();  // STOP: stays on Adjust, STOPPED shows, the mount still decelerates
    u.actions();
    u.turn(1);  // a stray detent must not start a new move
    EXPECT_FALSE(Ui::has(u.actions(), Kind::MoveAngle));
    u.state(MountState::Idle);
    u.tick(2100);  // STOPPED is over: turning moves again
    u.turn(1);
    EXPECT_TRUE(Ui::has(u.actions(), Kind::MoveAngle));
}

// The deceleration guard after a STOP is for Move only: Axes and Step still walk and set the size, and move nothing.
TEST(UiFlowsTest, AdjustTurnDuringStopDecelerationWorksInAxesAndStep)
{
    Ui u;
    u.tick();
    adjust(u);
    u.state(MountState::Slewing);
    u.click();  // STOP in Axes: STOPPED shows, the mount still decelerates
    u.actions();
    u.turn(1);
    EXPECT_TRUE(u.inv("DEC"));
    EXPECT_TRUE(u.actions().empty());
    u.state(MountState::Idle);
    u.tick(2100);
    u.click();  // Step
    u.state(MountState::Slewing);
    u.click();  // STOP in Step
    u.actions();
    u.turn(1);
    EXPECT_TRUE(invLine(u, "Step 10'"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::MoveAngle));
}

TEST(UiFlowsTest, AdjustOtherTransientsKeepTheAdjustHeader)
{
    Ui u;
    u.tick();
    gotoConfirm(u);
    u.turn(1);
    u.click(700);  // Point SYNC: SYNCED on the status screen
    EXPECT_TRUE(u.drew("SYNCED"));
    u.click();  // menu
    u.turn(2);
    u.click();  // Adjust again while SYNCED still shows
    EXPECT_TRUE(u.drew("ADJUST"));
    EXPECT_FALSE(u.drew("SYNCED"));
}

TEST(UiFlowsTest, StopFromOtherScreensGoesToStatus)
{
    Ui u;
    u.tick();
    adjust(u);
    openOptions(u);
    u.state(MountState::Slewing);
    u.click();
    EXPECT_TRUE(u.drew("STOPPED"));
    EXPECT_FALSE(u.drew("Set home all"));
    EXPECT_FALSE(contains(u, "Pos"));
}

TEST(UiFlowsTest, AdjustLongPressWhileMovingIsStop)
{
    for (MountState s : {MountState::Jogging, MountState::Slewing})
    {
        Ui u;
        u.tick();
        adjust(u);
        u.state(s);
        u.actions();
        u.hold();
        EXPECT_TRUE(Ui::has(u.actions(), Kind::Stop));
        EXPECT_FALSE(u.drew("Set home all"));
        EXPECT_TRUE(u.drew("STOPPED"));
        Ui w;  // the options list too
        w.tick();
        adjust(w);
        openOptions(w);
        w.state(s);
        w.actions();
        w.click();
        EXPECT_TRUE(Ui::has(w.actions(), Kind::Stop));
        EXPECT_TRUE(w.drew("STOPPED"));
    }
}

TEST(UiFlowsTest, AdjustRefusesFailedDriver)
{
    Ui u;
    u.m.hasAz = u.m.hasFocus = true;
    u.m.azFault = true;
    u.tick();
    adjust(u);
    moveOn(u, 2);  // AZ
    u.actions();
    u.turn(1);
    const auto a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::BeepError));
    EXPECT_FALSE(Ui::has(a, Kind::MoveAngle));
    EXPECT_TRUE(u.drew("DRIVER FAULT"));
    u.tick(2100);
    EXPECT_FALSE(u.drew("DRIVER FAULT"));

    Ui v;  // Focus
    v.m.hasFocus = true;
    v.m.focusFault = true;
    v.tick();
    adjust(v);
    moveOn(v, 2);  // RA, DEC, Focus
    v.actions();
    v.turn(-1);
    EXPECT_FALSE(Ui::has(v.actions(), Kind::MoveAngle));
    EXPECT_TRUE(v.drew("DRIVER FAULT"));
}

TEST(UiFlowsTest, AdjustCyclesAltInDisplayOrder)
{
    struct Case
    {
        bool az, alt, focus;
        std::vector<const char *> order;  // after RA, one detent each; the options cell ends it
    };
    const Case cases[] = {
        {true, true, true, {"DEC", "AZ", "ALT", "FOCUS", "OPTIONS"}},
        {false, true, true, {"DEC", "ALT", "FOCUS", "OPTIONS"}},
        {true, true, false, {"DEC", "AZ", "ALT", "OPTIONS"}},
        {false, true, false, {"DEC", "ALT", "OPTIONS"}},
        {true, false, true, {"DEC", "AZ", "FOCUS", "OPTIONS"}},
        {false, false, false, {"DEC", "OPTIONS"}},
    };
    for (const Case &k : cases)
    {
        Ui u;
        u.m.hasAz = k.az;
        u.m.hasAlt = k.alt;
        u.m.hasFocus = k.focus;
        u.tick();
        adjust(u);
        EXPECT_TRUE(u.inv("RA"));
        EXPECT_EQ(k.alt, u.drew("ALT"));  // the strip lists ALT only when fitted
        for (const char *ax : k.order)
        {
            u.turn(1);
            EXPECT_TRUE(std::string(ax) == "OPTIONS" ? u.drew(ax) : u.inv(ax)) << ax;
        }
        EXPECT_EQ(0, u.c.violations);  // five axes fit the strip
    }
}

TEST(UiFlowsTest, AdjustAltMovesAxis4AndItsFaultLocksOnlyAlt)
{
    Ui u;
    u.m.hasAz = u.m.hasAlt = true;
    u.m.altFault = true;
    u.tick();
    adjust(u);
    cursorTo(u, 3);  // RA, DEC, AZ, ALT
    ASSERT_TRUE(u.inv("ALT"));
    u.click();
    u.click();
    u.actions();
    u.turn(1);
    const auto refused = u.actions();
    EXPECT_TRUE(Ui::has(refused, Kind::BeepError));
    EXPECT_FALSE(Ui::has(refused, Kind::MoveAngle));
    EXPECT_TRUE(u.drew("ALT DRIVER FAULT"));
    u.tick(2100);
    u.hold();  // Axes
    moveOn(u, 0);
    u.actions();
    u.turn(1);
    bool f;
    UiAction a = get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(0, a.b);
    u.tick(400);  // past the step latch
    u.hold();
    moveOn(u, 2);  // AZ: still moves
    u.actions();
    u.turn(1);
    a = get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(2, a.b);
    u.tick(400);
    u.m.altFault = false;  // a healthy ALT moves as axis 4
    u.hold();
    moveOn(u, 3);
    u.actions();
    u.turn(-1);
    a = get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(4, a.b);
    EXPECT_EQ(-60, a.a);  // ALT default: 1' (index 2 of its list)
}

TEST(UiFlowsTest, AdjustShowsAltPositionAndDegrees)
{
    Ui u;
    u.m.hasAlt = true;
    u.m.stepsPerDeg[4] = 10000.0f;
    u.m.axisPos[4] = 4242;
    u.tick();
    adjust(u);
    cursorTo(u, 2);  // RA, DEC, ALT
    ASSERT_TRUE(u.inv("ALT"));
    EXPECT_TRUE(contains(u, "4242"));
    EXPECT_TRUE(contains(u, "Step 1'"));  // the size as an angle (v0.20)
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, SetHomeNeedsIdle)
{
    Ui u;  // tracking: locked
    u.tick();
    adjust(u);
    options(u, 1);
    u.actions();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError));
    EXPECT_TRUE(u.drew("Stop the mount first"));
    EXPECT_FALSE(u.drew("Set RA home?"));

    Ui v;  // idle: confirm, then SetHome (axis 0, RA)
    v.m.state = MountState::Idle;
    v.tick();
    adjust(v);
    options(v, 1);
    v.click();
    EXPECT_TRUE(v.drew("Set RA home?"));
    v.actions();
    v.click();
    bool f;
    const UiAction a = get(v, Kind::SetHome, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(0, a.b);
    EXPECT_TRUE(v.drew("ADJUST"));  // back in Axes on the options cell
    EXPECT_TRUE(v.drew("OPTIONS"));
    EXPECT_TRUE(v.drew("HOME SET"));  // in the footer bar (the header has no room for it there)
    v.tick(2100);
    EXPECT_FALSE(v.drew("HOME SET"));
    EXPECT_TRUE(v.drew("click:pick hold:menu"));

    Ui w;  // the confirm's long press goes back to the options
    w.m.state = MountState::Idle;
    w.tick();
    adjust(w);
    options(w, 1);
    w.click();
    w.hold();
    EXPECT_TRUE(w.inv("Set RA home"));
    EXPECT_EQ(0, v.c.violations + w.c.violations);
}

TEST(UiFlowsTest, SetHomeAllRowConfirmAndLock)
{
    Ui t;  // Turkish text
    t.m.state = MountState::Idle;
    t.tick();
    toggleLang(t);
    adjust(t);
    options(t, 2);
    EXPECT_TRUE(t.inv("Tumunu eve ayarla"));
    t.click();
    EXPECT_TRUE(t.drew("Tumunu eve ayarla?"));

    Ui u;  // tracking: locked
    u.tick();
    adjust(u);
    options(u, 2);
    EXPECT_TRUE(u.inv("Set home all"));
    u.actions();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError));
    EXPECT_TRUE(u.drew("Stop the mount first"));
    EXPECT_FALSE(u.drew("Set home all?"));

    Ui v;  // idle: confirm, then SetHomeAll (and not SetHome)
    v.m.state = MountState::Idle;
    v.tick();
    adjust(v);
    options(v, 2);
    v.click();
    EXPECT_TRUE(v.drew("Set home all?"));
    v.actions();
    v.click();
    const auto a = v.actions();
    EXPECT_TRUE(Ui::has(a, Kind::SetHomeAll));
    EXPECT_FALSE(Ui::has(a, Kind::SetHome));
    EXPECT_TRUE(v.drew("OPTIONS"));  // back in Axes on the options cell
    EXPECT_FALSE(v.drew("Set home all?"));

    Ui w;  // the confirm's long press goes back to the options
    w.m.state = MountState::Idle;
    w.tick();
    adjust(w);
    options(w, 2);
    w.click();
    w.actions();
    w.hold();
    EXPECT_TRUE(w.inv("Set home all"));
    EXPECT_FALSE(Ui::has(w.actions(), Kind::SetHomeAll));

    Ui x;  // the lock again at the click
    x.m.state = MountState::Idle;
    x.tick();
    adjust(x);
    options(x, 2);
    x.click();
    x.state(MountState::Tracking);
    x.actions();
    x.click(600);  // past the click ignore after a state change
    const auto b = x.actions();
    EXPECT_TRUE(Ui::has(b, Kind::BeepError));
    EXPECT_FALSE(Ui::has(b, Kind::SetHomeAll));
    EXPECT_TRUE(x.inv("Set home all"));
    EXPECT_EQ(0, t.c.violations + u.c.violations + v.c.violations + w.c.violations + x.c.violations);
}

TEST(UiFlowsTest, SetHomeAxisConfirmStillSetsTheAxis)
{
    Ui u;  // opened after a Set home all was cancelled: still the axis question
    u.m.state = MountState::Idle;
    u.tick();
    adjust(u);
    options(u, 2);
    u.click();
    u.hold();
    u.turn(-1);
    u.click();
    EXPECT_TRUE(u.drew("Set RA home?"));
    u.actions();
    u.click();
    const auto a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::SetHome));
    EXPECT_FALSE(Ui::has(a, Kind::SetHomeAll));
}

TEST(UiFlowsTest, GoHomeAllowedFromTracking)
{
    for (MountState s : {MountState::Tracking, MountState::Idle})
    {
        Ui u;
        u.m.state = s;
        u.tick();
        adjust(u);
        options(u, 3);
        u.actions();
        u.click();
        EXPECT_TRUE(Ui::has(u.actions(), Kind::GoHome));
    }
}

TEST(UiFlowsTest, AdjustWorksWithoutDateTime)
{
    Ui u;
    u.m.dateSet = u.m.timeSet = false;
    u.m.state = MountState::Idle;
    u.tick();
    u.click();  // alert -> date editor
    u.hold();  // menu
    u.turn(2);
    u.click();
    EXPECT_TRUE(u.drew("ADJUST"));
    moveOn(u);
    u.actions();
    u.turn(1);
    EXPECT_TRUE(Ui::has(u.actions(), Kind::MoveAngle));
    u.tick(400);  // the step move latch has expired
    options(u, 1);
    u.click();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::SetHome));
}

TEST(UiFlowsTest, AdjustShowsTheStepAsAnAngle)  // v0.20: the sizes are angles (Focus mm), the position stays in steps
{
    Ui u;
    u.m.hasFocus = true;
    u.m.stepsPerDeg[0] = 1000.0f;
    u.m.axisPos[0] = 12345;
    u.m.axisPos[3] = -77;
    u.tick();
    adjust(u);
    EXPECT_TRUE(contains(u, "Step 2'"));
    EXPECT_TRUE(contains(u, "12345"));
    cursorTo(u, 2);  // Focus
    EXPECT_TRUE(u.inv("FOCUS"));
    EXPECT_TRUE(contains(u, "-77"));
    EXPECT_TRUE(contains(u, "Step 1 mm"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, TurningWhileMovingOnlyWorksOnAdjust)
{
    Ui u;  // menu: turning does nothing while moving
    u.tick();
    u.click();
    u.state(MountState::Slewing);
    u.turn(1);
    EXPECT_TRUE(u.inv("STOP"));
    Ui v;  // Adjust, Move: turning continues a step move
    v.tick();
    adjustMove(v);
    v.state(MountState::Slewing);
    v.actions();
    v.turn(1);
    EXPECT_TRUE(Ui::has(v.actions(), Kind::MoveAngle));
    Ui w;  // but not while homing
    w.tick();
    adjustMove(w);
    w.state(MountState::Homing);
    w.actions();
    w.turn(1);
    EXPECT_FALSE(Ui::has(w.actions(), Kind::MoveAngle));
}

TEST(UiFlowsTest, AdjustClickRightAfterAMoveIsNotIgnored)
{
    Ui u;
    u.tick();
    adjust(u);
    u.state(MountState::Slewing);
    u.state(MountState::Tracking);  // the step move ended
    u.click(100);
    EXPECT_TRUE(invLine(u, "Step"));  // an Axes click, not ignored
}

TEST(UiFlowsTest, StepMoveEndDoesNotShowArrived)
{
    Ui u;
    u.tick();
    adjust(u);
    u.state(MountState::Slewing);
    u.actions();
    u.state(MountState::Tracking);
    EXPECT_FALSE(u.drew("ARRIVED"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::Beep));
}

TEST(UiFlowsTest, AdjustIgnoresKnobAcceleration)
{
    Ui u;
    u.tick();
    adjustMove(u);  // RA, step 2'
    u.actions();
    u.t += 10;
    u.ui.onTurn(2, u.t, true);  // fast detents: exactly detents * step
    u.tick();
    bool f = false;
    UiAction a = get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(240, a.a);

    Ui e;  // an editor still accelerates
    e.m.targetRaSeconds = 10 * 3600;
    e.tick();
    menu(e, 1);
    EXPECT_TRUE(e.inv("10"));
    e.t += 10;
    e.ui.onTurn(1, e.t, true);
    e.tick();
    EXPECT_TRUE(e.inv("15"));
}

TEST(UiFlowsTest, ClickRightAfterStepMoveIsStop)
{
    Ui u;
    u.tick();
    adjustMove(u);
    u.actions();
    u.t += 10;
    u.ui.onTurn(1, u.t);  // turn and click land in the same tick
    u.ui.onClick(u.t);
    u.tick();
    const auto v = u.actions();
    EXPECT_TRUE(Ui::has(v, Kind::MoveAngle));
    EXPECT_TRUE(Ui::has(v, Kind::Stop));
    EXPECT_TRUE(u.drew("STOPPED"));
}

TEST(UiFlowsTest, LoadFallsBackToDefaultsPerField)
{
    UiSettings d;
    uint8_t b[UiSettings::kStoreBytes];
    memset(b, 0xFF, sizeof b);  // a read that failed after the marker: MinAlt 0xFF is -1, inside its range
    b[0] = UiSettings::kStoreMarker;
    UiSettings s;
    s.set(SettingId::Language, 1);  // not the defaults before loading: load must reset them
    ASSERT_TRUE(s.load(b));
    EXPECT_EQ(d.get(SettingId::Language), s.get(SettingId::Language));
    EXPECT_EQ(d.get(SettingId::Beep), s.get(SettingId::Beep));
    // The adapter zeroes the whole block when the read failed: marker gone, everything default.
    UiSettings t;
    t.set(SettingId::MinAlt, 5);
    memset(b, 0, sizeof b);
    EXPECT_FALSE(t.load(b));
    EXPECT_EQ(d.get(SettingId::MinAlt), t.get(SettingId::MinAlt));
}

TEST(UiFlowsTest, FactoryResetReloadReturnsDefaults)
{
    Ui u;
    UiSettings s;
    s.set(SettingId::Language, 1);
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    u.ui.loadSettings(b);
    EXPECT_EQ(1, u.ui.settings().get(SettingId::Language));
    memset(b, 0, sizeof b);  // :XFR cleared the store
    EXPECT_EQ(0, u.ui.loadSettings(b));
    EXPECT_EQ(0, u.ui.settings().get(SettingId::Language));
}

TEST(UiFlowsTest, SettingsStoreLatchWritesOnChangeOnly)
{
    core::SettingsStoreLatch l;
    UiSettings s;
    uint8_t b[UiSettings::kStoreBytes];
    s.save(b);
    EXPECT_FALSE(l.observe(b));  // boot: records, never writes
    EXPECT_FALSE(l.observe(b));
    s.set(SettingId::Beep, 0);
    s.save(b);
    EXPECT_TRUE(l.observe(b));  // a change writes once
    EXPECT_FALSE(l.observe(b));
    s.set(SettingId::Beep, 1);
    s.save(b);
    l.reset();  // after :XFR: the next pass records without writing
    EXPECT_FALSE(l.observe(b));
    EXPECT_FALSE(l.observe(b));
    s.set(SettingId::Beep, 0);
    s.save(b);
    EXPECT_TRUE(l.observe(b));
}

TEST(UiFlowsTest, StaleIrisStatusStaysExpired)
{
    core::NetStatus n{};
    n.seen = true;
    n.atMs = 1000;
    core::expireNet(n, 1000 + core::kNoIrisMs - 1);
    EXPECT_TRUE(n.seen);
    core::expireNet(n, 1000 + core::kNoIrisMs);
    EXPECT_FALSE(n.seen);
    core::expireNet(n, 1000 + 0x80000000u + 10);  // ~24.8 days later: must not come back
    EXPECT_FALSE(n.seen);
    n.seen = true;  // a new :XNM stamps atMs again
    n.atMs = 2000;
    core::expireNet(n, 1500);  // atMs slightly ahead of now (stamped after the tick began)
    EXPECT_TRUE(n.seen);
}

// ---------------- Adjust: Options stop, Axis row, per-axis home ----------------

namespace {

struct AxisCase
{
    int id;
    const char *name;
    const char *trName;
    const char *home;
    const char *homeQ;
    const char *homeTr;
    const char *homeQTr;
};

const AxisCase kAxisCases[] = {{0, "RA", "RA", "Set RA home", "Set RA home?", "RA evini ayarla", "RA evini ayarla?"},
                               {1, "DEC", "DEC", "Set DEC home", "Set DEC home?", "DEC evini ayarla", "DEC evini ayarla?"},
                               {2, "AZ", "AZ", "Set AZ home", "Set AZ home?", "AZ evini ayarla", "AZ evini ayarla?"},
                               {4, "ALT", "ALT", "Set ALT home", "Set ALT home?", "ALT evini ayarla", "ALT evini ayarla?"},
                               {3, "FOCUS", "ODAK", "Set FOCUS home", "Set FOCUS home?", "ODAK evini ayarla", "ODAK evini ayarla?"}};

// An idle UI with every axis fitted.
void idleAllAxes(Ui &u)
{
    u.m.hasAz = u.m.hasAlt = u.m.hasFocus = true;
    u.m.state = MountState::Idle;
    u.tick();
}

}  // namespace

// Hold: Axes (on an axis or on the options cell) is the main menu; Step and Move go back to Axes first.
TEST(UiFlowsTest, AdjustLongPressByState)
{
    for (int stop = 0; stop < 4; ++stop)  // RA, DEC, AZ, the options cell
    {
        Ui u;
        u.m.hasAz = true;
        u.tick();
        adjust(u);
        cursorTo(u, stop);
        EXPECT_EQ(stop == 3, u.drew("OPTIONS")) << stop;
        u.hold();
        EXPECT_TRUE(u.drew("MENU")) << stop;
        EXPECT_TRUE(u.inv("Stop tracking")) << stop;  // opens at row 0
        EXPECT_FALSE(u.drew("Set home all")) << stop;
    }
    Ui v;
    v.tick();
    adjust(v);
    v.click();  // Step
    v.hold();
    EXPECT_TRUE(v.inv("RA"));  // Axes, not the menu
    EXPECT_FALSE(v.drew("MENU"));
    moveOn(v, 1);  // Move on DEC
    v.hold();
    EXPECT_TRUE(v.inv("DEC"));
    EXPECT_FALSE(v.drew("MENU"));
    v.hold();
    EXPECT_TRUE(v.drew("MENU"));
}

// The table of m33: turn, click, hold and footer in each state.
TEST(UiFlowsTest, AdjustStatesTurnClickHoldAndFooter)
{
    Ui u;
    u.m.hasAz = true;
    u.tick();
    adjust(u);
    // Axes: the footer, the strip's cell inverted, the Pos and Step lines plain, a turn walks (no motor).
    EXPECT_TRUE(u.drew("click:pick hold:menu"));
    EXPECT_TRUE(u.inv("RA"));
    EXPECT_FALSE(invLine(u, "Pos") || invLine(u, "Step"));
    u.actions();
    u.turn(1);
    EXPECT_TRUE(u.inv("DEC"));
    EXPECT_TRUE(u.actions().empty());
    // click: Step. The Step line inverted, the strip plain, the footer; a turn sets the size, no MoveAngle.
    u.click();
    EXPECT_TRUE(u.drew("click:move hold:axes"));
    EXPECT_TRUE(invLine(u, "Step 2'"));
    EXPECT_FALSE(u.inv("DEC"));
    EXPECT_TRUE(u.drew("DEC"));  // the header's axis
    u.actions();
    u.turn(1);
    EXPECT_TRUE(invLine(u, "Step 10'"));
    u.turn(-2);
    EXPECT_TRUE(invLine(u, "Step 30\""));
    u.turn(-9);
    EXPECT_TRUE(invLine(u, "Step 5\""));  // stops at the start of the list
    u.turn(9);
    EXPECT_TRUE(invLine(u, "Step 10" + std::string(kDeg)));  // and at its end
    EXPECT_TRUE(u.actions().empty());
    u.turn(-9);
    // click: Move. The Pos line inverted; a turn moves by one size per detent.
    u.click();
    EXPECT_TRUE(u.drew("click:step hold:axes"));
    EXPECT_TRUE(invLine(u, "Pos"));
    EXPECT_FALSE(invLine(u, "Step"));
    u.actions();
    u.turn(1);
    bool f;
    const UiAction a = get(u, Kind::MoveAngle, f);
    ASSERT_TRUE(f);
    EXPECT_EQ(5, a.a);
    EXPECT_EQ(1, a.b);
    u.tick(400);
    // click: back to Step (the size is kept); hold: Axes, on the axis.
    u.click();
    EXPECT_TRUE(invLine(u, "Step 5\""));
    u.click();
    u.hold();
    EXPECT_TRUE(u.drew("click:pick hold:menu"));
    EXPECT_TRUE(u.inv("DEC"));
    // The options cell opens the options on the axis last selected, whatever the cursor passed.
    u.turn(9);
    EXPECT_TRUE(u.drew("OPTIONS"));
    u.click();
    EXPECT_TRUE(u.inv("Axis: DEC"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, AdjustStatesInTurkish)
{
    Ui t;
    t.tick();
    toggleLang(t);
    adjust(t);
    EXPECT_TRUE(t.drew("tikla:sec tut:menu"));
    t.turn(9);
    EXPECT_TRUE(t.drew("SECENEKLER"));
    EXPECT_TRUE(t.drew("Evi ayarla"));
    t.turn(-1);
    t.click();
    EXPECT_TRUE(t.drew("tikla:git tut:eksen"));
    t.click();
    EXPECT_TRUE(t.drew("tikla:adim tut:eksen"));
    EXPECT_EQ(0, t.c.violations);
}

TEST(UiFlowsTest, OptionsRowsAndNoMainMenuRow)
{
    Ui u;
    idleAllAxes(u);
    adjust(u);
    openOptions(u);
    EXPECT_TRUE(u.inv("Axis: RA"));
    const char *rows[] = {"Set RA home", "Set home all", "Go home", "Back"};
    for (const char *r : rows)
    {
        u.turn(1);
        EXPECT_TRUE(contains(u, r)) << r;
    }
    EXPECT_FALSE(contains(u, "Step"));
    EXPECT_TRUE(u.inv("Back"));
    EXPECT_FALSE(u.drew("Main menu"));
    u.turn(5);
    EXPECT_TRUE(u.inv("Back"));  // clamped: Back is the last row
    Ui t;
    t.tick();
    toggleLang(t);
    adjust(t);
    openOptions(t);
    EXPECT_TRUE(t.inv("Eksen: RA"));
    t.turn(9);
    EXPECT_TRUE(t.inv("Geri"));
    EXPECT_FALSE(t.drew("Ana menu"));
}

TEST(UiFlowsTest, AxisRowStartsOnLastSelectedAxisAndCyclesFittedAxes)
{
    Ui u;  // nothing selected since boot: RA, wherever the cursor was
    u.m.hasAz = true;
    u.tick();
    adjust(u);
    u.turn(1);  // the cursor on DEC, not selected
    openOptions(u);
    EXPECT_TRUE(u.drew("Axis: RA"));
    u.click();
    EXPECT_TRUE(u.drew("Axis: DEC"));
    u.click();
    EXPECT_TRUE(u.drew("Axis: AZ"));
    u.click();  // wraps over the fitted axes only: no ALT, FOCUS or Options
    EXPECT_TRUE(u.drew("Axis: RA"));

    Ui w;  // the axis selected by a click in Axes (Step), not the cursor
    w.m.hasAz = true;
    w.tick();
    adjust(w);
    cursorTo(w, 1);
    w.click();  // DEC selected
    w.hold();
    w.turn(1);  // the cursor on AZ, not selected
    openOptions(w);
    EXPECT_TRUE(w.drew("Axis: DEC"));
    w.click();  // the Axis row selects AZ: the page opens on it
    w.hold();
    EXPECT_TRUE(w.drew("OPTIONS"));
    w.hold();  // menu
    w.hold();  // status
    menu(w, 2);
    EXPECT_TRUE(w.inv("AZ"));
}

TEST(UiFlowsTest, HomeRowFollowsTheAxisRow)
{
    for (const AxisCase &k : kAxisCases)
        for (int lang = 0; lang < 2; ++lang)
        {
            Ui u;
            idleAllAxes(u);
            if (lang)
                toggleLang(u);
            adjust(u);
            openOptions(u);
            const std::string axisRow = std::string(lang ? "Eksen: " : "Axis: ") + (lang ? k.trName : k.name);
            for (int i = 0; i < 6 && !u.drew(axisRow.c_str()); ++i)
                u.click();
            ASSERT_TRUE(u.drew(axisRow.c_str())) << k.name;
            u.turn(1);
            EXPECT_TRUE(u.inv(lang ? k.homeTr : k.home)) << k.name;
            EXPECT_EQ(0, u.c.violations) << k.name;
            u.click();  // confirm
            EXPECT_TRUE(u.drew(lang ? k.homeQTr : k.homeQ)) << k.name;
            EXPECT_EQ(0, u.c.violations) << k.name;
            u.actions();
            u.click();
            bool f;
            const UiAction a = get(u, Kind::SetHome, f);
            ASSERT_TRUE(f) << k.name;
            EXPECT_EQ(k.id, a.b) << k.name;
            EXPECT_TRUE(u.drew(lang ? "HAREKET" : "ADJUST")) << k.name;  // Axes, on the options cell
            EXPECT_TRUE(u.drew(lang ? "SECENEKLER" : "OPTIONS")) << k.name;
            u.tick(2100);
            u.hold();  // the menu
            u.hold();  // status
            menu(u, 2);  // reopened on the Axis row's axis
            EXPECT_TRUE(u.inv(lang ? k.trName : k.name)) << k.name;
        }
}

TEST(UiFlowsTest, HomeAllConfirmReturnsToAxesOnTheOptionsCell)
{
    Ui u;
    idleAllAxes(u);
    adjust(u);
    openOptions(u);
    u.click();  // Axis: DEC
    u.turn(2);
    EXPECT_TRUE(u.inv("Set home all"));
    u.click();
    EXPECT_TRUE(u.drew("Set home all?"));
    u.actions();
    u.click();
    const auto a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::SetHomeAll));
    EXPECT_FALSE(Ui::has(a, Kind::SetHome));
    EXPECT_TRUE(u.drew("OPTIONS"));
    EXPECT_TRUE(u.drew("HOME SET"));
    EXPECT_FALSE(contains(u, "Pos"));
    EXPECT_EQ(0, u.c.violations);
    u.tick(2100);
    EXPECT_FALSE(u.drew("HOME SET"));
    EXPECT_TRUE(u.drew("click:pick hold:menu"));
    u.turn(-1);  // the cell is a cursor position like any other: back onto the last axis
    EXPECT_TRUE(u.inv("FOCUS"));
    Ui t;
    idleAllAxes(t);
    toggleLang(t);
    adjust(t);
    openOptions(t);
    t.turn(2);
    t.click();
    EXPECT_TRUE(t.drew("Tumunu eve ayarla?"));
}

TEST(UiFlowsTest, HomeRowsLockedUnlessIdleAndRecheckedAtTheClick)
{
    for (int row : {1, 2})
    {
        Ui u;  // tracking: locked
        u.tick();
        adjust(u);
        openOptions(u);
        u.turn(static_cast<int8_t>(row));
        u.actions();
        u.click();
        EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError)) << row;
        EXPECT_TRUE(u.drew("Stop the mount first")) << row;

        Ui x;  // idle at the row, tracking at the confirm's click: back to the options
        x.m.state = MountState::Idle;
        x.tick();
        adjust(x);
        openOptions(x);
        x.turn(static_cast<int8_t>(row));
        x.click();
        x.state(MountState::Tracking);
        x.actions();
        x.click(600);
        const auto b = x.actions();
        EXPECT_TRUE(Ui::has(b, Kind::BeepError)) << row;
        EXPECT_FALSE(Ui::has(b, Kind::SetHome) || Ui::has(b, Kind::SetHomeAll)) << row;
        EXPECT_TRUE(contains(x, "Axis: RA")) << row;  // the options list
        EXPECT_FALSE(contains(x, "Pos")) << row;
    }
}

TEST(UiFlowsTest, LeavingOptionsLandsInAxesOnTheOptionsCell)
{
    for (int how = 0; how < 3; ++how)  // long press, Back row, home confirm
    {
        Ui u;
        idleAllAxes(u);
        adjust(u);
        openOptions(u);
        clicks(u, 2);  // Axis: AZ
        if (how == 0)
            u.hold();
        else if (how == 1)
        {
            u.turn(9);
            u.click();
        }
        else
        {
            u.turn(1);
            u.click();
            u.click();
        }
        EXPECT_TRUE(u.drew("OPTIONS")) << how;
        EXPECT_EQ(how == 2, u.drew("HOME SET")) << how;  // Set home says so in the footer bar for 2 s
        u.tick(2100);
        EXPECT_TRUE(u.drew("click:pick hold:menu")) << how;
        EXPECT_FALSE(contains(u, "Pos")) << how;
        u.actions();
        u.tick(400);
        u.turn(1);  // a turn moves nothing in Axes
        u.turn(-1);  // back onto the last axis
        EXPECT_FALSE(Ui::has(u.actions(), Kind::MoveAngle)) << how;
        u.turn(-9);
        u.turn(2);
        EXPECT_TRUE(u.inv("AZ")) << how;
        u.click();
        u.click();
        u.actions();
        u.turn(1);  // the next turn in Move moves AZ
        bool f;
        const UiAction a = get(u, Kind::MoveAngle, f);
        ASSERT_TRUE(f) << how;
        EXPECT_EQ(2, a.b) << how;
    }
    for (int row : {3})  // Go home still goes to Status
    {
        Ui u;
        idleAllAxes(u);
        adjust(u);
        openOptions(u);
        u.turn(static_cast<int8_t>(row));
        u.click();
        EXPECT_FALSE(contains(u, "Pos")) << row;
        EXPECT_TRUE(contains(u, "LST")) << row;  // Status
    }
    Ui v;  // a long press on the confirm returns to the options
    idleAllAxes(v);
    adjust(v);
    openOptions(v);
    v.turn(1);
    v.click();
    v.hold();
    EXPECT_TRUE(v.inv("Set RA home"));
}

// ---------------- Settings > Drivers ----------------

namespace {

// Status -> Settings -> Drivers page.
void drivers(Ui &u)
{
    menu(u, 4);
    u.turn(6);
    u.click();
}

const char *const kWordsEn[15] = {"--",   "none", "test",   "No UART",  "OK",       "No data",  "Hot",     "Open A",
                                  "Open B", "Open A+B", "Reset", "Drv err", "Overtemp", "Short A", "Short B"};
const char *const kWordsTr[15] = {"--",   "yok", "test",   "UART yok", "Tamam",    "Veri yok", "Sicak",   "Acik A",
                                  "Acik B", "Acik A+B", "Reset", "Surucu hata", "Asiri isi", "Kisa A", "Kisa B"};

}  // namespace

TEST(UiFlowsTest, DriversRowOpensThePageWithFourAxes)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    drivers(u);
    EXPECT_TRUE(u.drew("DRIVERS"));
    EXPECT_TRUE(u.inv(row("RA", "--").c_str()));
    EXPECT_TRUE(u.drew(row("DEC", "--").c_str()));
    EXPECT_TRUE(u.drew(row("AZ", "--").c_str()));
    EXPECT_TRUE(u.drew(row("ALT", "--").c_str()));
    EXPECT_FALSE(starts(u, "FOCUS"));
    EXPECT_TRUE(u.drew("click: check"));  // nothing to show for an unchecked axis
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, DriversPageShowsEveryResultWordInBothLanguages)
{
    for (int tr = 0; tr < 2; ++tr)
    {
        Ui u;
        u.m.state = MountState::Idle;
        u.tick();
        if (tr)
            toggleLang(u);
        drivers(u);
        for (int h = 0; h < 15; ++h)
        {
            for (int a = 0; a < 5; ++a)
                u.m.drvHealth[a] = static_cast<uint8_t>(h);
            u.tick(10);
            const char *w = tr ? kWordsTr[h] : kWordsEn[h];
            EXPECT_TRUE(u.drew(row("RA", w).c_str())) << w;
            EXPECT_TRUE(u.drew(row("ALT", w).c_str())) << w;
            EXPECT_EQ(0, u.c.violations) << w;
        }
        EXPECT_TRUE(u.drew(tr ? "SURUCULER" : "DRIVERS"));
    }
}

TEST(UiFlowsTest, DriversKnobSelectsAnAxisAndTheFooterShowsItsOpenLoadCounts)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.drvHealth[1] = 4;  // DEC Ok
    u.m.drvN[1] = 60, u.m.drvOlaN[1] = 12, u.m.drvOlbN[1] = 0;
    u.m.drvGstat[1] = 1;
    u.m.drvHealth[4] = 7;
    u.m.drvN[4] = 58, u.m.drvOlaN[4] = 58, u.m.drvOlbN[4] = 3;
    u.m.drvGstat[4] = 0;
    u.tick();
    drivers(u);
    EXPECT_TRUE(u.drew("click: check"));  // RA: Unknown
    u.turn(1);
    EXPECT_TRUE(u.inv(row("DEC", "OK").c_str()));
    EXPECT_TRUE(u.drew("A 20% B 0% n60 G1"));
    u.turn(2);  // ALT, axis id 4
    EXPECT_TRUE(u.inv(row("ALT", "Open A").c_str()));
    EXPECT_TRUE(u.drew("A 100% B 5% n58 G0"));
    u.turn(-10);
    EXPECT_TRUE(u.inv(row("RA", "--").c_str()));
}

TEST(UiFlowsTest, DriversClickStartsTheCheck)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    drivers(u);
    u.actions();
    u.click();
    const auto a = u.acts();
    UiAction k{};
    EXPECT_TRUE(Ui::find(a, Kind::DriverCheck, k));
    EXPECT_FALSE(Ui::find(a, Kind::Stop, k));
}

TEST(UiFlowsTest, DriversCheckIsLockedWhileTrackingOrParked)
{
    for (MountState s : {MountState::Tracking, MountState::Parked})
    {
        Ui u;
        u.m.state = s;
        u.tick();
        drivers(u);
        u.actions();
        u.click(600);
        EXPECT_TRUE(u.drew("Stop the mount first"));
        UiAction k{};
        EXPECT_FALSE(Ui::find(u.acts(), Kind::DriverCheck, k));
        EXPECT_TRUE(u.drew("DRIVERS"));  // stays on the page
    }
}

// A boot driver fault must not lock the page: the silent driver then reads No UART there.
TEST(UiFlowsTest, DriversCheckRunsWithADriverFault)
{
    for (uint8_t code : {1, 2, 3})
    {
        Ui u;
        u.m.state = MountState::Idle;
        u.m.faultCode = code;
        u.tick();
        u.click();  // the fault page
        drivers(u);
        u.actions();
        u.click();
        UiAction k{};
        EXPECT_TRUE(Ui::find(u.acts(), Kind::DriverCheck, k)) << int(code);
    }
}

TEST(UiFlowsTest, DriversCheckIsLockedByAMountFault)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.faultCode = 4;
    u.tick();
    u.click();  // the fault page
    drivers(u);
    u.actions();
    u.click();
    EXPECT_TRUE(u.drew("MOUNT FAULT"));
    UiAction k{};
    EXPECT_FALSE(Ui::find(u.acts(), Kind::DriverCheck, k));
}

TEST(UiFlowsTest, DriversClickDuringACheckWithADriverFaultIsTheStop)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.faultCode = 1;
    u.tick();
    u.click();  // the fault page
    drivers(u);
    u.state(MountState::Jogging);  // the adapter reports a running check as Jogging
    u.actions();
    u.click();
    const auto a = u.acts();
    UiAction k{};
    EXPECT_TRUE(Ui::find(a, Kind::Stop, k));
    EXPECT_FALSE(Ui::find(a, Kind::DriverCheck, k));
}

TEST(UiFlowsTest, DriversClickWhileMovingIsTheNormalStop)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    drivers(u);
    u.state(MountState::Jogging);  // also what the adapter reports for a running check
    u.m.drvHealth[1] = 2;  // Testing
    u.tick(10);
    EXPECT_TRUE(u.drew(row("DEC", "test").c_str()));  // the row shows the axis under test
    EXPECT_EQ(0, u.c.violations);
    u.actions();
    u.click();
    const auto a = u.acts();
    UiAction k{};
    EXPECT_TRUE(Ui::find(a, Kind::Stop, k));
    EXPECT_FALSE(Ui::find(a, Kind::DriverCheck, k));
}

TEST(UiFlowsTest, DriversLongPressGoesBackToItsRow)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    drivers(u);
    u.turn(2);
    u.hold();
    EXPECT_TRUE(u.drew("SETTINGS"));
    EXPECT_TRUE(u.inv("Drivers"));
    u.click();  // opens at the top again
    EXPECT_TRUE(u.inv(row("RA", "--").c_str()));
}

TEST(UiFlowsTest, DriversFooterFitsAnyCount)
{
    struct Case
    {
        uint16_t n, a, b;
        uint8_t g;
        const char *text;
    };
    const Case cases[] = {
        {412, 412, 412, 7, "A 100% B 100% n412 G7"},
        {65535, 65535, 65534, 0xF, "A 100% B 99% n999 Gf"},  // never 100 unless all, the count capped
        {65535, 1, 0, 1, "A 1% B 0% n999 G1"},               // never 0 for a flagged one
        {0, 0, 0, 2, "A - B - n0 G2"},                       // no valid sample
    };
    for (const Case &k : cases)
    {
        Ui u;
        u.m.state = MountState::Idle;
        u.m.drvHealth[0] = 4;
        u.m.drvN[0] = k.n, u.m.drvOlaN[0] = k.a, u.m.drvOlbN[0] = k.b;
        u.m.drvGstat[0] = k.g;
        u.tick();
        drivers(u);
        EXPECT_TRUE(u.drew(k.text)) << k.text;
        EXPECT_LE(std::strlen(k.text), 21u);
        EXPECT_EQ(0, u.c.violations) << k.text;
    }
}

// ---------------- Settings > Drivers: the load check (m20) ----------------

namespace {

// A finished load check of both axes at home, 15 V; means in SG counts x10.
void loadDone(Ui &u, uint16_t raF, uint16_t raR, uint16_t decF = 700, uint16_t decR = 700)
{
    const uint16_t seq = static_cast<uint16_t>(u.m.load.seq + 1);
    u.m.load = core::LoadRun();
    u.m.load.state = core::LoadState::Done;
    u.m.load.seq = seq;
    u.m.load.legs = 0xF;
    u.m.load.mean[0] = raF, u.m.load.mean[1] = raR, u.m.load.mean[2] = decF, u.m.load.mean[3] = decR;
    u.m.load.at = core::loadStart(true, 0, 0, 41, true);
    u.m.load.at.supply = 15;
    u.tick(10);
}

// Drivers, then the Load check row's page.
void loadPage(Ui &u)
{
    drivers(u);
    u.turn(4);
    u.click();
}

}  // namespace

TEST(UiFlowsTest, DriversPageEndsWithTheLoadCheckRows)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    drivers(u);
    u.turn(4);
    EXPECT_TRUE(u.inv("Load check"));
    EXPECT_TRUE(u.drew("experimental"));
    u.turn(10);  // clamps on the last row
    EXPECT_TRUE(u.inv("Save as baseline"));
    EXPECT_FALSE(u.drew("click: save"));  // nothing to save yet
    loadDone(u, 1220, 1220);
    EXPECT_TRUE(u.drew("click: save"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LoadCheckStartsFromIdleAndTracking)
{
    for (MountState s : {MountState::Idle, MountState::Tracking})
    {
        Ui u;
        u.m.state = s;
        u.tick();
        loadPage(u);
        EXPECT_TRUE(u.drew("LOAD CHECK"));
        EXPECT_TRUE(u.drew("RA + DEC"));
        EXPECT_TRUE(u.drew("experimental"));
        EXPECT_TRUE(u.drew("click: check"));
        u.actions();  // opening the page started nothing
        u.click(600);
        const auto a = u.acts();
        UiAction k{};
        ASSERT_TRUE(Ui::find(a, Kind::LoadCheck, k));
        EXPECT_EQ(3, k.a);
        EXPECT_FALSE(Ui::find(a, Kind::Stop, k));
        EXPECT_EQ(0, u.c.violations);
    }
}

TEST(UiFlowsTest, LoadCheckRunningShowsTheAxisAndAClickStops)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    loadPage(u);
    u.m.load.state = core::LoadState::Ra;
    u.state(MountState::Jogging);  // the adapter reports a running check as Jogging
    EXPECT_TRUE(u.drew("RA test"));
    EXPECT_TRUE(u.inv("click: STOP"));
    u.m.load.state = core::LoadState::Dec;
    u.tick(10);
    EXPECT_TRUE(u.drew("DEC test"));
    u.actions();
    u.click(600);
    const auto a = u.acts();
    UiAction k{};
    EXPECT_TRUE(Ui::find(a, Kind::Stop, k));
    EXPECT_FALSE(Ui::find(a, Kind::LoadCheck, k));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LoadResultPagesShowTheVerdictPercentOrCounts)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    loadPage(u);
    loadDone(u, 1220, 1220);
    EXPECT_TRUE(u.drew("no baseline"));
    EXPECT_TRUE(u.drew(row("Load +", "122").c_str()));
    ASSERT_TRUE(u.ui.saveLoadBaseline());
    u.tick(10);
    EXPECT_TRUE(u.drew("normal"));
    EXPECT_TRUE(u.drew(row("Load -", "0%").c_str()));
    EXPECT_FALSE(u.drew("run again, check belt"));
    loadDone(u, 900, 1220);
    EXPECT_TRUE(u.drew("high load"));
    EXPECT_TRUE(u.drew(row("Load +", "+26%").c_str()));
    EXPECT_TRUE(u.drew("run again, check belt"));
    loadDone(u, 1220, 1600);
    EXPECT_TRUE(u.drew("low load"));
    EXPECT_TRUE(u.drew(row("Load -", "-31%").c_str()));
    EXPECT_TRUE(u.drew("run again, check belt"));
    loadDone(u, 90, 1220);
    EXPECT_TRUE(u.drew("near stall"));
    EXPECT_TRUE(u.drew(row("Load +", "9").c_str()));
    loadDone(u, 65535, 65535);  // the widest values
    EXPECT_TRUE(u.drew(row("Load +", "-999%").c_str()));
    u.turn(1);  // DEC
    EXPECT_TRUE(u.drew("DEC"));
    EXPECT_TRUE(u.drew(row("Load +", "0%").c_str()));
    u.turn(-1);
    u.m.load.at.supply = 24;
    u.tick(10);
    EXPECT_TRUE(u.drew("other supply"));
    EXPECT_TRUE(u.drew(row("Load +", "6554").c_str()));
    u.m.load.at.atHome = false;
    u.tick(10);
    EXPECT_TRUE(u.drew("profile only"));
    EXPECT_FALSE(u.drew("balanced"));
    u.m.load.at.pose[0] = true;
    u.tick(10);
    EXPECT_TRUE(u.drew("balanced"));
    u.m.load.mean[0] = 1000, u.m.load.mean[1] = 700;
    u.tick(10);
    EXPECT_TRUE(u.drew("- lifts heavy side"));
    u.m.load.mean[0] = 700, u.m.load.mean[1] = 1000;
    u.tick(10);
    EXPECT_TRUE(u.drew("+ lifts heavy side"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LoadCheckSaysWhyARunWasCancelled)
{
    const struct
    {
        char why;
        const char *text;
    } cases[] = {{'s', "stopped"}, {'m', "other motion"}, {'t', "timed out"}, {'l', "at a limit"}, {'f', "driver / no data"}};
    for (const auto &k : cases)
    {
        Ui u;
        u.m.state = MountState::Idle;
        u.tick();
        loadPage(u);
        loadDone(u, 1220, 1220);
        u.m.load.state = core::LoadState::Cancelled;
        u.m.load.why = k.why;
        u.m.load.legs = 0x3;  // RA only
        u.tick(10);
        EXPECT_TRUE(u.drew(k.text)) << k.why;
        EXPECT_TRUE(u.drew(row("Load +", "122").c_str()));
        u.turn(1);
        EXPECT_TRUE(u.drew("--"));
        EXPECT_TRUE(u.drew(k.text)) << k.why;
        EXPECT_EQ(0, u.c.violations) << k.why;
    }
}

TEST(UiFlowsTest, LoadCheckRefusedOrFaultedSaysSo)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    loadPage(u);
    u.ui.loadRefused(u.t);
    u.tick(10);
    EXPECT_TRUE(u.drew("Check refused"));

    u.m.faultCode = 2;
    u.tick(10);
    u.click(600);  // the fault page
    loadPage(u);
    u.actions();
    u.click(600);
    EXPECT_TRUE(u.drew("DEC DRIVER FAULT"));
    UiAction k{};
    EXPECT_FALSE(Ui::find(u.acts(), Kind::LoadCheck, k));
}

TEST(UiFlowsTest, LoadSaveAsksFirstAndRefusesWithNothingToSave)
{
    Ui u;
    u.m.state = MountState::Tracking;
    u.tick();
    drivers(u);
    u.turn(5);
    u.actions();
    u.click(600);
    EXPECT_TRUE(u.drew("Nothing to save"));
    EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError));
    EXPECT_TRUE(u.drew("DRIVERS"));

    loadDone(u, 1220, 1216);
    u.click(2500);
    EXPECT_TRUE(u.drew("Save baseline?"));
    u.hold();  // no
    EXPECT_TRUE(u.inv("Save as baseline"));
    EXPECT_EQ(0, u.ui.settings().get(core::SettingId::RaLoadF));

    u.click(600);
    u.click(600);  // yes
    EXPECT_TRUE(u.drew("Baseline saved"));
    EXPECT_TRUE(u.drew("DRIVERS"));
    EXPECT_EQ(122, u.ui.settings().get(core::SettingId::RaLoadF));

    u.click(2500);  // the run turns unsaveable while the question stands
    u.m.load.at.atHome = false;
    u.click(600);
    EXPECT_TRUE(u.drew("Nothing to save"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LoadSaveRefusesARunThatEndedWhileTheQuestionStood)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    drivers(u);
    loadDone(u, 1220, 1216);
    u.turn(5);
    u.click(600);
    EXPECT_TRUE(u.drew("Save baseline?"));
    loadDone(u, 900, 900);  // the phone's run
    u.actions();
    u.click(600);
    EXPECT_TRUE(u.drew("Newer check run"));
    EXPECT_TRUE(u.drew("LOAD CHECK"));
    EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError));
    EXPECT_EQ(0, u.ui.settings().get(core::SettingId::RaLoadF));
    u.hold();
    u.click(2500);  // asked about this one now
    u.click(600);
    EXPECT_EQ(90, u.ui.settings().get(core::SettingId::RaLoadF));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, LoadSaveIsLockedForARunFromBeforeAFactoryReset)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    loadDone(u, 1220, 1216);
    const uint8_t blank[core::UiSettings::kStoreBytes] = {};
    u.ui.loadSettings(blank);  // :XFR
    u.tick(10);
    drivers(u);
    u.turn(5);
    EXPECT_FALSE(u.drew("click: save"));
    u.click(600);
    EXPECT_TRUE(u.drew("Nothing to save"));
}

TEST(UiFlowsTest, LoadCheckLongPressGoesBackToItsRow)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    loadPage(u);
    u.hold();
    EXPECT_TRUE(u.drew("DRIVERS"));
    EXPECT_TRUE(u.inv("Load check"));
}

// ---------------- Iris's focus motor ----------------

TEST(UiFlowsTest, FocusMotionAloneClickStopsOnlyTheFocus)
{
    for (MountState s : {MountState::Tracking, MountState::Idle})
    {
        Ui u;
        u.m.state = s;
        u.m.focusMoving = true;
        u.tick();
        EXPECT_TRUE(u.inv("click: STOP"));  // the STOP bar: a click stops what moves
        u.actions();
        u.click();
        auto a = u.actions();
        EXPECT_TRUE(Ui::has(a, Kind::StopFocus));
        EXPECT_TRUE(Ui::has(a, Kind::BeepLong));
        EXPECT_FALSE(Ui::has(a, Kind::Stop));  // tracking goes on
        u.hold();
        a = u.actions();
        EXPECT_TRUE(Ui::has(a, Kind::StopFocus));
        EXPECT_FALSE(Ui::has(a, Kind::Stop));
    }
}

TEST(UiFlowsTest, MountMotionWithFocusMotionClickStopsAll)
{
    for (MountState s : {MountState::Slewing, MountState::Jogging, MountState::Homing})
    {
        Ui u;
        u.m.state = s;
        u.m.focusMoving = true;
        u.tick();
        u.actions();
        u.click();
        const auto a = u.actions();
        EXPECT_TRUE(Ui::has(a, Kind::Stop));  // the adapter's Stop stops the focus too
        EXPECT_FALSE(Ui::has(a, Kind::StopFocus));
    }
}

TEST(UiFlowsTest, FocusStepThenClickStopsOnlyTheFocus)
{
    Ui u;
    u.m.hasFocus = true;
    u.tick();
    adjust(u);
    moveOn(u, 2);  // RA, DEC, Focus
    EXPECT_TRUE(u.drew("FOCUS"));
    u.actions();
    u.turn(1);
    bool f;
    const UiAction m = get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
    EXPECT_EQ(3, m.b);
    u.click();  // before the snapshot shows the move
    auto a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::StopFocus));
    EXPECT_FALSE(Ui::has(a, Kind::Stop));
    EXPECT_TRUE(invLine(u, "Pos"));  // still on Adjust, in Move on Focus
    u.turn(1);  // another step follows
    get(u, Kind::MoveAngle, f);
    EXPECT_TRUE(f);
}

TEST(UiFlowsTest, FocusMotionKeepsSupplyAndArrival)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.focusMoving = true;
    u.tick();
    EXPECT_TRUE(u.ui.applySetting(SettingId::Supply, 1));  // not refused as "while moving"
    Ui v;
    v.m.state = MountState::Slewing;
    v.tick();
    v.m.focusMoving = true;
    v.state(MountState::Tracking);
    EXPECT_TRUE(v.drew("ARRIVED"));
}

// v0.20: Adjust options' Go home waits for home on every counted axis (no clock, no site). Set home itself is never locked
// by the setup (idle only, as before).
TEST(UiFlowsTest, AdjustOptionsSetupLocks)
{
    Ui u;
    idleAllAxes(u);
    adjust(u);  // opened while ready: with the site or home missing a status click follows the bar
    u.m.siteSet = false;
    u.m.homeSet = 0x1F & ~0x10;  // ALT home missing
    u.tick(10);
    options(u, 3);  // Go home
    u.actions();
    u.click(1000);
    auto a = u.actions();
    EXPECT_TRUE(Ui::has(a, Kind::BeepError));
    EXPECT_FALSE(Ui::has(a, Kind::GoHome));
    EXPECT_TRUE(u.inv("Set home first"));
    u.m.homeSet = 0x1F;  // home on every axis, still no site: Go home runs
    u.tick(2001);
    u.click(1000);
    EXPECT_TRUE(Ui::has(u.actions(), Kind::GoHome));

    Ui s;
    idleAllAxes(s);
    adjust(s);
    s.m.homeSet = 0x0F;  // ALT missing
    s.tick(10);
    options(s, 1);  // Set <AXIS> home: idle is all it needs
    s.actions();
    s.click(1000);
    EXPECT_FALSE(Ui::has(s.actions(), Kind::BeepError));
    EXPECT_EQ(0, u.c.violations + s.c.violations);
}

// v0.20: Point's GO and SYNC check the setup lock again at the click (as rowLock does when Point opens): readiness lost
// while the coordinates were typed (Iris's unhomed focus appearing) refuses with the lock's message.
TEST(UiFlowsTest, PointConfirmRechecksTheSetupLock)
{
    for (bool sync : {false, true})
    {
        Ui u;
        u.tick();
        gotoConfirm(u);
        if (sync)
            u.turn(1);
        u.tick(700);
        u.actions();
        u.m.hasFocus = true;  // Iris's focus appears, its home not set
        u.m.homeSet = 0x17;
        u.click();
        auto a = u.actions();
        EXPECT_TRUE(Ui::has(a, Kind::BeepError)) << sync;
        EXPECT_FALSE(Ui::has(a, Kind::Goto)) << sync;
        EXPECT_FALSE(Ui::has(a, Kind::Sync)) << sync;
        EXPECT_TRUE(u.inv("Set home first")) << sync;
        EXPECT_TRUE(u.drew("CONFIRM")) << sync;  // still on the confirm screen
        u.m.homeSet = 0x1F;
        u.tick(2001);
        u.click();
        EXPECT_TRUE(Ui::has(u.actions(), sync ? Kind::Sync : Kind::Goto)) << sync;
        EXPECT_EQ(0, u.c.violations) << sync;
    }
}

// ---------------- v0.20: six-row menu, setup bars, the options cell, Focus with Iris ----------------

namespace {

// x of the first text `s` drawn on row y (-1: none).
int xAt(const Ui &u, const char *s, int y)
{
    for (const auto &x : u.c.texts)
        if (x.s == s && x.y == y)
            return x.x;
    return -1;
}

// Home missing on RA: a status click opens Adjust (the SET HOME bar), a long press there is the menu.
void menuWithoutHome(Ui &u)
{
    u.m.state = MountState::Idle;
    u.m.homeSet = 0x1E;
    u.tick();
    u.click();
    u.hold();
}

}  // namespace

TEST(UiFlowsTest, MainMenuSixRowsScrollsToStatus)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    u.click();
    const char *rows[] = {"Track here", "Point", "Adjust", "Go home", "Settings"};  // five in view
    int prev = -1;
    for (const char *r : rows)
    {
        int y = -1;
        for (const auto &x : u.c.texts)
            if (x.s == r)
                y = x.y;
        EXPECT_GT(y, prev) << r;
        prev = y;
    }
    EXPECT_FALSE(u.drew("Status"));
    EXPECT_FALSE(u.drew("Back"));
    u.turn(9);  // clamped: Status is the last row, scrolled into view
    EXPECT_TRUE(u.inv("Status"));
    EXPECT_FALSE(u.drew("Track here"));
    EXPECT_EQ(0, u.c.violations);
    u.actions();
    u.click();  // back to the status screen, nothing sent
    EXPECT_TRUE(u.drew("click: menu"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::GoHome));

    Ui t;  // Turkish: Durum
    t.tick();
    toggleLang(t);
    t.click();
    t.turn(9);
    EXPECT_TRUE(t.inv("Durum"));
    EXPECT_EQ(0, t.c.violations);
}

TEST(UiFlowsTest, MenuHomeRowReadsSetHomeThenGoHome)
{
    Ui u;
    menuWithoutHome(u);
    EXPECT_TRUE(u.drew("MENU"));
    EXPECT_TRUE(u.drew("Set home"));
    EXPECT_FALSE(u.drew("Go home"));
    EXPECT_TRUE(u.inv(row("Track here", "(home)").c_str()));
    EXPECT_TRUE(u.drew(row("Point", "(home)").c_str()));
    u.turn(3);
    u.actions();
    u.click();  // Set home: the Adjust axis screen, no motion
    EXPECT_TRUE(u.drew("ADJUST"));
    EXPECT_TRUE(u.inv("RA"));
    const auto a = u.actions();
    EXPECT_FALSE(Ui::has(a, Kind::GoHome));
    EXPECT_FALSE(Ui::has(a, Kind::BeepError));

    for (MountState s : {MountState::Idle, MountState::Tracking})  // home ready: Go home, from idle or tracking
    {
        Ui v;
        v.m.state = s;
        v.tick();
        v.click();
        v.turn(3);
        EXPECT_TRUE(v.inv("Go home"));
        v.actions();
        v.click();
        EXPECT_TRUE(Ui::has(v.actions(), Kind::GoHome));
        EXPECT_TRUE(contains(v, "LST"));  // the status screen
    }

    Ui w;  // no clock: Go home does not wait for it
    w.m.state = MountState::Idle;
    w.tick();
    w.click();
    w.m.dateSet = w.m.timeSet = false;
    w.tick(10);
    w.turn(3);
    w.actions();
    w.click(600);
    EXPECT_TRUE(Ui::has(w.actions(), Kind::GoHome));

    Ui f;  // a fault locks it like the other motion rows
    f.m.state = MountState::Idle;
    f.tick();
    f.click();
    f.m.faultCode = 4;
    f.tick(10);
    f.click();  // fault page ok
    f.click();  // menu
    f.turn(3);
    f.actions();
    f.click(1000);
    const auto b = f.actions();
    EXPECT_TRUE(Ui::has(b, Kind::BeepError));
    EXPECT_FALSE(Ui::has(b, Kind::GoHome));
    EXPECT_TRUE(f.inv("MOUNT FAULT"));
    EXPECT_EQ(0, u.c.violations + w.c.violations + f.c.violations);
}

TEST(UiFlowsTest, MenuWhileMovingKeepsStopAndScrolls)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    u.click();
    u.turn(5);
    u.state(MountState::Slewing, 1000);  // the cursor goes to row 0 (STOP), four rows over the STOP bar
    EXPECT_TRUE(u.inv("STOP"));
    EXPECT_TRUE(u.inv("click: STOP"));
    EXPECT_TRUE(u.drew("Go home"));
    EXPECT_FALSE(u.drew("Settings"));
    EXPECT_EQ(0, u.c.violations);
    u.actions();
    u.click();
    EXPECT_TRUE(Ui::has(u.actions(), Kind::Stop));
}

TEST(UiFlowsTest, MenuHomeRowFlipIgnoresTheClick)  // the phone sets home under the cursor: a Set home click must not go home
{
    Ui u;
    menuWithoutHome(u);
    u.turn(3);
    u.actions();
    u.m.homeSet = 0x1F;
    u.click(100);
    EXPECT_TRUE(u.actions().empty());
    EXPECT_TRUE(u.inv("Go home"));
    u.click(600);
    EXPECT_TRUE(Ui::has(u.actions(), Kind::GoHome));
}

TEST(UiFlowsTest, LockedRowsTagWhatIsMissing)
{
    struct Case
    {
        bool time, site;
        uint8_t home;
        const char *tag, *msg;
    };
    const Case cases[] = {{false, false, 0, "(time)", "Set date+time first"},
                          {true, false, 0, "(site)", "Set the site first"},
                          {true, true, 0x1D, "(home)", "Set home first"}};
    for (const Case &k : cases)
    {
        Ui u;
        u.m.state = MountState::Idle;
        u.tick();
        u.click();  // the menu, opened while ready
        u.m.timeSet = k.time;
        u.m.siteSet = k.site;
        u.m.homeSet = k.home ? k.home : u.m.homeSet;
        u.tick(10);
        EXPECT_TRUE(u.inv(row("Track here", k.tag).c_str())) << k.tag;
        EXPECT_TRUE(u.drew(row("Point", k.tag).c_str())) << k.tag;
        u.actions();
        u.click(600);
        EXPECT_TRUE(Ui::has(u.actions(), Kind::BeepError)) << k.tag;
        EXPECT_TRUE(u.inv(k.msg)) << k.tag;
        EXPECT_EQ(0, u.c.violations) << k.tag;
    }
}

TEST(UiFlowsTest, StatusBarsComeInOrder)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.dateSet = u.m.timeSet = u.m.siteSet = false;
    u.m.homeSet = 0;
    u.tick();
    EXPECT_TRUE(u.inv("SET DATE & TIME"));
    u.m.dateSet = u.m.timeSet = true;
    u.tick(10);
    EXPECT_TRUE(u.inv("SET SITE"));
    EXPECT_TRUE(u.drew("!"));
    u.m.siteSet = true;
    u.tick(10);
    EXPECT_TRUE(u.inv("SET HOME"));
    u.m.faultCode = 4;  // a fault comes first
    u.tick(10);
    u.click();  // the fault page: ok
    EXPECT_TRUE(u.inv("MOUNT FAULT"));
    u.m.faultCode = 0;
    u.m.rebooted = true;  // and an unplanned reset with the clock lost
    u.m.dateSet = u.m.timeSet = false;
    u.tick(10);
    u.hold();  // the rebooted page: back to the status screen
    EXPECT_TRUE(u.inv("REBOOTED - SET TIME"));
    u.m.rebooted = false;
    u.m.dateSet = u.m.timeSet = true;
    u.m.homeSet = 0x1F;
    u.tick(10);
    EXPECT_FALSE(u.drew("SET HOME"));
    EXPECT_TRUE(u.drew("click: menu"));
    EXPECT_EQ(0, u.c.violations);

    Ui s;  // the saver shows the same slot
    s.m.state = MountState::Idle;
    s.m.siteSet = false;
    s.tick();
    s.tick(120000);
    EXPECT_TRUE(s.drew("turn to wake"));
    EXPECT_TRUE(s.inv("SET SITE"));
    s.m.siteSet = true;
    s.m.homeSet = 0;
    s.tick(10);
    EXPECT_TRUE(s.inv("SET HOME"));
    EXPECT_EQ(0, s.c.violations);
}

TEST(UiFlowsTest, SetSiteBarConfirmsTheStoredSiteInTwoClicks)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.siteSet = false;
    u.tick();
    u.actions();
    u.click();  // the latitude editor on the stored value, on its last group
    EXPECT_TRUE(u.drew("SETUP LAT"));
    EXPECT_TRUE(u.inv("N"));
    EXPECT_TRUE(u.drew("north / south"));
    EXPECT_TRUE(u.drew("click:next hold:back"));
    u.click();
    EXPECT_TRUE(u.drew("SETUP LON"));
    EXPECT_TRUE(u.inv("E"));
    EXPECT_TRUE(u.drew("click: save"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetLatitude));  // applied together at the end
    u.click();
    const auto a = u.acts();
    UiAction lat{}, lon{};
    ASSERT_TRUE(Ui::find(a, Kind::SetLatitude, lat));
    ASSERT_TRUE(Ui::find(a, Kind::SetLongitude, lon));
    EXPECT_EQ(41 * 3600 + 60, lat.a);
    EXPECT_EQ(28 * 3600 + 58 * 60, lon.a);
    EXPECT_TRUE(contains(u, "LST"));  // back on the status screen
    EXPECT_EQ(0, u.c.violations);

    Ui v;  // hold walks back: longitude's groups, the latitude's last group, its groups, then the menu (as Date's)
    v.m.state = MountState::Idle;
    v.m.siteSet = false;
    v.tick();
    v.click();
    v.click();
    for (int i = 0; i < 3; ++i)
        v.hold();
    EXPECT_TRUE(v.drew("SETUP LAT"));
    EXPECT_TRUE(v.inv("N"));
    for (int i = 0; i < 3; ++i)
        v.hold();
    EXPECT_TRUE(v.drew("MENU"));  // the menu stays reachable without confirming the site
    EXPECT_FALSE(Ui::has(v.actions(), Kind::SetLatitude));
    v.turn(4);
    v.click();
    EXPECT_TRUE(v.drew("SETTINGS"));
}

// B2: on a board that never stored a site (the 45N/100E default loaded, siteDefault) the bar opens both editors on their
// first group, so two clicks never confirm the default: every group is walked, as a Setup edit.
TEST(UiFlowsTest, SetSiteBarWalksEveryGroupOfANeverStoredSite)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.siteSet = false;
    u.m.siteDefault = true;
    u.tick();
    u.actions();
    u.click();  // the latitude editor, its first group
    EXPECT_TRUE(u.drew("SETUP LAT"));
    EXPECT_FALSE(u.inv("N"));
    u.click();
    u.click();
    EXPECT_TRUE(u.drew("SETUP LAT"));  // two clicks in: still the latitude
    EXPECT_TRUE(u.inv("N"));           // its last group now
    u.click();
    EXPECT_TRUE(u.drew("SETUP LON"));  // the longitude, its first group too
    EXPECT_FALSE(u.inv("E"));
    u.click();
    u.click();
    EXPECT_TRUE(u.inv("E"));
    EXPECT_FALSE(Ui::has(u.actions(), Kind::SetLatitude));
    u.click();
    const auto a = u.acts();
    UiAction lat{}, lon{};
    EXPECT_TRUE(Ui::find(a, Kind::SetLatitude, lat));
    EXPECT_TRUE(Ui::find(a, Kind::SetLongitude, lon));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, SetHomeBarOpensAdjust)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.m.homeSet = 0x02;  // RA missing
    u.tick();
    EXPECT_TRUE(u.inv("SET HOME"));
    u.click();
    EXPECT_TRUE(u.drew("ADJUST"));
    EXPECT_TRUE(u.drew("click:pick hold:menu"));
    EXPECT_EQ(0, u.c.violations);
}

TEST(UiFlowsTest, SaverWakesToStatus)
{
    for (int how = 0; how < 3; ++how)  // click, turn, hold
    {
        Ui u;
        u.tick();
        menu(u, 4);  // Settings
        EXPECT_TRUE(u.drew("SETTINGS"));
        u.tick(120000);
        EXPECT_TRUE(u.drew("turn to wake"));
        u.actions();
        if (how == 0)
            u.click();
        else if (how == 1)
            u.turn(1);
        else
            u.hold();
        EXPECT_TRUE(u.drew("click: menu")) << how;  // the status screen, not Settings
        EXPECT_FALSE(u.drew("SETTINGS")) << how;
        EXPECT_TRUE(u.actions().empty()) << how;  // the first input only wakes
    }
}

// B2: a saver that motion ends (an LX200 GoTo, a phone jog) leaves to the status screen too, never back to the screen it
// covered.
TEST(UiFlowsTest, SaverEndedByMotionShowsStatus)
{
    Ui u;
    u.tick();
    menu(u, 4);  // Settings
    EXPECT_TRUE(u.drew("SETTINGS"));
    u.tick(120000);
    EXPECT_TRUE(u.drew("turn to wake"));
    u.state(MountState::Slewing);
    EXPECT_FALSE(u.drew("turn to wake"));
    EXPECT_FALSE(u.drew("SETTINGS"));
    EXPECT_TRUE(contains(u, "LST") || contains(u, "> "));  // the status screen's third line (the target while slewing)
    u.state(MountState::Tracking);  // no input for 2 minutes: the saver is back at once, its wake goes to status anyway
    EXPECT_TRUE(u.drew("turn to wake"));
}

TEST(UiFlowsTest, AdjustStripEndsWithTheOptionsCell)
{
    Ui u;
    idleAllAxes(u);
    adjust(u);
    EXPECT_EQ(2, xAt(u, "RA", 33));  // 4 px gaps
    EXPECT_EQ(18, xAt(u, "DEC", 33));
    EXPECT_EQ(40, xAt(u, "AZ", 33));
    EXPECT_EQ(56, xAt(u, "ALT", 33));
    EXPECT_EQ(78, xAt(u, "FOCUS", 33));
    EXPECT_TRUE(u.drew("click:pick hold:menu"));
    u.turn(5);  // DEC, AZ, ALT, FOCUS, then the cell
    EXPECT_TRUE(u.drew("OPTIONS"));
    EXPECT_TRUE(u.drew("click:pick hold:menu"));
    EXPECT_FALSE(u.drew("Step"));  // what the options hold, as plain text
    EXPECT_TRUE(u.drew("Set home"));
    EXPECT_TRUE(u.drew("Go home"));
    EXPECT_EQ(2, xAt(u, "RA", 33));  // the strip stays on its line, no axis selected
    EXPECT_FALSE(u.inv("RA") || u.inv("FOCUS"));
    EXPECT_FALSE(contains(u, "Pos"));
    EXPECT_EQ(0, u.c.violations);
    u.hold();  // hold stays the menu
    EXPECT_TRUE(u.drew("MENU"));
    u.turn(2);
    u.click();  // Adjust again (on the axis last selected: RA)
    EXPECT_TRUE(u.inv("RA"));
    u.turn(9);
    u.click();  // the cell opens the options
    EXPECT_TRUE(u.inv("Axis: RA"));

    Ui t;  // Turkish
    t.m.hasFocus = true;
    t.tick();
    toggleLang(t);
    adjust(t);
    EXPECT_TRUE(t.drew("tikla:sec tut:menu"));
    t.turn(3);
    EXPECT_TRUE(t.drew("SECENEKLER"));
    EXPECT_TRUE(t.drew("Evi ayarla"));
    EXPECT_EQ(0, t.c.violations);
}

TEST(UiFlowsTest, OptionsHaveNoSyncOnTarget)
{
    Ui u;
    idleAllAxes(u);
    adjust(u);
    openOptions(u);
    const char *rows[] = {"Set RA home", "Set home all", "Go home", "Back"};
    for (const char *r : rows)
    {
        u.turn(1);
        EXPECT_TRUE(contains(u, r)) << r;
    }
    EXPECT_FALSE(contains(u, "Sync"));
    u.turn(-3);  // Set RA home
    u.click();
    EXPECT_TRUE(u.drew("Set RA home?"));
}

TEST(UiFlowsTest, FocusShowsOnlyWithIris)
{
    Ui u;
    u.m.state = MountState::Idle;
    u.tick();
    adjust(u);
    EXPECT_FALSE(u.drew("FOCUS"));
    u.m.hasFocus = true;  // Iris reports its focus
    u.tick(10);
    EXPECT_TRUE(u.drew("FOCUS"));
    // Focus lost in each state (the cursor, Step, Move): Axes on the options cell, a turn moves nothing.
    for (int st = 0; st < 3; ++st)
    {
        u.m.hasFocus = true;
        u.tick(10);
        u.hold(2100);
        u.hold();
        u.hold();
        menu(u, 2);
        cursorTo(u, 2);
        EXPECT_TRUE(u.inv("FOCUS"));
        for (int i = 0; i < st; ++i)
            u.click();
        u.tick(400);
        u.m.hasFocus = false;  // Iris goes quiet
        u.tick(10);
        EXPECT_FALSE(u.drew("FOCUS")) << st;
        EXPECT_TRUE(u.drew("OPTIONS")) << st;  // on the cell: a turn moves nothing
        EXPECT_TRUE(u.drew("click:pick hold:menu")) << st;
        u.actions();
        u.turn(1);
        u.turn(-1);
        EXPECT_FALSE(Ui::has(u.actions(), Kind::MoveAngle)) << st;
        u.turn(1);
        u.click();
        EXPECT_TRUE(u.drew("Axis: RA")) << st;
        u.turn(1);
        EXPECT_TRUE(u.inv("Set RA home")) << st;
    }

    Ui v;  // the Set FOCUS home question goes back to the options when Focus goes
    v.m.state = MountState::Idle;
    v.m.hasFocus = true;
    v.tick();
    adjust(v);
    moveOn(v, 2);
    v.turn(1);
    openOptions(v);
    v.turn(1);
    v.click();
    EXPECT_TRUE(v.drew("Set FOCUS home?"));
    v.m.hasFocus = false;
    v.tick(10);
    v.actions();
    EXPECT_TRUE(v.drew("Axis: RA"));
    v.click(600);
    EXPECT_FALSE(Ui::has(v.actions(), Kind::SetHome));
}
