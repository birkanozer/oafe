/**
 * @brief Pin configuration for the MKS Robin E3 v1.1 (STM32F103RCT6, TMC2209 on board).
 *
 * Single source for the wiring: docs/wiring.md.
 *
 * Stepper socket mapping (OAT axis -> socket):
 *   X -> RA, Y -> DEC, Z -> AZ, E -> ALT. FOCUS is a ULN2003 board on ULN group B (no socket).
 *
 * Each TMC2209 has its own single-wire UART (PDN) pin, driven by SoftwareSerial on TIM7
 * (-D TIMER_SERIAL=TIM7). TX and RX are the same pin; address 0 on every driver.
 *
 * Ender-3 LCD header (EXP1): ST7920 over software SPI, encoder, click, buzzer (see below).
 */

#pragma once

// ── RA axis (X socket) ───────────────────────────────────────────────────────
#ifndef RA_STEP_PIN
    #define RA_STEP_PIN PC0
#endif
#ifndef RA_DIR_PIN
    #define RA_DIR_PIN PB2
#endif
#ifndef RA_EN_PIN
    #define RA_EN_PIN PC13  // active LOW
#endif
#ifndef RA_DIAG_PIN
    #define RA_DIAG_PIN PA12  // X- endstop
#endif
#ifndef RA_SERIAL_PORT_TX
    #define RA_SERIAL_PORT_TX PC7  // PDN, single wire: RX == TX
#endif
#ifndef RA_SERIAL_PORT_RX
    #define RA_SERIAL_PORT_RX PC7
#endif
#ifndef RA_DRIVER_ADDRESS
    #define RA_DRIVER_ADDRESS 0b00
#endif

// ── DEC axis (Y socket) ──────────────────────────────────────────────────────
#ifndef DEC_STEP_PIN
    #define DEC_STEP_PIN PC2
#endif
#ifndef DEC_DIR_PIN
    #define DEC_DIR_PIN PB9
#endif
#ifndef DEC_EN_PIN
    #define DEC_EN_PIN PB12  // active LOW
#endif
#ifndef DEC_DIAG_PIN
    #define DEC_DIAG_PIN PA11  // Y- endstop
#endif
#ifndef DEC_SERIAL_PORT_TX
    #define DEC_SERIAL_PORT_TX PD2
#endif
#ifndef DEC_SERIAL_PORT_RX
    #define DEC_SERIAL_PORT_RX PD2
#endif
#ifndef DEC_DRIVER_ADDRESS
    #define DEC_DRIVER_ADDRESS 0b00
#endif

// ── AZ axis (Z socket; AZ homing endstop Z- is PC6) ─────────────────────────
#ifndef AZ_STEP_PIN
    #define AZ_STEP_PIN PC14
#endif
#ifndef AZ_DIR_PIN
    #define AZ_DIR_PIN PC15
#endif
#ifndef AZ_EN_PIN
    #define AZ_EN_PIN PB8  // active LOW
#endif
#ifndef AZ_DIAG_PIN
    #define AZ_DIAG_PIN PC6  // Z- endstop
#endif
#ifndef AZ_SERIAL_PORT_TX
    #define AZ_SERIAL_PORT_TX PC12
#endif
#ifndef AZ_SERIAL_PORT_RX
    #define AZ_SERIAL_PORT_RX PC12
#endif
#ifndef AZ_DRIVER_ADDRESS
    #define AZ_DRIVER_ADDRESS 0b00
#endif

// ── ALT axis (E socket; PB3/PB4 need JTAG off, done first thing in setup(); spare Z+ PB1) ─
#ifndef ALT_STEP_PIN
    #define ALT_STEP_PIN PB4
#endif
#ifndef ALT_DIR_PIN
    #define ALT_DIR_PIN PB3
#endif
#ifndef ALT_EN_PIN
    #define ALT_EN_PIN PB5  // active LOW
#endif
#ifndef ALT_DIAG_PIN
    #define ALT_DIAG_PIN PB1  // Z+ / probe endstop, spare
#endif
#ifndef ALT_SERIAL_PORT_TX
    #define ALT_SERIAL_PORT_TX PC11
#endif
#ifndef ALT_SERIAL_PORT_RX
    #define ALT_SERIAL_PORT_RX PC11
#endif
#ifndef ALT_DRIVER_ADDRESS
    #define ALT_DRIVER_ADDRESS 0b00
#endif

// All drivers use software serial (one pin each).
#define SW_SERIAL_UART 1

// ── I2C1 (EEPROM, later) ─────────────────────────────────────────────────────
#ifndef I2C_SCL_PIN
    #define I2C_SCL_PIN PB6
#endif
#ifndef I2C_SDA_PIN
    #define I2C_SDA_PIN PB7
#endif

// ── Onboard LCD UI (Ender-3 header, USE_LCD_UI 1) ────────────────────────────
#ifndef LCD_CS_PIN
    #define LCD_CS_PIN PA5
