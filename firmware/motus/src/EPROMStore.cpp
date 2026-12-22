#include "inc/Globals.hpp"
PUSH_NO_WARNINGS
#include <EEPROM.h>
POP_NO_WARNINGS

#include "../Configuration.hpp"
#include "Utility.hpp"
#include "EPROMStore.hpp"
#if BOARD == BOARD_STM32_MKS_ROBIN_E3
    #include "core/storage/RaStepsMigration.hpp"
#endif
#if USE_LCD_UI == 1
    #include "core/ui/UiSettings.hpp"  // storeSettingsBlock
#endif

// The platform-independant EEPROM class

// Steps/deg are normalized to this value and stored.
const float SteppingStorageNormalized = 25600.0;

///////////////////////////////////////
// PLATFORM-SPECIFIC IMPLEMENTATIONS

#if USE_DUMMY_EEPROM == true

static uint8_t dummyEepromStorage[256];  // every uint8_t address (the LCD Settings block runs past STORE_SIZE)

// Initialize the EEPROM object for ESP boards, setting aside storage
void EEPROMStore::initialize()
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Dummy: Startup with %d bytes", EEPROMStore::STORE_SIZE);
    memset(dummyEepromStorage, 0, sizeof(dummyEepromStorage));

    displayContents();  // Will always be empty at restart
}

    #if defined(ARDUINO_ARCH_STM32)
void EEPROMStore::service(bool mountIdle)
{
}

bool EEPROMStore::unsaved()
{
    return false;
}
    #endif

// Update the given location with the given value
void EEPROMStore::update(uint8_t location, uint8_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Dummy: Writing %x to %d", value, location);
    dummyEepromStorage[location] = value;
}

// Complete the transaction
void EEPROMStore::commit()
{
    // Nothing to do
}

// Read the value at the given location
uint8_t EEPROMStore::read(uint8_t location)
{
    uint8_t value;
    value = dummyEepromStorage[location];
    LOG(DEBUG_EEPROM, "[EEPROM]: Dummy: Read %x from %d", value, location);
    return value;
}

#elif defined(ESP32)

// Initialize the EEPROM object for ESP boards, setting aside space for storage
void EEPROMStore::initialize()
{
    LOG(DEBUG_EEPROM, "[EEPROM]: ESP32: Startup with %d bytes", STORE_SIZE);
    EEPROM.begin(STORE_SIZE);

    displayContents();
}

// Update the given location with the given value
void EEPROMStore::update(uint8_t location, uint8_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: ESP32: Writing %x to %d", value, location);
    EEPROM.write(location, value);
}

// Complete the transaction
void EEPROMStore::commit()
{
    LOG(DEBUG_EEPROM, "[EEPROM]: ESP32: Committing");
    EEPROM.commit();
}

// Read the value at the given location
uint8_t EEPROMStore::read(uint8_t location)
{
    uint8_t value;
    value = EEPROM.read(location);
    LOG(DEBUG_EEPROM, "[EEPROM]: ESP32: Read %x from %d", value, location);
    return value;
}

#elif defined(ARDUINO_ARCH_RP2040)

// Initialize the flash-backed EEPROM emulation provided by the Philhower
// arduino-pico core. API is identical to the ESP32 path.
void EEPROMStore::initialize()
{
    LOG(DEBUG_EEPROM, "[EEPROM]: RP2040: Startup with %d bytes", STORE_SIZE);
    EEPROM.begin(STORE_SIZE);

    displayContents();
}

// Update the given location with the given value
void EEPROMStore::update(uint8_t location, uint8_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: RP2040: Writing %x to %d", value, location);
    EEPROM.write(location, value);
}

// Complete the transaction (flush RAM cache to flash)
void EEPROMStore::commit()
{
    LOG(DEBUG_EEPROM, "[EEPROM]: RP2040: Committing");
    EEPROM.commit();
}

// Read the value at the given location
uint8_t EEPROMStore::read(uint8_t location)
{
    uint8_t value;
    value = EEPROM.read(location);
    LOG(DEBUG_EEPROM, "[EEPROM]: RP2040: Read %x from %d", value, location);
    return value;
}

#elif defined(ARDUINO_ARCH_STM32)

// AT24C32 on I2C (the pins file's I2C_SDA_PIN / I2C_SCL_PIN, PB7 / PB6 on the Robin E3) when it answers, else
// STM32duino's flash EEPROM emulation (always on a board whose pins file defines no I2C bus). Wire calls are bounded by the core's I2C timeout, so an absent chip cannot
// hang boot: the probe just fails.
#include <Wire.h>
#include "core/storage/I2cEeprom.hpp"
#include "core/storage/FlashCommit.hpp"
#include "core/storage/FlashPageMove.hpp"

namespace {
struct WireBus
{
    bool write(uint8_t dev, const uint8_t* data, size_t n)
    {
        Wire.beginTransmission(dev);
        if (n > 0)
            Wire.write(data, n);
        return Wire.endTransmission() == 0;
    }
    bool read(uint8_t dev, uint8_t* out, size_t n)
    {
        if (Wire.requestFrom(dev, n) != n)
            return false;
        for (size_t i = 0; i < n; i++)
            out[i] = Wire.read();
        return true;
    }
    uint32_t millis() { return ::millis(); }
};
WireBus wireBus;
core::I2cEeprom<WireBus> i2cEeprom(wireBus);
bool useI2cEeprom = false;
// Latched on a failed read or write: a store that cannot be read must never be written, and a half-written
// marker must not be rewritten, or updateFlags() would overwrite the existing flags with blank-looking data.
bool busFailed    = false;
// Flash emulation: reads and writes use the core's RAM copy (filled once at boot); a flush (one erase) happens only from
// service(), with the mount idle (core/storage/FlashCommit.hpp). EEPROM.read()/update() would refill the copy from
// flash or erase per byte, so they are not used.
core::FlashCommit flashCommit;

// Writes the RAM copy to the flash page. The F103RC boards stamp the sentinel first (core/storage/FlashPageMove.hpp):
// it is the page's last byte, programmed last, so only a complete flush leaves it set.
void flushPage()
{
    #if defined(STM32F1xx) && defined(FLASH_BASE_ADDRESS)
    eeprom_buffered_write_byte(core::FlashPageMove::kSentinelAt, core::FlashPageMove::kSentinel);
    #endif
    eeprom_buffer_flush();
}

