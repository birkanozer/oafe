#pragma once

#include <cstddef>
#include <cstdint>
#include "core/AngleMove.hpp"
#include "core/LoadCheck.hpp"
#include "core/ui/Canvas.hpp"
#include "core/ui/FieldEditor.hpp"
#include "core/ui/SkyMath.hpp"
#include "core/ui/UiSettings.hpp"
#include "core/ui/UiText.hpp"

namespace core {

enum class MountState : uint8_t
{
    Idle,
    Tracking,
    Slewing,
    Jogging,
    Parking,
    Homing,
    Parked,
    Fault
};

// What Iris last reported over :XN (the LX200 handlers store it, the adapter copies it into the snapshot).
// seen/atMs: the last :XNM status and when it arrived (millis); after 5 s without one the Network page shows No Iris.
struct NetStatus
{
    bool seen;
    uint32_t atMs;
    uint8_t mode;  // 0 Off, 1 Hotspot, 2 Own WiFi, 3 Connecting
    uint8_t clients;
    int8_t rssi;  // dBm, 0 = unknown
    uint8_t ip[4];  // 0.0.0.0 = none
    char ssid[21];  // printable ASCII, at most 20
    // Iris's saved networks (:XNS, names cut as :XNN cuts them) and update channel (:XNC), and the LCD's orders for
    // them, handed over in the :XNC reply (core/ui/UiProtocol.hpp netReply). Orders and the list go when :XNC stops.
    int8_t channel = -1;  // Iris's update channel, 0 Stable, 1 Beta; -1 = no :XNC within kNoIrisMs (no list either)
    uint32_t chanAtMs;  // the last :XNC
    int16_t tag = -1;  // the complete list held (0..999, Iris's tag of it), -1 none: :XU field 20
    uint8_t nets;  // its entries (at most kNetsMax shown)
    uint8_t joinedBits;  // bit i: Iris's station holds entry i
    char net[5][21];  // kNetsMax names
    int16_t loadTag = -1;  // the list being received (-1 none) and the entries of it seen so far (bit i)
    uint8_t loadBits;
    int8_t chanOrder = -1;  // LCD orders: the channel picked (-1 none), the entry to join (-1 none) of list joinTag
    int8_t joinOrder = -1;
    int16_t joinTag = -1;
    uint32_t orderAtMs;  // the last order: both expire kNetOrderMs after it
    uint8_t orderSends;  // :XNC replies that carried the orders: sent kNetOrderSends times (a reply may be lost), then dropped
};

constexpr uint32_t kNoIrisMs = 5000;  // Network: No Iris after this long without a :XNM status
constexpr uint8_t kNetsMax = 5;  // saved networks the LCD lists (Iris keeps up to cfg::kMaxSavedNets, 5 today)
constexpr uint32_t kNetOrderMs = 10000;  // an LCD order not taken by an :XNC this long is dropped, never sent later
constexpr uint8_t kNetOrderSends = 3;    // ... and one is handed over in this many :XNC replies (the first and 2 resends)

// Latch it off once it is stale: a signed difference would turn positive again after 2^31 ms (about 24.8 days).
// Without :XNC the list, the channel and the orders go (Iris, when it comes back, sends its list again: :XU field 20 '-').
inline void expireNet(NetStatus &n, uint32_t nowMs)
{
    if (n.seen && static_cast<int32_t>(nowMs - n.atMs) >= static_cast<int32_t>(kNoIrisMs))
        n.seen = false;
    if (n.channel >= 0 && static_cast<int32_t>(nowMs - n.chanAtMs) >= static_cast<int32_t>(kNoIrisMs))
    {
        n.channel = n.chanOrder = n.joinOrder = -1;
        n.tag = n.loadTag = -1;
        n.nets = n.joinedBits = n.loadBits = 0;
    }
}
// Iris reports its list and channel (an :XNC within kNoIrisMs): the LCD's Saved networks and Updates rows work.
inline bool netsFresh(const NetStatus &n) { return n.channel >= 0; }

// What the UI needs from the mount, filled by the adapter before every tick().
// dateSet/timeSet: set since this boot. rebooted: the last reset was unplanned (only selects the
// warning page and text; the date+time lock comes from dateSet/timeSet).
// faultCode: 0 none, 1 RA driver, 2 DEC driver, 3 another driver, other = mount fault.
struct MountSnapshot
{
    int32_t raSeconds, decArcSec;  // current, celestial
    int32_t targetRaSeconds, targetDecArcSec;
    bool hasTarget;
    int32_t lstSeconds, localSeconds;  // 0..86399
    int16_t year;
    int8_t month, day, utcOffsetHours;
    int32_t latArcSec, lonArcSec;
    MountState state;
    bool dateSet, timeSet, rebooted, synced;
    bool unsaved;  // a settings change waits for the flash write (flash-emulated store: until the mount is idle)
    uint8_t limitRefused;  // AZ/ALT moves the software limit refused, one digit 0..9 wrapping (Mount wraps it): the :XU field 14
    uint8_t stops;         // STOPs since boot, 0..255 wrapping (Mount::stopCount): the :XU field 19
    bool lcdMove;          // a move started on the LCD runs (core::LcdMoveLatch): LX200 moves are refused, the :XU field 21
    uint8_t lcdStarts;     // LCD-move starts since boot, 0..255 wrapping (LcdMoveLatch::starts): the :XU field 22
    // Setup locks (v0.20), both since this boot (RAM only): homeSet has bit (1 << axis id) per axis whose home was set
    // (Set home on the LCD, :SHP, :hZ, :XHP; Iris's focus also by :XNZ); siteSet: both :St and :Sg (or the LCD's rows).
    uint8_t homeSet;
    bool siteSet;
    bool siteDefault;   // the site was never stored (the 45N/100E default loaded): SET SITE edits it from the first group
    uint8_t faultCode;  // 0 = none
    uint16_t pmEpoch;   // the pointing model's geometry epoch (m25, core/PointingState): the :XU field 18
    uint8_t supplyVoltage;  // applied: 12, 15, 20 or 24 (0 = unknown, shown as the default)
    // Supply sense (SUPPLY_SENSE): built in, smoothed reading in mV (0 = none), choice stable for 2 s (0 = none).
    bool supplySense;
    uint16_t supplyMv;
    uint8_t supplyAuto;
    // Adjust page. Arrays are indexed by axis id: 0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT (shown RA, DEC, AZ, ALT, Focus).
    // axisPos: current step position (slew-mode steps). stepsPerDeg: 0 = unknown or none (Focus).
    bool hasAz, hasFocus, hasAlt;  // that motor is configured
    bool azFault, focusFault, altFault;  // its driver failed the UART test: never move it
    // Iris's focus motor moves (FOCUS_ON_IRIS). Not mount motion: state stays as it is, and a click then stops
    // only the focus (StopFocus).
    bool focusMoving;
    int32_t axisPos[5];
    float stepsPerDeg[5];
    float decLimitDeg[2];  // the mount's DEC software limits up / down, degrees from home (0 = unknown)
    // Drivers page (same axis ids). drvHealth: DriverHealth values; drvN/drvOlaN/drvOlbN: valid DRV_STATUS samples and
    // how many flagged open load on coil A / B; drvGstat: GSTAT of the last check.
    uint8_t drvHealth[5];
    uint16_t drvN[5], drvOlaN[5], drvOlbN[5];
    uint8_t drvGstat[5];
    LoadRun load;  // the load check's state and last run (core/LoadCheck); loadReport() judges it
    NetStatus net;
};

struct UiAction
{
    enum class Kind : uint8_t
    {
        Stop,
        TrackOn,
        TrackOff,
        Goto,
        Sync,
        SetDate,
        SetTime,
        SetUtcOffset,
        SetLatitude,
        SetLongitude,
        GoHome,
        SetHome,  // b = axis (0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT)
        SetHomeAll,
        Park,
        Unpark,
        Beep,
        BeepError,
        BeepLong,
        SetSupplyVoltage,  // a = volts (12, 15, 20 or 24)
        MoveAngle,  // a = signed size (arc-seconds, Focus micrometres; core/AngleMove), b = axis (0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT)
        DriverCheck,  // start the driver check of RA, DEC, AZ and ALT
        LoadCheck,  // start the load check, a = mask (1 RA, 2 DEC, 3 both); idle or tracking
        StopFocus,  // stop the focus motor only (Iris's, or Motus's own); the mount keeps tracking
        SetStepsPerDeg,  // a = the steps row's value (RA 0.1 steps/deg, DEC whole steps/deg), b = axis (0 RA, 1 DEC)
        SetDecLimit,  // a = degrees from home, b = 0 up, 1 down (the mount stores it, as :XSDLU/:XSDLL)
        JoinNet,  // a = the saved network's entry (NetStatus::net): Iris joins it (netJoin, handed over by :XNC)
        SetChannel  // a = the update channel for Iris, 0 Stable, 1 Beta (netPickChannel, handed over by :XNC)
    };
    Kind kind;
    // Goto/Sync: raSeconds; SetDate: yyyymmdd; SetTime: seconds of day;
    // SetLatitude/SetLongitude: arc-seconds; SetUtcOffset: hours; SetSupplyVoltage: volts;
    // MoveAngle: arc-seconds (Focus micrometres).
    int32_t a;
    int32_t b;  // Goto/Sync: decArcSec; MoveAngle: axis
};

// The 128x64 LCD user interface: screens, knob input, safety rules, actions for the mount.
// Adding a screen: a value in Screen, a case in renderScreen/clickScreen/holdScreen/turnScreen.
// Safety (STOP while moving, fault page, saver, 500 ms click ignore) sits in front of those
// switches, so every screen inherits it. The flow screens live in UiScreens.cpp.
class UiController
{
  public:
    explicit UiController(Canvas &canvas);
    // detents are raw; fast = the knob was turning quickly (menus and editors apply kFastFactor, Adjust never does).
    void onTurn(int8_t detents, uint32_t nowMs, bool fast = false);
    static constexpr int8_t kFastFactor = 5;
    void onClick(uint32_t nowMs);
    void onLongPress(uint32_t nowMs);
    bool tick(uint32_t nowMs, const MountSnapshot &m);  // returns true when the canvas changed
    bool popAction(UiAction &out);  // FIFO, capacity 8, drops oldest
    // The mount refused the Adjust step just popped (the AZ/ALT software limit): no STOP bar for a move that never starts,
    // and the footer says why for kMessageMs.
    void moveRefused(uint32_t nowMs);
    // The mount refused the GoTo just popped (its RA target past a ring end): as moveRefused, and the last target goes back
    // to the one before it (:XU's target, Point's prefill), as for a refused :MS.
    void gotoRefused(uint32_t nowMs);
    void setLastSavedDate(int32_t yyyymmdd);  // prefill (S1b)
    // Persisted Settings: the adapter loads the stored block before the first tick and stores settings() on change.
    // Returns the stored manual supply volts to apply, 0 = none (Auto or no block: keep SUPPLY_VOLTAGE).
    int loadSettings(const uint8_t *block);
    const UiSettings &settings() const { return _settings; }
    // A setting from LX200 :XCS, with the LCD's side effects (language, supply voltage). False, and nothing changes, for
    // a value outside the row's range, Supply while moving, Supply Auto without a sense input, or a Motors row while the
    // mount is not idle (tracking included). A steps row is handed to the mount (SetStepsPerDeg) and mirrored back.
    bool applySetting(SettingId id, int v);
    // The last GoTo/Sync target (LCD Point, the one the snapshot reports while slewing, or noteTarget). False: none yet.
    bool lastTarget(int32_t &raSeconds, int32_t &decArcSec) const
    {
        raSeconds = _tgtRa, decArcSec = _tgtDec;
        return _haveTarget;
    }
    void noteTarget(int32_t raSeconds, int32_t decArcSec)  // an LX200 GoTo or Sync: Point's prefill, :XU's target
    {
        _haveTarget = true, _tgtRa = raSeconds, _tgtDec = decArcSec;
    }
    // The last load check against the saved baseline (the load rows). saveLoadBaseline(): the last run becomes the baseline
    // (:XKB, the LCD); false, and nothing changes, unless it is done, was at home and is newer than the last change of a
    // Current, Steps or Invert row.
    LoadReport loadReport() const { return core::loadReport(_m.load, loadBase()); }
    LoadBase loadBase() const;
    bool canSaveLoadBaseline() const;
    bool saveLoadBaseline();
    // The mount refused the LCD's load check (Kind::LoadCheck): the footer says so.
    void loadRefused(uint32_t nowMs);
    bool belowMinAlt() const { return _low; }  // the BELOW MIN ALT warning (tracking, 1 degree hysteresis)
    // The firmware's release version, board name and build (official release or custom): the boot splash and
    // Settings > System. The strings must outlive the controller.
    void setFirmware(const char *version, const char *board, bool official)
    {
        _fwVersion = version ? version : "";
        _fwBoard = board ? board : "";
        _fwOfficial = official;
    }
    static constexpr uint32_t kSplashMs = 3000;  // the boot splash: version, board, Official / Custom build
    static constexpr uint32_t kConnectMs = 15000;  // "Connecting to Iris" after the splash: until the first :XNM, at most this long

