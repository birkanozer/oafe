/**
 * @brief Pin configuration for the BIGTREETECH SKR Mini E3 V2.0 and V1.2 (STM32F103RCT6, four TMC2209 on board).
 *
 * Status: built, NOT tested on hardware. Check every pin against your board before powering motors
 * (docs/porting-a-board.md, bench checklist).
 *
 * Sources (facts only, nothing copied):
 *  - Vendor (BIGTREETECH) Marlin release for each board (pin facts read from pins_BTT_SKR_MINI_E3_common.h,
 *    pins_BTT_SKR_MINI_E3_V2_0.h, pins_BTT_SKR_MINI_E3_V1_2.h, Configuration.h):
 *    https://github.com/bigtreetech/BIGTREETECH-SKR-mini-E3/tree/master/firmware
 *  - Cross-check (V2.0): Klipper config/generic-bigtreetech-skr-mini-e3-v2.0.cfg (steppers, TMC bus, EXP1 aliases) and
 *    config/sample-lcd.cfg (Ender-3 stock display: which EXP1 pin is CS, SCK, data, encoder, click, beeper).
 *  - Not read: the vendor schematic / pin PDFs in .../hardware (vector text, not extractable here). Check them.
 *  - Inferred, check on the board: the TFT header is USART2 PA2/PA3 (from the vendor's SERIAL_PORT 2 on the V2.0; not
 *    checked for the V1.2), and the V1.2's USB pull-up on PC13 is attached by driving it low (as on the V2.0's PA14).
 *
 * Stepper socket mapping (OAT axis -> socket), as on the Robin E3:
 *   X -> RA, Y -> DEC, Z -> AZ, E -> ALT. Focus: on the ESP32 bridge (FOCUS_ON_BRIDGE), no ULN2003 group here.
 *
 * TMC2209 UART:
 *   V2.0: one shared bus, TX PC10 / RX PC11 (UART4 pins, run as SoftwareSerial on TIM7), addresses X 0, Y 2, Z 1, E 3
 *         (set by the board's MS1/MS2 straps).
 *   V1.2: one single-wire line per driver (TX == RX): X PB15, Y PC6, Z PC10, E PC11, address 0 each.
 *
 * Serial ports:
 *   Serial  = native USB (CDC, PA11/PA12; the env sets USBCON). LX200 / ASCOM / debug.
 *   Serial2 = USART2 on the TFT header (PA2 TX / PA3 RX, 3.3 V, 5 V and GND on the same header) to the ESP32 bridge.
 *   The Ender-3 LCD encoder uses PA9/PA10 (USART1), so USART1 is not available.
 *
 * Ender-3 LCD on EXP1 (the stock 10-pin Ender-3 display cable): ST7920 over software SPI, encoder, click, buzzer.
 */

#pragma once

#if BOARD == BOARD_STM32_BTT_SKR_MINI_E3_V2
    #define SKR_MINI_E3_V2_0 1
    // PA14 (SWCLK) drives the USB D+ pull-up (low = attached; vendor firmware disables the debug port for it, as here):
    // setup() turns SWJ off, so ST-Link works only with "connect under reset".
    #define OAFE_SWJ_DISABLE 1
#else
    #define SKR_MINI_E3_V2_0 0
#endif

// ── RA axis (X socket) ───────────────────────────────────────────────────────
#ifndef RA_STEP_PIN
    #define RA_STEP_PIN PB13
#endif
#ifndef RA_DIR_PIN
    #define RA_DIR_PIN PB12
#endif
#ifndef RA_EN_PIN
    #define RA_EN_PIN PB14  // active LOW
#endif

// ── DEC axis (Y socket) ──────────────────────────────────────────────────────
#ifndef DEC_STEP_PIN
    #define DEC_STEP_PIN PB10
#endif
#ifndef DEC_DIR_PIN
    #define DEC_DIR_PIN PB2
#endif
#ifndef DEC_EN_PIN
    #define DEC_EN_PIN PB11  // active LOW
#endif

// ── AZ axis (Z socket; V2.0 has a second Z socket wired in parallel) ────────
#ifndef AZ_STEP_PIN
    #define AZ_STEP_PIN PB0
#endif
#ifndef AZ_DIR_PIN
    #define AZ_DIR_PIN PC5
#endif
#ifndef AZ_EN_PIN
    #define AZ_EN_PIN PB1  // active LOW
#endif

// ── ALT axis (E socket; PB3/PB4 need JTAG off, done first thing in setup()) ─
#ifndef ALT_STEP_PIN
    #define ALT_STEP_PIN PB3
#endif
#ifndef ALT_DIR_PIN
    #define ALT_DIR_PIN PB4
#endif
#ifndef ALT_EN_PIN
    #define ALT_EN_PIN PD2  // active LOW
#endif

