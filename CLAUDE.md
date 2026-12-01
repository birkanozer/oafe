# CLAUDE.md

Guidance for working in this repo. Keep it SHORT: rules, invariants and traps only. Design and
roadmap live in `docs/architecture.md`, history in `CHANGELOG.md` and git.

## What this is

OAFE (OpenAstroFirmware Extended), an unofficial OpenAstroExplorer (OAE) mount controller, not affiliated with
OpenAstroTech: `firmware/robin/` (OpenAstroTracker-Firmware v1.14.0 fork ported to the MKS Robin E3 v1.1,
STM32F103RC), `firmware/esp32/` (the bridge: ESP32-S3 CAM, phone hotspot or own access point, plain HTTP + WebSocket +
TCP :4030), `app/` (web page served by the bridge, one file per language in `app/lang/`), `pages/` (the GitHub Pages location hop). Firmware owns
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
- notes: Branches: feature branches -> `dev` (beta) -> `main` (stable). `main` only fast-forwards from `dev`
  (`git push origin dev:main`), never a merge commit or a commit of its own.
- notes: Release (`docs/releasing.md`): set `OAFE_BRIDGE_VERSION` (`firmware/esp32/src/core/Version.hpp`) to the tag
  without `v`, commit, push; beta: tag `vX.Y.Z-beta.N` on `dev`; stable: fast-forward `main`, tag `vX.Y.Z` on it. Push
  the tag -> `.github/workflows/release.yml` builds every image in `tools/release_matrix.txt` on a clean runner
  (`tools/build_release.sh`, leak scan, SHA256SUMS) -> locally `.venv/Scripts/python.exe tools/sign_release.py release
  <tag> --upload` (checks the tag is on its branch, downloads the run built from the tag's commit, re-runs the leak
  scan, signs, verifies, creates a draft release, a pre-release for beta, and attaches) -> publish it. Key in
  `~/.oae-keys/`, never in the repo or GitHub secrets. Never sign a local build; never rebuild after signing.

## Commands

- Tools live in this folder: `.venv/` (PlatformIO), `.pio-core/` (toolchains, OpenOCD), `.tools/`
  (portable MinGW for native tests, put on PATH by `tools/gate.sh`). Call `.venv/Scripts/pio.exe`;
  nothing global.
- Firmware build/flash/test: `docs/wiki/Manual-Installation.md` (or the installer, `docs/installer.md`). Robin E3: loader
  + app (`robin-robin_e3-full.bin`, `tools/robin_image.py combine`) at `0x08000000` over ST-Link (SWD) once; the app alone
  goes to `0x08004000`. Loader: `firmware/loader/` (`robin_e3_loader`), protocol `docs/loader-protocol.md`.
- Read-only chip probe: `.pio-core/packages/tool-openocd/bin/openocd.exe -s <pkg>/openocd/scripts
  -f interface/stlink.cfg -c "transport select swd" -f target/stm32f1x.cfg -c "init; reset halt; flash probe 0; resume; shutdown"`.

## Rules and traps

- `firmware/robin/CLAUDE.md` is upstream's guide to the OAT code base: read it before touching
  firmware. `firmware/robin/CHANGELOG.md` is upstream's; ours is the root `CHANGELOG.md`.
- Upstream code style: clang-format v12 (`firmware/robin/.clang-format`). Keep diffs to upstream files
  small and guarded (`#if OAFE_STM32`, the STM32 board family in `Constants.hpp`) so future upstream merges stay easy.
- `backup/robin_e3_factory_full.bin` is the only copy of the factory flash: never overwrite it.
- Board pins and headers: `docs/wiring.md` is the single source for the Robin E3; update it with every pin change.
- Boards: adding or changing a board follows `docs/porting-a-board.md` (pins from the vendor's pinout plus a cross-check,
  never copied from Marlin/Klipper, never guessed); `docs/boards.md` and the README table carry its status. Shared
  OAFE code tests `OAFE_STM32`, never a board id. User options: `docs/configuration.md` (one `#define` per line).
