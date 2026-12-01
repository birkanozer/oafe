# Manual Installation

Everything the [Installer](Installer) does, by hand: get the tools, build both firmwares, flash the Robin over ST-Link
and the ESP32 over USB, and put a star catalog on the card. Read [Hardware](Hardware) (the safety rules) first.

Everything installs **inside the project folder** (`.venv/` for Python and PlatformIO, `.pio-core/` for the
toolchains): nothing global, nothing to uninstall elsewhere.

## Contents

- [1. Get the project](#1-get-the-project)
- [2. Python and PlatformIO](#2-python-and-platformio)
- [3. USB drivers and permissions](#3-usb-drivers-and-permissions)
- [4. Your configuration](#4-your-configuration)
- [5. Build](#5-build)
- [6. Flash the Robin (ST-Link)](#6-flash-the-robin-st-link)
- [7. Flash the ESP32 bridge (USB)](#7-flash-the-esp32-bridge-usb)
- [8. Star catalog](#8-star-catalog)
- [9. Host tests and the gate (developers)](#9-host-tests-and-the-gate-developers)
- [Using the release images instead](#using-the-release-images-instead)

## 1. Get the project

With git:

```bash
git clone https://github.com/birkanozer/oae-firmware.git oafe
cd oafe
```

Without git: download the source zip of the [latest release](https://github.com/birkanozer/oae-firmware/releases/latest)
and unpack it. On Windows keep the folder path short (`C:\oafe`, at most about 80 characters): the ARM compiler builds
long include paths and fails past Windows' 260-character limit.

## 2. Python and PlatformIO

You need **Python 3.10 or newer**.

| System | Get Python |
| --- | --- |
| Windows | `winget install Python.Python.3.13`, or python.org (tick "Add python.exe to PATH"). Open a new terminal after. |
| macOS | `brew install python@3.13`, or the python.org installer. |
| Debian / Ubuntu | `sudo apt install python3 python3-venv python3-pip` |
| Fedora | `sudo dnf install python3` |
| Arch | `sudo pacman -S python` |

Then, in the project folder, make the virtual environment and install PlatformIO into it.

Windows (PowerShell):

```powershell
python -m venv .venv
.venv\Scripts\python.exe -m pip install platformio==6.2.0
.venv\Scripts\pio.exe --version
```

macOS / Linux:

```bash
python3 -m venv .venv
.venv/bin/python -m pip install platformio==6.2.0
.venv/bin/pio --version
```

(`uv venv .venv` and `uv pip install --python .venv/... platformio` work too.) PlatformIO downloads the STM32 and
ESP32-S3 toolchains and OpenOCD into `.pio-core/` on the first build (a few hundred MB, once): the folder is set in
both `platformio.ini` files.

Below, `pio` means `..\..\.venv\Scripts\pio.exe` on Windows and `../../.venv/bin/pio` on macOS and Linux, run from
`firmware/robin/` or `firmware/esp32/`.

## 3. USB drivers and permissions

| | ST-Link V2 (Robin) | ESP32-S3 (bridge) |
| --- | --- | --- |
| Windows | ST's driver (STSW-LINK009), or WinUSB through Zadig, if OpenOCD cannot open it | Built in (native USB, id 303A). A CH340 or CP210x board needs the vendor driver. |
| macOS | None | None (CH340 / CP210x boards may need the vendor driver) |
| Linux | udev rules (below) | udev rules and the `dialout` group (`uucp` on Arch) |

Linux: save these lines as `/etc/udev/rules.d/60-oafe.rules`, then
`sudo udevadm control --reload-rules && sudo udevadm trigger` and replug the boards:

```
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3748", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374b", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374e", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="374f", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3752", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3753", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="3754", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="303a", MODE="0660", TAG+="uaccess"
SUBSYSTEMS=="usb", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="7523", MODE="0660", TAG+="uaccess"
```

and add yourself to the serial group: `sudo usermod -aG dialout $USER` (log out and back in).

## 4. Your configuration

Both boards are configured at build time, Marlin-style: one file per side, one `#define` per line. The committed
examples build as they are for the stock rig; copy and edit only if yours differs.

- Robin: make `firmware/robin/Configuration_local_robin_e3.hpp` that includes the committed example and changes only
  what differs, so later fixes to the example still reach your build:

  ```cpp
  #include "Configuration_local_examples/Configuration_local_robin_e3.hpp"
  #undef OAFE_LCD_LANG2
  #define OAFE_LCD_LANG2 de
  ```

  The example lists every option with a comment (motors fitted, directions, currents, LCD languages, MPU-6050).
- Bridge: put only the values you change in `firmware/esp32/include/Configuration_bridge_local.hpp` (own WiFi name and
  password, focus direction, ...).

Both local files are git-ignored. Every option: [Configuration](Configuration).

## 5. Build

```bash
cd firmware/robin
pio run -e robin_e3          # the controller (other boards: skr_mini_e3_v2, skr_mini_e3_v1_2, robin_nano_v3)
cd ../esp32
pio run -e esp32s3cam        # the bridge, with the phone page built in
```

## 6. Flash the Robin (ST-Link)

> **The board must be on its 12/24 V supply.** An ST-Link alone back-powers it at about 2 V: never flash then.
> Flashing at `0x08000000` overwrites the factory image (about 31 KB, probably the MKS bootloader: SD-card updates stop
> working). Read the factory flash out first if you may want it back.

1. ST-Link on the board's SWD header with **SWDIO, SWCLK and GND only** and in USB. Never wire the ST-Link's 3V3 pin:
   it would feed the board's 3.3 V rail, so a missing supply goes unnoticed (the target voltage reads about 3.3 V).
   The SKR Mini E3 V2 turns SWD off once OAFE runs: wire its NRST (RST) pin to the ST-Link's RST too and connect under
   reset.
2. Switch the board's supply on.
3. In `firmware/robin/`: `pio run -e robin_e3 -t upload`. PlatformIO writes at the env's address (`0x08000000` for the
   Robin E3) with OpenOCD and verifies.

Or write a downloaded `robin-firmware.bin` at `0x08000000` with any ST-Link tool (STM32CubeProgrammer, `st-flash`).

The SKR Mini E3 boards and the Robin Nano V3 keep their vendor SD-card bootloader: copy the built `firmware.bin`
(SKR Mini E3, image at `0x08007000`) or `Robin_nano_v3.bin` (Robin Nano V3, image at `0x0800C000`) to an SD card and
power the board up with it, or flash over ST-Link behind the bootloader. These boards are built but not tested
([Supported Boards](Supported-Boards)).

## 7. Flash the ESP32 bridge (USB)

> **Unplug the Robin link cable first.** It carries 15 V: never on the ESP32's own USB-C port or a computer.

1. Unplug the link cable from the camera module.
2. Connect the ESP32 board's own USB-C port to the computer with a data cable.
3. In `firmware/esp32/`: `pio run -e esp32s3cam -t upload`. This writes the bootloader, the partition table and the
   app. If the upload does not start: hold BOOT, tap RESET, release BOOT, try again.
4. Unplug the USB cable, power the Robin off, plug the link cable back in, power up.
5. Join the WiFi **`OAFE-Bridge`** (password `oae12345`) and open `http://oafe.local` or `http://192.168.4.1`. Change
   the password straight away: [Onboarding](Onboarding).

The first install must be done over USB this way (only a PlatformIO build writes the bootloader and partition table).
After that, updates come from the phone: [Updates](Updates). A locally built image is unsigned: it can only be flashed
over USB.

## 8. Star catalog

Plate solving, polar alignment by solving and "Solve & Sync" need `OAFE/CATALOG/stars.bin` on the bridge's microSD
card. The project never ships it (the Tycho-2 data is CC BY-NC); you make it yourself:

- **On the bridge:** join it to a phone hotspot with mobile data, then Settings > SD card > **Build from Tycho-2**.
- **On a PC:** `.venv/Scripts/python.exe firmware/esp32/tools/make_catalog.py --cache <download folder> --out <folder>/stars.bin`
  (macOS / Linux: `.venv/bin/python`), then upload it from the phone or copy it with a card reader.

Details: [Star Catalog](Star-Catalog).

## 9. Host tests and the gate (developers)

The full gate (phone page text check, host tests of both firmwares, the `robin_e3` and `esp32s3cam` builds, the other
controller boards) is `bash tools/gate.sh` from the project folder. It is written for Windows (it calls
`.venv/Scripts/pio.exe` and puts a portable MinGW-w64 from `.tools/mingw64/bin` on the PATH); on macOS and Linux run its
steps by hand with `.venv/bin/pio` and the system's `gcc`/`g++` (Xcode command line tools, `build-essential`):

```bash
cd firmware/robin && pio test -e native
cd firmware/esp32 && pio test -e native
```

See [Contributing](Contributing).

## Using the release images instead

Each [release](https://github.com/birkanozer/oae-firmware/releases/latest) has `robin-firmware.bin` and
`robin-firmware.bin.sig` (Robin E3, stock example config, write at `0x08000000`), `bridge-firmware.bin` and
`bridge-firmware.bin.sig` (the bridge app, installed from the phone on a bridge that already runs OAFE). Both images are
signed with the project's release key; the installer's `--release` checks both signatures before it flashes. A brand-new ESP32 still needs one USB flash from source
(step 7) for its bootloader and partition table.
