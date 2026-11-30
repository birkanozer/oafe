/**
 * @brief Local hardware configuration for the OpenAstroExplorer on the MKS Robin E3 v1.1
 *        (STM32F103RC, on-board TMC2209 drivers, one single-wire UART pin each).
 *
 * LocalConfiguration.hpp falls back to this committed file when no
 * Configuration_local_robin_e3.hpp exists in firmware/robin/. Copy it there to customise.
 * Pins: boards/STM32_MKS_ROBIN_E3/pins_MKS_ROBIN_E3.hpp. R_SENSE (0.11 ohm) is set in
 * src/a_inits.hpp.
 */
#pragma once

#define BOARD BOARD_STM32_MKS_ROBIN_E3

#define OAE
#define NORTHERN_HEMISPHERE 1

// No OAT display or GPS (the LCD is our own UI, USE_LCD_UI below). MPU-6050 on the RA housing (I2C PB6/PB7, shared
// with the AT24C32): auto-level ALT and RA home from Settings > Level and :XL (docs/lx200-extensions.md). Without the
// sensor the board boots and moves as before (Level shows No sensor).
#define DISPLAY_TYPE      DISPLAY_TYPE_NONE
#define INFO_DISPLAY_TYPE INFO_DISPLAY_TYPE_NONE
#define USE_GPS           0
#define USE_GYRO_LEVEL    1

#define RA_STEPPER_TYPE    STEPPER_TYPE_ENABLED
#define DEC_STEPPER_TYPE   STEPPER_TYPE_ENABLED
#define AZ_STEPPER_TYPE    STEPPER_TYPE_ENABLED
#define ALT_STEPPER_TYPE   STEPPER_TYPE_ENABLED
// Focus: off on the Robin, the ESP32 bridge drives it (FOCUS_ON_BRIDGE below). Fallback: ENABLED here and the
// ULN2003 driver type below.
#define FOCUS_STEPPER_TYPE STEPPER_TYPE_NONE

#define RA_DRIVER_TYPE  DRIVER_TYPE_TMC2209_UART
#define DEC_DRIVER_TYPE DRIVER_TYPE_TMC2209_UART
// AZ: bipolar-modded 28BYJ-48 on the Z socket (step PC14, dir PC15, EN PB8, UART PC12).
#define AZ_DRIVER_TYPE DRIVER_TYPE_TMC2209_UART
// ALT: bipolar-modded 28BYJ-48 on the E socket (step PB4, dir PB3, EN PB5, UART PC11), same motor rules as AZ.
#define ALT_DRIVER_TYPE DRIVER_TYPE_TMC2209_UART
// Focus fallback: stock (unipolar) 28BYJ-48 on a ULN2003 board, IN1..IN4 on ULN group B (PA7, PC4, PC5, PC10), 5 V and
// GND from EXP1 10/9 (DRIVER_TYPE_ULN2003). See docs/wiring.md.
#define FOCUS_DRIVER_TYPE DRIVER_TYPE_NONE

// RA: Ender 3 V2 extruder motor (1.8 deg, 2.9 ohm per coil). DEC: Ender 3 V2 axis motor (1.8 deg, 6.3 ohm). Both
// 1000 mA peak at 100 % = 707 mA requested, which the TMC2209 library rounds to IRUN 22 = ~704 mA RMS (hold stays 50 %).
// RA tracks at run current all night (~2.9 W); DEC makes ~6 W while moving and ~1.5 W at hold: touch-check it after a
// long session and lower DEC_OPERATING_CURRENT_SETTING only if it runs too hot. RA_STEPPER_SPR is 200 * 9 (1.8 deg motor)
// in the pins file, which halves the default RA steps/deg (881.2 at 8 microsteps; 1762.4 with the old 400 * 9). Home is RAM-only on
// the Robin, so no stored position needs setting again. A stored RA steps/deg (from :XSR) overrides the default: one
// equal to the old default is dropped at boot, any other is kept as a calibration. Check :XGR# after flashing.
// XXX_MOTOR_CURRENT_RATING is a PEAK value: Configuration_adv.hpp divides by 1.414 to get RMS.
// Currents, hold %, stealth/spread, speeds and accelerations below are the defaults (and the current the ceiling) of
// Settings > Motors (LCD, phone, :XC rows). A value changed there is stored on the board and wins over a later edit
// here; :XFR# (factory reset) goes back to these.
#define RA_MOTOR_CURRENT_RATING      1000  // mA, peak
#define RA_OPERATING_CURRENT_SETTING 100   // %
#define RA_MOTOR_COIL_RESISTANCE     2.9f  // ohms, for the stealthChop PWM_OFS start value

#define DEC_MOTOR_CURRENT_RATING      1000  // mA, peak
#define DEC_OPERATING_CURRENT_SETTING 100   // %
#define DEC_MOTOR_COIL_RESISTANCE     6.3f  // ohms

