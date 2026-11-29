#pragma once

#include <cstdint>
#include "core/ui/UiText.hpp"

namespace core {

// The LCD's settings rows. Kept across power cycles: the adapter stores save()'s block and load()s it at boot.
enum class SettingId : uint8_t
{
    Language,  // 0 = EN, 1 = TR
    MinAlt,    // degrees
    Beep,      // 0 off, 1 on (click ticks only; safety beeps stay on)
    Supply,    // 0 Auto (supply sense), 1..4 = kSupplyVolts[v - 1]; manual: shown from the snapshot, set with SetSupplyVoltage
    OwnWifi,   // 0 Auto (own access point when no hotspot is found), 1 On (always, the default), 2 Off (hotspot only); on Network, read by :XNG
    Count
};

enum class SettingType : uint8_t
{
    Enum,
    Int,
    Bool
};

// Where a row lives on the LCD: the Settings list (rows in SettingId order, before every Network row) or the Network page.
enum class SettingGroup : uint8_t
{
    Settings,
    Network
};

// The one settings table: the LCD's Settings list and the phone's settings page (:XC, docs/lx200-extensions.md) both
// come from it. Append new rows at the end (the ids are on the wire and in the EEPROM block).
struct SettingRow
{
    SettingId id;
    TextId label;
    SettingType type;
    int8_t min, max, def;
    const char *key;   // stable ASCII name for the phone, [a-z]
    const char *unit;  // ASCII unit of an Int row ("deg"), "" otherwise
    SettingGroup group;
};

const SettingRow &settingRow(SettingId id);

constexpr int kSupplyVolts[] = {12, 15, 20, 24};  // motor supply choices (15 V: USB-PD power banks)

// The text of value v of an Enum or Bool row ("Auto", "15 V", "On"), ASCII, never containing '|', '/', ',' or '#'.
// "" for an Int row or a value outside the row's range.
const char *settingChoice(SettingId id, int v, Lang lang);

// Adjust step sizes in steps, per axis id (0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT): the LCD's Adjust page and :XCA.
// At most 127 detents * 300000 fits int32_t.
constexpr uint8_t kAdjustAxes = 5;
constexpr uint8_t kAdjustSizes = 5;
constexpr uint8_t kAdjustDefaultSize = 2;  // index the LCD starts on, per axis
constexpr int32_t kAdjustSteps[kAdjustAxes][kAdjustSizes] = {{10, 100, 1000, 10000, 50000},
                                                             {10, 100, 1000, 10000, 50000},
                                                             {100, 1000, 10000, 60000, 300000},
                                                             {1, 10, 100, 1000, 10000},
                                                             {100, 1000, 10000, 60000, 300000}};
constexpr char kAdjustLetters[kAdjustAxes + 1] = "rdzfl";  // the :MX<letter> of each axis id

class UiSettings
{
  public:
    UiSettings();
    int8_t get(SettingId id) const { return _v[static_cast<uint8_t>(id)]; }
    void set(SettingId id, int v);  // clamped to the row's range
    static bool inRange(SettingId id, int v);
    // Next value for Enum/Bool rows (wraps), the same value for Int rows.
    int8_t next(SettingId id) const;

    // Stored block: a marker byte, then one byte per SettingId (a manual Supply mirrors the firmware's voltage, see
    // UiController::tick).
    static constexpr uint8_t kStoreMarker = 0xA2;  // never 0x00 (cleared store) or 0xFF (blank chip, failed read)
    static constexpr uint8_t kLegacyMarker = 0xA1;  // before Auto: Supply was 0..3 (loads as 1..4)
    static constexpr uint8_t kStoreBytes = 1 + static_cast<uint8_t>(SettingId::Count);
    void save(uint8_t *out) const;
    // Always starts from the defaults. False on a blank, cleared or unknown block (all defaults). A value outside
    // its row's range falls back to that row's default.
    bool load(const uint8_t *in);

  private:
    int8_t _v[static_cast<uint8_t>(SettingId::Count)];
};

// Store-on-change latch: the first observe() only records the block (a boot never writes); later calls
// return true when the block differs from the last one recorded, which is then the one to store.
// reset(): the next observe() records again without writing (after the store was cleared and reloaded).
class SettingsStoreLatch
{
  public:
    bool observe(const uint8_t *block);
    void reset() { _seen = false; }

  private:
    uint8_t _last[UiSettings::kStoreBytes];
    bool _seen = false;
};

}  // namespace core
