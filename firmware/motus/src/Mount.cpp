#include "../Configuration.hpp"
#include "Utility.hpp"
#include "EPROMStore.hpp"
#include "LcdMenu.hpp"
#include "HallSensorHoming.hpp"
#include "EndSwitches.hpp"
#include "Mount.hpp"
#include "Sidereal.hpp"
#include "core/CalendarMath.hpp"
#include "libs/MappedDict/MappedDict.hpp"

PUSH_NO_WARNINGS
#ifdef NEW_STEPPER_LIB
    #ifdef __AVR_ATmega2560__
        #include "InterruptAccelStepper.h"
        #include "StepperConfiguration.hpp"
    #endif
#endif

#if (INFO_DISPLAY_TYPE == INFO_DISPLAY_TYPE_I2C_SSD1306_128x64)
    #include "SSD1306_128x64_Display.hpp"
#endif
#include <AccelStepper.h>
#if OAC_STM32
    #include "CountingStepper.hpp"
    #include "core/AzAltLimit.hpp"
    #include "core/CoordinateMath.hpp"
    #include "core/RaStepLimit.hpp"
using MountStepper = CountingStepper;  // RA/TRK/DEC/GUIDE/AZ/ALT count their steps for the backlash model
    #define AZALT_ALLOWED(axis, base, steps) azAltMoveAllowed(axis, base, steps)  // the AZ/ALT software limit (azlim, altlim)
    #define BACKLASH_AIM(m, stepper, target) backlashAim(m, stepper, target)
    #define BACKLASH_SETTLE()                endFineForMove()  // before a counter is re-based: a fine move booked, no old debt
    #define FINE_RUNNING(a)                  fineRunning(a)  // a fine RA (0) / DEC (1) move runs (moveFine)
    #define FINE_ANY()                       (_fine[0] || _fine[1])
    // The stepper ISR (TIM6) moves AccelStepper's plain, non-volatile position and speed. Under LTO a busy wait's calls can
    // all be inlined into one loop with no barrier left, so each pass forces a fresh read of them.
    #define ISR_BARRIER() __asm__ __volatile__("" ::: "memory")
#else
using MountStepper = AccelStepper;
    #define AZALT_ALLOWED(axis, base, steps) (true)
    #define BACKLASH_AIM(m, stepper, target) (target)
    #define BACKLASH_SETTLE()
    #define FINE_RUNNING(a) (false)
    #define FINE_ANY()      (false)
    #define ISR_BARRIER()
#endif

