# CLAUDE.md

Guidance for working in this repo. Keep it SHORT: rules, invariants and traps only. Design and
roadmap live in `docs/architecture.md`, history in `CHANGELOG.md` and git.

## What this is

OAFE (OpenAstroFirmware Extended), an unofficial OpenAstroExplorer (OAE) mount controller, not affiliated with
OpenAstroTech: `firmware/robin/` (OpenAstroTracker-Firmware v1.14.0 fork ported to the MKS Robin E3 v1.1,
STM32F103RC), `firmware/esp32/` (the bridge: ESP32-S3 CAM, phone hotspot or own access point, plain HTTP + WebSocket +
TCP :4030), `app/` (web page served by the bridge, EN/TR), `pages/` (the GitHub Pages location hop). Firmware owns
motion, limits, homing and settings; the phone owns astronomy math and UI; the bridge frames client bytes,
shares the Robin link between clients through an arbiter and adds its own `:XN` polls, one command in flight.
Read `firmware/esp32/CLAUDE.md` before touching `firmware/esp32/`.

## Workflow

Feature work follows the global **`feature-workflow`** skill. Keys it reads:

- plans: plans/<slug>/
- plans-after-ship: archive
- ledger: plans/<slug>/progress.md
- gate: bash tools/gate.sh
- version-files: none
- release: github
- notes: `firmware/robin/Version.h` is upstream OAT's version; leave it, our product version is the git tag.
- notes: Never flash without the board on its 12/24 V supply (ST-Link alone back-powers it at ~2 V).
- notes: Signed release (bridge updates take only signed images): set `OAFE_BRIDGE_VERSION` to the tag, build
  `esp32s3cam`, `cp firmware/esp32/.pio/build/esp32s3cam/firmware.bin bridge-firmware.bin`, `.venv/Scripts/python.exe
  tools/sign_release.py sign bridge-firmware.bin` then `verify bridge-firmware.bin`, attach `bridge-firmware.bin`, its
  `.sig` and `robin-firmware.bin` to the GitHub release. Never rebuild after signing.
- notes: Release assets: `bridge-firmware.bin` + `bridge-firmware.bin.sig` (+ `robin-firmware.bin`). Bump
  `firmware/esp32/src/core/Version.hpp` to the tag first, build, copy `firmware.bin` to `bridge-firmware.bin`, then
  `.venv/Scripts/python.exe tools/sign_release.py sign bridge-firmware.bin` and `... verify ...` (key in `~/.oae-keys/`,
  never in the repo); no rebuild after signing. Bridges refuse an unsigned image.

## Commands

- Tools live in this folder: `.venv/` (PlatformIO), `.pio-core/` (toolchains, OpenOCD), `.tools/`
  (portable MinGW for native tests, put on PATH by `tools/gate.sh`). Call `.venv/Scripts/pio.exe`;
  nothing global.
- Firmware build/flash/test: see `README.md`. Flash goes to `0x08000000` over ST-Link (SWD).
- Read-only chip probe: `.pio-core/packages/tool-openocd/bin/openocd.exe -s <pkg>/openocd/scripts
  -f interface/stlink.cfg -c "transport select swd" -f target/stm32f1x.cfg -c "init; reset halt; flash probe 0; resume; shutdown"`.

## Rules and traps

- `firmware/robin/CLAUDE.md` is upstream's guide to the OAT code base: read it before touching
  firmware. `firmware/robin/CHANGELOG.md` is upstream's; ours is the root `CHANGELOG.md`.
- Upstream code style: clang-format v12 (`firmware/robin/.clang-format`). Keep diffs to upstream files
  small and guarded (`#if BOARD == BOARD_STM32_MKS_ROBIN_E3`) so future upstream merges stay easy.
- `backup/robin_e3_factory_full.bin` is the only copy of the factory flash: never overwrite it.
- Board pins and headers: `docs/wiring.md` is the single source; update it with every pin change.
- Phone side: only stock Safari, Chrome and Firefox. No extra browsers, no native app.
- GPL-3.0 project (`LICENSE`): GPL-3.0-compatible code may be used with its notice (record it in
  `THIRD_PARTY_NOTICES.md`); keep upstream OAT files' MIT headers. Never add the Tycho-2 catalog (CC BY-NC) or
  other non-commercial data to the repo or a release.
- Robin ↔ bridge parity: every firmware change that touches something the bridge or phone page also handles (LX200
  commands, `:XN`/`:XU`/`:XC`, settings, reply shapes in `firmware/esp32/src/core/ReplyShape.cpp`, motion/STOP rules) updates
  the bridge side in the same change. The reverse is not required: the Robin LCD needs a bridge feature only when it
  moves the rig (GoTo, jog, STOP, home, park, tracking); camera, SD card, WiFi lists etc. stay bridge-only.

## Decisions

- 2026-11-10 Board flashed at `0x08000000`; the ~31 KB factory image (likely the MKS bootloader)
  is overwritten, SD-card updates are lost. Backup kept.
- 2026-11-10 No RTOS on the STM32 (OAT is loop + timer ISR; 48 KB RAM).
- 2026-11-10 Upstream pinned to tag v1.14.0, not `develop` (develop has a HAL refactor in flight
  and reportedly broken envs).
- 2026-11-10 ESP32 ↔ STM32 on USART2 (PA2/PA3); USART1 stays on USB for ASCOM / debug.
- 2026-11-10 All motor/gear/driver settings editable from the phone and stored on the board,
  stock OAE values as defaults.
- 2026-11-10 One settings table in the firmware (id, EN/TR name, type, range, unit, default, group)
  is the single source: the onboard screen's Settings menu and the phone app's settings page are
  both generated from it (the app reads it over LX200), so the two always match.
