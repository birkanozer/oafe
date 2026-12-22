#include "core/ui/UiSettings.hpp"
#include <cstring>
#include "core/AzAltLimit.hpp"

namespace core {

namespace {

constexpr auto M = SettingGroup::Motors;
using T = SettingType;
using I = TextId;
using S = SettingId;

// Same order as SettingId. Not const: setRowDefault() puts the board's compile-time defaults in (Motors rows).
SettingRow kRows[] = {
    {SettingId::Language, TextId::LangRow, SettingType::Enum, 0, 1, 0, "lang", "", SettingGroup::Settings},  // 0 / 1 = the first / second LCD language (setLcdLanguages)
    {SettingId::MinAlt, TextId::MinAlt, SettingType::Int, -10, 30, 0, "minalt", "deg", SettingGroup::Settings},
    {SettingId::Beep, TextId::BeepRow, SettingType::Bool, 0, 1, 1, "beep", "", SettingGroup::Settings},
    {SettingId::Supply, TextId::SupplyRow, SettingType::Enum, 0, 4, 0, "supply", "", SettingGroup::Settings},  // Auto (no sense input: mirrored)
    {SettingId::OwnWifi, TextId::NetOwnWifi, SettingType::Enum, 0, 2, 0, "ownwifi", "", SettingGroup::Network},  // Auto (v0.20; On before)
    // Retired (SettingId): ranges kept, so a stored value loads as before.
    {S::RetiredLvlAlt, I::Count, T::Int, -2000, 2000, 0, "lvlalt", "deg", SettingGroup::Retired, 2},
    {S::RetiredLvlRa, I::Count, T::Int, -1800, 1800, 0, "lvlra", "deg", SettingGroup::Retired, 1},
    {S::RetiredLvlTol, I::Count, T::Int, 5, 100, 10, "lvltol", "deg", SettingGroup::Retired, 2},
    // Motors (defaults: the Robin E3 example config; the board puts its own in). Currents in mA RMS, never above the
    // configured value (it is already the motor's rating: RA/DEC 100 % of 1000 mA peak; AZ/ALT the 28BYJ-48's thermal
    // limit). Speeds and accelerations up to twice the configured value (at most 9999).
    {S::RaSteps, I::MotSteps, T::Int, 1000, 9999, 8812, "rasteps", "st/deg", M, 1, 0},
    {S::RaCurrent, I::MotCurrent, T::Int, 100, 707, 707, "racur", "mA", M, 0, 0},
    {S::RaHold, I::MotHold, T::Int, 0, 100, 30, "rahold", "%", M, 0, 0},
    {S::RaChop, I::MotChop, T::Enum, 0, 1, 0, "rachop", "", M, 0, 0},
    {S::RaInvert, I::MotInvert, T::Bool, 0, 1, 0, "rainv", "", M, 0, 0},
    {S::RaSpeed, I::MotSpeed, T::Int, 100, 2400, 1200, "raspd", "st/s", M, 0, 0},
    {S::RaAccel, I::MotAccel, T::Int, 100, 9999, 6000, "raacc", "st/s2", M, 0, 0},
    {S::DecSteps, I::MotSteps, T::Int, 100, 9999, 2000, "decsteps", "st/deg", M, 0, 1},
    {S::DecCurrent, I::MotCurrent, T::Int, 100, 707, 707, "deccur", "mA", M, 0, 1},
    {S::DecHold, I::MotHold, T::Int, 0, 100, 30, "dechold", "%", M, 0, 1},
    {S::DecChop, I::MotChop, T::Enum, 0, 1, 0, "decchop", "", M, 0, 1},
    {S::DecInvert, I::MotInvert, T::Bool, 0, 1, 0, "decinv", "", M, 0, 1},
    {S::DecSpeed, I::MotSpeed, T::Int, 100, 2600, 1300, "decspd", "st/s", M, 0, 1},
    {S::DecAccel, I::MotAccel, T::Int, 100, 9999, 6000, "decacc", "st/s2", M, 0, 1},
    {S::AzCurrent, I::MotCurrent, T::Int, 50, 162, 162, "azcur", "mA", M, 0, 2},
    {S::AzHold, I::MotHold, T::Int, 0, 100, 30, "azhold", "%", M, 0, 2},
    {S::AzChop, I::MotChop, T::Enum, 0, 1, 0, "azchop", "", M, 0, 2},
    {S::AzInvert, I::MotInvert, T::Bool, 0, 1, 0, "azinv", "", M, 0, 2},
    {S::AzSpeed, I::MotSpeed, T::Int, 100, 9999, 6400, "azspd", "st/s", M, 0, 2},
    {S::AzAccel, I::MotAccel, T::Int, 100, 6400, 3200, "azacc", "st/s2", M, 0, 2},
    {S::AltCurrent, I::MotCurrent, T::Int, 50, 162, 162, "altcur", "mA", M, 0, 4},
    {S::AltHold, I::MotHold, T::Int, 0, 100, 30, "althold", "%", M, 0, 4},
    {S::AltChop, I::MotChop, T::Enum, 0, 1, 0, "altchop", "", M, 0, 4},
    {S::AltInvert, I::MotInvert, T::Bool, 0, 1, 0, "altinv", "", M, 0, 4},
    {S::AltSpeed, I::MotSpeed, T::Int, 100, 6400, 3200, "altspd", "st/s", M, 0, 4},
    {S::AltAccel, I::MotAccel, T::Int, 100, 3200, 1600, "altacc", "st/s2", M, 0, 4},
    {S::RetiredLvlDec, I::Count, T::Int, -1800, 1800, 0, "lvldec", "deg", SettingGroup::Retired, 1},  // retired
    // Gear backlash, slew microsteps, 0 = off: RA ~880 st/deg and DEC ~2000 st/deg (2000 = about 1-2 deg), AZ/ALT tens
    // of thousands per degree.
    {S::RaBacklash, I::MotBacklash, T::Int, 0, 2000, 0, "rabl", "st", M, 0, 0},
    {S::DecBacklash, I::MotBacklash, T::Int, 0, 2000, 0, "decbl", "st", M, 0, 1},
    {S::AzBacklash, I::MotBacklash, T::Int, 0, 9999, 0, "azbl", "st", M, 0, 2},
    {S::AltBacklash, I::MotBacklash, T::Int, 0, 9999, 0, "altbl", "st", M, 0, 4},
    // RA software limits, 0.01 h (the board puts its configured values in as defaults).
    {S::RaLimitL, I::LimLeft, T::Int, 100, 900, 500, "raliml", "h", M, 2, 0},
    {S::RaLimitR, I::LimRight, T::Int, 100, 900, 700, "ralimr", "h", M, 2, 0},
    {S::RaTrackLimit, I::LimTrack, T::Int, 100, 900, 675, "ratrklim", "h", M, 2, 0},
    {S::RaPhysLimit, I::LimPhys, T::Int, 100, 900, 700, "raphys", "h", M, 2, 0},
    // DEC software limits, degrees from home (mirrored from the mount)
    {S::DecLimitUp, I::LimUp, T::Int, 1, 180, 135, "declimu", "deg", M, 0, 1},
    {S::DecLimitDown, I::LimDown, T::Int, 1, 180, 135, "declimd", "deg", M, 0, 1},
    {S::TrackOnBoot, I::TrackBootRow, T::Bool, 0, 1, 0, "trackboot", "", SettingGroup::System},
    {S::KnobInvert, I::KnobInvRow, T::Bool, 0, 1, 0, "knobinv", "", SettingGroup::System},
    {S::RetiredMpu, I::Count, T::Bool, 0, 1, 1, "mpu", "", SettingGroup::Retired},  // retired
    // AZ and ALT software limits, degrees each way from home (the OAE's AZ/ALT turn about 5 deg: AzAltLimit.hpp)
    {S::AzLimit, I::LimAxis, T::Int, 1, 15, kAzAltLimitDefaultDeg, "azlim", "deg", M, 0, 2},
    {S::AltLimit, I::LimAxis, T::Int, 1, 15, kAzAltLimitDefaultDeg, "altlim", "deg", M, 0, 4},
    // The load check's baseline
    {S::RaLoadF, I::LoadPlus, T::Int, 0, 510, 0, "raloadf", "", M, 0, 0},
    {S::RaLoadR, I::LoadMinus, T::Int, 0, 510, 0, "raloadr", "", M, 0, 0},
    {S::DecLoadF, I::LoadPlus, T::Int, 0, 510, 0, "decloadf", "", M, 0, 1},
    {S::DecLoadR, I::LoadMinus, T::Int, 0, 510, 0, "decloadr", "", M, 0, 1},
    {S::LoadSupply, I::Count, T::Int, 0, 24, 0, "loadsupply", "V", SettingGroup::Retired},  // not retired: Motus's own
};

static_assert(sizeof(kRows) / sizeof(kRows[0]) == static_cast<unsigned>(SettingId::Count), "kRows must match SettingId");
// The ids are on the wire and in the stored block: the retired ones stay where they were.
static_assert(static_cast<uint8_t>(SettingId::RetiredLvlAlt) == 5 && static_cast<uint8_t>(SettingId::RetiredLvlTol) == 7
                  && static_cast<uint8_t>(SettingId::RetiredLvlDec) == 34 && static_cast<uint8_t>(SettingId::RetiredMpu) == 47
                  && static_cast<uint8_t>(SettingId::AzLimit) == 48 && static_cast<uint8_t>(SettingId::Count) == 55,
              "retired settings ids");
static_assert(static_cast<uint8_t>(SettingId::DecSteps) == static_cast<uint8_t>(SettingId::RaSteps) + 7
                  && static_cast<uint8_t>(SettingId::AzCurrent) == static_cast<uint8_t>(SettingId::DecSteps) + 7
                  && static_cast<uint8_t>(SettingId::AltCurrent) == static_cast<uint8_t>(SettingId::AzCurrent) + 6
                  && static_cast<uint8_t>(SettingId::RetiredLvlDec) == static_cast<uint8_t>(SettingId::AltCurrent) + 6
                  && static_cast<uint8_t>(SettingId::RaBacklash) == static_cast<uint8_t>(SettingId::RetiredLvlDec) + 1,
              "kMotorFirst / kMotorRows / kMotorBacklash");

}  // namespace

const SettingRow &settingRow(SettingId id)
{
    return kRows[static_cast<uint8_t>(id)];
}

void setRowDefault(SettingId id, int def, int max)
{
    if (id >= SettingId::Count)
        return;
    SettingRow &r = kRows[static_cast<uint8_t>(id)];
    if (max > 9999)
        max = 9999;  // :XCS takes four digits
    if (max >= r.min)
        r.max = static_cast<int16_t>(max);
    r.def = static_cast<int16_t>(def < r.min ? r.min : (def > r.max ? r.max : def));
}

MotorConfig motorConfigOf(const UiSettings &s)
{
    MotorConfig c;
    for (uint8_t m = 0; m < kMotors; ++m)
    {
        // The rows after a motor's optional steps row: current, hold, chop, invert, speed, accel.
        const uint8_t base = static_cast<uint8_t>(static_cast<uint8_t>(kMotorFirst[m]) + (kMotorRows[m] == 7 ? 1 : 0));
        auto v = [&](uint8_t k) { return s.get(static_cast<SettingId>(base + k)); };
        c.m[m].currentMa = v(0);
        c.m[m].holdPct = v(1);
        c.m[m].spread = v(2) != 0;
        c.m[m].invert = v(3) != 0;
        c.m[m].speed = v(4);
        c.m[m].accel = v(5);
        c.m[m].backlash = s.get(kMotorBacklash[m]);
    }
    return c;
}

UiSettings::UiSettings()
{
    for (const SettingRow &r : kRows)
        _v[static_cast<uint8_t>(r.id)] = r.def;
}

const char *settingChoice(SettingId id, int v, Lang lang)
{
    static const char *const kVolts[] = {"12 V", "15 V", "20 V", "24 V"};
    static const TextId kOwn[] = {TextId::Auto, TextId::On, TextId::Off};
    if (id >= SettingId::Count || !UiSettings::inRange(id, v))
        return "";
    const TextId label = settingRow(id).label;
    if (label == TextId::MotChop)
        return uiText(v ? TextId::MotSpread : TextId::MotStealth, lang);
    if (label == TextId::MotInvert || settingRow(id).type == SettingType::Bool)
        return uiText(v ? TextId::On : TextId::Off, lang);
    switch (id)
    {
        case SettingId::Language:  // each LCD language by its own name
            return uiText(TextId::LangName, lcdLang(static_cast<uint8_t>(v)));
        case SettingId::Beep:
            return uiText(v ? TextId::On : TextId::Off, lang);
        case SettingId::Supply:
            return v == 0 ? uiText(TextId::Auto, lang) : kVolts[v - 1];
        case SettingId::OwnWifi:
            return uiText(kOwn[v], lang);
        default:  // Int rows
            return "";
    }
}

bool UiSettings::inRange(SettingId id, int v)
{
    const SettingRow &r = settingRow(id);
    return v >= r.min && v <= r.max;
}

void UiSettings::set(SettingId id, int v)
{
    const SettingRow &r = settingRow(id);
    _v[static_cast<uint8_t>(id)] = static_cast<int16_t>(v < r.min ? r.min : (v > r.max ? r.max : v));
}

namespace {
// Where row i lives in an 0xA6 / 0xA7 block: the first kA6Rows rows before the flags, the rest after the row count.
constexpr unsigned rowAt(uint8_t i)
{
    return i < UiSettings::kA6Rows ? 1u + 2u * i : UiSettings::kCountByte + 1u + 2u * (i - UiSettings::kA6Rows);
}
}  // namespace

void UiSettings::save(uint8_t *out) const
{
    out[0] = kStoreMarker;
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
    {
        const uint16_t u = static_cast<uint16_t>(_v[i]);
        out[rowAt(i)] = static_cast<uint8_t>(u & 0xFF);
        out[rowAt(i) + 1] = static_cast<uint8_t>(u >> 8);
    }
    out[kFlagsByte] = 0;  // the level flags, retired
    out[kCountByte] = static_cast<uint8_t>(SettingId::Count);
}

bool UiSettings::load(const uint8_t *in)
{
    // wide: two bytes per row (0xA7 / 0xA6 the first kA6Rows rows, 0xA5 the rows before the backlash rows, 0xA4 / 0xA3
    // the rows up to the level rows); the flags byte after them is no longer read
    const bool a7 = in[0] == kStoreMarker, a6 = a7 || in[0] == kA6Marker, decZero = in[0] == kDecZeroMarker;
    const bool wide = a6 || decZero || in[0] == kFlagsMarker || in[0] == kWideMarker, legacy = in[0] == kLegacyMarker;
    const bool ok = wide || legacy || in[0] == kNarrowMarker;
    // rows stored (the rest at defaults): an 0xA7 block says how many (never fewer than its 0xA6 part, rows past
    // today's table are a newer firmware's and ignored)
    const uint8_t stored = a7 ? (in[kCountByte] > kA6Rows ? in[kCountByte] : kA6Rows) : kA6Rows;
    const uint8_t wideRows = a6 ? stored : (decZero ? kDecZeroRows : kLevelRows);
    for (const SettingRow &r : kRows)
    {
        const uint8_t i = static_cast<uint8_t>(r.id);
        bool have = ok;
        int v = 0;
        if (wide && i < wideRows)
            v = static_cast<int16_t>(static_cast<uint16_t>(in[rowAt(i)] | (in[rowAt(i) + 1] << 8)));
        else if (wide)
            have = false;
        else if (i < kNarrowRows)  // an older block: one byte per row, the rows after it at their defaults
            v = static_cast<int8_t>(in[1 + i]) + (legacy && r.id == SettingId::Supply);
        else
            have = false;
        _v[i] = static_cast<int16_t>((have && v >= r.min && v <= r.max) ? v : r.def);
    }
    return ok;
}

bool SettingsStoreLatch::observe(const uint8_t *block)
{
    const bool write = _seen && memcmp(block, _last, sizeof _last) != 0;
    memcpy(_last, block, sizeof _last);
    _seen = true;
    return write;
}

int16_t UiSettings::next(SettingId id) const
{
    const SettingRow &r = settingRow(id);
    const int16_t v = get(id);
    if (r.type == SettingType::Int)
        return v;
    return static_cast<int16_t>(v >= r.max ? r.min : v + 1);
}

}  // namespace core