- Phone side: only stock Safari, Chrome and Firefox. No extra browsers, no native app.
- User guide: `docs/wiki/` is the source of the GitHub Wiki (README stays short: install, index, boards, safety,
  licence). A change to the phone page, the LCD screens or the settings table updates the wiki pages it touches in the
  same change: re-render the screens (`tools/lcd_render/render.sh`, which also regenerates the Field Reference tables;
  `tools/wiki_shots/run.sh` for the phone page). `docs/configuration.md`, `boards.md`, `porting-a-board.md`,
  `adding-a-language.md` and `installer.md` have wiki copies: change both.
- Phone page text: `app/lang/en.js` is the reference; every new key goes into every `app/lang/*.js` (checked by
  `tools/check_app_text.py` in the gate). New language: [docs/adding-a-language.md](docs/adding-a-language.md).
- GPL-3.0 project (`LICENSE`): GPL-3.0-compatible code may be used with its notice (record it in
  `THIRD_PARTY_NOTICES.md`); keep upstream OAT files' MIT headers. Never add the Tycho-2 catalog (CC BY-NC) or
  other non-commercial data to the repo or a release.
- OAFE loader: it never erases its own 16 KB and commits only release-signed images (Ed25519, `OafeReleaseKey.hpp`);
  the shared core (`firmware/common/oafe_loader`, tested in `firmware/esp32/test/test_core/test_loader.cpp`) is the one
  implementation of the header, the protocol and both state machines. The app header's layout is fixed (loaders in the
  field read it): append fields in the reserved bytes only. Keep the loader within 16 KB (the gate links it).
- Robin ↔ bridge parity: every firmware change that touches something the bridge or phone page also handles (LX200
  commands, `:XN`/`:XU`/`:XC`, settings, reply shapes in `firmware/esp32/src/core/ReplyShape.cpp`, motion/STOP rules) updates
  the bridge side in the same change. The reverse is not required: the Robin LCD needs a bridge feature only when it
  moves the rig (GoTo, jog, STOP, home, park, tracking); camera, SD card, WiFi lists etc. stay bridge-only.

## Decisions

- 2026-11-10 Board flashed at `0x08000000`; the ~31 KB factory image (likely the MKS bootloader) is overwritten, SD-card
  updates are lost. Backup kept.
- 2026-11-10 No RTOS on the STM32 (OAT is loop + timer ISR; 48 KB RAM).
- 2026-11-10 Upstream pinned to tag v1.14.0, not `develop` (develop has a HAL refactor in flight and reportedly broken envs).
- 2026-11-10 ESP32 ↔ STM32 on USART2 (PA2/PA3); USART1 stays on USB for ASCOM / debug.
- 2026-11-10 All motor/gear/driver settings editable from the phone and stored on the board, stock OAE values as defaults.
- 2026-11-10 One settings table in the firmware (id, label, type, range, unit, default, group) is the single source: the
  onboard screen's Settings menu and the phone's settings page are both generated from it (the phone reads it over
  LX200), so the two always match.