#if (RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART) || (DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)                                          \
    || (AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART) || (ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)                                       \
    || (FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
    #include <TMCStepper.h>  // If you get an error here, download the TMCstepper library from "Tools > Manage Libraries"
#endif
POP_NO_WARNINGS

// slewStatus()
#define SLEWING_DEC      0b00000010
#define SLEWING_RA       0b00000001
#define SLEWING_BOTH     0b00000011
#define SLEWING_TRACKING 0b00001000
#define NOT_SLEWING      0b00000000
#define SLEW_MASK_ANY    0b1111

#define UART_CONNECTION_TEST_RETRIES 5

const char *formatStringsDEC[] = {
    "",
    " {d}@ {m}' {s}\"",  // LCD Menu w/ cursor
    "{d}*{m}'{s}#",      // Meade
    "{d} {m}'{s}\"",     // Print
    "{d}@{m}'{s}\"",     // LCD display only
    "{d}{m}{s}",         // Compact
};

const char *formatStringsRA[] = {
    "",
    " %02dh %02dm %02ds",  // LCD Menu w/ cursor
    "%02d:%02d:%02d#",     // Meade
    "%02dh %02dm %02ds",   // Print
    "%02dh%02dm%02ds",     // LCD display only
    "%02d%02d%02d",        // Compact
};

const float siderealDegreesInHour = 14.95904348958;

/////////////////////////////////
//
// CTOR
//
/////////////////////////////////
Mount::Mount(LcdMenu *lcdMenu)
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) || (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    : _azAltWasRunning(false)
#endif
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
      ,
      _stepsPerAZDegree(AZIMUTH_STEPS_PER_REV / 360)
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
      ,
      _stepsPerALTDegree(ALTITUDE_STEPS_PER_REV / 360)
#endif

{
    _commandReceived = 0;

#if (INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE)
    _lastInfoUpdate = millis();
#endif
    _lcdMenu = lcdMenu;
    initializeVariables();
}

void Mount::initializeVariables()
{
    // We are now defaulting to northern hemisphere at 45deg. Switching is now supported
    // at runtime when the Latitude is received via Meade command.
    inNorthernHemisphere = NORTHERN_HEMISPHERE == 1;

    _stepsPerRADegree  = RA_STEPS_PER_DEGREE;   // u-steps per degree when slewing
    _stepsPerDECDegree = DEC_STEPS_PER_DEGREE;  // u-steps per degree when slewing

    _mountStatus       = 0;
    _lastDisplayUpdate = 0;
    _stepperWasRunning = false;
    _suppressTrackingOnArrival = false;
    _latitude          = Latitude(inNorthernHemisphere ? 45.0f : -45.0f);
    _longitude         = Longitude(100.0);
    _zeroPosDEC        = 0.0f;

    _compensateForTrackerOff = false;
    _trackerStoppedAt        = 0;

    _totalDECMove            = 0;
    _totalRAMove             = 0;
    _moveRate                = 4;
    _backlashCorrectionSteps = 0;
    _correctForBacklash      = false;
    _slewingToHome           = false;
    _slewingToPark           = false;
    _decLowerLimit           = 0;
    _decUpperLimit           = 0;

#if USE_GYRO_LEVEL == 1
    _pitchCalibrationAngle = 0;
    _rollCalibrationAngle  = 0;
#endif

    _localUtcOffset          = 0;
    _localStartDate.year     = 2021;
    _localStartDate.month    = 1;
    _localStartDate.day      = 1;
    _localStartTimeSetMillis = -1;
    _lastTRKCheck            = 0;
}

/////////////////////////////////
//
// clearConfiguration
//
/////////////////////////////////
void Mount::clearConfiguration()
{
    EEPROMStore::clearConfiguration();
    initializeVariables();
    readConfiguration();
#if OAC_STM32
    _pointing.geometryChanged();  // m25: steps, limits and the references are reset
#endif
}

/////////////////////////////////
//
// readConfiguration
//
/////////////////////////////////
void Mount::readConfiguration()
{
    LOG(DEBUG_INFO, "[MOUNT]: Reading configuration data from EEPROM");
    readPersistentData();
    LOG(DEBUG_INFO, "[MOUNT]: Done reading configuration data from EEPROM");
}

/////////////////////////////////
//
// readPersistentData
//
/////////////////////////////////
void Mount::readPersistentData()
{
    // EEPROMStore will always return valid data, even if no data is present in the store
    int16_t lastFlashed = EEPROMStore::getLastFlashedVersion();

    // Calculate this running firmwares version.
    String sVersion = String(VERSION);
    int firstDot    = sVersion.indexOf(".");
    int secondDot   = sVersion.indexOf(".", firstDot + 1);
    int16_t version = 10000 * sVersion.substring(1, firstDot).toInt();
    version += 100 * sVersion.substring(firstDot + 1, secondDot).toInt();
    version += sVersion.substring(secondDot + 1).toInt();

    if (lastFlashed != version)
    {
        LOG(DEBUG_INFO, "[MOUNT]: EEPROM: New Flash detected! Flashed from %d to %d.", lastFlashed, version);
        // Write upgrade code here if needed. lastFlashed is 0 if we have never flashed V1.14.x and beyond
        EEPROMStore::storeLastFlashedVersion(version);
        if (lastFlashed < 11307)
        {
            LOG(DEBUG_INFO, "[MOUNT]: EEPROM: First time post 1.13.6, setting AZ and ALT home to 0");
            // Introduced these two in 1.13.7
            EEPROMStore::storeALTPosition(0);
            EEPROMStore::storeAZPosition(0);
        }
    }
    else
    {
        LOG(DEBUG_INFO, "[MOUNT]: EEPROM: Same firmware version as last boot %d.", version);
    }

    _stepsPerRADegree = EEPROMStore::getRAStepsPerDegree();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: RA steps/deg is %f", _stepsPerRADegree);

    _stepsPerDECDegree = EEPROMStore::getDECStepsPerDegree();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: DEC steps/deg is %f", _stepsPerDECDegree);

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepsPerAZDegree = EEPROMStore::getAZStepsPerDegree();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: AZ steps/deg is %f", _stepsPerAZDegree);
#endif

#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepsPerALTDegree = EEPROMStore::getALTStepsPerDegree();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: ALT steps/deg is %f", _stepsPerALTDegree);
#endif
    float speed = EEPROMStore::getSpeedFactor();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: Speed factor is %f", speed);
    setSpeedCalibration(speed, false);

    _backlashCorrectionSteps = EEPROMStore::getBacklashCorrectionSteps();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: Backlash correction is %d", _backlashCorrectionSteps);

    _latitude = EEPROMStore::getLatitude();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: Latitude is %s", _latitude.ToString());

    _longitude = EEPROMStore::getLongitude();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: Longitude is %s", _longitude.ToString());

    _localUtcOffset = EEPROMStore::getUtcOffset();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: UTC offset is %d", _localUtcOffset);

#if USE_GYRO_LEVEL == 1
    _pitchCalibrationAngle = EEPROMStore::getPitchCalibrationAngle();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: Pitch Offset is %f", _pitchCalibrationAngle);

    _rollCalibrationAngle = EEPROMStore::getRollCalibrationAngle();
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: Roll Offset is %f", _rollCalibrationAngle);
#endif

    _decLowerLimit = static_cast<long>(-(EEPROMStore::getDECLowerLimit() * _stepsPerDECDegree));
    if (_decLowerLimit == 0 && DEC_LIMIT_DOWN != 0)
    {
        _decLowerLimit = static_cast<long>(-(DEC_LIMIT_DOWN * _stepsPerDECDegree));
    }
    _decUpperLimit = static_cast<long>((EEPROMStore::getDECUpperLimit() * _stepsPerDECDegree));
    if (_decUpperLimit == 0 && DEC_LIMIT_UP != 0)
    {
        _decUpperLimit = static_cast<long>(DEC_LIMIT_UP * _stepsPerDECDegree);
    }
    LOG(DEBUG_INFO, "[MOUNT]: EEPROM: DEC limits read as %l -> %l", _decLowerLimit, _decUpperLimit);

#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    long altPos = EEPROMStore::getALTPosition();
    _stepperALT->setCurrentPosition(altPos);
#endif

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    long azPos = EEPROMStore::getAZPosition();
    _stepperAZ->setCurrentPosition(azPos);
#endif

    configureHemisphere(_latitude.getTotalHours() > 0);
}

/////////////////////////////////
//
// configureHemisphere
//
/////////////////////////////////
void Mount::configureHemisphere(bool inNorthern, bool force)
{
    if ((inNorthernHemisphere != inNorthern) || force)
    {
        bool wasTracking = isSlewingTRK();
        LOG(DEBUG_ANY, "[SYSTEM]: Hemisphere changed (or forced update) to %s.", inNorthern ? "northern" : "southern");
        LOG(DEBUG_ANY, "[SYSTEM]: Stopping all steppers.");
        stopSlewing(ALL_DIRECTIONS | TRACKING);
        waitUntilStopped(ALL_DIRECTIONS);
#if OAC_STM32
        // The home reference follows the hemisphere (m24 H1): a site typed after Set home moves it by 12 h.
        _zeroPosRA.addHours(core::homeRaOffsetHours(inNorthern) - core::homeRaOffsetHours(inNorthernHemisphere));
#endif
        inNorthernHemisphere = inNorthern;
        bool invertDir       = inNorthernHemisphere ? (RA_INVERT_DIR == 1) : (RA_INVERT_DIR != 1);
        LOG(DEBUG_ANY, "[SYSTEM]: Configured RA steppers, DIR Invert is %d", invertDir);
        _stepperRA->setPinsInverted(invertDir, false, false);
        _stepperTRK->setPinsInverted(invertDir, false, false);
#if OAC_STM32
        endFineForMove();       // a fine move booked before the counters reset (backlash observed too)
        _backlash[0].forget();  // the counter's direction sense flipped
        _fineRem[0] = 0;
        _pointing.geometryChanged();  // m25: the RA counter and the home reference change
#endif

        LOG(DEBUG_ANY, "[SYSTEM]: Reset RA and TRK positions to 0");
        _stepperTRK->setCurrentPosition(0);
        _stepperRA->setCurrentPosition(0);
        if (wasTracking)
        {
            LOG(DEBUG_ANY, "[SYSTEM]: Restarting TRK since it was on.");
            startSlewing(TRACKING);
        }
    }
    else
    {
        LOG(DEBUG_ANY, "[SYSTEM]: Already in %s hemisphere, no action taken.", inNorthernHemisphere ? "northern" : "southern");
    }
}

/////////////////////////////////
//
// configureRAStepper
//
/////////////////////////////////
void Mount::configureRAStepper(byte pin1, byte pin2, uint32_t maxSpeed, uint32_t maxAcceleration)
{
#ifdef NEW_STEPPER_LIB
    _stepperRA = new StepperRaSlew(AccelStepper::DRIVER, pin1, pin2);

    // Use another AccelStepper to run the RA motor as well. This instance tracks earths rotation.
    _stepperTRK = new StepperRaTrk(AccelStepper::DRIVER, pin1, pin2);
#else
    _stepperRA = new MountStepper(AccelStepper::DRIVER, pin1, pin2);

    // Use another AccelStepper to run the RA motor as well. This instance tracks earths rotation.
    _stepperTRK = new MountStepper(AccelStepper::DRIVER, pin1, pin2);
#endif

    _stepperRA->setMaxSpeed(maxSpeed);
    _stepperRA->setAcceleration(maxAcceleration);
    _maxRASpeed        = maxSpeed;
    _cfgRASpeed        = maxSpeed;
    _maxRAAcceleration = maxAcceleration;

    _stepperTRK->setMaxSpeed(5000);
    _stepperTRK->setAcceleration(15000);
}

/////////////////////////////////
//
// configureDECStepper
//
/////////////////////////////////
void Mount::configureDECStepper(byte pin1, byte pin2, uint32_t maxSpeed, uint32_t maxAcceleration)
{
#ifdef NEW_STEPPER_LIB
    _stepperDEC = new StepperDecSlew(AccelStepper::DRIVER, pin1, pin2);

    // Use another AccelStepper to run the DEC motor as well. This instance is used for guiding.
    _stepperGUIDE = new StepperDecTrk(AccelStepper::DRIVER, pin1, pin2);
#else
    _stepperDEC = new MountStepper(AccelStepper::DRIVER, pin1, pin2);

    // Use another AccelStepper to run the DEC motor as well. This instance is used for guiding.
    _stepperGUIDE = new MountStepper(AccelStepper::DRIVER, pin1, pin2);
#endif
    _stepperDEC->setMaxSpeed(maxSpeed);
    _stepperDEC->setAcceleration(maxAcceleration);
    _maxDECSpeed        = maxSpeed;
    _cfgDECSpeed        = maxSpeed;
    _maxDECAcceleration = maxAcceleration;

    _stepperGUIDE->setMaxSpeed(maxSpeed);
    _stepperGUIDE->setAcceleration(maxAcceleration);

#if DEC_INVERT_DIR == 1
    _stepperDEC->setPinsInverted(true, false, false);
    _stepperGUIDE->setPinsInverted(true, false, false);
#endif
    _stepperGUIDE->setCurrentPosition(0);
}

/////////////////////////////////
//
// configureAZStepper / configureALTStepper
//
/////////////////////////////////
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
void Mount::configureAZStepper(byte pin1, byte pin2, int maxSpeed, int maxAcceleration)
{
    #ifdef NEW_STEPPER_LIB
    _stepperAZ = new StepperAzSlew(AccelStepper::DRIVER, pin1, pin2);
    #else
    _stepperAZ = new MountStepper(AccelStepper::DRIVER, pin1, pin2);
    #endif
    _stepperAZ->setMaxSpeed(maxSpeed);
    _stepperAZ->setAcceleration(maxAcceleration);
    _maxAZSpeed        = maxSpeed;
    _maxAZAcceleration = maxAcceleration;
    #if AZ_INVERT_DIR == 1
    _stepperAZ->setPinsInverted(true, false, false);
    #endif
}
#endif

#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
void Mount::configureALTStepper(byte pin1, byte pin2, int maxSpeed, int maxAcceleration)
{
    #ifdef NEW_STEPPER_LIB
    _stepperALT = new StepperAltSlew(AccelStepper::DRIVER, pin1, pin2);
    #else
    _stepperALT = new MountStepper(AccelStepper::DRIVER, pin1, pin2);
    #endif
    _stepperALT->setMaxSpeed(maxSpeed);
    _stepperALT->setAcceleration(maxAcceleration);
    _maxALTSpeed        = maxSpeed;
    _maxALTAcceleration = maxAcceleration;
    #if ALT_INVERT_DIR == 1
    _stepperALT->setPinsInverted(true, false, false);
    #endif
}
#endif

/////////////////////////////////
//
// configureFocusStepper
//
/////////////////////////////////
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
void Mount::configureFocusStepper(byte pin1, byte pin2, int maxSpeed, int maxAcceleration)
{
    #if FOCUS_DRIVER_TYPE == DRIVER_TYPE_ULN2003
    // 28BYJ-48 on a ULN2003: pin1/pin2 are IN1/IN2. Half steps; AccelStepper wants the coils in the order IN1, IN3, IN2, IN4.
    _stepperFocus = new AccelStepper(AccelStepper::HALF4WIRE, pin1, FOCUS_ULN_PIN3, pin2, FOCUS_ULN_PIN4);
    _stepperFocus->disableOutputs();  // all four coils off until the first move
    #elif defined(NEW_STEPPER_LIB)
    _stepperFocus = new StepperFocusSlew(AccelStepper::DRIVER, pin1, pin2);
    #else
    _stepperFocus = new AccelStepper(AccelStepper::DRIVER, pin1, pin2);
    #endif
    _stepperFocus->setMaxSpeed(maxSpeed);
    _stepperFocus->setAcceleration(maxAcceleration);
    _stepperFocus->setSpeed(0);
    _stepperFocus->setCurrentPosition(50000);
    _maxFocusSpeed        = maxSpeed;
    _maxFocusAcceleration = maxAcceleration;
    _maxFocusRateSpeed    = maxSpeed;
}
#endif

#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART                                              \
    || AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART                                           \
    || FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    #if (UART_CONNECTION_TEST_TXRX == 1) || (TEST_VERIFY_MODE == 1)
bool Mount::connectToDriver(const String &driverKind, uint16_t *rmsCurrent)
{
    MappedDict<String, TMC2209Stepper *>::DictEntry_t lookupTable[] = {
        #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        {"RA", _driverRA},
        #endif
        #if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        {"DEC", _driverDEC},
        #endif
        #if ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        {"ALT", _driverALT},
        #endif
        #if AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        {"AZ", _driverAZ},
        #endif
        #if FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        {"FOC", _driverFocus},
        #endif
    };
    auto driverLookup = MappedDict<String, TMC2209Stepper *>(lookupTable, ARRAY_SIZE(lookupTable));

    TMC2209Stepper *driver = nullptr;
    driverLookup.tryGet(driverKind, &driver);

    if (driver != nullptr)
    {
        LOG(DEBUG_STEPPERS, "[STEPPERS]: Testing UART Connection to %s driver...", driverKind.c_str());
        for (int i = 0; i < UART_CONNECTION_TEST_RETRIES; i++)
        {
            if (driver->test_connection() == 0)
            {
                LOG(DEBUG_STEPPERS, "[STEPPERS]: UART connection to %s driver successful.", driverKind.c_str());
                if (rmsCurrent != nullptr)
                {
                    *rmsCurrent = driver->rms_current();
                }
                return true;
            }
            else
            {
                delay(500);
            }
        }
        LOG(DEBUG_STEPPERS, "[STEPPERS]: UART connection to %s driver failed.", driverKind.c_str());
        if (_driverFault == 0)
        {
            _driverFault = driverKind == "RA" ? 1 : (driverKind == "DEC" ? 2 : 3);
        }
        if (driverKind == "AZ")
        {
            _azDriverFailed = true;
        }
        if (driverKind == "ALT")
        {
            _altDriverFailed = true;
        }
        if (driverKind == "FOC")
        {
            _focusDriverFailed = true;
        }
    }
    if (rmsCurrent != nullptr)
    {
        *rmsCurrent = 0;
    }
    return false;
}
    #endif
#endif

/////////////////////////////////
//
// configureRAdriver
// TMC2209 UART only
/////////////////////////////////
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    #if SW_SERIAL_UART == 0
void Mount::configureRAdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverRA = new TMC2209Stepper(serial, rsense, driveraddress);
    _driverRA->begin();
    bool UART_Rx_connected = false;
        #if UART_CONNECTION_TEST_TXRX == 1
    UART_Rx_connected = connectToDriver("RA");
    if (!UART_Rx_connected)
    {
        digitalWrite(RA_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverRA->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverRA->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested RA motor rms_current: %d mA", rmscurrent);
    _driverRA->rms_current(rmscurrent, 1.0f);  //holdMultiplier = 1 to set ihold = irun
    _driverRA->pdn_disable(1);
        #if defined(ARDUINO_ARCH_RP2040)
    _driverRA->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverRA->toff(1);
        #endif
    _driverRA->en_spreadCycle(RA_UART_STEALTH_MODE == 0);
    _driverRA->blank_time(24);
    _driverRA->microsteps(RA_TRACKING_MICROSTEPPING == 1 ? 0 : RA_TRACKING_MICROSTEPPING);  // System starts in tracking mode
    _driverRA->fclktrim(4);
    _driverRA->TCOOLTHRS(0xFFFFF);  //xFFFFF);
    _driverRA->semin(0);            //disable CoolStep so that current is consistent
    _driverRA->SGTHRS(stallvalue);
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual RA motor rms_current: %d mA", _driverRA->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual RA CS value: %d", _driverRA->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual RA vsense: %d", _driverRA->vsense());
    }
}

    #elif SW_SERIAL_UART == 1

void Mount::configureRAdriver(uint16_t RA_SW_RX, uint16_t RA_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverRA = new TMC2209Stepper(RA_SW_RX, RA_SW_TX, rsense, driveraddress);
    _driverRA->beginSerial(19200);
    _driverRA->mstep_reg_select(true);
    _driverRA->pdn_disable(true);
    bool UART_Rx_connected = false;
        #if UART_CONNECTION_TEST_TXRX == 1
    UART_Rx_connected = connectToDriver("RA");
    if (!UART_Rx_connected)
    {
        digitalWrite(RA_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverRA->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverRA->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested RA motor rms_current: %d mA", rmscurrent);
        #if OAC_STM32
    _driverRA->rms_current(rmscurrent, RA_HOLD_PERCENT / 100.0f);  // lower current only at true standstill
    _driverRA->iholddelay(TMC_IHOLDDELAY);
    _driverRA->TPOWERDOWN(TMC_TPOWERDOWN);
    _driverRA->pwm_freq(TMC_PWM_FREQ);
    _driverRA->toff(TMC_TOFF);  // toff 3..5 with tbl 2 (blank_time(24)); toff 1 whines
    _driverRA->en_spreadCycle(RA_UART_STEALTH_MODE == 0);
    _driverRA->TPWMTHRS(TMC_TPWMTHRS);  // stealthChop below this speed, spreadCycle above
        #else
    _driverRA->rms_current(rmscurrent, 1.0f);  //holdMultiplier = 1 to set ihold = irun
        #if defined(ARDUINO_ARCH_RP2040)
    _driverRA->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverRA->toff(1);
        #endif
    _driverRA->en_spreadCycle(RA_UART_STEALTH_MODE == 0);
        #endif
    _driverRA->blank_time(24);
    _driverRA->semin(0);                                                                    //disable CoolStep so that current is consistent
    _driverRA->microsteps(RA_TRACKING_MICROSTEPPING == 1 ? 0 : RA_TRACKING_MICROSTEPPING);  // System starts in tracking mode
    _driverRA->fclktrim(4);
    _driverRA->TCOOLTHRS(0xFFFFF);  //xFFFFF);
    _driverRA->SGTHRS(stallvalue);
        #if OAC_STM32
    _driverRA->GSTAT(0b111);  // clear reset, drv_err, uv_cp: a later reset means the driver re-initialised (Settings > Drivers)
        #endif
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual RA motor rms_current: %d mA", _driverRA->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual RA CS value: %d", _driverRA->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual RA vsense: %d", _driverRA->vsense());
    }
}
    #endif
#endif

/////////////////////////////////
//
// configureDECdriver
// TMC2209 UART only
/////////////////////////////////
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    #if SW_SERIAL_UART == 0
void Mount::configureDECdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverDEC = new TMC2209Stepper(serial, rsense, driveraddress);
    _driverDEC->begin();
    bool UART_Rx_connected = false;
        #if UART_CONNECTION_TEST_TXRX == 1
    UART_Rx_connected = connectToDriver("DEC");
    if (!UART_Rx_connected)
    {
        digitalWrite(DEC_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverDEC->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverDEC->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested DEC motor rms_current: %d mA", rmscurrent);
    _driverDEC->rms_current(rmscurrent, 1.0f);  //holdMultiplier = 1 to set ihold = irun
    _driverDEC->pdn_disable(1);
    _driverDEC->iholddelay(15);
    _driverDEC->TPOWERDOWN(255);
        #if defined(ARDUINO_ARCH_RP2040)
    _driverDEC->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverDEC->toff(1);
        #endif
    _driverDEC->en_spreadCycle(DEC_UART_STEALTH_MODE == 0);
    _driverDEC->blank_time(24);
    _driverDEC->microsteps(
        DEC_GUIDE_MICROSTEPPING == 1 ? 0 : DEC_GUIDE_MICROSTEPPING);  // If 1 then disable microstepping. Start with Guide microsteps.
    _driverDEC->TCOOLTHRS(0xFFFFF);
    _driverDEC->semin(0);  //disable CoolStep so that current is consistent
    _driverDEC->SGTHRS(stallvalue);
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual DEC motor rms_current: %d mA", _driverDEC->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual DEC CS value: %d", _driverDEC->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual DEC vsense: %d", _driverDEC->vsense());
    }
}

    #elif SW_SERIAL_UART == 1

void Mount::configureDECdriver(uint16_t DEC_SW_RX, uint16_t DEC_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverDEC = new TMC2209Stepper(DEC_SW_RX, DEC_SW_TX, rsense, driveraddress);
    _driverDEC->beginSerial(19200);
    _driverDEC->mstep_reg_select(true);
    _driverDEC->pdn_disable(true);
    bool UART_Rx_connected = false;
        #if UART_CONNECTION_TEST_TXRX == 1
    UART_Rx_connected = connectToDriver("DEC");
    if (!UART_Rx_connected)
    {
        digitalWrite(DEC_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverDEC->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverDEC->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested DEC motor rms_current: %d mA", rmscurrent);
        #if OAC_STM32
    _driverDEC->rms_current(rmscurrent, DEC_HOLD_PERCENT / 100.0f);  // lower current only at true standstill
    _driverDEC->iholddelay(TMC_IHOLDDELAY);
    _driverDEC->TPOWERDOWN(TMC_TPOWERDOWN);
    _driverDEC->pwm_freq(TMC_PWM_FREQ);
    _driverDEC->toff(TMC_TOFF);  // toff 3..5 with tbl 2 (blank_time(24)); toff 1 whines
    _driverDEC->en_spreadCycle(DEC_UART_STEALTH_MODE == 0);
    _driverDEC->TPWMTHRS(TMC_TPWMTHRS);  // stealthChop below this speed, spreadCycle above
        #else
    _driverDEC->rms_current(rmscurrent, 1.0f);  //holdMultiplier = 1 to set ihold = irun
        #if defined(ARDUINO_ARCH_RP2040)
    _driverDEC->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverDEC->toff(1);
        #endif
    _driverDEC->en_spreadCycle(DEC_UART_STEALTH_MODE == 0);
        #endif
    _driverDEC->blank_time(24);
    _driverDEC->microsteps(
        DEC_GUIDE_MICROSTEPPING == 1 ? 0 : DEC_GUIDE_MICROSTEPPING);  // If 1 then disable microstepping. Start with Guide microsteps
    _driverDEC->TCOOLTHRS(0xFFFFF);
    _driverDEC->semin(0);  //disable CoolStep so that current is consistent
    _driverDEC->SGTHRS(stallvalue);
        #if OAC_STM32
    _driverDEC->GSTAT(0b111);  // clear reset, drv_err, uv_cp: a later reset means the driver re-initialised (Settings > Drivers)
        #endif
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual DEC motor rms_current: %d mA", _driverDEC->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual DEC CS value: %d", _driverDEC->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual DEC vsense: %d", _driverDEC->vsense());
    }
}
    #endif
#endif

/////////////////////////////////
//
// configureAZdriver
// TMC2209 UART only
/////////////////////////////////
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) && (AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
    #if SW_SERIAL_UART == 0
void Mount::configureAZdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverAZ = new TMC2209Stepper(serial, rsense, driveraddress);
    _driverAZ->begin();
    bool UART_Rx_connected = false;
        #if UART_CONNECTION_TEST_TXRX == 1
    UART_Rx_connected = connectToDriver("AZ");
    if (!UART_Rx_connected)
    {
        digitalWrite(AZ_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverAZ->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverAZ->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested AZ motor rms_current: %d mA", rmscurrent);
    _driverAZ->rms_current(rmscurrent, AZ_MOTOR_HOLD_SETTING / 100.0);  //holdMultiplier = 1 to set ihold = irun
        #if defined(ARDUINO_ARCH_RP2040)
    _driverAZ->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverAZ->toff(1);
        #endif
    _driverAZ->en_spreadCycle(0);
    _driverAZ->blank_time(24);
    _driverAZ->microsteps(AZ_MICROSTEPPING == 1 ? 0 : AZ_MICROSTEPPING);  // If 1 then disable microstepping
    _driverAZ->TCOOLTHRS(0xFFFFF);                                        //xFFFFF);
    _driverAZ->semin(0);                                                  //disable CoolStep so that current is consistent
    _driverAZ->SGTHRS(stallvalue);
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual AZ motor rms_current: %d mA", _driverAZ->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual AZ CS value: %d", _driverAZ->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual AZ vsense: %d", _driverAZ->vsense());
    }
}

    #elif SW_SERIAL_UART == 1

void Mount::configureAZdriver(uint16_t AZ_SW_RX, uint16_t AZ_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverAZ = new TMC2209Stepper(AZ_SW_RX, AZ_SW_TX, rsense, driveraddress);
    _driverAZ->beginSerial(19200);
    _driverAZ->mstep_reg_select(true);
    _driverAZ->pdn_disable(true);
    bool UART_Rx_connected = false;
        #if UART_CONNECTION_TEST_TXRX == 1
    UART_Rx_connected = connectToDriver("AZ");
    if (!UART_Rx_connected)
    {
        digitalWrite(AZ_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverAZ->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverAZ->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested AZ motor rms_current: %d mA", rmscurrent);
    _driverAZ->rms_current(rmscurrent, AZ_MOTOR_HOLD_SETTING / 100.0);  //holdMultiplier = 1 to set ihold = irun
        #if OAC_STM32
    _driverAZ->iholddelay(TMC_IHOLDDELAY);
    _driverAZ->TPOWERDOWN(TMC_TPOWERDOWN);
    _driverAZ->pwm_freq(TMC_PWM_FREQ);
    _driverAZ->toff(TMC_TOFF);          // toff 3..5 with tbl 2 (blank_time(24)); toff 1 whines
        #elif defined(ARDUINO_ARCH_RP2040)
    _driverAZ->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverAZ->toff(1);
        #endif
    _driverAZ->en_spreadCycle(0);
    _driverAZ->blank_time(24);
    _driverAZ->microsteps(AZ_MICROSTEPPING == 1 ? 0 : AZ_MICROSTEPPING);  // If 1 then disable microstepping
    _driverAZ->TCOOLTHRS(0xFFFFF);                                        //xFFFFF);
    _driverAZ->semin(0);                                                  //disable CoolStep so that current is consistent
    _driverAZ->SGTHRS(stallvalue);
        #if OAC_STM32
    _driverAZ->GSTAT(0b111);  // clear reset, drv_err, uv_cp: a later reset means the driver re-initialised (Settings > Drivers)
        #endif
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual AZ motor rms_current: %d mA", _driverAZ->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual AZ CS value: %d", _driverAZ->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual AZ vsense: %d", _driverAZ->vsense());
    }
}
    #endif
#endif

/////////////////////////////////
//
// configureALTdriver
// TMC2209 UART only
/////////////////////////////////
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE) && (ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
    #if SW_SERIAL_UART == 0
void Mount::configureALTdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverALT = new TMC2209Stepper(serial, rsense, driveraddress);
    _driverALT->begin();
    bool UART_Rx_connected = false;
        #if UART_CONNECTION_TEST_TXRX == 1
    UART_Rx_connected = connectToDriver("ALT");
    if (!UART_Rx_connected)
    {
        digitalWrite(ALT_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverALT->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverALT->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested ALT motor rms_current: %d mA", rmscurrent);
    _driverALT->rms_current(rmscurrent, ALT_MOTOR_HOLD_SETTING / 100.0);  //holdMultiplier = 1 to set ihold = irun
        #if defined(ARDUINO_ARCH_RP2040)
    _driverALT->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverALT->toff(1);
        #endif
    _driverALT->en_spreadCycle(0);
    _driverALT->blank_time(24);
    _driverALT->microsteps(ALT_MICROSTEPPING == 1 ? 0 : ALT_MICROSTEPPING);  // If 1 then disable microstepping
    _driverALT->TCOOLTHRS(0xFFFFF);                                          //xFFFFF);
    _driverALT->semin(0);                                                    //disable CoolStep so that current is consistent
    _driverALT->SGTHRS(stallvalue);
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual ALT motor rms_current: %d mA", _driverALT->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual ALT CS value: %d", _driverALT->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual ALT vsense: %d", _driverALT->vsense());
    }
}

    #elif SW_SERIAL_UART == 1

void Mount::configureALTdriver(uint16_t ALT_SW_RX, uint16_t ALT_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverALT = new TMC2209Stepper(ALT_SW_RX, ALT_SW_TX, rsense, driveraddress);
    _driverALT->beginSerial(19200);
    _driverALT->mstep_reg_select(true);
    _driverALT->pdn_disable(true);
        #if UART_CONNECTION_TEST_TXRX == 1
    bool UART_Rx_connected = false;
    UART_Rx_connected      = connectToDriver("ALT");
    if (!UART_Rx_connected)
    {
        digitalWrite(ALT_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverALT->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverALT->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS, "[MOUNT]: Requested ALT motor rms_current: %d mA", rmscurrent);
    _driverALT->rms_current(rmscurrent, ALT_MOTOR_HOLD_SETTING / 100.0);  //holdMultiplier = 1 to set ihold = irun
        #if OAC_STM32
    _driverALT->iholddelay(TMC_IHOLDDELAY);
    _driverALT->TPOWERDOWN(TMC_TPOWERDOWN);
    _driverALT->pwm_freq(TMC_PWM_FREQ);
    _driverALT->toff(TMC_TOFF);          // toff 3..5 with tbl 2 (blank_time(24)); toff 1 whines
        #elif defined(ARDUINO_ARCH_RP2040)
    _driverALT->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverALT->toff(1);
        #endif
    _driverALT->en_spreadCycle(0);
    _driverALT->blank_time(24);
    _driverALT->microsteps(ALT_MICROSTEPPING == 1 ? 0 : ALT_MICROSTEPPING);  // If 1 then disable microstepping
    _driverALT->TCOOLTHRS(0xFFFFF);                                          //xFFFFF);
    _driverALT->semin(0);                                                    //disable CoolStep so that current is consistent
    _driverALT->SGTHRS(stallvalue);
        #if OAC_STM32
    _driverALT->GSTAT(0b111);  // clear reset, drv_err, uv_cp: a later reset means the driver re-initialised (Settings > Drivers)
        #endif
        #if UART_CONNECTION_TEST_TXRX == 1
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual ALT motor rms_current: %d mA", _driverALT->rms_current());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual ALT CS value: %d", _driverALT->cs_actual());
        LOG(DEBUG_STEPPERS, "[MOUNT]: Actual ALT vsense: %d", _driverALT->vsense());
    }
        #endif
}
    #endif
#endif

/////////////////////////////////
//
// configureFocusdriver
// TMC2209 UART only
/////////////////////////////////
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE) && (FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
    #if SW_SERIAL_UART == 0
void Mount::configureFocusDriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverFocus = new TMC2209Stepper(serial, rsense, driveraddress);
    _driverFocus->begin();
        #if UART_CONNECTION_TEST_TXRX == 1
    bool UART_Rx_connected = false;
    UART_Rx_connected      = connectToDriver("FOC");
    if (!UART_Rx_connected)
    {
        digitalWrite(FOCUS_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverFocus->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverFocus->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Requested Focus motor rms_current: %d mA", rmscurrent);
    _driverFocus->rms_current(rmscurrent, FOCUSER_MOTOR_HOLD_SETTING / 100.f);  //holdMultiplier = 1 to set ihold = irun
        #if OAC_STM32
    _driverFocus->iholddelay(TMC_IHOLDDELAY);
    _driverFocus->TPOWERDOWN(TMC_TPOWERDOWN);
    _driverFocus->pwm_freq(TMC_PWM_FREQ);
    _driverFocus->toff(TMC_TOFF);  // toff 3..5 with tbl 2 (blank_time(24)); toff 1 whines
        #elif defined(ARDUINO_ARCH_RP2040)
    _driverFocus->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverFocus->toff(1);
        #endif
    _driverFocus->en_spreadCycle(FOCUS_UART_STEALTH_MODE == 0);
    _driverFocus->blank_time(24);
    _driverFocus->microsteps(FOCUS_MICROSTEPPING == 1 ? 0 : FOCUS_MICROSTEPPING);  // If 1 then disable microstepping
    _driverFocus->TCOOLTHRS(0xFFFFF);                                              //xFFFFF);
    _driverFocus->semin(0);                                                        //disable CoolStep so that current is consistent
    _driverFocus->SGTHRS(stallvalue);
        #if UART_CONNECTION_TEST_TXRX == 1
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Actual Focus motor rms_current: %d mA", _driverFocus->rms_current());
        LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Actual Focus CS value: %d", _driverFocus->cs_actual());
        LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Actual Focus vsense: %d", _driverFocus->vsense());
    }
        #endif

        #if FOCUSER_ALWAYS_ON == 1
    LOG(DEBUG_FOCUS, "[FOCUS]: Always on -> TMC2209U enabling driver pin.");
        #if OAC_STM32
    if (!_focusDriverFailed)  // a failed UART test keeps EN high
        #endif
    {
        digitalWrite(FOCUS_EN_PIN, LOW);  // Logic LOW to enable driver
    }
        #endif
}

    #elif SW_SERIAL_UART == 1

void Mount::configureFocusDriver(
    uint16_t FOCUS_SW_RX, uint16_t FOCUS_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue)
{
    _driverFocus = new TMC2209Stepper(FOCUS_SW_RX, FOCUS_SW_TX, rsense, driveraddress);
    _driverFocus->beginSerial(19200);
    _driverFocus->mstep_reg_select(true);
    _driverFocus->pdn_disable(true);
        #if UART_CONNECTION_TEST_TXRX == 1
    bool UART_Rx_connected = false;
    UART_Rx_connected      = connectToDriver("FOC");
    if (!UART_Rx_connected)
    {
        digitalWrite(FOCUS_EN_PIN,
                     HIGH);  //Disable motor for safety reasons if UART connection fails to avoid operating at incorrect rms_current
    }
        #endif
    _driverFocus->toff(0);
        #if USE_VREF == 0  //By default, Vref is ignored when using UART to specify rms current.
    _driverFocus->I_scale_analog(false);
        #endif
    LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Requested Focus motor rms_current: %d mA", rmscurrent);
    _driverFocus->rms_current(rmscurrent, FOCUSER_MOTOR_HOLD_SETTING / 100.f);  //holdMultiplier = 1 to set ihold = irun
        #if OAC_STM32
    _driverFocus->iholddelay(TMC_IHOLDDELAY);
    _driverFocus->TPOWERDOWN(TMC_TPOWERDOWN);
    _driverFocus->pwm_freq(TMC_PWM_FREQ);
    _driverFocus->toff(TMC_TOFF);  // toff 3..5 with tbl 2 (blank_time(24)); toff 1 whines
        #elif defined(ARDUINO_ARCH_RP2040)
    _driverFocus->toff(4);  // toff>=3 required for StealthChop slow-decay phase
        #else
    _driverFocus->toff(1);
        #endif
    _driverFocus->en_spreadCycle(FOCUS_UART_STEALTH_MODE == 0);
    _driverFocus->blank_time(24);
    _driverFocus->microsteps(FOCUS_MICROSTEPPING == 1 ? 0 : FOCUS_MICROSTEPPING);  // If 1 then disable microstepping
    _driverFocus->TCOOLTHRS(0xFFFFF);                                              //xFFFFF);
    _driverFocus->semin(0);                                                        //disable CoolStep so that current is consistent
    _driverFocus->SGTHRS(stallvalue);
        #if UART_CONNECTION_TEST_TXRX == 1
    if (UART_Rx_connected)
    {
        LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Actual Focus motor rms_current: %d mA", _driverFocus->rms_current());
        LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Actual Focus CS value: %d", _driverFocus->cs_actual());
        LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: Actual Focus vsense: %d", _driverFocus->vsense());
    }
        #endif
        #if FOCUSER_ALWAYS_ON == 1
    LOG(DEBUG_FOCUS, "[FOCUS]: Always on -> TMC2209U enabling driver pin.");
        #if OAC_STM32
    if (!_focusDriverFailed)  // a failed UART test keeps EN high
        #endif
    {
        digitalWrite(FOCUS_EN_PIN, LOW);  // Logic LOW to enable driver
    }
        #endif
}
    #endif
#endif

/////////////////////////////////
//
// getSpeedCalibration
//
/////////////////////////////////
float Mount::getSpeedCalibration()
{
    return _trackingSpeedCalibration;
}

/////////////////////////////////
//
// setSpeedCalibration
//
/////////////////////////////////
void Mount::setSpeedCalibration(float val, bool saveToStorage)
{
    LOG(DEBUG_MOUNT, "[MOUNT]: Updating speed calibration from %f to %f", _trackingSpeedCalibration, val);
    _trackingSpeedCalibration = val;

    LOG(DEBUG_MOUNT, "[MOUNT]: Current tracking speed is %f steps/sec", _trackingSpeed);

    // Tracking speed has to be exactly the rotation speed of the earth. The earth rotates 360° per astronomical day.
    // This is 23h 56m 4.0905s, therefore the dimensionless _trackingSpeedCalibration = (23h 56m 4.0905s / 24 h) * mechanical calibration factor
    // Also compensate for higher precision microstepping in tracking mode (_stepsPerRADegree uses slewing MS for calculations)
    _trackingSpeed = _trackingSpeedCalibration * _stepsPerRADegree * (RA_TRACKING_MICROSTEPPING / RA_SLEW_MICROSTEPPING) * 360.0f
                     / SIDEREAL_SECONDS_PER_DAY;  // (fraction of day) * u-steps/deg * (u-steps/u-steps) * deg / (sec/day) = u-steps / sec
    LOG(DEBUG_MOUNT, "[MOUNT]: RA steps per degree is %f steps/deg", _stepsPerRADegree);
    LOG(DEBUG_MOUNT, "[MOUNT]: New tracking speed is %f steps/sec", _trackingSpeed);

    LOG(DEBUG_MOUNT, "[MOUNT]: FactorToSpeed : %s, %s", String(val, 6).c_str(), String(_trackingSpeed, 6).c_str());

    if (saveToStorage)
        EEPROMStore::storeSpeedFactor(_trackingSpeedCalibration);

    // If we are currently tracking, update the speed. No need to update microstepping mode
    if (isSlewingTRK())
    {
        LOG(DEBUG_STEPPERS, "[MOUNT]: SpeedCalibration TRK.setSpeed(%f)", _trackingSpeed);
        _stepperTRK->setSpeed(_trackingSpeed);
    }
}

#if USE_GYRO_LEVEL == 1
/////////////////////////////////
//
// getPitchCalibrationAngle
//
// The pitch value at which the mount is level
/////////////////////////////////
float Mount::getPitchCalibrationAngle()
{
    return _pitchCalibrationAngle;
}

/////////////////////////////////
//
// setPitchCalibrationAngle
//
/////////////////////////////////
void Mount::setPitchCalibrationAngle(float angle)
{
    _pitchCalibrationAngle = angle;
    EEPROMStore::storePitchCalibrationAngle(_pitchCalibrationAngle);
}

/////////////////////////////////
//
// getRollCalibration
//
// The roll value at which the mount is level
/////////////////////////////////
float Mount::getRollCalibrationAngle()
{
    return _rollCalibrationAngle;
}

/////////////////////////////////
//
// setRollCalibration
//
/////////////////////////////////
void Mount::setRollCalibrationAngle(float angle)
{
    _rollCalibrationAngle = angle;
    EEPROMStore::storeRollCalibrationAngle(_rollCalibrationAngle);
}
#endif

/////////////////////////////////
//
// getStepsPerDegree
//
/////////////////////////////////
float Mount::getStepsPerDegree(StepperAxis which)
{
    if (which == RA_STEPS)
    {
        return _stepsPerRADegree;  // u-steps/degree
    }
    if (which == DEC_STEPS)
    {
        return _stepsPerDECDegree;  // u-steps/degree
    }
    if (which == AZIMUTH_STEPS)
    {
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
        return _stepsPerAZDegree;  // u-steps/degree
#else
        return 1;
#endif
    }
    if (which == ALTITUDE_STEPS)
    {
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
        return _stepsPerALTDegree;  // u-steps/degree
#else
        return 1;
#endif
    }

    return 0;
}

/////////////////////////////////
//
// setStepsPerDegree
//
/////////////////////////////////
// Function to set steps per degree for each axis. This function stores the value in persistent storage.
void Mount::setStepsPerDegree(StepperAxis which, float steps)
{
#if OAC_STM32
    if ((which == DEC_STEPS && steps != _stepsPerDECDegree) || (which == RA_STEPS && steps != _stepsPerRADegree))
    {
        _pointing.geometryChanged();  // m25: the counters mean other angles now
    }
#endif
    if (which == DEC_STEPS)
    {
        _stepsPerDECDegree = steps;
        EEPROMStore::storeDECStepsPerDegree(_stepsPerDECDegree);
    }
    else if (which == RA_STEPS)
    {
        _stepsPerRADegree = steps;
        EEPROMStore::storeRAStepsPerDegree(_stepsPerRADegree);
        setSpeedCalibration(_trackingSpeedCalibration, false);
    }
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    else if (which == AZIMUTH_STEPS)
    {
        _stepsPerAZDegree = steps;
        EEPROMStore::storeAZStepsPerDegree(_stepsPerAZDegree);
    }
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    else if (which == ALTITUDE_STEPS)
    {
        _stepsPerALTDegree = steps;
        EEPROMStore::storeALTStepsPerDegree(_stepsPerALTDegree);
    }
#endif
}

/////////////////////////////////
//
// getBacklashCorrection
//
/////////////////////////////////
int Mount::getBacklashCorrection()
{
    return _backlashCorrectionSteps;
}

/////////////////////////////////
//
// getMountHardwareInfo
//
/////////////////////////////////
String Mount::getStepperInfo()
{
    String ret = "";

#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    ret += "TU";
#elif RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_STANDALONE
    ret += "TS";
#elif RA_DRIVER_TYPE == DRIVER_TYPE_A4988_GENERIC
    ret += "A";
#else
    ret += "?";
#endif

    ret += ",";
    ret += String(RA_SLEW_MICROSTEPPING);
    ret += ",";
    ret += String(RA_TRACKING_MICROSTEPPING);

    ret += "|";

#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    ret += "TU";
#elif DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_STANDALONE
    ret += "TS";
#elif DEC_DRIVER_TYPE == DRIVER_TYPE_A4988_GENERIC
    ret += "A";
#else
    ret += "?";
#endif

    ret += ",";
    ret += String(DEC_SLEW_MICROSTEPPING);
    ret += ",";
    ret += String(DEC_GUIDE_MICROSTEPPING);

    ret += "|";

    return ret;
}

/////////////////////////////////
//
// getMountHardwareInfo
//
/////////////////////////////////
String Mount::getMountHardwareInfo()
{
    String ret = F("Unknown,");
#if defined(ESP32)
    ret = F("ESP32,");
#elif defined(__AVR_ATmega2560__)
    ret = F("Mega,");
#elif defined(ARDUINO_ARCH_RP2040)
    ret = F("RP2040,");
#elif defined(ARDUINO_ARCH_STM32)
    ret = F("STM32F103,");
#endif

    ret += F("NEMA|");

    ret += String(RA_PULLEY_TEETH) + "|";
    ret += String(RA_STEPPER_SPR) + ",";

    ret += F("NEMA|");

    ret += String(DEC_PULLEY_TEETH) + "|";
    ret += String(DEC_STEPPER_SPR) + ",";

#if USE_GPS == 1
    ret += F("GPS,");
#else
    ret += F("NO_GPS,");
#endif

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) && (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    ret += F("AUTO_AZ_ALT,");
#elif (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    ret += F("AUTO_AZ,");
#elif (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    ret += F("AUTO_ALT,");
#else
    ret += F("NO_AZ_ALT,");
#endif

#if USE_GYRO_LEVEL == 1
    ret += F("GYRO,");
#else
    ret += F("NO_GYRO,");
#endif

#if DISPLAY_TYPE == DISPLAY_TYPE_NONE
    ret += F("NO_LCD,");
#elif DISPLAY_TYPE == DISPLAY_TYPE_LCD_KEYPAD
    ret += F("LCD_KEYPAD,");
#elif DISPLAY_TYPE == DISPLAY_TYPE_LCD_KEYPAD_I2C_MCP23008
    ret += F("LCD_I2C_MCP23008,");
#elif DISPLAY_TYPE == DISPLAY_TYPE_LCD_KEYPAD_I2C_MCP23017
    ret += F("LCD_I2C_MCP23017,");
#elif DISPLAY_TYPE == DISPLAY_TYPE_LCD_JOY_I2C_SSD1306
    ret += F("LCD_JOY_I2C_SSD1306,");
#endif

#if INFO_DISPLAY_TYPE == DISPLAY_TYPE_NONE
    ret += F("NO_INFO_DISP,");
#elif INFO_DISPLAY_TYPE == INFO_DISPLAY_TYPE_I2C_SSD1306_128x64
    ret += F("INFO_I2C_SSD1306_128x64,");
    // To add new display types, format this string in the same way: INFO_<interface>_<chip>_<resolution>
#else
    ret += F("INFO_UNKNOWN,");
#endif

#if FOCUS_STEPPER_TYPE == STEPPER_TYPE_NONE
    ret += F("NO_FOC,");
#else
    ret += F("FOC,");
#endif

#if USE_HALL_SENSOR_RA_AUTOHOME == 1
    ret += F("HSAH,");
#else
    ret += F("NO_HSAH,");
#endif
#if USE_HALL_SENSOR_DEC_AUTOHOME == 1
    ret += F("HSAV,");
#else
    ret += F("NO_HSAV,");
#endif

#if (USE_RA_END_SWITCH == 1) || (USE_DEC_END_SWITCH == 1)
    ret += F("ENDSW");
    #if (USE_RA_END_SWITCH == 1)
    ret += F("_RA");
    #endif
    #if (USE_DEC_END_SWITCH == 1)
    ret += F("_DEC");
    #endif
    ret += F(",");
#else
    ret += F("NO_ENDSW,");
#endif

    return ret;
}

/////////////////////////////////
//
// setBacklashCorrection
//
/////////////////////////////////
// Function to set steps per degree for each axis. This function stores the value in persistent storage.
void Mount::setBacklashCorrection(int steps)
{
    _backlashCorrectionSteps = steps;
    EEPROMStore::storeBacklashCorrectionSteps(_backlashCorrectionSteps);
}

/////////////////////////////////
//
// setSlewRate
//
/////////////////////////////////
void Mount::setSlewRate(int rate)
{
    _moveRate           = clamp(rate, 1, 4);
    float speedFactor[] = {0, 0.05, 0.2, 0.5, 1.0};
    LOG(DEBUG_MOUNT, "[MOUNT]: setSlewRate, rate is %d -> %f", _moveRate, speedFactor[_moveRate]);
    _stepperDEC->setMaxSpeed(speedFactor[_moveRate] * _maxDECSpeed);
    _stepperRA->setMaxSpeed(speedFactor[_moveRate] * _maxRASpeed);
    LOG(DEBUG_MOUNT, "[MOUNT]: setSlewRate, new speeds are RA: %f  DEC: %f", _stepperRA->maxSpeed(), _stepperDEC->maxSpeed());
}

/////////////////////////////////
//
// setSlewRate
//
/////////////////////////////////
int Mount::getSlewRate()
{
    return _moveRate;
}

/////////////////////////////////
//
// setHA
//
/////////////////////////////////
void Mount::setHA(const DayTime &haTime)
{
    LOG(DEBUG_MOUNT, "[MOUNT]: setHA:  HA is %s", haTime.ToString());
    DayTime lst = DayTime(POLARIS_RA_HOUR, POLARIS_RA_MINUTE, POLARIS_RA_SECOND);
    lst.addTime(haTime);
    setLST(lst);
}

/////////////////////////////////
//
// HA
//
/////////////////////////////////
const DayTime Mount::HA() const
{
    // LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: Get HA.");
    // LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: Polaris adjust: %s", DayTime(POLARIS_RA_HOUR, POLARIS_RA_MINUTE, POLARIS_RA_SECOND).ToString());
    DayTime ha = _LST;
    // LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: LST: %s", _LST.ToString());
    ha.subtractTime(DayTime(POLARIS_RA_HOUR, POLARIS_RA_MINUTE, POLARIS_RA_SECOND));
    // LOG(DEBUG_MOUNT, "[MOUNT]: GetHA: LST-Polaris is HA %s", ha.ToString());
    return ha;
}

/////////////////////////////////
//
// setLST
//
/////////////////////////////////
void Mount::setLST(const DayTime &lst)
{
    _LST       = lst;
    _zeroPosRA = lst;
#if defined(OAM) || defined(OAE)
    #if OAC_STM32
    _zeroPosRA.addHours(core::homeRaOffsetHours(inNorthernHemisphere));  // -6 h in the south (m24, test_south_sim H1)
    #else
    _zeroPosRA.addHours(6);  // shift allcoordinates by 90° for EQ mount movement
    #endif
#endif
#if OAC_STM32
    _pointing.geometryChanged();  // m25: a new RA home reference (:SS, :SH, every date, time or longitude change)
#endif
    LOG(DEBUG_MOUNT, "[MOUNT]: Set LST and ZeroPosRA to: %s", _LST.ToString());
}

/////////////////////////////////
//
// setLatitude
//
/////////////////////////////////
void Mount::setLatitude(Latitude latitude)
{
    LOG(DEBUG_GENERAL, "[MOUNT]: Setting longitude to %fs", latitude.getTotalHours());
    _latitude = latitude;
    configureHemisphere(_latitude.getTotalHours() > 0);
    EEPROMStore::storeLatitude(_latitude);
#if OAC_STM32
    _siteSet |= 1;  // setup locks: the stored site loads at boot but counts only once both halves are set or confirmed
#endif
}

/////////////////////////////////
//
// setLongitude
//
/////////////////////////////////
void Mount::setLongitude(Longitude longitude)
{
    LOG(DEBUG_GENERAL, "[MOUNT]: Setting longitude to %fs", longitude.getTotalHours());
    _longitude = longitude;
    EEPROMStore::storeLongitude(_longitude);
#if OAC_STM32
    _siteSet |= 2;
#endif

    autoCalcHa();
}

/////////////////////////////////
//
// latitude
//
/////////////////////////////////
const Latitude Mount::latitude() const
{
    return _latitude;
}
/////////////////////////////////
//
// longitude
//
/////////////////////////////////
const Longitude Mount::longitude() const
{
    return _longitude;
}

/////////////////////////////////
//
// targetRA
//
/////////////////////////////////
// Get a reference to the target RA value.
DayTime &Mount::targetRA()
{
    return _targetRA;
}

/////////////////////////////////
//
// targetDEC
//
/////////////////////////////////
// Get a reference to the target DEC value.
Declination &Mount::targetDEC()
{
    return _targetDEC;
}

/////////////////////////////////
//
// currentRA
//
/////////////////////////////////
// Get current RA value.
const DayTime Mount::currentRA() const
{
    return currentRAHours();
}

float Mount::currentRAHours() const
{
    // How many steps moves the RA ring one sidereal hour along. One sidereal hour moves just shy of 15 degrees
    float stepsPerSiderealHour = _stepsPerRADegree * siderealDegreesInHour;              // u-steps/degree * degrees/hr = u-steps/hr
    float hourPos              = -_stepperRA->currentPosition() / stepsPerSiderealHour;  // u-steps / u-steps/hr = hr

    hourPos += _zeroPosRA.getTotalHours();

    const float degreePos = (_stepperDEC->currentPosition() / _stepsPerDECDegree) + _zeroPosDEC;
    if (degreePos < 0)
    {
        hourPos += 12;
        if (hourPos > 24)
            hourPos -= 24;
    }

    // Make sure we are normalized
    if (hourPos < 0)
        hourPos += 24;
    if (hourPos > 24)
        hourPos -= 24;

    return hourPos;
}

/////////////////////////////////
//
// currentDEC
//
/////////////////////////////////
// Get current DEC value.
const Declination Mount::currentDEC() const
{
    // u-steps / u-steps/deg = deg
    const float degreePos = (_stepperDEC->currentPosition() / _stepsPerDECDegree) + _zeroPosDEC;  // u-steps / u-steps/deg = deg
    Declination dec(degreePos);

    return dec;
}

/////////////////////////////////
//
// syncPosition
//
/////////////////////////////////
// Set the current RA and DEC position to be the given coordinate. We do this by setting the stepper motor coordinate
// to be at the calculated positions (that they would be if we were slewing there).
void Mount::syncPosition(DayTime ra, Declination dec)
{
#if OAC_STM32
    _homeReferencePending = false;  // located: the home reference is final
    endFineForMove();               // the counters it reads hold a fine move only once it is booked
    _pointing.geometryChanged();    // m25: first, so the Sync and its step computation below run with no model
#endif
    long solutions[6];
    _targetDEC = dec;
    _targetRA  = ra;
    LOG(DEBUG_COORD_CALC,
        "[MOUNT]: syncPosition: Target Sync is RA: %f  and DEC: %f",
        _targetRA.getTotalHours(),
        _targetDEC.getTotalDegrees());
    LOG(DEBUG_COORD_CALC,
        "[MOUNT]: syncPosition: Current Pos is RA: %f  and DEC: %f )",
        currentRA().getTotalHours(),
        currentDEC().getTotalDegrees());
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: ZeroPos values RA: %f  and DEC: %f)", _zeroPosRA.getTotalHours(), _zeroPosDEC);

    // Adjust the home RA position by the delta sync position.
    float raAdjust = ra.getTotalHours() - currentRA().getTotalHours();
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: AdjustRA is %f  (%f - %f)", raAdjust, ra.getTotalHours(), currentRA().getTotalHours());
    while (raAdjust > 12)
    {
        raAdjust -= 24;
    }
    while (raAdjust < -12)
    {
        raAdjust += 24;
    }
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: AdjustRA is %f", raAdjust);
    _zeroPosRA.addHours(raAdjust);
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: ZeroPosRA is now %f", _zeroPosRA.getTotalHours());

    // Adjust the home DEC position by the delta between the sync'd target and current position.
    const float degreePos = (_stepperDEC->currentPosition() / _stepsPerDECDegree) + _zeroPosDEC;  // u-steps / u-steps/deg = deg
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: DEC degreePos is: %f", degreePos);

    // Dec totalhours can be plus or minus the distance from the pole (because it keeps track of whether we are upwards or downwards from the pole)
    // So we use the abs of both values to find their difference
    float decAdjust = fabsf(dec.getTotalDegrees()) - fabsf(currentDEC().getTotalDegrees());
    LOG(DEBUG_COORD_CALC,
        "[MOUNT]: syncPosition: DecAdjust is: %f ( |%f| - |%f| )",
        decAdjust,
        dec.getTotalDegrees(),
        currentDEC().getTotalDegrees());
    if (degreePos < 0)
    {
        LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: Inverted DecAdjust to: %f (below home pos)", decAdjust);
        decAdjust = -decAdjust;
    }

    _zeroPosDEC += decAdjust;
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: _zeroPosDEC adjusted by: %f", decAdjust);
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: _zeroPosDEC: %f", _zeroPosDEC);

    long targetRAPosition, targetDECPosition;
    calculateRAandDECSteppers(targetRAPosition, targetDECPosition, solutions);

    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: Solution 1: RA %l and DEC %l", solutions[0], solutions[1]);
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: Solution 2: RA %l and DEC %l", solutions[2], solutions[3]);
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: Solution 3: RA %l and DEC %l", solutions[4], solutions[5]);
    LOG(DEBUG_COORD_CALC, "[MOUNT]: syncPosition: Chosen    : RA %l and DEC %l", targetRAPosition, targetDECPosition);
}

/////////////////////////////////
//
// startSlewingToTarget
//
/////////////////////////////////
// Calculates movement parameters and program steppers to move
// there. Must call loop() frequently to actually move.
#if OAC_STM32
bool Mount::startSlewingToTarget()
#else
void Mount::startSlewingToTarget()
#endif
{
#if OAC_STM32
    endManualForMove();
    {
        // Never drive RA past a ring end (raphys): refused whole, before any state below changes (tracking, a move
        // under way, guiding). The same target as below: endManualForMove has booked a fine move into the counters.
        long raSteps, decSteps;
        calculateRAandDECSteppers(raSteps, decSteps);
        if (!core::gotoRaInRing(raSteps, getTrackedHours(), _stepsPerRADegree, _raPhysicalLimit))
        {
            LOG(DEBUG_MOUNT, "[MOUNT]: startSlewingToTarget: RA target %l past the ring end, refused", raSteps);
            return false;
        }
    }
    _manual.resumed();  // this move's arrival decides about tracking, not a manual slew's record
    _stepRun              = false;  // a step move it takes over follows its rule
    _homeReferencePending = false;  // located: the home reference is final
    _angleSpeed[0] = _angleSpeed[1] = 0.0f;  // full speed below, as every GoTo and home: an :XCM's rate ends here
#endif
    _suppressTrackingOnArrival = false;
    stopGuiding();

    // Make sure we're slewing at full speed on a GoTo
    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToTarget: Set DEC to MaxSpeed(%l)", _maxDECSpeed);
    _stepperDEC->setMaxSpeed(_maxDECSpeed);
    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToTarget: Set RA  to MaxSpeed(%l)", _maxRASpeed);
    _stepperRA->setMaxSpeed(_maxRASpeed);

    // Calculate new RA stepper target (and DEC). We are never in guiding mode here.
    _currentRAStepperPosition = _stepperRA->currentPosition();
    long targetRAPosition, targetDECPosition;
    calculateRAandDECSteppers(targetRAPosition, targetDECPosition);

    if (targetRAPosition != _stepperRA->currentPosition())
    {
        // Only stop tracking if we're tracking and actually going to slew somewhere else, otherwise the
        // mount::loop() code won't detect the end of the slewing operation...
        if (isSlewingTRK())
        {
            LOG(DEBUG_STEPPERS, "[MOUNT]: Stop tracking (NEMA steppers)");
            stopSlewing(TRACKING);
            _trackerStoppedAt        = millis();
            _compensateForTrackerOff = true;
        }

// Set RA to slew microsteps for TMC2209 UART once the TRK stepper has stopped
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToTarget: Switching RA driver to microsteps(%d)", RA_SLEW_MICROSTEPPING);
        _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
#endif

        LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToTarget: TRK stopped at %lms", _trackerStoppedAt);
    }

    setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET);
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    // Since normal state for DEC is guide microstepping, switch to slew microstepping here.
    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToTarget: Switching DEC driver to microsteps(%d)", DEC_SLEW_MICROSTEPPING);
    _driverDEC->microsteps(DEC_SLEW_MICROSTEPPING == 1 ? 0 : DEC_SLEW_MICROSTEPPING);
#endif
    _stepperWasRunning = true;
    moveSteppersTo(targetRAPosition, targetDECPosition, RA_AND_DEC_STEPS);  // u-steps (in slew mode)
    _totalDECMove = static_cast<float>(_stepperDEC->distanceToGo());
    _totalRAMove  = static_cast<float>(_stepperRA->distanceToGo());
    LOG(DEBUG_MOUNT, "[MOUNT]: RA Dist: %l,   DEC Dist: %l", _stepperRA->distanceToGo(), _stepperDEC->distanceToGo());
#if OAC_STM32
    return true;
#endif
}

/////////////////////////////////
//
// startSlewingToHome
//
/////////////////////////////////
// Calculates movement parameters and program steppers to move to home position.
// Takes any sync operations that have happened and tracking into account.
void Mount::startSlewingToHome()
{
#if OAC_STM32
    endManualForMove();
    _manual.resumed();  // this move's arrival decides about tracking, not a manual slew's record
    _stepRun              = false;  // a step move it takes over follows its rule
    _homeReferencePending = false;  // located: the home reference is final
    _angleSpeed[0] = _angleSpeed[1] = 0.0f;  // full speed below, as every GoTo and home: an :XCM's rate ends here
#endif
    _suppressTrackingOnArrival = false;
    stopGuiding();

    // Make sure we're slewing at full speed on a GoTo
    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToHome: Set DEC to MaxSpeed(%l)", _maxDECSpeed);
    _stepperDEC->setMaxSpeed(_maxDECSpeed);
    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToHome: Set RA  to MaxSpeed(%l)", _maxRASpeed);
    _stepperRA->setMaxSpeed(_maxRASpeed);

    _currentRAStepperPosition = _stepperRA->currentPosition();

    long targetRAPosition        = 0;
    const long targetDECPosition = 0;

    _slewingToHome = true;
    // Take tracking into account
    const long trackingOffset = _stepperTRK->currentPosition() * RA_SLEW_MICROSTEPPING / RA_TRACKING_MICROSTEPPING;
    targetRAPosition -= trackingOffset;
    LOG(DEBUG_STEPPERS,
        "[STEPPERS]: startSlewingToHome: Adjusted with tracking distance: %l (adjusted for MS: %l), result: %l",
        _stepperTRK->currentPosition(),
        trackingOffset,
        targetRAPosition);

    long raStepsToGo = targetRAPosition - _stepperRA->currentPosition();
    if (raStepsToGo != 0)
    {
        // Only stop tracking if we're actually going to slew somewhere else, otherwise the
        // mount::loop() code won't detect the end of the slewing operation...
#if OAC_STM32
        if (core::ManualSlewGate::moveCatchesUp(isSlewingTRK()))  // as startSlewingToTarget: from idle, :Q# then ends idle
#endif
        {
            LOG(DEBUG_STEPPERS, "[MOUNT]: Stop tracking (NEMA steppers)");
            stopSlewing(TRACKING);
            _trackerStoppedAt        = millis();
            _compensateForTrackerOff = true;
        }

// set Slew microsteps for TMC2209 UART once the TRK stepper has stopped
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToHome: Switching RA driver to microsteps(%d)", RA_SLEW_MICROSTEPPING);
        _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
#endif

        LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToHome: TRK stopped at %lms", _trackerStoppedAt);
    }

    setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET);
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    // Since normal state for DEC is guide microstepping, switch to slew microstepping here.
    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewingToHome: Switching DEC driver to microsteps(%d)", DEC_SLEW_MICROSTEPPING);
    _driverDEC->microsteps(DEC_SLEW_MICROSTEPPING == 1 ? 0 : DEC_SLEW_MICROSTEPPING);
#endif
    _stepperWasRunning = true;
    moveSteppersTo(targetRAPosition, targetDECPosition, RA_AND_DEC_STEPS);  // u-steps (in slew mode)
    _totalDECMove = static_cast<float>(_stepperDEC->distanceToGo());
    _totalRAMove  = static_cast<float>(_stepperRA->distanceToGo());
    LOG(DEBUG_MOUNT, "[MOUNT]: RA Dist: %l,   DEC Dist: %l", _stepperRA->distanceToGo(), _stepperDEC->distanceToGo());
}

