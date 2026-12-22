#ifndef _MOUNT_HPP_
#define _MOUNT_HPP_

#include "Declination.hpp"
#include "Latitude.hpp"
#include "Longitude.hpp"
#include "Types.hpp"
#if OAC_STM32                                                                                                      \
    && (RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART                                          \
        || (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE && AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)                                            \
        || (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE && ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART)                                          \
        || (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE && FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART))
    #define MOUNT_DRIVER_CHECK 1  // Settings > Drivers: needs a TMC2209 UART driver (the same condition as pwmOfsFor)
    #include "core/DriverCheck.hpp"
    #include "core/LoadCheck.hpp"
#else
    #define MOUNT_DRIVER_CHECK 0
#endif
#if OAC_STM32
    #include "core/AngleMove.hpp"
    #include "core/AzAltLimit.hpp"
    #include "core/Backlash.hpp"
    #include "core/HomeFix.hpp"
    #include "core/ManualSlewRamp.hpp"
    #include "core/MotorConfig.hpp"
    #include "core/PointingState.hpp"
#endif

#if (INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE)
class InfoDisplayRender;
#endif

#ifdef NEW_STEPPER_LIB

    #include "StepperConfiguration.hpp"

    // Forward declarations
    #ifdef ARDUINO_AVR_ATmega2560
using StepperRaSlew  = InterruptAccelStepper<config::Ra::stepper_slew>;
using StepperRaTrk   = InterruptAccelStepper<config::Ra::stepper_trk>;
using StepperDecSlew = InterruptAccelStepper<config::Dec::stepper_slew>;
using StepperDecTrk  = InterruptAccelStepper<config::Dec::stepper_trk>;

        #if AZ_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAzSlew = InterruptAccelStepper<config::Az::stepper_slew>;
        #endif

        #if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAltSlew = InterruptAccelStepper<config::Alt::stepper_slew>;
        #endif

        #if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperFocusSlew = InterruptAccelStepper<config::Focus::stepper_slew>;
        #endif

    #else
        #include "AccelStepper.h"
class AccelStepper;
using StepperRaSlew  = AccelStepper;
using StepperRaTrk   = AccelStepper;
using StepperDecSlew = AccelStepper;
using StepperDecTrk  = AccelStepper;

        #if AZ_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAzSlew = AccelStepper;
        #endif

        #if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAltSlew = AccelStepper;
        #endif

        #if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAltSlew = AccelStepper;
        #endif

        #if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperFocusSlew = AccelStepper;
        #endif

    #endif
#else
    #include "AccelStepper.h"
class AccelStepper;
using StepperRaSlew  = AccelStepper;
using StepperRaTrk   = AccelStepper;
using StepperDecSlew = AccelStepper;
using StepperDecTrk  = AccelStepper;

    #if AZ_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAzSlew = AccelStepper;
    #endif

    #if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAltSlew = AccelStepper;
    #endif

    #if ALT_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperAltSlew = AccelStepper;
    #endif

    #if FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE
using StepperFocusSlew = AccelStepper;
    #endif
#endif

class LcdMenu;
class TMC2209Stepper;
class HallSensorHoming;
class EndSwitch;

#define NORTH          0b00000001
#define EAST           0b00000010
#define SOUTH          0b00000100
#define WEST           0b00001000
#define ALL_DIRECTIONS 0b00001111
#define TRACKING       0b00010000
#define FOCUSING       0b00100000

#define LCDMENU_STRING     0b0001
#define MEADE_STRING       0b0010
#define PRINT_STRING       0b0011
#define LCD_STRING         0b0100
#define COMPACT_STRING     0b0101
#define FORMAT_STRING_MASK 0b0111

#define TARGET_STRING  0b01000
#define CURRENT_STRING 0b10000

//mountstatus
#define STATUS_PARKED            0b0000000000000000
#define STATUS_SLEWING           0b0000000000000010
#define STATUS_SLEWING_TO_TARGET 0b0000000000000100
#define STATUS_SLEWING_FREE      0b0000000000000010
#define STATUS_SLEWING_MANUAL    0b0000000100000000
#define STATUS_TRACKING          0b0000000000001000
#define STATUS_PARKING           0b0000000000010000
#define STATUS_PARKING_POS       0b0001000000000000
#define STATUS_GUIDE_PULSE       0b0000000010000000
#define STATUS_GUIDE_PULSE_DIR   0b0000000001100000
#define STATUS_GUIDE_PULSE_RA    0b0000000001000000
#define STATUS_GUIDE_PULSE_DEC   0b0000000000100000
#define STATUS_GUIDE_PULSE_MASK  0b0000000011100000
#define STATUS_FINDING_HOME      0b0010000000000000

struct LocalDate {
    int year;
    int month;
    int day;
};

// Focuser support
enum FocuserMode
{
    FOCUS_IDLE,
    FOCUS_TO_TARGET,
    FOCUS_CONTINUOUS,
};

enum FocuserDirection
{
    FOCUS_BACKWARD = -1,
    FOCUS_FORWARD  = 1
};

