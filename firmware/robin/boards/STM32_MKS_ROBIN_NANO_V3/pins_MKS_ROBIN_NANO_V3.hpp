/**
 * @brief Pin configuration for the MKS Robin Nano V3.x (STM32F407VET6 / VGT6, five plug-in driver sockets).
 *
 * Status: built, NOT tested on hardware. Check every pin against your board before powering motors
 * (docs/porting-a-board.md, bench checklist).
 *
 * Sources (facts only, nothing copied):
 *  - Vendor (Makerbase) pin diagram: https://github.com/makerbase-mks/MKS-Robin-Nano-V3.X/blob/main/hardware/Image-V3/MKS_Robin_Nano_V3_PIN.png
 *    ("TMC-UART MODE DRIVE STEPPER" table, endstops, EXP1/EXP2, WIFI header)
 *  - Cross-check: Klipper config/generic-mks-robin-nano-v3.cfg (steppers, endstops, EXP1/EXP2 aliases) and
 *    config/sample-lcd.cfg (RepRapDiscount Full Graphic: which EXP pin is CS, SCK, data, encoder, click, beeper).
 *  - Vendor image only (no second source found): the TMC UART pins and the E1 socket's step/dir/enable.
 *
 * Stepper socket mapping (OAT axis -> socket):
 *   X -> RA, Y -> DEC, Z1 -> AZ, E0 -> ALT, E1 -> FOCUS (only with FOCUS_DRIVER_TYPE TMC2209_UART; the example keeps the
 *   focus on the ESP32 bridge). Z2 is wired in parallel with Z1.
 *
 * TMC2209 modules in UART mode: one single-wire line per socket (TX == RX), address 0 each (fit the UART jumper of each
 * socket as the MKS manual shows). Modules are plug-in: R_SENSE 0.11 ohm fits the common BTT/MKS TMC2209 modules.
 *
 * Serial ports:
 *   Serial  = native USB (CDC on PA11/PA12, the env sets USBCON). LX200 / ASCOM / debug.
 *   Serial1 = USART1 on the WIFI header (TX1 PA9, RX1 PA10, 3.3 V and GND on the same header) to the ESP32 bridge.
 *
 * LCD: a 12864 ST7920 display on EXP1 + EXP2 (RepRapDiscount Full Graphic layout). The stock Ender-3 LCD has a single
 * 10-pin cable in a different order: it needs an adapter cable.
 *
 * No I2C bus on a header (no MPU-6050, settings in flash emulation) and no ULN2003 group.
 */

#pragma once

// ── RA axis (X socket) ───────────────────────────────────────────────────────
#ifndef RA_STEP_PIN
    #define RA_STEP_PIN PE3
#endif
#ifndef RA_DIR_PIN
    #define RA_DIR_PIN PE2
#endif
#ifndef RA_EN_PIN
    #define RA_EN_PIN PE4  // active LOW
#endif
#ifndef RA_SERIAL_PORT_TX
    #define RA_SERIAL_PORT_TX PD5
#endif
#ifndef RA_SERIAL_PORT_RX
    #define RA_SERIAL_PORT_RX PD5
#endif
#ifndef RA_DRIVER_ADDRESS
    #define RA_DRIVER_ADDRESS 0b00
#endif

// ── DEC axis (Y socket) ──────────────────────────────────────────────────────
#ifndef DEC_STEP_PIN
    #define DEC_STEP_PIN PE0
#endif
#ifndef DEC_DIR_PIN
    #define DEC_DIR_PIN PB9
#endif
#ifndef DEC_EN_PIN
    #define DEC_EN_PIN PE1  // active LOW
#endif
#ifndef DEC_SERIAL_PORT_TX
    #define DEC_SERIAL_PORT_TX PD7
#endif
#ifndef DEC_SERIAL_PORT_RX
    #define DEC_SERIAL_PORT_RX PD7
#endif
#ifndef DEC_DRIVER_ADDRESS
    #define DEC_DRIVER_ADDRESS 0b00
#endif

// ── AZ axis (Z1 socket) ──────────────────────────────────────────────────────
#ifndef AZ_STEP_PIN
    #define AZ_STEP_PIN PB5
#endif
#ifndef AZ_DIR_PIN
    #define AZ_DIR_PIN PB4