/////////////////////////////////
//
// stopGuiding
//
/////////////////////////////////
void Mount::stopGuiding(bool ra, bool dec)
{
    if (!isGuiding())
        return;

    // Stop RA guide first, since it's just a speed change back to tracking speed
    if (ra && (_mountStatus & STATUS_GUIDE_PULSE_RA))
    {
        LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: stopGuide:    TRK stop guide at  : %l", _stepperTRK->currentPosition());
        _stepperTRK->setSpeed(_trackingSpeed);
        LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: stopGuide:    TRK speed set to   : %f", _trackingSpeed);
        clearStatusFlag(STATUS_GUIDE_PULSE_RA);
    }

    if (dec && (_mountStatus & STATUS_GUIDE_PULSE_DEC))
    {
        LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: stopGuide:    DEC stop guide at   : %l", _stepperGUIDE->currentPosition());

        // Stop DEC guiding and wait for it to stop.
        _stepperGUIDE->stop();

#if !defined(ESP32BOARD)
        while (_stepperGUIDE->isRunning())
        {
            _stepperGUIDE->run();
            _stepperTRK->runSpeed();
            ISR_BARRIER();
        }
#endif

        clearStatusFlag(STATUS_GUIDE_PULSE_DEC);
    }

    //disable pulse state if no direction is active
    if ((_mountStatus & STATUS_GUIDE_PULSE_DIR) == 0)
    {
        LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: Clear guiding state");
        clearStatusFlag(STATUS_GUIDE_PULSE_MASK);
    }
    else
    {
        LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: One axis still guiding");
    }
}

/////////////////////////////////
//
// guidePulse
//
/////////////////////////////////
void Mount::guidePulse(byte direction, int duration)
{
#if (DEBUG_LEVEL != DEBUG_NONE)
    const char *directionName = "-NE-S---W";
#endif
    LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse: > Guide Pulse %c for %dms requested", directionName[direction], duration);
    // Deliberately not using isSlewingTRK() here: slewStatus() reports NOT_SLEWING while any guide pulse
    // is running, so that check would silently drop every pulse arriving during an active one (e.g. from
    // clients that send pulses back-to-back without waiting for completion, like INDI/EKOS).
    if (!isTracking() || FINE_ANY())
    {
        LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse: Not tracking (at limit?) or a fine move, ignoring guide pulse");
    }
    else
    {
        if ((direction == NORTH) || (direction == SOUTH))
        {
            LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   DEC current steps   : %l", _stepperGUIDE->currentPosition());
            LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   DEC steps/deg       : %f", _stepsPerDECDegree);
            LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                "[GUIDE]: guidePulse:   DEC Microstep ratio : %f",
                (1.0 * DEC_GUIDE_MICROSTEPPING / DEC_SLEW_MICROSTEPPING));
        }
        else
        {
            LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  current steps   : %l", _stepperTRK->currentPosition());
            LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  steps/deg       : %f", _stepsPerRADegree);
            LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                "[GUIDE]: guidePulse:   RA  Microstep ratio : %f",
                (1.0 * RA_TRACKING_MICROSTEPPING / RA_SLEW_MICROSTEPPING));
        }

        // DEC stepper moves at sidereal rate in both directions
        // RA stepper moves at either 2.5x sidereal rate or 0.5x sidereal rate.
        // Also compensate for microstepping mode change between slew & guiding/tracking
        float decGuidingSpeed = _stepsPerDECDegree * (1.0 * DEC_GUIDE_MICROSTEPPING / DEC_SLEW_MICROSTEPPING) * siderealDegreesInHour
                                / 3600.0f;  // u-steps/deg * deg/hr / sec/hr = u-steps/sec
        float raGuidingSpeed = _stepsPerRADegree * (1.0 * RA_TRACKING_MICROSTEPPING / RA_SLEW_MICROSTEPPING) * siderealDegreesInHour
                               / 3600.0f;  // u-steps/deg * deg/hr / sec/hr = u-steps/sec

        // TODO: Do we need to track how many steps the steppers took and add them to the GoHome calculation?
        // If so, we need to remember where we were when we started the guide pulse. Then at the end,
        // we can calculate the difference. Ignore DEC Guide for now.
        // TODO: Take guide pulses on DEC into account

        switch (direction)
        {
            case NORTH:
                // If a upper limit is set, check we're not there. If we are, refuse the guide pulse.
                if (_decUpperLimit != 0 && _stepperDEC->currentPosition() >= _decUpperLimit)
                {
                    // TODO: Make sure Southern hemisphere does not need a sign/direction inversion.
                    LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                        "[GUIDE]: guidePulse:   DEC is at (%l) which is at or above upper limit (%l), ignoring guide pulse",
                        _stepperDEC->currentPosition(),
                        _decUpperLimit);
                }
                else
                {
                    LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   DEC base speed      : %f", decGuidingSpeed);
                    LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                        "[GUIDE]: guidePulse:   DEC guide speed     : %f",
                        DEC_PULSE_MULTIPLIER * decGuidingSpeed);
                    _stepperGUIDE->setSpeed(DEC_PULSE_MULTIPLIER * decGuidingSpeed);
                    setStatusFlag(STATUS_GUIDE_PULSE | STATUS_GUIDE_PULSE_DEC);
                    _guideDecEndTime = millis() + duration;
                }
                break;

            case SOUTH:
                if (_decLowerLimit != 0 && _stepperDEC->currentPosition() <= _decLowerLimit)
                {
                    LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                        "[GUIDE]: guidePulse:   DEC is at (%l) which is at or below lower limit (%l), ignoring guide pulse",
                        _stepperDEC->currentPosition(),
                        _decLowerLimit);
                    LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   DEC is at lower limit, ignoring guide pulse");
                }
                else
                {
                    LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   DEC base speed      : %f", decGuidingSpeed);
                    LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                        "[GUIDE]: guidePulse:   DEC guide speed     : %f",
                        -DEC_PULSE_MULTIPLIER * decGuidingSpeed);
                    _stepperGUIDE->setSpeed(-DEC_PULSE_MULTIPLIER * decGuidingSpeed);
                    setStatusFlag(STATUS_GUIDE_PULSE | STATUS_GUIDE_PULSE_DEC);
                    _guideDecEndTime = millis() + duration;
                }
                break;

            case WEST:
                // We were in tracking mode before guiding, so no need to update microstepping mode on RA driver
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  base speed      : %f", raGuidingSpeed);
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  speed factor    : %f", _trackingSpeedCalibration);
                raGuidingSpeed *= _trackingSpeedCalibration;
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  adjusted speed  : %f", raGuidingSpeed);
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                    "[GUIDE]: guidePulse:   RA  guide speed     : %f (%f x adjusted speed)",
                    (RA_PULSE_MULTIPLIER * raGuidingSpeed),
                    RA_PULSE_MULTIPLIER);
                _stepperTRK->setSpeed(RA_PULSE_MULTIPLIER * raGuidingSpeed);  // Faster than siderael
                setStatusFlag(STATUS_GUIDE_PULSE | STATUS_GUIDE_PULSE_RA);
                _guideRaEndTime = millis() + duration;
                break;

            case EAST:
                // We were in tracking mode before guiding, so no need to update microstepping mode on RA driver
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  base speed      : %f", raGuidingSpeed);
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  speed factor    : %f", _trackingSpeedCalibration);
                raGuidingSpeed *= _trackingSpeedCalibration;
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse:   RA  adjusted speed  : %f", raGuidingSpeed);
                LOG(DEBUG_STEPPERS | DEBUG_GUIDE,
                    "[GUIDE]: guidePulse:   RA  guide speed     : %f (%f x adjusted speed)",
                    (2.0 - RA_PULSE_MULTIPLIER * raGuidingSpeed),
                    (2.0 - RA_PULSE_MULTIPLIER));
                _stepperTRK->setSpeed(raGuidingSpeed * (2.0f - RA_PULSE_MULTIPLIER));  // Slower than siderael
                setStatusFlag(STATUS_GUIDE_PULSE | STATUS_GUIDE_PULSE_RA);
                _guideRaEndTime = millis() + duration;
                break;
        }
    }
// Since we will not be updating the display during a guide pulse, update the display here.
#if INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE
    updateInfoDisplay();
#endif

    LOG(DEBUG_STEPPERS | DEBUG_GUIDE, "[GUIDE]: guidePulse: < Guide Pulse");
}

/////////////////////////////////
//
// commandReceived()
//
// Keeps track of how many Meade commands have been processed.
/////////////////////////////////
void Mount::commandReceived()
{
    _commandReceived++;
}

#if SUPPORT_DRIFT_ALIGNMENT == 1
/////////////////////////////////
//
// runDriftAlignmentPhase
//
// Runs one of the phases of the Drift alignment
// This runs the RA motor 400 steps (about 5.3 arcminutes) in the given duration
// This function should be callsed 3 times:
// The first time with EAST, second with WEST and then with 0.
/////////////////////////////////
void Mount::runDriftAlignmentPhase(int direction, int durationSecs)
{
    float const numArcMinutes(5.3);
    long numSteps = floorf((_stepsPerRADegree * (numArcMinutes / 60.0f)));  // u-steps/deg * minutes / (minutes/deg) = u-steps

    // Calculate the speed at which it takes the given duration to cover the steps.
    float speed = numSteps / durationSecs;
    switch (direction)
    {
        case EAST:
            // Move steps east at the calculated speed, synchronously
            _stepperRA->setMaxSpeed(speed);
            _stepperRA->move(numSteps);
            _stepperRA->runToPosition();

            // Overcome the gearing gap
            _stepperRA->setMaxSpeed(300);
            _stepperRA->move(-20);
            _stepperRA->runToPosition();
            break;

        case WEST:
            // Move steps west at the calculated speed, synchronously
            _stepperRA->setMaxSpeed(speed);
            _stepperRA->move(-numSteps);
            _stepperRA->runToPosition();
            break;

        case 0:
            // Fix the gearing to go back the other way
            _stepperRA->setMaxSpeed(300);
            _stepperRA->move(20);
            _stepperRA->runToPosition();

            // Re-configure the stepper to the correct parameters.
            _stepperRA->setMaxSpeed(_maxRASpeed);
            break;
    }
}
#endif

/////////////////////////////////
//
// setManualSlewMode
//
/////////////////////////////////
void Mount::setManualSlewMode(bool state)
{
    if (state)
    {
#if OAC_STM32
        const bool wasTracking = isSlewingTRK() || _compensateForTrackerOff;  // before it is stopped below
#endif
        stopSlewing(ALL_DIRECTIONS);
        stopSlewing(TRACKING);
        waitUntilStopped(ALL_DIRECTIONS);
#if OAC_STM32
        endFineForMove();          // folded before the manual run switches RA to slew microsteps
        _manual.arm(wasTracking);  // loop() drops STATUS_SLEWING_MANUAL on its first idle pass: a speed (setSpeed) sets it again
#endif
        setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_MANUAL);
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        LOG(DEBUG_STEPPERS, "[STEPPERS]: setManualSlewMode: Switching RA driver to microsteps(%d)", RA_SLEW_MICROSTEPPING);
        _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
#endif
    }
    else
    {
#if OAC_STM32
        if (!_manual.leaveNeeded(_mountStatus & STATUS_SLEWING_MANUAL))
        {
            return;  // not in manual mode: a move that disarmed it goes on
        }
        const bool resume = _manual.resumeTracking();  // read before the waits below: an arrival there takes it
#endif
        clearStatusFlag(STATUS_SLEWING_MANUAL);
#if OAC_STM32
        _manual.disarm();  // a STOP ramp still running ends here: stop() below takes over
#endif
        stopSlewing(ALL_DIRECTIONS);
        waitUntilStopped(ALL_DIRECTIONS);
        LOG(DEBUG_STEPPERS, "[STEPPERS]: setManualSlewMode: Set RA  speed/accel:  %l  / %l", _maxRASpeed, _maxRAAcceleration);
        LOG(DEBUG_STEPPERS, "[STEPPERS]: setManualSlewMode: Set DEC speed/accel:  %l  / %l", _maxDECSpeed, _maxDECAcceleration);
        _stepperRA->setAcceleration(_maxRAAcceleration);
        _stepperRA->setMaxSpeed(_maxRASpeed);
        _stepperDEC->setMaxSpeed(_maxDECSpeed);
        _stepperDEC->setAcceleration(_maxDECAcceleration);
#if OAC_STM32
        _manual.resumed();
        if (resume)  // tracking was on before :XSM1#: back on. From idle the mount stays idle.
#endif
        {
            startSlewing(TRACKING);
        }
    }
}

/////////////////////////////////
//
// setSpeed
//
/////////////////////////////////
void Mount::setSpeed(StepperAxis which, float speedDegsPerSec)
{
    if (which == RA_STEPS)
    {
        float stepsPerSec = speedDegsPerSec * _stepsPerRADegree;  // deg/sec * u-steps/deg = u-steps/sec
        LOG(DEBUG_STEPPERS, "[STEPPERS]: setSpeed: Set RA speed %f degs/s, which is %f steps/s", speedDegsPerSec, stepsPerSec);
        // TODO: Are we already in slew mode?
#if OAC_STM32
        if (!manualSpeedAccepted())
        {
            return;  // not armed (:XSM1#), or a positional move owns the axes: core::ManualSlewGate
        }
        _manual.ra.cancel();  // a new speed overrides a STOP ramp
        if (stepsPerSec != 0.0f)
        {
            beginManualRun();
        }
#endif
        _stepperRA->setSpeed(stepsPerSec);
#if OAC_STM32
        if (stepsPerSec == 0.0f && (_mountStatus & STATUS_SLEWING_MANUAL))
        {
            _stepperRA->setCurrentPosition(_stepperRA->currentPosition());  // target = here, or isRunning() stays true
        }
#endif
    }
    else if (which == DEC_STEPS)
    {
        float stepsPerSec = speedDegsPerSec * _stepsPerDECDegree;  // deg/sec * u-steps/deg = u-steps/sec
        LOG(DEBUG_STEPPERS, "[STEPPERS]: setSpeed: Set DEC speed %f degs/s, which is %f steps/s", speedDegsPerSec, stepsPerSec);
        // TODO: Are we already in slew mode?
#if OAC_STM32
        if (!manualSpeedAccepted())
        {
            return;
        }
        _manual.dec.cancel();
        if (stepsPerSec != 0.0f)
        {
            beginManualRun();
        }
#endif
        _stepperDEC->setSpeed(stepsPerSec);
#if OAC_STM32
        if (stepsPerSec == 0.0f && (_mountStatus & STATUS_SLEWING_MANUAL))
        {
            _stepperDEC->setCurrentPosition(_stepperDEC->currentPosition());
        }
#endif
    }
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    else if (which == AZIMUTH_STEPS)
    {
        float stepsPerSec = speedDegsPerSec * _stepsPerAZDegree;  // deg/sec * u-steps/deg = u-steps/sec
        LOG(DEBUG_STEPPERS, "[STEPPERS]: setSpeed: Set AZ speed %f degs/s, which is %f steps/s", speedDegsPerSec, stepsPerSec);
        _stepperAZ->setSpeed(stepsPerSec);
    }
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    else if (which == ALTITUDE_STEPS)
    {
        float stepsPerSec = speedDegsPerSec * _stepsPerALTDegree;  // deg/sec * u-steps/deg = u-steps/sec
        LOG(DEBUG_STEPPERS, "[STEPPERS]: setSpeed: Set ALT speed %f degs/s, which is %f steps/s", speedDegsPerSec, stepsPerSec);
        _stepperALT->setSpeed(stepsPerSec);
    }
#endif

#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    else if (which == FOCUS_STEPS)
    {
        LOG(DEBUG_MOUNT | DEBUG_FOCUS, "[FOCUS]: setSpeed() Focuser setSpeed %f", speedDegsPerSec);
        if (speedDegsPerSec != 0)
        {
            LOG(DEBUG_STEPPERS | DEBUG_FOCUS,
                "[FOCUS]: Mount:setSpeed(): Enabling motor, setting speed to %f. Continuous",
                speedDegsPerSec);
            if (!enableFocusMotor())
            {
                return;
            }
            _stepperFocus->setMaxSpeed(speedDegsPerSec);
            _stepperFocus->moveTo(sign(speedDegsPerSec) * 300000);
            _focuserMode = FOCUS_TO_TARGET;
        }
        else
        {
            LOG(DEBUG_STEPPERS | DEBUG_FOCUS, "[FOCUS]: setSpeed(): Stopping motor.");
            _stepperFocus->stop();
        }
    }
#endif
}

void Mount::getAZALTPositions(long &azPos, long &altPos)
{
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    azPos = _stepperAZ->currentPosition();
#else
    azPos = 0;
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    altPos = _stepperALT->currentPosition();
#else
    altPos = 0;
#endif
}

void Mount::moveAZALTToHome()
{
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (enableAzMotor())
    {
    #if OAC_STM32
        _holdRun[0] = false;                   // Go home takes over from a hold run
        _stepperAZ->setMaxSpeed(_maxAZSpeed);  // the Motors row speed: a move by angle may have slowed it
    #endif
        _stepperAZ->moveTo(BACKLASH_AIM(2, _stepperAZ, 0L));
    }
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (enableAltMotor())
    {
    #if OAC_STM32
        _holdRun[1] = false;
        _stepperALT->setMaxSpeed(_maxALTSpeed);
    #endif
        _stepperALT->moveTo(BACKLASH_AIM(3, _stepperALT, 0L));
    }
#endif
}

void Mount::setAZALTHome()
{
    BACKLASH_SETTLE();
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepperAZ->setCurrentPosition(0);
    EEPROMStore::storeAZPosition(0);
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepperALT->setCurrentPosition(0);
    EEPROMStore::storeALTPosition(0);
#endif
#if OAC_STM32
    _homeSet |= (1u << 2) | (1u << 4);  // AZ and ALT (setup locks: the counters stay stored, the flag is per boot)
#endif
}

