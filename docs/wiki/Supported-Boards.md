# Supported boards

*This page mirrors [docs/boards.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/boards.md) in the repository.*

OAC has two boards: a **controller** (a 32-bit 3D printer board that runs the OAT-based firmware in `firmware/motus/`
and drives the motors) and an **OAC Iris (the camera module) + camera** (an ESP32-S3 camera board running `firmware/iris/`, which links the
controller to your phone and carries the camera). The README's "Supported boards" section shows the same table.

| Status | Meaning |
| --- | --- |
| **Fully supported** | Tested on the bench and under the sky (the project's rig or a reported one); official release images. |
| **Built, not tested** | Pins written from the vendor's published pinout, the firmware builds in the gate (`tools/build_boards.sh`), but nobody has run it on the board yet. Bench-test it first ([Porting a Board](Porting-a-Board), checklist). |
| **Under testing** | Someone is running it on the board now and reporting the bench test; official release images from the next release; expect fixes. |
| **Planned** | Wanted and looks possible; not written yet. |
| **Not planned** | Does not fit (reason given). Upstream OAT may still support it without the OAC extensions. |

## Controller boards

| Board | Vendor | MCU | Role | Status | Env / notes |
| --- | --- | --- | --- | --- | --- |
| Robin E3 v1.1 | MKS (Makerbase) | STM32F103RCT6 | controller | **Fully supported** | `robin_e3`. 4 on-board TMC2209 (UART each), Ender-3 LCD header, AT24C32 EEPROM on I2C. Wiring: [docs/wiring.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/wiring.md). |
| SKR Mini E3 V2.0 | BIGTREETECH | STM32F103RCT6 | controller | Built, not tested | `skr_mini_e3_v2`. 4 on-board TMC2209 on one UART bus (addresses 0-3), Ender-3 LCD on EXP1, Iris on the TFT header (USART2), USB native. SD bootloader kept (image at 0x08007000, `firmware.bin` on the card). |
| SKR Mini E3 V1.2 | BIGTREETECH | STM32F103RCT6 | controller | Built, not tested | `skr_mini_e3_v1_2`. Like V2.0 but one UART pin per driver, no EEPROM and no I2C (settings in flash). |
| Robin Nano V3.x | MKS (Makerbase) | STM32F407VET6 / VGT6 | controller | Built, not tested | `robin_nano_v3`. 5 plug-in sockets (TMC2209 in UART mode), ST7920 12864 on EXP1+EXP2 (Ender-3 LCD needs an adapter), Iris on the WIFI header (USART1), USB native, no I2C (settings in flash). SD bootloader kept (image at 0x0800C000, `Robin_nano_v3.bin`). |
| Robin E3D v1.1 | MKS (Makerbase) | STM32F103RCT6 | controller | Planned | Same MCU and pin map as the Robin E3 with plug-in driver sockets: expected to run `robin_e3` with TMC2209 modules in UART mode; to be checked against the vendor schematic. |
| SKR Mini E3 V3.0 | BIGTREETECH | STM32G0B1RET6 | controller | Planned | Cortex-M0+: the LCD driver's cycle-counter delay (DWT) needs a replacement, and PlatformIO has no generic G0B1RE board (needs a board file). |
| SKR Pico | BIGTREETECH | RP2040 | controller | Planned | Upstream OAT builds for it (`rp2040_skr_pico`, without the OAC extensions); the OAC LCD, storage and clock code is STM32-only so far. |
| Creality v4.2.2 / v4.2.7 | Creality | STM32F103RET6 (or GD32F303) | controller | Not planned (for now) | Standalone TMC2208/TMC2225 (no current control from the settings, no driver check) and one enable line for all drivers (vendor pins: PC3). An Iris UART is the open question: USART1 is the CH340 USB and USART3 seems to be on the LCD connector (to confirm on the schematic). Could be revisited without the LCD or with a spare UART. |
| RAMPS, MKS Gen L, Mega 2560 | various | ATmega2560 | controller | Not planned | 8 KB RAM: too small for the OAC extensions. Upstream OAT supports them. |
| ESP32 DevKit, OAE board v1 | various / OpenAstroTech | ESP32 | controller | Not planned | Upstream OAT's own targets; use upstream OAT on them. |

## Iris + camera boards

| Board | Vendor | MCU | Role | Status | Notes |
| --- | --- | --- | --- | --- | --- |
| ESP32-S3 WROOM CAM | Freenove (and generic clones with the same pinout) | ESP32-S3, 16 MB flash, 8 MB PSRAM | Iris + camera | **Fully supported** | env `esp32s3cam`, pins `firmware/iris/include/boards/esp32s3_cam.hpp`. OV2640/OV5640, microSD (SDMMC 1-bit), OAC Motus (the mount controller) link on GPIO41/42, focus ULN2003 on GPIO1/14/21/47. |
| XIAO ESP32S3 Sense | Seeed Studio | ESP32-S3, 8 MB flash, 8 MB PSRAM | Iris + camera | Planned | Camera and SD on board; few spare GPIOs: the controller UART and the four focus pins need checking. |
| ESP32-CAM | AI-Thinker | ESP32 (not S3), 4 MB PSRAM | Iris + camera | Not planned | Not an S3 (no native USB, less RAM for stacking and solving), and camera + SD take nearly every GPIO: no room for the controller UART and the focus motor. |

**Updates.** The Robin E3 runs the OAC loader (first 16 KB of flash, `docs/loader-protocol.md`): after one ST-Link
install of loader + app, the phone updates it through Iris. The other controller boards keep their vendor
SD-card bootloader and are updated by SD card or ST-Link.

## How a board gets on the list and moves up

A status changes only in a pull request that updates this page, the README table and the wiki's Supported Boards page
together, with the evidence below linked from it. The **maintainer** (the repository owner) decides and merges; a
report from someone with the board is the evidence, not the decision. A board moves one step at a time and can move
back down (a regression found in testing) or to **Not planned** (a blocker, with the reason in the table).

| Move | What it needs | Where |
| --- | --- | --- |
| (new) -> **Planned** | Vendor, MCU, pinout or schematic link, and why it qualifies ([Porting a Board](Porting-a-Board) step A1: drivers on UART, a free UART for Iris, LCD header, flash and RAM). | Issue with the "Board report" template |
| Planned -> **Built, not tested** | A pins file with a vendor source cited for every pin, the board id, the commented example config, an env in `platformio.ini` and in `tools/build_boards.sh`, `bash tools/gate.sh` passing, the docs rows ([Porting a Board](Porting-a-Board) A2-A7). Custom builds only: no official image yet. | Pull request (its template has the checklist) |
| Built, not tested -> **Under testing** | Someone with the board flashed a custom build and started the bench test ([Porting a Board](Porting-a-Board) A8) in a board report. The pull request adds the board's line to [`tools/release_matrix.txt`](https://github.com/birkanozer/openastrocam/blob/dev/tools/release_matrix.txt); the release build passes for it and its image passes the leak scan (`bash tools/build_release.sh`, then the release workflow). From the next release on it has an official image. | Board report + pull request |
| Under testing -> **Fully supported** | Every A8 step reported passing on the board, with the release or commit tested, logs or photos, and a night under the sky (tracking, a GoTo, STOP from the phone and the LCD); no open bug that moves the mount wrongly. | Board report + pull request |

**Official board image or custom build.** An *official image* is built by GitHub Actions from a release tag with the
committed example config (no local file), passes the leak scan, is signed by the maintainer and is attached to the
release ([docs/releasing.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/releasing.md)); `install --release` and Iris's phone update take only these. Only boards with a
line in [`tools/release_matrix.txt`](https://github.com/birkanozer/openastrocam/blob/dev/tools/release_matrix.txt) (Under testing and Fully supported) get one. A *custom build* is what you build on
your own computer from source (the installer or by hand) with your own `Configuration_local_<board>.hpp`, for any
board with an env, "Built, not tested" included. It is not signed: Iris refuses it as a phone update (flash a
custom Iris build over USB), and running it is your own call.

**How each image shows it.** The image header carries an OFFICIAL / CUSTOM flag ([docs/loader-protocol.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/loader-protocol.md)), and both
firmwares show it: Motus's LCD on its boot splash and on Settings > System ("Official build" or "Custom build", with
the version and the board), Iris on the phone's Settings > Update page for itself and for Motus. **A custom
build gets no WiFi updates**: the phone's update boxes are disabled with "Custom build: update with the installer",
Iris refuses its own GitHub, upload and `/update` installs, and it refuses an official Motus image over a custom
Motus. That way an official image never replaces a configuration you compiled in. Update a custom build over USB (the
installer, `pio run -t upload`, the ST-Link). Your setup (motors, limits, languages, sensor) lives on the board either
way, so moving from a custom build to the official image of your board keeps it ([Configuration](Configuration)).

**Add your board to the list, step by step.** (1) Open a "Board report" issue with the vendor, MCU and pinout link
(Planned). (2) Port it: pins file, board id, example config, env, `tools/build_boards.sh`, gate passing, the docs rows,
all in one pull request ([Porting a Board](Porting-a-Board) A1-A7; Built, not tested). (3) Flash a custom build on your board,
run the bench test (A8) and report it; the pull request adds the board to [`tools/release_matrix.txt`](https://github.com/birkanozer/openastrocam/blob/dev/tools/release_matrix.txt) (Under testing:
official images from the next release). (4) A night under the sky and every A8 step passing: Fully supported.

**Settings storage.** The Robin E3 stores its settings in an I2C EEPROM (AT24C32): a change is written at once. Boards
without one (SKR Mini E3 V1.2, Robin Nano V3, an SKR Mini E3 V2 without its AT24C32) emulate the EEPROM in flash: a
change waits in RAM and is written in one flash erase once the mount stands still and nothing tracks (a flash erase
would stall the motors). A setting changed while the mount tracks is therefore lost if the power goes off before the
mount stops. On the F103RC boards (Robin E3 without an answering AT24C32, SKR Mini E3) the flash page is the top 2 KB of
the 256 KB, `0x0803F800`, kept out of the firmware image; images up to v0.17 used `0x0807F800`, above the specified
flash, and the first boot of a newer image takes the settings from there once (`docs/loader-protocol.md`). The old
copy stays where it is: if the new page is erased again later (a reinstall that erases the whole flash, the hidden part
above 256 KB excepted), the next boot moves that stale copy in again; after a v0.18 -> v0.17 -> v0.18 round trip the
board keeps the v0.18 settings it had and the changes made under v0.17 stay in the old page (moved in only if v0.18
had never written its page). While a
change waits, the LCD's status bar says NOT SAVED YET and the phone page shows the same note (`:XU` field `unsaved`).
On the F407 (Robin Nano V3) each write erases a 128 KB sector, which stalls the main loop for about 1-2 s and wears the
flash (10,000 erases): an I2C EEPROM is the better store there. An SKR Mini
E3 keeps them only if its SD bootloader does not erase that page when it flashes a new `firmware.bin` (untested).

Adding a board: [Porting a Board](Porting-a-Board). Every option and where it lives: [Configuration](Configuration).
