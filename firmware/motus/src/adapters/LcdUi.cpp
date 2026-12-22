#ifdef ARDUINO
    #include "../../Configuration.hpp"
#endif

#if USE_LCD_UI == 1

    #include <string.h>
    #include "LcdUi.hpp"
    #include "Knob.hpp"
    #include "U8g2Canvas.hpp"
    #include "UiMountAdapter.hpp"
    #include "EPROMStore.hpp"
    #include "LoaderLink.hpp"
    // Every LCD language; only the tables named by OAC_LCD_LANG1 / OAC_LCD_LANG2 are referenced, so only they are linked.
    #include "core/ui/lang/de.hpp"
    #include "core/ui/lang/en.hpp"
    #include "core/ui/lang/es.hpp"
    #include "core/ui/lang/fr.hpp"
    #include "core/ui/lang/tr.hpp"

extern Mount mount;

namespace
{
constexpr uint32_t kIdleFrameGapMs = 250;
constexpr uint32_t kSlewFrameGapMs = 500;
constexpr uint32_t kInputFrameGapMs = 30;  // knob input: redraw as soon as the frame is ready

U8g2Canvas canvas;
core::UiController ui(canvas);
Knob knob;
UiMountAdapter adapter(mount);
bool framePending    = false;
bool inputPending    = false;
uint32_t lastFrameMs = 0;
core::SettingsStoreLatch settingsLatch;  // the block last stored (or seen at boot)
core::NetStatus net{};
static_assert(core::UiSettings::kStoreBytes <= EEPROMStore::UI_SETTINGS_BYTES, "LCD Settings block outgrew its EEPROM slot");
}  // namespace