- 2026-11-10 Onboard screen is the stock Ender 3 LCD (ENH12864Z-1, ST7920 128×64 mono, knob, buzzer) on the board's
  "Ender-3 EXP1" header, drawn with U8g2 (BSD-2), our own graphical UI (not OAT's 16×2 menus).
- 2026-11-25 One ESP32-S3 CAM on the telescope does camera and bridge, linked to the Robin's USART2 by a standard USB-C
  cable carrying serial and power, not USB (`docs/wiring.md`, README safety note).
- 2026-11-26 Focus 28BYJ-48 plugs into a ULN2003 board inside the camera module (magnetic module on kinematic eyepiece
  rings, `hardware/camera-cap/`), driven by the ESP32; the Robin's ULN group B focus stays as a fallback.
- 2026-11-27 The camera module has its own Mini-360 buck (5.1 V), fed with 15 V (fused PD-trigger output) over the
  cable's VBUS; the Robin does not power it. Focus stays a stock 5 V 28BYJ-48 on the ULN2003.
- 2026-11-28 The LCD's Adjust page moves only by step sizes, one list per axis; continuous jog stays on the phone (LX200).
- 2026-11-29 The bridge serves the app over plain HTTP (`http://oafe.local`, `http://<ip>`) with `ws://` on the same
  origin: no HTTPS, no certificate on phones (D1).
- 2026-11-29 Phone GPS comes through one static GitHub Pages page (HTTPS, returns the fix to the bridge page); with no
  internet the site is typed (D2). A plain-HTTP page gets no GPS from the browser.
- 2026-11-29 Several clients at once (web app, Stellarium on TCP :4030, the bridge's polls) share the Robin through one
  arbiter: one command in flight, STOP first, a 2 s target hold (D6).
- 2026-11-29 Own WiFi has a fixed default name and password, `OAFE-Bridge` / `oae12345`, documented and changeable from
  the app (D7); the app warns while the default is in use.
- 2026-11-29 ESP32 end of the Robin UART: GPIO41 RX, GPIO42 TX (UART1); GPIO43/44 carry the ROM boot log, 17/18 are camera data.
- 2026-11-29 Focus is driven by the bridge (`FOCUS_ON_BRIDGE`) and the bridge answers the LX200 `:F...` commands; the
  Robin's own focus output is off in the example config.
- 2026-11-29 Motion ownership: phone and Stellarium are optional, the Robin owns motion. Stellarium only sends the target
  (`:Sr`/`:Sd`/`:MS`); the Robin does the GoTo and the tracking. A client disconnect stops only a jog or focus run that
  client was holding.
- 2026-11-29 The phone astronomy is the project's own `app/astro.js` (Sun, Moon, planets); no astronomy-engine.
- 2026-11-30 Phones link over WiFi only. Own WiFi (LCD Settings > Network, read by the bridge over `:XNG`) defaults to On:
  the bridge's own access point stays up and it auto-joins the strongest saved network (-80 dBm or better) while nobody
  is on the access point, never searching or joining with a phone connected. Auto (own access point only when no saved
  network appears within ~20 s) and Off stay selectable.
- 2026-11-30 Bridge updates take only images signed with the release key (Ed25519, version signed with the image, key
  outside the repo in `~/.oae-keys/`, never committed): downloaded by the bridge from the GitHub release over a joined
  hotspot, or uploaded as `.bin` + `.sig`. An image not newer than the bridge needs an explicit downgrade confirm. No
  eFuse anti-rollback (irreversible).
- 2026-11-30 No microswitches. An MPU-6050 on the RA housing (turns with RA, I2C PB6/PB7) homes RA by gravity and
  auto-levels ALT to |latitude| (accelerometer only, calibrated once with a typed polar-axis elevation at the RA home
  mark); DEC homes by hand, or by an optional second MPU-6050 on DEC (0x69); limits are software limits. The startup
  runs RA home first, then ALT. No built-in object list on the Robin.
- 2026-11-30 The phone page is phone-first: a bottom tab bar reaches every page and STOP is docked above it on all of them
  (above the iOS keyboard too).
- 2026-11-30 Star data (Tycho-2 `stars.bin`, the alignment stars, the catalog) lives on the ESP32's SD card and in the phone
  page, never in the Robin's flash or RAM.
- 2026-11-30 Plate solving and autoguiding run on the bridge (camera frames never go through the Robin); guide pulses and
  solve syncs are ordinary LX200 commands, and any STOP or move ends guiding.
- 2026-11-30 Planes are switched off (`OAFE_PLANES 0`: no ADS-B requests, no Planes section). The code stays: free ADS-B
  from adsb.lol, tracking on the bridge (its own GoTos, strict stops, 3 min cap), not a firmware mode.
- 2026-11-30 Renamed OAFE (OpenAstroFirmware Extended); Robin code in `firmware/robin/`, bridge in `firmware/esp32/`,
  GitHub repo `birkanozer/oafe` (renamed from `oae-firmware` 2026-12-01; GitHub redirects the old name, Pages does not). Wire and disk
  formats keep their old names: the signed-image prefix `"oae-bridge "`, the catalog magic `OAESTAR1`,
  `DCIM/OAE_nnnn.jpg`, NVS namespace `oae`, the page's `oae-*` storage keys (per origin: `oafe.local` starts empty) and
  the `oae-loc` hop message, `~/.oae-keys/`. The bridge renames a card's `/OAE` to `/OAFE` at mount. "OAE" still names
  the mount.
- 2026-11-30 Licence GPL-3.0-or-later for the project (AccelStepper is GPL-3.0, so the Robin image is GPL-3.0 anyway);
  upstream OAT files keep their MIT notice. Tycho-2 is kept out of the repo and out of releases: users build `stars.bin`
  from CDS.
- 2026-11-30 Marlin-style config on both sides: controller boards use OAT's scheme (a pins file per board picked by `BOARD`,
  a commented `Configuration_local_<board>.hpp` example per board that the git-ignored local file includes and
  overrides, one env each); the bridge gets `include/boards/<board>.hpp` (picked by `OAFE_BRIDGE_BOARD`) and
  `include/Configuration_bridge.hpp` (+ git-ignored `_local`), feeding the same `cfg::k...` names; engineering tunables
  stay in `include/BridgeConfig.hpp`. All OAFE code is gated by `OAFE_STM32` (BOARD 3000-3999). New boards (SKR Mini E3
  V2.0/V1.2, Robin Nano V3) are built in `tools/build_boards.sh` (run by the gate) and stay "Built, not tested" until
  bench-tested.
- 2026-12-01 Two channels: `main` = stable (`vX.Y.Z`, normal GitHub release), `dev` = beta (`vX.Y.Z-beta.N`, GitHub
  pre-release); `main` only fast-forwards from `dev`. Same asset names on both; the version string is the tag without
  `v` everywhere (Version.hpp, image marker, `.sig`). The device picks the channel (bridge NVS, default Stable; Beta sees
  stable releases too, newest by semver with `-beta.N` < final); the Robin's update follows it; Beta -> Stable never
  downgrades without the confirm.
- 2026-12-01 Official release images are built only by GitHub Actions (`release.yml`, from the tag, fresh runner, no cache)
  with `tools/build_release.sh` (clean `git worktree` export, `-DOAFE_RELEASE` refuses any git-ignored local config);
  every image is path-stripped (`tools/pio_strip_paths.py`) and leak-scanned (`tools/leak_scan.py`), in CI and again
  before signing. Signing stays on the maintainer's computer (key never on GitHub): the bridge image with
  `"oae-bridge "`, the Robin images (`robin-<env>-firmware.bin`, `robin-<env>-full.bin`) with `"oafe-robin "` and the
  release version; `install --release` refuses an
  unsigned Robin image or one signed for another version.
- 2026-12-01 OAFE loader at `0x08000000` (16 KB, our own, bare metal), Robin app at `0x08004000`; Robin updates go over
  the bridge UART (BOOT0 is tied low on the Robin E3: no ROM bootloader; the link has no reset line). The loader commits
  only release-signed images; custom builds and the first loader install stay on the ST-Link. Boards with a vendor SD
  bootloader (SKR Mini E3, Robin Nano V3) do not use it.
- 2026-12-01 Board profile (pins, MCU, driver objects, LCD hardware) stays compile-time, one official image per supported
  board; the user's setup (motors, steps, limits, start tracking, knob, MPU-6050 use, LCD language) is settings rows
  stored on the board, never overwritten by an update (compile-time values are first-boot defaults). Official images
  carry all five LCD languages. A custom build (no `OAFE_RELEASE`) gets no WiFi updates on either board: update it with
  the installer (USB, ST-Link). The MPU-6050 is an optional add-on: absent or switched off, nothing faults.
- 2026-12-01 The bridge has a USB console (native USB CDC, loop task, same gates as the page) for a home PC with only the
  bridge's USB in; then the camera module's Mini-360 must be disconnected first (wiki Advanced Usage). No automatic
  protection circuit.