  private:
    enum class Screen : uint8_t
    {
        Status,
        Menu,
        Rebooted,
        Editor,  // big-digit editor; _edit says which value
        PointConfirm,  // GO or SYNC with the entered coordinates, the knob picks
        Refused,
        Setup,  // under Settings
        ClearsSync,
        Settings,
        Adjust,  // the strip, the step size, the step moves: AdjState picks which
        AdjustOptions,  // axis, set home (axis, all), go home
        SetHomeConfirm,
        Network,  // under Settings: what Iris reports; the knob picks the click bar: Own WiFi (click cycles it) or Saved networks
        Saved,  // under Network: Iris's saved networks (click: join one), Back
        Drivers,  // under Settings: result of the driver check per axis (click runs it), then the load check's two rows
        LoadCheck,  // under Drivers: the load check's last run, one page per axis (the knob); click runs it
        LoadSaveConfirm,  // under Drivers: the last run becomes the baseline
        Motors,  // under Settings: RA, DEC, AZ, ALT
        MotorAxis,  // one motor's Motors rows: a click cycles a choice or edits a number (turn, click saves, hold cancels)
        System  // under Settings: the System rows (a click cycles them), then the firmware's version, board and build
    };
    // Adjust (m33): Axes = the knob walks the strip (axes, options cell), Step = it sets the axis's step size, Move = it
    // moves the axis by one step size per detent. A click goes Axes > Step > Move > Step, a long press back to Axes.
    enum class AdjState : uint8_t
    {
        Axes,
        Step,
        Move
    };
    enum class Edit : uint8_t
    {
        PointRa,
        PointDec,
        Date,
        Time,
        Utc,
        Lat,
        Lon,
        MinAlt
    };
    // A list screen row: text (label + right-aligned value) and whether it is locked.
    struct Item
    {
        char s[32];
        bool lock;
    };
    static constexpr uint8_t kItems = 16;  // the longest list (Motors > RA: 7 rows, Backlash, 4 limits, 2 loads, Back) has 15; items() drops any past this
    // Settings rows: Setup, Language .. Supply (row = SettingId + 1), Network, Drivers, Back.
    static constexpr uint8_t kNetworkRow = static_cast<uint8_t>(SettingId::Supply) + 2;
    static constexpr uint8_t kDriversRow = kNetworkRow + 1;
    static constexpr uint8_t motorsRow() { return kDriversRow + 1; }
    static_assert(kDriversRow + 3 < kItems, "Settings (Motors, System, Back) needs headroom in kItems");
    static constexpr uint8_t systemRow() { return motorsRow() + 1; }
    // A one-language build shows no Language row: every Settings row after Setup moves up one (the k...Row indices above
    // and motorsRow() count it; clickSettings adds this back).
    static uint8_t rowShift() { return lcdLangCount() < 2 ? 1 : 0; }
    static constexpr uint8_t kPolarRow = 4;  // Setup: Date, Time, UTC offset, Latitude, Polar alt (read-only), Longitude, Back
    // Main menu rows, fixed indices (row 0 = motion slot; RowHome reads Set home until homeReady(), then Go home). Five
    // in view (four over a bottom bar): the list scrolls to Status.
    enum Row : uint8_t
    {
        RowMotion,
        RowPoint,
        RowAdjust,
        RowHome,
        RowSettings,
        RowStatus,
        RowCount
    };