/////////////////////////////////
//
// park
//
// Targets the mount to move to the home position and
// turns off all motors once it gets there.
/////////////////////////////////
void Mount::park()
{
    stopGuiding();
    stopSlewing(ALL_DIRECTIONS | TRACKING);
    waitUntilStopped(ALL_DIRECTIONS);
    startSlewingToHome();
    setStatusFlag(STATUS_PARKING);
}

/////////////////////////////////
//
// startPark
//
// Same as park() without blocking: loop() starts the slew home once RA and DEC have stopped.
/////////////////////////////////
void Mount::startPark()
{
    stopGuiding();
    stopSlewing(ALL_DIRECTIONS | TRACKING);
    _parkPending = true;  // after stopSlewing(), which cancels it
#if OAC_STM32
    _manual.resumed();  // parked, not tracking: no later move may resume what a manual slew stopped
#endif
}

#if OAC_STM32                                                                                                      \
    && (RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART                                          \
        || (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE && AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)                                            \
        || (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE && ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)                                          \
        || (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE && FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART))
static uint8_t pwmOfsFor(float coilOhm, float rmsMilliAmp, uint8_t volts)
{
    const float ofs = 374.0f * coilOhm * (rmsMilliAmp / 1000.0f) / volts;
    return ofs < 0.0f ? 0 : (ofs > 255.0f ? 255 : static_cast<uint8_t>(ofs + 0.5f));
}
#endif

void Mount::applySupplyVoltage(uint8_t volts)
{
    _supplyVolts = (volts == 12 || volts == 15 || volts == 20) ? volts : 24;
    // Slews re-apply _max*Speed when they start. SUPPLY_12V_SPEED_FACTOR at 12 V, rising with the voltage, capped at 1.
    const float factor = fminf(1.0f, SUPPLY_12V_SPEED_FACTOR * _supplyVolts / 12.0f);
    _maxRASpeed        = static_cast<uint32_t>(_cfgRASpeed * factor);
    _maxDECSpeed       = static_cast<uint32_t>(_cfgDECSpeed * factor);
#if OAC_STM32 && RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    _driverRA->pwm_ofs(pwmOfsFor(RA_MOTOR_COIL_RESISTANCE, motorRms(0, RA_RMSCURRENT), _supplyVolts));
    _driverRA->pwm_autoscale(true);
#endif
#if OAC_STM32 && DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    _driverDEC->pwm_ofs(pwmOfsFor(DEC_MOTOR_COIL_RESISTANCE, motorRms(1, DEC_RMSCURRENT), _supplyVolts));
    _driverDEC->pwm_autoscale(true);
#endif
#if OAC_STM32 && AZ_STEPPER_TYPE != STEPPER_TYPE_NONE && AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    _driverAZ->pwm_ofs(pwmOfsFor(AZ_COIL_RESISTANCE_OHM, motorRms(2, AZ_RMSCURRENT), _supplyVolts));
    _driverAZ->pwm_autoscale(true);
#endif
#if OAC_STM32 && ALT_STEPPER_TYPE != STEPPER_TYPE_NONE && ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    _driverALT->pwm_ofs(pwmOfsFor(ALT_COIL_RESISTANCE_OHM, motorRms(3, ALT_RMSCURRENT), _supplyVolts));
    _driverALT->pwm_autoscale(true);
#endif
#if OAC_STM32 && FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE && FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    _driverFocus->pwm_ofs(pwmOfsFor(FOCUS_COIL_RESISTANCE_OHM, (FOCUS_RMSCURRENT), _supplyVolts));
    _driverFocus->pwm_autoscale(true);
#endif
}

uint8_t Mount::supplyVoltage() const
{
    return _supplyVolts;
}

#if OAC_STM32
core::MotorConfig Mount::motorDefaults()
{
    core::MotorConfig c;
    // Currents as boot passes them to rms_current() (an int: truncated).
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    c.m[0] = {static_cast<int16_t>(RA_RMSCURRENT), RA_HOLD_PERCENT, RA_UART_STEALTH_MODE == 0, false, RA_STEPPER_SPEED, RA_STEPPER_ACCELERATION};
    #endif
    #if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    c.m[1]
        = {static_cast<int16_t>(DEC_RMSCURRENT), DEC_HOLD_PERCENT, DEC_UART_STEALTH_MODE == 0, false, DEC_STEPPER_SPEED, DEC_STEPPER_ACCELERATION};
    #endif
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) && (AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
    c.m[2] = {static_cast<int16_t>(AZ_RMSCURRENT), AZ_MOTOR_HOLD_SETTING, false, false, AZ_STEPPER_SPEED, AZ_STEPPER_ACCELERATION};
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE) && (ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
    c.m[3] = {static_cast<int16_t>(ALT_RMSCURRENT), ALT_MOTOR_HOLD_SETTING, false, false, ALT_STEPPER_SPEED, ALT_STEPPER_ACCELERATION};
    #endif
    return c;
}

float Mount::motorRms(uint8_t m, float cfgRms) const
{
    const int16_t def = static_cast<int16_t>(cfgRms);
    return def > 0 ? cfgRms * _motorCfg.m[m].currentMa / def : static_cast<float>(_motorCfg.m[m].currentMa);
}

// From loop() only (TMC UART). A motor that moves keeps its old values until it stands still: RA counts tracking, DEC
// guiding. The UI refuses a change unless the mount is idle, so only a reload (:XFR) can find one moving.
void Mount::applyMotorConfig(const core::MotorConfig &want)
{
    for (uint8_t m = 0; m < core::kMotors; ++m)
    {
        _backlash[m].setSteps(want.m[m].backlash);  // no driver write: at once, also while the motor runs
    }
    bool supply = false;
    for (uint8_t m = 0; m < core::kMotors; ++m)
    {
        const core::MotorChange ch = core::motorChange(_motorCfg.m[m], want.m[m]);
        if (!ch.any())
        {
            continue;
        }
        const core::MotorAxisConfig &w = want.m[m];
        TMC2209Stepper *drv = nullptr;
        bool fitted = false, running = false;
        switch (m)
        {
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            case 0:
                fitted  = true;
                running = _stepperRA->isRunning() || _stepperTRK->isRunning();
                drv     = _driverFault == 1 ? nullptr : _driverRA;
                break;
    #endif
    #if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            case 1:
                fitted  = true;
                running = _stepperDEC->isRunning() || _stepperGUIDE->isRunning();
                drv     = _driverFault == 2 ? nullptr : _driverDEC;
                break;
    #endif
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) && (AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
            case 2:
                fitted  = true;
                running = _stepperAZ->isRunning();
                drv     = _azDriverFailed ? nullptr : _driverAZ;
                break;
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE) && (ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
            case 3:
                fitted  = true;
                running = _stepperALT->isRunning();
                drv     = _altDriverFailed ? nullptr : _driverALT;
                break;
    #endif
            default:
                break;
        }
        if (fitted && running)
        {
            continue;
        }
        if (drv != nullptr)
        {
            if (ch.current)
            {
                drv->rms_current(static_cast<uint16_t>(w.currentMa), w.holdPct / 100.0f);
            }
            if (ch.spread)
            {
                drv->en_spreadCycle(w.spread);  // RA/DEC keep TPWMTHRS: stealthChop still hands over above it
            }
            if (ch.invert)
            {
                drv->shaft(w.invert);
                if (m < 2)
                {
                    _pointing.geometryChanged();  // m25: RA or DEC turns the other way
                }
            }
        }
        if (fitted && ch.motion)
        {
            switch (m)
            {
                case 0:
                    _cfgRASpeed        = static_cast<uint32_t>(w.speed);  // _maxRASpeed below (supply factor)
                    _maxRAAcceleration = static_cast<uint32_t>(w.accel);
                    _stepperRA->setAcceleration(w.accel);
                    break;
                case 1:
                    _cfgDECSpeed        = static_cast<uint32_t>(w.speed);
                    _maxDECAcceleration = static_cast<uint32_t>(w.accel);
                    _stepperDEC->setAcceleration(w.accel);
                    break;
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
                case 2:
                    _maxAZSpeed        = w.speed;
                    _maxAZAcceleration = w.accel;
                    _stepperAZ->setMaxSpeed(w.speed);
                    _stepperAZ->setAcceleration(w.accel);
                    break;
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
                case 3:
                    _maxALTSpeed        = w.speed;
                    _maxALTAcceleration = w.accel;
                    _stepperALT->setMaxSpeed(w.speed);
                    _stepperALT->setAcceleration(w.accel);
                    break;
    #endif
                default:
                    break;
            }
        }
        supply         = supply || (fitted && (ch.current || ch.motion));
        _motorCfg.m[m] = w;
    }
    if (supply)
    {
        applySupplyVoltage(_supplyVolts);  // RA/DEC max speed with the supply factor, PWM_OFS for the new currents
    }
}
#endif

void Mount::stopAll()
{
    stopSlewing(ALL_DIRECTIONS | TRACKING);
#if OAC_STM32
    _manual.resumed();  // STOP leaves tracking off: a manual slew armed from tracking must not bring it back
    ++_stops;
#endif
    cancelPark();
    _compensateForTrackerOff = false;  // no catch-up move after STOP (it would move RA and block loop())
    // Only when a decelerating axis will still trigger the arrival block (it would restart tracking)
    _suppressTrackingOnArrival = _stepperWasRunning || _stepperRA->isRunning() || _stepperDEC->isRunning();
}

// :MT0# and the LCD's Stop tracking: tracking off, and no manual slew armed from tracking resumes it later.
void Mount::stopTracking()
{
    stopSlewing(TRACKING);
#if OAC_STM32
    _manual.resumed();
#endif
#if MOUNT_DRIVER_CHECK
    if (_loadCheck.running())  // it stopped tracking itself and would bring it back at its end
    {
        _compensateForTrackerOff   = false;
        _suppressTrackingOnArrival = true;
    }
#endif
}

void Mount::suppressTrackingOnArrival()
{
    _suppressTrackingOnArrival = true;
}

void Mount::cancelPark()
{
    clearStatusFlag(STATUS_PARKING | STATUS_PARKING_POS);
    _slewingToHome = false;
    _slewingToPark = false;
}

bool Mount::isParkPending() const
{
    return _parkPending;
}

uint8_t Mount::driverFault() const
{
    return _driverFault;
}

bool Mount::isAxisRunning(StepperAxis axis)
{
    switch (axis)
    {
        case RA_STEPS:
            return _stepperRA->isRunning();
        case DEC_STEPS:
            return _stepperDEC->isRunning();
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
        case ALTITUDE_STEPS:
            return _stepperALT->isRunning();
#endif
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
        case AZIMUTH_STEPS:
            return _stepperAZ->isRunning();
#endif
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
        case FOCUS_STEPS:
            return _stepperFocus->isRunning();
#endif
        default:
            break;
    }
    return false;
}

#if MOUNT_DRIVER_CHECK
/////////////////////////////////
//
// Driver check (Settings > Drivers, core/DriverCheck.hpp)
//
/////////////////////////////////
// Every TMC UART transaction (boot setup, microstep switches, supply PWM_OFS, this check) runs in loop() context, never
// in the stepper ISR, so a check read never interleaves with another transaction.


// Each leg: 150 full steps at 50 full steps/s, ~3 s. Slow, as open load (ola/olb) only reads right in slow motion.
static constexpr int32_t kCheckFullSteps     = 150;
static constexpr float kCheckFullStepsPerSec = 50.0f;

// Axis ids as the UI: 0 RA, 1 DEC, 2 AZ, 3 Focus (never checked), 4 ALT.
Mount::CheckAxis Mount::checkAxis(uint8_t axis) const
{
    switch (axis)
    {
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        case 0:
            return {_driverRA, _stepperRA, RA_SLEW_MICROSTEPPING, _driverFault == 1, _motorCfg.m[0].spread};
    #endif
    #if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        case 1:
            return {_driverDEC, _stepperDEC, DEC_SLEW_MICROSTEPPING, _driverFault == 2, _motorCfg.m[1].spread};
    #endif
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) && (AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
        case 2:
            return {_driverAZ, _stepperAZ, AZ_MICROSTEPPING, _azDriverFailed, _motorCfg.m[2].spread};
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE) && (ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)
        case 4:
            return {_driverALT, _stepperALT, ALT_MICROSTEPPING, _altDriverFailed, _motorCfg.m[3].spread};
    #endif
        default:
            return {nullptr, nullptr, 0, false, false};
    }
}

void Mount::startDriverCheck()
{
    if (_loadCheck.running())
    {
        return;
    }
    _drvStop = false;
    _drvCheck.start();
}

const core::DriverCheck &Mount::driverCheck() const
{
    return _drvCheck;
}

// From loop() only. A STOP or motion the check did not start (UI, LX200, tracking, guiding, park, homing) ends the check:
// chopper restored, axis under test Unknown.
void Mount::driverCheckLoop()
{
    if (_drvRestore < core::DriverCheck::kAxes && !checkAxis(_drvRestore).stepper->isRunning())
    {
        restoreAfterCheck();
    }
    if (!_drvCheck.running())
    {
        return;
    }
    bool foreign = _drvStop || _stepperTRK->isRunning()
                   || (_mountStatus
                       & (STATUS_TRACKING | STATUS_GUIDE_PULSE | STATUS_SLEWING_MANUAL | STATUS_PARKING | STATUS_PARKING_POS
                          | STATUS_FINDING_HOME));
    #if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
    foreign = foreign || _stepperFocus->isRunning();
    #endif
    for (uint8_t ax = 0; ax < core::DriverCheck::kAxes && !foreign; ++ax)
    {
        AccelStepper *s = checkAxis(ax).stepper;
        foreign         = s != nullptr && s->isRunning() && (ax != _drvCheck.axis() || s->targetPosition() != _drvTarget);
    }
    if (foreign)
    {
        _drvCheck.cancel(*this);
    }
    else
    {
        _drvCheck.step(*this, millis());
    }
}

bool Mount::readGstat(uint8_t axis, uint8_t &v)
{
    const CheckAxis a = checkAxis(axis);
    if (a.drv == nullptr || a.failed)
    {
        return false;
    }
    v = a.drv->GSTAT();
    return !a.drv->CRCerror;  // TMCStepper sets it on a bad CRC and on no reply
}

bool Mount::readIfcnt(uint8_t axis, uint8_t &v)  // only after readGstat() succeeded on this axis
{
    TMC2209Stepper *d = checkAxis(axis).drv;
    v                 = d->IFCNT();
    return !d->CRCerror;
}

bool Mount::readDrvStatus(uint8_t axis, uint32_t &v)
{
    TMC2209Stepper *d = checkAxis(axis).drv;
    v                 = d->DRV_STATUS();
    return !d->CRCerror;
}

// One GCONF write (IFCNT +1). TPWMTHRS is left alone: en_spreadCycle 1 overrides it. The restore also brings back the
// max speed; both wait until the axis stands still (spreadCycle to stealthChop only at low speed).
void Mount::setTestChopper(uint8_t axis, bool test)
{
    const CheckAxis a = checkAxis(axis);
    if (test)
    {
        if (_drvRestore < core::DriverCheck::kAxes)  // the last axis is still decelerating (rare): restore it now
        {
            restoreAfterCheck();
        }
        _drvSpeed = a.stepper->maxSpeed();
        a.drv->en_spreadCycle(true);
        return;
    }
    if (a.stepper->isRunning() && a.stepper->targetPosition() == _drvTarget)
    {
        a.stepper->stop();  // cancel or leg timeout: end the check's own move (a move someone else started keeps going)
    }
    _drvRestore = axis;
    if (!a.stepper->isRunning())
    {
        restoreAfterCheck();
    }
}

void Mount::restoreAfterCheck()
{
    const CheckAxis a = checkAxis(_drvRestore);
    a.stepper->setMaxSpeed(_drvSpeed);
    a.drv->en_spreadCycle(a.spreadCycle);
    _drvRestore = 0xFF;
}

bool Mount::startMove(uint8_t axis, int32_t steps)
{
    static const StepperAxis axes[core::DriverCheck::kAxes] = {RA_STEPS, DEC_STEPS, AZIMUTH_STEPS, FOCUS_STEPS, ALTITUDE_STEPS};
    const CheckAxis a = checkAxis(axis);
    if (steps > 0)
    {
        _drvStart = stepMoveBase(a.stepper);
    }
    else  // the way back: to where the out leg started, also after a DEC limit clamp or a leg timeout
    {
        steps = _drvStart - stepMoveBase(a.stepper);
    }
    const bool pending = _homeReferencePending;  // an out-and-back is not a locate
    moveStepperBy(axes[axis], steps);            // the :MX call: enable pins, refusals, RA/DEC slew microsteps
    a.stepper->setMaxSpeed(kCheckFullStepsPerSec * a.microsteps);  // after it (it sets AZ/ALT speeds); restored by setTestChopper(false)
    _homeReferencePending = pending;
    _drvTarget            = a.stepper->targetPosition();
    return a.stepper->isRunning();  // false: AZ/ALT enable refused, or nothing to move (DEC at a limit)
}

bool Mount::moving(uint8_t axis)
{
    return checkAxis(axis).stepper->isRunning();
}

int32_t Mount::testSteps(uint8_t axis)  // the sequencer calls it as each axis begins
{
    const CheckAxis a = checkAxis(axis);
    _drvTarget        = INT32_MIN;  // no own move on this axis yet: any motion on it is foreign
    return a.drv == nullptr ? 0 : kCheckFullSteps * a.microsteps;
}

/////////////////////////////////
//
// Load check (m20, core/LoadCheck.hpp). Axis ids 0 RA, 1 DEC; the + direction as on every surface (RA + east).
//
/////////////////////////////////
static constexpr float loadSpeed(int32_t microsteps)
{
    return static_cast<float>(core::kLoadFullStepsPerSec * microsteps);
}

bool Mount::startLoadCheck(uint8_t mask)
{
    if (mask < 1 || mask > 3 || _loadCheck.running() || _drvCheck.running() || _drvRestore != 0xFF || _driverFault != 0
        || ((mask & 1) && checkAxis(0).drv == nullptr) || ((mask & 2) && checkAxis(1).drv == nullptr))
    {
        return false;
    }
    stopGuiding();
    const float raDeg = core::raFromHomeDeg(inNorthernHemisphere, _stepperRA->currentPosition() / _stepsPerRADegree, getTrackedHours());
    const float decDeg = _stepperDEC->currentPosition() / _stepsPerDECDegree;
    const float latDeg = latitude().getTotalSeconds() / 3600.0f;
    core::LoadStart at = core::loadStart((_homeSet & 3) == 3, raDeg, decDeg, latDeg, inNorthernHemisphere);
    at.fpd[0]          = static_cast<uint16_t>(lroundf(10.0f * _stepsPerRADegree / RA_SLEW_MICROSTEPPING));
    at.fpd[1]          = static_cast<uint16_t>(lroundf(10.0f * _stepsPerDECDegree / DEC_SLEW_MICROSTEPPING));
    at.supply          = _supplyVolts;
    // The whole run is one step move (moveStepperBy): tracking stops here for DEC too, loop() holds the arrival, which
    // catches it up and resumes it, until the check is over. shortcut: that catch-up blocks loop() (0.8 s after 19 s) and a
    // STOP waits for it, as after every GoTo; to split it, see BACKLOG.
    _suppressTrackingOnArrival = !moveResumesTracking();
    _stepRun                   = core::ManualSlewGate::stepRunStarts(isSlewingRAorDEC(), _stepRun);
    if (isSlewingTRK())
    {
        stopSlewing(TRACKING);
        _trackerStoppedAt        = millis();
        _compensateForTrackerOff = true;
    }
    setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET);
    _stepperWasRunning = true;
    _drvStop           = false;
    return _loadCheck.start(mask, at);
}

// From loop() only, as driverCheckLoop().
void Mount::loadCheckLoop()
{
    if (!_loadCheck.running())
    {
        return;
    }
    if (_drvStop)
    {
        _loadCheck.cancel('s', *this, millis());
    }
    // Not TRK's isRunning(): stopped by the start, it keeps a speed until the arrival.
    bool foreign = FINE_ANY()
                   || (_mountStatus
                       & (STATUS_TRACKING | STATUS_GUIDE_PULSE | STATUS_SLEWING_MANUAL | STATUS_PARKING | STATUS_PARKING_POS
                          | STATUS_FINDING_HOME));
    #if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
    foreign = foreign || _stepperFocus->isRunning();
    #endif
    #if AZ_STEPPER_TYPE != STEPPER_TYPE_NONE
    foreign = foreign || _stepperAZ->isRunning();
    #endif
    #if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
    foreign = foreign || _stepperALT->isRunning();
    #endif
    for (uint8_t ax = 0; ax < 2; ++ax)
    {
        AccelStepper *s = ax == 0 ? _stepperRA : _stepperDEC;
        const bool mine = ax == _loadCheck.axis();
        foreign         = foreign || (mine ? _loadMotor.foreign(*s) : s->isRunning());
    }
    if (foreign)
    {
        _loadCheck.cancel('m', *this, millis());  // no effect after a STOP: the first reason stays
    }
    _loadCheck.step(*this, millis());
}

bool Mount::readLoad(uint8_t axis, uint16_t &sg)
{
    TMC2209Stepper *d = checkAxis(axis).drv;
    sg                = d->SG_RESULT();
    return !d->CRCerror;
}

void Mount::setLoadChopper(uint8_t axis, bool test)
{
    const CheckAxis a = checkAxis(axis);
    if (test)
    {
        _loadMotor.take(*a.stepper);
    }
    else
    {
        _loadMotor.release(*a.stepper, _angleSpeed[axis]);
    }
    a.drv->en_spreadCycle(test ? false : a.spreadCycle);
}

void Mount::setLoadThreshold(uint8_t axis, bool test)
{
    checkAxis(axis).drv->TPWMTHRS(test ? 0 : TMC_TPWMTHRS);  // 0: stealthChop at every speed
}

// It may stay in stealthChop at slew speed and lose steps: no GoTo until a restart has set the driver up again.
void Mount::restoreFailed(uint8_t axis)
{
    if (_driverFault == 0)
    {
        _driverFault = axis + 1;  // as testUART finds it at boot
    }
}

// Checked before anything moves: past the RA ring end or a DEC limit the leg does not start (moveStepperBy would run into
// the first and clamp at the second). A leg from outside one does not start either: the way back would be refused.
bool Mount::startLeg(uint8_t axis, int dir)
{
    const CheckAxis a = checkAxis(axis);
    const long base   = stepMoveBase(a.stepper);
    const long sign   = axis == 0 ? core::raCounterSign(inNorthernHemisphere) : 1;
    if (dir > 0)
    {
        _loadStart = base;
    }
    const long steps  = dir > 0 ? sign * core::kLoadLegSteps * a.microsteps : _loadStart - base;
    const long target = base + steps;
    const auto inDec   = [this](long p) {
        return (_decUpperLimit == 0 || p <= _decUpperLimit) && (_decLowerLimit == 0 || p >= _decLowerLimit);
    };
    const bool allowed = axis == 0 ? raStepMoveAllowed(0) && raStepMoveAllowed(steps) : inDec(base) && inDec(target);
    if (!allowed)
    {
        return false;
    }
    const bool pending = _homeReferencePending;  // an out-and-back is not a locate
    _loadMotor.slow(*a.stepper, loadSpeed(a.microsteps));
    _loadFrom = a.stepper->currentPosition();
    moveStepperBy(axis == 0 ? RA_STEPS : DEC_STEPS, steps);
    _homeReferencePending = pending;
    _loadMotor.aimed(*a.stepper);
    return a.stepper->isRunning();
}

void Mount::stopLeg(uint8_t axis)
{
    AccelStepper *s = checkAxis(axis).stepper;
    if (s->isRunning() && _loadMotor.aims(*s) && !_slewingToHome)
    {
        s->stop();
    }
}

int32_t Mount::legSteps(uint8_t axis)
{
    const CheckAxis a = checkAxis(axis);
    return labs(a.stepper->currentPosition() - _loadFrom) / a.microsteps;
}
#endif

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
/////////////////////////////////
//
// isRunningAZ
//
/////////////////////////////////
bool Mount::isRunningAZ() const
{
    return _stepperAZ->isRunning();
}

#endif

#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
/////////////////////////////////
//
// isRunningALT
//
/////////////////////////////////
bool Mount::isRunningALT() const
{
    return _stepperALT->isRunning();
}
#endif

#if OAC_STM32
// Base of a relative step move: a stepper still running (or decelerating) is aimed from where it is already headed
// (without the backlash take-up its target holds), so repeated Adjust moves add up instead of restarting from the
// current position and losing distance.
bool Mount::raStepMoveAllowed(long steps)
{
    struct Axis
    {
        Mount &m;
        void endManual()
        {
            m.endManualForMove(1);  // a running manual slew stops here (waits for it), refused move or not; RA's fine move
        }
        long base()
        {
            return m.stepMoveBase(m._stepperRA);
        }
        // The RA ring ends (raphys) on both sides, shifted by the hours tracked since home, as startSlewing(EAST / WEST)
        // does in the north (its southern sign is m24's E1, open). Not the jog's West tracking limit: a step move there
        // is physically safe, and Iris's polar turn guards only the ring end (cfg::kPolarLimitGuardH inside it).
        void ends(long &east, long &west)
        {
            core::raRingEnds(m._stepsPerRADegree, m._raPhysicalLimit, m.getTrackedHours(), east, west);
        }
    } axis{*this};
    return core::raStepMoveAllowedNow(axis, steps);
}

long Mount::stepMoveBase(AccelStepper *stepper)
{
    backlashObserve();  // a motor that just stopped: its settled counter
    if (!stepper->isRunning())
    {
        return stepper->currentPosition();
    }
    const int8_t m = backlashMotor(stepper);
    return m < 0 ? stepper->targetPosition() : _backlash[m].base(stepper->targetPosition());
}

// The AZ/ALT axis `axis`: its stepper, limit (degrees) and counter steps per degree (the LCD's and the phone's degrees).
// False: not AZ or ALT, or not fitted (no limit then).
bool Mount::azAltAxis(StepperAxis axis, AccelStepper *&stepper, int &limitDeg, float &stepsPerDeg)
{
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (axis == AZIMUTH_STEPS)
    {
        stepper = _stepperAZ, limitDeg = _azLimitDeg, stepsPerDeg = _stepsPerAZDegree;
        return true;
    }
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (axis == ALTITUDE_STEPS)
    {
        stepper = _stepperALT, limitDeg = _altLimitDeg, stepsPerDeg = _stepsPerALTDegree;
        return true;
    }
    #endif
    (void) axis, (void) stepper, (void) limitDeg, (void) stepsPerDeg;
    return false;
}

// The AZ/ALT software limit (core/AzAltLimit): the one check of every AZ/ALT move, from `base` (the counter the move aims
// from). A refusal is counted for :XU field 14 (Iris's :MAZ/:MAL get no reply); the count is the one digit 0..9 that
// field carries (wrapped here, nowhere else). Other axes: always allowed.
// ponytail: one global count, not per client. Ceiling: a refusal by the LCD or another client inside Iris's move window
// reads as Iris's (its run ends "altazlimit"), and a Motus reboot restarts the count at 0, which can read as a refusal
// too. Upgrade: a per-client count (or a refusal log with the command's owner) if a second client ever moves AZ/ALT
// during a polar run. The driver check's out leg (startMove) goes through here as well: within 150 full steps of the +
// limit it reads "refused"; upgrade: run its out leg toward home when the axis is past half the window.
// ponytail: a build without the LCD UI never gets setAzAltLimits: a fixed 5 deg and no row. Upgrade: a compile-time
// AZ/ALT limit define if such a build is ever shipped (Iris cannot polar-align it anyway: its :XU# is "#").
bool Mount::azAltMoveAllowed(StepperAxis axis, long base, long steps)
{
    AccelStepper *stepper;
    int limitDeg;
    float stepsPerDeg;
    if (!azAltAxis(axis, stepper, limitDeg, stepsPerDeg))
    {
        return true;
    }
    const bool ok = core::azAltMoveAllowed(base, steps, limitDeg, stepsPerDeg);
    if (!ok)
    {
        _azAltRefused = (_azAltRefused + 1) % 10;
    }
    return ok;
}

// A step move of `steps` (:MXz/:MXl, the LCD's Adjust page) as moveStepperBy would aim it, for the callers that answer a
// refusal (the LX200 reply 0, the LCD's message). moveStepperBy checks again: a caller that skips this stays safe.
bool Mount::azAltStepAllowed(StepperAxis axis, long steps)
{
    AccelStepper *stepper;
    int limitDeg;
    float stepsPerDeg;
    return !azAltAxis(axis, stepper, limitDeg, stepsPerDeg) || azAltMoveAllowed(axis, stepMoveBase(stepper), steps);
}

