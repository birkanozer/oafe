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
    #if USE_GYRO_LEVEL == 1
        #include "LevelAdapter.hpp"
    #endif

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
    #if USE_GYRO_LEVEL == 1
LevelAdapter level;
    #endif
static_assert(core::UiSettings::kStoreBytes <= EEPROMStore::UI_SETTINGS_BYTES, "LCD Settings block outgrew its EEPROM slot");
}  // namespace

namespace
{
    #if USE_GYRO_LEVEL == 1
// A level run's move, through the same calls as the LCD's Adjust step moves, Set RA home and STOP.
void applyLevel(const core::LevelCmd &c)
{
    using Kind = core::UiAction::Kind;
    switch (c.kind)
    {
        case core::LevelCmd::MoveRa:
            adapter.apply({Kind::MoveSteps, c.steps, 0});
            break;
        case core::LevelCmd::MoveAlt:
            adapter.apply({Kind::MoveSteps, c.steps, 4});
            break;
        case core::LevelCmd::SetRaHome:
            adapter.apply({Kind::SetHome, 0, 0});
            break;
        case core::LevelCmd::Stop:
            adapter.apply({Kind::Stop, 0, 0});
            break;
        default:
            break;
    }
}

// Calibration: stores the offsets as LCD settings (EEPROM on change, like a knob edit). False when refused.
bool levelCalibrate(float knownAltDeg)
{
    core::MountSnapshot raw{};
    adapter.fill(raw);
    int ofs = 0, zero = 0;
    if (level.calibrate(knownAltDeg, raw, ofs, zero) != core::LevelResult::Done)
        return false;
    return ui.applyLevelCalibration(ofs, zero);
}

bool levelStart(uint8_t mode)
{
    core::MountSnapshot raw{};
    adapter.fill(raw);  // the mount's own state, not Homing
    if (mode < 1 || mode > 3)
        return false;
    return level.start(static_cast<core::LevelMode>(mode), millis(), raw, ui.settings()) == core::LevelResult::Running;
}
    #endif

// Loads the stored Settings block into the UI; a failed read means defaults. Returns the supply volts to apply, 0 = none.
int loadStoredSettings()
{
    uint8_t block[core::UiSettings::kStoreBytes];
    if (!EEPROMStore::getUiSettings(block, sizeof block))
        memset(block, 0, sizeof block);  // no marker: all defaults
    return ui.loadSettings(block);
}
}  // namespace

void lcdUiSetup()
{
    canvas.begin();
    knob.begin();
    adapter.begin();
    #if USE_GYRO_LEVEL == 1
    level.begin();
    #endif
    const int volts = loadStoredSettings();
    if (volts != 0)
        mount.applySupplyVoltage(static_cast<uint8_t>(volts));  // the stored voltage wins over SUPPLY_VOLTAGE
}

void lcdUiReloadSettings()
{
    loadStoredSettings();       // after :XFR the store is blank: defaults apply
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
    #if USE_GYRO_LEVEL == 1
    applyLevel(level.update(now, snap, ui.settings()));
    level.fill(snap);
    #endif
    framePending |= ui.tick(now, snap);

    core::UiAction a;
    while (ui.popAction(a))
    {
        using Kind = core::UiAction::Kind;
        if (a.kind == Kind::Beep || a.kind == Kind::BeepError || a.kind == Kind::BeepLong)  // not a range: later kinds are mount actions
            knob.beep(a.kind);
    #if USE_GYRO_LEVEL == 1
        else if (a.kind == Kind::LevelStart)
            levelStart(static_cast<uint8_t>(a.a));
        else if (a.kind == Kind::LevelCalibrate)
            levelCalibrate(a.a / 100.0f);
    #endif
        else
        {
    #if USE_GYRO_LEVEL == 1
            if (a.kind == Kind::Stop)
                level.abort();
    #endif
            adapter.apply(a);
        }
    }

    // Settings are stored on change only: the first pass just records them, so a boot never writes.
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
    #if USE_GYRO_LEVEL == 1
    level.fill(snap);
    #endif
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

    #if USE_GYRO_LEVEL == 1
const char *lcdUiLevelStatus()
{
    return level.status();
}

bool lcdUiLevelStart(uint8_t mode)
{
    return levelStart(mode);
}

bool lcdUiLevelCalibrate(float knownAltDeg)
{
    return levelCalibrate(knownAltDeg);
}

bool lcdUiLevelAbort()
{
    return level.abort();
}

bool lcdUiLevelRunning()
{
    return level.running();
}
    #endif

    #if FOCUS_ON_BRIDGE == 1
core::FocusLink &lcdUiFocus()
{
    return adapter.bridgeFocus();
}
    #endif

#endif