    // input
    struct Input
    {
        enum Kind : uint8_t
        {
            Click,
            Hold,
            Turn
        } kind;
        int8_t detents;
        int16_t extra;  // accelerated surplus on top of detents
        uint32_t ms;
    };
    static constexpr uint8_t kInputs = 8;
    void queueInput(Input::Kind k, int8_t detents, uint32_t nowMs, int16_t extra = 0);
    void applyClick(uint32_t nowMs);
    void applyHold(uint32_t nowMs);
    void applyTurn(int8_t detents, int16_t extra, uint32_t nowMs);
    bool mountMoving() const;  // from the snapshot
    bool moving() const { return mountMoving() || _stepLatch; }  // an own step move not reported yet counts
    bool focusMoving() const { return _m.focusMoving || _focusLatch; }  // as moving(), for the focus motor alone
    bool stopBar() const { return moving() || focusMoving(); }  // a click is STOP (all, or the focus)
    void stopFocus();
    void stop(uint32_t nowMs);
    void clickScreen(uint32_t nowMs);
    void holdScreen();
    void turnScreen(int8_t detents, uint32_t nowMs);
    void clickMenu(uint32_t nowMs);
    void openMenu();
    void openDateEditor();
    void openAdjust();  // in Axes, on the axis last selected
    void adjustAxes();  // back to Axes with the cursor on the options cell
    void clickAdjust();
    void holdAdjust();
    void wake();  // the saver's first input: the status screen
    void clickTick();  // click feedback, follows the Beep setting

