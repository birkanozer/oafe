#pragma once

#include <cstdint>
#include "core/MotorConfig.hpp"
#include "core/ui/UiText.hpp"

namespace core {

// The LCD's settings rows. Kept across power cycles: the adapter stores save()'s block and load()s it at boot.
// Retired rows keep their id and their place in the stored block, never reused: 5 lvlalt, 6 lvlra, 7 lvltol, 34 lvldec,
// 47 mpu (the MPU-6050 level, removed in v0.19). They stay in :XCL with their key and range (group L, no label), so a
// board updated from v0.17/v0.18 loads every row as before and Iris's settings backup and diff see nothing change;
// nothing reads them, no screen shows them.
enum class SettingId : uint8_t
{
    Language,  // 0 = the first LCD language (OAC_LCD_LANG1), 1 = the second (en / tr by default); max 0 with one
    MinAlt,    // degrees
    Beep,      // 0 off, 1 on (click ticks only; safety beeps stay on)
    Supply,    // 0 Auto (supply sense), 1..4 = kSupplyVolts[v - 1]; manual: shown from the snapshot, set with SetSupplyVoltage
    OwnWifi,   // 0 Auto (hotspot first: own access point only while none is linked), 1 On (always), 2 Off (hotspot only); the default is Auto since v0.20; on Network, read by :XNG
    RetiredLvlAlt,  // retired (was the MPU-6050 ALT offset)
    RetiredLvlRa,   // retired (RA zero)
    RetiredLvlTol,  // retired (level tolerance)
    // Motors page (group M), one block per motor in the order RA, DEC, AZ, ALT. Steps rows read and write the mount's own
    // steps/deg (EEPROM, :XSR/:XSD): the UI mirrors them, the stored block's copy is never loaded back.
    RaSteps,  // RA slew microsteps per degree, 0.1
    RaCurrent,  // run current, mA RMS
    RaHold,     // hold current, % of run
    RaChop,     // 0 stealthChop (spreadCycle above TMC_TPWMTHRS), 1 spreadCycle
    RaInvert,   // 0 as configured, 1 reversed (TMC2209 shaft bit)
    RaSpeed,    // slew max speed, microsteps/s
    RaAccel,    // microsteps/s^2
    DecSteps,  // DEC slew microsteps per degree, whole steps
    DecCurrent,
    DecHold,
    DecChop,
    DecInvert,
    DecSpeed,
    DecAccel,
    AzCurrent,  // AZ and ALT: no steps row (tens of thousands per degree, past the 4-digit :XCS)
    AzHold,
    AzChop,
    AzInvert,
    AzSpeed,
    AzAccel,
    AltCurrent,
    AltHold,
    AltChop,
    AltInvert,
    AltSpeed,
    AltAccel,
    RetiredLvlDec,  // retired (the DEC sensor's zero)
    // Motors pages again (appended): gear backlash per motor, slew microsteps, 0 = off (core/Backlash)
    RaBacklash,
    DecBacklash,
    AzBacklash,
    AltBacklash,
    // The user's setup (appended; docs/configuration.md "Setup stored on the board"): the build's values are only the
    // first-boot defaults, an update never overwrites them. RA software limits, hours from home, 0.01 h (the mount
    // takes them at once, Mount::setRaLimits): GoTo flip window west/east (RA_LIMIT_LEFT / RA_LIMIT_RIGHT), tracking
    // limit (RA_TRACKING_LIMIT), the ring's end (RA_PHYSICAL_LIMIT).
    RaLimitL,
    RaLimitR,
    RaTrackLimit,
    RaPhysLimit,
    // DEC software limits, whole degrees from home: mirrored from the mount's own (EEPROM, :XSDLU/:XSDLL), like the
    // steps rows; a set goes to the mount (SetDecLimit).
    DecLimitUp,
    DecLimitDown,
    // Settings > System
    TrackOnBoot,  // 0 off, 1 start tracking at power-on (TRACK_ON_BOOT)
    KnobInvert,   // 0 as wired, 1 reversed (ENCODER_INVERT)
    RetiredMpu,   // retired (MPU-6050 on/off)
    // AZ and ALT software limits (v0.20, appended), whole degrees each way from home, on their Motors pages after Backlash
    // (the mount takes them at once, Mount::setAzAltLimits).
    AzLimit,
    AltLimit,
    // The load check's baseline (m20, appended; core/LoadCheck), SG counts of the + and - leg, 0 = none; a Current, Steps or
    // Invert change of the axis clears its two. LoadSupply: the voltage they were saved at, on no screen (group Retired).
    RaLoadF,
    RaLoadR,
    DecLoadF,
    DecLoadR,
    LoadSupply,
    Count
};

// Motors rows of each motor, in SettingId order: the first row and how many; then its backlash row, appended after the
// others (the last row of its page).
constexpr SettingId kMotorFirst[kMotors] = {SettingId::RaSteps, SettingId::DecSteps, SettingId::AzCurrent, SettingId::AltCurrent};
constexpr uint8_t kMotorRows[kMotors] = {7, 7, 6, 6};
constexpr SettingId kMotorBacklash[kMotors] = {SettingId::RaBacklash, SettingId::DecBacklash, SettingId::AzBacklash,
                                               SettingId::AltBacklash};
constexpr bool isBacklashRow(SettingId id)
{
    return id >= SettingId::RaBacklash && id <= SettingId::AltBacklash;
}
// A motor page's limit rows, after its backlash row: RA four, DEC two, AZ and ALT one each (their rows are not next to the
// RA and DEC ones: appended later).
constexpr SettingId kMotorLimitFirst[kMotors] = {SettingId::RaLimitL, SettingId::DecLimitUp, SettingId::AzLimit, SettingId::AltLimit};
constexpr uint8_t kMotorLimitRows[kMotors] = {4, 2, 1, 1};
constexpr bool isLimitRow(SettingId id)
{
    return (id >= SettingId::RaLimitL && id <= SettingId::DecLimitDown) || id == SettingId::AzLimit || id == SettingId::AltLimit;
}
// The RA and DEC pages' last two rows
constexpr bool isLoadRow(SettingId id)
{
    return id >= SettingId::RaLoadF && id <= SettingId::DecLoadR;
}
// The RA limits the mount takes, 0.01 h from home: the GoTo window and the tracking limit never past the ring's end
// (a shorter "Ring end" row, or a settings restore, can leave the stored rows above it).
struct RaLimits
{
    int left, right, tracking, physical;
};
constexpr RaLimits clampRaLimits(int left, int right, int tracking, int physical)
{
    return RaLimits{left < physical ? left : physical, right < physical ? right : physical,
                    tracking < physical ? tracking : physical, physical};
}

enum class SettingType : uint8_t
{
    Enum,
    Int,
    Bool
};

// Where a row lives on the LCD: the Settings list (rows in SettingId order, before every Network row), the Network page,
// the Motors or System pages. The order is on the wire (:XCL's group letter, "SNLMS").
enum class SettingGroup : uint8_t
{
    Settings,
    Network,
    Retired,  // 'L': the retired rows (was the Level page) and LoadSupply, shown nowhere
    Motors,  // Settings > Motors, one page per motor (SettingRow::axis)
    System   // Settings > System (start-up, knob, sensor; the firmware's version and build)
};

// The one settings table: the LCD's Settings list and the phone's settings page (:XC, docs/lx200-extensions.md) both
// come from it. Append new rows at the end (the ids are on the wire and in the EEPROM block).
struct SettingRow
{
    SettingId id;
    TextId label;
    SettingType type;
    int16_t min, max, def;  // within +-9999: :XCS takes at most 4 digits
    const char *key;   // stable ASCII name for the phone, [a-z]
    const char *unit;  // ASCII unit of an Int row ("deg"), "" otherwise
    SettingGroup group;
    uint8_t decimals = 0;  // Int rows: the value is in units of 10^-decimals of `unit` (2: 123 = 1.23 deg)
    uint8_t axis = 0xFF;   // Motors rows: the UI axis id (0 RA, 1 DEC, 2 AZ, 4 ALT); its name prefixes the :XCL label
};

const SettingRow &settingRow(SettingId id);

// The board's own default and maximum of a row, from its compile-time configuration (a Motors row's table values are
// the stock OAE example config's). Call before UiSettings::load(), which starts from the defaults. max is capped at 9999
// and ignored below min; a default outside min..max is clamped into it.
void setRowDefault(SettingId id, int def, int max);

// The Motors rows as the mount applies them.
MotorConfig motorConfigOf(const class UiSettings &s);

constexpr int kSupplyVolts[] = {12, 15, 20, 24};  // motor supply choices (15 V: USB-PD power banks)

// The text of value v of an Enum or Bool row ("Auto", "15 V", "On"), ASCII, never containing '|', '/', ',' or '#'.
// "" for an Int row or a value outside the row's range.
const char *settingChoice(SettingId id, int v, Lang lang);

// The v0.19 Adjust step sizes in steps, per axis id (0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT): :XCA only, unchanged (the v0.19
// page sends them as :MX steps, Iris's solver reads :XCA0). The LCD moves by angles since v0.20 (core/AngleMove).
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
    int16_t get(SettingId id) const { return _v[static_cast<uint8_t>(id)]; }
    void set(SettingId id, int v);  // clamped to the row's range
    static bool inRange(SettingId id, int v);
    // Next value for Enum/Bool rows (wraps), the same value for Int rows.
    int16_t next(SettingId id) const;

