# OAC: OpenAstroCam

> **Unofficial and highly opinionated personal project.** OpenAstroCam is an independent project, not affiliated with
> OpenAstroTech or with OpenAstro (openastro.net). It works with the OpenAstroExplorer mount.

OAC runs an **OpenAstroExplorer (OAE)** mount from an **MKS Robin E3** 3D-printer board, with an **ESP32-S3 camera**
on the telescope that links the board to your phone over WiFi. Point, GoTo, align, plate-solve, guide and take stacked
images from your phone's browser (no app, no internet in the field), or run the mount from the board's own small screen
and knob with no phone at all. Two firmware parts: **OAC Motus (the mount controller)** runs the mount on the controller board (a fork of
[OpenAstroTracker-Firmware](https://github.com/OpenAstroTech/OpenAstroTracker-Firmware) v1.14.0), and **OAC Iris (the camera module)**
runs the ESP32-S3 camera module (WiFi, phone page, camera).

Hardware: the controller board, the OAE mount's motors, the ESP32-S3 camera module with its focus motor, and the stock
Ender-3 LCD. Home is set at the OAE marks by eye, then plate solving refines it. Details:
[Hardware](https://github.com/birkanozer/openastrocam/wiki/Hardware).

<!-- PHOTO: the mount with the camera module on the eyepiece and the phone page open (add images/hero.jpg, then replace this line with an image link) -->
*Photo of the rig: to be added.*

## Quick install

One command, on a computer with the boards at hand. Windows (PowerShell):

```powershell
irm https://raw.githubusercontent.com/birkanozer/openastrocam/dev/install.ps1 | iex
```

Linux (native Linux, not WSL) / macOS (not tested):

```bash
curl -fsSL https://raw.githubusercontent.com/birkanozer/openastrocam/dev/install.sh | bash
```

What it does:

- Downloads the project into a folder you pick (default `~/openastrocam`) and installs Python, PlatformIO and the toolchains
  inside it (nothing outside it without asking you first).
- Checks the USB drivers and permissions for the ST-Link and the ESP32.
- Asks for your boards and settings (motors, LCD languages, WiFi name and password) and writes the config
  files.
- Builds and flashes Motus over ST-Link and/or the ESP32 over USB, with the safety checks below.

Rather do it by hand? [Manual Installation](https://github.com/birkanozer/openastrocam/wiki/Manual-Installation).
Options and troubleshooting of the installer: [Installer](https://github.com/birkanozer/openastrocam/wiki/Installer).

## Updates

After the first install both boards update from the phone (Settings > Update), over WiFi: **Stable** (tested releases,
the default) or **Beta** (pre-releases first), chosen on the device; your setup (motors, limits, languages, sensor) is
stored on the board and kept. **Official** images (one per supported board, built and signed from a release tag) update
this way; a **custom build** (your own compile) does not: Iris and the phone page say "Custom build" and its WiFi
updates are off, so update it with the installer. Details: [Updates](https://github.com/birkanozer/openastrocam/wiki/Updates).

## Index

Everything else lives in the [wiki](https://github.com/birkanozer/openastrocam/wiki):

| Get started | Use | Build |
| --- | --- | --- |
| [Hardware](https://github.com/birkanozer/openastrocam/wiki/Hardware) | [Motus LCD Guide](https://github.com/birkanozer/openastrocam/wiki/Motus-LCD-Guide) | [Configuration](https://github.com/birkanozer/openastrocam/wiki/Configuration) |
| [Installer](https://github.com/birkanozer/openastrocam/wiki/Installer) | [Iris and Phone Guide](https://github.com/birkanozer/openastrocam/wiki/Iris-and-Phone-Guide) | [Supported Boards](https://github.com/birkanozer/openastrocam/wiki/Supported-Boards) |
| [Manual Installation](https://github.com/birkanozer/openastrocam/wiki/Manual-Installation) | [Camera and Imaging](https://github.com/birkanozer/openastrocam/wiki/Camera-and-Imaging) | [Porting a Board](https://github.com/birkanozer/openastrocam/wiki/Porting-a-Board) |
| [Onboarding](https://github.com/birkanozer/openastrocam/wiki/Onboarding) | [Star Catalog](https://github.com/birkanozer/openastrocam/wiki/Star-Catalog) | [Supply Sense](https://github.com/birkanozer/openastrocam/wiki/Supply-Sense) |
| | [Field Reference](https://github.com/birkanozer/openastrocam/wiki/Field-Reference) | [Adding a Language](https://github.com/birkanozer/openastrocam/wiki/Adding-a-Language) |
| | [Updates](https://github.com/birkanozer/openastrocam/wiki/Updates) | [Contributing](https://github.com/birkanozer/openastrocam/wiki/Contributing) |
| | [Troubleshooting](https://github.com/birkanozer/openastrocam/wiki/Troubleshooting) · [FAQ](https://github.com/birkanozer/openastrocam/wiki/FAQ) · [Glossary](https://github.com/birkanozer/openastrocam/wiki/Glossary) | |

Web pages (GitHub Pages, no install, any phone or computer):

- [Imaging calculator](https://birkanozer.github.io/openastrocam/calc.html): what your telescope, eyepieces, Barlows and camera
  can reach from your site, tonight and over the year, and a session planner with the Moon.
- [Imaging explainer](https://birkanozer.github.io/openastrocam/explain.html): surface brightness, exit pupil, read noise,
  throughput, the sky, the Moon and sky-glow removal, in plain words, worked out for your own rig.
- [Image compare](https://birkanozer.github.io/openastrocam/compare.html): FITS and JPEG files from Iris (or FITS from any
  software) side by side with one zoom, one stretch, blink, a pixel probe and a header table; nothing leaves the browser.
- [Location hop](https://birkanozer.github.io/openastrocam/loc.html): hands the phone's GPS position to the Iris page (opened
  from Iris's Settings > Location).

The wiki's source is [docs/wiki/](docs/wiki/) in this repository. Design and roadmap:
[docs/architecture.md](docs/architecture.md). Pins: [docs/wiring.md](docs/wiring.md). What changed:
[CHANGELOG.md](CHANGELOG.md).

## Supported boards

<!-- Kept in sync with docs/boards.md (details, reasons, envs) and the wiki's Supported Boards page. -->

| Board | Vendor | MCU | Role | Status | Notes |
| --- | --- | --- | --- | --- | --- |
| Robin E3 v1.1 | MKS | STM32F103RCT6 | controller | **Fully supported** | env `robin_e3`; the project's rig |
| ESP32-S3 WROOM CAM | Freenove / clones | ESP32-S3 (8 MB PSRAM) | Iris + camera | **Fully supported** | env `esp32s3cam` |
| SKR Mini E3 V2.0 | BIGTREETECH | STM32F103RCT6 | controller | Built, not tested | env `skr_mini_e3_v2`; Iris on the TFT header |
| SKR Mini E3 V1.2 | BIGTREETECH | STM32F103RCT6 | controller | Built, not tested | env `skr_mini_e3_v1_2` |
| Robin Nano V3.x | MKS | STM32F407VET6/VGT6 | controller | Built, not tested | env `robin_nano_v3`; Iris on the WIFI header |
| Robin E3D v1.1 | MKS | STM32F103RCT6 | controller | Planned | expected to run `robin_e3` (same pin map) |
| SKR Mini E3 V3.0 | BIGTREETECH | STM32G0B1RET6 | controller | Planned | Cortex-M0+ LCD timing, board file |
| SKR Pico | BIGTREETECH | RP2040 | controller | Planned | upstream OAT only so far |
| XIAO ESP32S3 Sense | Seeed Studio | ESP32-S3 | Iris + camera | Planned | pins to check |
| Creality v4.2.2 / v4.2.7 | Creality | STM32F103RET6 | controller | Not planned (for now) | standalone drivers, shared enable, Iris UART unclear |
| ESP32-CAM | AI-Thinker | ESP32 | Iris + camera | Not planned | not S3, no free pins |
| RAMPS / MKS Gen L / ESP32 OAT boards | various | ATmega2560 / ESP32 | controller | Not planned | use upstream OAT |

**Fully supported**: tested on hardware. **Built, not tested**: pins from the vendor's pinout, builds in the gate,
never run on the board: bench-test it first. **Under testing**: being run on the board now. **Planned**, **Not
planned**: reasons in [docs/boards.md](docs/boards.md).
A board moves up with a pull request and a bench-test report (board report issue template); the maintainer
decides. Only Under testing and Fully supported boards get official (signed) release images; the others are custom
builds. Add your board: [how a board gets on the list](docs/boards.md#how-a-board-gets-on-the-list-and-moves-up)
([wiki](https://github.com/birkanozer/openastrocam/wiki/Supported-Boards#how-a-board-gets-on-the-list-and-moves-up)), porting:
[docs/porting-a-board.md](docs/porting-a-board.md).

## Languages

| Part | Languages |
| --- | --- |
| Phone page | English, Turkish, French, German, Spanish (menu at the top right; the first visit follows the phone's language) |
| Onboard LCD | English, Turkish, French, German, Spanish in the official images (Settings > Language picks one); a custom build may link fewer |
| README, wiki, docs | English |

## Roadmap

Planned:

- **Non-Latin LCD languages** (Cyrillic, Greek, ...): separate official image variants per board with a language pack
  (own font glyph subset and texts, e.g. `motus-<board>-cyr-firmware.bin`), same settings and update channels;
  Iris offers the variant matching the installed one (the image header already reserves the variant field).
- **New boards**: bench-test the SKR Mini E3 V2.0 / V1.2 and the Robin Nano V3 (built, never run), then the Robin E3D,
  SKR Mini E3 V3, SKR Pico and the XIAO ESP32S3 Sense as a second camera board. Each through
  [docs/porting-a-board.md](docs/porting-a-board.md).

## Safety

A motorised mount with a 12 to 24 V supply and a 15 V link cable. Before powering anything:

- **The Motus-to-ESP32 cable is not USB: it carries 15 V on VBUS.** Never plug it into a computer, phone, charger or
  power bank (15 V can destroy that device and puts USB signals on the board's serial pins), and never into the ESP32's
  own USB-C port. **Label both ends "15 V – NOT USB"**; a non-USB connector (GX12 4-pin, JST-SM) is safer still. The
  220 Ω resistors on the data lines do not make 15 V on VBUS safe.
- **Power Motus off before connecting or disconnecting** the link cable or the supply-sense plug.
- **Flash Motus only with the board on its 12/24 V supply**, and never wire the ST-Link's 3V3 pin. An ST-Link alone
  back-powers it at about 2 V.
  Flashing overwrites the board's factory image (about 31 KB at `0x08000000`, probably the MKS bootloader: SD-card
  updates stop working); read the factory flash out first if you want to go back to it.
- **Unplug the link cable before connecting the ESP32's own USB-C port** to a computer to flash it.
- **Set the camera module's Mini-360 to 5.1 V before connecting the ESP32** (its factory output can destroy it) and
  feed it only 15 V (its input limit is about 23 V).
- **Change the default WiFi password** (`OAC-Iris` / `oac12345`): anyone on the WiFi can drive the mount.
- **Keep a hand on STOP** during GoTos and any first test: the mount slews fast. Any STOP (phone,
  Stellarium, a click on the LCD) halts every motor.
- Try homing, limits and the first GoTos with the mount **unloaded**.

Full rules and wiring: [Hardware](https://github.com/birkanozer/openastrocam/wiki/Hardware).

## Credits

- **[OpenAstroTech](https://github.com/OpenAstroTech)**: the OpenAstroExplorer (OAE) mount (mechanical design, CC BY-NC
  4.0) and **[OpenAstroTracker-Firmware](https://github.com/OpenAstroTech/OpenAstroTracker-Firmware)** (MIT, © 2020
  OpenAstroTech), which `firmware/motus/` forks. For the official firmware and support, go there.
- Libraries: AccelStepper, TMCStepper, U8g2, the STM32duino core, arduino-esp32, ESP-IDF, esp32-camera, esp_littlefs
  and others. Data and formulas: Tycho-2, Hipparcos, the IAU Catalog of Star Names, SIMBAD, Jean Meeus's *Astronomical
  Algorithms*, JPL's "Approximate Positions of the Planets".
- *This product uses the Tycho-2 Catalogue (Høg et al. 2000, A&A 355, L27), based on observations made with the ESA
  Hipparcos satellite, accessed through the CDS catalogue service (I/259), licence CC BY-NC 3.0 IGO. This research has
  made use of the VizieR catalogue access tool and of the SIMBAD database, operated at CDS, Strasbourg, France.*
- Versions, licences, copyright lines and what they mean for the firmware images:
  **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)**. Full licence texts: [licenses/](licenses/).

## Licence

**GPL-3.0-or-later** ([LICENSE](LICENSE)), the Motus and Iris firmware images included. Files taken from
OpenAstroTracker-Firmware keep their MIT notice ([firmware/motus/LICENSE](firmware/motus/LICENSE)) and are combined
here under GPL-3.0; the other third-party parts are GPL-3.0-compatible. The Tycho-2 star catalog (CC BY-NC) is never
shipped: Iris or your PC builds it from CDS. The OAE mechanical design (CC BY-NC, OpenAstroTech) is not
redistributed here.

## Disclaimer

OAC is an independent project, not affiliated with OpenAstroTech or with OpenAstro (openastro.net). It builds on OpenAstroTracker-Firmware
and runs the OpenAstroExplorer mount, both by OpenAstroTech: credit to them. It moves heavy equipment: use it at your
own risk, with no warranty of any kind.