    // L3/L4 screens (UiScreens.cpp)
    void openEditor(Edit e, int32_t value, bool lastGroup = false);
    void editorDone();
    void editorBack();
    void pend(UiAction::Kind k, int32_t a)
    {
        if (_pendingN < 2)
            _pending[_pendingN++] = {k, a, 0};
    }
    void commit(Screen ret);  // applies the pending setup actions; S5 "Clears Sync. Sure?" first after a Sync
    void evalGoto();  // _check, _alt, _az, _sun from the current snapshot
    void openPointConfirm();  // after the Dec editor: GO selected, armed 600 ms later
    void clickList(uint32_t nowMs);
    uint8_t items(Item *out) const;  // rows of the current list screen
    void clickSetup(uint8_t row);
    void clickSettings(uint8_t row);
    void clickAdjustOptions(uint8_t row);
    bool nextAxis(int8_t dir);  // the next (+1) or previous (-1) fitted axis in display order; false, and no change, past the ends
    void homeText(char *out, size_t n, bool all) const;  // "Set DEC home" or "Set home all"
    void turnAdjust(int8_t detents, uint32_t nowMs);  // by state: walk the strip, set the size, move
    TextId optionLock(uint8_t row) const;  // Adjust options (rows 1-3 here): Count = unlocked, else message id
    TextId setupLockText() const;  // the setup lock's message (date and time, site, home), Count = setup ready
    TextId driversLock() const;  // Drivers: Count = the check may start, else message id
    void clickMotorAxis(uint8_t row);
    void clickSystem(uint8_t row);
    SettingId systemSetting(uint8_t row) const;  // the System page's setting on line `row`, Count for an info line
    uint8_t systemSettings() const;  // how many: the Updates row follows them
    int8_t channelShown() const { return _m.net.chanOrder >= 0 ? _m.net.chanOrder : _m.net.channel; }  // -1 no Iris
    bool linkUp() const { return _m.net.seen && within(_now, _m.net.atMs, kNoIrisMs); }  // :XNM within 5 s
    TextId netsLock() const { return linkUp() ? TextId::NetIrisOld : TextId::NetNoIris; }  // why no list / channel
    SettingId motorRow(uint8_t row) const;  // the Motors row on line `row` of the MotorAxis page
    // its rows, backlash, limits, loads
    uint8_t motorPageRows() const { return kMotorRows[_motor] + 1 + kMotorLimitRows[_motor] + (_motor < 2 ? 2 : 0); }
    void clearLoadBaseline(uint8_t axis);  // RA 0, DEC 1: its motor changed
    // Not after an unplanned reset (watchdog, software, low power: `rebooted`): only a power-on or the reset pin shows it
    // (an update's reset is planned: the loader clears the reset flags).
    bool splash() const
    {
        return *_fwVersion && _started && !_m.rebooted && within(_now, _bootMs, kSplashMs) && _screen == Screen::Status;
    }
    void renderSplash(Canvas &c) const;
    // The boot step after the splash (v0.20): "Connecting to Iris" until Iris's first :XNM, kConnectMs at most, any
    // input ends it (a click only skips it). Never behind the REBOOTED page, never once Iris was seen, and like the
    // splash only where the adapter set the firmware. Nothing moves at boot; a click is STOP first (applyClick).
    bool connecting() const
    {
        return *_fwVersion && _started && !_m.rebooted && !_irisSeen && !_inputSeen && _screen == Screen::Status && !stopBar() &&
               !within(_now, _bootMs, kSplashMs) && within(_now, _bootMs, kSplashMs + kConnectMs);
    }
    void renderConnecting(Canvas &c) const;
    bool motorLocked() const { return _m.state != MountState::Idle || moving(); }
    bool axisFaulted() const { return (_axis == 2 && _m.azFault) || (_axis == 3 && _m.focusFault) || (_axis == 4 && _m.altFault); }
    static constexpr uint8_t kAxes = 5;
    static constexpr uint8_t kAxisOrder[kAxes] = {0, 1, 2, 4, 3};  // display order RA, DEC, AZ, ALT, Focus (axis ids)
    static constexpr uint8_t kDriverRows = 4;  // Drivers page: the first four of kAxisOrder (Focus is never checked)
    static constexpr uint8_t kLoadRow = kDriverRows, kLoadSaveRow = kDriverRows + 1;  // the rows after them
    int32_t stepSize() const;  // the size per detent on the current axis: arc-seconds, Focus micrometres
    int supplyVolts() const
    {
        const int8_t s = _settings.get(SettingId::Supply);
        return _m.supplyVoltage ? _m.supplyVoltage : kSupplyVolts[s ? s - 1 : 3];
    }
    char letter(bool positive, bool lat) const;
    void formatEdit(char *out, size_t n, FieldKind k, int32_t v) const;
    // state helpers
    void push(UiAction::Kind k, int32_t a = 0, int32_t b = 0);
    void showTransient(TextId id, uint32_t ms, uint32_t nowMs);  // SYNCED / HOME SET
    void showMessage(TextId id, uint32_t ms, uint32_t nowMs);
    bool messageActive() const { return _message != TextId::Count && within(_now, _messageFrom, _messageMs); }
    // Signed difference: an input stamped just before the tick that set `from` still counts as within.
    static bool within(uint32_t now, uint32_t from, uint32_t ms) { return static_cast<int32_t>(now - from) < static_cast<int32_t>(ms); }
    bool dateTimeSet() const { return _m.dateSet && _m.timeSet; }
    bool faultActive() const { return _m.faultCode != 0 || _m.state == MountState::Fault; }
    TextId warning() const;  // TextId::Count = none
    TextId row0Label() const;
    TextId rowLabel(uint8_t row) const;
    TextId rowLock(uint8_t row) const;  // Count = unlocked, else message id
    TextId stateWord() const;
    TextId faultText() const;
    void altAz(int &alt, int &az) const;

