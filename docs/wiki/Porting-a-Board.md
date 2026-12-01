# Porting OAFE to a new board

*This page mirrors [docs/porting-a-board.md](https://github.com/birkanozer/oafe/blob/dev/docs/porting-a-board.md) in the repository.*

Step-by-step for a person or an LLM working alone: add a controller board (a 32-bit 3D printer board) or a bridge +
camera board (ESP32-S3). Follow it in order; every file name is exact. The worked example is the MKS Robin E3 v1.1,
the board OAFE was written on. Option names: [Configuration](Configuration). Board list and statuses: [Supported Boards](Supported-Boards).

## Never

- **Never flash a board that is not on its 12/24 V supply.** An ST-Link alone back-powers it at ~2 V.
- **Never overwrite a factory backup** (`backup/robin_e3_factory_full.bin` is the only copy of the Robin's). Read and
  save the new board's flash first (`openocd ... flash read_bank`), keep it outside the repo.
- **Never copy code from Marlin, Klipper or other firmware**, and never copy their pins files. Pin *numbers* are facts:
  read them from the vendor's schematic, pin diagram or vendor-published firmware, cross-check with a second source
  where one exists (Klipper's sample configs are a good one), and write the file yourself. Cite the sources at the top
  of the pins file, and say which pins have only one source and which are inferred.
- **Never guess a pin.** A pin you cannot confirm stays undefined; the build's validation then fails or the feature
  stays off. Wrong pins can short a driver or the MCU.
- **Never run a 28BYJ-48 or any small motor on a driver's VREF current**: TMC2209 UART boards need
  `UART_CONNECTION_TEST_TXRX 1` (a silent driver is disabled), standalone drivers need their pot set first.
- Never commit a user's local config (`Configuration_local_*.hpp` and `Configuration_bridge_local.hpp` are git-ignored).

## Part A: a controller board

### A1. Qualify the board (stop if it fails)

Check, from the vendor's schematic or pin diagram:

1. **MCU** supported by STM32duino (`.pio-core/packages/framework-arduinoststm32/variants/`) and a PlatformIO board
   for it (`.pio-core/platforms/ststm32/boards/`, e.g. `genericSTM32F103RC.json`). Cortex-M3/M4 only for now (the LCD
   uses the DWT cycle counter); STM32F1 boards also get the crystal clock setup (`src/adapters/RobinClock.cpp`).
   Stay on the pinned platform (`ststm32@20.0.0`): never install another one.
2. **At least two TMC2209 drivers in UART mode** (RA and DEC; AZ and ALT need two more). Note the UART wiring: one pin
   per driver (single wire, address 0 each, like the Robin E3) or one shared bus with addresses (like the SKR Mini E3
   V2: TX and RX pins, addresses set by MS1/MS2 straps).
3. **A free hardware UART on a header** for the bridge (3.3 V levels): TFT, WIFI or a spare serial header. Not the
   one wired to a USB-serial chip.
4. **How the PC connects**: a USB-serial chip on a UART (Robin E3: CH340 on USART1) or native USB (SKR, Robin Nano:
   `PIO_FRAMEWORK_ARDUINO_ENABLE_CDC`, plus `USBD_ATTACH_PIN` when the board switches the D+ pull-up).
5. **LCD header** with the ST7920 lines (CS, SCK, data), an encoder (A, B on two different EXTI line numbers, i.e.
   different pin numbers), click and beeper. Pins shared with the PC's UART cannot also be the PC port.
6. **I2C pins** reachable for the MPU-6050 (optional; without them no auto-level or RA home, settings go to flash).
7. **Vendor bootloader** size (the SD-card updater): the image is linked behind it.

### A2. Board id

`firmware/robin/Constants.hpp`: add `#define BOARD_STM32_<VENDOR>_<BOARD> 30xx` (next free number in 3000-3999). The
range makes `OAFE_STM32` true, which turns on every OAFE extension (settings table, `:X` commands, LCD UI, level,
bridge link). Code that is not board-specific tests `OAFE_STM32`, never a board id.

### A3. Pins file

Create `firmware/robin/boards/STM32_<VENDOR>_<BOARD>/pins_<VENDOR>_<BOARD>.hpp`. Copy the *structure* of
`boards/STM32_MKS_ROBIN_E3/pins_MKS_ROBIN_E3.hpp` (our own file) and fill in:

- Header: board, MCU, status "built, NOT tested", source URLs (vendor schematic / pin diagram + one cross-check),
  socket mapping (X -> RA, Y -> DEC, Z -> AZ, E -> ALT is the convention), TMC UART wiring, serial ports, LCD header.
- Every pin inside `#ifndef NAME ... #endif` (the user's config may override it).
- Steppers: `<AXIS>_STEP_PIN`, `_DIR_PIN`, `_EN_PIN` for RA, DEC, AZ, ALT (and FOCUS if a socket is spare).
- TMC UART: `<AXIS>_SERIAL_PORT_TX` / `_RX` (equal for single wire), `<AXIS>_DRIVER_ADDRESS`, `#define SW_SERIAL_UART 1`,
  `R_SENSE` (0.11 for on-board TMC2209 and StepStick modules; check the schematic).
- `I2C_SCL_PIN` / `I2C_SDA_PIN` only if confirmed. LCD: `LCD_CS_PIN`, `LCD_SCK_PIN`, `LCD_DATA_PIN`, `KNOB_A_PIN`,
  `KNOB_B_PIN`, `KNOB_CLICK_PIN`, `BEEPER_PIN`. Optional `SUPPLY_SENSE_PIN` (a thermistor input).
- Serial: `DEBUG_SERIAL_PORT Serial`, `BRIDGE_SERIAL_PORT SerialN`, `BRIDGE_SERIAL_BAUDRATE 115200`.
- Last line: `#include "../OAFE_COMMON/oae_mechanics.hpp"` (stock OAE mechanics).

Then add it to `firmware/robin/Configuration.hpp` (the `#elif (BOARD == ...)` list of pins files).

### A4. User config template

Copy `Configuration_local_examples/Configuration_local_skr_mini_e3_v2.hpp` to
`Configuration_local_examples/Configuration_local_<board>.hpp`. Change `BOARD`, the header (status, env, how to flash),
`USE_GYRO_LEVEL` (0 without I2C), `SUPPLY_SENSE` (0 unless tested), `ENCODER_INVERT` for its LCD. Keep one
`#define` per line. Add two lines to `firmware/robin/LocalConfiguration.hpp` (the local file first, then the example),
and the local file's name to its `OAFE_RELEASE` check (a release build refuses any git-ignored local file). Add the board
to `CONTROLLERS` in `tools/installer.py`.

### A5. PlatformIO env

In `firmware/robin/platformio.ini` add `[env:<board>]` extending `env:robin_e3`: `board = ...`,
`board_build.flash_offset` and `board_upload.offset_address` behind the vendor bootloader, and `build_flags` =
`${env.build_flags}`, `-Wno-deprecated-declarations`, `-D BOARD=...`, `-D TIMER_SERIAL=TIM7`, `-D TIMER_TONE=TIM4`,
the serial flags (native USB: `-D PIO_FRAMEWORK_ARDUINO_ENABLE_CDC`; the bridge UART: `-D ENABLE_HWSERIALn` unless the
variant's default `SERIAL_UART_INSTANCE` already enables it, and `-D PIN_SERIALn_RX=.. -D PIN_SERIALn_TX=..`),
`-D SERIAL_RX_BUFFER_SIZE=256`. Add the env to `BOARDS` in `tools/build_boards.sh`.

### A6. Build

From `firmware/robin`: `../../.venv/Scripts/pio.exe run -e <board>`. Fix errors in the pins file or env, not by
editing shared code; a real MCU difference gets a narrow guard (`#if defined(STM32F1xx)`, `#if defined(I2C_SDA_PIN)`).
Then `bash tools/gate.sh` from the repo root (it runs `tools/build_boards.sh`) and check `robin_e3` still builds to the
same size.

### A7. Docs

[Supported Boards](Supported-Boards) and the README's "Supported boards" table (status "Built, not tested"), [Configuration](Configuration) if a
new option appeared, `CHANGELOG.md` [Unreleased]. [docs/wiring.md](https://github.com/birkanozer/oafe/blob/dev/docs/wiring.md) stays the Robin E3's wiring: for a new board the
pins file header is its wiring note until someone wires one up (then add a section).

### A8. Bench test (with the user, board on its supply)

Without motors:
1. Read and save the factory flash. Flash the image (SD card bootloader or ST-Link at the env's offset).
2. USB serial at `SERIAL_BAUDRATE`: `:GVP#` answers; the boot log (debug build) shows the clock and EEPROM type.
3. LCD draws, the knob moves the cursor both ways (else `ENCODER_INVERT`), click and beeper work.
4. Settings > Drivers: every enabled driver answers on UART (a silent one is disabled). Change a setting, power-cycle:
   it is kept.
5. Bridge cable: the bridge's page shows the mount status; `:XN` and `:XU` replies appear (phone connected).
6. MPU-6050 (if fitted): Settings > Level shows angles.

With motors (one at a time, low current first, mount free to move):
7. Each axis jogs both ways from the LCD and the phone; direction right (else `<AXIS>_INVERT_DIR`).
8. STOP from the LCD, the phone and `:Q#` halts every axis at once.
9. Tracking runs at the right rate (RA steps/deg, `:XGR#`); a GoTo arrives; the software limits stop RA and DEC.
10. Drivers stay cool after 30 minutes at run current.

Report every step in an issue with the "Board report" template (`.github/ISSUE_TEMPLATE/board-report.md`): it is
the evidence for the status moves in [Supported Boards](Supported-Boards#how-a-board-gets-on-the-list-and-moves-up) ("How a board gets on the list and moves up").

## Part B: a bridge + camera board

1. **Qualify**: ESP32-S3 with **8 MB PSRAM** (stacking and solving need it), a DVP camera port, a microSD slot, native
   USB, and 2 free GPIOs for the controller UART plus 4 for the focus ULN2003 that are not camera, flash/PSRAM, strap
   or boot-log pins (GPIO43 carries the ROM boot log).
2. **Board file**: copy `firmware/esp32/include/boards/esp32s3_cam.hpp` to `include/boards/<board>.hpp`; set every
   `OAFE_*_PIN` from the vendor's schematic or camera example (cite it), `-1` for an unwired camera line.
3. **Select it**: in `include/BridgeBoard.hpp` add `#define OAFE_BRIDGE_BOARD_<BOARD> n` and its `#elif` include. In
   `firmware/esp32/platformio.ini` add an env extending `env:esp32s3cam` with `board`, flash size, PSRAM type and
   `-DOAFE_BRIDGE_BOARD=OAFE_BRIDGE_BOARD_<BOARD>` (the XMC bootloader patch applies only to that flash chip: check
   whether the new board needs it).
4. **Build**: `../../.venv/Scripts/pio.exe run -e <env>` and the native tests (`pio test -e native`).
5. **Bench**: flash over USB (Robin cable unplugged), the access point `OAFE-Bridge` appears, the page loads, live view
   streams, a capture lands on the card, the focus motor turns both ways, the controller link answers.
6. **Docs**: [Supported Boards](Supported-Boards), the README table, `CHANGELOG.md`.

## Worked example: the MKS Robin E3 v1.1

- A1: STM32F103RCT6 (`genericSTM32F103RC`); 4 on-board TMC2209, one single-wire UART pin each (PC7, PD2, PC12, PC11);
  USART2 (PA2/PA3) free for the bridge; CH340 on USART1 (PA9/PA10) for the PC; the "Ender-3 EXP1" header carries the
  ST7920 (PA5 CS, PA6 SCK, PA4 data), encoder PB11/PB0 (EXTI 11 and 0), click PC3, beeper PC1; AT24C32 on I2C PB6/PB7
  (the MPU-6050 joins it); the factory bootloader was overwritten (flashed at 0x08000000, backup kept).
- A2: `BOARD_STM32_MKS_ROBIN_E3 3001`. A3: `boards/STM32_MKS_ROBIN_E3/pins_MKS_ROBIN_E3.hpp` (X -> RA, Y -> DEC,
  Z -> AZ, E -> ALT, ULN2003 groups for a fallback focus, supply sense on PA1). A4:
  `Configuration_local_examples/Configuration_local_robin_e3.hpp`. A5: `[env:robin_e3]` (`SERIAL_UART_INSTANCE=1` and
  `PIN_SERIAL_RX/TX` keep `Serial` on USART1, `ENABLE_HWSERIAL2` gives `Serial2` for the bridge). A7: [docs/wiring.md](https://github.com/birkanozer/oafe/blob/dev/docs/wiring.md).

## Checklist

- [ ] Board qualifies (A1): MCU, >= 2 TMC2209 UART, free bridge UART, PC link, LCD header, I2C (optional), bootloader.
- [ ] Vendor source for every pin plus a cross-check where one exists, cited in the pins file header (single-source and
  inferred pins named); unconfirmed pins left undefined.
- [ ] `Constants.hpp` id in 3000-3999; `Configuration.hpp` pins include; `LocalConfiguration.hpp` two lines.
- [ ] Pins file with `#ifndef` around every pin and the mechanics include last.
- [ ] Example config with one `#define` per line, `UART_CONNECTION_TEST_TXRX 1`.
- [ ] Env in `platformio.ini` and in `tools/build_boards.sh`; it builds; `bash tools/gate.sh` passes; `robin_e3` size unchanged.
- [ ] [Supported Boards](Supported-Boards), README table, [Configuration](Configuration) (new options), `CHANGELOG.md` updated.
- [ ] Nothing copied from GPL firmware; no backup overwritten; nothing flashed without the supply.
- [ ] Bench test (A8), reported in a "Board report" issue, before the status leaves "Built, not tested".
- [ ] Moving to "Under testing": the board's line in `tools/release_matrix.txt`; `bash tools/build_release.sh` builds it
  and its image passes the leak scan.