// ── TMC2209 UART ─────────────────────────────────────────────────────────────
#if SKR_MINI_E3_V2_0
    #ifndef RA_SERIAL_PORT_TX
        #define RA_SERIAL_PORT_TX PC10
    #endif
    #ifndef RA_SERIAL_PORT_RX
        #define RA_SERIAL_PORT_RX PC11
    #endif
    #ifndef DEC_SERIAL_PORT_TX
        #define DEC_SERIAL_PORT_TX PC10
    #endif
    #ifndef DEC_SERIAL_PORT_RX
        #define DEC_SERIAL_PORT_RX PC11
    #endif
    #ifndef AZ_SERIAL_PORT_TX
        #define AZ_SERIAL_PORT_TX PC10
    #endif
    #ifndef AZ_SERIAL_PORT_RX
        #define AZ_SERIAL_PORT_RX PC11
    #endif
    #ifndef ALT_SERIAL_PORT_TX
        #define ALT_SERIAL_PORT_TX PC10
    #endif
    #ifndef ALT_SERIAL_PORT_RX
        #define ALT_SERIAL_PORT_RX PC11
    #endif
    #ifndef RA_DRIVER_ADDRESS
        #define RA_DRIVER_ADDRESS 0b00  // X
    #endif
    #ifndef DEC_DRIVER_ADDRESS
        #define DEC_DRIVER_ADDRESS 0b10  // Y
    #endif
    #ifndef AZ_DRIVER_ADDRESS
        #define AZ_DRIVER_ADDRESS 0b01  // Z
    #endif
    #ifndef ALT_DRIVER_ADDRESS
        #define ALT_DRIVER_ADDRESS 0b11  // E
    #endif
#else
    #ifndef RA_SERIAL_PORT_TX
        #define RA_SERIAL_PORT_TX PB15
    #endif
    #ifndef RA_SERIAL_PORT_RX
        #define RA_SERIAL_PORT_RX PB15
    #endif
    #ifndef DEC_SERIAL_PORT_TX
        #define DEC_SERIAL_PORT_TX PC6
    #endif
    #ifndef DEC_SERIAL_PORT_RX
        #define DEC_SERIAL_PORT_RX PC6
    #endif
    #ifndef AZ_SERIAL_PORT_TX
        #define AZ_SERIAL_PORT_TX PC10
    #endif
    #ifndef AZ_SERIAL_PORT_RX
        #define AZ_SERIAL_PORT_RX PC10
    #endif
    #ifndef ALT_SERIAL_PORT_TX
        #define ALT_SERIAL_PORT_TX PC11
    #endif
    #ifndef ALT_SERIAL_PORT_RX
        #define ALT_SERIAL_PORT_RX PC11
    #endif
    #ifndef RA_DRIVER_ADDRESS
        #define RA_DRIVER_ADDRESS 0b00
    #endif
    #ifndef DEC_DRIVER_ADDRESS
        #define DEC_DRIVER_ADDRESS 0b00
    #endif
    #ifndef AZ_DRIVER_ADDRESS
        #define AZ_DRIVER_ADDRESS 0b00
    #endif
    #ifndef ALT_DRIVER_ADDRESS
        #define ALT_DRIVER_ADDRESS 0b00
    #endif
#endif

// All drivers use software serial (TIM7).
#define SW_SERIAL_UART 1

// On-board TMC2209 sense resistors.
#ifndef R_SENSE
    #define R_SENSE 0.11f
#endif

// ── I2C1 (V2.0 only: on-board AT24C32 EEPROM on PB6 SCL / PB7 SDA, also the MPU-6050 bus) ─
// V1.2 has no EEPROM and uses PB6/PB7 for the LCD: no I2C bus, settings go to flash emulation, no MPU-6050.
#if SKR_MINI_E3_V2_0
    #ifndef I2C_SCL_PIN
        #define I2C_SCL_PIN PB6
    #endif
    #ifndef I2C_SDA_PIN
        #define I2C_SDA_PIN PB7
    #endif
#endif

// ── Ender-3 LCD on EXP1 (USE_LCD_UI 1) ───────────────────────────────────────
// EXP1: 1 beeper PB5, 2 click (V2.0 PA15, V1.2 PB6), 3 encoder A PA9, 5 encoder B PA10, 6 LCD SCK PB9, 7 LCD CS PB8,
// 8 LCD data (V2.0 PB15, V1.2 PB7), 9 GND, 10 5 V.
#ifndef LCD_CS_PIN
    #define LCD_CS_PIN PB8
#endif
#ifndef LCD_SCK_PIN
    #define LCD_SCK_PIN PB9
#endif
#ifndef LCD_DATA_PIN
    #if SKR_MINI_E3_V2_0
        #define LCD_DATA_PIN PB15
    #else
        #define LCD_DATA_PIN PB7
    #endif
#endif
#ifndef KNOB_A_PIN
    #define KNOB_A_PIN PA9  // EXTI line 9
#endif
#ifndef KNOB_B_PIN
    #define KNOB_B_PIN PA10  // EXTI line 10
#endif
#ifndef KNOB_CLICK_PIN
    #if SKR_MINI_E3_V2_0
        #define KNOB_CLICK_PIN PA15  // active low
    #else
        #define KNOB_CLICK_PIN PB6  // active low
    #endif
#endif
#ifndef BEEPER_PIN
    #define BEEPER_PIN PB5
#endif

// ── Supply sense (SUPPLY_SENSE, off in the example): bed thermistor input TB, 4.7k pull-up to 3.3 V ─
#ifndef SUPPLY_SENSE_PIN
    #define SUPPLY_SENSE_PIN PC3
#endif

// ── Serial ports ─────────────────────────────────────────────────────────────
#ifndef DEBUG_SERIAL_PORT
    #define DEBUG_SERIAL_PORT Serial
#endif
#ifndef BRIDGE_SERIAL_PORT
    #define BRIDGE_SERIAL_PORT Serial2  // TFT header, USART2
#endif
#ifndef BRIDGE_SERIAL_BAUDRATE
    #define BRIDGE_SERIAL_BAUDRATE 115200
#endif

// ── Stock OAE mechanics (mount defaults shared by every OAFE board) ──────────
#include "../OAFE_COMMON/oae_mechanics.hpp"