namespace
{
// OAC_LCD_LANG1 / OAC_LCD_LANG2 name a table of core::lang (en, tr, fr, de, es); LANG2 none = one language.
struct NoLang
{
};
constexpr NoLang none{};
constexpr const core::LangTable *lcdTable(const core::LangTable &t)
{
    return &t;
}
constexpr const core::LangTable *lcdTable(NoLang)
{
    return nullptr;
}
constexpr bool isLang(const core::LangTable &)
{
    return true;
}
constexpr bool isLang(NoLang)
{
    return false;
}
namespace langs
{
using namespace core::lang;
using ::none;
static_assert(isLang(OAC_LCD_LANG1), "OAC_LCD_LANG1 must name a language (en, tr, fr, de, es)");
// In the Language row's order: LANG1 and LANG2 keep slots 0 and 1 (a stored Language value survives an update from a
// two-language build); official images link all five (Configuration_adv.hpp defaults). LANG2 none keeps a
// one-language build (LANG3..5 are ignored then).
constexpr bool kMore = isLang(OAC_LCD_LANG2);
constexpr const core::LangTable *kTables[core::kMaxLcdLangs] = {lcdTable(OAC_LCD_LANG1), lcdTable(OAC_LCD_LANG2),
                                                                kMore ? lcdTable(OAC_LCD_LANG3) : nullptr,
                                                                kMore ? lcdTable(OAC_LCD_LANG4) : nullptr,
                                                                kMore ? lcdTable(OAC_LCD_LANG5) : nullptr};
}  // namespace langs

// The board's name on the boot splash and Settings > System.
    #if BOARD == BOARD_STM32_MKS_ROBIN_E3
constexpr const char *kBoardName = "MKS Robin E3";
    #elif BOARD == BOARD_STM32_BTT_SKR_MINI_E3_V2
constexpr const char *kBoardName = "SKR Mini E3 V2";
    #elif BOARD == BOARD_STM32_BTT_SKR_MINI_E3_V1_2
constexpr const char *kBoardName = "SKR Mini E3 V1.2";
    #elif BOARD == BOARD_STM32_MKS_ROBIN_NANO_V3
constexpr const char *kBoardName = "MKS Robin Nano V3";
    #else
constexpr const char *kBoardName = "OAC board";
    #endif

// The Motors rows' defaults (and the AZ/ALT current ceiling) are this board's compile-time values, so a board at
// defaults never writes anything new to its drivers.
void setMotorRowDefaults()
{
    const core::MotorConfig d = Mount::motorDefaults();
    for (uint8_t m = 0; m < core::kMotors; ++m)
    {
        const uint8_t base = static_cast<uint8_t>(static_cast<uint8_t>(core::kMotorFirst[m]) + (core::kMotorRows[m] == 7 ? 1 : 0));
        const core::MotorAxisConfig &c = d.m[m];
        auto row = [&](uint8_t k) { return static_cast<core::SettingId>(base + k); };
        core::setRowDefault(row(0), c.currentMa, c.currentMa);  // never past the configured current (the motor's rating)
        core::setRowDefault(row(1), c.holdPct, 100);
        core::setRowDefault(row(2), c.spread ? 1 : 0, 1);
        core::setRowDefault(row(3), 0, 1);
        core::setRowDefault(row(4), c.speed, 2 * c.speed);
        core::setRowDefault(row(5), c.accel, 2 * c.accel);
    }
    core::setRowDefault(core::SettingId::RaSteps, static_cast<int>(lroundf(RA_STEPS_PER_DEGREE * 10.0f)), 9999);
    core::setRowDefault(core::SettingId::DecSteps, static_cast<int>(lroundf(DEC_STEPS_PER_DEGREE)), 9999);
    // Backlash rows: the table's own default is 0, so only a configured non-zero value is put in (Configuration_adv.hpp).
    #if RA_BACKLASH_DEFAULT != 0
    core::setRowDefault(core::SettingId::RaBacklash, RA_BACKLASH_DEFAULT, 2000);
    #endif
    #if DEC_BACKLASH_DEFAULT != 0
    core::setRowDefault(core::SettingId::DecBacklash, DEC_BACKLASH_DEFAULT, 2000);
    #endif
    #if AZ_BACKLASH_DEFAULT != 0
    core::setRowDefault(core::SettingId::AzBacklash, AZ_BACKLASH_DEFAULT, 9999);
    #endif
    #if ALT_BACKLASH_DEFAULT != 0
    core::setRowDefault(core::SettingId::AltBacklash, ALT_BACKLASH_DEFAULT, 9999);
    #endif
    // The user's setup rows: this build's values are the first-boot defaults (docs/configuration.md).
    core::setRowDefault(core::SettingId::RaLimitL, static_cast<int>(lroundf(RA_LIMIT_LEFT * 100.0f)), 900);
    core::setRowDefault(core::SettingId::RaLimitR, static_cast<int>(lroundf(RA_LIMIT_RIGHT * 100.0f)), 900);
    core::setRowDefault(core::SettingId::RaTrackLimit, static_cast<int>(lroundf(RA_TRACKING_LIMIT * 100.0f)), 900);
    // The ring end can only go down from the configured mechanics (as the motor currents): a longer one needs a rebuild.
    core::setRowDefault(core::SettingId::RaPhysLimit, static_cast<int>(lroundf(RA_PHYSICAL_LIMIT * 100.0f)),
                        static_cast<int>(lroundf(RA_PHYSICAL_LIMIT * 100.0f)));
    core::setRowDefault(core::SettingId::DecLimitUp, static_cast<int>(lroundf(DEC_LIMIT_UP)), 180);
    core::setRowDefault(core::SettingId::DecLimitDown, static_cast<int>(lroundf(DEC_LIMIT_DOWN)), 180);
    core::setRowDefault(core::SettingId::TrackOnBoot, TRACK_ON_BOOT == 1 ? 1 : 0, 1);
    core::setRowDefault(core::SettingId::KnobInvert, ENCODER_INVERT ? 1 : 0, 1);
}

// The setup rows that live in the mount's runtime variables, copied there each pass (plain stores, outside the stepper
// interrupt): the RA limits, in hours, the GoTo window and the tracking limit clamped to the ring's end, and the AZ/ALT
// limits in degrees.
void applySetupRows()
{
    const core::UiSettings &s = ui.settings();
    mount.setAzAltLimits(s.get(core::SettingId::AzLimit), s.get(core::SettingId::AltLimit));
    const core::RaLimits r    = core::clampRaLimits(s.get(core::SettingId::RaLimitL), s.get(core::SettingId::RaLimitR),
                                                 s.get(core::SettingId::RaTrackLimit), s.get(core::SettingId::RaPhysLimit));
    mount.setRaLimits(r.left / 100.0f, r.right / 100.0f, r.tracking / 100.0f, r.physical / 100.0f);
    knob.setInvert(s.get(core::SettingId::KnobInvert) != 0);
}

// Loads the stored Settings block into the UI; a failed read means defaults. Returns the supply volts to apply, 0 = none.
// An older layout is written back once in the current one (the only boot-time write; 0xA6 -> 0xA7 adds the row count).
int loadStoredSettings()
{
    uint8_t block[core::UiSettings::kStoreBytes];
    if (!EEPROMStore::getUiSettings(block, sizeof block))
        memset(block, 0, sizeof block);  // no marker: all defaults
    const int volts = ui.loadSettings(block);
    if (core::UiSettings::needsMigration(block))
    {
        ui.settings().save(block);
        EEPROMStore::storeUiSettings(block, sizeof block);
    }
    return volts;
}
}  // namespace