    #if defined(STM32F1xx) && defined(FLASH_BASE_ADDRESS)
static_assert(FLASH_BASE_ADDRESS == core::FlashPageMove::kNewPage, "F103 settings page: core/storage/FlashPageMove.hpp");
static_assert(E2END == core::FlashPageMove::kSentinelAt, "the sentinel is the emulation page's last byte");

// Reads flash that may not exist (the old page sits above the F103RC's specified 256 KB): with FAULTMASK set (priority
// -1) and CCR.BFHFNMIGN, a data bus fault on the load is ignored instead of taken, and BFSR says whether one happened.
bool probeRead(uint32_t addr, uint8_t *out, size_t n)
{
    const uint32_t ccr = SCB->CCR;
    SCB->CFSR          = SCB_CFSR_BUSFAULTSR_Msk;  // write-one-to-clear
    __disable_fault_irq();
    SCB->CCR = ccr | SCB_CCR_BFHFNMIGN_Msk;
    __DSB();
    __ISB();
    for (size_t i = 0; i < n; i++)
        out[i] = reinterpret_cast<const volatile uint8_t *>(addr)[i];
    __DSB();
    const bool fault = (SCB->CFSR & SCB_CFSR_BUSFAULTSR_Msk) != 0;
    SCB->CCR         = ccr;
    __ISB();
    __enable_fault_irq();
    SCB->CFSR = SCB_CFSR_BUSFAULTSR_Msk;
    return !fault;
}

// Once, at boot: settings saved by an older image in STM32duino's old default page move into the pinned page
// (core/storage/FlashPageMove.hpp). The old page is only read.
void moveOldFlashPage()
{
    uint8_t old[core::FlashPageMove::kBytesUsed];
    const bool readable = probeRead(core::FlashPageMove::kOldPage, old, sizeof old);
    const uint8_t *now = reinterpret_cast<const uint8_t *>(FLASH_BASE_ADDRESS);
    if (!core::FlashPageMove::shouldMove(now, now[core::FlashPageMove::kSentinelAt], readable ? old : nullptr))
        return;
    for (uint16_t i = 0; i < sizeof old; i++)
        eeprom_buffered_write_byte(i, old[i]);
    flushPage();  // at boot, before anything moves; a power cut here leaves the sentinel erased: moved again next boot
    LOG(DEBUG_EEPROM, "[EEPROM]: STM32: settings moved from the old flash page");
}
    #endif
}  // namespace

void EEPROMStore::initialize()
{
#if defined(I2C_SDA_PIN) && defined(I2C_SCL_PIN)
    Wire.setSDA(I2C_SDA_PIN);
    Wire.setSCL(I2C_SCL_PIN);
    Wire.begin();
    useI2cEeprom = i2cEeprom.probe();
#endif
    (void) EEPROM;  // the core's object stays unused: the buffered calls below replace it
    if (!useI2cEeprom)
    {
        eeprom_buffer_fill();
    #if defined(STM32F1xx) && defined(FLASH_BASE_ADDRESS)
        moveOldFlashPage();
    #endif
    }
    LOG(DEBUG_EEPROM, "[EEPROM]: STM32: Using %s", useI2cEeprom ? "AT24C32 (I2C)" : "flash emulation");

    displayContents();
}

void EEPROMStore::service(bool mountIdle)
{
    if (useI2cEeprom || !flashCommit.due(millis(), mountIdle))
        return;
    flushPage();  // one erase + program for every byte changed since the last flush
    flashCommit.flushed();
    LOG(DEBUG_EEPROM, "[EEPROM]: STM32: flash copy written");
}

bool EEPROMStore::unsaved()
{
    return !useI2cEeprom && flashCommit.pending();
}

void EEPROMStore::update(uint8_t location, uint8_t value)
{
    if (!useI2cEeprom)
    {
        if (eeprom_buffered_read_byte(location) != value)  // no flash rewrite when unchanged
        {
            eeprom_buffered_write_byte(location, value);
            flashCommit.noteWrite(millis());
        }
        return;
    }
    if (busFailed)
        return;
    if (!i2cEeprom.update(location, value))
    {
        busFailed = true;
        LOG(DEBUG_EEPROM, "[EEPROM]: STM32: AT24C32 write to %d failed, writes disabled", location);
    }
}

void EEPROMStore::commit()
{
    // Nothing to do
}

uint8_t EEPROMStore::read(uint8_t location)
{
    if (!useI2cEeprom)
        return eeprom_buffered_read_byte(location);
    if (busFailed)
        return 0xFF;
    uint8_t value;
    if (i2cEeprom.tryRead(location, value) || i2cEeprom.tryRead(location, value))
        return value;
    busFailed = true;
    LOG(DEBUG_EEPROM, "[EEPROM]: STM32: AT24C32 read failed at %d, writes disabled", location);
    return 0xFF;
}

#else

// Initialize the EEPROM storage in a platform-independent abstraction
void EEPROMStore::initialize()
{
    LOG(DEBUG_EEPROM, "[EEPROM]: ATMega: Startup");

    displayContents();
}

// Update the given location with the given value
void EEPROMStore::update(uint8_t location, uint8_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: ATMega: Writing8 %x to %d", value, location);
    EEPROM.write(location, value);
}

// Complete the transaction
void EEPROMStore::commit()
{
    // Nothing to do
}

// Read the value at the given location
uint8_t EEPROMStore::read(uint8_t location)
{
    uint8_t value = EEPROM.read(location);
    LOG(DEBUG_EEPROM, "[EEPROM]: ATMega: Read8 %x from %d", value, location);
    return value;
}

#endif

