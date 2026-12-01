# Supported boards

*This page mirrors [docs/boards.md](https://github.com/birkanozer/oae-firmware/blob/dev/docs/boards.md) in the repository.*

OAFE has two boards: a **controller** (a 32-bit 3D printer board that runs the OAT-based firmware in `firmware/robin/`
and drives the motors) and a **bridge + camera** (an ESP32-S3 camera board running `firmware/esp32/`, which links the
controller to your phone and carries the camera). The README's "Supported boards" section shows the same table.

| Status | Meaning |
| --- | --- |
| **Fully supported** | Runs on the project's own rig, tested on the bench and under the sky. |
| **Built, not tested** | Pins written from the vendor's published pinout, the firmware builds in the gate (`tools/build_boards.sh`), but nobody has run it on the board yet. Bench-test it first ([Porting a Board](Porting-a-Board), checklist). |
| **Under testing** | Someone is running it on the board now; expect fixes. |
| **Planned** | Wanted and looks possible; not written yet. |
| **Not planned** | Does not fit (reason given). Upstream OAT may still support it without the OAFE extensions. |

## Controller boards

| Board | Vendor | MCU | Role | Status | Env / notes |
| --- | --- | --- | --- | --- | --- |
| Robin E3 v1.1 | MKS (Makerbase) | STM32F103RCT6 | controller | **Fully supported** | `robin_e3`. 4 on-board TMC2209 (UART each), Ender-3 LCD header, AT24C32 + MPU-6050 on I2C. Wiring: [docs/wiring.md](https://github.com/birkanozer/oae-firmware/blob/dev/docs/wiring.md). |
| SKR Mini E3 V2.0 | BIGTREETECH | STM32F103RCT6 | controller | Built, not tested | `skr_mini_e3_v2`. 4 on-board TMC2209 on one UART bus (addresses 0-3), Ender-3 LCD on EXP1, bridge on the TFT header (USART2), USB native. SD bootloader kept (image at 0x08007000, `firmware.bin` on the card). |
| SKR Mini E3 V1.2 | BIGTREETECH | STM32F103RCT6 | controller | Built, not tested | `skr_mini_e3_v1_2`. Like V2.0 but one UART pin per driver, no EEPROM and no I2C (no MPU-6050: no auto-level or RA home). |
| Robin Nano V3.x | MKS (Makerbase) | STM32F407VET6 / VGT6 | controller | Built, not tested | `robin_nano_v3`. 5 plug-in sockets (TMC2209 in UART mode), ST7920 12864 on EXP1+EXP2 (Ender-3 LCD needs an adapter), bridge on the WIFI header (USART1), USB native, no I2C (no MPU-6050). SD bootloader kept (image at 0x0800C000, `Robin_nano_v3.bin`). |
| Robin E3D v1.1 | MKS (Makerbase) | STM32F103RCT6 | controller | Planned | Same MCU and pin map as the Robin E3 with plug-in driver sockets: expected to run `robin_e3` with TMC2209 modules in UART mode; to be checked against the vendor schematic. |
| SKR Mini E3 V3.0 | BIGTREETECH | STM32G0B1RET6 | controller | Planned | Cortex-M0+: the LCD driver's cycle-counter delay (DWT) needs a replacement, and PlatformIO has no generic G0B1RE board (needs a board file). |
| SKR Pico | BIGTREETECH | RP2040 | controller | Planned | Upstream OAT builds for it (`rp2040_skr_pico`, without the OAFE extensions); the OAFE LCD, storage and clock code is STM32-only so far. |
| Creality v4.2.2 / v4.2.7 | Creality | STM32F103RET6 (or GD32F303) | controller | Not planned (for now) | Standalone TMC2208/TMC2225 (no current control from the settings, no driver check) and one enable line for all drivers (vendor pins: PC3). A bridge UART is the open question: USART1 is the CH340 USB and USART3 seems to be on the LCD connector (to confirm on the schematic). Could be revisited without the LCD or with a spare UART. |
| RAMPS, MKS Gen L, Mega 2560 | various | ATmega2560 | controller | Not planned | 8 KB RAM: too small for the OAFE extensions. Upstream OAT supports them. |
| ESP32 DevKit, OAE board v1 | various / OpenAstroTech | ESP32 | controller | Not planned | Upstream OAT's own targets; use upstream OAT on them. |

## Bridge + camera boards

| Board | Vendor | MCU | Role | Status | Notes |
| --- | --- | --- | --- | --- | --- |
| ESP32-S3 WROOM CAM | Freenove (and generic clones with the same pinout) | ESP32-S3, 16 MB flash, 8 MB PSRAM | bridge + camera | **Fully supported** | env `esp32s3cam`, pins `firmware/esp32/include/boards/esp32s3_cam.hpp`. OV2640/OV5640, microSD (SDMMC 1-bit), Robin link on GPIO41/42, focus ULN2003 on GPIO1/14/21/47. |
| XIAO ESP32S3 Sense | Seeed Studio | ESP32-S3, 8 MB flash, 8 MB PSRAM | bridge + camera | Planned | Camera and SD on board; few spare GPIOs: the Robin UART and the four focus pins need checking. |
| ESP32-CAM | AI-Thinker | ESP32 (not S3), 4 MB PSRAM | bridge + camera | Not planned | Not an S3 (no native USB, less RAM for stacking and solving), and camera + SD take nearly every GPIO: no room for the Robin UART and the focus motor. |

**Settings storage.** The Robin E3 stores its settings in an I2C EEPROM (AT24C32): a change is written at once. Boards
without one (SKR Mini E3 V1.2, Robin Nano V3, an SKR Mini E3 V2 without its AT24C32) emulate the EEPROM in flash: a
change waits in RAM and is written in one flash erase once the mount stands still and nothing tracks (a flash erase
would stall the motors). A setting changed while the mount tracks is therefore lost if the power goes off before the
mount stops.

Adding a board: [Porting a Board](Porting-a-Board). Every option and where it lives: [Configuration](Configuration).
