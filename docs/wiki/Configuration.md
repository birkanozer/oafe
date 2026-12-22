# Configuration

*This page mirrors [docs/configuration.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/configuration.md) in the repository.*

Marlin-style compile-time configuration for both boards: one obvious file per side, every option commented, sane
defaults, one `#define` per line. Change a value, rebuild, flash. Values the phone or LCD can change at runtime
(Settings > Motors, Network) take the compile-time value as their **default** and keep what you set there
(stored on the board); `:XFR#` (factory reset) goes back to the compile-time defaults.

## Setup stored on the board (kept across updates)

The board profile (pins, MCU, which driver objects exist, the LCD hardware) is compile-time: **one official image per
supported board**. Your **setup** is stored on the board (the LCD Settings block, EEPROM) and is **never overwritten
by an update**: the compile-time values below are only its **first-boot defaults** (and what `:XFR#` goes back to). A
board in the field keeps every saved row when it updates; a row new in that version starts at the build's default.
Change them on the LCD (Settings) or the phone (Settings), both made from the one settings table.

| Setting (LCD / phone key) | First-boot default from | Where |
| --- | --- | --- |
| Motor currents, hold, chopper mode, direction (invert), speed, acceleration, backlash (`racur` ... `altbl`) | the `*_MOTOR_CURRENT_RATING`, `*_HOLD_PERCENT`, `*_UART_STEALTH_MODE`, `*_STEPPER_SPEED`, `*_ACCELERATION`, `*_BACKLASH_DEFAULT` options | Settings > Motors > axis |
| Steps per degree, the gear ratio (`rasteps`, `decsteps`) | `RA_STEPPER_SPR`, `RA_WHEEL_CIRCUMFERENCE`, `DEC_STEPPER_SPR`, `DEC_TRANSMISSION` and the slew microsteps | Settings > Motors > RA / DEC |
| RA limits left / right (`RA_LIMIT_LEFT` / `RIGHT`), tracking limit, ring end (`raliml`, `ralimr`, `ratrklim`, `raphys`, 0.01 h) | `RA_LIMIT_LEFT`, `RA_LIMIT_RIGHT`, `RA_TRACKING_LIMIT`, `RA_PHYSICAL_LIMIT` | Settings > Motors > RA |
| DEC limits up / down (`declimu`, `declimd`, degrees) | `DEC_LIMIT_UP`, `DEC_LIMIT_DOWN` (the mount's own stored limits, `:XSDLU`/`:XSDLL`, mirrored) | Settings > Motors > DEC |
| AZ and ALT limits, degrees each way from home (`azlim`, `altlim`; a move past them is refused) | their table default, 5 (no compile-time option) | Settings > Motors > AZ / ALT |
| Load check baseline of RA and DEC, + and - direction (`raloadf`, `raloadr`, `decloadf`, `decloadr`; cleared by a change of that axis's current, steps or direction) and the supply voltage it was taken at (`loadsupply`, shown nowhere) | none: saved from a load check | Settings > Motors > RA / DEC |
| Start tracking once setup is ready (`trackboot`) | `TRACK_ON_BOOT` | Settings > System |
| Knob direction (`knobinv`) | `ENCODER_INVERT` | Settings > System |
| LCD language (`lang`) | slot 0 (`OAC_LCD_LANG1`) | Settings |
| Minimum altitude, beep, supply voltage, Own WiFi | their table defaults, `SUPPLY_VOLTAGE` | Settings, Network |

The MPU-6050 level rows of v0.17/v0.18 (`lvlalt`, `lvlra`, `lvltol`, `lvldec`, `mpu`) are retired: they keep their place
in the stored block (so every other row loads as before after the update) and are shown nowhere.

The Language row stores a slot, not a language: slots 0 and 1 are always `OAC_LCD_LANG1` and `OAC_LCD_LANG2` (as in
the two-language builds), then `OAC_LCD_LANG3..5`; swapping LANG1 and LANG2 in a custom build swaps the language shown.

**Stays compile-time, and why:**

- Which axes exist (`*_STEPPER_TYPE`), the driver types (`*_DRIVER_TYPE`) and `UART_CONNECTION_TEST_TXRX`: they decide
  which driver and stepper objects are built and how their pins are set up at boot; a runtime switch would leave pins
  and UART buses half configured.
- Microstepping (`RA_SLEW_MICROSTEPPING`, `RA_TRACKING_MICROSTEPPING`, `DEC_SLEW_MICROSTEPPING`, `DEC_GUIDE_MICROSTEPPING`,
  `AZ_/ALT_MICROSTEPPING`): used in about 90 places, including the stepper interrupt's slew/track mode switch and the
  stored steps normalisation; the steps-per-degree rows already cover a different gear.
- `USE_GPS` (a serial port and its parser), `USE_LCD_UI`, `FOCUS_ON_IRIS`, `SUPPLY_SENSE`: they add or remove code and pin modes.
- Pins, serial ports and baud rates, `R_SENSE`, the LCD and knob hardware (`LCD_*`, `KNOB_*`, `ENCODER_COUNTS_PER_DETENT`,
  `BEEPER_PIN`): board facts.
- The coil resistances and the AZ/ALT rod pitch and correction factor: rarely changed engineering values (AZ/ALT have no
  steps row because their tens of thousands of steps per degree do not fit the 4-digit `:XCS`).

## Where things live

| What | Controller (`firmware/motus/`) | OAC Iris (the camera module) (`firmware/iris/`) |
| --- | --- | --- |
| Your settings (edit this) | `Configuration_local_<board>.hpp` (includes the example, then your overrides; git-ignored) | `include/Configuration_iris_local.hpp` (git-ignored) |
| Committed example / defaults | `Configuration_local_examples/Configuration_local_<board>.hpp` | `include/Configuration_iris.hpp` |
| Board pins (electrical facts) | `boards/STM32_<BOARD>/pins_<BOARD>.hpp` | `include/boards/<board>.hpp` |
| Mount mechanics defaults (stock OAE) | `boards/OAC_COMMON/oae_mechanics.hpp` | (mirrors: `OAC_RA_*_LIMIT_H`) |
| Board selection | PlatformIO env sets `-D BOARD=BOARD_STM32_...` | PlatformIO env sets `-D OAC_IRIS_BOARD=...` |
| Engineering defaults (rarely touched) | `Configuration.hpp`, `Configuration_adv.hpp` | `include/IrisConfig.hpp` |

Order on the controller: your local file is read first (`LocalConfiguration.hpp`; without it, the committed example of
the env's board), then `Configuration.hpp` and the board's pins file, then `Configuration_adv.hpp`. Every default
after your file is `#ifndef`, so **any option defined in your file wins**, including a pin. On Iris,
`Configuration_iris_local.hpp` is read first, then `Configuration_iris.hpp`'s `#ifndef` defaults, then the board
file (also `#ifndef`).

**Why OAT's pins-file scheme, not a new `boards/<vendor>_<board>/pins.hpp` tree:** upstream OAT already picks a pins
file by `BOARD` in `Configuration.hpp` and a local file by board in `LocalConfiguration.hpp`. Adding boards the same way
keeps the diff to upstream files at one line per board, so upstream merges stay easy, and an OAT user finds things where
they expect them. On Iris the board file is new (there was none): `include/boards/<board>.hpp` picked in
`include/IrisBoard.hpp`, so the `cfg::k...` names the code uses did not change.

## For the installer (script contract)

- Controller: `firmware/motus/Configuration_local_<board>.hpp` is a small file that first
  `#include "Configuration_local_examples/Configuration_local_<board>.hpp"` (the committed example), then holds only
  the values that differ from it, each as `#undef NAME` + `#define NAME value`, in a block marked
  `// ---- Set by the installer (tools/installer.py) ----`. Lines a person adds between the `#include` and that block
  stay. No file is written while every value equals the example, and later fixes to the example still reach the build.
  An older full copy of the example is converted on request (its own edits kept, the old file backed up). Board file
  names: `robin_e3`, `skr_mini_e3_v2`, `skr_mini_e3_v1_2`, `robin_nano_v3`; the env has the same name.
- Iris: write `firmware/iris/include/Configuration_iris_local.hpp` with only the `#define`s that differ from
  `Configuration_iris.hpp` (strings in double quotes).
- Lines are `#define NAME value` with optional `// comment`; never two options on one line. Units are in the comments.
- The LCD languages are two value lines like any other option
  (`#define OAC_LCD_LANG1 en`, `#define OAC_LCD_LANG2 tr`); write `none` as LANG2 for a one-language LCD.

## Build options (`platformio.ini`)

| Option | Default | Meaning |
| --- | --- | --- |
| `custom_oac_lto` | 1 (all STM32 envs) | link-time optimisation (`scripts/oac_lto.py`): `-flto` on every compile (sketch, Arduino core, libraries) and the link, at the env's `-O2`. `0` builds without it |

The STM32 envs build at `-O2` (upstream OAT's choice: `[env]` unflags the framework's `-Os`). Measured on robin_e3
(2026-12-01): `-O2` 185.6 KB, `-O2` + LTO 185.6 KB, `-Os` 152.1 KB, `-Os` + LTO 139.3 KB. `-Os` is not switched on
because it slows the stepper interrupt path; try it only with a bench test of tracking and slews.

## Controller options (`Configuration_local_<board>.hpp`)

Defaults are the Robin E3 example's values.

| Option | Default | Meaning |
| --- | --- | --- |
| `BOARD` | per file | `BOARD_STM32_MKS_ROBIN_E3`, `BOARD_STM32_BTT_SKR_MINI_E3_V2`, `BOARD_STM32_BTT_SKR_MINI_E3_V1_2`, `BOARD_STM32_MKS_ROBIN_NANO_V3` (must match the env) |
| `OAE` | defined | OpenAstroExplorer mechanics and limits (keep) |
| `NORTHERN_HEMISPHERE` | 1 | 1 north, 0 south |
| `DISPLAY_TYPE`, `INFO_DISPLAY_TYPE` | NONE | OAT's own displays; OAC uses its LCD UI instead (keep NONE) |
| `USE_GPS` | 0 | OAT GPS module (the phone gives the site) |
| `USE_GYRO_LEVEL` | 0 (unset) | upstream OAT's gyro; not supported on the OAC boards (the MPU-6050 level was removed in v0.19): leave it unset. A local file from v0.18 or earlier (a full copy of the old Robin E3 / SKR V2 example, or your own line) that still sets it to 1 stops the build with upstream's "Unsupported gyro configuration": delete the line, or run the installer, which removes it |
| `RA_/DEC_/AZ_/ALT_/FOCUS_STEPPER_TYPE` | ENABLED (focus NONE) | `STEPPER_TYPE_ENABLED` or `STEPPER_TYPE_NONE` |
| `RA_/DEC_/AZ_/ALT_/FOCUS_DRIVER_TYPE` | TMC2209_UART (focus NONE) | `DRIVER_TYPE_TMC2209_UART`, `_TMC2209_STANDALONE`, `_A4988_GENERIC`, `_ULN2003` (focus, Robin E3 only), `_NONE` |
| `UART_CONNECTION_TEST_TXRX` | 1 | a driver that does not answer on UART is disabled (required for AZ/ALT/focus on UART) |
| `RA_/DEC_/AZ_/ALT_INVERT_DIR` | 0 | 1 flips the axis direction (Settings > Motors > Invert flips it again at runtime) |
| `RA_/DEC_MOTOR_CURRENT_RATING` | 1000 | motor rating, mA **peak** (RMS = /1.414) |
| `RA_/DEC_OPERATING_CURRENT_SETTING` | 100 | % of the rating used |
| `RA_/DEC_MOTOR_COIL_RESISTANCE` | 2.9 / 6.3 | ohms, stealthChop start value |
| `RA_/DEC_HOLD_PERCENT` | 30 | % of run current at standstill (50 before v0.20; a board that already stored its Hold rows keeps them) |
| `RA_/DEC_UART_STEALTH_MODE` | 1 | 1 stealthChop, 0 spreadCycle |
| `RA_SLEW_MICROSTEPPING`, `RA_TRACKING_MICROSTEPPING` | 8, 256 | RA microsteps slewing / tracking |
| `DEC_SLEW_MICROSTEPPING`, `DEC_GUIDE_MICROSTEPPING` | 16, 256 | DEC microsteps slewing / guiding |
| `RA_/DEC_STEPPER_SPEED`, `_ACCELERATION` | 1200/1300, 6000 | full steps/s, steps/s^2 |
| `AZ_/ALT_MOTOR_CURRENT_RATING`, `_OPERATING_CURRENT_SETTING` | 230, 100 | bipolar-modded 28BYJ-48, mA peak and % |
| `AZ_/ALT_MOTOR_HOLD_SETTING`, `AZ_/ALT_ALWAYS_ON` | 30, 0 | hold % and keep-energised |
| `AZ_/ALT_COIL_RESISTANCE_OHM` | 42 | full bipolar coil, ohms |
| `AZ_/ALT_STEPPER_SPR`, `AZ_/ALT_MICROSTEPPING` | 2048, 16 | steps per output turn, microsteps |
| `AZ_/ALT_STEPPER_SPEED`, `_ACCELERATION` | 400/200 x16, 200/100 x16 | microsteps/s, microsteps/s^2 |
| `AZ_/ALT_CORRECTION_FACTOR`, `AZ_/ALT_ROD_PITCH` | 1.0, 0.5 / 1.25 | gearbox calibration, mm per rod turn |
| `FOCUS_STEPPER_SPR`, `FOCUS_MICROSTEPPING`, `FOCUS_STEPPER_SPEED`, `FOCUS_STEPPER_ACCELERATION`, `FOCUSER_ALWAYS_ON` | 4096, 1, 800, 1000, 0 | fallback focus on the controller |
| `FOCUS_ON_IRIS` | 1 | the LCD's Focus axis drives Iris's focus motor (`:XNF`) |
| `FOCUS_STEPS_PER_MM_X10` | 8192 | the controller's own focus motor: steps per mm of drawtube, times 10, for the Focus sizes in mm (LCD Adjust, `:XCM3`); assumed (4096 * 4 / 20 mm) until measured. Iris's focus has its own settings (phone Focus card) |
| `RA_STEPPER_SPR`, `RA_WHEEL_CIRCUMFERENCE` | 200*9, 704.97 | RA gear (mechanics file) |
| `DEC_STEPPER_SPR`, `DEC_TRANSMISSION` | 200*50*4.5, 1.0 | DEC gear (mechanics file) |
| `RA_LIMIT_LEFT`, `RA_LIMIT_RIGHT`, `RA_TRACKING_LIMIT`, `RA_PHYSICAL_LIMIT` | 5, 7, 6.75, 7 | software limits, hours from home: first-boot defaults of the RA limit rows |
| `DEC_LIMIT_UP`, `DEC_LIMIT_DOWN` | 135, 135 | software limits, degrees from home: first-boot defaults of the DEC limit rows |
| `RA_/DEC_/AZ_/ALT_BACKLASH_DEFAULT` | 0 | backlash default in motor steps (Settings > Motors > Backlash) |
| `TRACK_ON_BOOT` | 0 | start tracking once, when date and time, site and home are set after power-on: first-boot default of Settings > System > Start track |
| `SUPPLY_VOLTAGE` | 24 | 12, 15, 20 or 24 V (LCD Settings too) |
| `SUPPLY_SENSE` | 1 (Robin E3), 0 (others) | supply divider on the pins file's `SUPPLY_SENSE_PIN`; `SUPPLY_SENSE_RTOP/RBOT/RPULL/CAL` in `Configuration_adv.hpp` |
| `USE_LCD_UI` | 1 | OAC's LCD UI (ST7920 128x64 + knob); the settings table lives in it |
| `OAC_LCD_LANG1` .. `OAC_LCD_LANG5` | en, tr, fr, de, es | the LCD's languages, in the Language row's order: `en`, `tr`, `fr`, `de` or `es` (`firmware/motus/src/core/ui/lang/<code>.hpp`). Official images carry all five (measured on robin_e3: 8.4 KB more than en + tr, 197.3 KB of the 238 KB app area). A custom build may trim: `none` for LANG3..5 drops them; `OAC_LCD_LANG2 none` = one language and no Language row (LANG3..5 ignored). English is always linked (the phone's `:XCL` rows carry it) |
| `ENCODER_INVERT`, `ENCODER_COUNTS_PER_DETENT` | 1, 4 | knob direction (first-boot default of Settings > System > Knob invert) and counts |
| `BEEP_TONE_HZ`, `BEEP_SCALE_PERCENT`, `LCD_SPI_HALF_PERIOD_NS` | 6000, 35, 500 | buzzer, LCD clock |
| `SERIAL_BAUDRATE` | 19200 | USB serial (LX200 / ASCOM) |
| `IRIS_SERIAL_BAUDRATE` | 115200 | Iris UART, equal to Iris's `OAC_MOTUS_BAUD` |

### Pins file options (`boards/STM32_<BOARD>/pins_<BOARD>.hpp`, all `#ifndef`)

`<AXIS>_STEP_PIN`, `<AXIS>_DIR_PIN`, `<AXIS>_EN_PIN` (active low), `<AXIS>_DIAG_PIN` (optional),
`<AXIS>_SERIAL_PORT_TX` / `_RX` (TMC UART; equal for single-wire), `<AXIS>_DRIVER_ADDRESS` for AXIS in RA, DEC, AZ,
ALT, FOCUS; `SW_SERIAL_UART` (1: SoftwareSerial on TIM7); `R_SENSE` (ohms); `I2C_SCL_PIN`, `I2C_SDA_PIN` (optional:
the AT24C32 EEPROM; none = settings in flash); `LCD_CS_PIN`, `LCD_SCK_PIN`, `LCD_DATA_PIN`, `KNOB_A_PIN`, `KNOB_B_PIN` (two
different EXTI lines), `KNOB_CLICK_PIN`, `BEEPER_PIN`; `FOCUS_ULN_PIN1..4` (Robin E3 only); `SUPPLY_SENSE_PIN`
(optional); `DEBUG_SERIAL_PORT`, `IRIS_SERIAL_PORT`, `IRIS_SERIAL_BAUDRATE`. The PlatformIO env holds the
MCU-level choices: `board`, the serial port flags (`PIO_FRAMEWORK_ARDUINO_ENABLE_CDC`, `PIN_SERIALn_RX/TX`,
`ENABLE_HWSERIALn`), `TIMER_SERIAL=TIM7`, `TIMER_TONE=TIM4` and the flash offset behind a vendor bootloader.

## Iris options (`include/Configuration_iris_local.hpp`)

| Option | Default | Meaning |
| --- | --- | --- |
| `OAC_AP_SSID` | `"OAC-Iris"` | own access point name, 1..32 chars |
| `OAC_AP_PASS_DEFAULT` | `"oac12345"` | its default password (WPA2, 8..63 chars); the app warns while it is in use |
| `OAC_AP_CHANNEL` | 1 | 1..13 |
| `OAC_HOME_WIFI_SSID`, `OAC_HOME_WIFI_PASS` | `""`, `""` | a home network added once to the saved list at boot (per name: a delete in the app sticks); the installer writes them; local file only (password) |
| `OAC_MDNS_HOST` | `"oac"` | `https://oac.local`; also the name in the certificate, which Iris makes once at first boot |
| `OAC_MOTUS_BAUD` | 115200 | controller link, equal to `IRIS_SERIAL_BAUDRATE` |
| `OAC_FOCUS_ON_IRIS` | 1 | 0: forward `:F...` to the controller's focus |
| `OAC_FOCUS_INVERT` | 0 | focus direction |
| `OAC_FOCUS_SPEED`, `OAC_FOCUS_ACCEL` | 800, 1000 | half steps/s, half steps/s^2 |
| `OAC_FOCUS_MAX_STEPS` | 100000 | focus range 0..this |
| `OAC_RA_PHYSICAL_LIMIT_H` | 7 | must equal the controller's `RA_PHYSICAL_LIMIT` (the polar turn's limit) |
| `OAC_RELEASE_REPO` | `"birkanozer/openastrocam"` | GitHub repo of the signed releases Iris installs |
| `OAC_IRIS_BOARD` | `OAC_IRIS_BOARD_ESP32S3_CAM` | set by the env, picks `include/boards/<board>.hpp` |

### Iris board file (`include/boards/<board>.hpp`, all `#ifndef`)

`OAC_MOTUS_UART_NUM` (1 or 2), `OAC_MOTUS_RX_PIN`, `OAC_MOTUS_TX_PIN`; `OAC_FOCUS_IN1_PIN..IN4_PIN`;
`OAC_CAM_XCLK_PIN`, `_SIOD_`, `_SIOC_`, `_D0_`..`_D7_`, `_VSYNC_`, `_HREF_`, `_PCLK_`, `_PWDN_`, `_RESET_` (`-1` = not
wired); `OAC_CAM_TEMP_PIN` (the camera NTC divider on an ADC1 pin, `-1` = none); `OAC_SD_CMD_PIN`, `OAC_SD_CLK_PIN`,
`OAC_SD_D0_PIN`. Everything else (timeouts, buffers, solver, guider, sockets) is an engineering constant in
`include/IrisConfig.hpp`.
