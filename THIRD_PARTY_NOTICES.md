# Third-party notices

This project (an unofficial OpenAstroExplorer controller: `firmware/motus/`, `firmware/iris/`, `app/`, `pages/`, `tools/`,
`hardware/`, `docs/`) builds on the work below. Nothing here is a substitute for the licences themselves: the
full texts are in the root [`LICENSE`](LICENSE) (GPL-3.0) and [`licenses/`](licenses/) (`LGPL-2.1.txt`,
`Apache-2.0.txt`, and `OTHER-LICENSES.txt` for the rest). The upstream OpenAstroTracker-Firmware licence is
[`firmware/motus/LICENSE`](firmware/motus/LICENSE).

**The project is GPL-3.0-or-later** (root `LICENSE`). Own code uses "or later"; AccelStepper says only "GPL V3", so the
combined OAC Motus (the mount controller) image is effectively GPL-3.0. Upstream OpenAstroTracker-Firmware code is MIT and is combined here under
GPL-3.0; its files keep their MIT notice (`firmware/motus/LICENSE`). Every other component below (LGPL-2.1+, Apache-2.0,
BSD, MIT, public domain) is GPL-3.0-compatible (Apache-2.0 is compatible with GPL-3.0, not with GPL-2.0-only).

Checked on 2026-11-30 against the installed package files (`.pio/libdeps`, `.pio-core/packages`), the link maps
of the `robin_e3` and `esp32s3cam` builds, and the upstream repositories named in each row. "Linked" means the
component's code is in the shipped binary according to the link map; "declared, not linked" means PlatformIO
fetches it but no code from it reaches the image.

## What this means for the binaries (read this first)

| Release file | Contents | Resulting terms |
|---|---|---|
| `motus-robin_e3-firmware.bin` (Robin E3, STM32F103) | own code (GPL-3.0-or-later) + upstream OAT (MIT) + **AccelStepper (GPL-3.0)** + LGPL-2.1+ STM32duino parts + BSD/MIT/Apache parts | **GPL-3.0** |
| `iris-firmware.bin` (+ `.sig`) (ESP32-S3 CAM) | own code (GPL-3.0-or-later) + arduino-esp32 (LGPL-2.1+) + ESP-IDF (Apache-2.0 and permissive parts) | **GPL-3.0**; the LGPL core needs a relink path (below) |
| `app/` page (built into the OAC Iris (the camera module) image) | own JavaScript, HTML, CSS; no libraries | GPL-3.0-or-later |

### `motus-robin_e3-firmware.bin`: GPL-3.0 (AccelStepper is GPL-3.0 too)

AccelStepper (Mike McCauley) is offered under **GPL-3.0 or a paid commercial licence**, nothing else. The `robin_e3`
image links it (`Mount.cpp` plans the RA, DEC, AZ and ALT motion with it), so the image may only be distributed under GPL-3.0, which is the project's licence anyway. The upstream OpenAstroTracker-Firmware v1.14.0 declares the same dependency
(`waspinator/AccelStepper`), so this is not new with the Motus port. What you must do when you publish
`motus-robin_e3-firmware.bin`:

- Say that it is licensed under GPL-3.0 (release notes and this file) and ship [`LICENSE`](LICENSE).
- Offer the **complete corresponding source**: the repository at the release tag plus the exact library versions the
  build used (the table below lists them; the `robin_e3` environment in `firmware/motus/platformio.ini` pins exactly
  these: AccelStepper 1.64, TMCStepper 0.7.3, U8g2 2.35.30, TinyGPSPlus 1.1.0, esp8266-oled-ssd1306 4.6.2), so the
  source is reproducible. A link to the tagged repository on the release page meets this for as long as it stays up.
- Keep every copyright notice (this file, `licenses/OTHER-LICENSES.txt`): ST's HAL (BSD-3-Clause), U8g2 (BSD-2-Clause)
  and the MIT parts require them in binary distributions too.
- The LGPL-2.1-or-later parts (STM32duino core and libraries) can be combined into a GPL-3.0 work (LGPL 2.1
  section 3, and the files say "or any later version"), so the same source offer covers them.
