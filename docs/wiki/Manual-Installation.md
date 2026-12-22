# Manual Installation

Everything the [Installer](Installer) does, by hand (Windows, native Linux; macOS not tested; not WSL): get the tools, build both firmwares, flash OAC Motus (the mount controller) over ST-Link
and the ESP32 over USB, and put a star catalog on the card. Read [Hardware](Hardware) (the safety rules) first.

Everything installs **inside the project folder** (`.venv/` for Python and PlatformIO, `.pio-core/` for the
toolchains): nothing global, nothing to uninstall elsewhere.

## Contents

- [1. Get the project](#1-get-the-project)
- [2. Python and PlatformIO](#2-python-and-platformio)
- [3. USB drivers and permissions](#3-usb-drivers-and-permissions)
- [4. Your configuration](#4-your-configuration)
- [5. Build](#5-build)
- [6. Flash Motus (ST-Link)](#6-flash-motus-st-link)
- [7. Flash Iris (ESP32, USB)](#7-flash-iris-esp32-usb)
- [8. Star catalog](#8-star-catalog)
- [9. Host tests and the gate (developers)](#9-host-tests-and-the-gate-developers)
- [Using the release images instead](#using-the-release-images-instead)

## 1. Get the project

With git:

```bash
git clone https://github.com/birkanozer/openastrocam.git oac
cd oac
```

Without git: download the source zip of the [latest release](https://github.com/birkanozer/openastrocam/releases/latest)
and unpack it. On Windows keep the folder path short (`C:\oac`, at most 34 characters): the ESP-IDF build of OAC Iris (the camera module) makes
folders that hold the folder path twice and fails past Windows' path limit (the ARM compiler past 260 characters).

## 2. Python and PlatformIO

You need **Python 3.10 or newer**.

| System | Get Python |
| --- | --- |
| Windows | `winget install Python.Python.3.13`, or python.org (tick "Add python.exe to PATH"). Open a new terminal after. |
| macOS (not tested) | `brew install python@3.13`, or the python.org installer. |
| Debian / Ubuntu | `sudo apt install python3 python3-venv python3-pip` |
| Fedora | `sudo dnf install python3` |
| Arch | `sudo pacman -S python` |

Then, in the project folder, make the virtual environment and install PlatformIO into it.

Windows (PowerShell):

```powershell
python -m venv .venv
.venv\Scripts\python.exe -m pip install --require-hashes -r tools\requirements.txt
.venv\Scripts\pio.exe --version
```

Linux / macOS (not tested):

```bash
python3 -m venv .venv
.venv/bin/python -m pip install --require-hashes -r tools/requirements.txt
.venv/bin/pio --version
```

(`tools/requirements.txt` pins PlatformIO, `cryptography` and every dependency by version and hash. `uv venv .venv` and `uv pip install --python .venv/... --require-hashes -r tools/requirements.txt` work too.) PlatformIO downloads the STM32 and
ESP32-S3 toolchains and OpenOCD into `.pio-core/` on the first build (a few hundred MB, once): the folder is set in
both `platformio.ini` files. Iris's first build also fetches ESP-IDF, its Python environment and the components it
uses (about 1 GB more, partly into `firmware/iris/managed_components/`) and compiles them, so it takes 15-25 minutes
and needs internet; later builds take a minute or two.

Below, `pio` means `..\..\.venv\Scripts\pio.exe` on Windows and `../../.venv/bin/pio` on macOS and Linux, run from
`firmware/motus/` or `firmware/iris/`.

## 3. USB drivers and permissions

| | ST-Link V2 (Motus) | ESP32-S3 (Iris) |
| --- | --- | --- |
| Windows | ST's driver (STSW-LINK009), or WinUSB through Zadig, if OpenOCD cannot open it | Built in (native USB, id 303A). A CH340 or CP210x board needs the vendor driver. |
| macOS (not tested) | None | None (CH340 / CP210x boards may need the vendor driver) |
| Linux | udev rules (below) | udev rules and the `dialout` group (`uucp` on Arch) |

Linux: save these lines as `/etc/udev/rules.d/60-oac.rules`, then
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

- Motus: make `firmware/motus/Configuration_local_robin_e3.hpp` that includes the committed example and changes only
  what differs, so later fixes to the example still reach your build:

  ```cpp
  #include "Configuration_local_examples/Configuration_local_robin_e3.hpp"
  #undef OAC_LCD_LANG2
  #define OAC_LCD_LANG2 de
  ```

  The example lists every option with a comment (motors fitted, directions, currents, LCD languages).
- Iris: put only the values you change in `firmware/iris/include/Configuration_iris_local.hpp` (own WiFi name and
  password, focus direction, ...).

Both local files are git-ignored. Every option: [Configuration](Configuration).

## 5. Build

```bash
cd firmware/motus
pio run -e robin_e3          # the controller app (other boards: skr_mini_e3_v2, skr_mini_e3_v1_2, robin_nano_v3)
cd ../loader
pio run -e robin_e3_loader   # the OAC loader (Robin E3 only): starts the app, takes updates from Iris
cd ../..
.venv/Scripts/python.exe tools/motus_image.py combine firmware/loader/.pio/build/robin_e3_loader/firmware.bin \
    firmware/motus/.pio/build/robin_e3/firmware.bin motus-robin_e3-full.bin   # loader + app, for step 6
cd firmware/iris
pio run -e esp32s3cam        # Iris, with the phone page built in
```

## 6. Flash Motus (ST-Link)

> **The board must be on its 12/24 V supply.** An ST-Link alone back-powers it at about 2 V: never flash then.
> Flashing at `0x08000000` overwrites the factory image (about 31 KB, probably the MKS bootloader: SD-card updates stop
> working). Read the factory flash out first if you may want it back.

1. ST-Link on the board's SWD header with **SWDIO, SWCLK and GND only** and in USB. Never wire the ST-Link's 3V3 pin:
   it would feed the board's 3.3 V rail, so a missing supply goes unnoticed (the target voltage reads about 3.3 V).
   The SKR Mini E3 V2 turns SWD off once OAC runs: wire its NRST (RST) pin to the ST-Link's RST too and connect under
   reset.
2. Switch the board's supply on.
3. **Robin E3: loader + app, once.** Write `motus-robin_e3-full.bin` (step 5, or the release's) at `0x08000000`:
   `.pio-core/packages/tool-openocd/bin/openocd.exe -s .pio-core/packages/tool-openocd/openocd/scripts -f
   interface/stlink.cfg -c "transport select swd" -f target/stm32f1x.cfg -c "program {motus-robin_e3-full.bin}
   0x08000000 verify reset; shutdown"`, or any ST-Link tool (STM32CubeProgrammer, `st-flash`). The
   [Installer](Installer) does the same. The image holds the OAC loader (16 KB at `0x08000000`) and the app behind it
   (`0x08004000`): from then on the phone updates Motus over Iris ([Updates](Updates)), no ST-Link needed.
4. Later, for a build of your own (a custom build: Iris does not install it): `pio run -e robin_e3 -t upload` in
   `firmware/motus/` writes the app alone at `0x08004000` (the loader stays); the loader checks it once and starts it.
   > **On Motus without the loader (anything flashed before v0.16) write the full image first (step 3).** The app
   > alone at `0x08004000` over an old image leaves the board unbootable (blank LCD). The upload reads the loader's id
   > (`OACMLDR1` at `0x08000040`) over the ST-Link first and refuses without it, printing the commands for the full
   > image; `OAC_SKIP_LOADER_CHECK=1` skips the check.

The SKR Mini E3 boards and the Robin Nano V3 keep their vendor SD-card bootloader: copy the built `firmware.bin`
(SKR Mini E3, image at `0x08007000`) or `Robin_nano_v3.bin` (Robin Nano V3, image at `0x0800C000`) to an SD card and
power the board up with it, or flash over ST-Link behind the bootloader. These boards are built but not tested
([Supported Boards](Supported-Boards)).

## 7. Flash Iris (ESP32, USB)

> **Unplug the link cable first.** It carries 15 V: never on the ESP32's own USB-C port or a computer.

1. Unplug the link cable from the camera module.
2. Connect the ESP32 board's own USB-C port to the computer with a data cable.
3. In `firmware/iris/`: `pio run -e esp32s3cam -t upload`. This writes the bootloader, the partition table and the
   app. If the upload does not start: hold BOOT, tap RESET, release BOOT, try again.
4. Unplug the USB cable, power Motus off, plug the link cable back in, power up.
5. Join the WiFi **`OAC-Iris`** (password `oac12345`) and open `https://oac.local` or `https://192.168.4.1` (the browser
   warns once about the certificate: [Onboarding](Onboarding#the-certificate-warning)). Change
   the password straight away: [Onboarding](Onboarding).

The first install must be done over USB this way (only a PlatformIO build writes the bootloader and partition table).
After that, updates come from the phone: [Updates](Updates). A locally built image is unsigned: it can only be flashed
over USB.

## 8. Star catalog

Plate solving, polar alignment by solving and "Solve & Sync" need `OAC/CATALOG/stars.bin` on Iris's microSD
card. The project never ships it (the Tycho-2 data is CC BY-NC); you make it yourself:

- **On the phone:** with the phone and Iris on one network with internet (a shared hotspot), Settings > SD card >
  **Build from Tycho-2**.
- **On a PC:** `.venv/Scripts/python.exe firmware/iris/tools/make_catalog.py --cache <download folder> --out <folder>/stars.bin`
  (macOS / Linux: `.venv/bin/python`), then upload it from the phone or copy it with a card reader.

Details: [Star Catalog](Star-Catalog).

## 9. Host tests and the gate (developers)

The full gate (phone page text check, host tests of both firmwares, the `robin_e3` and `esp32s3cam` builds, the other
controller boards) is `bash tools/gate.sh` from the project folder. It uses `.venv/Scripts` on Windows (with the
portable MinGW-w64 from `.tools/mingw64/bin` for the host tests) and `.venv/bin` on Linux and macOS (with the system's
`gcc`/`g++`: `build-essential`, Xcode command line tools). The host tests alone:

```bash
cd firmware/motus && pio test -e native
cd firmware/iris && pio test -e native
```

See [Contributing](Contributing).

## Using the release images instead

Each [release](https://github.com/birkanozer/openastrocam/releases/latest) has `motus-robin_e3-full.bin` (loader + app for the
Robin E3, stock example config, write at `0x08000000` once), `motus-robin_e3-firmware.bin` (the app alone, which
Iris installs from the phone), `iris-firmware.bin` (the Iris app, installed from the phone on an Iris that
already runs OAC), and a `.sig` for each. All are signed with the project's release key; the installer's `--release`
checks the signatures before it flashes. A brand-new ESP32 still needs one USB flash from source
(step 7) for its bootloader and partition table.