    // rendering
    void render(Canvas &c) const;
    void renderScreen(Canvas &c) const;
    void renderStatus(Canvas &c) const;
    void renderMenu(Canvas &c) const;
    // hint: the page draws its own footer, so the list keeps off the bottom row
    void list(Canvas &c, TextId title, const Item *it, uint8_t n, uint8_t sel, const char *right = nullptr, bool hint = false) const;
    void renderRebooted(Canvas &c) const;
    void renderFault(Canvas &c) const;
    void renderSaver(Canvas &c) const;
    void renderEditor(Canvas &c, TextId title, TextId sub, TextId foot) const;
    void renderEdit(Canvas &c) const;
    void renderList(Canvas &c) const;
    void renderConfirm(Canvas &c) const;
    void renderRefused(Canvas &c) const;
    void renderAdjust(Canvas &c) const;
    void stepText(char *out, size_t n) const;  // "2'", "0.5 mm"
    void polarText(char *out, size_t n) const;  // "41.0" + degree sign: |latitude|
    void supplyText(char *out, size_t n) const;  // "Auto 15 15.1", "Auto 15 --", "Auto --", "15 V (15.1)" or "15 V"
    void renderSmallConfirm(Canvas &c, TextId hdr, const char *msg) const;
    void renderNetwork(Canvas &c) const;
    void renderDrivers(Canvas &c) const;
    void renderLoadCheck(Canvas &c) const;
    void header(Canvas &c, const char *left, const char *right, bool inverted = false) const;
    void footer(Canvas &c, const char *hint) const;
    void bar(Canvas &c, int16_t y0, int16_t y1, int16_t ty, const char *s) const;
    Lang lang() const;
    const char *t(TextId id) const;  // out of line: hundreds of call sites