// ---- Move by an angle (v0.20, :XCM, the LCD's Adjust page; core/AngleMove) ----

bool Mount::moveByAngle(StepperAxis axis, long size, uint8_t rate)
{
    const float factor = core::rateFactor(rate);
    if (factor <= 0.0f || size == 0)
    {
        return false;
    }
    switch (axis)
    {
        case RA_STEPS:
        case DEC_STEPS:
            {
                const uint8_t a    = axis == RA_STEPS ? 0 : 1;
                AccelStepper *slew = a == 0 ? _stepperRA : _stepperDEC;
                if (a == 0)
                    size *= core::raCounterSign(inNorthernHemisphere);  // RA + is east, as :Me# (the counter goes down north)
                const long ratio   = kFineRatio[a];
                const bool had     = _fine[a] && _fineOwes[a];  // a STOP cancels what a fine move still owed
                const long goal    = _fineGoal[a];
                _homeReferencePending = false;  // located: the home reference is final
                // A manual slew and every fine move end here (stopped, folded). What a fine move of this axis still owed
                // goes with this one, so quick repeated moves add up (as stepMoveBase does at slew microsteps). The wait
                // may run an arrival that starts an RA take-up: then this move joins it at slew microsteps.
                endManualForMove(static_cast<uint8_t>(1u << a));  // this axis's fine move; the other's goes on
                const long owed = had ? goal - fineLogical(a) : 0;
                if (core::useFine(size, ratio, slew->isRunning()))
                {
                    return moveFine(a, core::angleToSteps(size, getStepsPerDegree(axis) * ratio) + owed, factor);
                }
                const long steps = core::angleToSteps(size, getStepsPerDegree(axis)) + owed / ratio;
                if (a == 0 && !raStepMoveAllowed(steps))
                {
                    return false;
                }
                if (_angleSpeed[a] <= 0.0f)
                {
                    _angleSpeed[a] = slew->maxSpeed();  // the speed the last :R (or GoTo) left: restored on arrival
                }
                slew->setMaxSpeed(factor * (a == 0 ? _maxRASpeed : _maxDECSpeed));
                moveStepperBy(axis, steps);
                return true;
            }
        case AZIMUTH_STEPS:
        case ALTITUDE_STEPS:
            {
                AccelStepper *stepper;
                int limitDeg;
                float stepsPerDeg;
                if (!azAltAxis(axis, stepper, limitDeg, stepsPerDeg) || (axis == AZIMUTH_STEPS ? _azDriverFailed : _altDriverFailed))
                {
                    return false;  // not fitted, or its driver failed (nothing would move)
                }
                const long steps = core::angleToSteps(size, stepsPerDeg);
                if (!azAltStepAllowed(axis, steps))
                {
                    return false;
                }
                moveStepperBy(axis, steps);  // at the Motors row speed, then the rate's share of it
                if (!stepper->isRunning())
                {
                    return false;  // nothing started (its motor could not be enabled)
                }
                stepper->setMaxSpeed(factor * (axis == AZIMUTH_STEPS ? _maxAZSpeed : _maxALTSpeed));
                return true;
            }
        case FOCUS_STEPS:
    #if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
            focusSetSpeedByRate(rate + 1);  // :F1#..:F4#
            moveStepperBy(FOCUS_STEPS, core::focusToSteps(size, FOCUS_STEPS_PER_MM_X10));
            return true;
    #else
            return false;
    #endif
        default:
            return false;
    }
}

bool Mount::fineRunning(uint8_t a) const
{
    return _fine[a] && fineStepper(a)->isRunning();
}

long Mount::fineLogical(uint8_t a) const
{
    return (a == 0 ? _stepperRA : _stepperDEC)->currentPosition() * kFineRatio[a] + _fineRem[a];
}

bool Mount::moveResumesTracking() const
{
    return _manual.resumesAfterMove(isSlewingTRK(), _compensateForTrackerOff, isSlewingRAorDEC(), _suppressTrackingOnArrival);
}

void Mount::lxStop(bool wasTracking)
{
    ++_stops;
    const bool running = _stepperWasRunning || _stepperRA->isRunning() || _stepperDEC->isRunning();
    if (core::ManualSlewGate::lxStopEndsIdle(running, _stepRun, wasTracking || _compensateForTrackerOff || _manual.resumeTracking()))
    {
        _compensateForTrackerOff   = false;
        _suppressTrackingOnArrival = true;
    }
}

// RA (a 0) or DEC (a 1) by n fine steps, its slew stepper and every fine move at rest (moveByAngle ended them).
bool Mount::moveFine(uint8_t a, long n, float factor)
{
    AccelStepper *s    = fineStepper(a);
    AccelStepper *slew = a == 0 ? _stepperRA : _stepperDEC;
    const long ratio   = kFineRatio[a];
    const long from    = slew->currentPosition();
    if (isGuiding())
    {
        stopGuiding();  // a guide pulse runs TRK / GUIDE at its own speed: it ends first (as startSlewing does)
    }
    if (a == 0)
    {
        if (!raStepMoveAllowed(n / ratio))  // the RA ring ends, in slew microsteps
        {
            return false;
        }
    }
    else  // the DEC limits clamp the target, as moveSteppersTo does
    {
        long to = from + n / ratio;
        if (_decUpperLimit != 0 && to > _decUpperLimit)
        {
            n = (_decUpperLimit - from) * ratio;
        }
        if (_decLowerLimit != 0 && to < _decLowerLimit)
        {
            n = (_decLowerLimit - from) * ratio;
        }
    }
    if (n == 0)
    {
        return true;  // nothing left to move (at a DEC limit): taken, as a step move there
    }
    // F1: tracking before the move resumes on arrival, idle stays idle (as moveStepperBy)
    _suppressTrackingOnArrival = !moveResumesTracking();
    _stepRun                   = core::ManualSlewGate::stepRunStarts(isSlewingRAorDEC(), _stepRun);
    if (a == 0)
    {
        if (isSlewingTRK())
        {
            stopSlewing(TRACKING);  // TRK runs the move instead; loop() catches up the tracked time on arrival
            _trackerStoppedAt        = millis();
            _compensateForTrackerOff = true;
        }
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        _driverRA->microsteps(RA_TRACKING_MICROSTEPPING == 1 ? 0 : RA_TRACKING_MICROSTEPPING);
    #endif
    }
    else
    {
    #if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        _driverDEC->microsteps(DEC_GUIDE_MICROSTEPPING == 1 ? 0 : DEC_GUIDE_MICROSTEPPING);
    #endif
    }
    // Backlash: the take-up the move crosses, from the model in slew microsteps, sent as fine steps
    const long target = from + (n + _fineRem[a]) / ratio;
    const long extra  = backlashAim(a, slew, target) - target;
    _fineGoal[a]      = fineLogical(a) + n;
    _fineStart[a]     = s->currentPosition();
    _fineSpeed[a]     = s->maxSpeed();
    s->setMaxSpeed(factor * min(core::kFineMaxSpeed, _fineSpeed[a]));
    s->moveTo(_fineStart[a] + n + extra * ratio);
    _fineOwes[a] = true;
    _fine[a]     = true;  // the step ISR runs it from here
    setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET);
    _stepperWasRunning = true;
    return true;
}

bool Mount::holdRun(StepperAxis axis, int dir, uint8_t rate)
{
    AccelStepper *stepper;
    int limitDeg;
    float stepsPerDeg;
    const float factor = core::rateFactor(rate);
    if (factor <= 0.0f || (axis != AZIMUTH_STEPS && axis != ALTITUDE_STEPS) || !azAltAxis(axis, stepper, limitDeg, stepsPerDeg))
    {
        return false;
    }
    const bool az = axis == AZIMUTH_STEPS;
    backlashObserve();
    const long base = stepper->currentPosition();  // a run already going that way is aimed at the same limit again
    long steps      = 0;
    if ((az ? _azDriverFailed : _altDriverFailed) || !core::holdRunSteps(base, dir, limitDeg, stepsPerDeg, steps)
        || !azAltMoveAllowed(axis, base, steps) || !(az ? enableAzMotor() : enableAltMotor()))
    {
        return false;
    }
    stepper->setMaxSpeed(factor * (az ? _maxAZSpeed : _maxALTSpeed));
    stepper->moveTo(backlashAim(az ? 2 : 3, stepper, base + steps));
    _holdRun[az ? 0 : 1] = true;
    return true;
}

void Mount::holdStop(StepperAxis axis)
{
    AccelStepper *stepper;
    int limitDeg;
    float stepsPerDeg;
    const uint8_t i = axis == AZIMUTH_STEPS ? 0 : 1;
    if ((axis == AZIMUTH_STEPS || axis == ALTITUDE_STEPS) && azAltAxis(axis, stepper, limitDeg, stepsPerDeg) && _holdRun[i])
    {
        stepper->stop();
        _holdRun[i] = false;
    }
}

// Every fine move whose stepper stands still (and its slew stepper too): into the RA/DEC counter, whole slew microsteps,
// the rest kept for the next one. loop() calls it after backlashObserve(), so the last GUIDE steps counted as position.
void Mount::fineFold()
{
    for (uint8_t a = 0; a < 2; ++a)
    {
        AccelStepper *s    = fineStepper(a);
        AccelStepper *slew = a == 0 ? _stepperRA : _stepperDEC;
        if (!_fine[a] || s->isRunning() || slew->isRunning())
        {
            continue;
        }
        const long whole = core::foldFine(s->currentPosition() - _fineStart[a], _fineRem[a], kFineRatio[a]);
        _fine[a]         = false;
        slew->setCurrentPosition(slew->currentPosition() + whole);
        if (a == 0)
        {
            s->setCurrentPosition(s->currentPosition() - whole * kFineRatio[a]);  // TRK counts tracked time: give them back
        }
        s->setMaxSpeed(_fineSpeed[a]);
    }
}

// Before anything else moves RA/DEC, switches microsteps, starts tracking or re-bases a counter: the fine moves of the
// axes in mask (bit 0 RA, bit 1 DEC) stop, end and are folded (every stopped one is folded).
void Mount::endFineForMove(uint8_t mask)
{
    for (uint8_t a = 0; a < 2; ++a)
    {
        if ((mask & (1u << a)) && fineRunning(a))
        {
            fineStepper(a)->stop();
        }
    }
    while (((mask & 1) && fineRunning(0)) || ((mask & 2) && fineRunning(1)))
    {
        loop();
        yield();
        ISR_BARRIER();
    }
    backlashObserve();
    fineFold();
}
#endif

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) || (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
/////////////////////////////////
//
// moveBy
//
/////////////////////////////////
void Mount::moveBy(int direction, float arcMinutes)
{
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (direction == AZIMUTH_STEPS)
    {
        long stepsToMove = arcMinutes * AZIMUTH_STEPS_PER_ARC_MINUTE;
        if (AZALT_ALLOWED(AZIMUTH_STEPS, _stepperAZ->currentPosition(), stepsToMove) && enableAzMotor())
        {
        #if OAC_STM32
            _holdRun[0] = false;                   // :MAZ takes over from a hold run
            _stepperAZ->setMaxSpeed(_maxAZSpeed);  // the Motors row speed: a move by angle may have slowed it (rate)
        #endif
            _stepperAZ->moveTo(BACKLASH_AIM(2, _stepperAZ, _stepperAZ->currentPosition() + stepsToMove));
        }
    }
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (direction == ALTITUDE_STEPS)
    {
        long stepsToMove = arcMinutes * ALTITUDE_STEPS_PER_ARC_MINUTE;
        if (AZALT_ALLOWED(ALTITUDE_STEPS, _stepperALT->currentPosition(), stepsToMove) && enableAltMotor())
        {
        #if OAC_STM32
            _holdRun[1] = false;
            _stepperALT->setMaxSpeed(_maxALTSpeed);
        #endif
            _stepperALT->moveTo(BACKLASH_AIM(3, _stepperALT, _stepperALT->currentPosition() + stepsToMove));
        }
    }
    #endif
}

/////////////////////////////////
//
// disableAzAltMotors
//
/////////////////////////////////
void Mount::disableAzAltMotors()
{
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepperAZ->stop();
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepperALT->stop();
    #endif

    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    while (_stepperAZ->isRunning())
    {
        loop();
        ISR_BARRIER();
    }
    #endif

    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    while (_stepperALT->isRunning())
    {
        loop();
        ISR_BARRIER();
    }
    #endif

    #if AZ_ALWAYS_ON == 0
        #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    digitalWrite(AZ_EN_PIN, HIGH);  // Logic HIGH to disable driver
        #endif
    #endif

    #if ALT_ALWAYS_ON == 0
        #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    digitalWrite(ALT_EN_PIN, HIGH);  // Logic HIGH to disable driver
        #endif
    #endif
}

/////////////////////////////////
//
// enableAzAltMotors
//
/////////////////////////////////
bool Mount::enableAzMotor()
{
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (_azDriverFailed)
    {
        return false;  // UART did not answer at boot: never run on the board's VREF current, and do not step virtually
    }
    digitalWrite(AZ_EN_PIN, LOW);  // Logic LOW to enable driver
        #if OAC_STM32
    _pointing.geometryChanged();  // m25: called right before every AZ move (all sources): it turns the polar axis
        #endif
    // Let loop() disable the driver again, even if the move turns out to be zero steps
    // (e.g. move to home while already at home), so it never stays powered.
    _azAltWasRunning = true;
    #endif
    return true;
}

bool Mount::enableAltMotor()
{
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (_altDriverFailed)
    {
        return false;  // See enableAzMotor()
    }
    digitalWrite(ALT_EN_PIN, LOW);  // Logic LOW to enable driver
        #if OAC_STM32
    _pointing.geometryChanged();  // m25: see enableAzMotor()
        #endif
    // See enableAzMotor()
    _azAltWasRunning = true;
    #endif
    return true;
}

#endif

#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
/////////////////////////////////
//
// isRunningFocus
//
/////////////////////////////////
bool Mount::isRunningFocus() const
{
    return _stepperFocus->isRunning();
}

/////////////////////////////////
//
// getFocusSpeed
//
/////////////////////////////////
float Mount::getFocusSpeed() const
{
    return _stepperFocus->speed();
}

/////////////////////////////////
//
// focusSetSpeedByRate
//
/////////////////////////////////
void Mount::focusSetSpeedByRate(int rate)
{
    _focusRate          = clamp(rate, 1, 4);
    float speedFactor[] = {0, 0.05, 0.2, 0.5, 1.0};
    _maxFocusRateSpeed  = speedFactor[_focusRate] * _maxFocusSpeed;
    LOG(DEBUG_FOCUS,
        "[FOCUS]: focusSetSpeedByRate: rate is %d, factor %f, maxspeed %f -> %f",
        _focusRate,
        speedFactor[_focusRate],
        _maxFocusSpeed,
        _maxFocusRateSpeed);
    _stepperFocus->setMaxSpeed(_maxFocusRateSpeed);

    if (_stepperFocus->isRunning())
    {
        LOG(DEBUG_FOCUS, "[FOCUS]: focusSetSpeedByRate: stepper is already running so should adjust speed?");
        //_stepperFocus->setSpeed(speedFactor[_focusRate ] * _maxFocusSpeed);
    }
}

/////////////////////////////////
//
// focusContinuousMove
//
/////////////////////////////////
void Mount::focusContinuousMove(FocuserDirection direction)
{
    // maxSpeed is set to what the rate dictates
    LOG(DEBUG_FOCUS, "[FOCUS]: focusContinuousMove: direction is %d, maxspeed %f", direction, _maxFocusRateSpeed);
    setSpeed(FOCUS_STEPS, static_cast<int>(direction) * _maxFocusRateSpeed);
}

/////////////////////////////////
//
// focusMoveBy
//
/////////////////////////////////
void Mount::focusMoveBy(long steps)
{
    if (!enableFocusMotor())
    {
        return;  // Focus driver failed its UART test: refuse without changing position
    }
#if OAC_STM32
    long targetPosition = stepMoveBase(_stepperFocus) + steps;
#else
    long targetPosition = _stepperFocus->currentPosition() + steps;
#endif
    LOG(DEBUG_FOCUS, "[FOCUS]: focusMoveBy: move by %l steps to %l. Target Mode.", steps, targetPosition);
    _stepperFocus->moveTo(targetPosition);
    _focuserMode = FOCUS_TO_TARGET;
}

/////////////////////////////////
//
// focusGetPosition
//
/////////////////////////////////
long Mount::focusGetStepperPosition()
{
    return _stepperFocus->currentPosition();
}

/////////////////////////////////
//
// focusSetPosition
//
/////////////////////////////////
void Mount::focusSetStepperPosition(long steps)
{
    _stepperFocus->setCurrentPosition(steps);
}

/////////////////////////////////
//
// disableFocusMotor
//
/////////////////////////////////
void Mount::disableFocusMotor()
{
    LOG(DEBUG_FOCUS, "[FOCUS]: disableFocusMotor: stopping motor and waiting.");
    _stepperFocus->stop();
    waitUntilStopped(FOCUSING);

    #if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
        #if FOCUSER_ALWAYS_ON == 0
            #if (FOCUS_DRIVER_TYPE == DRIVER_TYPE_ULN2003)
    LOG(DEBUG_FOCUS, "[FOCUS]: disableFocusMotor: ULN2003 releasing the coils");
    _stepperFocus->disableOutputs();  // all four pins low
            #elif (FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)

    LOG(DEBUG_FOCUS, "[FOCUS]: disableFocusMotor: TMC2209U disabling enable pin");
    digitalWrite(FOCUS_EN_PIN, HIGH);  // Logic HIGH to disable driver
            #else
    LOG(DEBUG_FOCUS, "[FOCUS]: disableFocusMotor: non-TMC2209U disabling enable pin");
    digitalWrite(FOCUS_EN_PIN, HIGH);  // Logic HIGH to disable driver
            #endif
        #endif
    #endif
}

/////////////////////////////////
//
// enableFocusMotor
//
/////////////////////////////////
bool Mount::enableFocusMotor()
{
    if (_focusDriverFailed)
    {
        return false;  // UART did not answer at boot: never run on the board's VREF current
    }
    _focuserWasRunning = true;  // loop() releases the coils after the move, even a 1-step move
    #if FOCUS_DRIVER_TYPE != DRIVER_TYPE_ULN2003  // a ULN2003 has no EN: the next step drives the coils again
    LOG(DEBUG_FOCUS, "[FOCUS]: enableFocusMotor: enabling driver pin.");
    digitalWrite(FOCUS_EN_PIN, LOW);  // Logic LOW to enable driver
    #endif
    return true;
}

/////////////////////////////////
//
// focusStop
//
/////////////////////////////////
void Mount::focusStop()
{
    LOG(DEBUG_FOCUS, "[FOCUS]: focusStop: stopping motor.");
    _stepperFocus->stop();
}

#endif

/////////////////////////////////
//
// setTrackingStepperPos
//
/////////////////////////////////
void Mount::setTrackingStepperPos(long stepPos)
{
    BACKLASH_SETTLE();
    _stepperTRK->setCurrentPosition(stepPos);
#if OAC_STM32
    _pointing.geometryChanged();  // m25: the tracked hours, so the RA home, change
#endif
}

void Mount::setStatus(int state)
{
    noInterrupts();
    _mountStatus = state;
    interrupts();
}

void Mount::setStatusFlag(int flag)
{
    noInterrupts();
    _mountStatus |= flag;
    interrupts();
}

void Mount::clearStatusFlag(int flag)
{
    noInterrupts();
    _mountStatus &= ~flag;
    interrupts();
}

/////////////////////////////////
//
// getStatusString
//
/////////////////////////////////
String Mount::getStatusStateString()
{
    String status;
    if (_mountStatus == STATUS_PARKED)
    {
        status = F("Parked");
    }
    else if ((_mountStatus & STATUS_PARKING) || (_mountStatus & STATUS_PARKING_POS))
    {
        status = F("Parking");
    }
    else if (isFindingHome())
    {
        status = F("Homing");
    }
    else if (isGuiding())
    {
        status = F("Guiding");
    }
    else if (slewStatus() & SLEW_MASK_ANY)
    {
        if (_mountStatus & STATUS_SLEWING_TO_TARGET)
        {
            status = F("SlewToTarget");
        }
        else if (_mountStatus & STATUS_SLEWING_FREE)
        {
            status = F("FreeSlew");
        }
        else if (_mountStatus & STATUS_SLEWING_MANUAL)
        {
            status = F("ManualSlew");
        }
        else if (slewStatus() & SLEWING_TRACKING)
        {
            status = F("Tracking");
        }
    }
    else
    {
        status = "Idle";
    }
    return status;
}
/////////////////////////////////
//
// getStatusString
//
/////////////////////////////////
String Mount::getStatusString()
{
    String status = getStatusStateString() + ",";

    String disp = "------,";
    if (_mountStatus & STATUS_SLEWING)
    {
        byte slew = slewStatus();
        if (slew & SLEWING_RA)
        {
            disp[0] = _stepperRA->targetPosition() < _stepperRA->currentPosition() ? 'R' : 'r';
        }
        if (slew & SLEWING_DEC)
        {
            disp[1] = _stepperDEC->targetPosition() < _stepperDEC->currentPosition() ? 'D' : 'd';
        }
        if (slew & SLEWING_TRACKING)
        {
            disp[2] = 'T';
        }
    }
    else if (isSlewingTRK())
    {
        disp[2] = 'T';
    }
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (_stepperAZ->isRunning())
    {
        disp[3] = _stepperAZ->targetPosition() < _stepperAZ->currentPosition() ? 'Z' : 'z';
    }
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (_stepperALT->isRunning())
    {
        disp[4] = _stepperALT->targetPosition() < _stepperALT->currentPosition() ? 'A' : 'a';
    }
#endif

#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (_stepperFocus->isRunning())
        disp[5] = _stepperFocus->targetPosition() < _stepperFocus->currentPosition() ? 'F' : 'f';
#endif

    status += disp;
    status += String(_stepperRA->currentPosition()) + ",";
    status += String(_stepperDEC->currentPosition()) + ",";
    status += String(_stepperTRK->currentPosition()) + ",";

    status += RAString(COMPACT_STRING | CURRENT_STRING) + ",";
    status += DECString(COMPACT_STRING | CURRENT_STRING) + ",";
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    status += String(_stepperFocus->currentPosition()) + ",";
#else
    status += ",";
#endif

    return status;
}

/////////////////////////////////
//
// slewStatus
//
// Returns the current state of the motors and is a bitfield with these flags:
// NOT_SLEWING is all zero. SLEWING_DEC, SLEWING_RA, SLEWING_BOTH, SLEWING_TRACKING are bits.
/////////////////////////////////
byte Mount::slewStatus() const
{
    if (_mountStatus == STATUS_PARKED)
    {
        return NOT_SLEWING;
    }
#if OAC_STM32
    const bool guiding = isGuiding();  // hides tracking as upstream, but not an RA/DEC step still running under a pulse
    byte slewState = core::ManualSlewGate::axisSlewing(guiding, _stepperRA->isRunning(), fineRunning(0)) ? SLEWING_RA : NOT_SLEWING;
    slewState |= core::ManualSlewGate::axisSlewing(guiding, _stepperDEC->isRunning(), fineRunning(1)) ? SLEWING_DEC : NOT_SLEWING;
    if (guiding)
    {
        return slewState;
    }
#else
    if (isGuiding())
    {
        return NOT_SLEWING;
    }
    byte slewState = _stepperRA->isRunning() ? SLEWING_RA : NOT_SLEWING;
    slewState |= _stepperDEC->isRunning() ? SLEWING_DEC : NOT_SLEWING;
#endif

    slewState |= (_mountStatus & STATUS_TRACKING) ? SLEWING_TRACKING : NOT_SLEWING;
    return slewState;
}

byte Mount::mountStatus() const
{
    return _mountStatus;
}

/////////////////////////////////
//
// isGuiding
//
/////////////////////////////////
bool Mount::isGuiding() const
{
    return (_mountStatus & STATUS_GUIDE_PULSE) != 0;
}

/////////////////////////////////
//
// isSlewingDECorRA
//
/////////////////////////////////
bool Mount::isSlewingRAorDEC() const
{
    if (isParking())
        return true;
    return (slewStatus() & (SLEWING_DEC | SLEWING_RA)) != 0;
}

/////////////////////////////////
//
// isSlewingIdle
//
/////////////////////////////////
bool Mount::isSlewingIdle() const
{
    if (isParking())
        return false;
    return (slewStatus() & (SLEWING_DEC | SLEWING_RA)) == 0;
}

/////////////////////////////////
//
// isSlewingTRK
//
/////////////////////////////////
bool Mount::isSlewingTRK() const
{
    return (slewStatus() & SLEWING_TRACKING) != 0;
}

/////////////////////////////////
//
// isTracking
//
/////////////////////////////////
bool Mount::isTracking() const
{
    // Unlike isSlewingTRK(), this stays true while a guide pulse is running,
    // since slewStatus() reports NOT_SLEWING for the whole guiding block.
    return (_mountStatus & STATUS_TRACKING) != 0;
}

/////////////////////////////////
//
// isParking
//
/////////////////////////////////
bool Mount::isParking() const
{
    return _mountStatus & (STATUS_PARKING | STATUS_PARKING_POS);
}

/////////////////////////////////
//
// isFindingHome
//
/////////////////////////////////
bool Mount::isFindingHome() const
{
    return _mountStatus & STATUS_FINDING_HOME;
}

/////////////////////////////////
//
// startSlewing
//
// Starts manual slewing in one of eight directions or
// tracking, but only if not currently parking!
/////////////////////////////////
void Mount::startSlewing(int direction)
{
#if OAC_STM32
    _homeReferencePending = false;  // located: the home reference is final
#endif
    if (!isParking())
    {
#if OAC_STM32
        const bool endsIdle = _suppressTrackingOnArrival;  // the running move's arrival rule, before the reset below (L49)
#endif
        _suppressTrackingOnArrival = false;
        stopGuiding();

        if (direction & TRACKING)
        {
#if OAC_STM32
            if (_fine[0])
            {
                endFineForMove();  // TRK runs a fine RA move: it ends and is folded before TRK tracks again
            }
#endif
// Start tracking
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewing: Tracking: Switching RA driver to microsteps(%d)", RA_TRACKING_MICROSTEPPING);
            _driverRA->microsteps(RA_TRACKING_MICROSTEPPING == 1 ? 0 : RA_TRACKING_MICROSTEPPING);
#endif
            _stepperTRK->setSpeed(_trackingSpeed);

            // Turn on tracking
            setStatusFlag(STATUS_TRACKING);
        }
        else
        {
#if OAC_STM32
            endManualForMove();  // not for TRACKING: every arrival and :XSM0# start it, manual mode must survive that
            // A jog from idle ends idle; tracking on (or stopped by a move still running, a second axis) resumes at its end.
            _suppressTrackingOnArrival = !_manual.resumesAfterMove(isSlewingTRK(), _compensateForTrackerOff, isSlewingRAorDEC(), endsIdle);
            _stepRun                   = false;  // a jog's rule from here (:Q# lets tracking that was on come back)
#endif
            // Start slewing
            int sign = inNorthernHemisphere ? 1 : -1;

            // Set move rate to last commanded slew rate
            setSlewRate(_moveRate);
            if (isSlewingTRK())
            {
                stopSlewing(TRACKING);
                _trackerStoppedAt        = millis();
                _compensateForTrackerOff = true;
                LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewing: stopped TRK at %l", _trackerStoppedAt);
            }

// Change microstep mode for slewing
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewing: Slewing: Switching RA driver to microsteps(%d)", RA_SLEW_MICROSTEPPING);
            _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
#endif
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            // Since normal state for DEC is guide microstepping, switch to slew microstepping here.
            LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewing: Slewing: Switching DEC driver to microsteps(%d)", DEC_SLEW_MICROSTEPPING);
            _driverDEC->microsteps(DEC_SLEW_MICROSTEPPING == 1 ? 0 : DEC_SLEW_MICROSTEPPING);
#endif

            if (direction & NORTH)
            {
                long targetLocation = _stepsPerDECDegree * DEC_LIMIT_UP;
                if (_decUpperLimit != 0)
                {
                    targetLocation = _decUpperLimit;
                    LOG(DEBUG_STEPPERS,
                        "[STEPPERS]: startSlewing(N): DEC has upper limit of %l. targetMoveTo is now %l",
                        _decUpperLimit,
                        targetLocation);
                }
                else
                {
                    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewing(N): initial targetMoveTo is %l", targetLocation);
                }

                _stepperDEC->moveTo(BACKLASH_AIM(1, _stepperDEC, targetLocation));
                setStatusFlag(STATUS_SLEWING);
            }

            if (direction & SOUTH)
            {
                long targetLocation = -_stepsPerDECDegree * DEC_LIMIT_DOWN;
                if (_decLowerLimit != 0)
                {
                    targetLocation = _decLowerLimit;
                    LOG(DEBUG_STEPPERS,
                        "[STEPPERS]: startSlewing(S): DEC has lower limit of %l. targetMoveTo is now %l",
                        _decLowerLimit,
                        targetLocation);
                }
                else
                {
                    LOG(DEBUG_STEPPERS, "[STEPPERS]: startSlewing(S): initial targetMoveTo is %l", targetLocation);
                }

                _stepperDEC->moveTo(BACKLASH_AIM(1, _stepperDEC, targetLocation));
                setStatusFlag(STATUS_SLEWING);
            }

            const float trackedHours = getTrackedHours();
            if (direction & EAST)
            {
                // We need to subtract the distance tracked from the physical RA home coordinate
                long targetEastPos = _stepsPerRADegree * 15.0 * (_raPhysicalLimit + trackedHours);
                LOG(DEBUG_STEPPERS,
                    "[STEPPERS]: startSlewing(E): initial targetMoveTo is %l (adjusted for %fh tracked)",
                    -sign * targetEastPos,
                    trackedHours);
                _stepperRA->moveTo(BACKLASH_AIM(0, _stepperRA, -sign * targetEastPos));
                setStatusFlag(STATUS_SLEWING);
            }
            if (direction & WEST)
            {
                // We need to add the distance tracked from the physical RA home coordinate
                long targetWestPos = _stepsPerRADegree * 15.0 * (min(_raPhysicalLimit, _raTrackingLimit) - trackedHours);
                LOG(DEBUG_STEPPERS,
                    "[STEPPERS]: startSlewing(W): initial targetMoveTo is %l (adjusted for %fh tracked)",
                    sign * targetWestPos,
                    trackedHours);
                _stepperRA->moveTo(BACKLASH_AIM(0, _stepperRA, sign * targetWestPos));
                setStatusFlag(STATUS_SLEWING);
            }
        }
    }
}

/////////////////////////////////
//
// stopSlewing
//
// Stop manual slewing in one of two directions or Tracking. NS is the same. EW is the same
/////////////////////////////////
void Mount::stopSlewing(int direction)
{
    _parkPending = false;
#if MOUNT_DRIVER_CHECK
    if (direction & ALL_DIRECTIONS)  // not TRACKING alone: checkRALimit() sends that every 5 s while idle
    {
        _drvStop = true;  // a STOP ends a running driver check; loop() restores the chopper (this may run in an ISR)
    }
#endif
    if (direction & TRACKING)
    {
        // Turn off tracking
        clearStatusFlag(STATUS_TRACKING);

        LOG(DEBUG_STEPPERS, "[STEPPERS]: stopSlewing: TRK stepper stop()");
        _stepperTRK->stop();
#if OAC_STM32
        _fineOwes[0] = false;  // TRK may run a fine RA move: stopped, and what it owed is dropped
#endif
    }

    if ((direction & (NORTH | SOUTH)) != 0)
    {
        LOG(DEBUG_STEPPERS, "[STEPPERS]: stopSlewing: DEC stepper stop()");
#if OAC_STM32
        if (_mountStatus & STATUS_SLEWING_MANUAL)
        {
            _manual.dec.request();  // runSpeed() ignores stop(): interruptLoop() ramps the speed down
        }
        else
#endif
        {
            _stepperDEC->stop();
        }
#if OAC_STM32
        if (_fine[1])
        {
            _stepperGUIDE->stop();  // a fine DEC move: what it still owed is dropped too
            _fineOwes[1] = false;
        }
#endif
    }

    if ((direction & (WEST | EAST)) != 0)
    {
        LOG(DEBUG_STEPPERS, "[STEPPERS]: stopSlewing: RA stepper stop()");
#if OAC_STM32
        if (_mountStatus & STATUS_SLEWING_MANUAL)
        {
            _manual.ra.request();
        }
        else
#endif
        {
            _stepperRA->stop();
        }
#if OAC_STM32
        if (_fine[0])
        {
            _stepperTRK->stop();  // a fine RA move: what it still owed is dropped too
            _fineOwes[0] = false;
        }
#endif
        if (isFindingHome())
        {
            clearStatusFlag(STATUS_FINDING_HOME);
        }
    }
}

#if OAC_STM32
// A STOP's AZ/ALT halt, main loop only: speed 0, target = position (as stepManualRamp's end), with the step ISR masked so
// it never runs run() half-way through. Synchronous, so nothing is left to cancel a move aimed after it; loop() then stores
// the position and releases the motor as after any move.
void Mount::haltNow(AccelStepper *stepper)
{
    noInterrupts();
    stepper->setCurrentPosition(stepper->currentPosition());
    interrupts();
}
#endif

void Mount::stopSlewing(StepperAxis axis)
{
    if (axis == RA_STEPS)
    {
        _stepperRA->stop();
    }
    else if (axis == DEC_STEPS)
    {
        _stepperDEC->stop();
    }
    else if (axis == AZIMUTH_STEPS)
    {
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    #if OAC_STM32
        haltNow(_stepperAZ);  // a STOP (LCD, :Q#) halts at once: stop()'s ramp ran a short step to its end (:XSQ keeps it)
        _holdRun[0] = false;  // a STOP ends a hold run: a later :XSQ leaves the next move alone
    #else
        _stepperAZ->stop();
    #endif
#endif
    }
    else if (axis == ALTITUDE_STEPS)
    {
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    #if OAC_STM32
        haltNow(_stepperALT);
        _holdRun[1] = false;
    #else
        _stepperALT->stop();
    #endif
#endif
    }
    else if (axis == FOCUS_STEPS)
    {
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
        _stepperFocus->stop();
#endif
    }
}

/////////////////////////////////
//
// waitUntilStopped
//
/////////////////////////////////
// Block until the RA and DEC motors are stopped
void Mount::waitUntilStopped(byte direction)
{
    while (((direction & (EAST | WEST)) && _stepperRA->isRunning()) || ((direction & (NORTH | SOUTH)) && _stepperDEC->isRunning())
           || ((direction & TRACKING) && (((_mountStatus & STATUS_TRACKING) == 0) && _stepperTRK->isRunning()))
#if OAC_STM32
           || ((direction & (EAST | WEST)) && fineRunning(0)) || ((direction & (NORTH | SOUTH)) && fineRunning(1))
#endif
#if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
           || ((direction & FOCUSING) && _stepperFocus->isRunning())
#endif
    )
    {
        loop();
        yield();
        ISR_BARRIER();
    }
}

/////////////////////////////////
//
// waitUntilAllStopped
//
/////////////////////////////////
// Block until all steppers are stopped
void Mount::waitUntilAllStopped(unsigned long maxMs)
{
    const unsigned long startMs = millis();
    while (_stepperRA->isRunning() || _stepperDEC->isRunning() || (((_mountStatus & STATUS_TRACKING) == 0) && _stepperTRK->isRunning())
#if OAC_STM32
           || fineRunning(1)  // RA's TRK is in the test before
#endif
#if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
           || _stepperFocus->isRunning()
#endif
#if AZ_STEPPER_TYPE != STEPPER_TYPE_NONE
           || _stepperAZ->isRunning()
#endif
#if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
           || _stepperALT->isRunning()
#endif
    )
    {
        if (maxMs != 0 && millis() - startMs >= maxMs)
        {
            break;
        }
        loop();
        yield();
        ISR_BARRIER();
    }
}

/////////////////////////////////
//
// getCurrentStepperPosition
//
/////////////////////////////////
long Mount::getCurrentStepperPosition(int direction)
{
    if (direction & TRACKING)
    {
        return _stepperTRK->currentPosition();
    }
    if (direction & (NORTH | SOUTH))
    {
        return _stepperDEC->currentPosition();
    }
    if (direction & (EAST | WEST))
    {
        return _stepperRA->currentPosition();
    }
    return 0;
}

long Mount::getCurrentStepperPosition(StepperAxis axis)
{
    if (axis == StepperAxis::DEC_STEPS)
    {
        return _stepperDEC->currentPosition();
    }
    if (axis == StepperAxis::RA_STEPS)
    {
        return _stepperRA->currentPosition();
    }
    if (axis == StepperAxis::FOCUS_STEPS)
    {
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
        return _stepperFocus->currentPosition();
#endif
    }
    if (axis == StepperAxis::ALTITUDE_STEPS)
    {
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
        return _stepperALT->currentPosition();
#endif
    }
    if (axis == StepperAxis::AZIMUTH_STEPS)
    {
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
        return _stepperAZ->currentPosition();
#endif
    }
    return 0;
}

/////////////////////////////////
//
// setHomingOffset
//
/////////////////////////////////
void Mount::setHomingOffset(StepperAxis axis, long offset)
{
    if (axis == StepperAxis::RA_STEPS)
    {
        EEPROMStore::storeRAHomingOffset(offset);
        LOG(DEBUG_MOUNT, "[MOUNT]: setHomingOffset(RA): Offset: %l", offset);
    }
    if (axis == StepperAxis::DEC_STEPS)
    {
        EEPROMStore::storeDECHomingOffset(offset);
        LOG(DEBUG_MOUNT, "[MOUNT]: setDECHomingOffset(DEC): Offset: %l", offset);
    }
}

/////////////////////////////////
//
// getHomingOffset
//
/////////////////////////////////
long Mount::getHomingOffset(StepperAxis axis)
{
    if (axis == StepperAxis::RA_STEPS)
    {
        return EEPROMStore::getRAHomingOffset();
    }
    else if (axis == StepperAxis::DEC_STEPS)
    {
        return EEPROMStore::getDECHomingOffset();
    }
    return 0;
}

/////////////////////////////////
//
// findHomeByHallSensor
//
/////////////////////////////////
#if (USE_HALL_SENSOR_RA_AUTOHOME == 1) || (USE_HALL_SENSOR_DEC_AUTOHOME == 1)
bool Mount::findHomeByHallSensor(StepperAxis axis, int initialDirection, int searchDistance)
{
    #if USE_HALL_SENSOR_RA_AUTOHOME == 1
    if (axis == StepperAxis::RA_STEPS)
    {
        if (_raHoming != nullptr)
        {
            delete _raHoming;
        }
        int32_t offset = EEPROMStore::getRAHomingOffset();
        _raHoming      = new HallSensorHoming(this, axis, _stepsPerRADegree, RA_HOMING_SENSOR_PIN, RA_HOMING_SENSOR_ACTIVE_STATE, offset);
        return _raHoming->findHomeByHallSensor(initialDirection, searchDistance);
    }
    #endif

    #if USE_HALL_SENSOR_DEC_AUTOHOME == 1
    if (axis == StepperAxis::DEC_STEPS)
    {
        if (_decHoming != nullptr)
        {
            delete _decHoming;
        }
        int32_t offset = EEPROMStore::getDECHomingOffset();
        _decHoming = new HallSensorHoming(this, axis, _stepsPerDECDegree, DEC_HOMING_SENSOR_PIN, DEC_HOMING_SENSOR_ACTIVE_STATE, offset);
        return _decHoming->findHomeByHallSensor(initialDirection, searchDistance);
    }
    #endif
    return false;
}

/////////////////////////////////
//
// processHomingProgress
//
/////////////////////////////////
void Mount::processHomingProgress()
{
    #if USE_HALL_SENSOR_RA_AUTOHOME == 1
    if ((_raHoming != nullptr) && (!_raHoming->isIdleOrComplete()))
    {
        _raHoming->processHomingProgress();
    }
    #endif

    #if USE_HALL_SENSOR_DEC_AUTOHOME == 1
    if ((_decHoming != nullptr) && (!_decHoming->isIdleOrComplete()))
    {
        _decHoming->processHomingProgress();
    }
    #endif
}
#endif

String Mount::getAutoHomingStates() const
{
    String state;
#if USE_HALL_SENSOR_RA_AUTOHOME == 1
    if ((_raHoming != nullptr) && (!_raHoming->isIdleOrComplete()))
    {
        state += _raHoming->getHomingState(_raHoming->getHomingState());
    }
    else
    {
        state += _raHoming->getLastResult();
    }
#endif
    state += "|";
#if USE_HALL_SENSOR_DEC_AUTOHOME == 1
    if ((_decHoming != nullptr) && (!_decHoming->isIdleOrComplete()))
    {
        state += _decHoming->getHomingState(_decHoming->getHomingState());
    }
    else
    {
        state += _decHoming->getLastResult();
    }
#endif
    return state;
}

#if (USE_RA_END_SWITCH == 1 || USE_DEC_END_SWITCH == 1)
/////////////////////////////////
//
// End Switches RA/DEC
//
/////////////////////////////////
void Mount::setupEndSwitches()
{
    #if (USE_RA_END_SWITCH == 1)
    _raEndSwitch = new EndSwitch(
        this, StepperAxis::RA_STEPS, RA_ENDSWITCH_EAST_SENSOR_PIN, RA_ENDSWITCH_WEST_SENSOR_PIN, RA_END_SWITCH_ACTIVE_STATE);
    #endif

    #if (USE_DEC_END_SWITCH == 1)
    _decEndSwitch = new EndSwitch(
        this, StepperAxis::DEC_STEPS, DEC_ENDSWITCH_DOWN_SENSOR_PIN, DEC_ENDSWITCH_UP_SENSOR_PIN, DEC_END_SWITCH_ACTIVE_STATE);
    #endif
}
#endif

/////////////////////////////////
//
// delay
//
/////////////////////////////////
void Mount::delay(int ms)
{
    unsigned long now = millis();
    while (millis() - now < (unsigned long) ms)
    {
        loop();
        yield();
    }
}

#if OAC_STM32
// A non-zero manual speed arrived (manual mode is armed by :XSM1#): tracking off as before any slew, slew microsteps on RA,
// and the manual flags up so the step ISR runs the axes with runSpeed(); loop() clears them again when both axes stand still.
void Mount::beginManualRun()
{
    if (isSlewingTRK())
    {
        stopSlewing(TRACKING);
        _manual.trackingStopped();
    }
    _suppressTrackingOnArrival = !_manual.resumeTracking();  // the end of the run: tracking back only if it was on
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
    #endif
    setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_MANUAL);
}

