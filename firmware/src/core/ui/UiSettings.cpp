#include "core/ui/UiSettings.hpp"
#include <cstring>

namespace core {

namespace {

// Same order as SettingId.
const SettingRow kRows[] = {
    {SettingId::Language, TextId::LangRow, SettingType::Enum, 0, 1, 0, "lang", "", SettingGroup::Settings},
    {SettingId::MinAlt, TextId::MinAlt, SettingType::Int, -10, 30, 0, "minalt", "deg", SettingGroup::Settings},
    {SettingId::Beep, TextId::BeepRow, SettingType::Bool, 0, 1, 1, "beep", "", SettingGroup::Settings},
    {SettingId::Supply, TextId::SupplyRow, SettingType::Enum, 0, 4, 0, "supply", "", SettingGroup::Settings},  // Auto (no sense input: mirrored)
    {SettingId::OwnWifi, TextId::NetOwnWifi, SettingType::Enum, 0, 2, 1, "ownwifi", "", SettingGroup::Network},  // On
    {SettingId::LevelAltOfs, TextId::LvlAltOfs, SettingType::Int, -2000, 2000, 0, "lvlalt", "deg", SettingGroup::Level, 2},
    {SettingId::LevelRaZero, TextId::LvlRaZero, SettingType::Int, -1800, 1800, 0, "lvlra", "deg", SettingGroup::Level, 1},
    {SettingId::LevelTol, TextId::LvlTol, SettingType::Int, 5, 100, 10, "lvltol", "deg", SettingGroup::Level, 2},
};

static_assert(sizeof(kRows) / sizeof(kRows[0]) == static_cast<unsigned>(SettingId::Count), "kRows must match SettingId");

}  // namespace

const SettingRow &settingRow(SettingId id)
{
    return kRows[static_cast<uint8_t>(id)];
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
    switch (id)
    {
        case SettingId::Language:  // each language by its own name
            return uiText(TextId::LangName, v ? Lang::TR : Lang::EN);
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

void UiSettings::save(uint8_t *out) const
{
    out[0] = kStoreMarker;
    for (uint8_t i = 0; i < static_cast<uint8_t>(SettingId::Count); ++i)
    {
        const uint16_t u = static_cast<uint16_t>(_v[i]);
        out[1 + 2 * i] = static_cast<uint8_t>(u & 0xFF);
        out[2 + 2 * i] = static_cast<uint8_t>(u >> 8);
    }
    out[kStoreBytes - 1] = _levelCal ? 1 : 0;
}

bool UiSettings::load(const uint8_t *in)
{
    const bool flags = in[0] == kStoreMarker, wide = flags || in[0] == kWideMarker, legacy = in[0] == kLegacyMarker;
    const bool ok = wide || legacy || in[0] == kNarrowMarker;
    for (const SettingRow &r : kRows)
    {
        const uint8_t i = static_cast<uint8_t>(r.id);
        bool have = ok;
        int v = 0;
        if (wide)
            v = static_cast<int16_t>(static_cast<uint16_t>(in[1 + 2 * i] | (in[2 + 2 * i] << 8)));
        else if (i < kNarrowRows)  // an older block: one byte per row, the rows after it at their defaults
            v = static_cast<int8_t>(in[1 + i]) + (legacy && r.id == SettingId::Supply);
        else
            have = false;
        _v[i] = static_cast<int16_t>((have && v >= r.min && v <= r.max) ? v : r.def);
    }
    if (flags)
        _levelCal = in[kStoreBytes - 1] == 1;
    else  // a block from before the flag: the old rule, so a mount calibrated then stays unlocked
        _levelCal = wide && (get(SettingId::LevelAltOfs) != 0 || get(SettingId::LevelRaZero) != 0);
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