void lcdUiSetup()
{
    core::setLcdLanguages(langs::kTables, core::kMaxLcdLangs);  // before the stored block loads (the Language row's range)
    #if defined(ARDUINO_ARCH_STM32)
    ui.setFirmware(oacFirmwareVersion(), kBoardName, oacFirmwareOfficial());
    #endif
    canvas.begin();
    knob.begin();
    adapter.begin();
    setMotorRowDefaults();
    const int volts = loadStoredSettings();
    if (volts != 0)
        mount.applySupplyVoltage(static_cast<uint8_t>(volts));  // the stored voltage wins over SUPPLY_VOLTAGE
    applySetupRows();
}

void lcdUiReloadSettings()
{
    loadStoredSettings();       // after :XFR the store is blank: defaults apply
    adapter.reloadSite();       // and the site is the default again
    settingsLatch.reset();      // the next pass records the block (and the mirrored supply) without writing
}

void lcdUiUpdate()
{
    const uint32_t now = millis();
    knob.update(now, ui);
    inputPending |= knob.takeInput();

    core::MountSnapshot snap{};
    adapter.fill(snap);
    core::expireNet(net, now);
    snap.net = net;
    framePending |= ui.tick(now, snap);

    core::UiAction a;
    while (ui.popAction(a))
    {
        using Kind = core::UiAction::Kind;
        if (a.kind == Kind::Beep || a.kind == Kind::BeepError || a.kind == Kind::BeepLong)  // not a range: later kinds are mount actions
            knob.beep(a.kind);
        else
        {
            if (a.kind == Kind::JoinNet || a.kind == Kind::SetChannel)  // orders for Iris, handed over by :XNC
            {
                if (a.kind == Kind::JoinNet)
                    core::netJoin(net, static_cast<uint8_t>(a.a), now);
                else
                    core::netPickChannel(net, static_cast<uint8_t>(a.a), now);
                continue;
            }
            // The Adjust page's move, as :XCM: refused past the RA ring ends or the AZ/ALT software limit (azlim, altlim):
            // the error beep, nothing moves, and the footer says why.
            if (a.kind == Kind::MoveAngle)
            {
                if (!adapter.lcdMoveAngle(a.b, a.a))
                {
                    knob.beep(Kind::BeepError);
                    if (a.b != 3)  // RA ring end, AZ/ALT limit: "Past the limit" (a stale Iris focus: the beep only)
                        ui.moveRefused(now);
                }
                continue;
            }
            if (!adapter.apply(a))  // a GoTo past the RA ring end (as a refused Adjust move), or a refused load check
            {
                knob.beep(Kind::BeepError);
                if (a.kind == Kind::LoadCheck)
                    ui.loadRefused(now);
                else
                    ui.gotoRefused(now);
            }
        }
    }

    // The Motors rows reach the drivers here (loop context, like every TMC UART write): the mount writes only what
    // differs from what it applied, per motor and only while that motor stands still. After :XFR the defaults apply.
    mount.applyMotorConfig(core::motorConfigOf(ui.settings()));
    applySetupRows();

    // Settings are stored on change only: the first pass just records them (a boot writes only an old layout, once).
    uint8_t block[core::UiSettings::kStoreBytes];
    ui.settings().save(block);
    if (settingsLatch.observe(block))
        EEPROMStore::storeUiSettings(block, sizeof block);

    const bool slewing = snap.state == core::MountState::Slewing || snap.state == core::MountState::Parking
                         || snap.state == core::MountState::Homing;
    if (framePending && now - lastFrameMs >= (inputPending ? kInputFrameGapMs : (slewing ? kSlewFrameGapMs : kIdleFrameGapMs)))
    {
        canvas.flush();
        framePending = false;
        inputPending = false;
        lastFrameMs  = millis();
    }
    if (!framePending)
        inputPending = false;  // input that changed nothing must not speed up a later status redraw
}

core::NetStatus &lcdUiNet()
{
    return net;
}

uint8_t lcdUiOwnWifi()
{
    return static_cast<uint8_t>(ui.settings().get(core::SettingId::OwnWifi));
}

namespace
{
char body[127];  // the last :XU / :XC body: at most 126 characters, so body + '#' fits MeadeResponse (127 + NUL)

// Fresh, not the last tick's: a :XU or :MS right after :CM or :SC must see it.
core::MountSnapshot freshSnapshot()
{
    core::MountSnapshot snap{};
    adapter.fill(snap);
    core::expireNet(net, millis());
    snap.net = net;
    return snap;
}
}  // namespace

const char *lcdUiState()
{
    const core::MountSnapshot snap = freshSnapshot();
    int32_t ra = 0, dec = 0;
    bool have = ui.lastTarget(ra, dec);
    if (snap.hasTarget)  // slewing to it now (the UI latches it at its next tick)
    {
        have = true;
        ra   = snap.targetRaSeconds;
        dec  = snap.targetDecArcSec;
    }
    core::formatUiState(body, sizeof body, snap, have, ra, dec, ui.belowMinAlt());
    return body;
}