#endif
#ifndef LCD_SCK_PIN
    #define LCD_SCK_PIN PA6
#endif
#ifndef LCD_DATA_PIN
    #define LCD_DATA_PIN PA4
#endif
#ifndef KNOB_A_PIN
    #define KNOB_A_PIN PB11  // EXTI line 11
#endif
#ifndef KNOB_B_PIN
    #define KNOB_B_PIN PB0  // EXTI line 0
#endif
#ifndef KNOB_CLICK_PIN
    #define KNOB_CLICK_PIN PC3  // active low
#endif
#ifndef BEEPER_PIN
    #define BEEPER_PIN PC1
#endif

// ── ULN2003 groups (28BYJ-48, unipolar), moved off the LCD pins; group A unused ─
#define ULN_A_PIN1 PB13
#define ULN_A_PIN2 PB14
#define ULN_A_PIN3 PB15
#define ULN_A_PIN4 PA15
#define ULN_B_PIN1 PA7
#define ULN_B_PIN2 PC4
#define ULN_B_PIN3 PC5
#define ULN_B_PIN4 PC10

// ── FOCUS axis (ULN2003 board on group B: IN1..IN4; 5 V and GND from EXP1 10/9) ─
#ifndef FOCUS_ULN_PIN1
    #define FOCUS_ULN_PIN1 ULN_B_PIN1  // EXP1 6
#endif
#ifndef FOCUS_ULN_PIN2
    #define FOCUS_ULN_PIN2 ULN_B_PIN2  // EXP1 7
#endif
#ifndef FOCUS_ULN_PIN3
    #define FOCUS_ULN_PIN3 ULN_B_PIN3  // EXP1 8
#endif
#ifndef FOCUS_ULN_PIN4
    #define FOCUS_ULN_PIN4 ULN_B_PIN4  // EXP2 7
#endif

// ── Supply sense (SUPPLY_SENSE) ──────────────────────────────────────────────
// Bed-thermistor socket J8 (TB): divider from the supply, R20 4.7k pull-up to 3.3 V and R21 100R on the board.
#ifndef SUPPLY_SENSE_PIN
    #define SUPPLY_SENSE_PIN PA1
#endif

// ── Serial ports ─────────────────────────────────────────────────────────────
// Serial = USART1 on USB (SERIAL_BAUDRATE). Serial2 = USART2 PA2 TX / PA3 RX to the bridge.
#ifndef DEBUG_SERIAL_PORT
    #define DEBUG_SERIAL_PORT Serial
#endif
#ifndef BRIDGE_SERIAL_PORT
    #define BRIDGE_SERIAL_PORT Serial2
#endif
#ifndef BRIDGE_SERIAL_BAUDRATE
    #define BRIDGE_SERIAL_BAUDRATE 115200
#endif

// ── Stock OAE mechanics (same as boards/ESP32_ESP32DEV/pins_OAE_V1.hpp) ──────
#ifndef RA_WHEEL_CIRCUMFERENCE
    #define RA_WHEEL_CIRCUMFERENCE 704.97f
#endif
// DEC is a plain 1.8 deg motor (200 steps) on a 50:1 worm and 4.5:1 pulleys: DEC_STEPPER_SPR below already holds the
// whole reduction (200 * 50 * 4.5), so the transmission is 1. Not written as wheel / pulley teeth: Configuration.hpp defines DEC_PULLEY_TEETH 16 before this
// file is included, so upstream's (DEC_WHEEL_CIRCUMFERENCE / DEC_PULLEY_TEETH) gave 1/16 and 125 steps/deg instead of 2000.
#ifndef DEC_TRANSMISSION
    #define DEC_TRANSMISSION 1.0f
#endif
#ifndef RA_LIMIT_LEFT
    #define RA_LIMIT_LEFT 5.0f
#endif
#ifndef RA_LIMIT_RIGHT
    #define RA_LIMIT_RIGHT 7.0f
#endif
#ifndef RA_TRACKING_LIMIT
    #define RA_TRACKING_LIMIT 6.75f
#endif
#ifndef DEC_WHEEL_CIRCUMFERENCE
    #define DEC_WHEEL_CIRCUMFERENCE 1.0f
#endif
#ifndef RA_STEPPER_SPR
    #define RA_STEPPER_SPR (200 * 9)  // 1.8 deg motor (Ender 3 V2 extruder); the 9 is the two pulley stages. 400 * 9 for a 0.9 deg motor
#endif
#ifndef DEC_STEPPER_SPR
    #define DEC_STEPPER_SPR (200 * 50 * 4.5f)  // 1.8 deg motor, 50:1 worm, 4.5:1 pulleys: 2000 steps/deg
#endif
#ifndef DEC_PULLEY_TEETH
    #define DEC_PULLEY_TEETH 1
#endif
