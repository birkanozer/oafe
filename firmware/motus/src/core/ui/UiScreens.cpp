// UiController, part 2: Point (GO / SYNC), Adjust, Setup and Settings screens.
// Safety (STOP while moving, fault page, saver, 500 ms click ignore) runs in UiController.cpp
// before any of these handlers.

#include <cmath>
#include <cstdio>
#include <cstring>
#include "core/CalendarMath.hpp"
#include "core/DriverCheck.hpp"
#include "core/ui/UiController.hpp"
#include "core/ui/UiDraw.hpp"
#include "core/ui/UiProtocol.hpp"

namespace core {

using namespace draw;

namespace {

constexpr float kBigJumpDeg = 5.0f;  // M5
const TextId kAxisNames[5] = {TextId::LabelRa, TextId::LabelDec, TextId::LabelAz, TextId::AxisFocus, TextId::LabelAlt};  // by axis id

int32_t wrapHalfDay(int32_t s)  // seconds -> (-43200, 43200]
{
    s %= 86400;
    if (s > 43200)
        s -= 86400;
    if (s <= -43200)
        s += 86400;
    return s;
}

}  // namespace

// renderDrivers() finds a result word as DrvUnknown + DriverHealth.
#define DRV_WORD(w, h) \
    static_assert(static_cast<int>(TextId::w) - static_cast<int>(TextId::DrvUnknown) == static_cast<int>(DriverHealth::h), #h)
DRV_WORD(DrvUnknown, Unknown);
DRV_WORD(DrvNotFitted, NotFitted);
DRV_WORD(DrvTest, Testing);
DRV_WORD(DrvNoUart, NoUart);
DRV_WORD(DrvOk, Ok);
DRV_WORD(DrvNoSample, NoSample);
DRV_WORD(DrvHot, Hot);
DRV_WORD(DrvOpenA, OpenA);
DRV_WORD(DrvOpenB, OpenB);
DRV_WORD(DrvOpenAB, OpenAB);
DRV_WORD(DrvReset, Reset);
DRV_WORD(DrvDrvErr, DrvErr);
DRV_WORD(DrvOvertemp, Overtemp);
DRV_WORD(DrvShortA, ShortA);
DRV_WORD(DrvShortB, ShortB);
#undef DRV_WORD
// renderLoadCheck() finds a verdict as LoadNormal + LoadVerdict - 1, a balance word as LoadBalanced + LoadBalance - 1.
static_assert(static_cast<int>(TextId::LoadOtherSupply) - static_cast<int>(TextId::LoadNormal)
                  == static_cast<int>(LoadVerdict::OtherSupply) - static_cast<int>(LoadVerdict::Normal),
              "verdict words");
static_assert(static_cast<int>(TextId::LoadHeavyMinus) - static_cast<int>(TextId::LoadBalanced)
                  == static_cast<int>(LoadBalance::HeavyMinus) - static_cast<int>(LoadBalance::Balanced),
              "balance words");

// ---- editors ----

void UiController::openEditor(Edit e, int32_t value, bool lastGroup)
{
    _edit = e;
    _fastPath = false;  // fast-path callers set it again after opening
    switch (e)
    {
        case Edit::PointRa:
            _editor.begin(FieldKind::RA, value);
            break;
        case Edit::PointDec:
            _editor.begin(FieldKind::Dec, value);
            break;
        case Edit::Date:
            _editor.begin(FieldKind::Date, value);
            break;
        case Edit::Time:
            _editor.begin(FieldKind::Time, value);
            break;
        case Edit::Utc:
            _editor.begin(FieldKind::Int, value, -12, 14);
            break;
        case Edit::Lat:
        case Edit::Lon:  // S10: hemisphere letter as the last group
            _editor.begin(e == Edit::Lat ? FieldKind::Latitude : FieldKind::Longitude, value);
            _editor.setLetters(letter(true, e == Edit::Lat), letter(false, e == Edit::Lat));
            break;
        case Edit::MinAlt:
        {
            const SettingRow &r = settingRow(SettingId::MinAlt);
            _editor.begin(FieldKind::Int, value, r.min, r.max);
            break;
        }
    }
    if (lastGroup)
        while (!_editor.click())
        {
        }
    _screen = Screen::Editor;
}

void UiController::editorDone()
{
    _pendingN = 0;  // a "Sure?" left by STOP or the fault page must never ride along with a new edit
    const int32_t v = _editor.value();
    switch (_edit)
    {
        case Edit::PointRa:
            _ra = v;
            openEditor(Edit::PointDec, _dec);
            break;
        case Edit::PointDec:
            _dec = v;
            openPointConfirm();
            break;
        case Edit::Date:
            if (_fastPath)  // S1a: then the time; both applied together
            {
                _pendingFirst = v;
                openEditor(Edit::Time, _m.localSeconds);
                _fastPath = true;
            }
            else
            {
                pend(UiAction::Kind::SetDate, v);
                commit(Screen::Setup);
            }
            break;
        case Edit::Time:
            if (_fastPath)
            {
                pend(UiAction::Kind::SetDate, _pendingFirst);
                pend(UiAction::Kind::SetTime, v);
                commit(Screen::Status);
            }
            else
            {
                pend(UiAction::Kind::SetTime, v);
                commit(Screen::Setup);
            }
            break;
        case Edit::Utc:
            pend(UiAction::Kind::SetUtcOffset, v);
            commit(Screen::Setup);
            break;
        case Edit::Lat:
            if (_fastPath)  // the SET SITE bar: then the longitude, on its last group too; both applied together
            {
                _pendingFirst = v;
                openEditor(Edit::Lon, _m.lonArcSec, !_m.siteDefault);
                _fastPath = true;
                break;
            }
            pend(UiAction::Kind::SetLatitude, v);
            commit(Screen::Setup);
            break;
        case Edit::Lon:
            if (_fastPath)
                pend(UiAction::Kind::SetLatitude, _pendingFirst);
            pend(UiAction::Kind::SetLongitude, v);
            commit(_fastPath ? Screen::Status : Screen::Setup);
            break;
        case Edit::MinAlt:
            _settings.set(SettingId::MinAlt, v);
            _screen = Screen::Settings;
            break;
    }
}

// S3: hold = previous group; on the first group, back to the previous editor or out.
void UiController::editorBack()
{
    if (!_editor.back())
        return;
    switch (_edit)
    {
        case Edit::PointDec:
            _dec = _editor.value();
            openEditor(Edit::PointRa, _ra, true);
            break;
        case Edit::Time:
            if (_fastPath)
            {
                openEditor(Edit::Date, _pendingFirst, true);
                _fastPath = true;
            }
            else
                _screen = Screen::Setup;
            break;
        case Edit::Date:
            if (_fastPath)
                openMenu();
            else
                _screen = Screen::Setup;
            break;
        case Edit::Lat:  // the SET SITE bar's latitude: the menu, as Date's (a status click would reopen the editor)
            if (_fastPath)
                openMenu();
            else
                _screen = Screen::Setup;
            break;
        case Edit::Lon:
            if (_fastPath)
            {
                openEditor(Edit::Lat, _pendingFirst, true);
                _fastPath = true;
            }
            else
                _screen = Screen::Setup;
            break;
        case Edit::Utc:
            _screen = Screen::Setup;
            break;
        case Edit::MinAlt:
            _screen = Screen::Settings;
            break;
        case Edit::PointRa:
            openMenu();
            break;
    }
}

// The one place setup values reach the mount. After a Sync, a date, time, UTC offset or longitude
// change asks "Clears Sync. Sure?" first and is applied only on yes (S5).
void UiController::commit(Screen ret)
{
    bool ask = false;
    for (uint8_t i = 0; i < _pendingN; ++i)
        ask |= _pending[i].kind != UiAction::Kind::SetLatitude;
    if (ask && _m.synced)
    {
        _ret = ret;
        _screen = Screen::ClearsSync;
        return;
    }
    for (uint8_t i = 0; i < _pendingN; ++i)
        push(_pending[i].kind, _pending[i].a);
    _pendingN = 0;
    _screen = ret;
}

// S4/S9: GoTo safety gates (date and time are set: the row is locked otherwise). Also re-run at the GO click.
void UiController::evalGoto()
{
    const CalendarDate utc = localToUtcDate({_m.year, _m.month, _m.day}, _m.localSeconds, _m.utcOffsetHours);
    const int32_t utcSec = ((_m.localSeconds - _m.utcOffsetHours * 3600) % 86400 + 86400) % 86400;
    const float ra = _ra / 3600.0f, dec = _dec / 3600.0f, lst = _m.lstSeconds / 3600.0f, lat = _m.latArcSec / 3600.0f;
    _check = gotoTargetCheck(_m, _ra, _dec, _settings.get(SettingId::MinAlt));  // the same check as LX200 :MS
    const AltAz h = equatorialToHorizontal(lst - ra, dec, lat);
    _alt = static_cast<int>(lroundf(h.altDeg));
    _az = static_cast<int>(lroundf(h.azDeg)) % 360;
    if (_az < 0)
        _az += 360;
    float sra = 0, sdec = 0;
    sunRaDec(utc.year, utc.month, utc.day, utcSec / 3600.0f, sra, sdec);
    const float sun = angularSeparationDeg(ra, dec, sra, sdec);
    _sun = std::isfinite(sun) ? static_cast<int>(lroundf(sun)) : 0;
}

// The Point confirm screen: GO selected, armed 600 ms later. The SYNC offset is worked out here, the
// GO checks run again at the click (evalGoto), so a refusal only shows when GO is clicked.
void UiController::openPointConfirm()
{
    evalGoto();
    _dRa = wrapHalfDay(_ra - _m.raSeconds);
    _dDec = _dec - _m.decArcSec;
    _bigJump = angularSeparationDeg(_m.raSeconds / 3600.0f, _m.decArcSec / 3600.0f, _ra / 3600.0f, _dec / 3600.0f) > kBigJumpDeg;
    _pointSync = false;
    _screenFrom = _now;
    _screen = Screen::PointConfirm;
}

// ---- list screens ----

uint8_t UiController::items(Item *out) const
{
    uint8_t n = 0;
    auto add = [&](const char *label, const char *value, bool lock) {
        if (n >= kItems)
            return;  // a list grew past kItems: its last rows are cut, never written past the caller's array
        if (value)
            row(out[n].s, sizeof out[n].s, label, value);
        else
            snprintf(out[n].s, sizeof out[n].s, "%s", label);
        out[n++].lock = lock;
    };
    char v[24];
    switch (_screen)
    {
        case Screen::Setup:
            if (_m.dateSet)
                formatEdit(v, sizeof v, FieldKind::Date, _m.year * 10000 + _m.month * 100 + _m.day);
            else
                strcpy(v, "----------");
            add(t(TextId::Date), v, false);
            if (_m.timeSet)
                formatEdit(v, sizeof v, FieldKind::Time, _m.localSeconds);
            else
                strcpy(v, "--:--:--");
            add(t(TextId::Time), v, false);
            formatEdit(v, sizeof v, FieldKind::Int, _m.utcOffsetHours);
            add(t(TextId::UtcOffset), v, false);
            formatEdit(v, sizeof v, FieldKind::Latitude, _m.latArcSec);
            add(t(TextId::Latitude), v, false);
            polarText(v, sizeof v);
            add(t(TextId::PolarAlt), v, false);  // kPolarRow: read-only, a click does nothing
            formatEdit(v, sizeof v, FieldKind::Longitude, _m.lonArcSec);
            add(t(TextId::Longitude), v, false);
            break;
        case Screen::Settings:
            add(t(TextId::Setup), nullptr, false);  // Date, time, UTC offset, position live under Settings
            for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)  // the table's Settings rows (row = id + 1)
            {
                const SettingRow &r = settingRow(static_cast<SettingId>(i));
                if (r.group != SettingGroup::Settings || (r.id == SettingId::Language && rowShift()))
                    continue;
                if (r.id == SettingId::Supply)
                    supplyText(v, sizeof v);  // the applied and measured voltage, not just the choice
                else if (r.type == SettingType::Int)  // S16: 0 not +0
                    snprintf(v, sizeof v, "%d%s", (int)_settings.get(r.id), strcmp(r.unit, "deg") == 0 ? kDeg : r.unit);
                else
                    snprintf(v, sizeof v, "%s", settingChoice(r.id, _settings.get(r.id), lang()));
                add(t(r.label), v, false);
            }
            add(t(TextId::NetworkRow), nullptr, false);  // kNetworkRow
            add(t(TextId::DriversRow), nullptr, false);  // kDriversRow
            add(t(TextId::MotorsRow), nullptr, false);  // motorsRow()
            add(t(TextId::SystemRow), nullptr, false);  // systemRow()
            break;
        case Screen::System:  // the System rows (one with no choice is not shown), then the firmware's build
            for (uint8_t i = 0; i < kItems - 5; ++i)  // room for Updates, the three build lines and Back
            {
                const SettingId id = systemSetting(i);
                if (id == SettingId::Count)
                    break;
                add(t(settingRow(id).label), settingChoice(id, _settings.get(id), lang()), false);
            }
            add(t(TextId::UpdatesRow), channelShown() < 0 ? "-" : t(channelShown() ? TextId::UpdBeta : TextId::UpdStable),
                !netsFresh(_m.net));  // Iris's channel (:XNC): a click switches it
            snprintf(v, sizeof v, "Motus %s", _fwVersion);  // "OAC Motus " + a 15-char version would not fit
            add(v, nullptr, false);
            add(_fwBoard, nullptr, false);
            add(t(_fwOfficial ? TextId::Official : TextId::CustomBuild), nullptr, false);
            break;
        case Screen::Saved:  // Iris's saved networks, the joined one marked
            for (uint8_t i = 0; i < _m.net.nets && netsFresh(_m.net); ++i)
            {
                if ((_m.net.joinedBits >> i) & 1)  // a list row holds 19 columns (the selection box); the mark takes one
                    snprintf(v, sizeof v, "*%.18s", _m.net.net[i]);
                else
                    snprintf(v, sizeof v, "%.19s", _m.net.net[i]);
                add(v, nullptr, false);
            }
            if (n == 0)
                add(t(TextId::NetNoneSaved), nullptr, false);
            break;
        case Screen::Motors:  // MotorConfig order
            for (uint8_t i = 0; i < kMotors; ++i)
                add(t(kAxisNames[kMotorAxisId[i]]), nullptr, false);
            break;
        case Screen::MotorAxis:  // locked unless the mount is idle (a set is refused then anyway)
            for (uint8_t i = 0; i < motorPageRows(); ++i)  // its rows, its backlash row, its limit rows, then its load rows
            {
                const SettingId id = motorRow(i);
                const SettingRow &r = settingRow(id);
                const int val = (_rowEdit && _sel == i) ? _rowVal : _settings.get(id);
                if (r.type == SettingType::Int && r.decimals == 1)  // integer maths: no float printf on the board
                    snprintf(v, sizeof v, "%s%d.%d%s", _rowEdit && _sel == i ? ">" : "", val / 10, val % 10, r.unit);
                else if (r.type == SettingType::Int && r.decimals == 2)  // the RA limits (never negative)
                    snprintf(v, sizeof v, "%s%d.%02d%s", _rowEdit && _sel == i ? ">" : "", val / 100, val % 100, r.unit);
                else if (r.type == SettingType::Int)
                    snprintf(v, sizeof v, "%s%d%s", _rowEdit && _sel == i ? ">" : "", val, r.unit);
                else
                    snprintf(v, sizeof v, "%s", settingChoice(id, val, lang()));
                add(t(r.label), v, (isBacklashRow(id) || isLimitRow(id) || isLoadRow(id)) ? moving() : motorLocked());
            }
            break;
        case Screen::AdjustOptions:
            snprintf(v, sizeof v, t(TextId::AxisRow), t(kAxisNames[_axis]));
            add(v, nullptr, false);
            homeText(v, sizeof v, false);
            add(v, nullptr, optionLock(1) != TextId::Count);
            add(t(TextId::SetHomeAll), nullptr, optionLock(2) != TextId::Count);
            add(t(TextId::GoHome), nullptr, optionLock(3) != TextId::Count);
            break;
        default:
            break;
    }
    add(t(TextId::Back), nullptr, false);
    return n;
}

void UiController::supplyText(char *out, size_t n) const
{
    const int tenths = (_m.supplyMv + 50) / 100;  // measured, one decimal (integer maths: no float printf)
    const int applied = _m.supplyVoltage;
    if (_settings.get(SettingId::Supply) == 0)  // Auto: the applied choice and the measurement (row width: 12 EN, 11 TR)
    {
        if (tenths && applied)
            snprintf(out, n, "%s %d %d.%d", t(TextId::SupplyAuto), applied, tenths / 10, tenths % 10);
        else if (tenths)
            snprintf(out, n, "%s %d.%dV", t(TextId::SupplyAuto), tenths / 10, tenths % 10);
        else if (applied)
            snprintf(out, n, "%s %d --", t(TextId::SupplyAuto), applied);
        else
            snprintf(out, n, "%s --", t(TextId::SupplyAuto));
    }
    else if (tenths)
        snprintf(out, n, "%d V (%d.%d)", supplyVolts(), tenths / 10, tenths % 10);
    else
        snprintf(out, n, "%d V", supplyVolts());
}

void UiController::clickList(uint32_t nowMs)
{
    Item it[kItems];
    const uint8_t n = items(it);
    if (_sel >= n)
        _sel = static_cast<uint8_t>(n - 1);
    if (it[_sel].lock)
    {
        push(UiAction::Kind::BeepError);
        showMessage(_screen == Screen::AdjustOptions ? optionLock(_sel)
                    : _screen == Screen::MotorAxis   ? TextId::MsgStopFirst
                    : _screen == Screen::System      ? netsLock()  // the Updates row without Iris, or an older one
                                                     : faultText(),
                    kMessageMs, nowMs);
        return;
    }
    clickTick();
    if (_sel == n - 1)  // Back: one level up, like a long press
        return holdScreen();
    switch (_screen)
    {
        case Screen::Setup:
            clickSetup(_sel);
            break;
        case Screen::Settings:
            clickSettings(_sel);
            break;
        case Screen::AdjustOptions:
            clickAdjustOptions(_sel);
            break;
        case Screen::Motors:
            _motor = _sel;
            _sel = 0;
            _rowEdit = false;
            _screen = Screen::MotorAxis;
            break;
        case Screen::MotorAxis:
            clickMotorAxis(_sel);
            break;
        case Screen::System:
            clickSystem(_sel);
            break;
        case Screen::Saved:  // a name: Iris joins it (refused there while it cannot, see docs); "None saved" does nothing
            if (_sel < _m.net.nets && netsFresh(_m.net))
            {
                push(UiAction::Kind::JoinNet, _sel);
                showMessage(TextId::NetJoinAsked, kMessageMs, nowMs);
            }
            break;
        default:
            break;
    }
}

SettingId UiController::motorRow(uint8_t row) const
{
    if (row > kMotorRows[_motor] + kMotorLimitRows[_motor])
        return static_cast<SettingId>(static_cast<uint8_t>(SettingId::RaLoadF) + 2 * _motor
                                      + (row - kMotorRows[_motor] - kMotorLimitRows[_motor] - 1));
    if (row > kMotorRows[_motor])  // the limit rows, after the backlash row
        return static_cast<SettingId>(static_cast<uint8_t>(kMotorLimitFirst[_motor]) + (row - kMotorRows[_motor] - 1));
    if (row == kMotorRows[_motor])
        return kMotorBacklash[_motor];
    return static_cast<SettingId>(static_cast<uint8_t>(kMotorFirst[_motor]) + row);
}

SettingId UiController::systemSetting(uint8_t row) const
{
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
    {
        const SettingRow &r = settingRow(static_cast<SettingId>(i));
        if (r.group != SettingGroup::System || r.max <= r.min)
            continue;
        if (row-- == 0)
            return r.id;
    }
    return SettingId::Count;
}

uint8_t UiController::systemSettings() const
{
    uint8_t n = 0;
    while (systemSetting(n) != SettingId::Count)
        ++n;
    return n;
}

// A System row cycles its choice, the Updates row Iris's channel; the version, board and build lines do nothing.
void UiController::clickSystem(uint8_t row)
{
    const SettingId id = systemSetting(row);
    if (id != SettingId::Count)
        applySetting(id, _settings.next(id));
    else if (row == systemSettings())  // locked without Iris (clickList said so)
        push(UiAction::Kind::SetChannel, channelShown() == 1 ? 0 : 1);
}

// A choice row cycles at once; a number row opens its edit (turn, click saves, hold cancels).
void UiController::clickMotorAxis(uint8_t row)
{
    const SettingId id = motorRow(row);
    if (settingRow(id).type != SettingType::Int)
    {
        applySetting(id, _settings.next(id));
        return;
    }
    _rowVal = _settings.get(id);
    _rowEdit = true;
}

// Adjust options: 0 Axis, 1 Set <AXIS> home, 2 Set home all, 3 Go home (then Back). Sync on target is gone
// (v0.20): Point > SYNC and the phone sync. The locks match the rows' dots.
TextId UiController::optionLock(uint8_t row) const
{
    switch (row)
    {
        case 1:  // the markers: only while nothing moves or tracks
        case 2:
            return _m.state == MountState::Idle ? TextId::Count : TextId::MsgStopFirst;
        case 3:  // from idle or tracking, no clock or site needed: home on every counted axis
            return faultActive() ? faultText() : homeReady(_m) ? TextId::Count : TextId::MsgHomeFirst;
        default:
            return TextId::Count;
    }
}

// The check moves every motor and owns the drivers' chopper: only from idle. A boot driver fault (1-3) does not lock it,
// so the silent driver reads No UART here; any other fault does.
TextId UiController::driversLock() const
{
    if (_m.state == MountState::Idle && _m.faultCode <= 3)
        return TextId::Count;
    return faultActive() ? faultText() : TextId::MsgStopFirst;
}

void UiController::clickAdjustOptions(uint8_t r)
{
    switch (r)
    {
        case 0:
            if (!nextAxis(1))
                _axis = 0;  // wraps (RA is always fitted)
            _picked = _axis;
            break;
        case 1:
        case 2:
            _homeAll = r == 2;
            _screen = Screen::SetHomeConfirm;
            break;
        default:
            push(UiAction::Kind::GoHome);
            _screen = Screen::Status;
            break;
    }
}

bool UiController::nextAxis(int8_t dir)
{
    int8_t i = 0;
    while (kAxisOrder[i] != _axis)
        ++i;
    do
        i = static_cast<int8_t>(i + dir);
    while (i >= 0 && i < kAxes && !axisFitted(_m, kAxisOrder[i]));
    if (i < 0 || i == kAxes)
        return false;
    _axis = kAxisOrder[i];
    return true;
}

void UiController::homeText(char *out, size_t n, bool all) const
{
    if (all)
        snprintf(out, n, "%s", t(TextId::SetHomeAll));
    else
        snprintf(out, n, t(TextId::SetHomeAxis), t(kAxisNames[_axis]));
}

// Turn on Adjust. Axes: the cursor walks the fitted axes and the options cell, stopping at the ends; Step: the axis's size
// list, stopping at its ends; Move: one step size per detent (detents of one tick merge into one move). Only Move moves
// an axis, and never one whose driver failed.
void UiController::turnAdjust(int8_t detents, uint32_t nowMs)
{
    if (_adj == AdjState::Axes)
    {
        for (int d = detents; d > 0 && !_cell; --d)
            _cell = !nextAxis(1);
        for (int d = detents; d < 0; ++d)
        {
            if (!_cell)
            {
                if (!nextAxis(-1))
                    break;
                continue;
            }
            _cell = false;  // back from the cell onto the last fitted axis
            _axis = kAxisOrder[kAxes - 1];
            if (!axisFitted(_m, _axis))
                nextAxis(-1);
        }
        return;
    }
    if (_adj == AdjState::Step)
    {
        const int s = _stepSel[_axis] + detents, n = angleCount(_axis);
        _stepSel[_axis] = static_cast<uint8_t>(s < 0 ? 0 : (s >= n ? n - 1 : s));
        return;
    }
    if (axisFaulted())
    {
        push(UiAction::Kind::BeepError);
        showMessage(_axis == 4 ? TextId::FaultAlt : TextId::FaultDriver, kMessageMs, nowMs);
        return;
    }
    push(UiAction::Kind::MoveAngle, detents * stepSize(), _axis);
    (_axis == 3 ? _focusLatch : _stepLatch) = true;  // a click in the same tick must stop this move, not cycle the axis
    _stepMs = nowMs;
}

void UiController::clickSetup(uint8_t r)
{
    switch (r)
    {
        case 0:
            openDateEditor();  // S1b: prefilled from the mount or the last saved date
            break;
        case 1:
            openEditor(Edit::Time, _m.localSeconds);
            break;
        case 2:
            openEditor(Edit::Utc, _m.utcOffsetHours);
            break;
        case 3:
            openEditor(Edit::Lat, _m.latArcSec);
            break;
        case kPolarRow:  // read-only: follows the latitude
            break;
        default:
            openEditor(Edit::Lon, _m.lonArcSec);
            break;
    }
}

// Polar alt: |latitude| to 0.1 degree (the mount's polar axis elevation), integer maths.
void UiController::polarText(char *out, size_t n) const
{
    const int32_t a = _m.latArcSec < 0 ? -_m.latArcSec : _m.latArcSec;
    const int32_t tenths = (a + 180) / 360;
    snprintf(out, n, "%d.%d%s", (int)(tenths / 10), (int)(tenths % 10), kDeg);
}

void UiController::clickSettings(uint8_t r)
{
    if (r == 0)  // Setup
    {
        _sel = 0;
        _screen = Screen::Setup;
        return;
    }
    r = static_cast<uint8_t>(r + rowShift());  // the list's row as counted with the Language row
    if (r == kNetworkRow)
    {
        _screen = Screen::Network;
        return;
    }
    if (r == kDriversRow)
    {
        _sel = 0;
        _screen = Screen::Drivers;
        return;
    }
    if (r == systemRow())
    {
        _sel = 0;
        _screen = Screen::System;
        return;
    }
    if (r == motorsRow())
    {
        _sel = 0;
        _screen = Screen::Motors;
        return;
    }
    const SettingId id = static_cast<SettingId>(r - 1);
    switch (id)
    {
        case SettingId::MinAlt:
            openEditor(Edit::MinAlt, _settings.get(id));
            break;
        case SettingId::Supply:  // Auto, then the applied value and on round the four, back to Auto at the start
        {
            int i = 0;  // a value that is not a choice counts as the last one (24 V)
            while (i < 3 && kSupplyVolts[i] != supplyVolts())
                ++i;
            int idx;  // next manual choice, 0..3
            bool toAuto = false;
            if (_settings.get(id) == 0)
            {
                idx = _m.supplySense ? i : 0;  // leaving Auto changes nothing (no sense input: Auto is only a stand-in, go to 12)
                _supplyOrigin = static_cast<uint8_t>(idx);
            }
            else
            {
                idx = (i + 1) % 4;
                toAuto = _m.supplySense && idx == _supplyOrigin;  // no Auto without a sense input
            }
            _settings.set(id, toAuto ? 0 : idx + 1);
            if (!toAuto && kSupplyVolts[idx] != _m.supplyVoltage)
                push(UiAction::Kind::SetSupplyVoltage, kSupplyVolts[idx]);
            break;
        }
        default:
            _settings.set(id, _settings.next(id));
            break;
    }
}

int32_t UiController::stepSize() const
{
    return kAngleTable[_axis][_stepSel[_axis]];
}

char UiController::letter(bool positive, bool lat) const
{
    // One ASCII letter per language file (TR K/G/D/B)
    return t(lat ? (positive ? TextId::LtrNorth : TextId::LtrSouth) : (positive ? TextId::LtrEast : TextId::LtrWest))[0];
}

// The editor's own text for a value, so the Setup list and the editor always match.
void UiController::formatEdit(char *out, size_t n, FieldKind k, int32_t v) const
{
    FieldEditor e;
    e.begin(k, v, -12, 14);
    if (k == FieldKind::Latitude || k == FieldKind::Longitude)
        e.setLetters(letter(true, k == FieldKind::Latitude), letter(false, k == FieldKind::Latitude));
    e.format(out, n);
}

// ---- rendering ----

void UiController::renderEdit(Canvas &c) const
{
    static const TextId kHms[] = {TextId::SubHours, TextId::SubMinutes, TextId::SubSeconds};
    static const TextId kDms[] = {TextId::SubSign, TextId::SubDegrees, TextId::SubMinutes, TextId::SubSeconds};
    static const TextId kDate[] = {TextId::SubYear, TextId::SubMonth, TextId::SubDay};
    static const TextId kUtc[] = {TextId::SubSign, TextId::SubHours};
    static const TextId kLat[] = {TextId::SubDegrees, TextId::SubMinutes, TextId::SubNorthSouth};
    static const TextId kLon[] = {TextId::SubDegrees, TextId::SubMinutes, TextId::SubEastWest};
    static const TextId kDeg1[] = {TextId::SubSign, TextId::SubDegrees};
    const TextId *sub = kHms;
    uint8_t n = 3;
    TextId title = TextId::HdrSetupDate, last = TextId::FootSave;
    switch (_edit)
    {
        case Edit::PointRa:
            title = TextId::HdrPointRa;
            last = TextId::FootNextBack;
            break;
        case Edit::PointDec:
            title = TextId::HdrPointDec;
            sub = kDms, n = 4, last = TextId::FootCheck;
            break;
        case Edit::Date:
            sub = kDate;
            if (_fastPath)
                last = TextId::FootNextBack;
            break;
        case Edit::Time:
            title = TextId::HdrSetupTime;
            break;
        case Edit::Utc:
            title = TextId::HdrSetupUtc, sub = kUtc, n = 2;
            break;
        case Edit::Lat:
            title = TextId::HdrSetupLat, sub = kLat;
            if (_fastPath)
                last = TextId::FootNextBack;
            break;
        case Edit::Lon:
            title = TextId::HdrSetupLon, sub = kLon;
            break;
        case Edit::MinAlt:
            title = TextId::HdrMinAlt, sub = kDeg1, n = 2;
            break;
    }
    const uint8_t g = _editor.group() < n ? _editor.group() : n - 1;
    renderEditor(c, title, sub[g], g == n - 1 ? last : TextId::FootNextBack);
}

void UiController::renderList(Canvas &c) const
{
    Item it[kItems];
    const uint8_t n = items(it);
    if (_screen == Screen::System)
        return list(c, TextId::HdrSystem, it, n, _sel < n ? _sel : n - 1);
    if (_screen == Screen::Saved)
        return list(c, TextId::HdrNetwork, it, n, _sel < n ? _sel : n - 1);
    if (_screen == Screen::Motors || _screen == Screen::MotorAxis)
        return list(c, TextId::HdrMotors, it, n, _sel < n ? _sel : n - 1,
                    _screen == Screen::MotorAxis ? t(kAxisNames[kMotorAxisId[_motor]]) : nullptr);
    const TextId title = _screen == Screen::Setup ? TextId::HdrSetup : (_screen == Screen::AdjustOptions ? TextId::HdrAdjust : TextId::HdrSettings);
    list(c, title, it, n, _sel < n ? _sel : n - 1);
}

// Point confirm: the target, what GO or SYNC would do, and the GO | SYNC selector the knob turns.
// The click bar appears once armed (600 ms).
void UiController::renderConfirm(Canvas &c) const
{
    char l[48], a[24], b[24];
    header(c, t(TextId::HdrPoint), t(TextId::HdrConfirm));
    hms(a, sizeof a, _ra);
    dms(b, sizeof b, _dec, true);
    const bool armed = !within(_now, _screenFrom, kArmMs);
    int16_t top = 42;  // selector row
    if (!_pointSync)
    {
        snprintf(l, sizeof l, "RA %s", a);
        c.text(Font::F6x10, 0, 13, l, false);
        snprintf(l, sizeof l, "DE %s", b);
        c.text(Font::F6x10, 0, 23, l, false);
        // S4: direction sanity check.
        snprintf(l, sizeof l, "%s%c%02d%s Az%03d%s %s%d", t(TextId::ShortAlt), _alt < 0 ? '-' : '+', _alt < 0 ? -_alt : _alt, kDeg, _az, kDeg,
                 t(TextId::ShortSun), _sun);
        c.text(Font::F6x10, 0, 33, l, false);
    }
    else
    {
        // M5: the offset; above 5 degrees a "BIG JUMP" frame.
        const int32_t ra = _dRa < 0 ? -_dRa : _dRa, de = _dDec < 0 ? -_dDec : _dDec;
        char off[32];
        snprintf(off, sizeof off, "dRA%c%d:%02d dDE%c%d%s", _dRa < 0 ? '-' : '+', (int)(ra / 3600), (int)(ra / 60 % 60), _dDec < 0 ? '-' : '+',
                 (int)((de + 1800) / 3600), kDeg);
        if (cols(off) + 1 + cols(t(TextId::ShortMove)) <= 21)
            snprintf(l, sizeof l, "%s %s", t(TextId::ShortMove), off);
        else
            snprintf(l, sizeof l, "%s", off);
        if (_bigJump)
        {
            char both[48];
            snprintf(both, sizeof both, "%s %s", a, b);
            c.text(Font::F6x10, 0, 13, both, false);
            c.text(Font::F6x10, 0, 22, l, false);
            c.frame(0, 30, 127, 41);
            center(c, Font::F6x10, 31, t(TextId::BigJump), false);
            top = 43;
        }
        else
        {
            char line[32];
            snprintf(line, sizeof line, "RA %s", a);
            c.text(Font::F6x10, 0, 13, line, false);
            snprintf(line, sizeof line, "DE %s", b);
            c.text(Font::F6x10, 0, 23, line, false);
            c.text(Font::F6x10, 0, 33, l, false);
        }
    }
    // Selector: two cells, the chosen one inverted.
    for (int i = 0; i < 2; ++i)
    {
        const bool on = (i == 1) == _pointSync;
        const int16_t x0 = i ? 65 : 0, x1 = i ? 127 : 62;
        const char *label = t(i ? TextId::HdrSync : TextId::ChoiceGo);
        if (on)
            c.box(x0, top, x1, 52);
        else
            c.frame(x0, top, x1, 52);
        c.text(Font::F6x10, static_cast<int16_t>(x0 + (x1 - x0 + 1 - 6 * cols(label)) / 2), 43, label, on);
    }
    if (armed && !stopBar() && !messageActive())
        bar(c, 53, 63, 54, t(_pointSync ? TextId::ClickSync : TextId::ClickGo));
    else
        footer(c, t(TextId::FootCancel));
}

void UiController::stepText(char *out, size_t n) const
{
    angleText(out, n, _axis, stepSize());
}

// Adjust: axis (header), position, step size (an angle, Focus mm: core/AngleMove), the strip. The inverted part is what
// the knob acts on: the strip's cell (Axes), the Step line, the Pos line (Move). On the options cell: what the options
// hold in place of Pos and Step.
void UiController::renderAdjust(Canvas &c) const
{
    char l[64], v[24];
    // STOPPED stays on this page, but not on the options cell (the header is too narrow for both texts)
    const bool own =
        !_cell && _transient == TextId::HdrStopped && within(_now, _transientFrom, _transientMs);
    header(c, t(own ? _transient : TextId::HdrAdjust), t(_cell ? TextId::Options : kAxisNames[_axis]));
    // The counted axes in display order, then the options cell; the selection inverted. 4 px gaps: 118 px with FOCUS (the
    // longest focus name of the five languages), so no short name is needed.
    auto strip = [&](int16_t y) {
        int16_t x = 2;
        for (uint8_t i = 0; i < kAxes; ++i)
        {
            const uint8_t a = kAxisOrder[i];
            if (!axisFitted(_m, a))
                continue;
            const char *name = t(kAxisNames[a]);
            const int16_t w = static_cast<int16_t>(6 * cols(name));
            const bool on = _adj == AdjState::Axes && !_cell && a == _axis;
            if (on)
                c.box(static_cast<int16_t>(x - 1), static_cast<int16_t>(y - 1), static_cast<int16_t>(x + w), static_cast<int16_t>(y + 8));
            c.text(Font::F6x10, x, y, name, on);
            x = static_cast<int16_t>(x + w + 4);
        }
        // The menu sign (three 5 px lines; F6x10 has no such glyph). Selected: the cell filled around the lines.
        int16_t top = static_cast<int16_t>(y - 1);
        for (int16_t ly = static_cast<int16_t>(y + 1); ly <= y + 7; ly = static_cast<int16_t>(ly + 3))
        {
            if (!_cell)
            {
                c.box(x, ly, static_cast<int16_t>(x + 4), ly);
                continue;
            }
            c.box(static_cast<int16_t>(x - 1), top, static_cast<int16_t>(x + 6), static_cast<int16_t>(ly - 1));
            c.box(static_cast<int16_t>(x - 1), ly, static_cast<int16_t>(x - 1), ly);
            c.box(static_cast<int16_t>(x + 5), ly, static_cast<int16_t>(x + 6), ly);
            top = static_cast<int16_t>(ly + 1);
        }
        if (_cell)
            c.box(static_cast<int16_t>(x - 1), top, static_cast<int16_t>(x + 6), static_cast<int16_t>(y + 8));
    };
    if (_cell)
    {
        c.text(Font::F6x10, 0, 13, t(TextId::SetHome), false);
        c.text(Font::F6x10, 0, 23, t(TextId::GoHome), false);
        strip(33);
        return footer(c, t(TextId::FootAxes));
    }
    snprintf(l, sizeof l, "%s %ld", t(TextId::PosRow), (long)_m.axisPos[_axis]);
    c.text(Font::F6x10, 0, 13, l, _adj == AdjState::Move);
    stepText(v, sizeof v);
    snprintf(l, sizeof l, "%s %s", t(TextId::StepRow), v);
    c.text(Font::F6x10, 0, 23, l, _adj == AdjState::Step);
    strip(33);
    footer(c, t(_adj == AdjState::Axes ? TextId::FootAxes : _adj == AdjState::Step ? TextId::FootStep : TextId::FootMove));
}

void UiController::renderRefused(Canvas &c) const
{
    char l[48], a[24];
    header(c, t(TextId::HdrGoto), t(TextId::HdrRefused));
    hms(a, sizeof a, _ra);
    snprintf(l, sizeof l, "RA %s", a);
    c.text(Font::F6x10, 0, 13, l, false);
    dms(a, sizeof a, _dec, true);
    snprintf(l, sizeof l, "DE %s", a);
    c.text(Font::F6x10, 0, 23, l, false);
    TextId why = TextId::RefInvalid;
    if (_check == TargetCheck::BelowHorizon)
    {
        why = TextId::RefBelow;
        snprintf(l, sizeof l, "%s %+d%s (min %d%s)", t(TextId::ShortAlt), _alt, kDeg, (int)_settings.get(SettingId::MinAlt), kDeg);
        c.text(Font::F6x10, 0, 33, l, false);
    }
    else if (_check == TargetCheck::NearSun)
    {
        why = TextId::RefSun;
        snprintf(l, sizeof l, "%s %d%s %s (min 15)", t(TextId::ShortSun), _sun, kDeg, t(TextId::Away));
        c.text(Font::F6x10, 0, 33, l, false);
    }
    c.frame(0, 41, 127, 53);
    c.frame(1, 42, 126, 52);
    center(c, Font::F6x10, 43, t(why), false);
    footer(c, t(TextId::FootEdit));
}

// Network: mode, name (up to 20 characters, a line of its own), address, clients (+ signal in Hotspot mode), and the
// click bar the knob picks: the Own WiFi choice, or Saved networks (while Iris reports them). Name, address and clients
// only while Iris reports.
void UiController::renderNetwork(Canvas &c) const
{
    static const TextId kModes[] = {TextId::Off, TextId::NetHotspot, TextId::NetOwnWifi, TextId::NetConnecting};
    const NetStatus &n = _m.net;
    const bool up = n.seen && within(_now, n.atMs, kNoIrisMs);
    char l[48];
    header(c, t(TextId::HdrNetwork), nullptr);
    snprintf(l, sizeof l, "%s: %s", t(TextId::ModeRow), t(!up ? TextId::NetNoIris : kModes[n.mode < 4 ? n.mode : 0]));
    c.text(Font::F6x10, 0, 13, l, false);
    if (up)
    {
        snprintf(l, sizeof l, "%.20s", n.ssid);
        c.text(Font::F6x10, 0, 23, l, false);
        if (n.ip[0] | n.ip[1] | n.ip[2] | n.ip[3])
            snprintf(l, sizeof l, "IP: %u.%u.%u.%u", n.ip[0], n.ip[1], n.ip[2], n.ip[3]);
        else
            snprintf(l, sizeof l, "IP: -");
        c.text(Font::F6x10, 0, 33, l, false);
        if (n.mode == 1 && n.rssi < 0)
            snprintf(l, sizeof l, "%s: %u  %d dBm", t(TextId::NetClients), n.clients % 10u, (int)n.rssi);
        else
            snprintf(l, sizeof l, "%s: %u", t(TextId::NetClients), n.clients % 10u);
        c.text(Font::F6x10, 0, 43, l, false);
    }
    if (_netSaved && netsFresh(n))
        snprintf(l, sizeof l, "%s: %u", t(TextId::NetSaved), static_cast<unsigned>(n.nets));
    else if (_netSaved)  // the bar stays where the user put it; a click says why it is empty
        snprintf(l, sizeof l, "%s: -", t(TextId::NetSaved));
    else
        snprintf(l, sizeof l, "%s: %s", t(TextId::NetOwnWifi), settingChoice(SettingId::OwnWifi, _settings.get(SettingId::OwnWifi), lang()));
    if (stopBar() || messageActive())
        footer(c, "");
    else
        bar(c, 53, 63, 54, l);
}

// Drivers: one row per axis with its result word ("test" on the axis under test), then the load check's two rows. On an
// axis row the footer shows its open-load samples per coil as the flagged share and the valid count (e.g. "A 20% B 0%
// n60", the count capped at 999 so the line fits 21 characters) and GSTAT in hex, or the hint while there is nothing to
// show. A running check draws the STOP bar.
void UiController::renderDrivers(Canvas &c) const
{
    const TextId names[kAxes] = {TextId::LabelRa, TextId::LabelDec, TextId::LabelAz, TextId::AxisFocus, TextId::LabelAlt};
    Item it[kDriverRows + 2];
    for (uint8_t r = 0; r < kDriverRows; ++r)
    {
        const uint8_t h = _m.drvHealth[kAxisOrder[r]];
        row(it[r].s, sizeof it[r].s, t(names[kAxisOrder[r]]),
            t(static_cast<TextId>(static_cast<uint8_t>(TextId::DrvUnknown) + (h <= static_cast<uint8_t>(DriverHealth::ShortB) ? h : 0))));
        it[r].lock = false;
    }
    const bool canSave = canSaveLoadBaseline();
    snprintf(it[kLoadRow].s, sizeof it[kLoadRow].s, "%s", t(TextId::LoadCheckRow));
    it[kLoadRow].lock = false;
    snprintf(it[kLoadSaveRow].s, sizeof it[kLoadSaveRow].s, "%s", t(TextId::LoadSaveRow));
    it[kLoadSaveRow].lock = !canSave;
    const uint8_t sel = _sel <= kLoadSaveRow ? _sel : kLoadSaveRow;
    list(c, TextId::HdrDrivers, it, kDriverRows + 2, sel, nullptr, true);
    if (stopBar() || messageActive())  // list() drew the bar
        return;
    if (sel >= kDriverRows)
        return footer(c, sel == kLoadRow ? t(TextId::Experimental) : canSave ? t(TextId::FootSave) : "");
    const uint8_t ax = kAxisOrder[sel];
    char l[32];
    const uint8_t h = _m.drvHealth[ax];
    if (h == static_cast<uint8_t>(DriverHealth::Unknown) || h == static_cast<uint8_t>(DriverHealth::NotFitted))
        snprintf(l, sizeof l, "%s", t(TextId::FootCheck));
    else if (_m.drvN[ax] == 0)
        snprintf(l, sizeof l, "A - B - n0 G%x", _m.drvGstat[ax] & 0xF);
    else
        snprintf(l, sizeof l, "A %u%% B %u%% n%u G%x", core::flaggedPercent(_m.drvOlaN[ax], _m.drvN[ax]),
                 core::flaggedPercent(_m.drvOlbN[ax], _m.drvN[ax]), _m.drvN[ax] > 999 ? 999u : static_cast<unsigned>(_m.drvN[ax]),
                 _m.drvGstat[ax] & 0xF);
    footer(c, l);
}

// The load check's last run (core/LoadCheck), judged against the saved baseline: one page per axis with its verdict, per
// direction the load against the baseline (+ = more) or else the SG counts, then the balance word (in the pose) or, off
// normal, the advice: one run is no reason to change anything. The footer of a cancelled run says why. Running: the axis
// under test, under the STOP bar.
void UiController::renderLoadCheck(Canvas &c) const
{
    const LoadRun &r = _m.load;
    const bool running = r.state == LoadState::Ra || r.state == LoadState::Dec;
    const uint8_t a = running ? (r.state == LoadState::Dec ? 1 : 0) : _loadPage;
    const char *axis = t(a ? TextId::LabelDec : TextId::LabelRa);
    header(c, t(TextId::HdrLoadCheck), r.state == LoadState::None ? nullptr : axis);
    char l[32], v[12];
    if (r.state == LoadState::None || running)
    {
        if (running)
            snprintf(l, sizeof l, "%s %s", axis, t(TextId::DrvTest));
        else
            snprintf(l, sizeof l, "%s + %s", t(TextId::LabelRa), t(TextId::LabelDec));
        center(c, Font::F7x13B, 17, l, false);
        center(c, Font::F6x10, 33, t(TextId::Experimental), false);
    }
    else if (!r.measured(a))
        center(c, Font::F7x13B, 17, t(TextId::DrvUnknown), false);
    else
    {
        const LoadReport rep = loadReport();
        const LoadVerdict verdict = rep.verdict[a];  // never NotMeasured on a measured axis
        const bool judged = verdict == LoadVerdict::Normal || verdict == LoadVerdict::High || verdict == LoadVerdict::Low;
        center(c, Font::F6x10, 13,
               t(static_cast<TextId>(static_cast<int>(TextId::LoadNormal) + static_cast<int>(verdict) - 1)), false);
        for (uint8_t d = 0; d < 2; ++d)
        {
            const uint8_t leg = static_cast<uint8_t>(2 * a + d);
            if (judged)
            {
                const int p = rep.pct[leg] > 999 ? 999 : rep.pct[leg] < -999 ? -999 : rep.pct[leg];
                snprintf(v, sizeof v, p > 0 ? "+%d%%" : "%d%%", p);
            }
            else
                snprintf(v, sizeof v, "%u", (r.mean[leg] + 5u) / 10u);  // SG counts
            row(l, sizeof l, t(d ? TextId::LoadMinus : TextId::LoadPlus), v);
            c.text(Font::F6x10, 2, static_cast<int16_t>(23 + 10 * d), l, false);
        }
        if (rep.balance[a] != LoadBalance::NotInPose)
            center(c, Font::F6x10, 43,
                   t(static_cast<TextId>(static_cast<int>(TextId::LoadBalanced) + static_cast<int>(rep.balance[a]) - 1)), false);
        else if (verdict == LoadVerdict::High || verdict == LoadVerdict::Low || verdict == LoadVerdict::NearStall)
            center(c, Font::F6x10, 43, t(TextId::LoadAdvice), false);
    }
    TextId foot = TextId::FootCheck;
    if (r.state == LoadState::Cancelled)
        foot = r.why == 's'   ? TextId::LoadWhyStop
               : r.why == 'm' ? TextId::LoadWhyMotion
               : r.why == 't' ? TextId::LoadWhyTime
               : r.why == 'l' ? TextId::LoadWhyLimit
                              : TextId::LoadWhyFault;
    footer(c, running ? "" : t(foot));
}

void UiController::renderSmallConfirm(Canvas &c, TextId hdr, const char *msg) const
{
    header(c, t(hdr), nullptr);
    center(c, Font::F7x13B, 17, msg, false);
    c.box(0, 36, 127, 46);
    center(c, Font::F6x10, 37, t(TextId::ClickYes), true);
    footer(c, t(TextId::FootCancel));
}

}  // namespace core