    Canvas &_canvas;
    MountSnapshot _m{};
    bool _started = false;
    uint32_t _now = 0;

    Screen _screen = Screen::Status;
    uint8_t _menuSel = 0;
    uint8_t _sel = 0;  // cursor on list screens other than the main menu
    FieldEditor _editor;
    Edit _edit = Edit::Date;
    bool _fastPath = false;  // status bar: Date then Time, or Latitude then Longitude, applied together
    int32_t _ra = 0, _dec = 0;  // Point values being edited or confirmed
    bool _pointSync = false;  // PointConfirm: false = GO, true = SYNC
    bool _homeAll = false;  // SetHomeConfirm: false = the Axis row's axis, true = all axes
    bool _netSaved = false;  // Network: the click bar is Saved networks (offered while Iris reports its list), not Own WiFi
    bool _haveTarget = false;  // last GoTo target latched (the snapshot only reports it while slewing): Point's prefill
    int32_t _tgtRa = 0, _tgtDec = 0;
    bool _prevHaveTarget = false;  // the target before the last Point GO / SYNC (gotoRefused)
    int32_t _prevTgtRa = 0, _prevTgtDec = 0;
    int32_t _pendingFirst = 0;  // fast path: the date (or latitude) until the time (or longitude) is confirmed
    uint32_t _screenFrom = 0;  // tick that opened the confirm screen (GO armed 600 ms later)
    TargetCheck _check = TargetCheck::Ok;
    int _alt = 0, _az = 0, _sun = 0;
    bool _bigJump = false;
    int32_t _dRa = 0, _dDec = 0;
    UiAction _pending[2];
    uint8_t _pendingN = 0;
    Screen _ret = Screen::Status;  // after ClearsSync
    uint8_t _axis = 0;  // Adjust: axis id, 0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT; the Options rows' axis too (the Axis row sets it)
    uint8_t _picked = 0;  // the axis last selected (a click in Axes, or the Axis row): Adjust opens on it, the Axis row starts there
    AdjState _adj = AdjState::Axes;
    bool _cell = false;  // Adjust, Axes: the strip's options cell (after the last fitted axis) is selected instead of an axis
    uint8_t _stepSel[kAxes] = {kAngleDefaultSize, kAngleDefaultSize, kAngleDefaultSize, kAngleDefaultSize,
                               kAngleDefaultSize};  // Adjust: index into the axis's kAngleTable row, per axis id
    bool _stepLatch = false;  // own MoveAngle emitted, snapshot not moving yet (cleared on motion or after kStepLatchMs)
    bool _focusLatch = false;  // the same for an own Focus step move (a click then stops only the focus)
    uint32_t _stepMs = 0;
    UiSettings _settings;
    int32_t _savedDate;

