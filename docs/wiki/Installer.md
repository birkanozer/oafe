# Installer

*This page mirrors [docs/installer.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/installer.md) in the repository.*

`install.ps1` (Windows PowerShell 5.1+ and pwsh) and `install.sh` (native Linux; macOS bash 3.2+, **not tested**) set up everything needed
to build OAC, ask for your configuration and flash the boards. The shells only find or install Python 3.10+ and make
the folder's `.venv`; the rest is one Python script, `tools/installer.py`, so all three systems behave the same.
Linux means native Linux: WSL is not supported (no USB to the ST-Link and the ESP32), use native Linux. macOS is
**not tested**: the installer prints a warning there; please report what fails.

## Running it

Without the project folder (it downloads it into a folder you pick, default `~/openastrocam`; on Windows `C:\oac` when the
profile path has non-ASCII letters or is longer than 34 characters, which the build cannot use):

```powershell
irm https://raw.githubusercontent.com/birkanozer/openastrocam/dev/install.ps1 | iex
```

```bash
curl -fsSL https://raw.githubusercontent.com/birkanozer/openastrocam/dev/install.sh | bash
```

With git installed it clones the repository (default branch); without git it downloads the latest release's source
(or the `dev` branch while that release is older than the installer). Pick the folder without a question with
`OAC_DIR`; options with the one-liners: `& ([scriptblock]::Create((irm <url>))) --check` on Windows,
`curl -fsSL <url> | bash -s -- --check` elsewhere.

From the folder (safe to re-run; done steps take a second):

```powershell
powershell -ExecutionPolicy Bypass -File install.ps1 [options]
```

```bash
bash install.sh [options]
```

`-ExecutionPolicy Bypass` applies to that one run only (Windows blocks downloaded scripts by default).

## Options

| Option | What it does |
| --- | --- |
| `--check` | Only checks: Python, PlatformIO, cryptography, toolchains, OpenOCD, drivers, config files. Changes nothing; exit code 1 when something is missing. |
| `--dry-run` | Runs the read-only checks and prints every command and file write instead of doing it. |
| `--target motus\|iris\|both` | Which boards to set up (asked when not given). |
| `--defaults` | No questions: every answer takes its default (your existing config files, else the board's example). |
| `--config FILE` | No questions: answers from a JSON file (below); missing ones take their defaults. |
| `--build-only` | Build, do not flash. |
| `--flash` | Let an unattended run (`--defaults` / `--config`) flash. Without it unattended runs stop after the build. |
| `--release` | Flash the latest stable GitHub release images instead of building (see below); works from the first stable OAC release on, betas are not used. |
| `--port PORT` | The ESP32's serial port (`COM5`, `/dev/ttyACM0`); otherwise picked by its USB id or asked. |

## What it does, in order

1. **Tools.** PlatformIO (pinned, 6.2.0) and `cryptography` (checks the release signatures) into the folder's `.venv`; the STM32 and/or ESP32-S3 toolchains and
   frameworks through PlatformIO into `.pio-core/`; OpenOCD (the ST-Link flasher) and `tool-esptool` (v5, the ESP32-S3 flasher), both PlatformIO packages. Each line
   prints `OK`, `installing` or `FAILED` with a fix. Drivers: hints on Windows and macOS; on Linux it offers udev rules
   for the ST-Link and the USB serial chips (`/etc/udev/rules.d/60-oac.rules`) and the `dialout` (or `uucp`) group.
   git is optional.
2. **Questions** (Enter keeps the value in brackets): controller board (boards not tested on hardware warn), OAC Iris (the camera module)
   board, AZ and ALT motors fitted, focus on the camera module, motor directions, motor currents (mA peak), gears and
   steps (stock OAE unless you change them), LCD fitted and its languages (one or two of en, tr, fr, de, es; default
   en + tr), site latitude/longitude (optional), own WiFi name and password (default `OAC-Iris` / `oac12345`: public, change it), a home WiFi Iris also
   joins (optional). Passwords are typed without echo.
3. **Config files.** It shows each change (`NAME: old -> new`; passwords only as `(set)` / `(changed)`), asks, backs
   up existing files (`<name>.bak-<date>`), then writes:
   - `firmware/motus/Configuration_local_<board>.hpp`: a small file that `#include`s the board's committed example,
     then holds only the values that differ from it (`#undef NAME` + `#define NAME value`, in a block marked "Set by
     the installer"), so a later fix to the example still reaches your build. Nothing is written while every answer
     equals the example. Lines you add between the `#include` and the block stay. An older full copy of the example is
     offered a conversion (your own edits are carried over, the old file backed up); unattended runs keep it as it is. Options retired in
     v0.19 (`USE_GYRO_LEVEL`, the MPU-6050 level) are removed from a local file it writes, and an answers file
     (`--config`) from an older installer may still hold `"mpu6050"`: it is ignored.
   - `firmware/iris/include/Configuration_iris_local.hpp`: only the values that differ from
     `Configuration_iris.hpp`; other lines you added stay. Holds the WiFi passwords (mode 600 on macOS/Linux).
   - `install-answers.json`: your answers without the passwords, the defaults of the next run.
   All three are git-ignored. Every option: [Configuration](Configuration).
4. **Build** the chosen boards (`pio run`).
5. **Flash.**
   - Controller: you confirm the board is on its 12/24 V supply (power LED lit) and the ST-Link is on the SWD header
     with SWDIO, SWCLK and GND only (never its 3V3 pin: wired, it feeds the 3.3 V rail and the voltage check below
     reads about 3.3 V with the supply off, so it cannot catch a missing supply); the installer
     reads the ST-Link's target voltage first and **refuses below 3.0 V** ("switch on the board's 12/24 V supply": the
     ST-Link alone back-powers it at about 2 V). Then it writes and verifies: on the Robin E3 the OAC loader
     and the app in one image at 0x08000000 (it builds `robin_e3_loader` too and joins them with
     `tools/motus_image.py combine`; from then on the phone updates OAC Motus (the mount controller) over Iris, docs/loader-protocol.md),
     on other boards at the env's `board_upload.offset_address`. Boards with a vendor SD-card bootloader (SKR Mini E3: `firmware.bin`,
     Robin Nano V3: `Robin_nano_v3.bin`) get the SD-card steps by default, or ST-Link behind the bootloader.
     The SKR Mini E3 V2 turns SWD off once OAC runs (PA14 drives its USB pull-up): over ST-Link the installer
     connects under reset, so wire the board's NRST (RST) pin to the ST-Link's RST too.
   - ESP32: unplug the controller <-> ESP32 cable while the ESP32's own USB is connected, press Enter; it lists the USB
     serial ports (the ESP32-S3 is USB id 303A), uploads bootloader, partitions and app, then tells you the WiFi to
     join and to open `https://oac.local` (or `https://192.168.4.1`; the browser warns once about the certificate).