    // Stored block (0xA7, docs/architecture.md "LCD settings block"): byte 0 the marker; bytes 1..78 the first kA6Rows
    // rows, two bytes each, low byte first (a manual Supply mirrors the firmware's voltage, see UiController::tick);
    // byte 79 the flags (was bit 0 level calibrated, bit 1 DEC calibrated: written 0, read by nothing);
    // byte 80 the number of rows stored; then the rows from kA6Rows on, two bytes each. Bytes 0..79 are the 0xA6 block,
    // so a row appended later needs no new marker: a block that stored fewer rows loads the rest at their defaults.
    static constexpr uint8_t kStoreMarker = 0xA7;  // never 0x00 (cleared store) or 0xFF (blank chip, failed read)
    static constexpr uint8_t kA6Marker = 0xA6;     // before the row count: every row up to AltBacklash, then flags
    static constexpr uint8_t kA6Rows = 39;         // the rows of an 0xA6 block (SettingId::AltBacklash + 1), fixed
    static constexpr uint8_t kDecZeroMarker = 0xA5;  // before the backlash rows: rows up to RetiredLvlDec, then flags
    static constexpr uint8_t kFlagsMarker = 0xA4;   // before the Motors rows: the level rows, then flags
    static constexpr uint8_t kWideMarker = 0xA3;    // before the flags byte: the level rows
    static constexpr uint8_t kNarrowMarker = 0xA2;  // before the level rows: one byte each for the first kNarrowRows
    static constexpr uint8_t kLegacyMarker = 0xA1;  // before Auto: as kNarrowMarker, Supply was 0..3 (loads as 1..4)
    static constexpr uint8_t kNarrowRows = static_cast<uint8_t>(SettingId::OwnWifi) + 1;
    static constexpr uint8_t kLevelRows = static_cast<uint8_t>(SettingId::RetiredLvlTol) + 1;  // rows of an 0xA3 / 0xA4 block
    static constexpr uint8_t kDecZeroRows = static_cast<uint8_t>(SettingId::RetiredLvlDec) + 1;  // rows of an 0xA5 block
    static constexpr uint8_t kFlagsByte = 1 + 2 * kA6Rows;   // 79
    static constexpr uint8_t kCountByte = kFlagsByte + 1;    // 80
    static constexpr unsigned kStoreBytesWide = kCountByte + 1u + 2u * (static_cast<unsigned>(SettingId::Count) - kA6Rows);
    static_assert(static_cast<uint8_t>(SettingId::Count) >= kA6Rows && kStoreBytesWide <= 255, "settings block layout");
    static constexpr uint8_t kStoreBytes = static_cast<uint8_t>(kStoreBytesWide);
    void save(uint8_t *out) const;
    // Always starts from the defaults. False on a blank, cleared or unknown block (all defaults). A value outside
    // its row's range falls back to that row's default.
    bool load(const uint8_t *in);
    // An older layout that loads (0xA1..0xA6): the caller writes save()'s block back once, at boot.
    static bool needsMigration(const uint8_t *in) { return in[0] >= kLegacyMarker && in[0] <= kA6Marker; }

  private:
    int16_t _v[static_cast<uint8_t>(SettingId::Count)];
};

// Writes a stored block through put(index, byte), power-cut safe: the values first, the marker (byte 0) last. When the
// stored marker is another one (a layout change, e.g. 0xA2 narrow to wide), byte 0 is cleared to 0x00 first, so a cut
// half way never leaves the old marker over new-layout bytes: it loads as defaults instead. A plain change of values
// keeps its marker and costs no extra write, and so does 0xA6 -> 0xA7: the 0xA7 block starts with the 0xA6 layout, so
// a cut leaves a valid 0xA6 block (old or new values) and the saved settings survive the migration.
template <class Put>
void storeSettingsBlock(uint8_t storedMarker, const uint8_t *in, uint8_t n, Put put)
{
    if (n == 0)
        return;
    if (storedMarker != in[0] && !(storedMarker == UiSettings::kA6Marker && in[0] == UiSettings::kStoreMarker))
        put(0, 0x00);
    for (uint8_t i = n; i-- > 1;)
        put(i, in[i]);
    put(0, in[0]);
}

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