- 2026-11-10 Onboard screen is the stock Ender 3 LCD (ENH12864Z-1, ST7920 128×64 mono, knob,
  buzzer) on the board's dedicated "Ender-3 EXP1" header, drawn with U8g2 (BSD-2). Supersedes the
  Ender 3 V2 DWIN plan.
- 2026-11-25 One ESP32-S3 CAM on the telescope does camera and bridge, linked to the Robin's USART2
  by a standard USB-C cable carrying serial and 5 V, not USB (`docs/wiring.md`, README safety note).
- 2026-11-26 Focus 28BYJ-48 plugs into a ULN2003 board inside the camera module (magnetic module on
  kinematic eyepiece rings, `hardware/camera-cap/`), driven by the ESP32; the Robin's ULN group B focus
  stays as a fallback.
- 2026-11-27 The camera module has its own Mini-360 buck (5.1 V), fed with 15 V (fused PD-trigger output)
  over the cable's VBUS; the Robin no longer powers it. Focus stays a stock 5 V 28BYJ-48 on the ULN2003.
- 2026-11-28 The LCD's Adjust page moves only by step sizes, one list per axis; continuous jog stays on the phone (LX200).
- 2026-11-29 The bridge serves the app over plain HTTP (`http://oafe.local`, `http://<ip>`) with `ws://` on the same
  origin: no HTTPS, no project CA, no certificate on phones (D1). Supersedes the 2026-11-10 HTTPS/WSS + CA wording.
- 2026-11-29 Phone GPS comes through one static GitHub Pages page (HTTPS, returns the fix to the bridge page); with no
  internet the site is typed (D2). A plain-HTTP page gets no GPS from the browser.
- 2026-11-29 Several clients at once (web app, Stellarium on TCP :4030, the bridge's polls) share the Robin through one
  arbiter: one command in flight, STOP first, a 2 s target hold (D6). Supersedes "one client owns the pipe".
- 2026-11-29 Own WiFi has a fixed default name and password, `OAFE-Bridge` / `oae12345`, documented and changeable from
  the app (D7); the app warns while the default is in use.
- 2026-11-29 ESP32 end of the Robin UART: GPIO41 RX, GPIO42 TX (UART1); GPIO43/44 carry the ROM boot log, 17/18 are camera data.
- 2026-11-29 Focus is driven by the bridge (`FOCUS_ON_BRIDGE`) and the bridge answers the LX200 `:F...` commands; the
  Robin's own focus output is off in the example config.
- 2026-11-29 Motion ownership: phone and Stellarium are optional, the Robin owns motion. Stellarium only sends the target
  (`:Sr`/`:Sd`/`:MS`); the Robin does the GoTo and the tracking. A client disconnect stops only a jog or focus run that
  client was holding.
- 2026-11-29 The phone astronomy is the project's own `app/astro.js` (Sun, Moon, planets); no astronomy-engine.
- 2026-11-30 Bridge updates take only images signed with the release key (Ed25519, version signed with the image, key
  outside the repo): downloaded by the bridge from the GitHub release over a joined hotspot, or uploaded as `.bin` +
  `.sig`. An image not newer than the bridge needs an explicit downgrade confirm. Supersedes "firmware `.bin` only"
  (2026-11-29). No eFuse anti-rollback (irreversible).
- 2026-11-30 No microswitches. An MPU-6050 on the RA housing (turns with RA, I2C PB6/PB7) homes RA by gravity and
  auto-levels ALT to |latitude| (accelerometer only, calibrated once with a typed polar-axis elevation at the RA home
  mark); DEC homes by hand; limits are software limits. The startup runs RA home first, then ALT (the ALT calibration
  holds at RA home). The built-in object list is dropped. Supersedes the 2026-11-10 microswitch decision.
- 2026-11-30 The bridge keeps its own access point up and auto-joins the strongest saved network (-80 dBm or better) while
  nobody is on the access point; it never searches or joins with a phone connected. Refines the 2026-11-25 hotspot-first order.
- 2026-11-30 The phone page is phone-first: a bottom tab bar reaches every page and STOP is docked above it on all of them
  (above the iOS keyboard too).
- 2026-11-30 Star data (Tycho-2 `stars.bin`, the alignment stars, the catalog) lives on the ESP32's SD card and in the phone
  page, never in the Robin's flash or RAM.
- 2026-11-30 Plate solving and autoguiding run on the bridge (camera frames never go through the Robin); guide pulses and
  solve syncs are ordinary LX200 commands, and any STOP or move ends guiding.
- 2026-11-30 Plane tracking runs on the bridge (its own GoTos, strict stops, 3 min cap), not as a firmware mode.
- 2026-11-30 Renamed OAFE (OpenAstroFirmware Extended); Robin code in `firmware/robin/`, bridge in `firmware/esp32/`,
  GitHub repo stays `oae-firmware` for now (rename later: then change `kReleaseRepo` and `HOP_URL`). Wire and disk formats keep their old names: the signed-image prefix `"oae-bridge "`, the catalog
  magic `OAESTAR1`, `DCIM/OAE_nnnn.jpg`, NVS namespace `oae`, the page's `oae-*` storage keys (per origin: `oafe.local` starts empty) and the `oae-loc` hop
  message, `~/.oae-keys/`. The bridge renames a card's `/OAE` to `/OAFE` at mount. "OAE" still names the mount.
- 2026-11-30 Licence GPL-3.0-or-later for the project (AccelStepper is GPL-3.0, so the Robin image is GPL-3.0 anyway); upstream OAT files keep
  their MIT notice. Tycho-2 is kept out of the repo and out of releases: users build `stars.bin` from CDS.