// Every positional RA/DEC move start (GoTo, home, park, step and angle moves, directional slew, level and homing moves): a manual run
// still moving is ramped down first, then the manual flag, the arming and both ramps go, so the step ISR runs the move
// with run() and stops at its target (core::ManualSlewGate).
void Mount::endManualForMove(uint8_t fineAxes)
{
    endFineForMove(fineAxes);  // a fine move ends first: the move after it switches that axis's microsteps
    if ((_mountStatus & STATUS_SLEWING_MANUAL) && (_stepperRA->isRunning() || _stepperDEC->isRunning()))
    {
        _manual.ra.request();
        _manual.dec.request();
        waitUntilStopped(ALL_DIRECTIONS);
    }
    clearStatusFlag(STATUS_SLEWING_MANUAL);
    _manual.positionalMove();
}

// ---- Gear backlash (core/Backlash, the Motors rows rabl/decbl/azbl/altbl) ----

namespace
{
long takeMotorSteps(AccelStepper *stepper, long &seen)
{
    const long n = static_cast<CountingStepper *>(stepper)->motorSteps();
    const long d = n - seen;
    seen         = n;
    return d;
}

// d steps at the fine microstepping (RA tracking, DEC guiding) in whole slew microsteps; the rest waits in rem.
long fineToSlew(long d, long &rem, long slew, long fine)
{
    rem += d * slew;
    const long w = rem / fine;
    rem -= w * fine;
    return w;
}
}  // namespace

int8_t Mount::backlashMotor(const AccelStepper *stepper) const
{
    if (stepper == _stepperRA)
    {
        return 0;
    }
    if (stepper == _stepperDEC)
    {
        return 1;
    }
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (stepper == _stepperAZ)
    {
        return 2;
    }
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (stepper == _stepperALT)
    {
        return 3;
    }
    #endif
    return -1;
}

// A motor standing still gets its take-up steps off its counter (its target goes with it).
void Mount::backlashSettle(AccelStepper *stepper, uint8_t m)
{
    if (stepper->isRunning())
    {
        return;
    }
    const long d = _backlash[m].settle();
    if (d != 0)
    {
        stepper->setCurrentPosition(stepper->currentPosition() - d);
    }
}

// Every loop() pass and before each positional move: books the steps each motor took since the last call (RA tracking
// and DEC guide microsteps scaled to slew microsteps; guide steps never reach the DEC position, so they move the slack
// only), then settles every motor that stands still.
void Mount::backlashObserve()
{
    _backlash[0].observe(takeMotorSteps(_stepperRA, _blSeen[0]), true);
    _backlash[0].observe(fineToSlew(takeMotorSteps(_stepperTRK, _blSeen[1]), _blRem[0], RA_SLEW_MICROSTEPPING, RA_TRACKING_MICROSTEPPING),
                         true);
    _backlash[1].observe(takeMotorSteps(_stepperDEC, _blSeen[2]), true);
    _backlash[1].observe(fineToSlew(takeMotorSteps(_stepperGUIDE, _blSeen[3]), _blRem[1], DEC_SLEW_MICROSTEPPING, DEC_GUIDE_MICROSTEPPING),
                         _fine[1]);  // a fine DEC move is folded into the position; guide pulses never are
    backlashSettle(_stepperRA, 0);
    backlashSettle(_stepperDEC, 1);
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _backlash[2].observe(takeMotorSteps(_stepperAZ, _blSeen[4]), true);
    backlashSettle(_stepperAZ, 2);
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _backlash[3].observe(takeMotorSteps(_stepperALT, _blSeen[5]), true);
    backlashSettle(_stepperALT, 3);
    #endif
}

// The stepper target for a positional move of motor m to `target`: past it by the take-up the move crosses.
long Mount::backlashAim(uint8_t m, AccelStepper *stepper, long target)
{
    backlashObserve();
    return _backlash[m].aim(stepper->currentPosition(), target);
}

// Arrival, tracking about to start, RA ended against the tracking direction (a GoTo or jog the other way): RA takes up
// its slack first at slew speed (uncounted, settled when it stops), so tracking turns the axis from its first step
// instead of idling through the slack for minutes. loop() runs the arrival again once it stops. Not while tracking runs
// (a DEC-only move): the RA driver is in tracking microsteps then and the slack is already on the tracking side.
bool Mount::raTakeUpBeforeTracking()
{
    if (isParking() || _slewingToPark || _suppressTrackingOnArrival || isFindingHome() || isSlewingTRK())
    {
        return false;
    }
    backlashObserve();
    const int8_t dir = _trackingSpeed < 0 ? -1 : 1;
    const long n     = _backlash[0].need(dir);
    if (n == 0)
    {
        return false;
    }
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
    #endif
    _stepperRA->moveTo(_stepperRA->currentPosition() + dir * n);
    setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET);
    return true;
}

bool Mount::manualSpeedAccepted()
{
    const bool axesRunning = _stepperRA->isRunning() || _stepperDEC->isRunning();
    return _manual.accepts(core::ManualSlewGate::busy(_mountStatus & STATUS_SLEWING_TO_TARGET,
                                                      isParking() || _parkPending,
                                                      isFindingHome(),
                                                      axesRunning,
                                                      _mountStatus & STATUS_SLEWING_MANUAL));
}

// From interruptLoop() (the step ISR) while a STOP is pending in manual slew mode: lower the axis speed by the axis
// acceleration; at the end the axis stands still with target = position, so isRunning() is false and loop() takes over
// (it clears the manual flags and restores tracking as after any slew).
void Mount::stepManualRamp(AccelStepper *stepper, core::ManualSlewRamp &ramp, float accel)
{
    if (!ramp.active())
    {
        return;
    }
    const float v = ramp.advance(stepper->speed(), accel, micros());
    if (v == 0.0f)
    {
        stepper->setCurrentPosition(stepper->currentPosition());
    }
    else
    {
        stepper->setSpeed(v);
    }
}
#endif

/////////////////////////////////
//
// interruptLoop()
//
// This function is only called on run in an ISR. It needs to be fast and do little work.
/////////////////////////////////
#if defined(ESP32) || !defined(NEW_STEPPER_LIB)
void Mount::interruptLoop()
{
    // Only process guide pulses if we are tracking.
    if ((_mountStatus & STATUS_GUIDE_PULSE) && (_mountStatus & STATUS_TRACKING))
    {
        _stepperTRK->runSpeed();
        if (_mountStatus & STATUS_GUIDE_PULSE_DEC)
        {
            _stepperGUIDE->runSpeed();
        }
        return;
    }

    if (_mountStatus & STATUS_TRACKING)
    {
        _stepperTRK->runSpeed();
    }

    if (_mountStatus & STATUS_SLEWING)
    {
        if (_mountStatus & STATUS_SLEWING_MANUAL)
        {
#if OAC_STM32
            stepManualRamp(_stepperRA, _manual.ra, static_cast<float>(_maxRAAcceleration));
            stepManualRamp(_stepperDEC, _manual.dec, static_cast<float>(_maxDECAcceleration));
#endif
            _stepperDEC->runSpeed();
            _stepperRA->runSpeed();
        }
        else
        {
            _stepperDEC->run();
            _stepperRA->run();
        }
    }
    else if (!(_mountStatus & STATUS_TRACKING) && (_stepperTRK->isRunning()))
    {
        // If we are not tracking, but the tracking stepper is running, we need to let it move.
        // This can happen when we need to compensate for a slew (during which the tracker is
        // stopped). After the slew, the tracker is advanced by the distance it would have
        // travelled during the slew if it had been tracking.
        // That compensation uses goto mode (using runToNewPosition()), so we need to use run(),
        // since runSpeed() only advances the stepper when it is in constant speed mode.
        _stepperTRK->run();
    }
#if OAC_STM32
    // Fine moves (Mount::moveFine): RA on TRK with tracking off (without STATUS_SLEWING the branch above runs it), DEC on GUIDE.
    if (_fine[0] && (_mountStatus & STATUS_SLEWING) && !(_mountStatus & STATUS_TRACKING))
    {
        _stepperTRK->run();
    }
    if (_fine[1])
    {
        _stepperGUIDE->run();
    }
#endif

    if (_mountStatus & STATUS_FINDING_HOME)
    {
    #if USE_HALL_SENSOR_RA_AUTOHOME == 1
        _stepperRA->run();
        if (_raHoming != nullptr)
        {
            _raHoming->processHomingProgress();
        }
    #endif
    #if USE_HALL_SENSOR_DEC_AUTOHOME == 1
        _stepperDEC->run();
        if (_decHoming != nullptr)
        {
            _decHoming->processHomingProgress();
        }
    #endif
    }

    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepperAZ->run();
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    _stepperALT->run();
    #endif

    #if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    if (_focuserMode == FOCUS_TO_TARGET)
    {
        _stepperFocus->run();
    }
    else if (_focuserMode == FOCUS_CONTINUOUS)
    {
        _stepperFocus->runSpeed();
    }
    #endif

    #if (USE_RA_END_SWITCH == 1)
    _raEndSwitch->processEndSwitchState();
    #endif

    #if (USE_DEC_END_SWITCH == 1)
    _decEndSwitch->processEndSwitchState();
    #endif
}
#endif

