#include "core/ui/UiController.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "core/ui/SkyMath.hpp"
#include "core/ui/UiDraw.hpp"
#include "core/ui/UiProtocol.hpp"

namespace core {

using namespace draw;

namespace {

constexpr uint32_t kIgnoreMs = 500;  // clicks ignored after row 0's label changes (M2)
constexpr uint32_t kStoppedMs = 2000;
constexpr uint32_t kArrivedMs = 3000;
constexpr uint32_t kSaverMs = 120000;
constexpr uint8_t kQueue = 8;
constexpr uint32_t kSyncedMs = 2000;  // SYNCED / HOME SET

int32_t buildDate()
{
    const char *d = __DATE__;  // "Nov 10 2026"
    static const char kMon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int mon = 1;
    for (int i = 0; i < 12; ++i)
        if (strncmp(d, kMon + 3 * i, 3) == 0)
            mon = i + 1;
    return atoi(d + 7) * 10000 + mon * 100 + atoi(d + 4);
}

// FNV-1a over every drawing op, so tick() can tell whether the frame changed without keeping one.
struct HashCanvas : Canvas
{
    uint32_t h = 2166136261u;
    void mix(uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
        {
            h ^= (v >> (8 * i)) & 0xFF;
            h *= 16777619u;
        }
    }
    void rect(uint32_t op, int16_t a, int16_t b, int16_t c, int16_t d)
    {
        mix(op);
        mix((uint16_t)a);
        mix((uint16_t)b);
        mix((uint16_t)c);
        mix((uint16_t)d);
    }
    void clear() override { mix(1); }
    void text(Font f, int16_t x, int16_t y, const char *s, bool inverted) override
    {
        rect(2, (int16_t)f, x, y, inverted);
        for (; *s; ++s)
            mix((uint8_t)*s);
    }
    void box(int16_t x0, int16_t y0, int16_t x1, int16_t y1) override { rect(3, x0, y0, x1, y1); }
    void frame(int16_t x0, int16_t y0, int16_t x1, int16_t y1) override { rect(4, x0, y0, x1, y1); }
    void dots(int16_t x0, int16_t x1, int16_t y) override { rect(5, x0, x1, y, 0); }
};

}  // namespace

UiController::UiController(Canvas &canvas) : _canvas(canvas), _savedDate(buildDate())
{
}

void UiController::setLastSavedDate(int32_t yyyymmdd)
{
    _savedDate = yyyymmdd;
}

Lang UiController::lang() const
{
    return lcdLang(static_cast<uint8_t>(_settings.get(SettingId::Language)));
}

const char *UiController::t(TextId id) const
{
    return uiText(id, lang());
}

int UiController::loadSettings(const uint8_t *block)
{
    const bool ok = _settings.load(block);
    _stepsMirrored = false;  // the steps rows show the mount's values again at the next tick, not the loaded ones
    _decLimMirrored = false;  // so do the DEC limit rows
    _loadStale = true;  // :XFR: a run from before it is no baseline
    _loadStaleSeq = _m.load.seq;
    const int8_t supply = _settings.get(SettingId::Supply);
    return ok && supply ? kSupplyVolts[supply - 1] : 0;
}

// The LCD's own rules for each row: Language switches the texts at once, a manual Supply applies the voltage (else tick()
// would mirror the old one back), Auto needs the sense input and applies itself once the reading is stable.
bool UiController::applySetting(SettingId id, int v)
{
    if (id >= SettingId::Count || !UiSettings::inRange(id, v))
        return false;
    if (settingRow(id).group == SettingGroup::Motors)
    {
        if ((isBacklashRow(id) || isLimitRow(id) || isLoadRow(id)) ? moving() : motorLocked())
            return false;  // drivers and speeds change only on a mount at rest; backlash, limits and loads also while it tracks
        const bool ra = id == SettingId::RaCurrent || id == SettingId::RaSteps || id == SettingId::RaInvert;
        if ((ra || id == SettingId::DecCurrent || id == SettingId::DecSteps || id == SettingId::DecInvert) && v != _settings.get(id))
            clearLoadBaseline(ra ? 0 : 1);
        if (id == SettingId::RaSteps || id == SettingId::DecSteps)
            push(UiAction::Kind::SetStepsPerDeg, v, id == SettingId::DecSteps ? 1 : 0);
        if (id == SettingId::DecLimitUp || id == SettingId::DecLimitDown)
            push(UiAction::Kind::SetDecLimit, v, id == SettingId::DecLimitDown ? 1 : 0);
    }
    if (id == SettingId::Supply)
    {
        if (moving() || (v == 0 && !_m.supplySense))
            return false;
        if (v != 0 && kSupplyVolts[v - 1] != _m.supplyVoltage)
            push(UiAction::Kind::SetSupplyVoltage, kSupplyVolts[v - 1]);
    }
    _settings.set(id, v);
    return true;
}

LoadBase UiController::loadBase() const
{
    LoadBase b;
    for (uint8_t i = 0; i < 4; ++i)
        b.sg[i] = _settings.get(static_cast<SettingId>(static_cast<uint8_t>(SettingId::RaLoadF) + i));
    b.supply = _settings.get(SettingId::LoadSupply);
    return b;
}

void UiController::clearLoadBaseline(uint8_t axis)
{
    for (uint8_t i = 0; i < 2; ++i)
        _settings.set(static_cast<SettingId>(static_cast<uint8_t>(SettingId::RaLoadF) + 2 * axis + i), 0);
    _loadStale = true;
    _loadStaleSeq = _m.load.seq;
}

bool UiController::canSaveLoadBaseline() const
{
    const LoadRun &r = _m.load;
    const LoadReport rep = loadReport();
    return r.state == LoadState::Done && r.at.atHome && !(_loadStale && r.seq == _loadStaleSeq)
           && rep.verdict[0] != LoadVerdict::NearStall && rep.verdict[1] != LoadVerdict::NearStall;
}

bool UiController::saveLoadBaseline()
{
    if (!canSaveLoadBaseline())
        return false;
    const LoadRun &r = _m.load;
    const int was = _settings.get(SettingId::LoadSupply);
    const bool otherSupply = was != 0 && was != r.at.supply;
    for (uint8_t i = 0; i < 4; ++i)
    {
        const SettingId id = static_cast<SettingId>(static_cast<uint8_t>(SettingId::RaLoadF) + i);
        if (r.measured(i / 2))
            _settings.set(id, (r.mean[i] + 5) / 10);
        else if (otherSupply)  // one voltage for all four: the axis not in this run has none at this one
            _settings.set(id, 0);
    }
    _settings.set(SettingId::LoadSupply, r.at.supply);
    return true;
}

// ---- actions ----

void UiController::push(UiAction::Kind k, int32_t a, int32_t b)
{
    if (_qCount == kQueue)
    {
        // Full: evict the oldest non-Stop entry. A Stop is never dropped (with eight queued Stops a
        // new entry adds nothing).
        uint8_t i = 0;
        while (i < kQueue && _queue[i].kind == UiAction::Kind::Stop)
            ++i;
        if (i == kQueue)
            return;
        for (; i + 1 < kQueue; ++i)
            _queue[i] = _queue[i + 1];
        --_qCount;
    }
    _queue[_qCount++] = {k, a, b};
    using K = UiAction::Kind;
    if (k == K::Goto || k == K::GoHome || k == K::Park || k == K::MoveAngle || k == K::LoadCheck)
        _motionPushed = true;
}

bool UiController::popAction(UiAction &out)
{
    if (_qCount == 0)
        return false;
    out = _queue[0];
    for (uint8_t i = 1; i < _qCount; ++i)
        _queue[i - 1] = _queue[i];
    --_qCount;
    return true;
}

void UiController::showTransient(TextId id, uint32_t ms, uint32_t nowMs)
{
    _transient = id;
    _transientFrom = nowMs;
    _transientMs = ms;
}

void UiController::showMessage(TextId id, uint32_t ms, uint32_t nowMs)
{
    _message = id;
    _messageFrom = nowMs;
    _messageMs = ms;
}

void UiController::moveRefused(uint32_t nowMs)
{
    _stepLatch = false;
    showMessage(TextId::MsgPastLimit, kMessageMs, nowMs);
}

void UiController::loadRefused(uint32_t nowMs)
{
    showMessage(TextId::LoadRefused, kMessageMs, nowMs);
}

void UiController::gotoRefused(uint32_t nowMs)
{
    _haveTarget = _prevHaveTarget, _tgtRa = _prevTgtRa, _tgtDec = _prevTgtDec;
    moveRefused(nowMs);
}

// ---- input: safety first, then the screen ----

bool UiController::mountMoving() const
{
    return _m.state == MountState::Slewing || _m.state == MountState::Jogging || _m.state == MountState::Parking ||
           _m.state == MountState::Homing;
}

void UiController::clickTick()
{
    if (_settings.get(SettingId::Beep))
        push(UiAction::Kind::Beep);
}

void UiController::stop(uint32_t nowMs)
{
    push(UiAction::Kind::Stop);  // stops all motors
    push(UiAction::Kind::BeepLong);
    showTransient(TextId::HdrStopped, kStoppedMs, nowMs);
    _stepLatch = _focusLatch = false;
    _saver = false;
    if (_screen != Screen::Adjust)  // Adjust stays: the next step move follows
        _screen = Screen::Status;
}

// Only the focus motor moves (a phone focus move, an autofocus run, an LCD Focus step): the mount keeps its motion and
// the screen stays.
void UiController::stopFocus()
{
    push(UiAction::Kind::StopFocus);
    push(UiAction::Kind::BeepLong);
    _focusLatch = false;
    _saver = false;
}

// Inputs are only queued; tick() applies them after it has seen the new snapshot, so a click
// that raced an LX200 GoTo still sees the motion (STOP) and the armed 500 ms window.
void UiController::queueInput(Input::Kind k, int8_t detents, uint32_t nowMs, int16_t extra)
{
    if (!_started)  // nothing on screen yet
        return;
    if (k == Input::Turn && _inCount > 0 && _inputs[_inCount - 1].kind == Input::Turn)
    {
        Input &last = _inputs[_inCount - 1];  // merge consecutive turns, keep the newest stamp
        const int sum = last.detents + detents;
        last.detents = static_cast<int8_t>(sum > 127 ? 127 : (sum < -127 ? -127 : sum));
        last.extra = static_cast<int16_t>(last.extra + extra);
        last.ms = nowMs;
        return;
    }
    if (_inCount == kInputs)
    {
        for (uint8_t i = 1; i < kInputs; ++i)  // drop the oldest
            _inputs[i - 1] = _inputs[i];
        --_inCount;
    }
    _inputs[_inCount++] = {k, detents, extra, nowMs};
}

void UiController::onClick(uint32_t nowMs)
{
    queueInput(Input::Click, 0, nowMs);
}

void UiController::onLongPress(uint32_t nowMs)
{
    queueInput(Input::Hold, 0, nowMs);
}

void UiController::onTurn(int8_t detents, uint32_t nowMs, bool fast)
{
    queueInput(Input::Turn, detents, nowMs, fast ? static_cast<int16_t>(detents * (kFastFactor - 1)) : 0);
}

void UiController::applyClick(uint32_t nowMs)
{
    _lastInputMs = nowMs;
    const bool skipConnect = connecting() || _wasConnecting;
    _inputSeen = true;
    if (moving())  // M1: any click on any screen stops
        return stop(nowMs);
    if (focusMoving())  // only the focus motor moves: stop it, leave the mount (tracking) alone
        return stopFocus();
    if (_saver)  // M3: first input only wakes, to the status screen
        return wake();
    if (_faultPage)
    {
        _faultPage = false;
        _screen = Screen::Status;
        clickTick();
        return;
    }
    if (skipConnect)  // the Connecting step ends; the click does nothing else
    {
        clickTick();
        return;
    }
    if (_ignoreArmed && _screen != Screen::Adjust && within(nowMs, _ignoreFrom, kIgnoreMs))  // M2 (not Adjust: the axis click follows a move)
        return;
    clickScreen(nowMs);
}

void UiController::applyHold(uint32_t nowMs)
{
    _lastInputMs = nowMs;
    _inputSeen = true;
    if (moving())
        return stop(nowMs);
    if (focusMoving())
        return stopFocus();
    if (_saver)
        return wake();
    if (_faultPage)
        return;
    holdScreen();
}

void UiController::applyTurn(int8_t detents, int16_t extra, uint32_t nowMs)
{
    _lastInputMs = nowMs;
    _inputSeen = true;
    // Turning does nothing while moving, except on Adjust: Axes and Step still walk the strip and set the size (no motor),
    // and Move continues a step move (not while homing or parking, nor while the mount still decelerates after a STOP).
    if (moving() && !(_screen == Screen::Adjust &&
                      (_adj != AdjState::Move || (_m.state != MountState::Homing && _m.state != MountState::Parking &&
                                                  _transient != TextId::HdrStopped))))
        return;
    if (_saver)
        return wake();
    if (_faultPage)
        return;
    const int eff = _screen == Screen::Adjust ? detents : detents + extra;  // Adjust moves exactly detents * step
    turnScreen(static_cast<int8_t>(eff > 127 ? 127 : (eff < -127 ? -127 : eff)), nowMs);
}

void UiController::openMenu()
{
    _menuSel = 0;  // M2: the menu always opens at row 0
    _screen = Screen::Menu;
}

void UiController::wake()
{
    _saver = false;
    _screen = Screen::Status;  // whatever screen the saver covered (the bench saw a wake open the menu)
}

void UiController::openAdjust()
{
    _cell = false;
    _axis = _picked;
    _adj = AdjState::Axes;
    _screen = Screen::Adjust;
}

void UiController::adjustAxes()
{
    _cell = true;
    _adj = AdjState::Axes;
    _screen = Screen::Adjust;
}

// Axes: an axis goes to Step, the options cell opens the options on the axis last selected. Step goes to Move and Move
// back to Step (STOP while moving is handled before this).
void UiController::clickAdjust()
{
    if (_adj != AdjState::Axes)
        _adj = _adj == AdjState::Step ? AdjState::Move : AdjState::Step;
    else if (_cell)
    {
        _cell = false;
        _axis = _picked;
        _sel = 0;
        _screen = Screen::AdjustOptions;
    }
    else
    {
        _picked = _axis;
        _adj = AdjState::Step;
    }
}

void UiController::holdAdjust()
{
    if (_adj == AdjState::Axes)
        openMenu();
    else
        _adj = AdjState::Axes;
}

void UiController::openDateEditor()
{
    openEditor(Edit::Date, _m.dateSet ? _m.year * 10000 + _m.month * 100 + _m.day : _savedDate);
}

void UiController::clickScreen(uint32_t nowMs)
{
    switch (_screen)
    {
        case Screen::Status:
        {
            clickTick();
            const TextId w = warning();
            if (w == TextId::AlertDateTime || w == TextId::AlertDate || w == TextId::AlertTime || w == TextId::AlertRebooted)
            {
                openDateEditor();  // S1a: the alert goes straight to Date, then Time
                _fastPath = true;
            }
            else if (w == TextId::AlertSite)  // the stored site, one click per value: Latitude, then Longitude
            {
                openEditor(Edit::Lat, _m.latArcSec, !_m.siteDefault);  // never stored: every group (no 2-click default)
                _fastPath = true;
            }
            else if (w == TextId::AlertHome)  // jog to the OAE marks, then Set home in the options
                openAdjust();
            else
                openMenu();
            break;
        }
        case Screen::Menu:
            clickMenu(nowMs);
            break;
        case Screen::Rebooted:
            clickTick();
            openDateEditor();
            _fastPath = true;
            break;
        case Screen::Editor:
            clickTick();
            if (_editor.click())
                editorDone();
            break;
        case Screen::PointConfirm:
            if (within(nowMs, _screenFrom, kArmMs))  // S4: armed 600 ms after the screen appeared (GO and SYNC alike)
                break;
            if (setupLockText() != TextId::Count)  // the setup lock again at the click (lost while the coordinates were typed)
            {
                push(UiAction::Kind::BeepError);
                showMessage(setupLockText(), kMessageMs, nowMs);
                break;
            }
            if (_pointSync)
            {
                clickTick();
                push(UiAction::Kind::Sync, _ra, _dec);
                showTransient(TextId::HdrSynced, kSyncedMs, nowMs);
            }
            else
            {
                evalGoto();  // the target moved since the confirm screen opened: check again with the current snapshot
                if (_check != TargetCheck::Ok)
                {
                    push(UiAction::Kind::BeepError);
                    _screen = Screen::Refused;
                    break;
                }
                clickTick();
                push(UiAction::Kind::Goto, _ra, _dec);
            }
            _prevHaveTarget = _haveTarget, _prevTgtRa = _tgtRa, _prevTgtDec = _tgtDec;
            _haveTarget = true, _tgtRa = _ra, _tgtDec = _dec;  // the next Point opens on it
            _screen = Screen::Status;
            break;
        case Screen::Adjust:
            clickTick();
            clickAdjust();
            break;
        case Screen::SetHomeConfirm:
            if (_m.state != MountState::Idle)  // the lock again at the click
            {
                push(UiAction::Kind::BeepError);
                _screen = Screen::AdjustOptions;
                break;
            }
            clickTick();
            push(_homeAll ? UiAction::Kind::SetHomeAll : UiAction::Kind::SetHome, 0, _axis);
            showMessage(TextId::HdrHomeSet, kMessageMs, nowMs);  // the header says OPTIONS on the cell: the footer bar
            adjustAxes();
            break;
        case Screen::Refused:  // S9: back to the RA editor, values kept
            clickTick();
            openEditor(Edit::PointRa, _ra);
            break;
        case Screen::Network:  // Own WiFi: Auto -> On -> Off, or the saved networks (the bar as shown)
            if (_netSaved && !netsFresh(_m.net))  // Iris stopped reporting them: say why, change nothing
            {
                push(UiAction::Kind::BeepError);
                showMessage(netsLock(), kMessageMs, nowMs);
                break;
            }
            clickTick();
            if (_netSaved)
            {
                _sel = 0;
                _screen = Screen::Saved;
            }
            else
                _settings.set(SettingId::OwnWifi, _settings.next(SettingId::OwnWifi));
            break;
        case Screen::Drivers:  // a running check reports Jogging: a click there is the global STOP, not this
            if (_sel == kLoadRow)
            {
                clickTick();
                _loadPage = 0;
                _screen = Screen::LoadCheck;
                break;
            }
            if (_sel == kLoadSaveRow)
            {
                if (!canSaveLoadBaseline())
                {
                    push(UiAction::Kind::BeepError);
                    showMessage(TextId::LoadNothing, kMessageMs, nowMs);
                    break;
                }
                clickTick();
                _loadAskSeq = _m.load.seq;
                _screen = Screen::LoadSaveConfirm;
                break;
            }
            if (driversLock() != TextId::Count)
            {
                push(UiAction::Kind::BeepError);
                showMessage(driversLock(), kMessageMs, nowMs);
                break;
            }
            clickTick();
            push(UiAction::Kind::DriverCheck);
            break;
        case Screen::LoadCheck:  // the mount judges the start (idle or tracking); running, a click is the global STOP
            if (faultActive())
            {
                push(UiAction::Kind::BeepError);
                showMessage(faultText(), kMessageMs, nowMs);
                break;
            }
            clickTick();
            _loadPage = 0;
            push(UiAction::Kind::LoadCheck, 3);
            break;
        case Screen::LoadSaveConfirm:  // yes
            if (_m.load.seq != _loadAskSeq)  // another run ended while the question stood: show it, save nothing
            {
                push(UiAction::Kind::BeepError);
                showMessage(TextId::LoadNewRun, kMessageMs, nowMs);
                _loadPage = 0;
                _screen = Screen::LoadCheck;
                break;
            }
            if (saveLoadBaseline())
            {
                clickTick();
                showMessage(TextId::LoadSaved, kMessageMs, nowMs);
            }
            else  // the run stopped being saveable while the question stood
            {
                push(UiAction::Kind::BeepError);
                showMessage(TextId::LoadNothing, kMessageMs, nowMs);
            }
            _screen = Screen::Drivers;
            break;
        case Screen::ClearsSync:  // yes
            clickTick();
            for (uint8_t i = 0; i < _pendingN; ++i)
                push(_pending[i].kind, _pending[i].a);
            _pendingN = 0;
            _screen = _ret;
            break;
        case Screen::MotorAxis:
            if (_rowEdit)  // save the edited number (refused while the mount moves or tracks); unchanged writes nothing
            {
                _rowEdit = false;
                if (_rowVal == _settings.get(motorRow(_sel)) || applySetting(motorRow(_sel), _rowVal))
                    clickTick();
                else
                {
                    push(UiAction::Kind::BeepError);
                    showMessage(TextId::MsgStopFirst, kMessageMs, nowMs);
                }
                break;
            }
            clickList(nowMs);
            break;
        default:  // list screens
            clickList(nowMs);
            break;
    }
}

void UiController::clickMenu(uint32_t nowMs)
{
    const TextId lock = rowLock(_menuSel);
    if (lock != TextId::Count)
    {
        push(UiAction::Kind::BeepError);
        showMessage(lock, kMessageMs, nowMs);
        return;
    }
    clickTick();
    _sel = 0;
    switch (_menuSel)
    {
        case RowMotion:
            push(_m.state == MountState::Tracking ? UiAction::Kind::TrackOff : UiAction::Kind::TrackOn);
            _screen = Screen::Status;
            break;
        case RowPoint:  // S2: prefilled with the last target, else where the mount points
            _ra = _haveTarget ? _tgtRa : _m.raSeconds;
            _dec = _haveTarget ? _tgtDec : _m.decArcSec;
            openEditor(Edit::PointRa, _ra);
            break;
        case RowAdjust:  // keeps the last axis and step size
            openAdjust();
            break;
        case RowHome:  // Set home: jog to the marks first; Go home once every counted axis has its home
            if (!homeReady(_m))
                return openAdjust();
            push(UiAction::Kind::GoHome);
            _screen = Screen::Status;
            break;
        case RowSettings:
            _screen = Screen::Settings;
            break;
        default:
            _screen = Screen::Status;
            break;
    }
}

void UiController::holdScreen()
{
    switch (_screen)
    {
        case Screen::Status:
            break;
        case Screen::Menu:
        case Screen::Rebooted:
            _screen = Screen::Status;
            break;
        case Screen::Editor:
            editorBack();
            break;
        case Screen::ClearsSync:  // no: nothing applied
            _pendingN = 0;
            _screen = _ret;
            break;
        case Screen::Setup:  // long press is back, one level up
            _screen = Screen::Settings;
            _sel = 0;
            break;
        case Screen::SetHomeConfirm:
            _screen = Screen::AdjustOptions;
            break;
        case Screen::Network:  // back to its row
            _screen = Screen::Settings;
            _sel = kNetworkRow - rowShift();
            _netSaved = false;
            break;
        case Screen::Saved:  // back to the Network page, on its Saved networks bar
            _screen = Screen::Network;
            break;
        case Screen::Drivers:  // back to its row
            _screen = Screen::Settings;
            _sel = kDriversRow - rowShift();
            break;
        case Screen::LoadCheck:  // back to its row (_sel kept it)
        case Screen::LoadSaveConfirm:
            _screen = Screen::Drivers;
            break;
        case Screen::Motors:  // back to its row
            _screen = Screen::Settings;
            _sel = motorsRow() - rowShift();
            break;
        case Screen::System:  // back to its row
            _screen = Screen::Settings;
            _sel = systemRow() - rowShift();
            break;
        case Screen::MotorAxis:  // an edit is cancelled first, then back to the motor's row
            if (_rowEdit)
                _rowEdit = false;
            else
            {
                _screen = Screen::Motors;
                _sel = _motor;
            }
            break;
        case Screen::AdjustOptions:  // Axes, on the options cell
            adjustAxes();
            break;
        case Screen::Adjust:  // not moving here (moving is STOP)
            holdAdjust();
            break;
        case Screen::Settings:
        case Screen::PointConfirm:
        case Screen::Refused:
            openMenu();
            break;
    }
}

void UiController::turnScreen(int8_t detents, uint32_t nowMs)
{
    switch (_screen)
    {
        case Screen::Menu:
        {
            const int s = _menuSel + detents;
            _menuSel = static_cast<uint8_t>(s < 0 ? 0 : (s >= RowCount ? RowCount - 1 : s));
            break;
        }
        case Screen::Editor:
            _editor.turn(detents);
            break;
        case Screen::PointConfirm:  // GO <-> SYNC, clamped
            _pointSync = detents > 0 ? true : (detents < 0 ? false : _pointSync);
            break;
        case Screen::Network:  // Own WiFi <-> Saved networks, clamped; Saved networks only while Iris reports them
            _netSaved = detents > 0 ? netsFresh(_m.net) : (detents < 0 ? false : _netSaved);
            break;
        case Screen::Adjust:
            turnAdjust(detents, nowMs);
            break;
        case Screen::Setup:
        case Screen::Settings:
        case Screen::AdjustOptions:
        case Screen::Motors:
        case Screen::MotorAxis:
        case Screen::System:
        case Screen::Saved:
        {
            if (_rowEdit && _screen == Screen::MotorAxis)  // one row step per detent (the knob's fast turns add more)
            {
                const SettingRow &r = settingRow(motorRow(_sel));
                const bool raLimit = motorRow(_sel) >= SettingId::RaLimitL && motorRow(_sel) <= SettingId::RaPhysLimit;
                const int step = r.label == TextId::MotCurrent ? 10
                                 : r.label == TextId::MotHold ? 5
                                 : (r.label == TextId::MotSpeed || r.label == TextId::MotAccel) ? 100
                                 : (r.label == TextId::MotBacklash || raLimit)                  ? 5
                                                                                                  : 1;
                const int v = _rowVal + detents * step;
                _rowVal = static_cast<int16_t>(v < r.min ? r.min : (v > r.max ? r.max : v));
                break;
            }
            Item it[kItems];
            const int s = _sel + detents, n = items(it);
            _sel = static_cast<uint8_t>(s < 0 ? 0 : (s >= n ? n - 1 : s));
            break;
        }
        case Screen::Drivers:  // RA, DEC, AZ, ALT, Load check, Save as baseline
        {
            const int s = _sel + detents;
            _sel = static_cast<uint8_t>(s < 0 ? 0 : (s > kLoadSaveRow ? kLoadSaveRow : s));
            break;
        }
        case Screen::LoadCheck:  // RA, DEC
            _loadPage = detents > 0 ? 1 : (detents < 0 ? 0 : _loadPage);
            break;
        default:
            break;
    }
}

// ---- mount state ----

TextId UiController::row0Label() const
{
    if (mountMoving())  // not the step latch: it would flip the row and arm the M2 click ignore
        return TextId::Stop;
    return _m.state == MountState::Tracking ? TextId::StopTracking : TextId::TrackHere;
}

TextId UiController::rowLabel(uint8_t row) const
{
    static const TextId kRows[RowCount] = {TextId::TrackHere, TextId::Point,    TextId::Adjust,
                                           TextId::GoHome,    TextId::Settings, TextId::StatusRow};
    if (row == RowHome && !homeReady(_m))
        return TextId::SetHome;
    return row == RowMotion ? row0Label() : kRows[row];
}

TextId UiController::rowLock(uint8_t row) const
{
    if (moving())  // S5: only STOP, Settings and Status live; any click is STOP anyway
        return (row == RowMotion || row >= RowSettings) ? TextId::Count : TextId::FootStop;
    if (faultActive() && row <= RowHome && !(row == RowMotion && row0Label() == TextId::StopTracking))
        return faultText();  // fault: motion rows locked, "Stop tracking", Settings and Status stay live
    switch (row)
    {
        case RowMotion:
            if (row0Label() == TextId::StopTracking)
                return TextId::Count;  // stopping is never locked
            return setupLockText();
        case RowPoint:  // GO and SYNC both need the setup: date and time, site, home (M6 was the clock alone)
            return setupLockText();
        default:  // Set home | Go home: no clock or site (the label says which, Go home only with home ready)
            return TextId::Count;
    }
}

TextId UiController::setupLockText() const
{
    static const TextId kText[] = {TextId::Count, TextId::MsgDateTimeFirst, TextId::MsgSiteFirst, TextId::MsgHomeFirst};
    return kText[static_cast<uint8_t>(setupLock(_m))];  // SetupLock order
}

TextId UiController::stateWord() const
{
    static const TextId kWords[] = {TextId::HdrIdle,    TextId::HdrTracking, TextId::HdrGoto,   TextId::HdrJogging,
                                    TextId::HdrParking, TextId::HdrHoming,   TextId::HdrParked, TextId::HdrFault};
    return kWords[static_cast<uint8_t>(_m.state)];
}

TextId UiController::faultText() const
{
    switch (_m.faultCode)
    {
        case 1:
            return TextId::FaultRa;
        case 2:
            return TextId::FaultDec;
        case 3:
            return TextId::FaultDriver;
        default:
            return TextId::FaultMount;
    }
}

void UiController::altAz(int &alt, int &az) const
{
    int32_t ha = _m.lstSeconds - _m.raSeconds;
    ha = (ha % 86400 + 86400) % 86400;
    const AltAz h = equatorialToHorizontal(ha / 3600.0f, _m.decArcSec / 3600.0f, _m.latArcSec / 3600.0f);
    alt = static_cast<int>(lroundf(h.altDeg));
    az = static_cast<int>(lroundf(h.azDeg)) % 360;
    if (az < 0)
        az += 360;
}

// One warning slot with a fixed priority: alert bar, header '!' and saver line all use it.
TextId UiController::warning() const
{
    if (faultActive())
        return faultText();
    if (!dateTimeSet())
    {
        if (_m.rebooted)
            return TextId::AlertRebooted;
        if (!_m.dateSet && !_m.timeSet)
            return TextId::AlertDateTime;
        return _m.dateSet ? TextId::AlertTime : TextId::AlertDate;
    }
    if (!_m.siteSet)  // then the rest of the setup, in the setup lock's order
        return TextId::AlertSite;
    if (!homeReady(_m))
        return TextId::AlertHome;
    if (_low)
        return TextId::AlertBelowMinAlt;
    return _m.unsaved ? TextId::AlertNotSaved : TextId::Count;
}

bool UiController::tick(uint32_t nowMs, const MountSnapshot &m)
{
    _now = nowMs;
    _wasConnecting = connecting();  // before the snapshot: a click queued with the first :XNM still only skips the step
    if (m.net.seen)
        _irisSeen = true;
    const MountState prev = _started ? _m.state : m.state;
    const TextId prevRow0 = _row0;
    const bool prevHome = homeReady(_m);
    _m = m;
    _motionPushed = false;
    if (!(m.supplySense && _settings.get(SettingId::Supply) == 0))
        for (uint8_t i = 0; i < 4; ++i)  // a manual Supply mirrors the firmware's voltage, so that is what gets stored
            if (kSupplyVolts[i] == m.supplyVoltage)
                _settings.set(SettingId::Supply, i + 1);
    // The steps rows mirror the mount's own steps/deg (EEPROM, :XSR/:XSD), taken when the mount's value changes: a set on
    // its way to the mount (SetStepsPerDeg) is not undone first, and the stored block's copy never reaches the mount.
    const long steps[2] = {lroundf(fabsf(m.stepsPerDeg[0]) * 10.0f), lroundf(fabsf(m.stepsPerDeg[1]))};
    for (uint8_t a = 0; a < 2; ++a)
    {
        const int16_t v = static_cast<int16_t>(steps[a] > 9999 ? 9999 : steps[a]);
        const SettingId id = a ? SettingId::DecSteps : SettingId::RaSteps;
        if (v > 0 && (!_stepsMirrored || v != _stepsSeen[a]))
        {
            if (_stepsMirrored && v != _settings.get(id))  // :XSR / :XSD (a set of the row cleared it already)
                clearLoadBaseline(a);
            _settings.set(id, v);
        }
        _stepsSeen[a] = v;
    }
    _stepsMirrored = true;
    // The DEC limit rows mirror the mount's own limits the same way (EEPROM, :XSDLU/:XSDLL, SetDecLimit).
    for (uint8_t a = 0; a < 2; ++a)
    {
        const long d = std::isfinite(m.decLimitDeg[a]) ? lroundf(fabsf(m.decLimitDeg[a])) : 0;
        const int16_t v = static_cast<int16_t>(d > 180 ? 180 : d);
        if (v > 0 && (!_decLimMirrored || v != _decLimSeen[a]))
            _settings.set(a ? SettingId::DecLimitDown : SettingId::DecLimitUp, v);
        _decLimSeen[a] = v;
    }
    _decLimMirrored = true;
    // Focus counts only while Iris reports it: an axis no longer counted falls back to RA (Adjust returns to Axes on the
    // options cell, where a turn moves nothing, whatever its state), and its Set home question goes back to the options.
    if (!axisFitted(m, _axis))
    {
        _axis = 0;
        if (_screen == Screen::Adjust)
            adjustAxes();
        if (_screen == Screen::SetHomeConfirm && !_homeAll)
            _screen = Screen::AdjustOptions;
    }
    if (!axisFitted(m, _picked))
        _picked = 0;
    if (m.hasTarget)  // the adapter reports the target only while slewing: keep the last one
        _haveTarget = true, _tgtRa = m.targetRaSeconds, _tgtDec = m.targetDecArcSec;
    _row0 = row0Label();
    if (!_started)
    {
        _started = true;
        _lastInputMs = nowMs;
        _bootMs = nowMs;
    }
    else if (_row0 != prevRow0 || (_screen == Screen::Menu && homeReady(m) != prevHome))  // M2: row 0 or Set|Go home changed
    {
        _ignoreArmed = true;
        _ignoreFrom = nowMs;
        if (_row0 == TextId::Stop)
            _menuSel = 0;
    }

    for (uint8_t i = 0; i < _inCount; ++i)
    {
        const Input &in = _inputs[i];
        if (in.kind == Input::Click)
            applyClick(in.ms);
        else if (in.kind == Input::Hold)
            applyHold(in.ms);
        else
            applyTurn(in.detents, in.extra, in.ms);
    }
    _inCount = 0;

    // Auto: apply the sensed choice once it is stable, never during a move (tracking is fine). After the inputs, so a
    // GoTo, Home, Park or move started by this very tick (the snapshot cannot show it yet) holds it back.
    if (m.supplySense && _settings.get(SettingId::Supply) == 0 && m.supplyAuto != 0 && m.supplyAuto != m.supplyVoltage &&
        !moving() && !_motionPushed)
        push(UiAction::Kind::SetSupplyVoltage, m.supplyAuto);

    // Start track (Settings > System): no longer at boot (setup is never ready then) but once, the first time setup
    // becomes ready, and only from idle; it does not wait for idle later, and readiness lost and back starts nothing.
    if (!_autoTrackDone && setupLock(m) == SetupLock::None)
    {
        _autoTrackDone = true;
        if (_settings.get(SettingId::TrackOnBoot) && m.state == MountState::Idle && !moving() && !_motionPushed && !faultActive())
            push(UiAction::Kind::TrackOn);
    }

    if (_stepLatch && (mountMoving() || !within(nowMs, _stepMs, kStepLatchMs)))  // the snapshot caught up, or the move was too short to show
        _stepLatch = false;
    if (_focusLatch && (m.focusMoving || mountMoving() || !within(nowMs, _stepMs, kStepLatchMs)))  // mountMoving: Motus's own focus
        _focusLatch = false;

    // Expire latches (after the inputs, which may carry older stamps), so a signed difference never
    // sees them again after 2^31 ms.
    if (_ignoreArmed && !within(nowMs, _ignoreFrom, kIgnoreMs))
        _ignoreArmed = false;
    if (_transient != TextId::Count && !within(nowMs, _transientFrom, _transientMs))
        _transient = TextId::Count;
    if (_message != TextId::Count && !within(nowMs, _messageFrom, _messageMs))
        _message = TextId::Count;

    const bool stopped = _transient == TextId::HdrStopped && within(nowMs, _transientFrom, _transientMs);
    if (prev == MountState::Slewing && m.state == MountState::Tracking && !stopped && _screen != Screen::Adjust)  // S8: GoTo ends tracking; STOP ends idle
    {
        showTransient(TextId::HdrArrived, kArrivedMs, nowMs);
        push(UiAction::Kind::Beep);
        push(UiAction::Kind::Beep);
    }

    const bool fault = faultActive();
    if (fault && !_faultSeen)  // S14: fault page over everything, motors stopped
    {
        _faultPage = true;
        _saver = false;
        push(UiAction::Kind::Stop);
        push(UiAction::Kind::BeepLong);
    }
    _faultSeen = fault;

    if (m.rebooted && !_rebootSeen)
        _screen = Screen::Rebooted;
    _rebootSeen = m.rebooted;

    // BELOW MIN ALT with 1 degree hysteresis: set below min, cleared at min + 1.
    bool low = false;
    if (m.state == MountState::Tracking && dateTimeSet())
    {
        int alt, az;
        altAz(alt, az);
        const int minAlt = _settings.get(SettingId::MinAlt);
        low = alt < minAlt || (_low && alt < minAlt + 1);
    }
    if (low && !_low)
        for (int i = 0; i < 3; ++i)
            push(UiAction::Kind::Beep);
    _low = low;

    // M3: saver only while idle or tracking (and the focus at rest), never over the fault page; leaves at once otherwise.
    if (_faultPage || (m.state != MountState::Idle && m.state != MountState::Tracking) || focusMoving())
    {
        if (_saver)
            wake();  // ended by motion as by input: the status screen, not the one it covered
    }
    else if (static_cast<int32_t>(nowMs - _lastInputMs) >= static_cast<int32_t>(kSaverMs))
    {
        _saver = true;
        _lastInputMs = nowMs - kSaverMs;  // keep the difference bounded across millis() wrap
    }

    HashCanvas h;
    render(h);
    if (_drawn && h.h == _hash)
        return false;
    _drawn = true;
    _hash = h.h;
    _canvas.clear();
    render(_canvas);
    return true;
}

// ---- rendering (v2 mockup layouts) ----

void UiController::render(Canvas &c) const
{
    if (_faultPage)
        renderFault(c);
    else if (_saver)
        renderSaver(c);
    else
        renderScreen(c);
}

void UiController::renderScreen(Canvas &c) const
{
    switch (_screen)
    {
        case Screen::Status:
            renderStatus(c);
            break;
        case Screen::Menu:
            renderMenu(c);
            break;
        case Screen::Rebooted:
            renderRebooted(c);
            break;
        case Screen::Editor:
            renderEdit(c);
            break;
        case Screen::PointConfirm:
            renderConfirm(c);
            break;
        case Screen::Refused:
            renderRefused(c);
            break;
        case Screen::ClearsSync:
            renderSmallConfirm(c, TextId::HdrSetup, t(TextId::ClearsSync));
            break;
        case Screen::Setup:
        case Screen::Settings:
        case Screen::AdjustOptions:
        case Screen::Motors:
        case Screen::MotorAxis:
        case Screen::System:
        case Screen::Saved:
            renderList(c);
            break;
        case Screen::Adjust:
            renderAdjust(c);
            break;
        case Screen::SetHomeConfirm:
        {
            char q[32];
            homeText(q, sizeof q - 1, _homeAll);
            strcat(q, "?");
            renderSmallConfirm(c, TextId::HdrHome, q);
            break;
        }
        case Screen::Network:
            renderNetwork(c);
            break;
        case Screen::Drivers:
            renderDrivers(c);
            break;
        case Screen::LoadCheck:
            renderLoadCheck(c);
            break;
        case Screen::LoadSaveConfirm:
            renderSmallConfirm(c, TextId::HdrLoadCheck, t(TextId::LoadSaveAsk));
            break;
    }
}

// Header: 6x10 text + dotted rule; '!' in the last column while a warning is active; only the
// fault page inverts it.
void UiController::header(Canvas &c, const char *left, const char *right, bool inverted) const
{
    const bool warn = !inverted && warning() != TextId::Count;
    if (inverted)
        c.box(0, 0, 127, 10);
    else
        c.dots(0, 127, 11);
    c.text(Font::F6x10, 1, 1, left, inverted);
    if (warn)
        c.text(Font::F6x10, 122, 1, "!", false);
    if (right && *right)
        c.text(Font::F6x10, static_cast<int16_t>((warn ? 121 : 127) - 6 * cols(right)), 1, right, inverted);
}

void UiController::bar(Canvas &c, int16_t y0, int16_t y1, int16_t ty, const char *s) const
{
    c.box(0, y0, 127, y1);
    center(c, Font::F6x10, ty, s, true);
}

// One footer scheme: STOP bar while moving (M1) or the focus moves, else a 2 s message, else the hint.
void UiController::footer(Canvas &c, const char *hint) const
{
    if (stopBar())
        bar(c, 53, 63, 54, t(TextId::FootStop));
    else if (messageActive())
        bar(c, 53, 63, 54, t(_message));
    else
    {
        c.dots(0, 127, 53);
        center(c, Font::F6x10, 54, hint, false);
    }
}

// The boot splash (kSplashMs after the first tick, on the status screen only; the knob and the safety rules work as
// always): OAC, the version, the board and whether this is an official release build.
void UiController::renderSplash(Canvas &c) const
{
    char l[32];
    center(c, Font::F6x10, 12, "OAC", false);
    snprintf(l, sizeof l, "%s", _fwVersion);
    center(c, Font::F6x10, 26, l, false);
    center(c, Font::F6x10, 40, _fwBoard, false);
    center(c, Font::F6x10, 54, t(_fwOfficial ? TextId::Official : TextId::CustomBuild), false);
}

// The Connecting step: Iris's first :XNM is awaited (nothing else on screen, the header's warning mark included).
void UiController::renderConnecting(Canvas &c) const
{
    center(c, Font::F6x10, 12, "OAC", false);
    center(c, Font::F6x10, 30, t(TextId::ConnectingIris), false);
    center(c, Font::F6x10, 54, t(TextId::FootSkip), false);
}

void UiController::renderStatus(Canvas &c) const
{
    if (splash())
        return renderSplash(c);
    if (connecting())
        return renderConnecting(c);
    char clock[16], l[64], a[24], b[24];
    const bool known = _m.timeSet;  // positions are meaningless without the time
    if (known)
        hms(clock, sizeof clock, _m.localSeconds);
    else
        strcpy(clock, "--:--:--");
    const bool transient = _transient != TextId::Count && within(_now, _transientFrom, _transientMs);
    header(c, t(transient ? _transient : stateWord()), clock);

    if (known)
    {
        int32_t ha = _m.lstSeconds - _m.raSeconds;
        while (ha >= 43200)
            ha -= 86400;
        while (ha < -43200)
            ha += 86400;
        const int32_t hv = ha < 0 ? -ha : ha;
        hms(a, sizeof a, _m.raSeconds);
        snprintf(l, sizeof l, "RA %s HA%c%02d:%02d", a, ha < 0 ? '-' : '+', (int)(hv / 3600), (int)(hv / 60 % 60));
        c.text(Font::F6x10, 0, 13, l, false);
        dms(a, sizeof a, _m.decArcSec, true);
        snprintf(l, sizeof l, "DE %s", a);
        c.text(Font::F6x10, 0, 23, l, false);
        int alt, az;
        altAz(alt, az);
        snprintf(l, sizeof l, "%s %c%02d%s  Az %03d%s", t(TextId::ShortAlt), alt < 0 ? '-' : '+', alt < 0 ? -alt : alt, kDeg, az, kDeg);
        c.text(Font::F6x10, 0, 33, l, false);
    }
    else
    {
        c.text(Font::F6x10, 0, 13, "RA --:--:-- HA --:--", false);
        snprintf(l, sizeof l, "DE --%s--'--\"", kDeg);
        c.text(Font::F6x10, 0, 23, l, false);
        snprintf(l, sizeof l, "%s --  Az ---%s", t(TextId::ShortAlt), kDeg);
        c.text(Font::F6x10, 0, 33, l, false);
    }

    const int off = _m.utcOffsetHours;
    if (_m.state == MountState::Slewing && _m.hasTarget)  // S7: target replaces LST while slewing
    {
        hms(a, sizeof a, _m.targetRaSeconds);
        dms(b, sizeof b, _m.targetDecArcSec, false);
        snprintf(l, sizeof l, "> %s %s", a, b);
    }
    else if (_m.state == MountState::Parking || _m.state == MountState::Homing)  // M7
        snprintf(l, sizeof l, "%s", t(_m.state == MountState::Parking ? TextId::ParkPos : TextId::HomePos));
    else
    {
        if (known)
            hms(a, sizeof a, _m.lstSeconds);
        else
            strcpy(a, "--:--:--");
        snprintf(l, sizeof l, "LST %s UTC%c%d", a, off < 0 ? '-' : '+', off < 0 ? -off : off);
    }
    c.text(Font::F6x10, 0, 43, l, false);

    const TextId w = warning();
    if (!stopBar() && w != TextId::Count)
        bar(c, 53, 63, 54, t(w));
    else
        footer(c, t(TextId::FootMenu));
}

void UiController::renderMenu(Canvas &c) const
{
    Item it[RowCount];
    for (uint8_t r = 0; r < RowCount; ++r)
    {
        const TextId lock = rowLock(r);
        const char *label = t(rowLabel(r));
        const char *tag = lock == TextId::MsgDateTimeFirst ? t(TextId::TagTime)
                          : lock == TextId::MsgSiteFirst   ? t(TextId::TagSite)
                          : lock == TextId::MsgHomeFirst   ? t(TextId::TagHome)
                                                           : "";
        if (*tag && cols(label) + 1 + cols(tag) <= 19)  // S6 tag right-aligned at column 19 when it fits
            row(it[r].s, sizeof it[r].s, label, tag);
        else
            snprintf(it[r].s, sizeof it[r].s, "%s", label);
        it[r].lock = lock != TextId::Count;
    }
    list(c, TextId::HdrMenu, it, RowCount, _menuSel);
}

// List screen: header, up to five 6x10 rows (four while the bottom bar shows), selection bar,
// locked rows dotted, scrollbar when the rows do not fit.
void UiController::list(Canvas &c, TextId title, const Item *it, uint8_t n, uint8_t sel, const char *right, bool hint) const
{
    header(c, t(title), right);
    const bool barShown = stopBar() || messageActive();
    const int vis = barShown || hint ? 4 : 5;  // the bottom bar or the footer covers the fifth row
    const int top = sel < vis ? 0 : sel - vis + 1;
    for (int i = 0; i < vis && top + i < n; ++i)
    {
        const uint8_t r = static_cast<uint8_t>(top + i);
        const int16_t y = static_cast<int16_t>(13 + 10 * i);
        const bool on = r == sel;
        if (on)
            c.box(0, y - 1, 121, y + 8);
        c.text(Font::F6x10, 2, y, it[r].s, on);
        if (it[r].lock)
            c.dots(2, static_cast<int16_t>(2 + 6 * cols(it[r].s) - 1), y + 9);
    }
    if (n > vis)  // scrollbar
    {
        const int bottom = barShown || hint ? 52 : 63, len = bottom - 11;
        const int h = (2 * len * vis + n) / (2 * n);
        const int y0 = 12 + ((len - h) * top * 2 + (n - vis)) / (2 * (n - vis));
        c.frame(124, 12, 127, static_cast<int16_t>(bottom));
        c.box(125, static_cast<int16_t>(y0), 126, static_cast<int16_t>(y0 + (h < 6 ? 6 : h) - 1));
    }
    if (barShown)
        footer(c, "");
}

void UiController::renderRebooted(Canvas &c) const
{
    header(c, t(TextId::HdrWarning), nullptr);
    c.frame(0, 17, 127, 49);
    center(c, Font::F6x10, 23, t(TextId::AlertRebooted), false);
    center(c, Font::F6x10, 35, t(TextId::DateTimeLost), false);
    footer(c, t(TextId::FootSetTime));
}

void UiController::renderFault(Canvas &c) const
{
    header(c, t(TextId::HdrFault), nullptr, true);
    c.frame(0, 17, 127, 49);
    center(c, Font::F6x10, 23, t(faultText()), false);
    center(c, Font::F6x10, 35, t(TextId::MotorsStopped), false);
    footer(c, t(TextId::FootOk));
}

void UiController::renderSaver(Canvas &c) const
{
    char l[48];
    if (_m.timeSet)
        hms(l, sizeof l, _m.localSeconds);
    else
        strcpy(l, "--:--:--");
    center(c, Font::F10x20, 6, l, false);
    center(c, Font::F6x10, 31, t(stateWord()), false);
    const TextId w = warning();
    if (w != TextId::Count)  // the warning replaces the RA/Dec line
        bar(c, 41, 51, 42, t(w));
    else
    {
        const int32_t d = _m.decArcSec < 0 ? -_m.decArcSec : _m.decArcSec;
        snprintf(l, sizeof l, "RA %02d:%02d DE%c%02d%s%02d", (int)(_m.raSeconds / 3600), (int)(_m.raSeconds / 60 % 60),
                 _m.decArcSec < 0 ? '-' : '+', (int)(d / 3600), kDeg, (int)(d / 60 % 60));
        center(c, Font::F6x10, 42, l, false);
    }
    center(c, Font::F6x10, 54, t(TextId::TurnToWake), false);
}

// Big-digit editor: header title + step, the value in 10x20 with the selected group inverted,
// sub-label, footer. Groups are runs of digits/letters, or a leading sign.
void UiController::renderEditor(Canvas &c, TextId title, TextId sub, TextId foot) const
{
    char s[24];
    _editor.format(s, sizeof s);
    uint8_t g0[6] = {}, g1[6] = {};
    uint8_t n = 0;
    for (uint8_t i = 0; s[i] && n < 6;)
    {
        if (i == 0 && (s[i] == '+' || s[i] == '-'))
        {
            g0[n] = 0;
            g1[n++] = 1;
            i = 1;
        }
        else if (isalnum(static_cast<unsigned char>(s[i])))
        {
            g0[n] = i;
            while (isalnum(static_cast<unsigned char>(s[i])))
                ++i;
            g1[n++] = i;
        }
        else
            ++i;
    }
    const uint8_t g = _editor.group() < n ? _editor.group() : 0;
    char step[8];
    snprintf(step, sizeof step, "%d/%d", g + 1, n);
    header(c, t(title), step);

    char part[24];
    const int16_t x0 = static_cast<int16_t>((128 - 10 * cols(s) + 1) / 2);
    snprintf(part, sizeof part, "%.*s", (int)g0[g], s);
    const int16_t xs = static_cast<int16_t>(x0 + 10 * cols(part));
    if (*part)
        c.text(Font::F10x20, x0, 14, part, false);
    snprintf(part, sizeof part, "%.*s", (int)(g1[g] - g0[g]), s + g0[g]);
    const int16_t xe = static_cast<int16_t>(xs + 10 * cols(part));
    c.box(static_cast<int16_t>(xs - 1), 13, xe, 34);
    c.text(Font::F10x20, xs, 14, part, true);
    if (s[g1[g]])
        c.text(Font::F10x20, xe, 14, s + g1[g], false);
    center(c, Font::F6x10, 38, t(sub), false);
    footer(c, t(foot));
}

}  // namespace core