It never writes under `backup/` (the factory flash image), never runs `sudo` or installs outside the folder without a
yes from you (unattended runs never do), and logs to `install.log` (git-ignored, passwords masked).

## Answers file

Any subset; the rest take their defaults. Booleans are `true`/`false`, languages a list or `"en,tr"`.

```json
{
  "target": "both",
  "controller": "robin_e3",
  "iris": "esp32s3cam",
  "az": true, "alt": true, "focus_on_iris": true,
  "ra_invert": false, "dec_invert": false, "az_invert": false, "alt_invert": false,
  "ra_current_ma": 1000, "dec_current_ma": 1000, "az_current_ma": 230, "alt_current_ma": 230,
  "ra_stepper_spr": "(200 * 9)", "ra_wheel_circumference": "704.97f", "dec_stepper_spr": "(200 * 50 * 4.5f)",
  "az_stepper_spr": "2048", "alt_stepper_spr": "2048",
  "lcd": true, "lcd_langs": ["en", "tr"],
  "lat": 41.0, "lon": 29.0,
  "ap_ssid": "OAC-Iris", "ap_pass": "change-me-please",
  "home_ssid": "", "home_pass": ""
}
```

Controllers: `robin_e3`, `skr_mini_e3_v2`, `skr_mini_e3_v1_2`, `robin_nano_v3` ([Supported Boards](Supported-Boards)). Iris:
`esp32s3cam`. A file with passwords is yours to keep private.

## Notes

- **Site.** The controller has no compile-time site: the latitude sets `NORTHERN_HEMISPHERE` only; enter the site in
  the app (Site) if the phone gives no GPS.
- **Home WiFi.** Written as `OAC_HOME_WIFI_SSID` / `OAC_HOME_WIFI_PASS`; Iris adds it to its saved networks
  at boot, once per name and password: deleting it in the app sticks, and a corrected password from a later run
  updates the saved entry. Change saved networks in the app afterwards.
- **LCD languages.** Written as `OAC_LCD_LANG1` / `OAC_LCD_LANG2` (bare codes, `none` for a single language: then
  the LCD shows no Language row). With two, the build also links `OAC_LCD_LANG3..5` (fr, de, es by default, as the
  official images); set those to `none` in the local config to save flash.