/////////////////////////////////
//
// loop
//
// Process any stepper changes.
/////////////////////////////////
void Mount::loop()
{
    bool raStillRunning  = false;
    bool decStillRunning = false;

    unsigned long now = millis();

#if OAC_STM32
    backlashObserve();  // first: a motor that stopped gets its counter true before anything reads it
    fineFold();         // then a fine move that ended goes into the RA/DEC counter
#endif
#if MOUNT_DRIVER_CHECK
    driverCheckLoop();  // before the guiding early return below
    loadCheckLoop();
    const bool checkHolds = _loadCheck.running();  // its legs are one move: no arrival (tracking back on) between them
#else
    const bool checkHolds = false;
#endif

    if (_parkPending && !_stepperRA->isRunning() && !_stepperDEC->isRunning() && !FINE_RUNNING(0) && !FINE_RUNNING(1))
    {
        _parkPending = false;
        startSlewingToHome();
        setStatusFlag(STATUS_PARKING);
    }

#if (DEBUG_LEVEL & DEBUG_MOUNT) && (DEBUG_LEVEL & DEBUG_VERBOSE)
    if (now - _lastMountPrint > 2000)
    {
        LOG(DEBUG_MOUNT, "[MOUNT]: Status -> %s", getStatusString().c_str());
        _lastMountPrint = now;
    }
#endif

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) || (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    bool oneIsRunning = false;
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    oneIsRunning |= _stepperAZ->isRunning();
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    oneIsRunning |= _stepperALT->isRunning();
    #endif

    if (!oneIsRunning && _azAltWasRunning)
    {
        // One of the motors was running last time through the loop, but not anymore, so shutdown the outputs.
        disableAzAltMotors();
        _azAltWasRunning = false;
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
        EEPROMStore::storeAZPosition(_stepperAZ->currentPosition());
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
        EEPROMStore::storeALTPosition(_stepperALT->currentPosition());
    #endif
    }

    oneIsRunning = false;
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    oneIsRunning |= _stepperAZ->isRunning();
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    oneIsRunning |= _stepperALT->isRunning();
    #endif

    if (oneIsRunning)
    {
        _azAltWasRunning = true;
    }
#endif

#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    // LOG(DEBUG_MOUNT, "[MOUNT]: Focuser running:  %d", _stepperFocus->isRunning());

    if (_stepperFocus->isRunning())
    {
        LOG(DEBUG_FOCUS, "[MOUNT]: Loop: Focuser running at speed %f", _stepperFocus->speed());
        _focuserWasRunning = true;
    }
    else if (_focuserWasRunning)
    {
        LOG(DEBUG_FOCUS, "[MOUNT]: Loop: Focuser is stopped, but was running ");
        // If focuser was running last time through the loop, but not this time, it has
        // either been stopped, or reached the target.
        _focuserMode       = FOCUS_IDLE;
        _focuserWasRunning = false;
        LOG(DEBUG_FOCUS, "[MOUNT]: Loop: Focuser is stopped, but was running, disabling");
        disableFocusMotor();
    }

#endif

    if (isGuiding())
    {
        now                 = millis();
        bool stopRaGuiding  = (now > _guideRaEndTime) && (_mountStatus & STATUS_GUIDE_PULSE_RA);
        bool stopDecGuiding = (now > _guideDecEndTime) && (_mountStatus & STATUS_GUIDE_PULSE_DEC);
        if (stopRaGuiding || stopDecGuiding)
        {
            LOG(DEBUG_GUIDE, "[MOUNT]: Loop: StopGuiding. Now: %l, RA End: %l, DEC End: %l", now, _guideRaEndTime, _guideDecEndTime);
            stopGuiding(stopRaGuiding, stopDecGuiding);
        }
        // Do not update the info display while a pulse is running: a full-frame render blocks
        // loop() for roughly 100ms (1KB over the default 100kHz I2C), which delays the end-time
        // checks above and makes guide pulses overshoot their requested duration. The display
        // is still refreshed at each pulse start (guidePulse) and between pulses (end of loop()).
        return;
    }

    if (_stepperDEC->isRunning() || FINE_RUNNING(1))
    {
        decStillRunning = true;
    }

    if (_stepperRA->isRunning() || FINE_RUNNING(0))
    {
        raStillRunning = true;
    }

    if (raStillRunning || decStillRunning || checkHolds)
    {
        displayStepperPositionThrottled();
    }
    else
    {
        // Check whether we should stop tracking every 5 seconds
        if (now - _lastTRKCheck > 5000)
        {
            checkRALimit();
        }

        //
        // Arrived at target after Slew!
        //
        clearStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET | STATUS_SLEWING_MANUAL);

        if (_stepperWasRunning)
        {
#if OAC_STM32
            backlashObserve();  // a fine move that stopped since the fold at the top of this pass: booked before the
            fineFold();         // arrival moves TRK (take-up, tracking catch-up)
            for (uint8_t a = 0; a < 2; ++a)
            {
                if (_angleSpeed[a] > 0.0f)  // an :XCM at slew microsteps changed the max speed: back to what it was
                {
                    (a == 0 ? _stepperRA : _stepperDEC)->setMaxSpeed(_angleSpeed[a]);
                    _angleSpeed[a] = 0.0f;
                }
            }
            if (raTakeUpBeforeTracking())
            {
                return;  // the arrival runs once RA has taken up its slack
            }
#endif
            LOG(DEBUG_MOUNT | DEBUG_STEPPERS,
                "[MOUNT]: Loop: Reached target. RA:%l, DEC:%l",
                _stepperRA->currentPosition(),
                _stepperDEC->currentPosition());
            // Mount is at Target!
            // If we we're parking, we just reached home. Clear the flag, reset the motors and stop tracking.
            if (isParking())
            {
                stopSlewing(TRACKING);
                // If we're on the second part of the slew to parking, don't set home here
                if (!_slewingToPark)
                {
                    bool saveHomeSlew = _slewingToHome;
                    LOG(DEBUG_MOUNT | DEBUG_STEPPERS,
                        "[MOUNT]: Loop:   Was Parking, not slewing to park so stop tracking and set home. SlewToHome: %d",
                        _slewingToHome);
                    setHome(false);
                    _slewingToHome = saveHomeSlew;
                }
                else
                {
                    LOG(DEBUG_MOUNT | DEBUG_STEPPERS,
                        "[MOUNT]: Loop:   Was Parking and slewing to Park, stop tracking. SlewToHome: %d",
                        _slewingToHome);
                }
                LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Slew2Park:%d, Slew2Home:%d", _slewingToPark, _slewingToHome);
            }

            _currentRAStepperPosition = _stepperRA->currentPosition();
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            if (!isFindingHome())  // When finding home, we never want to switch back to tracking until homing is finished.
            {
                LOG(DEBUG_STEPPERS, "[STEPPERS]: Loop: Arrived. RA driver setMicrosteps(%d)", RA_TRACKING_MICROSTEPPING);
                _driverRA->microsteps(RA_TRACKING_MICROSTEPPING == 1 ? 0 : RA_TRACKING_MICROSTEPPING);
            }
#endif
#if OAC_STM32
            const bool stayIdle = _suppressTrackingOnArrival;  // STOP, jog from standstill, UI/:hP go home: no tracking, no catch-up
            _stepRun            = false;
#else
            const bool stayIdle = false;
#endif
            if (!isParking())
            {
                LOG(DEBUG_STEPPERS, "[STEPPERS]: Loop: Not parking");
                if (stayIdle)
                {
                    _compensateForTrackerOff = false;  // idle: no catch-up move (it would block loop() and move RA past the markers)
                }
                else if (_compensateForTrackerOff)
                {
                    now                             = millis();
                    unsigned long elapsed           = now - _trackerStoppedAt;
                    unsigned long compensationSteps = _trackingSpeed * elapsed / 1000.0f;
                    LOG(DEBUG_STEPPERS,
                        "[STEPPERS]: loop: Arrived at %lms. Tracking was off for %lms (%l steps), compensating.",
                        now,
                        elapsed,
                        compensationSteps);
                    _stepperTRK->runToNewPosition(_stepperTRK->currentPosition() + compensationSteps);

                    LOG(DEBUG_STEPPERS, "[STEPPERS]: loop: compensation complete.");
                    _compensateForTrackerOff = false;
                }

                if (_suppressTrackingOnArrival)
                {
                    _suppressTrackingOnArrival = false;  // STOP or a jog from standstill: stay idle
                }
                else if (!isFindingHome())  // If we're homing, RA must stay in Slew configuration
                {
                    LOG(DEBUG_STEPPERS, "[STEPPERS]: Loop: Not finding home, so start tracking");
                    startSlewing(TRACKING);
                }
#if OAC_STM32
                _manual.resumed();  // what a manual slew stopped is settled: back on, or kept off by STOP
#endif
            }

// Reset DEC to guide microstepping so that guiding is always ready and no switch is neccessary on guide pulses.
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            LOG(DEBUG_STEPPERS, "[STEPPERS]: Loop: Arrived. DEC driver setMicrosteps(%d)", DEC_GUIDE_MICROSTEPPING);
            _driverDEC->microsteps(DEC_GUIDE_MICROSTEPPING == 1 ? 0 : DEC_GUIDE_MICROSTEPPING);
#endif

            if (_correctForBacklash)
            {
                LOG(DEBUG_MOUNT | DEBUG_STEPPERS,
                    "[MOUNT]: Loop:   Reached target at %d. Compensating for backlash by %d",
                    (int) _currentRAStepperPosition,
                    _backlashCorrectionSteps);
                _currentRAStepperPosition += _backlashCorrectionSteps;
                _stepperRA->runToNewPosition(_currentRAStepperPosition);
                _correctForBacklash = false;
                LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Backlash correction done. Pos: %d", _currentRAStepperPosition);
            }
            else
            {
                LOG(DEBUG_MOUNT | DEBUG_STEPPERS,
                    "[MOUNT]: Loop:   Reached target at %d, no backlash compensation needed",
                    _currentRAStepperPosition);
            }

            LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Slew2Park:%d, Slew2Home:%d", _slewingToPark, _slewingToHome);
            if (_slewingToHome)
            {
                LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Was Slewing home...");
                _targetRA = currentRA();
                if (isParking())
                {
// Set DEC to Slew microstepping since it is set to guiding.
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
                    LOG(DEBUG_STEPPERS, "[STEPPERS]: Loop: Parking. DEC driver setMicrosteps(%d)", DEC_SLEW_MICROSTEPPING);
                    _driverDEC->microsteps(DEC_SLEW_MICROSTEPPING == 1 ? 0 : DEC_SLEW_MICROSTEPPING);
#endif
                    LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Was parking, so no tracking. Proceeding to park position...");
                    clearStatusFlag(STATUS_PARKING);
                    _slewingToPark = true;
                    _stepperRA->moveTo(BACKLASH_AIM(0, _stepperRA, -getHomingOffset(StepperAxis::RA_STEPS)));
                    _stepperDEC->moveTo(BACKLASH_AIM(1, _stepperDEC, -getHomingOffset(StepperAxis::DEC_STEPS)));
                    _totalDECMove = 1.0f * _stepperDEC->distanceToGo();
                    _totalRAMove  = 1.0f * _stepperRA->distanceToGo();
                    LOG(DEBUG_MOUNT | DEBUG_STEPPERS,
                        "[MOUNT]: Loop:   Park Position is R:%l  D:%l, TotalMove is R:%f, D:%f",
                        -getHomingOffset(StepperAxis::RA_STEPS),
                        -getHomingOffset(StepperAxis::DEC_STEPS),
                        _totalRAMove,
                        _totalDECMove);
                    if ((_stepperDEC->distanceToGo() != 0) || (_stepperRA->distanceToGo() != 0))
                    {
                        LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Distance to Parking is non-zero, slewing to park position...");
                        setStatusFlag(STATUS_PARKING_POS | STATUS_SLEWING);
                    }
                    else
                    {
                        LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Already at Parking pos, so done.");
                        noInterrupts();
                        setStatus(STATUS_PARKED);
                        interrupts();
                    }
                }
                else
                {
                    if (stayIdle)
                    {
                        LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Slewed home, staying idle.");
                    }
                    else
                    {
                        LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Slewed home, not parking, so restart tracking.");
                        startSlewing(TRACKING);
                    }
                }
                _slewingToHome = false;
// Reset DEC to guide microstepping so that guiding is always ready and no switch is neccessary on guide pulses.
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
                LOG(DEBUG_STEPPERS, "[STEPPERS]: Loop: Arrived at park. DEC driver setMicrosteps(%d)", DEC_GUIDE_MICROSTEPPING);
                _driverDEC->microsteps(DEC_GUIDE_MICROSTEPPING == 1 ? 0 : DEC_GUIDE_MICROSTEPPING);
#endif
            }
            else if (_slewingToPark)
            {
                LOG(DEBUG_MOUNT | DEBUG_STEPPERS, "[MOUNT]: Loop:   Arrived at park position...");
                noInterrupts();
                setStatus(STATUS_PARKED);
                interrupts();
                _slewingToPark = false;
            }
            _totalDECMove = _totalRAMove = 0;

            // Make sure we do one last update when the steppers have stopped.
            displayStepperPosition();
        }
    }

#if (USE_HALL_SENSOR_RA_AUTOHOME == 1) || (USE_HALL_SENSOR_DEC_AUTOHOME == 1)
    if (_mountStatus & STATUS_FINDING_HOME)
    {
        processHomingProgress();
    }
#endif

#if (USE_RA_END_SWITCH == 1)
    _raEndSwitch->processEndSwitchState();
    _raEndSwitch->checkSwitchState();
#endif

#if (USE_DEC_END_SWITCH == 1)
    _decEndSwitch->processEndSwitchState();
    _decEndSwitch->checkSwitchState();
#endif

    _stepperWasRunning = raStillRunning || decStillRunning || checkHolds;
#if INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE
    updateInfoDisplay();
#endif
}

#if (INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE)
void Mount::setupInfoDisplay()
{
    #if (INFO_DISPLAY_TYPE == INFO_DISPLAY_TYPE_I2C_SSD1306_128x64)
    LOG(DEBUG_DISPLAY, "[DISPLAY]: Create SSD1306 OLED class...");
    infoDisplay = new SDD1306OLED128x64(INFO_DISPLAY_I2C_ADDRESS, INFO_DISPLAY_I2C_SDA_PIN, INFO_DISPLAY_I2C_SCL_PIN);
    LOG(DEBUG_ANY, "[SYSTEM]: SSD1306 OLED created... initializing");
    infoDisplay->init();
    infoDisplay->setConsoleMode(true);
    LOG(DEBUG_DISPLAY, "[DISPLAY]: Created and initialized SSD1306 OLED class...");
    #endif
}

void Mount::updateInfoDisplay()
{
    #if (INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE)
    // If we update this display too often while slewing, the serial port is unable to process commands fast enough. Which makes the driver
    // timeout, causing ASCOM errors.
    // We will update at 30Hz when idle, 5Hz when slewing one axis and skip updates when slewing both.

    int refreshRateHz = 30;
        #if defined(ARDUINO_ARCH_RP2040)
    const bool isSlewingAny = (slewStatus() & (SLEWING_DEC | SLEWING_RA)) != 0;
    refreshRateHz           = isSlewingAny ? 15 : 30;
        #else
    const bool isSlewingRAandDEC = (slewStatus() & (SLEWING_DEC | SLEWING_RA)) == (SLEWING_DEC | SLEWING_RA);
    if (isSlewingRAandDEC)
    {
        return;  // Do not update the display
    }
    else if (isSlewingRAorDEC())
    {
        refreshRateHz = 5;  // Update the display slower
    }
        #endif
    const long now = millis();
    if (now - _lastInfoUpdate > (1000 / refreshRateHz))
    {
        LOG(DEBUG_DISPLAY, "[DISPLAY]: Render state to OLED ...");
        infoDisplay->renderScreen((void *) this);
        LOG(DEBUG_DISPLAY, "[DISPLAY]: Rendered state to OLED ...");
        _lastInfoUpdate = now;
    }
    #endif
}

InfoDisplayRender *Mount::getInfoDisplay()
{
    return infoDisplay;
}

#endif

/////////////////////////////////
//
// bootComplete
//
/////////////////////////////////
void Mount::bootComplete()
{
    _bootComplete = true;
}

/////////////////////////////////
//
// isBootComplete
//
/////////////////////////////////
bool Mount::isBootComplete()
{
    return _bootComplete;
}

/////////////////////////////////
//
// setDecLimitPosition
//
// If limitAngle is 0, no offset is given, so the current position is used.
/////////////////////////////////
void Mount::setDecLimitPosition(bool upper, float limitAngle)
{
    if (upper)
    {
        if (limitAngle == 0)
        {
            _decUpperLimit = _stepperDEC->currentPosition();
            EEPROMStore::storeDECUpperLimit(fabsf(_decUpperLimit / _stepsPerDECDegree));
        }
        else
        {
            _decUpperLimit = (limitAngle * _stepsPerDECDegree);
            EEPROMStore::storeDECUpperLimit(limitAngle);
        }
        LOG(DEBUG_MOUNT, "[MOUNT]: setDecLimitPosition(Upper) to %f: limit DEC: %l -> %l", limitAngle, _decLowerLimit, _decUpperLimit);
    }
    else
    {
        if (limitAngle == 0)
        {
            _decLowerLimit = _stepperDEC->currentPosition();
            EEPROMStore::storeDECLowerLimit(fabsf(_decLowerLimit / _stepsPerDECDegree));
        }
        else
        {
            _decLowerLimit = -(limitAngle * _stepsPerDECDegree);
            EEPROMStore::storeDECLowerLimit(limitAngle);
        }
        LOG(DEBUG_MOUNT, "[MOUNT]: setDecLimitPosition(Lower) to %f: limit DEC: %l -> %l", limitAngle, _decLowerLimit, _decUpperLimit);
    }
}

/////////////////////////////////
//
// clearDecLimitPosition
//
/////////////////////////////////
void Mount::clearDecLimitPosition(bool upper)
{
    if (upper)
    {
        _decUpperLimit = DEC_LIMIT_UP * _stepsPerDECDegree;
        EEPROMStore::storeDECUpperLimit(DEC_LIMIT_UP);
        LOG(DEBUG_MOUNT, "[MOUNT]: clearDecLimitPosition(Upper): limit DEC: %l -> %l", _decLowerLimit, _decUpperLimit);
    }
    else
    {
        _decLowerLimit = -(DEC_LIMIT_DOWN * _stepsPerDECDegree);
        EEPROMStore::storeDECLowerLimit(DEC_LIMIT_DOWN);
        LOG(DEBUG_MOUNT, "[MOUNT]: clearDecLimitPosition(Lower): limit DEC: %l -> %l", _decLowerLimit, _decUpperLimit);
    }
}

/////////////////////////////////
//
// getDecLimitPositions
//
/////////////////////////////////
void Mount::getDecLimitPositions(float &lowerLimit, float &upperLimit)
{
    lowerLimit = -1.0f * _decLowerLimit / _stepsPerDECDegree;
    upperLimit = 1.0f * _decUpperLimit / _stepsPerDECDegree;
    LOG(DEBUG_MOUNT,
        "[MOUNT]: getDecLimitPositions: limit DEC: %l -> %l (%f -> %f)",
        _decLowerLimit,
        _decUpperLimit,
        lowerLimit,
        upperLimit);
}

/////////////////////////////////
//
// setHome
//
/////////////////////////////////
void Mount::setHome(bool clearZeroPos)
{
#if OAC_STM32
    _homeReferencePending = false;  // located: the home reference is final
#endif
    LOG(DEBUG_MOUNT, "[MOUNT]: setHome() called. Stopping steppers");
    bool wasTracking = isSlewingTRK();
    stopSlewing(ALL_DIRECTIONS);
    waitUntilStopped(ALL_DIRECTIONS);
    if (wasTracking)
    {
        LOG(DEBUG_MOUNT, "[MOUNT]: setHome: Tracking was on, so start it again.");
        startSlewing(TRACKING);
    }

    //LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: setHomePre: currentRA is %s", currentRA().ToString());
    //LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: setHomePre: targetRA is %s", targetRA().ToString());
    //LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: setHomePre: zeroPos is %s", _zeroPosRA.ToString());
    _zeroPosRA = clearZeroPos ? DayTime(POLARIS_RA_HOUR, POLARIS_RA_MINUTE, POLARIS_RA_SECOND) : calculateLst();
#if defined(OAM) || defined(OAE)
    #if OAC_STM32
    _zeroPosRA.addHours(core::homeRaOffsetHours(inNorthernHemisphere));  // -6 h in the south (m24, test_south_sim H1)
    #else
    _zeroPosRA.addHours(6);  // shift allcoordinates by 90° for EQ mount movement
    #endif
#endif
    _zeroPosDEC = 0.0f;
#if OAC_STM32
    _pointing.geometryChanged();  // m25
#endif

    BACKLASH_SETTLE();
    _stepperRA->setCurrentPosition(0);
    _stepperDEC->setCurrentPosition(0);
    _stepperTRK->setCurrentPosition(0);
    _stepperGUIDE->setCurrentPosition(0);
#if OAC_STM32
    _fineRem[0] = _fineRem[1] = 0;  // a new zero: no fine rest from before it
#endif

    _targetRA      = currentRA();
    _slewingToHome = false;
    _slewingToPark = false;

    //LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: setHomePost: currentRA is %s", currentRA().ToString());
    //LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: setHomePost: zeroPos is %s", _zeroPosRA.ToString());
    //LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: setHomePost: targetRA is %s", targetRA().ToString());
}

#if OAC_STM32
/////////////////////////////////
//
// setHomeHere / applyPendingHomeReference
//
/////////////////////////////////
bool Mount::setHomeHere()
{
    // Zeroes the step counters (the mechanical home) and the sky reference; moves no motor.
    setHome(false);
    // Without a clock the LST is meaningless: take the sky reference when date and time arrive.
    _homeReferencePending = !(isDateSet() && isTimeSet());
    _homeSet |= 0x03;  // RA and DEC (setup locks)
    return true;
}

bool Mount::setHomeAll()
{
    // Set home here, plus AZ and ALT (zeroed and stored, as upstream does on every stop) and the Focus counter (RAM only).
    setHomeHere();
    setAZALTHome();
    setHomeAxis(3);
    return true;
}

void Mount::setHomeAxis(int axis)
{
    BACKLASH_SETTLE();
    // Zeroes one axis, moves no motor (axis ids as the UI: 0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT). The sky reference is per axis:
    // RA takes its own (pending without a clock, see setHomeHere), DEC's is always 0, so neither touches the other's.
    switch (axis)
    {
        case 0:
        {
            const bool wasTracking = isSlewingTRK();
            stopSlewing(EAST | WEST);
            waitUntilStopped(EAST | WEST);
            if (wasTracking)
            {
                startSlewing(TRACKING);
            }
            _zeroPosRA = calculateLst();
            _zeroPosRA.addHours(core::homeRaOffsetHours(inNorthernHemisphere));  // same as setHome()
            _pointing.geometryChanged();                                         // m25
            _stepperRA->setCurrentPosition(0);
            _stepperTRK->setCurrentPosition(0);
            _fineRem[0]           = 0;
            _targetRA             = currentRA();
            _slewingToHome        = false;
            _slewingToPark        = false;
            _homeReferencePending = !(isDateSet() && isTimeSet());
            break;
        }
        case 1:
            stopSlewing(NORTH | SOUTH);
            waitUntilStopped(NORTH | SOUTH);
            _zeroPosDEC = 0.0f;
            _pointing.geometryChanged();  // m25
            _stepperDEC->setCurrentPosition(0);
            _stepperGUIDE->setCurrentPosition(0);
            _fineRem[1]    = 0;
            _slewingToHome = false;
            _slewingToPark = false;
            break;
        case 2:
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
            _stepperAZ->setCurrentPosition(0);
            EEPROMStore::storeAZPosition(0);
    #endif
            break;
        case 3:
    #if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
            _stepperFocus->setCurrentPosition(0);
    #endif
            break;
        case 4:
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
            _stepperALT->setCurrentPosition(0);
            EEPROMStore::storeALTPosition(0);
    #endif
            break;
        default:
            return;
    }
    _homeSet |= static_cast<uint8_t>(1u << axis);  // setup locks: this axis's home is set since boot
}

void Mount::applyPendingHomeReference()
{
    // Provisional until the mount is located: recomputed on every date, time, UTC offset or longitude change.
    if (!_homeReferencePending || !isDateSet() || !isTimeSet())
    {
        return;
    }
    _zeroPosRA = calculateLst();
    _zeroPosRA.addHours(core::homeRaOffsetHours(inNorthernHemisphere));  // same as setHome()
    _pointing.geometryChanged();                                         // m25
    _targetRA   = currentRA();  // DEC's reference (0) is never pending: a DEC-only home must survive this
}

core::HomeFixOut Mount::homeFromSolve(float raHours, float decDeg, bool apply)
{
    endFineForMove();  // the counters and TRK (tracked hours) hold a fine move only once it is booked
    core::HomeFixIn in;
    in.raSteps              = _stepperRA->currentPosition();
    in.decSteps             = _stepperDEC->currentPosition();
    in.trackedHours         = getTrackedHours();
    in.stepsPerRaDeg        = _stepsPerRADegree;
    in.stepsPerSiderealHour = _stepsPerRADegree * siderealDegreesInHour;
    in.stepsPerDecDeg       = _stepsPerDECDegree;
    // The sky reference the mechanical home has now: setHome()'s LST + homeRaOffsetHours, less what tracking turned since.
    in.zeroRaHours = calculateLst().getTotalHours() - in.trackedHours;
    #if defined(OAM) || defined(OAE)
    in.zeroRaHours += core::homeRaOffsetHours(inNorthernHemisphere);
    #endif
    in.solvedRaHours = raHours;
    in.solvedDecDeg  = decDeg;
    in.north         = inNorthernHemisphere;
    in.tracking      = isSlewingTRK();
    const core::HomeFixOut o = core::homeFix(in);
    if (apply && o.result == core::HomeFixResult::Done)
    {
        BACKLASH_SETTLE();
        _stepperRA->setCurrentPosition(o.raSteps);
        _stepperDEC->setCurrentPosition(o.decSteps);
        _zeroPosRA            = DayTime(o.zeroRaHours);
        _zeroPosDEC           = 0.0f;
        _pointing.geometryChanged();  // m25
        _targetRA             = currentRA();
        _homeReferencePending = false;  // located
    }
    return o;
}

void Mount::rawPosition(float &raHours, float &decDeg, bool &flipped) const
{
    raHours               = currentRAHours();
    const float degreePos = (_stepperDEC->currentPosition() / _stepsPerDECDegree) + _zeroPosDEC;  // as currentDEC()
    flipped               = degreePos < 0;
    decDeg                = inNorthernHemisphere ? 90.0f - fabsf(degreePos) : fabsf(degreePos) - 90.0f;  // Declination.cpp
}

void Mount::skyPosition(DayTime &ra, Declination &dec)
{
    float raHours, decDeg;
    bool flipped;
    rawPosition(raHours, decDeg, flipped);
    if (!_pointing.covers(flipped))
    {
        ra  = currentRA();
        dec = currentDEC();
        return;
    }
    _pointing.reading(calculateLst().getTotalHours(), flipped, raHours, decDeg);
    ra  = DayTime(raHours);
    dec = Declination::fromCelestialSeconds(lroundf(decDeg * 3600.0f));
}

int Mount::pointingTarget(float &raHours, Declination &dec, float limL, float limR) const
{
    float decDeg = core::Declination::axisToCelestialSeconds(dec.getTotalSeconds(), inNorthernHemisphere) / 3600.0f;
    // calculateLst() only reads the clock; it is not const upstream
    const float lst = _pointing.on() ? const_cast<Mount *>(this)->calculateLst().getTotalHours() : 0.0f;
    const int solution
        = _pointing.gotoTarget(lst, _zeroPosRA.getTotalHours() + getTrackedHours(), limL, limR, _raPhysicalLimit, raHours, decDeg);
    if (_pointing.on())
    {
        dec = Declination::fromCelestialSeconds(lroundf(decDeg * 3600.0f));
    }
    return solution;
}

bool Mount::azDriverFailed() const
{
    return _azDriverFailed;
}

bool Mount::altDriverFailed() const
{
    return _altDriverFailed;
}
#endif

/////////////////////////////////
//
// getSpeed
//
// Get the current speed of the stepper. NORTH, WEST, TRACKING
/////////////////////////////////
float Mount::getSpeed(int direction)
{
    if (direction & TRACKING)
    {
        return _trackingSpeed;
    }
    if (direction & (NORTH | SOUTH))
    {
        return _stepperDEC->speed();
    }
    if (direction & (EAST | WEST))
    {
        return _stepperRA->speed();
    }
    return 0;
}

/////////////////////////////////
//
// calculateStepperPositions
//
// This code calculates the stepper locations to move to, given the right ascension and declination
/////////////////////////////////
void Mount::calculateStepperPositions(float raCoord, float decCoord, long &raPos, long &decPos)
{
    DayTime savedRA      = _targetRA;
    Declination savedDec = _targetDEC;
    _targetRA            = DayTime(raCoord);
    _targetDEC           = Declination::FromSeconds(decCoord * 3600.0f);
    calculateRAandDECSteppers(raPos, decPos);
    _targetRA  = savedRA;
    _targetDEC = savedDec;
}

/////////////////////////////////
//
// calculateRAandDECSteppers
//
// This code tells the steppers to what location to move to, given the select right ascension and declination
/////////////////////////////////
void Mount::calculateRAandDECSteppers(long &targetRASteps, long &targetDECSteps, long pSolutions[6]) const
{
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersPre: Current : RA: %s, DEC: %s", currentRA().ToString(), currentDEC().ToString());
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersPre: Target  : RA: %s, DEC: %s", _targetRA.ToString(), _targetDEC.ToString());
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersPre: ZeroRA  : %s", _zeroPosRA.ToString());
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersPre: ZeroDEC : %f", _zeroPosDEC);
    LOG(DEBUG_COORD_CALC,
        "[MOUNT]: CalcSteppersPre: Stepper: RA: %l, DEC: %l, TRK: %l",
        _stepperRA->currentPosition(),
        _stepperDEC->currentPosition(),
        _stepperTRK->currentPosition());
    DayTime raTarget      = _targetRA;
    Declination decTarget = _targetDEC;
#if OAC_STM32
    // No southern swap (m24, test_south_sim H3), clamped to the ring so the side chosen fits whenever one does
    // (core::gotoFlipLimit).
    float const RALimitL = -core::gotoFlipLimit(_raLimitLeft, _raPhysicalLimit);
    float const RALimitR = core::gotoFlipLimit(_raLimitRight, _raPhysicalLimit);
    // m25: the pointing model's raw target on the side the GoTo takes (test_pointing_state). Every step below comes from
    // it, so startSlewingToTarget's ring guard checks the corrected steps; _targetRA/_targetDEC stay the client's sky
    // target. RA as a float shift (DayTime holds whole seconds), DEC as the raw target; the side drives the chain below.
    float rawRAHours       = _targetRA.getTotalHours();
    const int solution     = pointingTarget(rawRAHours, decTarget, RALimitL, RALimitR);
    const float pointingRA = core::wrapHours12(rawRAHours - _targetRA.getTotalHours());
#endif

    // Calculate how far from the home position this new target is.
    raTarget.subtractTime(_zeroPosRA);
    LOG(DEBUG_COORD_CALC,
        "[MOUNT]: CalcSteppersIn: Adjust RA by ZeroPosRA. New Target RA: %s, DEC: %s",
        raTarget.ToString(),
        _targetDEC.ToString());

    // Where do we want to move RA to?
    float moveRA = raTarget.getTotalHours();
#if OAC_STM32
    moveRA += pointingRA;
#endif
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: moveRA (target) is %f", moveRA);

    // Total hours of tracking-to-date
    float trackedHours = getTrackedHours();
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: Tracked time is %l steps (%f h).", _stepperTRK->currentPosition(), trackedHours);

    // The current RA of the home position, taking tracking-to-date into account
    float homeRA = _zeroPosRA.getTotalHours() + trackedHours;
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: homeRA adjusted by elasped tracking actually represents %f h", homeRA);

    // Delta between target RA and home position with a normalized range of -12 hr to 12 hr
    float homeTargetDeltaRA = _targetRA.getTotalHours() - homeRA;
#if OAC_STM32
    homeTargetDeltaRA += pointingRA;
#endif
    LOG(DEBUG_COORD_CALC,
        "[MOUNT]: CalcSteppersIn: Delta of home to targetRA (%f) is %f (will use to check limits) ",
        _targetRA.getTotalHours(),
        homeTargetDeltaRA);
    while (homeTargetDeltaRA > 12)
    {
        homeTargetDeltaRA = homeTargetDeltaRA - 24;
    }
    while (homeTargetDeltaRA < -12)
    {
        homeTargetDeltaRA = homeTargetDeltaRA + 24;
    }

    // Map [0 to 24] range to [-12 to +12] range
    while (moveRA > 12)
    {
        moveRA = moveRA - 24;
        LOG(DEBUG_COORD_CALC,
            "[MOUNT]: CalcSteppersIn: moveRA>12 so -24. New Target RA: %s, DEC: %s",
            DayTime(moveRA).ToString(),
            _targetDEC.ToString());
    }
#if OAC_STM32
    moveRA = core::gotoMoveRaHours(moveRA, homeTargetDeltaRA, trackedHours);  // wrapped as the flip test's delta
#endif

    // How many u-steps moves the RA ring one sidereal hour along when slewing. One sidereal hour moves just shy of 15 degrees
    float stepsPerSiderealHour = _stepsPerRADegree * siderealDegreesInHour;  // u-steps/deg * deg/hr = u-steps/hr

    // Where do we want to move DEC to?
    float moveDEC = decTarget.getTotalDegrees();
    if (!inNorthernHemisphere)
    {
        LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: moveDEC inverted for southern Hemisphere => %f", moveDEC);
        moveDEC = -moveDEC;
    }

    LOG(DEBUG_COORD_CALC,
        "[MOUNT]: CalcSteppersIn: Target hrs pos RA: Delta:%f (moveRA: %f), DEC: %s (moveDEC: %f)",
        homeTargetDeltaRA,
        moveRA,
        decTarget.ToString(),
        moveDEC);

    /*
  * Current RA wheel has a rotation limit of around 7 hours in each direction from home position.
  * Since tracking does not trigger the meridian flip, we try to extend the possible tracking time 
  * without reaching the RA ring end by executing the meridian flip before slewing to the target.
  * For this flip the RA and DEC rings have to be flipped by 180° (which is 12 RA hours). Based
  * on the physical RA ring limits, this means that the flip can only be executed during +/-[5h to 7h]
  * sections around the home position of RA. The tracking time will still be limited to around 2h in
  * worst case if the target is located right before the 5h mark during slewing. 
  */
#if !OAC_STM32
    float const RALimitL = inNorthernHemisphere ? -_raLimitLeft : -_raLimitRight;
    float const RALimitR = inNorthernHemisphere ? _raLimitRight : _raLimitLeft;
#endif
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: Limits are : %f to %f", RALimitL, RALimitR);

    if (pSolutions != nullptr)
    {
        pSolutions[0] = long(-moveRA) * stepsPerSiderealHour;
        pSolutions[1] = long(moveDEC) * _stepsPerDECDegree;
        pSolutions[2] = long(-(moveRA - 12.0f)) * stepsPerSiderealHour;
        pSolutions[3] = long(-moveDEC) * _stepsPerDECDegree;
        pSolutions[4] = long(-(moveRA + 12.0f)) * stepsPerSiderealHour;
        pSolutions[5] = long(-moveDEC) * _stepsPerDECDegree;
    }

    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: Solution 1: %f, %f", -moveRA, moveDEC);
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: Solution 2: %f, %f", -(moveRA - 12.0f), -moveDEC);
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: Solution 3: %f, %f", -(moveRA + 12.0f), -moveDEC);

    // If we reach the limit in the positive direction ...
#if OAC_STM32
    if (solution == 1)  // the same test without a model (core::gotoSolution); with one, the side pointingTarget picked
#else
    if (homeTargetDeltaRA > RALimitR)
#endif
    {
        LOG(DEBUG_COORD_CALC,
            "[MOUNT]: CalcSteppersIn: Using Solution 2, since hometargetDeltaRA %f (RA:%f) is past max limit %f, inverting both axes",
            homeTargetDeltaRA,
            moveRA,
            RALimitR);

        // ... turn both RA and DEC axis around
        moveRA -= 12.0f;
        moveDEC = -moveDEC;
        LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: Adjusted Target. RA: %f, DEC: %f", moveRA, moveDEC);
    }
    // If we reach the limit in the negative direction...
#if OAC_STM32
    else if (solution == 2)
#else
    else if (homeTargetDeltaRA < RALimitL)
#endif
    {
        LOG(DEBUG_COORD_CALC,
            "[MOUNT]: CalcSteppersIn: Using solution 3 since homeTargetDeltaRA %f (RA:%f) is past min limit: %f, inverting both axes",
            homeTargetDeltaRA,
            moveRA,
            RALimitL);
        // ... turn both RA and DEC axis around

        moveRA += 12.0f;
        moveDEC = -moveDEC;
        LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: Adjusted Target. RA: %f, DEC: %f", moveRA, moveDEC);
    }
    else
    {
        LOG(DEBUG_COORD_CALC,
            "[MOUNT]: CalcSteppersIn: Using solution 1 since targetRA %f is in range. RA: %f, DEC: %f",
            homeTargetDeltaRA,
            moveRA,
            moveDEC);
    }

    // zeroPosDEC will be zero unless one or more Sync commands have moved it, in which case it is the
    // accumulated offset from zero (home) in degrees.
    moveDEC -= _zeroPosDEC;
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersIn: adjusted DEC by _zeroPosDEC: %f => DEC: %f", _zeroPosDEC, moveDEC);

    targetRASteps  = -moveRA * stepsPerSiderealHour;
    targetDECSteps = moveDEC * _stepsPerDECDegree;
    LOG(DEBUG_COORD_CALC, "[MOUNT]: CalcSteppersPost: ResultTarget Steps RA: %l, DEC: %l", targetRASteps, targetDECSteps);
}