void EEPROMStore::displayContents()
{
#if (DEBUG_LEVEL & (DEBUG_INFO | DEBUG_EEPROM))
    // Read the magic marker byte and state
    uint16_t marker = readUint16(MAGIC_MARKER_AND_FLAGS_ADDR);
    LOG(DEBUG_EEPROM, "[EEPROM]: Magic Marker: %x", marker);

    LOG(DEBUG_INFO, "[EEPROM]: Values? %s", ((marker & MAGIC_MARKER_MASK) == MAGIC_MARKER_VALUE) ? "Yes" : "No");
    LOG(DEBUG_INFO, "[EEPROM]: Extended values? %s", ((marker & EXTENDED_FLAG) == EXTENDED_FLAG) ? "Yes" : "No");
    LOG(DEBUG_INFO, "[EEPROM]: IsPresent(EXTENDED)? %s", (EEPROMStore::isPresent(EXTENDED_FLAG) ? "Yes" : "No"));
    LOG(DEBUG_INFO, "[EEPROM]: Stored HATime: %s", getHATime().ToString());
    LOG(DEBUG_INFO, "[EEPROM]: Stored UTC Offset: %d", getUtcOffset());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Brightness: %d", getBrightness());
    LOG(DEBUG_INFO, "[EEPROM]: Stored RA Steps per Degree: %f", getRAStepsPerDegree());
    LOG(DEBUG_INFO, "[EEPROM]: Stored DEC Steps per Degree: %f", getDECStepsPerDegree());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Speed Factor: %f", getSpeedFactor());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Backlash Correction Steps: %d", getBacklashCorrectionSteps());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Latitude: %s", getLatitude().ToString());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Longitude: %s", getLongitude().ToString());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Pitch Calibration Angle: %f", getPitchCalibrationAngle());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Roll Calibration Angle: %f", getRollCalibrationAngle());
    LOG(DEBUG_INFO, "[EEPROM]: Stored RA Homing Offset: %l", getRAHomingOffset());
    LOG(DEBUG_INFO, "[EEPROM]: Stored AZ Position: %l", getAZPosition());
    LOG(DEBUG_INFO, "[EEPROM]: Stored ALT Position: %l", getALTPosition());
    LOG(DEBUG_INFO, "[EEPROM]: Stored AZ Steps per Degree: %f", getAZStepsPerDegree());
    LOG(DEBUG_INFO, "[EEPROM]: Stored ALT Steps per Degree: %f", getALTStepsPerDegree());
    LOG(DEBUG_INFO, "[EEPROM]: Stored DEC Homing Offset : %l", getDECHomingOffset());
    LOG(DEBUG_INFO, "[EEPROM]: Stored DEC Lower Limit: %l", getDECLowerLimit());
    LOG(DEBUG_INFO, "[EEPROM]: Stored DEC Upper Limit: %l", getDECUpperLimit());
    LOG(DEBUG_INFO, "[EEPROM]: Stored Last Flashed Version: %d", getLastFlashedVersion());
#endif
}

///////////////////////////////////////
// HELPER FUNCTIONS

// Helper to update the given location with the given 8-bit value
void EEPROMStore::updateUint8(EEPROMStore::ItemAddress location, uint8_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Writing8 %x (%d) to %d", value, value, location);
    update(location, value);
}

// Helper to read an 8-bit value from the given location
uint8_t EEPROMStore::readUint8(EEPROMStore::ItemAddress location)
{
    uint8_t value;
    value = read(location);
    LOG(DEBUG_EEPROM, "[EEPROM]: Read8 %x (%d) from %d", value, value, location);
    return value;
}

// Helper to update the given location with the given 8-bit value
void EEPROMStore::updateInt8(EEPROMStore::ItemAddress location, int8_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Writing8 %x (%d) to %d", value, value, location);
    update(location, static_cast<uint8_t>(value));
}

// Helper to read an 8-bit value from the given location
int8_t EEPROMStore::readInt8(EEPROMStore::ItemAddress location)
{
    int8_t value;
    value = static_cast<int8_t>(read(location));
    LOG(DEBUG_EEPROM, "[EEPROM]: Read8 %x (%d) from %d", value, value, location);
    return value;
}

// Helper to update the given location with the given 16-bit value
void EEPROMStore::updateInt16(EEPROMStore::ItemAddress location, int16_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Writing16 %x (%d) to %d", value, value, location);
    update(location, value & 0x00FF);
    update(location + 1, (value >> 8) & 0x00FF);
}

// Helper to read a 16-bit value from the given location
int16_t EEPROMStore::readInt16(EEPROMStore::ItemAddress location)
{
    uint8_t valLo   = read(location);
    uint8_t valHi   = read(location + 1);
    uint16_t uValue = (uint16_t) valLo + (uint16_t) valHi * 256;
    int16_t value   = static_cast<int16_t>(uValue);
    LOG(DEBUG_EEPROM, "[EEPROM]: Read16 %x (%d) from %d", value, value, location);
    return value;
}

// Helper to update the given location with the given 16-bit value
void EEPROMStore::updateUint16(EEPROMStore::ItemAddress location, uint16_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Writing16 %x (%d) to %d", value, value, location);
    update(location, value & 0x00FF);
    update(location + 1, (value >> 8) & 0x00FF);
}

// Helper to read a 16-bit value from the given location
uint16_t EEPROMStore::readUint16(EEPROMStore::ItemAddress location)
{
    uint8_t valLo  = read(location);
    uint8_t valHi  = read(location + 1);
    uint16_t value = (uint16_t) valLo + (uint16_t) valHi * 256;
    LOG(DEBUG_EEPROM, "[EEPROM]: Read16 %x (%d) from %d", value, value, location);
    return value;
}

// Helper to update the given location with the given 32-bit value
void EEPROMStore::updateInt32(EEPROMStore::ItemAddress location, int32_t value)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Writing32 %x (%l) to %d", value, value, location);
    update(location, value & 0x00FF);
    update(location + 1, (value >> 8) & 0x00FF);
    update(location + 2, (value >> 16) & 0x00FF);
    update(location + 3, (value >> 24) & 0x00FF);
}

