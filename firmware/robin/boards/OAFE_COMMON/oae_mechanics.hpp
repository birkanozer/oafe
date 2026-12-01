/**
 * @brief Stock OpenAstroExplorer (OAE) mechanics: the defaults every OAFE controller board shares.
 *
 * Included at the end of each OAFE pins file (boards/STM32_*), so these defaults sit exactly where the Robin E3 pins
 * file had them. They describe the mount, not the board: change them in your Configuration_local_<board>.hpp (a
 * value defined there wins, every line below is #ifndef). Same values as boards/ESP32_ESP32DEV/pins_OAE_V1.hpp.
 * docs/configuration.md lists them.
 */

#pragma once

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