/////////////////////////////////
//
// moveSteppersTo
//
/////////////////////////////////
void Mount::moveSteppersTo(float targetRASteps, float targetDECSteps, StepperAxis direction)
{  // Units are u-steps (in slew mode)
    // Show time: tell the steppers where to go!
    _correctForBacklash = false;
    LOG(DEBUG_STEPPERS, "[STEPPERS]: MoveSteppersTo: RA  From: %l  To: %f", _stepperRA->currentPosition(), targetRASteps);
    LOG(DEBUG_STEPPERS, "[STEPPERS]: MoveSteppersTo: DEC From: %l  To: %f", _stepperDEC->currentPosition(), targetDECSteps);

    if ((direction == RA_AND_DEC_STEPS) || (direction == RA_STEPS))
    {
#if !OAC_STM32  // Motus takes up every axis' backlash itself (core/Backlash)
        if ((_backlashCorrectionSteps != 0) && ((_stepperRA->currentPosition() - targetRASteps) > 0))
        {
            LOG(DEBUG_STEPPERS, "[STEPPERS]: MoveSteppersTo: Needs backlash correction of %d!", _backlashCorrectionSteps);
            targetRASteps -= _backlashCorrectionSteps;
            _correctForBacklash = true;
        }
#endif

        _stepperRA->moveTo(BACKLASH_AIM(0, _stepperRA, static_cast<long>(targetRASteps)));
    }

    if ((direction == RA_AND_DEC_STEPS) || (direction == DEC_STEPS))
    {
        if (_decUpperLimit != 0)
        {
#if DEBUG_LEVEL != 0
            if (targetDECSteps > (float) _decUpperLimit)
            {
                LOG(DEBUG_STEPPERS, "[STEPPERS]: MoveSteppersTo: DEC Upper Limit enforced. To: %l", _decUpperLimit);
            }
#endif
            targetDECSteps = min(targetDECSteps, (float) _decUpperLimit);
        }

        if (_decLowerLimit != 0)
        {
#if DEBUG_LEVEL != 0
            if (targetDECSteps < (float) _decLowerLimit)
            {
                LOG(DEBUG_STEPPERS, "[STEPPERS]: MoveSteppersTo: DEC Lower Limit enforced. To: %l", _decLowerLimit);
            }
#endif
            targetDECSteps = max(targetDECSteps, (float) _decLowerLimit);
        }

        _stepperDEC->moveTo(BACKLASH_AIM(1, _stepperDEC, static_cast<long>(targetDECSteps)));  // after the limits: take-up moves no axis
    }
}

/////////////////////////////////
//
// moveStepperBy
//
/////////////////////////////////
void Mount::moveStepperBy(StepperAxis direction, long steps)
{
#if OAC_STM32
    if (direction == RA_STEPS || direction == DEC_STEPS)
    {
        _homeReferencePending = false;  // located: the home reference is final (AZ, ALT, Focus do not move the sky)
        endManualForMove(direction == RA_STEPS ? 1 : 2);  // a fine move of the other axis goes on (its own driver)
    }
#endif
    LOG(DEBUG_STEPPERS, "[STEPPERS]: moveStepperBy: %l", steps);

    switch (direction)
    {
        case RA_AND_DEC_STEPS:
            LOG(DEBUG_STEPPERS, "[STEPPERS]: moveStepperBy: MoveStepperBy does not support multiple axes.");
            break;

        case RA_STEPS:
#if OAC_STM32
            // Tracking before the move (or stopped by an earlier step move still running): resume on arrival. Idle: stay idle.
            _suppressTrackingOnArrival = !moveResumesTracking();
            _stepRun                   = core::ManualSlewGate::stepRunStarts(isSlewingRAorDEC(), _stepRun);
#endif
            if (steps != 0)
            {
                // Only stop tracking if we're actually tracking and going to slew somewhere else, otherwise the
                // mount::loop() code won't detect the end of the slewing operation...
                if (isSlewingTRK())
                {
                    LOG(DEBUG_STEPPERS, "[STEPPERS]: moveStepperBy: Stop tracking (NEMA steppers)");
                    stopSlewing(TRACKING);
                    _trackerStoppedAt        = millis();
                    _compensateForTrackerOff = true;
                    LOG(DEBUG_STEPPERS, "[STEPPERS]: moveStepperBy: TRK stopped at %lms", _trackerStoppedAt);
                }
            }

// set Slew microsteps for TMC2209 UART once the TRK stepper has stopped
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
            LOG(DEBUG_STEPPERS, "[STEPPERS]: moveStepperBy: Switching RA driver to microsteps(%d)", RA_SLEW_MICROSTEPPING);
            _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
#endif
            setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET);
#if !OAC_STM32
            _suppressTrackingOnArrival = false;
#endif
            _stepperWasRunning         = true;
#if OAC_STM32
            moveSteppersTo(stepMoveBase(_stepperRA) + steps, 0, direction);
#else
            moveSteppersTo(_stepperRA->currentPosition() + steps, 0, direction);
#endif
            _totalRAMove = 1.0f * _stepperRA->distanceToGo();
            break;

        case DEC_STEPS:
            {
                setStatusFlag(STATUS_SLEWING | STATUS_SLEWING_TO_TARGET);
#if OAC_STM32
                _suppressTrackingOnArrival = !moveResumesTracking();
                _stepRun                   = core::ManualSlewGate::stepRunStarts(isSlewingRAorDEC(), _stepRun);
#else
                _suppressTrackingOnArrival = false;
#endif
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
                // Since normal state for DEC is guide microstepping, switch to slew microstepping here.
                LOG(DEBUG_STEPPERS, "[STEPPERS]: moveStepperBy: Switching DEC driver to microsteps(%d)", DEC_SLEW_MICROSTEPPING);
                _driverDEC->microsteps(DEC_SLEW_MICROSTEPPING == 1 ? 0 : DEC_SLEW_MICROSTEPPING);
#endif
                _stepperWasRunning = true;
#if OAC_STM32
                moveSteppersTo(0, stepMoveBase(_stepperDEC) + steps, direction);
#else
                moveSteppersTo(0, _stepperDEC->currentPosition() + steps, direction);
#endif
                _totalDECMove = 1.0f * _stepperDEC->distanceToGo();
            }
            break;

        case FOCUS_STEPS:
            {
#if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
                focusMoveBy(steps);
#endif
            }
            break;

        case AZIMUTH_STEPS:
            {
#if AZ_STEPPER_TYPE != STEPPER_TYPE_NONE
                if (AZALT_ALLOWED(AZIMUTH_STEPS, stepMoveBase(_stepperAZ), steps) && enableAzMotor())
                {
                    LOG(DEBUG_STEPPERS,
                        "[STEPPERS]: moveStepperBy: AZ from %l to %l",
                        _stepperAZ->currentPosition(),
                        _stepperAZ->currentPosition() + steps);
#if OAC_STM32
                    _holdRun[0] = false;                   // this move takes over from a hold run
                    _stepperAZ->setMaxSpeed(_maxAZSpeed);  // the Motors row speed (moveByAngle sets its rate after this)
                    _stepperAZ->moveTo(backlashAim(2, _stepperAZ, stepMoveBase(_stepperAZ) + steps));
#else
                    _stepperAZ->moveTo(_stepperAZ->currentPosition() + steps);
#endif
                }
#endif
            }
            break;

        case ALTITUDE_STEPS:
            {
#if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
                if (AZALT_ALLOWED(ALTITUDE_STEPS, stepMoveBase(_stepperALT), steps) && enableAltMotor())
                {
                    LOG(DEBUG_STEPPERS,
                        "[STEPPERS]: moveStepperBy: ALT from %l to %l",
                        _stepperALT->currentPosition(),
                        _stepperALT->currentPosition() + steps);
#if OAC_STM32
                    _holdRun[1] = false;
                    _stepperALT->setMaxSpeed(_maxALTSpeed);
                    _stepperALT->moveTo(backlashAim(3, _stepperALT, stepMoveBase(_stepperALT) + steps));
#else
                    _stepperALT->moveTo(_stepperALT->currentPosition() + steps);
#endif
                }
#endif
            }
            break;
    }
}

/////////////////////////////////
//
// moveStepperTo
//
/////////////////////////////////
void Mount::moveStepperTo(StepperAxis axis, long position)
{
    long curPos = getCurrentStepperPosition(axis);
    long delta  = position - curPos;
    moveStepperBy(axis, delta);
}

/////////////////////////////////
//
// getStepperProgress
//
/////////////////////////////////
bool Mount::getStepperProgress(int &raPercentage, int &decPercentage)
{
    bool slewInProgress = true;
    decPercentage       = 100;
    raPercentage        = 100;
    if ((fabsf(_totalDECMove) > 0.001f) && (fabsf(_totalRAMove) > 0.001f))
    {
        // Both axes moving to target
        decPercentage = (int) round(100.0f - 100.0f * _stepperDEC->distanceToGo() / _totalDECMove);
        raPercentage  = (int) round(100.0f - 100.0f * _stepperRA->distanceToGo() / _totalRAMove);
    }
    else if (fabsf(_totalDECMove) > 0.001f)
    {
        // Only DEC moving to target
        decPercentage = (int) round(100.0f - 100.0f * _stepperDEC->distanceToGo() / _totalDECMove);
    }
    else if (fabsf(_totalRAMove) > 0.001f)
    {
        // Only RA is moving to target
        raPercentage = (int) round(100.0f - 100.0f * _stepperRA->distanceToGo() / _totalRAMove);
    }
    else
    {
        // Nothing is slewing
        slewInProgress = false;
    }
    return slewInProgress;
}
/////////////////////////////////
//
// displayStepperPosition
//
/////////////////////////////////
void Mount::displayStepperPosition()
{
#if DISPLAY_TYPE > 0

    String disp;

    if ((fabsf(_totalDECMove) > 0.001f) && (fabsf(_totalRAMove) > 0.001f))
    {
        // Both axes moving to target
        float decDist = 100.0f - 100.0f * _stepperDEC->distanceToGo() / _totalDECMove;
        float raDist  = 100.0f - 100.0f * _stepperRA->distanceToGo() / _totalRAMove;

        sprintf(scratchBuffer, "R %s %d%%", RAString(LCD_STRING | CURRENT_STRING).c_str(), (int) raDist);
        _lcdMenu->setCursor(0, 0);
        _lcdMenu->printMenu(String(scratchBuffer));
        sprintf(scratchBuffer, "D%s %d%%", DECString(LCD_STRING | CURRENT_STRING).c_str(), (int) decDist);
        _lcdMenu->setCursor(0, 1);
        _lcdMenu->printMenu(String(scratchBuffer));
        return;
    }

    if (fabsf(_totalDECMove) > 0.001f)
    {
        // Only DEC moving to target
        float decDist = 100.0f - 100.0f * _stepperDEC->distanceToGo() / _totalDECMove;
        sprintf(scratchBuffer, "D%s %d%%", DECString(LCD_STRING | CURRENT_STRING).c_str(), (int) decDist);
        _lcdMenu->setCursor(0, 1);
        _lcdMenu->printMenu(String(scratchBuffer));
    }
    else if (fabsf(_totalRAMove) > 0.001f)
    {
        // Only RAmoving to target
        float raDist = 100.0f - 100.0f * _stepperRA->distanceToGo() / _totalRAMove;
        sprintf(scratchBuffer, "R %s %d%%", RAString(LCD_STRING | CURRENT_STRING).c_str(), (int) raDist);
        disp = disp + String(scratchBuffer);
        _lcdMenu->setCursor(0, inSerialControl ? 0 : 1);
        _lcdMenu->printMenu(String(scratchBuffer));
    }
    else
    {
        // Nothing moving
    #if SUPPORT_SERIAL_CONTROL == 1
        if (inSerialControl)
        {
            sprintf(scratchBuffer, " RA: %s", RAString(LCD_STRING | CURRENT_STRING).c_str());
            _lcdMenu->setCursor(0, 0);
            _lcdMenu->printMenu(scratchBuffer);
            sprintf(scratchBuffer, "DEC: %s", DECString(LCD_STRING | CURRENT_STRING).c_str());
            _lcdMenu->setCursor(0, 1);
            _lcdMenu->printMenu(scratchBuffer);
        }
        else
        {
            sprintf(scratchBuffer,
                    "R%s D%s",
                    RAString(COMPACT_STRING | CURRENT_STRING).c_str(),
                    DECString(COMPACT_STRING | CURRENT_STRING).c_str());
            _lcdMenu->setCursor(0, 1);
            _lcdMenu->printMenu(scratchBuffer);
        }
    #else
        sprintf(scratchBuffer,
                "R%s D%s",
                RAString(COMPACT_STRING | CURRENT_STRING).c_str(),
                DECString(COMPACT_STRING | CURRENT_STRING).c_str());
        _lcdMenu->setCursor(0, 1);
        _lcdMenu->printMenu(scratchBuffer);
    #endif
    }
#endif
}

/////////////////////////////////
//
// displayStepperPositionThrottled
//
/////////////////////////////////
void Mount::displayStepperPositionThrottled()
{
#if DISPLAY_TYPE > 0
    long elapsed = millis() - _lastDisplayUpdate;
    if (elapsed > DISPLAY_UPDATE_TIME)
    {
        displayStepperPosition();
        _lastDisplayUpdate = millis();
    }
#endif
}

/////////////////////////////////
//
// DECString
//
// Return a string of DEC in the given format. For LCDSTRING, active determines where the cursor is
/////////////////////////////////
String Mount::DECString(byte type, byte active)
{
    Declination dec;
    if ((type & TARGET_STRING) == TARGET_STRING)
    {
        dec = _targetDEC;
    }
    else
    {
#if OAC_STM32
        DayTime ra;
        skyPosition(ra, dec);  // m25: :GX and the old LCD read what :GR/:GD read
#else
        dec = currentDEC();
#endif
    }

    dec.formatString(scratchBuffer, formatStringsDEC[type & FORMAT_STRING_MASK]);

    if ((type & FORMAT_STRING_MASK) == LCDMENU_STRING)
    {
        scratchBuffer[active * 4 + (active > 0 ? 1 : 0)] = '>';
    }

    return String(scratchBuffer);
}

/////////////////////////////////
//
// RAString
//
/////////////////////////////////
// Return a string of RA in the given format. For LCDSTRING, active determines where the cursor is
String Mount::RAString(byte type, byte active)
{
    DayTime ra;
    if ((type & TARGET_STRING) == TARGET_STRING)
    {
        ra = _targetRA;
    }
    else
    {
#if OAC_STM32
        Declination dec;
        skyPosition(ra, dec);  // m25: :GX and the old LCD read what :GR/:GD read
#else
        ra = currentRA();
#endif
    }

    sprintf(scratchBuffer, formatStringsRA[type & FORMAT_STRING_MASK], ra.getHours(), ra.getMinutes(), ra.getSeconds());
    if ((type & FORMAT_STRING_MASK) == LCDMENU_STRING)
    {
        scratchBuffer[active * 4] = '>';
    }
    return String(scratchBuffer);
}

/////////////////////////////////
//
//
//
/////////////////////////////////
DayTime Mount::getUtcTime()
{
    DayTime timeUTC = getLocalTime();
    timeUTC.addHours(-_localUtcOffset);
    return timeUTC;
}

/////////////////////////////////
//
// localTime
//
/////////////////////////////////
DayTime Mount::getLocalTime()
{
    DayTime timeLocal = _localStartTime;
    timeLocal.addSeconds((millis() - _localStartTimeSetMillis) / 1000);
    return timeLocal;
}

/////////////////////////////////
//
// localDate
//
/////////////////////////////////
LocalDate Mount::getLocalDate()
{
    LocalDate localDate        = _localStartDate;
    long secondsSinceSetDayEnd = ((millis() - _localStartTimeSetMillis) / 1000) - (86400 - _localStartTime.getTotalSeconds());

    while (secondsSinceSetDayEnd >= 0)
    {
        localDate.day++;
        secondsSinceSetDayEnd -= 86400;

        int maxDays = 31;
        switch (localDate.month)
        {
            case 2:
                if (((localDate.year % 4 == 0) && (localDate.year % 100 != 0)) || (localDate.year % 400 == 0))
                {
                    maxDays = 29;
                }
                else
                {
                    maxDays = 28;
                }
                break;

            case 4:
            case 6:
            case 9:
            case 11:
                maxDays = 30;
                break;
        }

        //calculate day overflow
        if (localDate.day > maxDays)
        {
            localDate.day = 1;
            localDate.month++;
        }
        //calculate year overflow
        if (localDate.month > 12)
        {
            localDate.month = 1;
            localDate.year++;
        }
    }

    return localDate;
}

/////////////////////////////////
//
// localUtcOffset
//
/////////////////////////////////
int Mount::getLocalUtcOffset() const
{
    return _localUtcOffset;
}

bool Mount::isDateSet() const
{
    return _dateSet;
}

bool Mount::isTimeSet() const
{
    return _timeSet;
}

/////////////////////////////////
//
// setLocalStartDate
//
/////////////////////////////////
void Mount::setLocalStartDate(int year, int month, int day)
{
    _localStartDate.year  = year;
    _localStartDate.month = month;
    _localStartDate.day   = day;
    _dateSet              = true;

    autoCalcHa();
}

/////////////////////////////////
//
// setLocalStartTime
//
/////////////////////////////////
void Mount::setLocalStartTime(DayTime localTime)
{
    _localStartTime          = localTime;
    _localStartTimeSetMillis = millis();
    _timeSet                 = true;

    autoCalcHa();
}

/////////////////////////////////
//
// setLocalUtcOffset
//
/////////////////////////////////
void Mount::setLocalUtcOffset(int offset)
{
    _localUtcOffset = offset;
    EEPROMStore::storeUtcOffset(_localUtcOffset);

    autoCalcHa();
}

/////////////////////////////////
//
// autoCalcHa
//
/////////////////////////////////
void Mount::autoCalcHa()
{
    setHA(calculateHa());
}

/////////////////////////////////
//
// calculateLst
//
/////////////////////////////////
DayTime Mount::calculateLst()
{
    DayTime timeUTC     = getUtcTime();
    LocalDate localDate = getLocalDate();
    // The sidereal formula needs the UTC date, which differs from the local date for |UTC offset| hours each day.
    core::CalendarDate utcDate
        = core::localToUtcDate({localDate.year, localDate.month, localDate.day}, getLocalTime().getTotalSeconds(), _localUtcOffset);
    DayTime lst = Sidereal::calculateByDateAndTime(longitude().getTotalHours(), utcDate.year, utcDate.month, utcDate.day, &timeUTC);
    // LOG(DEBUG_INFO,
    //     "[MOUNT]: Calculating LST. UTC time: %s. UTC date: %d-%d-%d. Longitude: %s",
    //     timeUTC.ToString(),
    //     utcDate.year,
    //     utcDate.month,
    //     utcDate.day,
    //     longitude().ToString());
    // LOG(DEBUG_INFO, "[MOUNT]: LST is: %s", lst.ToString());
    return lst;
}

/////////////////////////////////
//
// calculateHa
//
/////////////////////////////////
DayTime Mount::calculateHa()
{
    DayTime lst = calculateLst();
    LOG(DEBUG_INFO, "[MOUNT]: Calculating HA from LST: %s", lst.ToString());
    DayTime ha = Sidereal::calculateHa(lst.getTotalHours());
    LOG(DEBUG_INFO, "[MOUNT]: HA is: %s", ha.ToString());
    return ha;
}

/////////////////////////////////
//
// testUART
//
/////////////////////////////////
#if UART_CONNECTION_TEST_TX == 1
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
void Mount::testRA_UART_TX()
{
    //microsteps per driver clock tick (From TMC2209 datasheet: v[Hz] (microstep/s) = VACTUAL[2209] * 0.715Hz)
    const int speed = (RA_STEPPER_SPEED / 2) / 0.715255737f;
    //Duration in ms to move X degrees at half of the max speed
    const int duration = UART_CONNECTION_TEST_TX_DEG * (_stepsPerRADegree / (RA_STEPPER_SPEED / 2)) * 1000;
    LOG(DEBUG_STEPPERS, "[STEPPERS]: uartTest: Switching RA driver to microsteps(%d) for UART test", RA_SLEW_MICROSTEPPING);
    _driverRA->microsteps(RA_SLEW_MICROSTEPPING == 1 ? 0 : RA_SLEW_MICROSTEPPING);
    testUART_vactual(_driverRA, speed, duration);
    LOG(DEBUG_STEPPERS, "[STEPPERS]: uartTest: Switching RA driver to microsteps(%d) after UART test", RA_TRACKING_MICROSTEPPING);
    _driverRA->microsteps(RA_TRACKING_MICROSTEPPING == 1 ? 0 : RA_TRACKING_MICROSTEPPING);
}
    #endif

    #if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
void Mount::testDEC_UART_TX()
{
    //microsteps per driver clock tick (From TMC2209 datasheet: v[Hz] (microstep/s) = VACTUAL[2209] * 0.715Hz)
    const int speed = (DEC_STEPPER_SPEED / 2) / 0.715255737f;
    //Duration in ms to move X degrees at half of the max speed
    const int duration = UART_CONNECTION_TEST_TX_DEG * (_stepsPerDECDegree / (DEC_STEPPER_SPEED / 2)) * 1000;
    LOG(DEBUG_STEPPERS, "[STEPPERS]: uartTest: Switching DEC driver to microsteps(%d) for UART test", DEC_SLEW_MICROSTEPPING);
    _driverDEC->microsteps(DEC_SLEW_MICROSTEPPING == 1 ? 0 : DEC_SLEW_MICROSTEPPING);
    testUART_vactual(_driverDEC, speed, duration);
    LOG(DEBUG_STEPPERS, "[STEPPERS]: uartTest: Switching DEC driver to microsteps(%d) after UART test", DEC_GUIDE_MICROSTEPPING);
    _driverDEC->microsteps(DEC_GUIDE_MICROSTEPPING == 1 ? 0 : DEC_GUIDE_MICROSTEPPING);
}
    #endif

    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
/**
 * Runs motor at specified speed for specified duration in each direction, allowing 0.5s to stop motion after each move
 * @param[in,out] driver The stepper driver instance
 * @param[in] speed The speed to run the stepper motor at (in microsteps per driver clock tick)
 * @param[in] duration The amount of time to turn the stepper (in milliseconds)
 */
void Mount::testUART_vactual(TMC2209Stepper *driver, int _speed, int _duration)
{
    driver->VACTUAL(_speed);
    delay(_duration);
    driver->VACTUAL(0);
    driver->shaft(1);
    delay(500);
    driver->VACTUAL(_speed);
    delay(_duration);
    driver->VACTUAL(0);
    driver->shaft(0);
    delay(500);
}
    #endif
#endif

float Mount::getTrackedHours() const
{
    return (_trackingSpeed > 0) ? ((_stepperTRK->currentPosition() / _trackingSpeed) / 3600.0F) : 0.0F;  // steps / steps/s / 3600 = hours
}

/////////////////////////////////
//
// checkRALimit
//
/////////////////////////////////
float Mount::checkRALimit()
{
    const float trackedHours = getTrackedHours();
    const float homeRA       = _zeroPosRA.getTotalHours() + trackedHours;
    const float RALimit      = _raTrackingLimit;
    LOG(DEBUG_MOUNT_VERBOSE,
        "[MOUNT]: checkRALimit: homeRA: %f (ZeroPos: %f + TrkHrs: %f)",
        homeRA,
        _zeroPosRA.getTotalHours(),
        trackedHours);
    const float degreePos = (_stepperDEC->currentPosition() / _stepsPerDECDegree) + _zeroPosDEC;
    float hourPos         = currentRA().getTotalHours();
    LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: checkRALimit: degreePosDec: %f , RA hourpos : %f)", degreePos, hourPos);
#if OAC_STM32
    hourPos = core::raLimitHourPos(hourPos, degreePos);  // currentRA's rule in both hemispheres (m24, test_south_sim H4)
#else
    if (inNorthernHemisphere ? degreePos < 0 : degreePos > 0)
    {
        hourPos -= 12;
        if (hourPos < 0)
            hourPos += 24;
        LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: checkRALimit: switching RA hourPos to: %f", hourPos);
    }
#endif
    LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: checkRALimit: RA hourPos (adjusted): %f", hourPos);
    float homeCurrentDeltaRA = homeRA - hourPos;
    LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: checkRALimit: DeltaRA: %f (home:%f - hour:%f)", homeCurrentDeltaRA, homeRA, hourPos);
    while (homeCurrentDeltaRA > 12)
        homeCurrentDeltaRA -= 24;
    while (homeCurrentDeltaRA < -12)
        homeCurrentDeltaRA += 24;
    LOG(DEBUG_MOUNT_VERBOSE, "[MOUNT]: checkRALimit: deltaRA: %f => Check against %f", homeCurrentDeltaRA, RALimit);

    if (homeCurrentDeltaRA > RALimit)
    {
        LOG(DEBUG_MOUNT,
            "[MOUNT]: checkRALimit: Tracking limit reached. deltaRA: %f > RALimit:%f.  TrackedHrs:%f, HomeRA:%f, ",
            homeCurrentDeltaRA,
            RALimit,
            trackedHours,
            homeRA);
#if OAC_STM32
        if (isTracking())  // not isSlewingTRK: false under a guide pulse
        {
            ++_stops;  // the limit stopped tracking (it is checked every 5 s while idle too)
        }
#endif
        stopSlewing(TRACKING);
    }
    _lastTRKCheck = millis();

    return RALimit - homeCurrentDeltaRA;
}