// Helper to read a 32-bit value from the given location
int32_t EEPROMStore::readInt32(EEPROMStore::ItemAddress location)
{
    uint8_t val1    = read(location);
    uint8_t val2    = read(location + 1);
    uint8_t val3    = read(location + 2);
    uint8_t val4    = read(location + 3);
    uint32_t uValue = (uint32_t) val1 + (uint32_t) val2 * 256 + (uint32_t) val3 * 256 * 256 + (uint32_t) val4 * 256 * 256 * 256;
    int32_t value   = static_cast<int32_t>(uValue);
    LOG(DEBUG_EEPROM, "[EEPROM]: Read32 %x (%l) from %d", value, value, location);
    return value;
}

// Check if the specified item is present in the core set.
// Returns: true - if marker is present and item flag is set
//          false - otherwise
bool EEPROMStore::isPresent(ItemFlag item)
{
    uint16_t marker = readUint16(MAGIC_MARKER_AND_FLAGS_ADDR);

    unsigned check  = (MAGIC_MARKER_MASK | item);
    unsigned result = (MAGIC_MARKER_VALUE | item);
    bool res        = ((marker & check) == result);
    LOG(DEBUG_EEPROM, "[EEPROM]: IsDataPresent (%x). Checking (%x & %x) == %x => %d", item, marker, check, result, res);

    // Data is only present if both magic marker and item flag are present
    //return ((marker & (MAGIC_MARKER_MASK | item)) == (MAGIC_MARKER_VALUE | item));
    return res;
}

// Check if the specified item is present in the extended set.
// Returns: true - if marker is present, estended values are present, and the extended item flag is set
//          false - otherwise
bool EEPROMStore::isPresentExtended(ExtendedItemFlag item)
{
    // Check if any extended data is present
    if (!isPresent(EXTENDED_FLAG))
        return false;  // No extended data present

    // Have extended data, now see if required item is available
    uint16_t marker = readUint16(EXTENDED_FLAGS_ADDR);

    bool result = (marker & item);
    LOG(DEBUG_EEPROM, "[EEPROM]: IsExtendedDataPresent (%x). Checking (%x & %x) => %d", item, marker, item, result);

    return result;
}

// Updates the core flags for the specified item to indicate it is present.
// Note it is only possible to add items, not to remove them.
void EEPROMStore::updateFlags(ItemFlag item)
{
    uint16_t newMarkerAndFlags(MAGIC_MARKER_VALUE | item);

    // Grab any existing flags, if they're there
    uint16_t existingMarkerAndFlags = readUint16(MAGIC_MARKER_AND_FLAGS_ADDR);
    if ((existingMarkerAndFlags & MAGIC_MARKER_MASK) == MAGIC_MARKER_VALUE)
        newMarkerAndFlags |= (existingMarkerAndFlags & FLAGS_MASK);  // Accumulate flags

    updateUint16(MAGIC_MARKER_AND_FLAGS_ADDR, newMarkerAndFlags);
    // We will not commit until the actual item value has been written

    LOG(DEBUG_EEPROM, "[EEPROM]: Marker & flags updated from %x to %x", existingMarkerAndFlags, newMarkerAndFlags);
}

// Updates the core & extended flags for the specified extended item to indicate it is present.
// Note it is only possible to add items, not to remove them.
void EEPROMStore::updateFlagsExtended(ExtendedItemFlag item)
{
    uint16_t extendedFlags(0);
    // Grab any existing flags, if they're there
    if (isPresent(EXTENDED_FLAG))
        extendedFlags = readUint16(EXTENDED_FLAGS_ADDR);

    updateFlags(EXTENDED_FLAG);
    updateUint16(EXTENDED_FLAGS_ADDR, extendedFlags | item);
    // We will not commit until the actual item value has been written

    LOG(DEBUG_EEPROM, "[EEPROM]: Extended flags updated from %x to %x", extendedFlags, extendedFlags | item);
}

///////////////////////////////////////
// APPLICATION INTERFACE

// Erase all data in the store.
void EEPROMStore::clearConfiguration()
{
    for (int i = 0; i < STORE_SIZE; i++)
    {
        update(i, 0);
    }
    commit();  // Complete the transaction
}

// Return the saved Hour Angle (HA)
DayTime EEPROMStore::getHATime()
{
    // There is no item flag for HA - it is assumed to always be present

    return DayTime(readUint8(HA_HOUR_ADDR), readUint8(HA_MINUTE_ADDR), 0);
}

// Store the Hour Angle (HA)
void EEPROMStore::storeHATime(DayTime const &ha)
{
    // There is no item flag for HA - it is assumed to always be present

    updateUint8(HA_HOUR_ADDR, ha.getHours());
    updateUint8(HA_MINUTE_ADDR, ha.getMinutes());
    commit();  // Complete the transaction
}

int EEPROMStore::getUtcOffset()
{
    int utcOffset = 0;
    if (isPresentExtended(UTC_OFFSET_MARKER_FLAG))
    {
        utcOffset = readInt8(UTC_OFFSET_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: UTC OFfset Marker OK! UTC Offset is %d", utcOffset);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for UTC Offset");
    }

    return utcOffset;
}