    TextId _row0 = TextId::TrackHere;
    bool _ignoreArmed = false;
    uint32_t _ignoreFrom = 0;
    TextId _transient = TextId::Count;
    uint32_t _transientFrom = 0, _transientMs = 0;
    TextId _message = TextId::Count;
    uint32_t _messageFrom = 0, _messageMs = 0;

    bool _faultPage = false, _faultSeen = false, _rebootSeen = false, _low = false;
    bool _saver = false;
    uint32_t _lastInputMs = 0;
    MountState _prevState = MountState::Idle;

    UiAction _queue[8];
    uint8_t _qCount = 0;
    bool _motionPushed = false;  // a motion action was queued in this tick: the snapshot does not show it yet
    uint8_t _supplyOrigin = 0;  // index in kSupplyVolts where the Supply cycle left Auto: a full lap ends back in Auto
    Input _inputs[kInputs];
    uint8_t _inCount = 0;


    uint8_t _motor = 0;  // Motors page: 0 RA, 1 DEC, 2 AZ, 3 ALT (MotorConfig order)
    bool _rowEdit = false;  // MotorAxis: the selected number row is being edited
    int16_t _rowVal = 0;
    uint8_t _loadPage = 0;  // LoadCheck: 0 RA, 1 DEC
    uint16_t _loadAskSeq = 0;  // LoadSaveConfirm: the run the question is about
    bool _loadStale = false;  // a motor row changed after run _loadStaleSeq: that one is no baseline any more
    uint16_t _loadStaleSeq = 0;
    int16_t _stepsSeen[2] = {};  // the mount's RA / DEC steps rows as last mirrored (the mount owns them)
    bool _stepsMirrored = false;
    int16_t _decLimSeen[2] = {};  // the same for the DEC limit rows (up, down)
    bool _decLimMirrored = false;
    uint32_t _bootMs = 0;  // the first tick: the splash shows until kSplashMs after it
    bool _irisSeen = false;  // Iris's :XNM was seen since boot (the Connecting step is over for good)
    bool _inputSeen = false;  // a click, hold or turn since boot (ends the Connecting step)
    bool _wasConnecting    = false;  // the Connecting step showed before this tick's snapshot (B3: a same-tick click)
    bool _autoTrackDone = false;  // Start track: the first time setup became ready has passed (started or not)
    const char *_fwVersion = "";
    const char *_fwBoard = "";
    bool _fwOfficial = false;

    bool _drawn = false;
    uint32_t _hash = 0;
};

}  // namespace core
