# OAFE: OpenAstroFirmware Extended

> **Unofficial.** OAFE is an unofficial project, not affiliated with or endorsed by OpenAstroTech. The Robin
> firmware in `firmware/robin/` is a fork of
> [OpenAstroTracker-Firmware](https://github.com/OpenAstroTech/OpenAstroTracker-Firmware) v1.14.0
> (MIT, © OpenAstroTech contributors), and it runs OpenAstroTech's OpenAstroExplorer (OAE) mount. For the official
> firmware and support, go there. (Earlier versions of this project were called "OAE Robin E3".)

<!-- PHOTO: the mount with the camera module on the eyepiece and the phone page open (add images/hero.jpg, then replace this line with an image link) -->
*Photo of the rig: to be added.*

OAFE is firmware and a phone app that run an **OpenAstroExplorer (OAE)** mount from an **MKS Robin E3 v1.1** board
(STM32F103RC, onboard TMC2209). An **ESP32-S3 CAM** on the telescope bridges the board to your phone over WiFi,
serves the app, and carries the camera. Point, GoTo, align, plate-solve, guide and take stacked images from a phone
or from the board's own small screen, with no internet needed in the field.

Design and roadmap: [docs/architecture.md](docs/architecture.md). Wiring: [docs/wiring.md](docs/wiring.md). First night
under the sky: [docs/first-night.md](docs/first-night.md).

**Contents:** [Features](#features) · [Hardware](#hardware) · [Safety](#safety) · [Quick start](#quick-start) ·
[Using it at night](#using-it-at-night) · [Updating](#updating) · [Build from source](#build-from-source) ·
[Project layout](#layout) · [Contributing](#contributing) · [Credits](#credits-and-third-party-software) ·
[Licence](#license) · [Reference](#reference) (bridge and app, camera, onboard screen, supply, motor noise)

## Features

- **Phone app, no install, no internet.** The bridge serves a phone-first page (bottom tab bar, STOP always in
  reach, black-and-dim-red night theme, English and Turkish) over its own WiFi access point, which is the default
  (it also joins the strongest saved phone hotspot while nobody is on the access point). Safari, Chrome and Firefox.
- **GoTo and tracking.** Offline catalog (Messier objects and bright stars), Sun, Moon and planets computed on the
  phone, manual jog, sync. Stellarium (Mobile or desktop) connects as a Meade LX200 telescope on TCP port 4030.
- **Guided startup.** An MPU-6050 on the RA axis homes RA and sets the polar axis to the latitude; **Easy start**
  then aligns on a bright star and checks on a second one.
- **Camera on the bridge.** Live view, autofocus, long RAW exposures saved as FITS and stacked on the board, dark
  frames, **plate solving**, **polar alignment** by solving, and **autoguiding**. Set up the telescope, its eyepieces
  and Barlows once, tick the combinations you use as presets and switch them from the Status page; the bridge works out
  the pixel scale and field for the solver, the guider and the FITS headers.
- **Star catalog on the card.** The bridge builds the plate-solving catalog itself from the original Tycho-2 files
  (over a hotspot with mobile data), or takes one uploaded from the phone; it checks and repairs its SD folders at
  every mount.
- **Onboard screen.** The stock Ender 3 LCD with its knob runs the mount with no phone: Point, Adjust, Settings.
- **Settings on the board.** Every motor, gear and driver setting is editable from the phone or the LCD and stored
  on the board (TMC2209 currents, hold, Stealth or Spread, speed and acceleration, steps per degree, supply voltage,
  backlash on every axis and on the focuser).
- **Updates from the phone.** The bridge installs signed releases from GitHub over a phone hotspot with mobile data,
  or from files you download to the phone.
- **Planes (disabled for now).** The bridge can list and track planes from free ADS-B data; the feature is switched off
  in this build (no ADS-B requests, no Planes section on the page) until it is looked at again.

## Hardware

What the firmware and the bridge are built for (pins and wiring: [docs/wiring.md](docs/wiring.md)):

- **Mount:** an OpenAstroExplorer (OAE). Its mechanical design is by OpenAstroTech (CC BY-NC 4.0) and is not part of
  this repository.
- **Controller:** MKS Robin E3 v1.1 (STM32F103RC) with its onboard TMC2209 drivers, flashed with an ST-Link V2 over
  SWD; 12 to 24 V supply (a USB-PD trigger such as the ZY12PDN giving 15 V from a power bank works; an optional
  two-resistor plug on the J8 socket lets the firmware read the supply voltage: see
  [Supply Auto](#supply-auto-setup-and-calibration)).
- **Motors:** RA and DEC steppers on the drivers; AZ and ALT are bipolar-modded 28BYJ-48 on the Z and E sockets;
  the focuser is a stock 5 V 28BYJ-48 on a ULN2003 board.
- **Bridge and camera:** ESP32-S3 CAM module (Freenove-style, 8 MB PSRAM, 16 MB flash) with an **OV5640** camera and a
  microSD card, in a magnetic camera module on kinematic eyepiece rings (`hardware/camera-cap/`, printed). A swing-away
  camera arm (`hardware/camera-arm/`) and a focus motor mount (`hardware/focus-mount/`) are also provided. The module
  has its own Mini-360 buck converter (5.1 V), fed with 15 V over the cable to the Robin.
- **Sensors:** one **MPU-6050** (GY-521) on the RA axis for level and RA home; an optional second one on DEC.
- **Onboard screen:** stock Ender 3 LCD (ENH12864Z-1, ST7920 128×64, knob, buzzer) on the board's "Ender-3 EXP1" header.
- **Phone:** any phone with Safari, Chrome or Firefox; no native app.

## Safety

This is a motorised mount with a 15 V link cable and a 12 to 24 V supply. Read these before powering anything:

- **The Robin-to-ESP32 cable is not USB and carries 15 V.** Full rules in the next section: never plug it into a
  computer, phone, charger or power bank, never into the ESP32's own USB-C port.
- **Flash the Robin only with the board on its 12/24 V supply.** An ST-Link alone back-powers it at about 2 V.
  Flashing overwrites the board's factory image (the ~31 KB image at `0x08000000`, probably the MKS bootloader, so
  SD-card updates stop working); read the factory flash out first if you want to return to it.
- **Unplug the Robin link cable before connecting the ESP32's own USB-C port to a computer** to flash the bridge.
- **Power the Robin off before connecting or disconnecting** the link cable or the supply-sense plug.
- **Change the default WiFi password** (`OAFE-Bridge` / `oae12345`): anyone on the WiFi can drive the mount.
- **Keep a hand on STOP** during GoTo, plane tracking and any first test. The mount slews fast; any STOP (app,
  Stellarium or a click on the LCD) halts every motor.
- **Set the camera module's Mini-360 to 5.1 V before connecting the ESP32** (the factory output can destroy it) and
  feed it only 15 V (its input limit is about 23 V): see `docs/wiring.md`.
- Try homing, limits and the first GoTos with the mount **unloaded**.

## Robin to ESP32 cable: not USB

The Robin and the ESP32-S3 CAM module are linked by an ordinary USB-C cable, but it carries the board's
serial port and **15 V on VBUS** (the camera module makes its own 5.1 V from it), **not USB** (pins in
[docs/wiring.md](docs/wiring.md)).

- **Never plug it into a computer, phone, charger or power bank.** 15 V on a USB port's VBUS can destroy
  that device, and it puts USB signals on the board's serial pins.
- **Never plug the cable into the ESP32 board's own USB-C port**, and unplug the link cable before
  connecting that port to a computer to flash it: 15 V on the ESP32's USB-C port would destroy the board (and
  the computer behind it).
- **Label both ends "15 V – NOT USB"**, on the Robin side and on the module.
- A safer alternative is a **non-USB connector** for this link, for example a GX12 4-pin (aviation)
  connector or a JST-SM, which nothing else can be plugged into by mistake. Then the label is a second line
  of defence, not the only one.
- The 220 Ω resistors on the data lines are unchanged; they limit the damage on the data lines from a
  mistaken plug, they do not make 15 V on VBUS safe.
- **Power the Robin off** before connecting or disconnecting the cable.

## Quick start

1. **Build the hardware and read [Safety](#safety).** Wiring for every pin is in [docs/wiring.md](docs/wiring.md).
   Label both ends of the link cable "15 V – NOT USB".
2. **Get the firmware.** Download `robin-firmware.bin`, `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the
   [latest release](https://github.com/birkanozer/oae-firmware/releases/latest), or build from source
   ([Build from source](#build-from-source)). The release images are built with the committed example configuration
   `firmware/robin/Configuration_local_examples/Configuration_local_robin_e3.hpp`; to change pins or features, copy it to
   `firmware/robin/Configuration_local_robin_e3.hpp`, edit it and build yourself.
3. **Flash the Robin E3** with an ST-Link V2 over SWD, to `0x08000000`, **with the board on its 12/24 V supply**
   (see [Safety](#safety): this overwrites the factory image). From a clone:
   `..\..\.venv\Scripts\pio.exe run -e robin_e3 -t upload` in `firmware/robin/`; or write `robin-firmware.bin` at
   `0x08000000` with any ST-Link tool.
4. **Flash the bridge once over USB**, from source (the first install needs the bootloader and partition table, which
   only a PlatformIO build writes): the ESP32's own USB-C port, **link cable unplugged**:
   `..\..\.venv\Scripts\pio.exe run -e esp32s3cam -t upload` in `firmware/esp32/`. After that, updates come from the phone
   ([Updating](#updating)). Then plug in the Robin link cable (Robin powered off).
5. **Star catalog for plate solving (optional).** Plate solving, polar alignment by solving and the "Solve & Sync"
   steps need a star catalog on the bridge's microSD card as `OAFE/CATALOG/stars.bin`. This project never ships it: it
   is built on your own PC or device from the original Tycho-2 data at CDS (CC BY-NC 3.0 IGO, non-commercial, credit
   required, see [Credits](#credits-and-third-party-software)): by the bridge itself over a hotspot with mobile data
   (Settings > SD card > Star catalog, **Build from Tycho-2**), or on a PC with `firmware/esp32/tools/make_catalog.py` and then
   uploaded from the phone or copied with a card reader. The command, the file layout and what the solver needs are
   under [Camera: plate solving and polar alignment](#camera-plate-solving-and-polar-alignment).
6. **Connect the phone.** Power the Robin and the bridge. Join the WiFi **`OAFE-Bridge`** (password `oae12345`), open
   `http://oafe.local` or `http://192.168.4.1`, and **change the WiFi password** on the Network page. First-run details,
   hotspots, Stellarium, the clock and the site: [Bridge: first run, Stellarium, updates](#bridge-first-run-stellarium-updates).
7. **Set the clock and the site** (Settings > Setup: time from the phone, location from the phone's GPS or typed).
8. **Easy start** (Main menu > Easy start): Home + level, pick one of the 3 best alignment stars, centre it and SYNC,
   then check on a second star. The steps are in the bridge section below under "Easy start".

## Using it at night

[docs/first-night.md](docs/first-night.md) is the checklist for the first night under the sky (before leaving, set-up,
what to try in order and what to write down). The per-feature details are in the [Reference](#reference) sections
below.

## Updating

- **Bridge (phone, no PC):** Settings > Update shows this bridge's version and the latest GitHub release. Online:
  join the bridge to a phone hotspot with mobile data, **Check for update**, **Install vX.Y.Z**. Offline: download
  `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the release page to the phone and upload both in the Update
  form. The bridge takes **only images signed with the project's release key**; an unsigned or wrongly signed file is
  refused and the old version keeps running. Whenever the bridge has internet it also checks for a newer release by
  itself (each hotspot connection, then every 6 h) and shows a banner; it never installs on its own. Details and limits: under "Updates from the phone" in the bridge section
  below.
- **Robin E3:** flash `robin-firmware.bin` again with the ST-Link (board on its supply), as in step 3 of the Quick
  start. The firmware migrates the settings stored on the board (see the CHANGELOG for each release).
- A locally built `firmware.bin` for the bridge is unsigned: flash it over USB.
- What changed in each release: [CHANGELOG.md](CHANGELOG.md).

## Build from source

You need PlatformIO (installed into this folder, below), a clone of this repository and, for the Robin, an ST-Link V2.
The full gate (host tests of firmware and bridge, plus the `robin_e3` and `esp32s3cam` builds) is `bash tools/gate.sh`
from the repo root. Design and roadmap: [docs/architecture.md](docs/architecture.md); rules for working in the code:
[CLAUDE.md](CLAUDE.md), [firmware/esp32/CLAUDE.md](firmware/esp32/CLAUDE.md), [firmware/robin/CLAUDE.md](firmware/robin/CLAUDE.md).

## Setup (Windows)

Everything installs inside this folder.

```powershell
uv venv .venv --python 3.13
uv pip install --python .venv\Scripts\python.exe platformio
```

PlatformIO keeps its toolchains in `.pio-core/` (set in `firmware/robin/platformio.ini`). `.tools/` holds
the portable MinGW GCC used by the native tests.

## Build and flash

```powershell
cd firmware\robin
..\..\.venv\Scripts\pio.exe run -e robin_e3            # build
..\..\.venv\Scripts\pio.exe run -e robin_e3 -t upload  # flash over ST-Link (board on 12/24 V)
..\..\.venv\Scripts\pio.exe test -e native             # host unit tests
```

Full gate (firmware and bridge native tests, `robin_e3` and `esp32s3cam` builds), from the repo root:
`bash tools/gate.sh`.

## Layout

| Folder | What |
|---|---|
| `firmware/robin/` | OAT firmware fork, STM32 port (PlatformIO, Arduino/STM32duino) |
| `firmware/esp32/` | ESP32-S3 CAM WiFi bridge: phone hotspot or own access point (PlatformIO, Arduino) |
| `app/` | Phone web app (English / Turkish), served by the bridge over plain HTTP |
| `hardware/` | Printed parts: camera module with eyepiece rings, camera arm, focus motor mount |
| `docs/` | Architecture and roadmap, wiring (the single source for pins), LX200 extensions, first-night checklist |
| `tools/` | `gate.sh` (the full test and build gate), `sign_release.py` (release signing), bench pages |
| `pages/` | The one static GitHub Pages page that hands the phone's GPS fix to the bridge page |
| `licenses/` | Full texts of the other licences ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)) |
| `backup/` | Factory flash image of the board (git-ignored) |

## Contributing

Issues and pull requests are welcome. Read [CLAUDE.md](CLAUDE.md) (the rules and traps), [firmware/esp32/CLAUDE.md](firmware/esp32/CLAUDE.md)
before touching `firmware/esp32/` and [firmware/robin/CLAUDE.md](firmware/robin/CLAUDE.md) before touching `firmware/robin/`. Run `bash tools/gate.sh`
before sending a change. Keep changes to upstream OpenAstroTracker files small and guarded
(`#if BOARD == BOARD_STM32_MKS_ROBIN_E3`) so merging upstream stays easy. Open work is listed in
[BACKLOG.md](BACKLOG.md). Do not copy code from other projects into the repository without checking its licence
(see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for what is already used and under which terms).

## Credits and third-party software

- **[OpenAstroTech](https://github.com/OpenAstroTech)**: the OpenAstroExplorer mount (mechanical design,
  CC BY-NC 4.0) and **[OpenAstroTracker-Firmware](https://github.com/OpenAstroTech/OpenAstroTracker-Firmware)**
  (MIT, © 2020 OpenAstroTech), which `firmware/robin/` forks. This project is not affiliated with or endorsed by them.
- **Firmware libraries:** [AccelStepper](http://www.airspayce.com/mikem/arduino/AccelStepper/) (Mike McCauley, GPL-3.0),
  [TMCStepper](https://github.com/teemuatlut/TMCStepper) (teemuatlut, MIT), [U8g2](https://github.com/olikraus/u8g2)
  (olikraus, BSD-2-Clause), [esp8266-oled-ssd1306](https://github.com/ClutchplateDude/esp8266-oled-ssd1306) (ThingPulse,
  MIT) and the [STM32duino core](https://github.com/stm32duino/Arduino_Core_STM32) (LGPL-2.1+, with STMicroelectronics'
  BSD-3-Clause HAL).
- **Bridge:** [arduino-esp32](https://github.com/espressif/arduino-esp32) (LGPL-2.1+), [ESP-IDF](https://github.com/espressif/esp-idf)
  and [esp32-camera](https://github.com/espressif/esp32-camera) (Apache-2.0), [esp_littlefs](https://github.com/joltwallet/esp_littlefs)
  (MIT), with lwIP, mbedTLS, FreeRTOS and others inside ESP-IDF.
- **Data and references:** the **Tycho-2 Catalogue** (Høg et al. 2000, A&A 355, L27; CDS I/259; based on ESA Hipparcos
  observations; CC BY-NC 3.0 IGO; the plate-solver catalog is built from it and never distributed here), the
  Hipparcos catalogue and the IAU Catalog of Star Names (used to check the offline star list), SIMBAD (Messier
  positions), Jean Meeus's *Astronomical Algorithms* and the JPL
  "Approximate Positions of the Planets" (formulas), and ADS-B data from [adsb.lol](https://www.adsb.lol) (ODbL 1.0).
- *This product uses the Tycho-2 Catalogue (Høg et al. 2000, A&A 355, L27), based on observations made with the ESA
  Hipparcos satellite, accessed through the CDS catalogue service (I/259), licence CC BY-NC 3.0 IGO. This research has
  made use of the VizieR catalogue access tool and of the SIMBAD database, operated at CDS, Strasbourg, France.*
- **Versions, licences, copyright lines and the obligations that follow (including what they mean for the Robin
  binary): [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).** Full licence texts: [licenses/](licenses/).

## License

This project is licensed under the **GNU General Public License, version 3 or (at your option) any later version**
(GPL-3.0-or-later): see [LICENSE](LICENSE). The Robin and bridge firmware images are GPL-3.0 too. Code taken from
OpenAstroTracker-Firmware keeps its MIT notice ([firmware/robin/LICENSE](firmware/robin/LICENSE)) and is combined here under
GPL-3.0; the third-party parts (LGPL, Apache-2.0, BSD, MIT) are GPL-3.0-compatible, and AccelStepper is GPL-3.0:
see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The Tycho-2 star catalog is not part of the project (CC BY-NC,
never shipped). OAE mechanical design is CC BY-NC by OpenAstroTech; nothing of it is redistributed here.

## Disclaimer

OAFE is an unofficial project, not affiliated with or endorsed by OpenAstroTech. It builds on OpenAstroTracker-Firmware
and runs the OpenAstroExplorer (OAE) mount, both by OpenAstroTech: credit to them. It moves heavy
equipment: use it at your own risk, with no warranty of any kind. Check the [Safety](#safety) notes.

---

# Reference

The details of each part, kept as they were: the bridge and the phone app (WiFi, Stellarium, location, clock, Easy start,
updates, microSD, planes), the camera (telescope and optics, imaging sessions, the star catalog and the SD card check, plate solving and polar alignment, autoguiding), the onboard
screen, supply sensing and motor noise.

## Bridge: first run, Stellarium, updates

The ESP32 bridge serves the app over plain HTTP: no HTTPS, no certificates, nothing to install on the phone.
Own WiFi is **On** by default, so a fresh bridge starts its own access point.

1. Power the bridge and join the WiFi **`OAFE-Bridge`**, password **`oae12345`** (the fixed default, the same on
   every unit).
2. Open **`http://192.168.4.1`** (or `http://oafe.local`) in Safari, Chrome or Firefox. The app shows a banner
   "WiFi password is the default" until you change it.
3. **Change the WiFi password** on the Network page (anyone on the WiFi can drive the mount). The access point
   restarts with the new password a moment later, so your phone drops off and must rejoin with it. To use a
   phone's hotspot as well, add its name and password on the same page: up to 5 hotspots are saved (kept across
   reboots). With Own WiFi **On** (the default) the access point always stays up, and while no phone is on it and
   no hotspot is joined the bridge looks for the saved hotspots about 10 s after the access point empties and then
   once a minute, and joins the strongest one it sees (-80 dBm or stronger; the list order only breaks ties). It never
   searches or joins while a phone is on its own access point (joining moves the access point to the hotspot's
   channel, which would drop that phone: so after adding a hotspot from a phone on `OAFE-Bridge`, switch that phone
   off `OAFE-Bridge` or forget it, and the bridge joins about 10 s later), never while the mount is moving, and never roams once joined; a hotspot
   that fails to join 3 times in a row is skipped for 10 minutes. The Network page shows the hotspot link (name,
   signal, address) or whether the bridge is searching. **Auto** tries the hotspot first and starts the access point
   after about 20 s without it (then as On); **Off** is hotspot only, tried in list order, every 10 s while nothing
   is joined, so move the one you use most to the top. Own WiFi is set on the LCD under Settings > Network.

- **Several clients at once.** The web app and Stellarium share the mount: the bridge sends one command at a time
  to the board, STOP always goes first, and a GoTo target (`:Sr`, `:Sd`, then `:MS`) is held for its sender for 2 s.
  Up to 2 browser pages and 2 Stellarium connections.
- **Stellarium** (Mobile or desktop): telescope type Meade LX200, host the bridge's IP, port **4030**.
- **Location.** A plain-HTTP page gets no GPS from the browser. Settings > Setup > Use phone location opens one
  GitHub Pages page (`pages/loc.html`) when the phone has internet; it asks for GPS and hands the position back.
  `.github/workflows/pages.yml` publishes `pages/` on every push to `main` (or run it by hand). Once, the repo owner
  sets Settings > Pages > Source: GitHub Actions, and allows `main` under Settings > Environments > github-pages
  (only the default branch, `dev`, may deploy there at first).
  Otherwise type the site (the board remembers the last one). See `docs/architecture.md` §6.
- **Clock.** On connect the app sets the board's date, time and UTC offset from the phone when the board has none, and
  silently when it is more than 2 s off while idle and not synced; otherwise it offers the update (it clears a Sync).
  With no phone, a bridge joined to a hotspot with internet takes UTC from SNTP and sets the board's date and time
  once per boot, only when nobody has set them since the board booted, never under a Sync and not while the mount tracks; it keeps the board's stored UTC offset (a
  fresh board shows UTC on the LCD until a phone connects while the mount is idle and not synced: the page then sends its zone). See `docs/architecture.md` §6 "Time sources".
- **Easy start** (Main menu > Easy start), after the clock and the site are set:
  1. If the level sensor is fitted and the mount is not homed and levelled, it offers **Home + level** first (or Skip).
  2. It shows the 3 best alignment stars (or the Moon or a bright planet) now: well up, away from the Sun and the
     Moon, bright, a short slew, with Alt/Az and a hint such as "low in the SE". Tap one: the mount slews there.
  3. Centre it on the cross in the live view with the pad (or in the eyepiece), then **SYNC**. With plate solving in
     the bridge, **Solve & Sync** does that by itself.
  4. It offers a second star more than 60° away: GoTo, centre, and before its SYNC the page shows how far you had to
     move it (arc-minutes): that is how good the alignment is. **Finish** skips it.
- **Home-screen icon.** The app is a bookmark with an icon, not an installed app (plain HTTP cannot be installed).
  iPhone: open it in Safari, Share, Add to Home Screen. Android: in Chrome, ⋮, Add to home screen. The page is a night
  theme (black and dim red) so it does not spoil dark adaptation. Icons: `firmware/esp32/tools/make_icon.py` writes
  `app/icon-180.png`.
- **Updates from the phone, no PC.** The phone page is built into the bridge firmware, so one image updates
  everything, and the bridge takes only images signed with the project's release key (anyone on its WiFi could flash
  it otherwise). Settings > Update shows this bridge's version and the latest GitHub release:
  - *Online:* join the bridge to a phone hotspot with mobile data (Network page), tap **Check for update**, then
    **Install vX.Y.Z**. The bridge downloads the release itself, checks the signature and restarts.
  - *Offline:* download `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the release page onto the phone,
    pick both in the Update form (or `http://oafe.local/update`, a bare uploader that works even if the page is broken)
    and upload.
  Either way an unsigned or wrongly signed file is refused and the old version keeps running. A file not newer than
  the bridge (going back to an older release, or reinstalling the same one) is installed only after you confirm the
  versions the page shows. The update is refused
  while the mount moves (GoTo, home, level run, manual slew), autofocus or an imaging session runs, and the restart
  waits until it stands still. Releases v0.12.0 and older are not signed and cannot be installed this way; a board
  still on v0.12.0 takes the first signed release from the Update form as before (only the `.bin`). A locally built
  `firmware.bin` is unsigned: flash it over USB.
- **Releases (maintainer).** The release key lives outside the repo in `~/.oae-keys/bridge-release-ed25519.pem`
  (back it up offline; losing it means every bridge needs a USB flash with a new public key). For each release:
  set `OAFE_BRIDGE_VERSION` in `firmware/esp32/src/core/Version.hpp` to the tag (without `v`), build,
  `cp firmware/esp32/.pio/build/esp32s3cam/firmware.bin bridge-firmware.bin`, then
  `.venv/Scripts/python.exe tools/sign_release.py sign bridge-firmware.bin` (writes `bridge-firmware.bin.sig`,
  `<version>:<hex>`, after checking the key matches `kReleasePubKey` in `firmware/esp32/include/BridgeConfig.hpp` and the
  image's version matches `Version.hpp`), `... verify bridge-firmware.bin`, and attach both files (with
  `robin-firmware.bin`) to the GitHub release. Do not rebuild after signing. Never attach the star catalog (Tycho-2 data)
  to a release. Only tags of the form `vX.Y.Z` count as firmware versions. The bridge also checks for a newer release
  by itself whenever it has internet (each hotspot connection, then every 6 h) and shows a banner; it never installs
  on its own.
- **microSD card.** The app's SD section shows the card's size and free space and formats it (FAT32, after a confirm
  step; this may take a while on a big card). A new card over 32 GB comes as exFAT, which the bridge cannot read until
  it is formatted. The bridge never formats a card by itself. Not yet tried with a card on the bench board.
- **Build and flash** (once over USB, the board's own USB-C port with the Robin link cable unplugged; first read the
  safety note above):

  ```powershell
  cd firmware\esp32
  ..\..\.venv\Scripts\pio.exe run -e esp32s3cam -t upload   # build and flash
  ..\..\.venv\Scripts\pio.exe test -e native                # host unit tests (.tools\mingw64\bin on PATH)
  ```

  Pins, ports, the default WiFi name and password and other tunables are constants in
  `firmware/esp32/include/BridgeConfig.hpp` (rebuild and flash to change). Wiring: `docs/wiring.md` "ESP32-S3 CAM bridge"
  (the ESP32 end of the Robin link is GPIO41 RX, GPIO42 TX).

### Planes (disabled for now)

Switched off in the current build: the bridge makes no ADS-B requests and the page shows no Planes section
(`OAFE_PLANES` in `firmware/esp32/include/BridgeConfig.hpp`; build with `-DOAFE_PLANES=1` to try it). As it worked before:

Point page > Planes > Show planes. The bridge needs internet: save a phone hotspot that has mobile data (Settings >
Network); the bridge joins it while nobody is on its own WiFi, and the phone can stay on `OAFE-Bridge`. The list (from
adsb.lol, every 15 s while the Planes list is open) shows each plane's altitude and azimuth from your site, distance and
height, highest first. Set the site from the phone's GPS once (Settings > Setup): the look angles use that
full-precision fix and its altitude.

adsb.lol allows about 500 requests a day per address without a key. The bridge counts its requests per UTC day (per
boot until it has the time from the internet), shows how many are left under the list and stops at 450 ("used up",
back at 00:00 UTC). A track takes one request every 2 s (at most 90 in its 3 minutes). A free adsb.lol API key (their
site's request form) raises the limit: enter it under **adsb.lol API key**; the bridge stores it, sends it only to
adsb.lol (`x-api-key`) and then allows 950 a day.

Track (after a confirm) makes the bridge send the mount a new GoTo every second, aimed 1.5 s ahead of the plane. **The
mount slews fast: keep a hand on STOP.** It stops on its own after 3 minutes, when the data is over 5 s old, the plane is
below the minimum altitude + 2 deg, faster than 2 deg/s in RA or Dec, or within 1 h of the RA limit where the mount
would flip (north: around 1 h east of the meridian), on any STOP (app, Stellarium, LCD) and when you leave the page. It
keeps going if the phone locks.

### Camera: telescope and optics

Settings > Optics sets the optics up in three steps:

1. **Telescope**: name (optional), focal length and aperture, then Save. Steps 2 and 3 stay greyed out until a
   telescope is saved. **New telescope** starts empty (the lists and presets go, the camera settings stay); **Stock kit**
   brings back the defaults.
2. **Eyepieces and Barlows**: add, edit (pencil) or remove eyepieces (focal length, optional apparent field; up to 8)
   and Barlows or reducers (factor, up to 6; "none" is always there). Removing one also removes the presets that use it.
3. **Presets**: a grid of eyepieces (rows) by Barlows (columns, "none" first). Tick a cell and that combination becomes
   a preset (up to 16), with its pixel scale ("/px), field, magnification and a warning when the exit pupil is wider
   than the camera lens (~1.5 mm: light lost, e.g. the 25 mm) or the eyepiece's field circle is narrower than the frame.
   Presets can be renamed ("Moon", "Deep sky"). With the camera at prime focus the grid is one row: a preset per Barlow.

Below the steps, **Camera** sets afocal (behind the eyepiece) or prime focus, the camera lens, the pixel size and the
stack JPEG white balance. Each camera mode keeps its own presets.

The **Optics** chip on the Status page (and on the Camera page) shows the preset in use with its pixel scale. Picking
another one opens a confirm ("Switch to 12.5 mm + 3x? Pixel scale 0.48"/px, plate solving and guiding use it.") and
only Switch changes it. The same confirm comes with every other change of the preset in use: Use in the preset list,
the camera mode, unticking it, or removing the eyepiece or Barlow it uses (the first other preset of the mode takes over,
or none: then the pixel scale is unknown and plate solving searches its whole range). While an imaging session, a plate
solve or guiding runs, the bridge refuses anything that would move the pixel scale (stop it first).

The bridge derives the pixel scale and the field of view from the preset in use, and the Camera page shows both with
the focal length, the visual magnification and the exit pupil. Plate solving starts its search at that scale, guiding
converts pixels to arcseconds with it, and every FITS file gets `FOCALLEN`, `XPIXSZ`/`YPIXSZ`, `PIXSCALE`, `TELESCOP`
and the eyepiece and Barlow in a comment (Siril and ASTAP read them). The defaults are the stock 76/700 kit: 25, 12.5
and 8 mm eyepieces, 2x / 3x Barlows and a 0.5x reducer, presets 25, 12.5 (in use) and 8 mm without a Barlow, the
OV5640 (1.4 um pixels) afocal behind the eyepiece through its own ~3.6 mm lens: about 1.43"/px and a 1.02 x 0.76 deg
frame with the 12.5 mm. A bridge updated from v0.13.0 keeps its settings: the eyepiece and Barlow selected then become
its first preset. The module lens focal length is only typical: after a good plate solve, **Use measured** sets it from
the measured scale.

### Camera: imaging sessions

Camera page > Imaging session: exposure (0.01-50 s), frame count, gain (x1-x16), a target name and Dark, then Start. The
bridge takes long RAW exposures with the OV5640 (full driver frame, 8-bit RAW, Bayer BGGR), saves each to the SD card
as FITS and stacks them when the last one is in; the page shows progress and then the stretched stack in colour (full size, scaled to the screen). Live
view, captures and autofocus wait while it runs; Stop keeps (and stacks) the frames so far. On the card:

```
OAFE/RAW/<id>/<id>_0001.fits ...   RAW frames (16-bit FITS, BAYERPAT BGGR), Siril / DeepSkyStacker ready
OAFE/RAW/<id>/session.txt          settings, sensor registers, per-frame light level and stats, alignment, noise check
OAFE/STACK/<id>_stack.fits         the mean (32-bit float, 0..1), still Bayer: debayer BGGR in Siril
OAFE/STACK/<id>_stack.jpg          the stack in colour, full 2556x1920 (bilinear demosaic, stretched)
OAFE/DARK/<exp>s_g<gain>_dark.fits master dark (32-bit float), the stack of a Dark session
```

The stack JPEG is white-balanced from the stack itself (grey world above each colour's black level; the FITS keeps the
sensor's colours, its header and session.txt record the gains); Settings > Optics > Camera can fix the red and blue
gains instead (0 and 0 = automatic). While a session runs the panel warns **Overexposed** when more than about 1 % of
a frame is at full scale: use a shorter exposure or less gain.

The Session panel links every file of the last session (stack JPEG and FITS, session.txt, each RAW frame) for download
to the phone at full size.

Darks: tick Dark, put the cap on and run a session with the exposure and gain of your lights (10+ frames). Its stack
becomes the master dark for that exposure and gain (a newer one replaces it); every later light session with the same
exposure and gain subtracts it before stacking (hot pixels and the ~67 ADU black level go), session.txt and the stack
FITS (`HISTORY`) say so. No matching master dark: the stack is made as before.

`<id>` is `YYYYMMDD-HHMMSS_<target>_<exp>s_x<count>` (phone UTC time), or `S0001_<target>_...` without a time. The
first frame comes 60 s after Start (the sensor settles); then each frame takes one exposure (from about 10 s up)
or 2 x the exposure plus ~5 s to write (9.8 MB at about 2 MB/s) for short ones. Limits of this board: 2556x1920 of the
sensor's 2592x1944 and 8 of its 10 bits (`docs/architecture.md` "Photo rule").

### Camera: plate solving and polar alignment

The bridge finds where the telescope really points by matching a short RAW exposure against a star catalog on the SD
card, near the mount's position (5 deg around it by default). The catalog, `OAFE/CATALOG/stars.bin` (about 16 MB, 2.0
million stars, Tycho-2 to VT 12), lives on the bridge's card only. Three ways to get it there (Settings > SD card >
Star catalog shows what is on the card):

- **Build it on the bridge.** With the bridge joined to a phone hotspot with mobile data, tap **Build from
  Tycho-2**: the bridge downloads the original Tycho-2 files from CDS (`tyc2.dat.00..19.gz` and `suppl_1.dat.gz`,
  about 160 MB of mobile data; the CfA VizieR mirror if CDS fails), unpacks and converts them one at a time and writes
  the same `stars.bin` as the PC script. Expect roughly 10-20 minutes (estimated, not yet timed on the board). It
  pauses while the mount moves or a session or plate solve runs and carries on later from the last finished file,
  also after a restart (tap **Build** again: it skips the finished files); **Cancel the build** deletes what it
  downloaded. The bridge never starts it by itself: while the card has no catalog and the hotspot has internet, the
  page shows a "Star catalog missing" banner with a **Build** button.
- **Upload from the phone.** Make `stars.bin` on a PC (below), pick it under Star catalog and tap **Upload to the
  card** (64 KB pieces; STOP keeps working; the old catalog stays until the new one is complete).
- **Card reader.** Copy `stars.bin` to the card as `OAFE/CATALOG/stars.bin`.

To make it on a PC (about 170 MB download; also writes `stars.bin.sha256`):

```
.venv/Scripts/python.exe firmware/esp32/tools/make_catalog.py --cache <download folder> --out <folder>/stars.bin
```

**Catalog licence.** The catalog is data, not code, and not under this repository's licence: Tycho-2 is CC BY-NC 3.0
IGO, free for non-commercial use with credit. This project does not ship or redistribute it: your own bridge or PC
downloads it from CDS. Source: the Tycho-2 Catalogue (Høg et al. 2000, A&A 355,
L27), CDS catalogue I/259, read from the CfA VizieR mirror `https://vizier.cfa.harvard.edu/ftp/cats/I/259/` (the CDS
primary `https://cdsarc.cds.unistra.fr/ftp/I/259/` is tried too; it did not resolve on 2026-11-30). Licence
CC-BY-NC-3.0 IGO (non-commercial use with credit); the data is never committed here. Acknowledgement: this uses the
VizieR catalogue access tool, CDS, Strasbourg, France.

**SD card check.** Every time the bridge mounts the card (boot, card inserted, after a format) it checks the folders
(`/OAFE`, `/OAFE/RAW`, `/OAFE/STACK`, `/OAFE/DARK`, `/OAFE/CATALOG`, `/DCIM`), makes missing ones, moves a file that sits
where a folder belongs to `<name>.bad-<n>`, removes leftover `*.part` files and lists sessions whose stack never
finished (re-stack them on the Camera page). It never deletes photos, frames, stacks or darks, and never formats on
its own: an unreadable card is reported on Settings > SD card, which offers the Format. The last result is in
`OAFE/boot-check.txt`.

Camera page > Plate solve: exposure and gain, then **Solve** (about 3 x the exposure, then the search: a few seconds
once a first solve has stored the image scale, longer the first time). The result shows RA/Dec (of date), the offset
from the mount, rotation, scale and the fit error. **Sync** tells the Robin it points there; **Solve + GoTo again**
reads the Robin's target, solves, syncs and goes to the target again. The search starts at the scale of the optics preset
in use (switch it on the Status or Camera page when you change the eyepiece or Barlow). A solve needs about 8 or more stars in the frame:
Tycho-2 has only 14-17 stars down to VT 12 in the ~1 deg field near the galactic poles, so pick a field with brighter
stars (or the Milky Way) and a longer exposure if it says "too few stars".

**Polar alignment** (same page): point roughly at the pole region (any field with stars works), set the RA turn
(default 60 deg) and Start: the bridge solves, turns RA, solves again and shows "Raise/Lower ALT by x'" and "Turn AZ
left/right by y'" (as seen from behind the mount, facing the pole). If the turn would pass the RA limit the bridge turns
the other way, or says so (then GoTo nearer home first). Turn the knobs (or **Correct ALT**, which moves the ALT motor
by the error, once per result), then **Solve again**; repeat until both are a few arcmin. Do not move DEC in between. The site
(latitude, longitude) and the phone's time are needed. Refraction is not counted (about 1' at 40 deg).

### Camera: autoguiding

Camera page > Guide. Point near the target with tracking on, set the exposure (default 2 s) and **Calibrate**: the bridge
sends guide pulses (`:Mg`) in RA and DEC and measures how the star field moves (about 6 pulses, a minute), giving the
camera angle, the px/s of each axis, a DEC backlash and the scale (the arcsec numbers use the optics preset's scale;
each DEC correction that reverses direction starts with that much extra, at most the max pulse). **Start** then corrects what drifts, from short guide
exposures or from the frames of a running imaging session (one correction per frame); the panel graphs the error and the
RMS. Calibrate near the declination you will image (the RA rate changes with cos dec) and again after turning the
camera. **Any STOP, GoTo, park, home, jog or tracking off ends guiding**, from the app, Stellarium or the LCD.

## Onboard screen

The stock Ender 3 LCD (128×64, knob with click, buzzer) runs the mount with no phone. It plugs
into the board's "Ender-3 EXP1" header; pins in [docs/wiring.md](docs/wiring.md).

- **Turn** moves the cursor, or changes the field in an editor. **Click** selects. **Hold** goes
  back. In an editor, hold goes to the previous field (on the first field it cancels).
- **Any click or hold stops motion.** While the mount slews, jogs, parks or homes, a click or hold
  on any screen issues STOP, which halts every motor including tracking. The footer shows
  `click: STOP`. Turning the knob does nothing during motion, except on the Adjust screen.
- **Point:** RA, then Dec, then a confirm screen; turn to pick GO or SYNC, click to run it.
- **Adjust:** turn to move the selected axis (RA, DEC, and AZ, ALT or Focus when fitted) by one step
  size per detent; click picks the next axis, and after the last axis comes an **Options** stop; hold
  goes back to the main menu. A click while a move runs stops it and stays on Adjust. The screen
  shows the axis position and what a step is in degrees. Click on the Options stop opens the options:
  **Axis** (starts on the axis you last moved; click picks another), **Step size** for that axis (RA
  and DEC 10 to 50 000 steps, AZ and ALT 100 to 300 000, Focus 1 to 10 000), Sync on target,
  **Set <axis> home** (that axis only), **Set home all** (every axis; AZ and ALT are kept across power
  cycles, the Robin's own Focus until the next boot; the bridge's focus keeps its zero, set only by Set Focus home
  and kept across power cycles, since its 0 is the inner end of travel) and Go home. Hold or Back on the options, and either home
  confirm, return to Adjust on the chosen axis. Use it to line the mount up with the OAE markers, then
  set home (only while idle; it works before date and time are set). Sync on target uses the last
  Point coordinates.
- **Point and Track here stay locked** until both date and time are set since boot. The status
  screen names what is missing; click the warning to go straight to Date, then Time.
- **GoTo refuses** targets below the minimum altitude or within 15° of the Sun. The refused screen
  returns to the editor with the values kept. LX200 GoTos (Stellarium, the phone) get the same checks, plus
  date and time set: set the clock and site before the first GoTo.
- **Setup** (under Settings) shows a read-only **Polar alt**, the latitude without its sign, for setting the
  mount's polar axis elevation.
- **Settings > Motors** (also on the phone under Settings > Mount) sets, per motor, the run current, hold %, Stealth or
  Spread, invert, speed and acceleration, plus the RA and DEC steps per degree. Changes apply at once and are stored; the
  rows are locked while the mount tracks or moves. Currents can only go down from the configured (rated) values.
  **Backlash** (the last row of each motor, in steps, 0 = off) is the gear slack the motor turns through first, uncounted,
  whenever it reverses, so positions stay true; it can also change while tracking. To measure it: jog the axis one way,
  then step it back in small Adjust steps while watching the live view (or a mark on the gear) and count the steps until
  the image starts to move; that count is the backlash. For DEC, after a guide calibration, **Use as DEC backlash** on the
  Guide panel fills it in (the calibration measures at most one 5 s pulse, about 38" or 20 DEC steps on the stock gearing;
  a larger backlash shows as "over n steps": measure it by hand then). The focus motor has its own **Backlash** (half steps) on the Adjust page's focus tab.
- **Settings** has language (EN/TR), minimum altitude, beep, and supply (Auto, 12, 15, 20 or 24 V,
  default Auto with the supply sense, else 24 V; 15 V suits USB-PD power banks). Supply sets the TMC2209 starting values and caps slew
  speed at 70 % on 12 V and 87.5 % on 15 V (full speed from 20 V). Language, minimum altitude, beep,
  supply and Own WiFi are kept across power cycles; date and time are not (no clock battery), they come
  from the phone or the LCD.
- **Supply Auto** picks 12, 15, 20 or 24 V by itself from the supply-sense plug on J8: see
  [Supply Auto: setup and calibration](#supply-auto-setup-and-calibration) below.
- **Settings > Drivers** checks the RA, DEC, AZ and ALT TMC2209s: click, and each axis makes a short
  out-and-back move while the board reads its driver; the page then names No UART, a reset, overtemperature, or an
  open or shorted coil (a crossed coil pair is not detected, see [wiring](docs/wiring.md)). Any click stops it.
- **Settings > Network** shows what the ESP32 bridge reports: mode (Hotspot, Own WiFi, Connecting,
  Off, or No bridge when it has been silent for 5 s), WiFi name, IP address, clients and, in Hotspot
  mode, the signal. Click to change **Own WiFi**: On (the default: always its own access point), Auto (own
  access point when no phone hotspot shows up within about 20 s) or Off (phone hotspot only).

## Supply Auto: setup and calibration

The Robin E3 cannot measure its input voltage on its own (its only dividers feed the 5 V regulator), so
a two-resistor plug on the unused bed-thermistor socket **J8 (TB, PA1)** lets the firmware read it
(`SUPPLY_SENSE 1`, on in the example config). With a USB-PD trigger such as the ZY12PDN, which gives
15 V from a power bank and 20 V from a wall adapter on the same setting, the firmware then follows the
source by itself.

**1. Make the plug** (power off while fitting it; pinout and on-board circuit in `docs/wiring.md`):

| Part | From | To |
|---|---|---|
| R_top 100 kΩ, 1 % | supply + (after the 3 A fuse) | J8 pin 1 |
| R_bot 10 kΩ, 1 % | J8 pin 1 | J8 pin 2 (GND) |

A plug in backwards or a missing, open or shorted divider never reads as a valid voltage.

**2. Turn Auto on:** Settings > Supply, click until the row shows `Auto`. A blank board starts in Auto;
a board upgraded from v0.5.0 or older keeps its manual voltage until Auto is picked once.

**3. Check it:**

- The row shows the applied voltage and the measurement: `Auto 15 15.1` (TR `Oto 15 15.1`), or
  `Auto 15 --` with no valid reading (no plug), which keeps the last voltage.
- Power bank: about 15. Wall adapter: about 20.
- It applies a value once the reading stays 2 s inside that value's window, and only while the mount is
  not moving (tracking is fine; it never switches in the same moment a GoTo, Home or Park starts):

  | Applies | Reading window |
  |---|---|
  | 12 V | 10.5 – 14.2 V |
  | 15 V | 14.2 – 16.5 V |
  | 20 V | 18.5 – 21.5 V |
  | 24 V | 22.5 – 25.5 V |

  Readings between the windows change nothing. Leaving 12 V for 15 V needs 14.5 V (0.3 V hysteresis),
  so a 12 V lead-acid or LiFePO4 battery on charge (13.2 – 14.4 V) stays on 12 V.
- A click leaves Auto for the applied voltage (nothing changes), then steps through the other values
  and back to Auto. Manual values ignore the sense input and show the measurement in brackets,
  e.g. `15 V (15.1)`.

**4. Calibrate once.** The divider is sensitive (1 % on a resistor is about 0.4 V) and the firmware
assumes the board's 3.3 V rail exactly, so an uncalibrated reading can be off by about a volt; 12 and
15 V are the pair most likely to be confused.

1. Run with `SUPPLY_SENSE_CAL 1.0` (the default, `Configuration_adv.hpp`; override it in the local config).
2. Measure the supply with a meter, ideally at about 20 V (the wall adapter), and note the voltage the
   Supply row shows at the same time.
3. Set `SUPPLY_SENSE_CAL` = meter ÷ shown (for example 20.1 ÷ 19.7 = 1.02). To refine a value later:
   new = old × meter ÷ shown.
4. Rebuild and flash, then check the shown value against the meter on both the power bank and the
   adapter.

If the shown value is still far off after calibrating, check the board's R20 pull-up (4.7 kΩ; its
tolerance enters the reading) and the resistor values in the plug.

## Motor noise (TMC2209)

RA, DEC, AZ and ALT run stealthChop at idle, tracking and guiding, and spreadCycle only when moving fast. If a motor still hisses,
set these as `#define`s in your local config: `TMC_PWM_FREQ` 3 (58 kHz) or 1 (35 kHz), `RA_HOLD_PERCENT` / `DEC_HOLD_PERCENT`
lower (30) if the hiss is at standstill, `TMC_TOFF` 4 or 5, or `TMC_TPWMTHRS` raised (3000) to stay in stealthChop for faster
moves. More hold means more torque and heat, less hold means quieter but a softer stop.