- Upstream OAT files keep their MIT notice; they are combined into the GPL-3.0 whole, and anyone who redistributes
  the binary does so under GPL-3.0.

### `iris-firmware.bin`: GPL-3.0, LGPL relink path

- arduino-esp32 (the Arduino core and its WiFi, mDNS, Preferences, Update, LittleFS, FS libraries) is
  **LGPL-2.1-or-later** and statically linked. LGPL section 6 asks that users can modify the library and relink: the
  full source of Iris (this repository) and the build recipe (`firmware/iris/platformio.ini`, PlatformIO with
  `espressif32@8.0.0`) are public, and any build can be flashed over USB. Ship `licenses/LGPL-2.1.txt`. The in-app
  updater accepts only images signed with the project's release key; that restricts the phone update path, not
  USB flashing, and LGPL-2.1 (unlike LGPL-3.0) has no "installation information" rule.
- ESP-IDF is Apache-2.0: ship `licenses/Apache-2.0.txt`. mbedTLS inside it is "Apache-2.0 OR GPL-2.0-or-later"; it
  is used under Apache-2.0. Keep the permissive notices in this file for FreeRTOS, lwIP, wpa_supplicant, newlib
  and the others listed below.
- libgcc and libstdc++ are GPL-3.0 **with the GCC Runtime Library Exception**, which allows linking them into
  any program; no GPL obligation follows from them (same for the ARM toolchain's libgcc in the Motus image).
- Espressif's closed-source Wi-Fi, PHY, coexistence and Bluetooth libraries are published by Espressif in
  binary form under Apache-2.0 (repositories `esp32-wifi-lib`, `esp-phy-lib`).

## 1. Own code and upstream firmware

| Component | Version | Licence | Copyright | Used for |
|---|---|---|---|---|
| This repository (everything outside `firmware/motus/`'s upstream files and the data below) | git tag | GPL-3.0-or-later (root [`LICENSE`](LICENSE)) | the repository's authors | the Motus port, Iris (ESP32), the phone app, tools, docs |
| [OpenAstroTracker-Firmware](https://github.com/OpenAstroTech/OpenAstroTracker-Firmware) | v1.14.0 (the `firmware/motus/` tree is a fork) | MIT, [`firmware/motus/LICENSE`](firmware/motus/LICENSE); combined here under GPL-3.0 | (c) 2020 OpenAstroTech | mount control, LX200 command set, menus, the base this firmware grew from |
| `firmware/motus/src/libs/TimerInterrupt` (in the upstream tree) | as upstream | MIT, `firmware/motus/src/libs/TimerInterrupt/LICENSE` | (c) 2019 Khoi Hoang | AVR only: declared, not linked (`lib_ignore` in `robin_e3`) |

The OpenAstroExplorer (OAE) mechanical design is by OpenAstroTech under **CC BY-NC 4.0**
([repository](https://github.com/OpenAstroTech/OpenAstroExplorer)). Nothing of it is redistributed here; the files in
`hardware/` are own OpenSCAD designs for the camera module, camera arm and focus mount that fit an OAE.

## 2. Robin E3 firmware (`firmware/motus/`, env `robin_e3`)

| Component | Version | Licence | Copyright | Used for / status |
|---|---|---|---|---|
| [AccelStepper](http://www.airspayce.com/mikem/arduino/AccelStepper/) | 1.64 | **GPL-3.0** (or commercial) | (c) Mike McCauley | stepper motion planning. **Linked.** Makes the binary GPL-3.0 |
| [TMCStepper](https://github.com/teemuatlut/TMCStepper) | 0.7.3 | MIT | (c) 2019 teemuatlut | TMC2209 driver setup over UART. Linked |
| [U8g2](https://github.com/olikraus/u8g2) | 2.35.30 | BSD-2-Clause (code) | (c) 2016 olikraus | graphics for the onboard ST7920 LCD. Linked |
| U8g2 fonts `5x7_tf`, `6x10_tf`, `7x13B_tf`, `10x20_tf` | as U8g2 | public domain (X11 "misc" fixed fonts: "Public domain font. Share and enjoy.") | X.Org | the LCD text. The Adobe/DEC fonts (Courier, Helvetica, Times, ...) that need their own notice are not used |
| [esp8266-oled-ssd1306](https://github.com/ClutchplateDude/esp8266-oled-ssd1306) (fork of ThingPulse's) | 4.6.2 | MIT | (c) 2016 Daniel Eichhorn, Fabrice Weinberg; fork by Lutz Kretzschmar | upstream OAT's optional I2C info display; the code is linked although `INFO_DISPLAY_TYPE_NONE` is set |
| [STM32duino Arduino core (Arduino_Core_STM32)](https://github.com/stm32duino/Arduino_Core_STM32) | 3.0.0 (PlatformIO `framework-arduinoststm32` 4.30000.0) | LGPL-2.1-or-later (`cores/arduino`, `Wire`, `SPI`, `SoftwareSerial`, `EEPROM`, `SrcWrapper`) | (c) Arduino LLC and contributors; STMicroelectronics | Arduino API, timers, UARTs, I2C, flash EEPROM. Linked |
| STM32F1xx HAL driver (inside the core) | as core | BSD-3-Clause | (c) 2016 STMicroelectronics | peripheral drivers. Linked |
| STM32F1xx CMSIS device files, CMSIS core headers | as core / `framework-cmsis` 2.60300.0 | Apache-2.0 | (c) STMicroelectronics, Arm Limited | startup code, register definitions |
| ST USB middleware ("Ultimate Liberty License") | as core | n/a | STMicroelectronics | **not linked** (no USB device code in the map); the Robin E3's USB is a CH340 serial chip |
| newlib-nano (`libc_nano`, `libm`) | arm-none-eabi-gcc 12.3.1 toolchain | BSD-style, copyright held by the respective parties | Red Hat, Arm and others | C library. Linked |
| libgcc, libstdc++ (nano) | GCC 12.3.1 | GPL-3.0 with GCC Runtime Library Exception | Free Software Foundation | compiler runtime. Linked |
| [TinyGPSPlus](https://github.com/mikalhart/TinyGPSPlus) | 1.1.0 | LGPL-2.1-or-later | (c) 2008-2024 Mikal Hart | GPS parsing. **Declared, not linked** (`USE_GPS` is off). Would apply if enabled |
| LiquidCrystal, LiquidTWI2 | n/a | n/a | n/a | in `[common]` for upstream's other boards only; not in the `robin_e3` environment |
| [GoogleTest](https://github.com/google/googletest) | 1.17.0 | BSD-3-Clause | (c) 2008 Google Inc. | host unit tests only (`pio test -e native`); not in any binary |

## 3. Iris on the ESP32-S3 (`firmware/iris/`, env `esp32s3cam`)

| Component | Version | Licence | Copyright | Used for / status |
|---|---|---|---|---|
| [arduino-esp32](https://github.com/espressif/arduino-esp32) | 3.3.12 (PlatformIO `framework-arduinoespressif32` 4.30312.261116) | **LGPL-2.1-or-later** | (c) Arduino LLC, Espressif and contributors | Arduino API, WiFi/Network, ESPmDNS, Preferences, Update, LittleFS, FS. Statically linked |
| [ESP-IDF](https://github.com/espressif/esp-idf) | v5.5.5 (inside the pre-built Arduino libs 3.3.12) | Apache-2.0 | (c) Espressif Systems | WiFi, `esp_http_server`, `esp_http_client`, TLS, SNTP, OTA partition writes, SD/MMC, drivers. Linked |
| esp32-camera (`espressif/esp32-camera`) | 2.2.0, vendored and patched in `firmware/iris/vendor/esp32-camera` (`PATCHES.md`) | Apache-2.0 | (c) 2015-2016 Espressif Systems | OV5640 driver and capture. Linked |
| [mbedTLS](https://github.com/Mbed-TLS/mbedtls) (in ESP-IDF) | as ESP-IDF | Apache-2.0 (dual "Apache-2.0 OR GPL-2.0-or-later"; used under Apache-2.0) | (c) Arm Limited | TLS for the GitHub and catalog downloads, SHA-512 for the update check |
| [FreeRTOS kernel](https://github.com/FreeRTOS/FreeRTOS-Kernel) (in ESP-IDF) | as ESP-IDF | MIT | (c) Amazon.com, Inc. or its affiliates | tasks. Linked |
| [lwIP](https://savannah.nongnu.org/projects/lwip/) (in ESP-IDF) | as ESP-IDF | BSD-3-Clause | (c) 2001, 2002 Swedish Institute of Computer Science | TCP/IP, sockets, SNTP. Linked |
| [wpa_supplicant](https://w1.fi/) (in ESP-IDF) | as ESP-IDF | BSD | (c) 2003-2022 Jouni Malinen and contributors | WiFi station and access point security. Linked |
| newlib (in ESP-IDF's toolchain) | as toolchain | BSD-style | respective parties | C library. Linked |
| [FatFs](http://elm-chan.org/fsw/ff/) (in ESP-IDF) | R0.15 | BSD-style (one condition, see `licenses/OTHER-LICENSES.txt`) | (c) 2022 ChaN | FAT32 on the microSD card. Linked |
| SD/MMC host driver (in ESP-IDF) | as ESP-IDF | BSD, derived from the OpenBSD SD/MMC driver | (c) 2006 Uwe Stuehler | microSD access. Linked |
| [esp_littlefs](https://github.com/joltwallet/esp_littlefs) | 1.22.3 | MIT | (c) 2020 Brian Pugh | LittleFS wrapper for the on-flash store. Linked |
| [littlefs](https://github.com/littlefs-project/littlefs) (inside esp_littlefs) | as esp_littlefs | BSD-3-Clause | (c) 2022 The littlefs authors, (c) 2017 Arm Limited | the filesystem. Linked |
| [espressif/mdns](https://github.com/espressif/esp-protocols) | 1.13.1 | Apache-2.0 | (c) Espressif Systems | `oac.local`. Linked |
| cJSON (`espressif/cjson`), protobuf-c, http_parser, TLSF allocator, Xtensa HAL headers | as ESP-IDF | MIT; BSD-2-Clause; nginx (BSD-2-Clause) and Joyent (MIT) terms; BSD-3-Clause; MIT | Dave Gamble; Dave Benson; Igor Sysoev, Joyent and contributors; Matthew Conte; Tensilica | pulled in by the Arduino core and IDF. Linked |
| Espressif Wi-Fi, PHY, coexistence, Bluetooth controller libraries | as ESP-IDF | Apache-2.0 (binary-only repositories `esp32-wifi-lib`, `esp-phy-lib`) | (c) Espressif Systems | radio. Linked |
| libgcc, libstdc++ | xtensa-esp-elf GCC | GPL-3.0 with GCC Runtime Library Exception | Free Software Foundation | compiler runtime. Linked |
| TJpgDec (in the ESP32-S3 mask ROM, `esp32s3/rom/tjpgd.h`) | R0.01 | ChaN's free licence (`licenses/OTHER-LICENSES.txt`) | (c) 2011 ChaN | decodes the centre crop for autofocus. Code is in the chip, not in the image |
| Mozilla CA certificate list (ESP-IDF certificate bundle, `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_FULL`) | as ESP-IDF | MPL-2.0 (data) | Mozilla | trust roots for the HTTPS to GitHub and the catalog hosts. Linked as data |
| [TweetNaCl](https://tweetnacl.cr.yp.to/) | n/a (algorithm reference) | public domain | Daniel J. Bernstein, Wesley Janssen, Tanja Lange, Peter Schwabe and others | the Ed25519 signature check in `firmware/common/oac_loader/src/OacSig.cpp` (built into Iris and the controller loader) follows its field and group code, verify side only. Own code, no files copied. SHA-512 there is an own implementation of FIPS 180-4 |
| JPEG encoder (`firmware/iris/src/core/Jpeg.cpp`) | n/a | own code | n/a | written from ITU-T T.81 (the Annex K tables, IJG-style quality scaling); no third-party source |
| IAU Catalog of Star Names (IAU-CSN), IAU Working Group on Star Names (WGSN), <https://www.pas.rochester.edu/~emamajek/WGSN/IAU-CSN.txt> (version 2022-04-04, 71 800 bytes, 451 names) | 2022-04-04 | names: public domain by the WGSN's own statement ("not subject to copyright"); the list: "released under Creative Commons Attribution" (its header), credit "IAU Working Group on Star Names" | IAU WGSN | `firmware/iris/src/core/StarNames.inc` (449 rows: name, J2000 RA/Dec, V mag; the two pulsar rows without a magnitude left out), generated by `firmware/iris/tools/make_star_names.py`; the star chart's names (`core/Stars`). Facts, shipped in the image with this credit |
| GoogleTest | 1.17.0 | BSD-3-Clause | (c) 2008 Google Inc. | host unit tests only |

The only NOTICE file in the installed packages (`libraries/BLE/NOTICE` of arduino-esp32) belongs to the BLE
library, which Iris does not use. Not used although the build tree contains them: `esp_https_ota` (Iris downloads with
`esp_http_client` and writes the OTA partition itself), the `esp_jpeg` encoder.

## 4. Phone app (`app/`) and the page on GitHub Pages (`pages/`)

Own HTML, CSS and JavaScript; no framework and no third-party library is loaded or copied. The icon
(`app/icon-180.png`) is generated by `firmware/iris/tools/make_icon.py`. `pages/loc.html`, `pages/sw.js` and the
calculator and explainer (`pages/calc.html`, `pages/explain.html`, `pages/*.js`, `pages/lang/`, `pages/pages.css`) are
own code; their object table is in section 5. Formulas in `pages/reach.js` (and its twin
`firmware/iris/tools/reach_estimate.py`), implemented from the publications, no text copied: moonlight from K. Krisciunas
and B. E. Schaefer, "A model of the brightness of moonlight", PASP 103, 1033 (1991); the Moon's position from the
Astronomical Almanac's low-precision formulas; the Bortle-to-SQM presets are approximate values from the usual
published ranges (facts).

Sources of numbers and formulas in `app/astro.js` and `app/catalog.js` (own code; facts and published algorithms):

| Source | Licence / status | What it gave |
|---|---|---|
| Jean Meeus, *Astronomical Algorithms*, 2nd ed., Willmann-Bell, 1998 | book; algorithms and series coefficients (ch. 12, 21, 40, 47) are implemented, no text copied | sidereal time, precession, parallax, the Moon's main terms |
| E. M. Standish, "Approximate Positions of the Planets", JPL Solar System Dynamics (<https://ssd.jpl.nasa.gov/planets/approx_pos.html>) | public (NASA/JPL), published for this use | Keplerian elements of the planets (1800-2050) |
| Hipparcos and Tycho Catalogues (ESA 1997), VizieR I/239, via CDS | CC BY-NC 3.0 IGO | the bright-star positions and magnitudes in `app/catalog.js` were checked against it (the values are facts of observation, moved to J2000 by proper motion) |
| IAU Working Group on Star Names, IAU Catalog of Star Names | public domain by the IAU's own statement ("not subject to copyright"), <https://exopla.net/star-names/modern-iau-star-names/> | star names and HIP numbers |
| Wikipedia, "Messier object" table | CC BY-SA 4.0 | Messier magnitudes (facts) |
| SIMBAD, CDS Strasbourg | acknowledgement requested | the positions of the 31 Messier rows v0.13.0 had corrected from OpenNGC: 30 re-derived 2026-11-30, and the M20 centre |
| OpenNGC (Mattia Verga, CC BY-SA 4.0) | no longer used | v0.13.0 corrected 31 Messier rows against it; every one of them now comes from SIMBAD instead |
| Turkish object names | own translation | |

Acknowledgements the sources ask for: "This research has made use of the SIMBAD database, operated at CDS,
Strasbourg, France."

**Facts, not databases.** No Messier position comes from OpenNGC any more. The other 79 Messier rows are the
original ones, typed and checked against published lists; the magnitudes are single facts read from Wikipedia's
Messier table (CC BY-SA 4.0 covers the table's text and arrangement, which are not copied; the rows hold only the
numbers). NGC 2000.0 (VizieR VII/118) is not a source: its data is licensed for research use only.

## 5. Data that is not in the repository

| Data | Licence | How it is used here |
|---|---|---|
| **Tycho-2 Catalogue** (Hog et al. 2000, A&A 355, L27; CDS catalogue [I/259](https://cdsarc.cds.unistra.fr/viz-bin/cat/I/259)), from observations by the ESA Hipparcos satellite | **CC BY-NC 3.0 IGO** (stated in the catalogue ReadMe: "License: CC-BY-NC-3.0 IGO"): non-commercial use, credit required, changes must be indicated | `firmware/iris/tools/make_catalog.py` downloads it and writes `stars.bin` (positions moved to the epoch, magnitudes, 2.0 million stars) for the plate solver and `stars.ids` (the Tycho ID of each, 8.0 MB) for the star chart; data built on the user's device (Iris builds the same files, `firmware/iris/src/core/Tycho.cpp`) or PC, not shipped: never committed or attached to a release |
| **OpenNGC** (Mattia Verga, <https://github.com/mattiaverga/OpenNGC>), release `v20260501`: `database_files/NGC.csv` (3 876 288 bytes) and `database_files/addendum.csv` (17 484 bytes), fetched from `raw.githubusercontent.com` at that tag | **CC BY-SA 4.0** (the repository's REUSE file: `Files: *`, `License: CC-BY-SA-4.0`): use and adaptation allowed, credit required, adaptations under the same licence | data built on the user's device, not shipped: Iris (`firmware/iris/src/core/Objects.cpp`) or `firmware/iris/tools/make_objects.py` on their PC downloads the two files and writes `objects.bin` (14 023 objects: id, Messier number, type, position, magnitude, size, common names; 334 032 bytes) for the phone's object search; never committed (the test fixture rows are made up) or attached to a release. **On GitHub Pages only:** `.github/workflows/pages.yml` runs `tools/make_pages_ngc.py` (both files checked by sha256), which writes `ngc.json` (12 157 galaxies, nebulae and clusters: name, Messier number, common name, group, position, size, magnitude, surface brightness) for the calculator page (`pages/calc.html`), credited there; an adaptation under CC BY-SA 4.0, served by the Pages site, never committed (git-ignored) or attached to a release |

**Credit text for Tycho-2** (README and any page or release note that mentions the plate solver): "This product
uses the Tycho-2 Catalogue (Hog et al. 2000, A&A 355, L27), based on observations made with the ESA Hipparcos
satellite, accessed through the CDS catalogue service (I/259), licence CC BY-NC 3.0 IGO. This research has made use of
the VizieR catalogue access tool, CDS, Strasbourg, France."

**Credit text for OpenNGC** (the page's SD card settings and the wiki where the object catalog is offered): "Object
data: OpenNGC by Mattia Verga (https://github.com/mattiaverga/OpenNGC), licence CC BY-SA 4.0." The `objects.bin` a
user builds is an adaptation under CC BY-SA 4.0; the project does not distribute it. The Pages site distributes one
adaptation, `ngc.json` (above), under CC BY-SA 4.0 with this credit and the release named on the calculator page.

**What the NC term means for releases (project decision 2026-11-30: Tycho-2 is never shipped).** `stars.bin` is an adaptation of Tycho-2, so do not attach it to a release
that is sold, bundled with something sold, or put under the project's GPL-3.0 terms (GPL has no non-commercial
restriction, so the two cannot be combined into one licensed release). The scripts and the code that
read it are not affected. Offering the file as a separate free download with the credit above is within the licence
for non-commercial use; the safest route is the one in use: each user builds it with the script.

## 6. Build tools (not redistributed)

PlatformIO Core and its platforms (`ststm32` 20.0.0, `espressif32` 8.0.0; Apache-2.0), OpenOCD (GPL-2.0), esptool
(GPL-2.0), the ARM and Xtensa GCC toolchains (GPL-3.0 with the runtime exception for what they link), MinGW (native
tests), OpenSCAD (GPL-2.0, the `hardware/` sources are plain `.scad` files and the preview images are renders),
Python 3 (PSF). They run on the developer's PC, no part of them is in a release file, and the output of GPL compilers
is not covered by their licence.