void EEPROMStore::storeUtcOffset(int utcOffset)
{
    updateInt8(UTC_OFFSET_ADDR, utcOffset);
    updateFlagsExtended(UTC_OFFSET_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Return the dimensionless brightness value for the display.
byte EEPROMStore::getBrightness()
{
    // There is no item flag for brightness - it is assumed to always be present

    byte brightness = readUint8(LCD_BRIGHTNESS_ADDR);
    if (brightness == 0)
        brightness = 10;  // Have a reasonable minimum in case nothing is stored
    return brightness;    // dimensionless scalar
}

// Store the dimensionless brightness value for the display.
void EEPROMStore::storeBrightness(byte brightness)
{
    // There is no item flag for brightness - it is assumed to always be present
    updateUint8(LCD_BRIGHTNESS_ADDR, brightness);
    commit();  // Complete the transaction
}

// Return the RA steps per degree (actually microsteps per degree).
// If it is not present then the default uncalibrated RA_STEPS_PER_DEGREE value is returned.
float EEPROMStore::getRAStepsPerDegree()
{
    float raStepsPerDegree(RA_STEPS_PER_DEGREE);  // Default value

    if (isPresentExtended(RA_NORM_STEPS_MARKER_FLAG))
    {
        // Latest version stores 100x steps/deg for 256 MS
        const float factor = SteppingStorageNormalized / RA_SLEW_MICROSTEPPING;
#if BOARD == BOARD_STM32_MKS_ROBIN_E3
        // One-time migration (core/storage/RaStepsMigration.hpp): the old 400 * 9 default stored by a bench :XSR is
        // dropped (marker cleared) so the 200 * 9 default applies; any other stored value is a calibration and stays.
        const float oldDefault = RA_TRANSMISSION * (400 * 9) * RA_SLEW_MICROSTEPPING / 360.0f;
        if (RA_STEPPER_SPR != 400 * 9 && core::isOldRaStepsDefault(readInt32(RA_NORM_STEPS_DEGREE_ADDR), oldDefault, factor))
        {
            // A failed read latches busFailed: the update below then writes nothing.
            updateUint16(EXTENDED_FLAGS_ADDR, static_cast<uint16_t>(readUint16(EXTENDED_FLAGS_ADDR) & ~RA_NORM_STEPS_MARKER_FLAG));
            commit();
            LOG(DEBUG_EEPROM, "[EEPROM]: Stored RA steps/deg was the old 400 * 9 default: dropped");
            return raStepsPerDegree;
        }
#endif
        raStepsPerDegree = readInt32(RA_NORM_STEPS_DEGREE_ADDR) / factor;
        LOG(DEBUG_EEPROM, "[EEPROM]: RA Normed Marker Present! RA steps/deg is %f", raStepsPerDegree);
    }
    else if (isPresent(RA_STEPS_FLAG))
    {
        // Previous versions stored 10x steps/deg for the specific MS setting
        raStepsPerDegree = 0.1 * readInt16(RA_STEPS_DEGREE_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: RA Marker OK! RA steps/deg is %f", raStepsPerDegree);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for RA steps");
    }

    return raStepsPerDegree;  // microsteps per degree
}

// Store the RA steps per degree (actually microsteps per degree).
void EEPROMStore::storeRAStepsPerDegree(float raStepsPerDegree)
{
    // Store steps as 100x steps/deg at 256 MS.
    const float factor = SteppingStorageNormalized / RA_SLEW_MICROSTEPPING;
    int32_t val        = raStepsPerDegree * factor;
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing RA steps to %l (%f)", val, raStepsPerDegree);

    updateInt32(RA_NORM_STEPS_DEGREE_ADDR, val);
    updateFlagsExtended(RA_NORM_STEPS_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Return the DEC steps per degree for guiding (actually microsteps per degree).
// If it is not present then the default uncalibrated DEC_STEPS_PER_DEGREE value is returned.
float EEPROMStore::getDECStepsPerDegree()
{
    float decStepsPerDegree(DEC_STEPS_PER_DEGREE);  // Default value

    if (isPresentExtended(DEC_NORM_STEPS_MARKER_FLAG))
    {
        // This version stored 100x steps/deg for 256 MS
        const float factor = SteppingStorageNormalized / DEC_SLEW_MICROSTEPPING;
        decStepsPerDegree  = readInt32(DEC_NORM_STEPS_DEGREE_ADDR) / factor;
        LOG(DEBUG_EEPROM, "[EEPROM]: DEC Normed Marker Present! DEC steps/deg is %f", decStepsPerDegree);
    }
    else if (isPresent(DEC_STEPS_FLAG))
    {
        // Previous versions stored 10x steps/deg for the specific MS setting
        decStepsPerDegree = 0.1 * readInt16(DEC_STEPS_DEGREE_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: DEC Marker OK! DEC steps/deg is %f", decStepsPerDegree);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for DEC steps");
    }

    return decStepsPerDegree;  // microsteps per degree
}

// Store the DEC steps per degree for guiding (actually microsteps per degree).
void EEPROMStore::storeDECStepsPerDegree(float decStepsPerDegree)
{
    const float factor = SteppingStorageNormalized / DEC_SLEW_MICROSTEPPING;
    int32_t val        = decStepsPerDegree * factor;
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing DEC steps to %l (%f)", val, decStepsPerDegree);

    updateInt32(DEC_NORM_STEPS_DEGREE_ADDR, val);
    updateFlagsExtended(DEC_NORM_STEPS_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Return the AZ steps per degree (actually microsteps per degree).
// If it is not present then the default uncalibrated AZ_STEPS_PER_DEGREE value is returned.
float EEPROMStore::getAZStepsPerDegree()
{
#if AZ_STEPPER_TYPE != STEPPER_TYPE_NONE
    float azStepsPerDegree(AZIMUTH_STEPS_PER_REV / 360);  // Default value
#else
    float azStepsPerDegree(1);  // Default value
#endif

    if (isPresentExtended(AZ_NORM_STEPS_MARKER_FLAG))
    {
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
        // Latest version stores 100x steps/deg for 256 MS
        const float factor = SteppingStorageNormalized / AZ_MICROSTEPPING;
        azStepsPerDegree   = readInt32(AZ_NORM_STEPS_DEGREE_ADDR) / factor;
        LOG(DEBUG_EEPROM, "[EEPROM]: AZ Normed Marker Present! AZ steps/deg is %f", azStepsPerDegree);
#else
        LOG(DEBUG_EEPROM, "[EEPROM]: AZ marker present but AZ axis disabled; ignoring stored value");
#endif
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for AZ steps");
    }

    return azStepsPerDegree;  // microsteps per degree
}

// Store the AZ steps per degree (actually microsteps per degree).
void EEPROMStore::storeAZStepsPerDegree(float azStepsPerDegree)
{
    // Store steps as 100x steps/deg at 256 MS.
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    const float factor = SteppingStorageNormalized / AZ_MICROSTEPPING;
    int32_t val        = azStepsPerDegree * factor;
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing AZ steps to %l (%f)", val, azStepsPerDegree);

    updateInt32(AZ_NORM_STEPS_DEGREE_ADDR, val);
    updateFlagsExtended(AZ_NORM_STEPS_MARKER_FLAG);
    commit();  // Complete the transaction
#else
    LOG(DEBUG_EEPROM, "[EEPROM]: Skipping AZ steps store; AZ axis disabled");
    (void) azStepsPerDegree;
#endif
}

// Return the ALT steps per degree (actually microsteps per degree).
// If it is not present then the default uncalibrated ALT_STEPS_PER_DEGREE value is returned.
float EEPROMStore::getALTStepsPerDegree()
{
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    float azStepsPerDegree(ALTITUDE_STEPS_PER_REV / 360);  // Default value
#else
    float azStepsPerDegree(1);  // Default value
#endif

    if (isPresentExtended(ALT_NORM_STEPS_MARKER_FLAG))
    {
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
        // Latest version stores 100x steps/deg for 256 MS
        const float factor = SteppingStorageNormalized / ALT_MICROSTEPPING;
        azStepsPerDegree   = readInt32(ALT_NORM_STEPS_DEGREE_ADDR) / factor;
        LOG(DEBUG_EEPROM, "[EEPROM]: ALT Normed Marker Present! ALT steps/deg is %f", azStepsPerDegree);
#else
        LOG(DEBUG_EEPROM, "[EEPROM]: ALT marker present but ALT axis disabled; ignoring stored value");
#endif
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for ALT steps");
    }

    return azStepsPerDegree;  // microsteps per degree
}

// Store the ALT steps per degree (actually microsteps per degree).
void EEPROMStore::storeALTStepsPerDegree(float azStepsPerDegree)
{
    // Store steps as 100x steps/deg at 256 MS.
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    const float factor = SteppingStorageNormalized / ALT_MICROSTEPPING;
    int32_t val        = azStepsPerDegree * factor;
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing ALT steps to %l (%f)", val, azStepsPerDegree);

    updateInt32(ALT_NORM_STEPS_DEGREE_ADDR, val);
    updateFlagsExtended(ALT_NORM_STEPS_MARKER_FLAG);
    commit();  // Complete the transaction
#else
    LOG(DEBUG_EEPROM, "[EEPROM]: Skipping ALT steps store; ALT axis disabled");
    (void) azStepsPerDegree;
#endif
}

int16_t EEPROMStore::getLastFlashedVersion()
{
    if (isPresentExtended(LAST_FLASHED_MARKER_FLAG))
    {
        // This version stored 100x steps/deg for 256 MS
        int16_t version = readInt16(LAST_FLASHED_VERSION);
        LOG(DEBUG_EEPROM, "[EEPROM]: Last Flashed version Marker Present! last version %d", version);
        return version;
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for Last Flashed Version");
    }
    return 0;
}

void EEPROMStore::storeLastFlashedVersion(int16_t version)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing Last flashed version (%d)", version);
    updateInt16(LAST_FLASHED_VERSION, version);
    updateFlagsExtended(LAST_FLASHED_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Return the Speed Factor scalar (dimensionless).
// If it is not present then the default uncalibrated value of 1.0 is returned.
float EEPROMStore::getSpeedFactor()
{
    float speedFactor(1.0);  // Default uncalibrated value

    if (isPresent(SPEED_FACTOR_FLAG))
    {
        // Speed factor bytes are in split locations :-(
        int val     = readUint8(SPEED_FACTOR_LOW_ADDR) + (int) readUint8(SPEED_FACTOR_HIGH_ADDR) * 256;
        speedFactor = 1.0 + val / 10000.0;
        LOG(DEBUG_EEPROM, "[EEPROM]: Speed Marker OK! Speed adjust is %d, speedFactor is %f", val, speedFactor);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for speed factor");
    }

    return speedFactor;
}

// Store the Speed Factor (dimensionless).
void EEPROMStore::storeSpeedFactor(float speedFactor)
{
    // Store the fractional speed factor since it is a number very close to 1
    int32_t val = (speedFactor - 1.0f) * 10000.0f;
    val         = clamp(val, (int32_t) INT16_MIN, (int32_t) INT16_MAX);
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing Speed Factor to %l (%f)", val, speedFactor);

    // Speed factor bytes are in split locations :-(
    updateUint8(SPEED_FACTOR_LOW_ADDR, val & 0xFF);
    updateUint8(SPEED_FACTOR_HIGH_ADDR, (val >> 8) & 0xFF);
    updateFlags(SPEED_FACTOR_FLAG);
    commit();  // Complete the transaction
}

// Return the Backlash Correction step count (microsteps).
// If it is not present then the default value from the configuration is returned.
int16_t EEPROMStore::getBacklashCorrectionSteps()
{
    // Use nominal default values
    int16_t backlashCorrectionSteps(BACKLASH_STEPS);

    if (isPresent(BACKLASH_STEPS_FLAG))
    {
        backlashCorrectionSteps = readInt16(BACKLASH_STEPS_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: Backlash Steps Marker OK! Backlash correction is %d", backlashCorrectionSteps);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for backlash correction");
    }

    return backlashCorrectionSteps;  // Microsteps (slew)
}

// Store the Backlash Correction step count (microsteps).
void EEPROMStore::storeBacklashCorrectionSteps(int16_t backlashCorrectionSteps)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Write: Updating Backlash to %d", backlashCorrectionSteps);

    updateInt16(BACKLASH_STEPS_ADDR, backlashCorrectionSteps);
    updateFlags(BACKLASH_STEPS_FLAG);
    commit();  // Complete the transaction
}

// Return the stored location Latitude.
// If it is not present then the default value of 45 degrees North is returned.
Latitude EEPROMStore::getLatitude()
{
    Latitude latitude(45.0);  // Default value (degrees, +ve is North)

    if (isPresent(LATITUDE_FLAG))
    {
        latitude = Latitude(1.0f * readInt16(LATITUDE_ADDR) / 100.0f);
        LOG(DEBUG_EEPROM, "[EEPROM]: Latitude Marker OK! Latitude is %s", latitude.ToString());
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for latitude");
    }

    return latitude;  // Object
}

// Store the configured location Latitude.
void EEPROMStore::storeLatitude(Latitude const &latitude)
{
    int32_t val = static_cast<int32_t>(roundf(latitude.getTotalHours() * 100.0f));
    val         = clamp(val, (int32_t) INT16_MIN, (int32_t) INT16_MAX);
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing Latitude as %l (%f)", val, latitude.getTotalHours());

    updateInt16(LATITUDE_ADDR, val);
    updateFlags(LATITUDE_FLAG);
    commit();  // Complete the transaction
}

// Return the stored location Longitude.
// If it is not present then the default value of 100 degrees East is returned.
Longitude EEPROMStore::getLongitude()
{
    Longitude longitude(100.0);  // Default value (degrees, +ve is East)

    if (isPresent(LONGITUDE_FLAG))
    {
        longitude = Longitude(1.0f * readInt16(LONGITUDE_ADDR) / 100.0f);
        LOG(DEBUG_EEPROM, "[EEPROM]: Longitude Marker OK! Longitude is %s", longitude.ToString());
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for longitude");
    }

    return longitude;  // Object
}

// Store the configured location Longitude.
void EEPROMStore::storeLongitude(Longitude const &longitude)
{
    int32_t val = static_cast<int32_t>(roundf(longitude.getTotalHours() * 100.0f));
    val         = clamp(val, (int32_t) INT16_MIN, (int32_t) INT16_MAX);
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing Longitude as %l (%f)", val, longitude.getTotalHours());

    updateInt16(LONGITUDE_ADDR, val);
    updateFlags(LONGITUDE_FLAG);
    commit();  // Complete the transaction
}

// Return the stored Pitch Calibration Angle (degrees).
// If it is not present then the default value of 0 degrees.
float EEPROMStore::getPitchCalibrationAngle()
{
    float pitchCalibrationAngle(0);  // degrees

    if (isPresent(PITCH_OFFSET_FLAG))
    {
        int32_t val           = readUint16(PITCH_OFFSET_ADDR);
        pitchCalibrationAngle = (val - 16384) / 100.0;
        LOG(DEBUG_EEPROM, "[EEPROM]: Pitch Offset Marker OK! Pitch Offset is %l (%f)", val, pitchCalibrationAngle);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for Pitch Offset");
    }

    return pitchCalibrationAngle;  // degrees
}

// Store the configured Pitch Calibration Angle (degrees).
void EEPROMStore::storePitchCalibrationAngle(float pitchCalibrationAngle)
{
    int32_t val = (pitchCalibrationAngle * 100) + 16384;
    val         = clamp(val, (int32_t) INT16_MIN, (int32_t) INT16_MAX);
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing Pitch calibration %l (%f)", val, pitchCalibrationAngle);

    updateInt16(PITCH_OFFSET_ADDR, val);
    updateFlags(PITCH_OFFSET_FLAG);
    commit();  // Complete the transaction
}

// Return the stored Roll Calibration Angle (degrees).
// If it is not present then the default value of 0 degrees.
float EEPROMStore::getRollCalibrationAngle()
{
    float rollCalibrationAngle(0);  // degrees

    if (isPresent(ROLL_OFFSET_FLAG))
    {
        int32_t val          = readUint16(ROLL_OFFSET_ADDR);
        rollCalibrationAngle = (val - 16384) / 100.0;
        LOG(DEBUG_EEPROM, "[EEPROM]: Roll Offset Marker OK! Roll Offset is %l (%f)", val, rollCalibrationAngle);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored value for Roll Offset");
    }

    return rollCalibrationAngle;  // degrees
}

// Store the configured Roll Calibration Angle (degrees).
void EEPROMStore::storeRollCalibrationAngle(float rollCalibrationAngle)
{
    int32_t val = (rollCalibrationAngle * 100) + 16384;
    val         = clamp(val, (int32_t) INT16_MIN, (int32_t) INT16_MAX);
    LOG(DEBUG_EEPROM, "[EEPROM]: Storing Roll calibration %l (%f)", val, rollCalibrationAngle);

    updateInt16(ROLL_OFFSET_ADDR, val);
    updateFlags(ROLL_OFFSET_FLAG);
    commit();  // Complete the transaction
}

// Return the stored DEC Lower Limit (slew microsteps relative to home).
// If it is not present then the default value of 0 steps (limits are disabled).
float EEPROMStore::getDECLowerLimit()
{
    float decLowerLimit(0);  // limit angle (deg)

    // Note that flags doesn't verify that _both_ DEC limits have been written - these should always be stored as a pair
    if (isPresentExtended(DEC_LIMIT_MARKER_FLAG))
    {
        decLowerLimit = readInt32(DEC_LOWER_LIMIT_ADDR) / 100.0f;
        LOG(DEBUG_EEPROM, "[EEPROM]: DEC lower limit read as %f", decLowerLimit);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored values for DEC limits");
    }

    return decLowerLimit;  // limit angle (deg)
}

// Store the configured DEC Lower Limit Pos (slew microsteps relative to home).
void EEPROMStore::storeDECLowerLimit(float decLowerLimit)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Write: Updating DEC Lower Limit to %l", decLowerLimit);

    // Note that flags doesn't verify that _both_ DEC limits have been written - these should always be stored as a pair
    updateInt32(DEC_LOWER_LIMIT_ADDR, static_cast<int32_t>(roundf(decLowerLimit * 100.0f)));
    updateFlagsExtended(DEC_LIMIT_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Return the stored DEC Upper Limit (slew microsteps relative to home).
// If it is not present then the default value of 0 steps (limits are disabled).
float EEPROMStore::getDECUpperLimit()
{
    float decUpperLimit(0);  // limit angle (deg)

    // Note that flags doesn't verify that _both_ DEC limits have been written - these should always be stored as a pair
    if (isPresentExtended(DEC_LIMIT_MARKER_FLAG))
    {
        decUpperLimit = readInt32(DEC_UPPER_LIMIT_ADDR) / 100.0f;
        LOG(DEBUG_EEPROM, "[EEPROM]: DEC upper limit read as %f", decUpperLimit);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored values for DEC limits");
    }

    return decUpperLimit;  // limit angle (deg)
}

// Store the configured DEC Upper Limit Pos (slew microsteps relative to home).
void EEPROMStore::storeDECUpperLimit(float decUpperLimit)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Write: Updating DEC Upper Limit to %l", decUpperLimit);

    // Note that flags doesn't verify that _both_ DEC limits have been written - these should always be stored as a pair
    updateInt32(DEC_UPPER_LIMIT_ADDR, static_cast<int32_t>(roundf(decUpperLimit * 100.0f)));
    updateFlagsExtended(DEC_LIMIT_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Get the configured RA Homing offset for Hall sensor homing (slew microsteps relative to home).
int32_t EEPROMStore::getRAHomingOffset()
{
    int32_t raHomingOffset(0);  // microsteps (slew)

    if (isPresentExtended(RA_HOMING_MARKER_FLAG))
    {
        raHomingOffset = readInt32(RA_HOMING_OFFSET_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: RA Homing offset read as %l", raHomingOffset);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored values for RA Homing offset");
    }

    return raHomingOffset;  // microsteps (slew)
}

// Get the configured DEC Homing offset for Hall sensor homing (slew microsteps relative to home).
int32_t EEPROMStore::getDECHomingOffset()
{
    int32_t decHomingOffset(0);  // microsteps (slew)

    if (isPresentExtended(DEC_HOMING_MARKER_FLAG))
    {
        decHomingOffset = readInt32(DEC_HOMING_OFFSET_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: DEC Homing offset read as %l", decHomingOffset);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored values for DEC Homing offset");
    }

    return decHomingOffset;  // microsteps (slew)
}

// Store the configured RA Homing offset for Hall sensor homing (slew microsteps relative to home).
void EEPROMStore::storeRAHomingOffset(int32_t raHomingOffset)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Write: Updating RA Homing offset to %l", raHomingOffset);

    updateInt32(RA_HOMING_OFFSET_ADDR, raHomingOffset);
    updateFlagsExtended(RA_HOMING_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Store the configured DEC Homing offset for Hall sensor homing (slew microsteps relative to home).
void EEPROMStore::storeDECHomingOffset(int32_t decHomingOffset)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Write: Updating DEC Homing offset to %l", decHomingOffset);

    updateInt32(DEC_HOMING_OFFSET_ADDR, decHomingOffset);
    updateFlagsExtended(DEC_HOMING_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Get the current AZ position from home (in steps)
int32_t EEPROMStore::getAZPosition()
{
    int32_t azPosition(0);  // microsteps (slew)

    if (isPresentExtended(AZ_POSITION_MARKER_FLAG))
    {
        azPosition = readInt32(AZ_POSITION_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: AZ position read as %l", azPosition);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored values for AZ position");
    }

    return azPosition;  // microsteps (slew)
}

// Store the current AZ position (in steps)
void EEPROMStore::storeAZPosition(int32_t azPosition)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Write: Updating AZ Position to %l", azPosition);

    updateInt32(AZ_POSITION_ADDR, azPosition);
    updateFlagsExtended(AZ_POSITION_MARKER_FLAG);
    commit();  // Complete the transaction
}

// Get the current ALT position from home (in steps)
int32_t EEPROMStore::getALTPosition()
{
    int32_t altPosition(0);  // microsteps (slew)

    if (isPresentExtended(ALT_POSITION_MARKER_FLAG))
    {
        altPosition = readInt32(ALT_POSITION_ADDR);
        LOG(DEBUG_EEPROM, "[EEPROM]: ALT position read as %l", altPosition);
    }
    else
    {
        LOG(DEBUG_EEPROM, "[EEPROM]: No stored values for ALT position");
    }

    return altPosition;  // microsteps (slew)
}

// Store the current ALT position in steps
void EEPROMStore::storeALTPosition(int32_t altPosition)
{
    LOG(DEBUG_EEPROM, "[EEPROM]: Write: Updating ALT Position to %l", altPosition);

    updateInt32(ALT_POSITION_ADDR, altPosition);
    updateFlagsExtended(ALT_POSITION_MARKER_FLAG);
    commit();  // Complete the transaction
}

#if USE_LCD_UI == 1
bool EEPROMStore::siteStored()
{
    return isPresent(LATITUDE_FLAG) && isPresent(LONGITUDE_FLAG);
}

bool EEPROMStore::getUiSettings(uint8_t *out, uint8_t n)
{
    for (uint8_t i = 0; i < n && i < UI_SETTINGS_BYTES; i++)
    {
        out[i] = readUint8(static_cast<ItemAddress>(UI_SETTINGS_ADDR + i));
    }
    #if !(USE_DUMMY_EEPROM == true) && defined(ARDUINO_ARCH_STM32)
    return !busFailed;  // a failed read returns 0xFF, which can look like a valid value (MinAlt -1)
    #else
    return true;
    #endif
}

void EEPROMStore::storeUiSettings(const uint8_t *in, uint8_t n)
{
    // Values first, the marker (byte 0) last, cleared first on a layout change: a write cut short never leaves a valid-looking
    // block over the wrong layout (core::storeSettingsBlock).
    core::storeSettingsBlock(readUint8(static_cast<ItemAddress>(UI_SETTINGS_ADDR)),
                             in,
                             n < UI_SETTINGS_BYTES ? n : UI_SETTINGS_BYTES,
                             [](uint8_t i, uint8_t v) { updateUint8(static_cast<ItemAddress>(UI_SETTINGS_ADDR + i), v); });
    commit();  // Complete the transaction
}
#endif