//////////////////////////////////////////////////////////////////
//
// Class that represent the OpenAstroTracker mount, with all its parameters, motors, etc.
//
//////////////////////////////////////////////////////////////////
class Mount
#if MOUNT_DRIVER_CHECK
    : private core::DriverPort,  // the driver check's port (Mount.cpp, "Driver check")
      private core::LoadPort     // the load check's (m20)
#endif
{
  public:
    Mount(LcdMenu *lcdMenu);

    void initializeVariables();

    // Configure the RA stepper motor. This also sets up the TRK stepper on the same pins.
    void configureRAStepper(byte pin1, byte pin2, uint32_t maxSpeed, uint32_t maxAcceleration);

    void configureHemisphere(bool isNorthern, bool force = false);

    // Configure the DEC stepper motor.
    void configureDECStepper(byte pin1, byte pin2, uint32_t maxSpeed, uint32_t maxAcceleration);

// Configure the AZ stepper motors.
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    void configureAZStepper(byte pin1, byte pin2, int maxSpeed, int maxAcceleration);
#endif

// Configure the ALT stepper motors.
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    void configureALTStepper(byte pin1, byte pin2, int maxSpeed, int maxAcceleration);
#endif

// Configure the Focus stepper motors.
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    void configureFocusStepper(byte pin1, byte pin2, int maxSpeed, int maxAcceleration);
#endif

#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART                                              \
    || AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART                                           \
    || FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    bool connectToDriver(const String &driverKind, uint16_t *rmsCurrent = nullptr);

#endif
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        // Configure the RA Driver (TMC2209 UART only)
    #if SW_SERIAL_UART == 0
    void configureRAdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
    #elif SW_SERIAL_UART == 1
    void configureRAdriver(uint16_t RA_SW_RX, uint16_t RA_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
    #endif
#endif
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    // Configure the DEC Driver (TMC2209 UART only)
    #if SW_SERIAL_UART == 0
    void configureDECdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
    #elif SW_SERIAL_UART == 1
    void configureDECdriver(uint16_t DEC_SW_RX, uint16_t DEC_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
    #endif
#endif

// Configure the AZ driver.
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    #if AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        #if SW_SERIAL_UART == 0
    void configureAZdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
        #elif SW_SERIAL_UART == 1
    void configureAZdriver(uint16_t AZ_SW_RX, uint16_t AZ_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
        #endif
    #endif
#endif

// Configure the ALT driver.
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    #if ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        #if SW_SERIAL_UART == 0
    void configureALTdriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
        #elif SW_SERIAL_UART == 1
    void configureALTdriver(uint16_t AlT_SW_RX, uint16_t ALT_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
        #endif
    #endif
#endif

// Configure the Focus driver.
#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    #if FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
        #if SW_SERIAL_UART == 0
    void configureFocusDriver(Stream *serial, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
        #elif SW_SERIAL_UART == 1
    void configureFocusDriver(uint16_t FOCUS_SW_RX, uint16_t FOCUS_SW_TX, float rsense, byte driveraddress, int rmscurrent, int stallvalue);
        #endif
    #endif
#endif

    // Get the current RA tracking speed factor
    float getSpeedCalibration();

    // Set the current RA tracking speed factor
    void setSpeedCalibration(float val, bool saveToStorage);

#if USE_GYRO_LEVEL == 1
    // Get the current pitch angle calibraton
    float getPitchCalibrationAngle();

    // Set the current pitch angle calibration
    void setPitchCalibrationAngle(float angle);

    // Get the current roll angle calibration
    float getRollCalibrationAngle();

    // Set the current pitch angle calibration
    void setRollCalibrationAngle(float angle);
#endif

    // Returns the number of slew microsteps the given motor turns to move one degree
    float getStepsPerDegree(StepperAxis which);

    // Function to set the number of slew microsteps the given motor turns to move one
    // degree for each axis. This function stores the value in persistent storage
    void setStepsPerDegree(StepperAxis which, float steps);

    // Sets the slew rate of the mount. rate is between 1 (slowest) and 4 (fastest)
    void setSlewRate(int rate);
    int getSlewRate();

    // Get the number of hours we've been tracking
    float getTrackedHours() const;

    // Set the HA time (HA is derived from LST, the setter calculates and sets LST)
    void setHA(const DayTime &haTime);
    const DayTime HA() const;

    // Set the LST time (HA is derived from LST)
    void setLST(const DayTime &haTime);

    void setLatitude(Latitude lat);
    void setLongitude(Longitude lon);
    const Latitude latitude() const;
    const Longitude longitude() const;

    // Get a reference to the target RA value.
    DayTime &targetRA();

    // Get a reference to the target DEC value.
    Declination &targetDEC();

    // Get current RA value.
    const DayTime currentRA() const;
    float currentRAHours() const;  // the same, unrounded (DayTime holds whole seconds)

    // Get current DEC value.
    const Declination currentDEC() const;

    // Set the current RA and DEC position to be the given coordinates
    void syncPosition(DayTime ra, Declination dec);

    void calculateStepperPositions(float raCoord, float decCoord, long &raPos, long &decPos);

    // Calculates movement parameters and program steppers to move
    // there. Must call loop() frequently to actually move.
#if OAC_STM32
    bool startSlewingToTarget();  // false: refused, the RA target lies past a ring end (raphys); the GoTo does not start
#else
    void startSlewingToTarget();
#endif

    // Sends the mount to the home position
    void startSlewingToHome();

    // Move AZ and ALT motors to their zero position
    void moveAZALTToHome();
    void getAZALTPositions(long &azPos, long &altPos);
    void setAZALTHome();

    // Various status query functions
    bool isSlewingRAorDEC() const;
    bool isSlewingIdle() const;
    bool isSlewingTRK() const;
    bool isTracking() const;
    bool isParking() const;
    bool isGuiding() const;
    bool isFindingHome() const;
    bool isAxisRunning(StepperAxis axis);
#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
    bool isRunningAZ() const;
#endif
#if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    bool isRunningALT() const;
#endif

#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    bool isRunningFocus() const;
    float getFocusSpeed() const;
#endif

    // Starts manual slewing in one of eight directions or tracking
    void startSlewing(int direction);

    // Stop manual slewing in one of two directions or tracking. NS is the same. EW is the same
    void stopSlewing(int direction);
    void stopSlewing(StepperAxis axis);  // OAC: AZ and ALT halt at once (only STOPs call it: the LCD's, :Q#)

    // Block until the motors specified (NORTH, EAST, TRACKING, etc.) are stopped
    void waitUntilStopped(byte direction);

    // Block until all motors are stopped
    void waitUntilAllStopped(unsigned long maxMs = 0);  // maxMs 0: until stopped, else gives up after maxMs

    // Same as Arduino delay() but keeps the tracker going.
    void delay(int ms);

    // Gets the position in one of eight directions or tracking
    long getCurrentStepperPosition(int direction);
    long getCurrentStepperPosition(StepperAxis axis);

    // Set the tracking stepper position
    void setTrackingStepperPos(long stepPos);

    // Process any stepper movement.
    void loop();

// Low-level process any stepper movement on interrupt callback.
#if defined(ESP32) || !defined(NEW_STEPPER_LIB)
    void interruptLoop();
#endif

    // Set the current stepper positions to be home.
    void setHome(bool clearZeroPos);

#if OAC_STM32
    // Set home at the current position (UI and LX200). Works without date and time: the sky reference of home
    // is then taken by applyPendingHomeReference() once both are set. Drops any Sync offset. Moves nothing.
    bool setHomeHere();
    bool setHomeAll();
    void setHomeAxis(int axis);  // zero one axis only: 0 RA, 1 DEC, 2 AZ, 3 Focus, 4 ALT
    void applyPendingHomeReference();
    // Set home from a plate solve near home (core/HomeFix, :XHC / :XHS): the RA and DEC counters move so the mount
    // shows the solved position (JNow) with the sky reference at home. apply false only checks. Moves nothing; the
    // caller checks the mount is idle or tracking, setup ready (core::setupLock) and no fault (idle answers HomeFixResult::Idle).
    core::HomeFixOut homeFromSolve(float raHours, float decDeg, bool apply);
    // The setup locks (v0.20, core::setupLock), since this boot and RAM only: homeSetMask has bit (1 << axis id) per
    // axis whose home was set (setHomeAxis, setHomeHere, setAZALTHome, setHomeAll; Iris's focus zero by :XNZ through
    // markHomeSet); isSiteSet: both setLatitude and setLongitude since boot (:St and :Sg, the LCD's two rows). The
    // stored site and AZ/ALT counters still load.
    uint8_t homeSetMask() const
    {
        return _homeSet;
    }
    void markHomeSet(uint8_t mask)
    {
        _homeSet |= mask;
    }
    void clearHomeSet(uint8_t mask)
    {
        _homeSet &= static_cast<uint8_t>(~mask);
    }
    bool isSiteSet() const
    {
        return _siteSet == 3;  // latitude and longitude, both since boot
    }
    bool azDriverFailed() const;
    bool altDriverFailed() const;
    // The pointing model (m25, core/PointingState): the :XP commands; every geometry change calls geometryChanged().
    core::PointingState &pointing()
    {
        return _pointing;
    }
    // The raw position (counters, no model): RA hours unrounded, celestial DEC degrees, flipped = DEC below home.
    void rawPosition(float &raHours, float &decDeg, bool &flipped) const;
    // currentRA/currentDEC through the model on a side it covers: what :GR, :GD, :GX and the LCD show (raw while off).
    void skyPosition(DayTime &ra, Declination &dec);
#endif
#if MOUNT_DRIVER_CHECK
    // Settings > Drivers: checks the RA, DEC, AZ and ALT TMC2209s from loop() (core/DriverCheck.hpp). A STOP or any
    // motion the check did not start ends it.
    void startDriverCheck();
    const core::DriverCheck &driverCheck() const;
    // The load check (:XK, core/LoadCheck.hpp): RA (1), DEC (2) or both (3) out and back from loop(), one step move to the
    // rest of the mount: tracking stops and is caught up at the end. Any STOP or foreign motion ends it. The caller checks
    // that nothing moves; false: a driver fault, no TMC2209 on that axis, a check running.
    bool startLoadCheck(uint8_t mask);
    const core::LoadCheck &loadCheck() const
    {
        return _loadCheck;
    }
#endif

    // Set the DEC limit position to the given angle in degrees (saved as DEC steps).
    // If upper is true, sets the upper limit, else the lower limit.
    // If limitAngle is 0, limit is set to current position.
    void setDecLimitPosition(bool upper, float limitAngle = 0);

    // Clear the DEC limit position. If upper is true, clears upper limit, else the lower limit.
    void clearDecLimitPosition(bool upper);

    // Get the DEC limit positions
    void getDecLimitPositions(float &lowerLimit, float &upperLimit);

    // Asynchronously parks the mount. Moves to the home position and stops all motors.
    void park();

    // Non-blocking park for the onboard UI: stops all motors; loop() starts the home slew once RA/DEC have stopped.
    void startPark();
    bool isParkPending() const;

    // After stopSlewing(): drop a park / go-home so the loop does not resume the slew home or to the park position.
    void cancelPark();

    // Onboard-UI STOP: stops every motor including tracking and stays stopped. Unlike stopSlewing(), the
    // arrival block does not restart tracking once the axes have decelerated.
    void stopAll();
    // Tracking off by the user (:MT0#, the LCD's Stop tracking), unlike stopSlewing(TRACKING) which every move start uses.
    void stopTracking();
    // Next arrival (end of a jog started from standstill) leaves tracking off. Cleared by any new slew or tracking start.
    void suppressTrackingOnArrival();

    // Boot-time TMC UART connection test: 0 ok, 1 RA driver failed, 2 DEC driver failed
    uint8_t driverFault() const;

    // Motor supply 12, 15, 20 or 24 V (else 24): scales the max slew speed and sets the TMC2209 stealthChop PWM_OFS start value
    void applySupplyVoltage(uint8_t volts);
    uint8_t supplyVoltage() const;
#if OAC_STM32
    // The Motors settings rows (core/MotorConfig.hpp): the compile-time values (what boot writes), and a wanted set from
    // loop(). Only what differs from the applied set is written, per motor and only while that motor stands still (the
    // rest waits for it); a driver that failed its UART test gets no writes. Motors not fitted take the values unwritten.
    static core::MotorConfig motorDefaults();
    void applyMotorConfig(const core::MotorConfig &want);
    // The RA software limits in hours from home (the LCD's setup rows; RA_LIMIT_LEFT, RA_LIMIT_RIGHT, RA_TRACKING_LIMIT,
    // RA_PHYSICAL_LIMIT until set): taken by the next GoTo, slew and limit check.
    void setRaLimits(float left, float right, float tracking, float physical)
    {
        _raLimitLeft = left, _raLimitRight = right, _raTrackingLimit = tracking, _raPhysicalLimit = physical;
    }
    // An RA step move of `steps` stays within the RA ring ends (raphys), or heads back inside (core/RaStepLimit). Ends a
    // running manual slew first (as the move itself would), so a refused :MXr still stops it.
    // Checked for :MXr and the LCD's Adjust page (adapters/LcdUi); the driver check, homing and level runs (RA home by
    // gravity starts before the home reference is known) move without it.
    bool raStepMoveAllowed(long steps);
    // The AZ/ALT software limits, whole degrees each way from home (rows azlim/altlim; core/AzAltLimit): checked by every
    // AZ/ALT move (moveBy for :MAZ/:MAL, moveStepperBy for :MXz/:MXl and the Adjust page). A move whose target lies past
    // it is refused whole; one heading back toward home is taken. azAltStepAllowed lets a caller answer a refusal;
    // azAltRefused counts them (0..9, wrapping) for :XU field 14, Iris's only sign of a refused :MAZ/:MAL.
    void setAzAltLimits(int azDeg, int altDeg)
    {
        _azLimitDeg = azDeg, _altLimitDeg = altDeg;
    }
    bool azAltStepAllowed(StepperAxis axis, long steps);
    uint8_t azAltRefused() const
    {
        return _azAltRefused;
    }
    // STOPs since boot, 0..255 wrapping, for :XU field 19 (a run on Iris compares it with its start): the LCD's STOP (stopAll,
    // the fault page's too), :Q# (lxStop) and the RA tracking limit stopping tracking (checkRALimit). One per STOP
    // action, not per press: each LCD click or hold while anything moves, each :Q# (also one to a mount at rest).
    uint8_t stopCount() const
    {
        return _stops;
    }
    // :Q# after its stopSlewing() calls, before its wait (which runs loop(), so the arrival): counts the STOP and leaves
    // tracking off with no catch-up, as stopAll(), after an RA/DEC step or fine move of its own (B5) or a move that began
    // from idle (core ManualSlewGate::lxStopEndsIdle). A GoTo or a jog begun while tracking keeps the upstream rule:
    // tracking comes back after the ramp-down.
    void lxStop(bool wasTracking);  // wasTracking: isTracking() (true under a guide pulse) before :Q#'s stopSlewing() calls
    // Move by an angle (v0.20, :XCM and the LCD's Adjust page; core/AngleMove): RA, DEC, AZ, ALT by arcSec, Motus's own
    // focus motor by micrometres (FOCUS_STEPS_PER_MM_X10), at rate 0..3 (Guide, Centre, Find, Max: that factor of the axis's
    // max speed; the last :R is left alone). An RA/DEC move of 2' or less runs at the fine microstepping (moveFine). Ends
    // in the state it started (F1), takes up backlash, never setup-locked. False: refused (RA ring end, AZ/ALT limit or
    // driver fault, not fitted, a bad rate).
    bool moveByAngle(StepperAxis axis, long size, uint8_t rate);
    // The AZ/ALT hold run (v0.20, :XCR / :XSQ; the phone's hold pad, never the LCD): runs AZ or ALT in dir (+1 / -1) at
    // rate 0..3 of its Motors row speed, as a move to its software limit, so it stops there by itself and never passes
    // it. False: not AZ/ALT, not fitted, its driver failed, or at or beyond the limit that way (core::holdRunSteps).
    // holdStop ends it (ramps down) only while the axis runs a hold run: a step move, :MAZ/:MAL or another client's move
    // since then is left alone. Every STOP ends it too.
    bool holdRun(StepperAxis axis, int dir, uint8_t rate);
    void holdStop(StepperAxis axis);
#endif

    // Runs the RA motor at twice the speed (or stops it), or the DEC motor at tracking speed for the given duration in ms.
    void guidePulse(byte direction, int duration);

    // Stops given guide operations in progress.
    void stopGuiding(bool ra = true, bool dec = true);

    // Return a string of DEC in the given format. For LCDSTRING, active determines where the cursor is
    String DECString(byte type, byte active = 0);

    // Return a string of DEC in the given format. For LCDSTRING, active determines where the cursor is
    String RAString(byte type, byte active = 0);

    // Returns string (singfle word) representing the mounts status.
    String getStatusStateString();

    // Returns a comma-delimited string with all the mounts' information
    String getStatusString();

    void setStatus(int state);
    void setStatusFlag(int flag);
    void clearStatusFlag(int flag);

    // Get the current speed of the stepper. NORTH, WEST, TRACKING
    float getSpeed(int direction);

    // See if a slew to target is in progress and return the percentage along the path
    bool getStepperProgress(int &raPercentage, int &decPercentage);

    // Displays the current location of the mount every n ms, where n is defined in Globals.h as DISPLAY_UPDATE_TIME
    void displayStepperPositionThrottled();
#if (INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE)
    void setupInfoDisplay();
    void updateInfoDisplay();
    InfoDisplayRender *getInfoDisplay();
    long _lastInfoUpdate = 0;  // Last time the info display was updated
#endif

    // Called by Meade processor every time a command is received.
    void commandReceived();
    long getNumCommandsReceived()
    {
        return _commandReceived;
    }

#if SUPPORT_DRIFT_ALIGNMENT == 1
    // Runs a phase of the drift alignment procedure
    void runDriftAlignmentPhase(int direction, int durationSecs);
#endif

    // Toggle the state where we run the motors at a constant speed
    void setManualSlewMode(bool state);

    // Set the speed of the given motor
    void setSpeed(StepperAxis which, float speedDegsPerSec);

#if (USE_RA_END_SWITCH == 1) || (USE_DEC_END_SWITCH == 1)
    void setupEndSwitches();
#endif

    bool focusDriverFailed() const  // Focus UART test failed: focus moves are refused
    {
        return _focusDriverFailed;
    }

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) || (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    // Support for moving the mount in azimuth and altitude (requires extra hardware)
    void moveBy(int direction, float arcMinutes);
    void disableAzAltMotors();
    bool enableAzMotor();  // false: AZ driver failed its UART test, do not move
    bool enableAltMotor();  // false: ALT driver failed its UART test, do not move
#endif

#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    // Support for focus motor (requires extra hardware)
    void focusSetSpeedByRate(int rate);
    void focusContinuousMove(FocuserDirection direction);
    void focusMoveBy(long steps);
    long focusGetStepperPosition();
    void focusSetStepperPosition(long steps);
    void disableFocusMotor();
    bool enableFocusMotor();  // false: Focus driver failed its UART test, do not move
    void focusStop();
#endif

#if (USE_HALL_SENSOR_RA_AUTOHOME == 1) || (USE_HALL_SENSOR_DEC_AUTOHOME == 1)
    bool findHomeByHallSensor(StepperAxis axis, int initialDirection, int searchDistance);
    void processHomingProgress();
#endif
    String getAutoHomingStates() const;

    void setHomingOffset(StepperAxis axis, long offset);
    long getHomingOffset(StepperAxis axis);

    // Move the given stepper motor by the given amount of steps.
    void moveStepperBy(StepperAxis which, long steps);

    // Move the given stepper motor to the given step position.
    void moveStepperTo(StepperAxis which, long position);

    // Set the number of steps to use for backlash correction
    void setBacklashCorrection(int steps);

    // Get the number of steps to use for backlash correction
    int getBacklashCorrection();

    // Read the saved configuration from persistent storage
    void readConfiguration();

    // Clear all saved configuration data from persistent storage
    void clearConfiguration();

    // Get Mount configuration data
    String getMountHardwareInfo();

    // Get info about the configured steppers and drivers
    String getStepperInfo();

    // Returns a flag indicating whether the mount is fully booted.
    bool isBootComplete();

    // Let the mount know that the system has finished booting
    void bootComplete();

    DayTime getUtcTime();
    DayTime getLocalTime();
    LocalDate getLocalDate();

    int getLocalUtcOffset() const;

    void setLocalStartDate(int year, int month, int day);
    void setLocalStartTime(DayTime localTime);
    void setLocalUtcOffset(int offset);

    // Set since this boot (time is never persisted), for the onboard UI's date+time lock
    bool isDateSet() const;
    bool isTimeSet() const;

    DayTime calculateLst();
    DayTime calculateHa();

    // Returns NOT_SLEWING, SLEWING_DEC, SLEWING_RA, or SLEWING_BOTH. SLEWING_TRACKING is an overlaid bit.
    byte slewStatus() const;
    byte mountStatus() const;

    // Returns the remaining tracking time available and stops tracking if it reaches zero.
    float checkRALimit();

    // Calculate the stepper positions for the current target coordinates
    void calculateRAandDECSteppers(long &targetRASteps, long &targetDECSteps, long pSolutions[6] = nullptr) const;

#if UART_CONNECTION_TEST_TX == 1
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    void testRA_UART_TX();
    #endif
    #if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    void testDEC_UART_TX();
    #endif
#endif
  private:
#if UART_CONNECTION_TEST_TX == 1
    #if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART || DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    void testUART_vactual(TMC2209Stepper *driver, int speed, int duration);
    #endif
#endif

    // Reads values from EEPROM that configure the mount (if previously stored)
    void readPersistentData();

    void displayStepperPosition();
    void moveSteppersTo(float targetRA, float targetDEC, StepperAxis direction);

    void autoCalcHa();

  private:
    LcdMenu *_lcdMenu;
#if (INFO_DISPLAY_TYPE != INFO_DISPLAY_TYPE_NONE)
    InfoDisplayRender *infoDisplay;
#endif
    float _stepsPerRADegree;   // u-steps/degree when slewing (see RA_STEPS_PER_DEGREE)
    float _stepsPerDECDegree;  // u-steps/degree when slewing (see DEC_STEPS_PER_DEGREE)
    uint32_t _cfgRASpeed  = 0;  // as configured, before the supply-voltage factor
    uint32_t _cfgDECSpeed = 0;
#if OAC_STM32
    core::MotorConfig _motorCfg = motorDefaults();  // as applied (applyMotorConfig)
    float motorRms(uint8_t m, float cfgRms) const;  // the applied run current, exactly cfgRms at its default
#endif
    uint8_t _supplyVolts  = 24;
    uint32_t _maxRASpeed;
    uint32_t _maxDECSpeed;
    int _maxAZSpeed;
    int _maxALTSpeed;
    int _maxFocusSpeed;
    uint32_t _maxRAAcceleration;
    uint32_t _maxDECAcceleration;
    int _maxAZAcceleration;
    int _maxALTAcceleration;
    int _maxFocusAcceleration;
    int _backlashCorrectionSteps;
    int _moveRate;
    long _decLowerLimit;  // Movement limit in slewing steps
    long _decUpperLimit;  // Movement limit in slewing steps
    float _raLimitLeft     = RA_LIMIT_LEFT;  // hours from home (setRaLimits)
    float _raLimitRight    = RA_LIMIT_RIGHT;
    float _raTrackingLimit = RA_TRACKING_LIMIT;
    float _raPhysicalLimit = RA_PHYSICAL_LIMIT;
#if OAC_STM32
    int _azLimitDeg       = core::kAzAltLimitDefaultDeg;  // setAzAltLimits
    int _altLimitDeg      = core::kAzAltLimitDefaultDeg;
    uint8_t _azAltRefused = 0;
    uint8_t _stops        = 0;         // stopCount
    bool _stepRun         = false;     // the RA/DEC move running is a step or fine move of its own (lxStop; cleared on arrival)
    bool moveResumesTracking() const;  // a step move, fine move or jog starting now ends with tracking (F1, L49)
    bool azAltMoveAllowed(StepperAxis axis, long base, long steps);  // the shared check; counts a refusal
    bool azAltAxis(StepperAxis axis, AccelStepper *&stepper, int &limitDeg, float &stepsPerDeg);
#endif

#if USE_GYRO_LEVEL == 1
    float _pitchCalibrationAngle;
    float _rollCalibrationAngle;
#endif

    DayTime _LST;
    DayTime _zeroPosRA;

    DayTime _targetRA;
    long _currentRAStepperPosition;

    Declination _targetDEC;
    // The DEC offset from home position
    float _zeroPosDEC;
    long _lastTRKCheck;

    float _totalDECMove;
    float _totalRAMove;
    Latitude _latitude;
    Longitude _longitude;
    long _commandReceived;

    // Stepper control for RA, DEC and TRK.
#ifdef NEW_STEPPER_LIB
    StepperRaSlew *_stepperRA;
    StepperRaTrk *_stepperTRK;
    StepperDecSlew *_stepperDEC;
    StepperDecTrk *_stepperGUIDE;
#else
    AccelStepper *_stepperRA;
    AccelStepper *_stepperDEC;
    AccelStepper *_stepperTRK;
    AccelStepper *_stepperGUIDE;
#endif
#if RA_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    TMC2209Stepper *_driverRA;
#endif
#if DEC_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    TMC2209Stepper *_driverDEC;
#endif

#if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE) || (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
    bool _azAltWasRunning;
    #if (AZ_STEPPER_TYPE != STEPPER_TYPE_NONE)
        #ifdef NEW_STEPPER_LIB
    StepperAzSlew *_stepperAZ;
        #else
    AccelStepper *_stepperAZ;
        #endif
    float _stepsPerAZDegree;  // u-steps/degree (from CTOR)
        #if AZ_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    TMC2209Stepper *_driverAZ;
        #endif
    #endif
    #if (ALT_STEPPER_TYPE != STEPPER_TYPE_NONE)
        #ifdef NEW_STEPPER_LIB
    StepperAltSlew *_stepperALT;
        #else
    AccelStepper *_stepperALT;
        #endif
    float _stepsPerALTDegree;  // u-steps/degree (from CTOR)
        #if ALT_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    TMC2209Stepper *_driverALT;
        #endif
    #endif
#endif

#if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
    bool _focuserWasRunning  = false;
    FocuserMode _focuserMode = FOCUS_IDLE;
    float _maxFocusRateSpeed;
    #if (FOCUS_STEPPER_TYPE != STEPPER_TYPE_NONE)
        #ifdef NEW_STEPPER_LIB
    StepperFocusSlew *_stepperFocus;
        #else
    AccelStepper *_stepperFocus;
        #endif
    int _focusRate;
        #if FOCUS_DRIVER_TYPE == DRIVER_TYPE_TMC2209_UART
    TMC2209Stepper *_driverFocus;
        #endif
    #endif
#endif

#if USE_HALL_SENSOR_RA_AUTOHOME == 1
    HallSensorHoming *_raHoming;
#endif
#if USE_HALL_SENSOR_DEC_AUTOHOME == 1
    HallSensorHoming *_decHoming;
#endif

#if USE_RA_END_SWITCH == 1
    EndSwitch *_raEndSwitch;
#endif
#if USE_DEC_END_SWITCH == 1
    EndSwitch *_decEndSwitch;
#endif

    unsigned long _guideRaEndTime;
    unsigned long _guideDecEndTime;
    unsigned long _lastMountPrint = 0;
    float _trackingSpeed;             // RA u-steps/sec when in tracking mode
    float _trackingSpeedCalibration;  // Dimensionless, very close to 1.0
    unsigned long _lastDisplayUpdate;
    unsigned long _trackerStoppedAt;
    bool _compensateForTrackerOff;
    volatile int _mountStatus;

    char scratchBuffer[24];
    bool _stepperWasRunning;
    bool _suppressTrackingOnArrival;
    bool _correctForBacklash;
    bool _slewingToHome;
    bool _slewingToPark;
    bool _bootComplete;

    int _localUtcOffset;
    LocalDate _localStartDate;
    DayTime _localStartTime;
    long _localStartTimeSetMillis;
    bool _dateSet      = false;
    bool _timeSet      = false;
    bool _parkPending  = false;
#if OAC_STM32
    uint8_t _homeSet = 0;  // setup locks: see homeSetMask()
    uint8_t _siteSet = 0;  // bit 0 latitude, bit 1 longitude set since boot
#endif
    uint8_t _driverFault = 0;
    bool _azDriverFailed = false;  // AZ UART did not answer: enableAzMotor() keeps EN high
    bool _altDriverFailed = false;  // ALT UART did not answer: enableAltMotor() keeps EN high
    bool _homeReferencePending = false;  // Set home here ran before date and time: sky reference still to take
    bool _focusDriverFailed = false;  // Focus UART did not answer: enableFocusMotor() keeps EN high
#if OAC_STM32
    core::PointingState _pointing;  // m25: RAM only, no model at boot (the boot's hemisphere setup bumps the epoch)
    // calculateRAandDECSteppers' m25 step: the raw target for the side the GoTo takes (RA hours, dec in place), that
    // side's solution (core::gotoSolution's values)
    int pointingTarget(float &raHours, Declination &dec, float limL, float limR) const;
#endif
#if MOUNT_DRIVER_CHECK
    struct CheckAxis
    {
        TMC2209Stepper *drv;  // nullptr: no fitted TMC2209 UART driver on this axis (not checked)
        AccelStepper *stepper;
        int32_t microsteps;  // moveStepperBy() units per full step
        bool failed;         // failed the boot UART test: never moved, reads No UART
        bool spreadCycle;    // the configured chopper mode, restored after the test
    };
    CheckAxis checkAxis(uint8_t axis) const;
    void driverCheckLoop();
    bool readGstat(uint8_t axis, uint8_t &v) override;
    bool readIfcnt(uint8_t axis, uint8_t &v) override;
    bool readDrvStatus(uint8_t axis, uint32_t &v) override;
    void setTestChopper(uint8_t axis, bool test) override;
    bool startMove(uint8_t axis, int32_t steps) override;
    bool moving(uint8_t axis) override;
    int32_t testSteps(uint8_t axis) override;
    void restoreAfterCheck();
    core::DriverCheck _drvCheck;
    long _drvTarget        = 0;      // target of the check's own move: any other target means someone else moved the axis
    long _drvStart         = 0;      // where the out leg started: the back leg returns there
    float _drvSpeed        = 0;      // max speed of the axis under test before its legs
    uint8_t _drvRestore    = 0xFF;   // axis whose speed and chopper wait for it to stand still (0xFF: none)
    volatile bool _drvStop = false;  // stopSlewing() saw a STOP (maybe from an ISR): loop() ends the check
    void loadCheckLoop();
    bool readLoad(uint8_t axis, uint16_t &sg) override;
    void setLoadChopper(uint8_t axis, bool test) override;
    void setLoadThreshold(uint8_t axis, bool test) override;
    void restoreFailed(uint8_t axis) override;
    bool startLeg(uint8_t axis, int dir) override;
    void stopLeg(uint8_t axis) override;
    int32_t legSteps(uint8_t axis) override;
    core::LoadCheck _loadCheck;
    long _loadStart  = 0;  // where the out leg started, the back leg's target
    long _loadFrom   = 0;  // where the running leg started
    core::LoadMotor _loadMotor;
#endif
#if OAC_STM32
    // A STOP in manual slew mode (runSpeed() ignores AccelStepper::stop()): interruptLoop() ramps the axis speed down.
    void stepManualRamp(AccelStepper *stepper, core::ManualSlewRamp &ramp, float accel);
    void beginManualRun();
    void endManualForMove(uint8_t fineAxes = 3);  // every positional RA/DEC move start (core::ManualSlewGate); the fine
                                                  // moves of fineAxes (bit 0 RA, bit 1 DEC) end too
    bool manualSpeedAccepted();
    core::ManualSlewGate _manual;  // :XSM1# armed (speeds accepted) and the two STOP ramps

    // Gear backlash per motor: RA, DEC, AZ, ALT (the Motors rows, core/Backlash; the motors are CountingSteppers).
    int8_t backlashMotor(const AccelStepper *stepper) const;  // 0..3, -1 for TRK, GUIDE, Focus
    void backlashObserve();
    void backlashSettle(AccelStepper *stepper, uint8_t m);
    long backlashAim(uint8_t m, AccelStepper *stepper, long target);
    long stepMoveBase(AccelStepper *stepper);
    bool raTakeUpBeforeTracking();
    core::Backlash _backlash[core::kMotors];
    long _blSeen[6] = {};  // motor steps last booked: RA, TRK, DEC, GUIDE, AZ, ALT
    long _blRem[2]  = {};  // TRK and GUIDE fine steps not yet a whole slew microstep

    // Fine moves (moveByAngle, v0.20): an RA (a = 0) or DEC (a = 1) move of 2' or less runs at the fine microstepping on the
    // TRK / GUIDE stepper (RA tracking, DEC guide microsteps), so 5" is ~39 / ~44 steps instead of 1-3. The RA/DEC counter
    // stays in slew microsteps: once the fine stepper stands still the move is folded into it (fineFold; TRK gives back the
    // folded steps, it counts tracked time). A step move of the same axis, every GoTo/home/park/jog (endManualForMove),
    // manual mode, tracking on, the waits, a sync and every counter re-base (BACKLASH_SETTLE: set home, hemisphere, home
    // from solve) end a fine move first (endFineForMove: stop, wait, fold), so nothing switches microsteps or re-bases a
    // counter under it.
    static constexpr long kFineRatio[2] = {RA_TRACKING_MICROSTEPPING / RA_SLEW_MICROSTEPPING,
                                           DEC_GUIDE_MICROSTEPPING / DEC_SLEW_MICROSTEPPING};
    bool moveFine(uint8_t a, long n, float factor);
    bool fineRunning(uint8_t a) const;
    long fineLogical(uint8_t a) const;  // the counter with the unfolded rest, in fine steps
    void fineFold();                    // fold every fine move whose stepper stands still
    void endFineForMove(uint8_t mask = 3);
    void haltNow(AccelStepper *stepper);  // a STOP's AZ/ALT halt at once (stopSlewing)
    AccelStepper *fineStepper(uint8_t a) const
    {
        return a == 0 ? _stepperTRK : _stepperGUIDE;
    }
    volatile bool _fine[2] = {};  // a fine move started and not folded yet (the step ISR runs its stepper)
    long _fineStart[2]     = {};  // the fine stepper's position at its start
    long _fineGoal[2]      = {};  // where the move ends, fineLogical() units: a move joining it adds what is still owed
    volatile bool _fineOwes[2] = {};
    bool _holdRun[2]           = {};  // AZ, ALT: the move running on it is a hold run (holdRun; any other move clears it)  // the goal still counts (cleared by a STOP: a later move does not carry it on)
    long _fineRem[2]       = {};  // fine steps not yet a whole slew microstep (core::foldFine)
    float _fineSpeed[2]    = {};  // the fine stepper's max speed before the move, restored by the fold
    float _angleSpeed[2]   = {};  // RA/DEC max speed before an :XCM at slew microsteps set its rate (0: none), restored on arrival
#endif
};

#endif