// AZ: 5 V 28BYJ-48 with the centre tap cut (bipolar, two halves in series, R_full = 2 * R_half, typically R_half 22-50 ohm).
// The driver chops the current, so the 12-24 V supply is fine once the UART current is applied. Never run it on the
// board's VREF current. Rated half-coil current is 5 V / R_half. Series coils need about 0.5x of it for equal torque and
// 0.7x for equal heat. For intermittent duty: Irms = 0.7 * 5 / R_half (R_half 25 ohm -> 140 mA, 50 ohm -> 70 mA).
// Fitted motor: 42 ohm per coil (R_half 21 ohm), thermal limit ~167 mA RMS.
// AZ_MOTOR_CURRENT_RATING is a PEAK value: Configuration_adv.hpp divides by 1.414 to get RMS.
// 230 mA peak at 100 % = 163 mA RMS requested. The TMC2209 library (R_SENSE 0.11 ohm + 0.02, vsense on) rounds that down to
// IRUN 4 of 31, which is 153 mA RMS. IRUN 5 would be 184 mA (over the limit), so any request from 153 to 183 mA gives 153 mA.
// If AZ still skips, lower AZ_STEPPER_SPEED from 400 to ~250 full steps/s, then try spreadCycle on AZ and ALT.
#define AZ_MOTOR_CURRENT_RATING      230  // mA, peak
#define AZ_OPERATING_CURRENT_SETTING 100  // %
// Motor hold current in % of run current. Low: with AZ_ALWAYS_ON 0 the driver is released (EN high) when idle anyway.
#define AZ_MOTOR_HOLD_SETTING 30
#define AZ_ALWAYS_ON         0
// Full bipolar coil (both halves in series) for the stealthChop PWM_OFS start value, ohms. Measure it across one coil pair.
#define AZ_COIL_RESISTANCE_OHM 42.0f

// 28BYJ-48: 32 full steps x ~63.68:1 gearbox = ~2038 steps per output turn (nominal 64:1 gives 2048). 16 microsteps.
// AZIMUTH_STEPS_PER_REV (OAE) = AZ_CORRECTION_FACTOR * (AZ_CIRCUMFERENCE / AZ_ROD_PITCH) * AZ_STEPPER_SPR * AZ_MICROSTEPPING,
// with the OAE 56 mm radius and 0.5 mm rod pitch: 703.7 rod turns * 2048 * 16 = 23.06 Mi microsteps per azimuth turn.
// The real gearbox is 0.5 % lower than 2048: calibrate with AZ_CORRECTION_FACTOR (about 0.995) if it matters.
// Speed and acceleration are in microsteps/s: 400 full steps/s (the motor tops out at 500-800) and 200 full steps/s^2.
#define AZ_STEPPER_SPR          2048
#define AZ_MICROSTEPPING        16
#define AZ_STEPPER_SPEED        (400 * AZ_MICROSTEPPING)
#define AZ_STEPPER_ACCELERATION (200 * AZ_MICROSTEPPING)

// ALT: same motor and current rule as AZ (230 mA peak = 153 mA RMS), hold 30 %, released when idle (ALT_ALWAYS_ON 0).
// ALTITUDE_STEPS_PER_REV (OAE) = ALT_CORRECTION_FACTOR * (ALT_CIRCUMFERENCE / ALT_ROD_PITCH) * ALT_STEPPER_SPR * ALT_MICROSTEPPING,
// with the OAE 130 mm radius and 1.25 mm rod pitch: 653.5 rod turns * 2048 * 16 = 21.41 M microsteps per altitude turn.
// Speed and acceleration in microsteps/s, like AZ. 400 full steps/s (6400 microsteps/s) was above the 5 kHz stepper
// interrupt, so ALT runs at 200 full steps/s and 100 full steps/s^2.
#define ALT_MOTOR_CURRENT_RATING      230  // mA, peak
#define ALT_OPERATING_CURRENT_SETTING 100  // %
#define ALT_MOTOR_HOLD_SETTING        30
#define ALT_ALWAYS_ON                 0
#define ALT_COIL_RESISTANCE_OHM       42.0f
#define ALT_STEPPER_SPR               2048
#define ALT_MICROSTEPPING             16
#define ALT_STEPPER_SPEED             (200 * ALT_MICROSTEPPING)
#define ALT_STEPPER_ACCELERATION      (100 * ALT_MICROSTEPPING)

// Focus on the ULN2003: half steps, so 4096 per output turn and no microstepping. No UART, no current setting and no
// fault detection. Speed and acceleration in half steps/s: the 28BYJ-48 at 5 V stalls near 1000/s. The coils are
// released (all four pins low) when idle unless FOCUSER_ALWAYS_ON is 1.
#define FOCUS_STEPPER_SPR          4096
#define FOCUS_MICROSTEPPING        1
#define FOCUS_STEPPER_SPEED        800
#define FOCUS_STEPPER_ACCELERATION 1000
#define FOCUSER_ALWAYS_ON          0

// A driver that does not answer on its UART is disabled (EN high) instead of running at the board's VREF current.
#define UART_CONNECTION_TEST_TXRX 1

#define TRACK_ON_BOOT 0

// Motor supply, 12, 15, 20 or 24 V (also changeable in the LCD Settings).
#define SUPPLY_VOLTAGE 24

// Supply sense divider on J8 (docs/wiring.md): Settings > Supply Auto picks 12/15/20/24 V from the measurement.
// Without the divider the row shows Auto -- and the voltage stays at SUPPLY_VOLTAGE.
#define SUPPLY_SENSE 1

// Ender-3 LCD and knob on the Ender-3 header.
#define USE_LCD_UI 1

// The LCD's Focus axis drives the focus motor in the camera module through the ESP32 bridge (:XNF poll).
#define FOCUS_ON_BRIDGE 1

// The stock Ender-3 LCD knob turns the wrong way without this.
#define ENCODER_INVERT 1