#endif
#ifndef AZ_EN_PIN
    #define AZ_EN_PIN PB8  // active LOW
#endif
#ifndef AZ_SERIAL_PORT_TX
    #define AZ_SERIAL_PORT_TX PD4
#endif
#ifndef AZ_SERIAL_PORT_RX
    #define AZ_SERIAL_PORT_RX PD4
#endif
#ifndef AZ_DRIVER_ADDRESS
    #define AZ_DRIVER_ADDRESS 0b00
#endif

// ── ALT axis (E0 socket) ─────────────────────────────────────────────────────
#ifndef ALT_STEP_PIN
    #define ALT_STEP_PIN PD6
#endif
#ifndef ALT_DIR_PIN
    #define ALT_DIR_PIN PD3
#endif
#ifndef ALT_EN_PIN
    #define ALT_EN_PIN PB3  // active LOW
#endif
#ifndef ALT_SERIAL_PORT_TX
    #define ALT_SERIAL_PORT_TX PD9
#endif
#ifndef ALT_SERIAL_PORT_RX
    #define ALT_SERIAL_PORT_RX PD9
#endif
#ifndef ALT_DRIVER_ADDRESS
    #define ALT_DRIVER_ADDRESS 0b00
#endif

// ── FOCUS axis (E1 socket, used only with FOCUS_DRIVER_TYPE DRIVER_TYPE_TMC2209_UART) ─
#ifndef FOCUS_STEP_PIN
    #define FOCUS_STEP_PIN PD15
#endif
#ifndef FOCUS_DIR_PIN
    #define FOCUS_DIR_PIN PA1
#endif
#ifndef FOCUS_EN_PIN
    #define FOCUS_EN_PIN PA3  // active LOW
#endif
#ifndef FOCUS_SERIAL_PORT_TX
    #define FOCUS_SERIAL_PORT_TX PD8
#endif
#ifndef FOCUS_SERIAL_PORT_RX
    #define FOCUS_SERIAL_PORT_RX PD8
#endif
#ifndef FOCUS_DRIVER_ADDRESS
    #define FOCUS_DRIVER_ADDRESS 0b00
#endif

// All drivers use software serial (TIM7).
#define SW_SERIAL_UART 1

#ifndef R_SENSE
    #define R_SENSE 0.11f  // common TMC2209 StepStick modules
#endif

// ── LCD (USE_LCD_UI 1): ST7920 12864 on EXP1 + EXP2 ─────────────────────────
// EXP1: 1 beeper PC5, 2 click PE13, 3 LCD data PD13, 4 LCD CS PC6, 5 LCD SCK PE14, 9 GND, 10 5 V.
// EXP2: 3 encoder A PE8, 5 encoder B PE11.
#ifndef LCD_CS_PIN
    #define LCD_CS_PIN PC6
#endif
#ifndef LCD_SCK_PIN
    #define LCD_SCK_PIN PE14
#endif
#ifndef LCD_DATA_PIN
    #define LCD_DATA_PIN PD13
#endif
#ifndef KNOB_A_PIN
    #define KNOB_A_PIN PE8  // EXTI line 8
#endif
#ifndef KNOB_B_PIN
    #define KNOB_B_PIN PE11  // EXTI line 11
#endif
#ifndef KNOB_CLICK_PIN
    #define KNOB_CLICK_PIN PE13  // active low
#endif
#ifndef BEEPER_PIN
    #define BEEPER_PIN PC5
#endif

// ── Supply sense (SUPPLY_SENSE, off in the example): bed thermistor input TB ─
#ifndef SUPPLY_SENSE_PIN
    #define SUPPLY_SENSE_PIN PC0
#endif

// ── Serial ports ─────────────────────────────────────────────────────────────
#ifndef DEBUG_SERIAL_PORT
    #define DEBUG_SERIAL_PORT Serial
#endif
#ifndef BRIDGE_SERIAL_PORT
    #define BRIDGE_SERIAL_PORT Serial1  // WIFI header, USART1
#endif
#ifndef BRIDGE_SERIAL_BAUDRATE
    #define BRIDGE_SERIAL_BAUDRATE 115200
#endif

// ── Stock OAE mechanics (mount defaults shared by every OAFE board) ──────────
#include "../OAFE_COMMON/oae_mechanics.hpp"