const char *lcdUiSettingRow(uint8_t id)
{
    if (core::formatSettingRow(body, sizeof body, id, ui.settings()) == 0)
        body[0] = '\0';
    return body;
}

bool lcdUiSettingGet(uint8_t id, int &value)
{
    if (id >= static_cast<uint8_t>(core::SettingId::Count))
        return false;
    value = ui.settings().get(static_cast<core::SettingId>(id));
    return true;
}

bool lcdUiSettingSet(uint8_t id, int value)
{
    return id < static_cast<uint8_t>(core::SettingId::Count) && ui.applySetting(static_cast<core::SettingId>(id), value);
}

const char *lcdUiAdjustSteps(uint8_t axis)
{
    if (core::formatAdjustSteps(body, sizeof body, axis, freshSnapshot()) == 0)
        body[0] = '\0';
    return body;
}

const char *lcdUiAngleList(uint8_t axis)
{
    if (core::formatAngleList(body, sizeof body, axis, core::axisFitted(freshSnapshot(), axis)) == 0)
        body[0] = '\0';
    return body;
}

bool lcdUiMoveAngle(uint8_t axis, long size, uint8_t rate)
{
    return adapter.moveAngle(axis, size, rate);
}

bool lcdUiLoadStart(uint8_t mask)
{
    return adapter.startLoadCheck(mask);
}

const char *lcdUiLoadResult()
{
    body[0] = '\0';
    #if MOUNT_DRIVER_CHECK
    const core::LoadRun &run = mount.loadCheck().run();
    if (core::formatLoadRun(body, sizeof body, run, core::loadReport(run, ui.loadBase())) == 0)
        body[0] = '\0';
    #endif
    return body;
}

const char *lcdUiLoadProfile(uint8_t leg)
{
    body[0] = '\0';
    #if MOUNT_DRIVER_CHECK
    if (core::formatLoadProfile(body, sizeof body, mount.loadCheck(), leg) == 0)
        body[0] = '\0';
    #else
    (void) leg;
    #endif
    return body;
}

bool lcdUiLoadSave()
{
    return ui.saveLoadBaseline();
}

const char *lcdUiRefusal(const char *cmd)
{
    return adapter.lcdRefusal(cmd);
}

core::GotoVerdict lcdUiGotoCheck(int32_t raSeconds, int32_t decArcSec)
{
    return core::gotoVerdict(freshSnapshot(), raSeconds, decArcSec, ui.settings().get(core::SettingId::MinAlt));
}

void lcdUiGotoStarted(int32_t raSeconds, int32_t decArcSec)
{
    adapter.gotoStarted();
    ui.noteTarget(raSeconds, decArcSec);
}

void lcdUiSyncedTo(int32_t raSeconds, int32_t decArcSec)
{
    adapter.setSynced(true);
    ui.noteTarget(raSeconds, decArcSec);
}

void lcdUiGoingHome()
{
    adapter.goingHome();
}

void lcdUiSyncCleared()
{
    adapter.setSynced(false);
}

const char *lcdUiHomeFromSolve(bool apply, int32_t raSeconds, int32_t decArcSec)
{
    const core::MountSnapshot snap = freshSnapshot();
    core::HomeFixOut o;  // Refused
    if (core::setupLock(snap) == core::SetupLock::None && snap.faultCode == 0
        && (snap.state == core::MountState::Idle || snap.state == core::MountState::Tracking))
    {
        o = mount.homeFromSolve(raSeconds / 3600.0f, decArcSec / 3600.0f, apply);
        if (apply && o.result == core::HomeFixResult::Done)
            lcdUiSyncedTo(raSeconds, decArcSec);
    }
    if (core::formatHomeFix(body, sizeof body, o) == 0)
        body[0] = '\0';
    return body;
}

core::SetupLock lcdUiSetupLock()
{
    return core::setupLock(freshSnapshot());
}

bool lcdUiHomeReady()
{
    return core::homeReady(freshSnapshot());
}

bool lcdUiSetHome(int axis)
{
    if (!core::setHomeAllowed(freshSnapshot(), axis))
        return false;
    using Kind = core::UiAction::Kind;
    adapter.apply(axis < 0 ? core::UiAction{Kind::SetHomeAll, 0, 0} : core::UiAction{Kind::SetHome, 0, axis});  // the LCD's path
    return true;
}

    #if FOCUS_ON_IRIS == 1
core::FocusLink &lcdUiFocus()
{
    return adapter.irisFocus();
}
    #endif

#endif