- **Robin E3 from v0.15.0 or older: loader + app once.** Those boards have no OAC loader; the installer writes
  `motus-robin_e3-full.bin` (loader + app) at `0x08000000` over the ST-Link. Never `pio run -e robin_e3 -t upload` on
  such a board: it writes the app alone at `0x08004000` and leaves the board unbootable. That upload now reads the
  loader's id over the ST-Link first and refuses without it, printing the full-image commands.
- **Official or custom.** A build made here from source is a **custom build**: the LCD and the phone say so, and
  Iris turns its WiFi updates off for it (an official image would replace the configuration you compiled in). Update
  it by running the installer again. `--release` flashes the **official** images, which then update from the phone
  (Stable or Beta channel). Either way the setup stored on the board (motors, limits, language, sensor) stays; a
  settings backup from the card can be written back on the phone (Settings > Update > Restore Motus settings).
- **Release images** (`--release`): built from the committed defaults, so your answers do not apply. The controller
  image is for the Robin E3 only: `motus-robin_e3-full.bin`, loader + app at 0x08000000. Both images are checked
  before flashing against the release key in `firmware/common/oac_loader/src/OacReleaseKey.hpp` (their `.sig`, as
  `tools/sign_release.py verify` does) and must be signed as the release's own version; the Motus image must also be a
  plausible STM32 image that fits the flash, with a good app part (header, length, CRC). A release without
  `motus-robin_e3-full.bin` and its `.sig` (v0.15.0 and older) is refused: build from source instead. The Iris image holds the app
  only: it goes to an ESP32 that already runs OAC (app0, with a blank otadata so it boots); a new ESP32 needs one
  normal build-and-flash first. Cached in `.installer-cache/<tag>/<SHA-256>/` (git-ignored): a cached file that no
  longer matches the release's SHA-256, or fails its signature, is downloaded again once.

## Troubleshooting

| Problem | Fix |
| --- | --- |
| `running scripts is disabled on this system` | Use `powershell -ExecutionPolicy Bypass -File install.ps1`. |
| "folder path length ... FAILED" (Windows) | Iris's ESP-IDF build makes folders that hold the folder path twice (about 2 x path + 174 characters), and Windows stops at 247 characters without long paths; the ARM compiler also fails past 260 even with them. Move the folder to a short path (`C:\oac`, or the default `~\openastrocam` with a short user name), at most 34 characters. |
| "folder path characters ... FAILED" (Windows) | The path has a non-ASCII character (often the user name, e.g. `C:/Users/Özlem`); PlatformIO and GCC fail on it. Move the folder to `C:/oac`. |
| Python installed but "Python 3.10+ FAILED" | Open a new terminal (PATH changed) and run again. On Windows untick the "App execution aliases" for python if they point to the Store. |
| `python -m venv` fails (Debian/Ubuntu) | `sudo apt-get install python3-venv` (the installer offers it). |
| "no ST-Link found" | ST-Link in USB and on the SWD header (SWDIO, SWCLK, GND); close STM32CubeProgrammer; Windows: ST's driver (STSW-LINK009) or WinUSB via Zadig; Linux: the udev rules, then replug. |
| "target voltage ... below 3.0 V" | Switch on the board's 12/24 V supply. Never flash on the ST-Link's power alone, and never wire the ST-Link's 3V3 pin to the board. |
| "chip does not answer" | Supply on but SWD wiring wrong or loose; check SWDIO/SWCLK/GND. |
| No serial port for the ESP32 | Data-capable USB-C cable on the ESP32's USB port; hold BOOT, tap RESET, release BOOT; Linux: `dialout` group (log out and in). |
| ESP32 upload fails halfway | Hold BOOT, tap RESET, release BOOT, run again; unplug the link cable. |
| A build fails | `install.log` has the compiler output. A value you typed may not fit the board: compare with the board's example file. |
| Start over with the config | Delete `firmware/motus/Configuration_local_<board>.hpp`, `firmware/iris/include/Configuration_iris_local.hpp` and `install-answers.json` (backups sit next to them). |

### udev rules (Linux, by hand)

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

Save as `/etc/udev/rules.d/60-oac.rules`, then `sudo udevadm control --reload-rules && sudo udevadm trigger` and replug.

## For developers

Tests: `.venv/Scripts/python.exe -m unittest discover -s tools/tests` (the gate runs them; pytest collects them too).
The config writer follows the contract in [Configuration](Configuration#for-the-installer-script-contract): a new board
needs its row in `CONTROLLERS` in `tools/installer.py` (env, OpenOCD target, SD-card file name, I2C bus).
