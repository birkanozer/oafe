# CLAUDE.md

Guidance for working in this repo. Keep it SHORT: rules, invariants and traps only. Design and
roadmap live in `docs/architecture.md`, history in `CHANGELOG.md` and git.

## What this is

OAFE (OpenAstroFirmware Extended), an unofficial OpenAstroExplorer (OAE) mount controller, not affiliated with
OpenAstroTech. Two firmware parts: **OAFE Drive** in `firmware/drive/` (the mount controller: OpenAstroTracker-Firmware
v1.14.0 fork ported to the MKS Robin E3 v1.1, STM32F103RC, and other 3D-printer boards) and **OAFE Link** in
`firmware/link/` (the ESP32-S3 CAM module: phone hotspot or own access point, plain HTTP + WebSocket + TCP :4030), `app/` (web page served by the Link, one file per language in `app/lang/`), `pages/` (the GitHub Pages site: the location hop, the imaging calculator and explainer, the image compare page). Firmware owns
motion, limits, homing and settings; the phone owns astronomy math and UI; the Link frames client bytes,
shares the Drive UART link between clients through an arbiter and adds its own `:XN` polls, one command in flight.
Read `firmware/link/CLAUDE.md` before touching `firmware/link/`.

## Workflow

Feature work follows the global **`feature-workflow`** skill. Keys it reads:

- plans: plans/<slug>/
- plans-after-ship: archive
- ledger: .progress/
- gate: bash tools/gate.sh
- version-files: none
- release: github
- notes: `firmware/drive/Version.h` is upstream OAT's version; leave it, our product version is the git tag.
- notes: Never flash without the board on its 12/24 V supply (ST-Link alone back-powers it at ~2 V).
- notes: Branches: feature branches -> `dev` (beta) -> `main` (stable). `main` only fast-forwards from `dev`
  (`git push origin dev:main`), never a merge commit or a commit of its own.
- notes: Release (`docs/releasing.md`): set `OAFE_BRIDGE_VERSION` (`firmware/link/src/core/Version.hpp`) to the tag
  without `v`, commit, push; beta: tag `vX.Y.Z-beta.N` on `dev`; stable: fast-forward `main`, tag `vX.Y.Z` on it. Push
  the tag -> `.github/workflows/release.yml` builds every image in `tools/release_matrix.txt` on a clean runner
  (`tools/build_release.sh`, leak scan, SHA256SUMS) -> locally `.venv/Scripts/python.exe tools/sign_release.py release
  <tag> --upload` (checks the tag is on its branch, downloads the run built from the tag's commit, re-runs the leak
  scan, signs, verifies, creates a draft release, a pre-release for beta, and attaches) -> `sign_release.py publish <tag>`
  (draft off, then `tools/sync_wiki.py` copies `docs/wiki` to the GitHub wiki; the post-commit hook in
  `tools/githooks/` does the same after each `dev` commit that changes `docs/wiki`: `git config core.hooksPath tools/githooks`). Key in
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

- `firmware/drive/CLAUDE.md` is upstream's guide to the OAT code base: read it before touching
  firmware. `firmware/drive/CHANGELOG.md` is upstream's; ours is the root `CHANGELOG.md`.
- Upstream code style: clang-format v12 (`firmware/drive/.clang-format`). Keep diffs to upstream files
  small and guarded (`#if OAFE_STM32`, the STM32 board family in `Constants.hpp`) so future upstream merges stay easy.
- `backup/robin_e3_factory_full.bin` is the only copy of the factory flash: never overwrite it.
- Board pins and headers: `docs/wiring.md` is the single source for the Robin E3; update it with every pin change.
- Boards: adding or changing a board follows `docs/porting-a-board.md` (pins from the vendor's pinout plus a cross-check,
  never copied from Marlin/Klipper, never guessed); `docs/boards.md` and the README table carry its status. Shared
  OAFE code tests `OAFE_STM32`, never a board id. User options: `docs/configuration.md` (one `#define` per line).
- No personal details in tracked files (the repo is public): no WiFi names, LAN IPs, user or home-folder paths, e-mail,
  real names beyond the GitHub owner. Use neutral names in plans, BACKLOG and bench scripts; local values go in
  git-ignored files. The gate's `leak_scan --repo` checks it.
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
  the shared core (`firmware/common/oafe_loader`, tested in `firmware/link/test/test_core/test_loader.cpp`) is the one
  implementation of the header, the protocol and both state machines. The app header's layout is fixed (loaders in the
  field read it): append fields in the reserved bytes only. Keep the loader within 16 KB (the gate links it).
- Drive ↔ Link parity: every firmware change that touches something the Link or phone page also handles (LX200
  commands, `:XN`/`:XU`/`:XC`, settings, reply shapes in `firmware/link/src/core/ReplyShape.cpp`, motion/STOP rules) updates
  the Link side in the same change. The reverse is not required: the Drive LCD needs a Link feature only when it
  moves the rig (GoTo, jog, STOP, home, park, tracking); camera, SD card, WiFi lists etc. stay Link-only.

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
- 2026-11-25 One ESP32-S3 CAM on the telescope does the camera and runs OAFE Link, linked to the Robin E3's USART2 by a standard USB-C
  cable carrying serial and power, not USB (`docs/wiring.md`, README safety note).
- 2026-11-26 Focus 28BYJ-48 plugs into a ULN2003 board inside the camera module (magnetic module on kinematic eyepiece
  rings, `hardware/camera-cap/`), driven by the ESP32; the Robin E3's ULN group B focus stays as a fallback.
- 2026-11-27 The camera module has its own Mini-360 buck (5.1 V), fed with 15 V (fused PD-trigger output) over the
  cable's VBUS; the Drive does not power it. Focus stays a stock 5 V 28BYJ-48 on the ULN2003.
- 2026-11-28 The LCD's Adjust page moves only by step sizes, one list per axis; continuous jog stays on the phone (LX200).
- 2026-11-29 The Link serves the app over plain HTTP (`http://oafe.local`, `http://<ip>`) with `ws://` on the same
  origin: no HTTPS, no certificate on phones (D1).
- 2026-11-29 Phone GPS comes through one static GitHub Pages page (HTTPS, returns the fix to the Link page); with no
  internet the site is typed (D2). A plain-HTTP page gets no GPS from the browser.
- 2026-11-29 Several clients at once (web app, Stellarium on TCP :4030, the Link's polls) share the Drive through one
  arbiter: one command in flight, STOP first, a 2 s target hold (D6).
- 2026-11-29 Own WiFi has a fixed default name and password, `OAFE-Link` / `oafe12345` (was `OAFE-Bridge` / `oae12345`
  until 2026-12-01), documented and changeable from
  the app (D7); the app warns while the default is in use.
- 2026-11-29 ESP32 end of the controller UART: GPIO41 RX, GPIO42 TX (UART1); GPIO43/44 carry the ROM boot log, 17/18 are camera data.
- 2026-11-29 Focus is driven by the Link (`FOCUS_ON_BRIDGE`) and the Link answers the LX200 `:F...` commands; the
  Drive's own focus output is off in the example config.
- 2026-11-29 Motion ownership: phone and Stellarium are optional, the Drive owns motion. Stellarium only sends the target
  (`:Sr`/`:Sd`/`:MS`); the Drive does the GoTo and the tracking. A client disconnect stops only a jog or focus run that
  client was holding.
- 2026-11-29 The phone astronomy is the project's own `app/astro.js` (Sun, Moon, planets); no astronomy-engine.
- 2026-11-30 Phones link over WiFi only. Own WiFi (LCD Settings > Network, read by the Link over `:XNG`) was On by default (Auto since 2026-12-04, below).
  On: the Link's own access point stays up and it auto-joins the strongest saved network (-80 dBm or better) while nobody
  is on the access point, never searching or joining with a phone connected. Auto and Off stay selectable. Auto is
  hotspot first (changed 2026-12-03): saved networks at boot, the own access point only when none links within ~20 s;
  it keeps searching about once a minute (phone on it or not) and goes down once a saved network has held ~20 s with the
  mount at rest and no session, download or update; it comes back ~20 s after the link is lost.
- 2026-11-30 Link updates take only images signed with the release key (Ed25519, version signed with the image, key
  outside the repo in `~/.oae-keys/`, never committed): downloaded by the Link from the GitHub release over a joined
  hotspot, or uploaded as `.bin` + `.sig`. An image not newer than the Link needs an explicit downgrade confirm. No
  eFuse anti-rollback (irreversible).
- 2026-11-30 No microswitches; limits are software limits. No built-in object list on the Drive.
- 2026-12-03 No level sensor (the MPU-6050 level of 2026-11-30 is removed): home is set at the OAE marks by eye
  (Adjust > Set home), then refined by plate solving: Solve & Sync for RA/DEC, and the automatic alignment (Adjust > Align:
  the Link's loop moves ALT/AZ, then its true-home stage, `:XHS`, tracking on, after the polar loop, moves
  the RA/DEC home step position; no separate buttons). Retired settings rows keep their id and store slot, never reused.
- 2026-11-30 The phone page is phone-first: a bottom tab bar reaches every page and STOP is docked above it on all of them
  (above the iOS keyboard too).
- 2026-11-30 Star data (Tycho-2 `stars.bin`, the alignment stars, the catalog) lives on the ESP32's SD card and in the phone
  page, never in the Drive's flash or RAM.
- 2026-11-30 Plate solving and autoguiding run on the Link (camera frames never go through the Drive); guide pulses and
  solve syncs are ordinary LX200 commands, and any STOP or move ends guiding (changed 2026-12-06: a move pauses it).
- 2026-12-10 Plane tracking removed (user): code, page section, settings and docs gone; ADS-B is not used.
- 2026-11-30 Renamed OAFE (OpenAstroFirmware Extended); Drive code in `firmware/drive/`, Link in `firmware/link/`,
  GitHub repo `birkanozer/oafe` (renamed from `oae-firmware` 2026-12-01; GitHub redirects the old name, Pages does not). Wire and disk
  formats keep their old names: the signed-image prefix `"oae-bridge "`, the catalog magic `OAESTAR1`,
  `DCIM/OAE_nnnn.jpg` (until 2026-12-06: now moved into the nights tree), NVS namespace `oae`, the page's `oae-*` storage keys (per origin: `oafe.local` starts empty) and
  the `oae-loc` hop message, `~/.oae-keys/`. The Link renames a card's `/OAE` to `/OAFE` at mount. "OAE" still names
  the mount.
- 2026-11-30 Licence GPL-3.0-or-later for the project (AccelStepper is GPL-3.0, so the Drive image is GPL-3.0 anyway);
  upstream OAT files keep their MIT notice. Tycho-2 is kept out of the repo and out of releases: users build `stars.bin`
  from CDS.
- 2026-11-30 Marlin-style config on both sides: controller boards use OAT's scheme (a pins file per board picked by `BOARD`,
  a commented `Configuration_local_<board>.hpp` example per board that the git-ignored local file includes and
  overrides, one env each); the Link gets `include/boards/<board>.hpp` (picked by `OAFE_BRIDGE_BOARD`) and
  `include/Configuration_bridge.hpp` (+ git-ignored `_local`), feeding the same `cfg::k...` names; engineering tunables
  stay in `include/BridgeConfig.hpp`. All OAFE code is gated by `OAFE_STM32` (BOARD 3000-3999). New boards (SKR Mini E3
  V2.0/V1.2, Robin Nano V3) are built in `tools/build_boards.sh` (run by the gate) and stay "Built, not tested" until
  bench-tested.
- 2026-12-01 Two channels: `main` = stable (`vX.Y.Z`, normal GitHub release), `dev` = beta (`vX.Y.Z-beta.N`, GitHub
  pre-release); `main` only fast-forwards from `dev`. Same asset names on both; the version string is the tag without
  `v` everywhere (Version.hpp, image marker, `.sig`). The device picks the channel (Link NVS, default Stable; Beta sees
  stable releases too, newest by semver with `-beta.N` < final); the Drive's update follows it; Beta -> Stable never
  downgrades without the confirm.
- 2026-12-01 Official release images are built only by GitHub Actions (`release.yml`, from the tag, fresh runner, no cache)
  with `tools/build_release.sh` (clean `git worktree` export, `-DOAFE_RELEASE` refuses any git-ignored local config);
  every image is path-stripped (`tools/pio_strip_paths.py`) and leak-scanned (`tools/leak_scan.py`), in CI and again
  before signing. Signing stays on the maintainer's computer (key never on GitHub): the Link image with
  `"oae-bridge "`, the Drive images (`robin-<env>-firmware.bin`, `robin-<env>-full.bin`) with `"oafe-robin "` and the
  release version; `install --release` refuses an
  unsigned Drive image or one signed for another version.
- 2026-12-01 OAFE loader at `0x08000000` (16 KB, our own, bare metal), Drive app at `0x08004000`; Drive updates go over
  the Link UART (BOOT0 is tied low on the Robin E3: no ROM bootloader; the link has no reset line). The loader commits
  only release-signed images; custom builds and the first loader install stay on the ST-Link. Boards with a vendor SD
  bootloader (SKR Mini E3, Robin Nano V3) do not use it.
- 2026-12-01 Board profile (pins, MCU, driver objects, LCD hardware) stays compile-time, one official image per supported
  board; the user's setup (motors, steps, limits, start tracking, knob, LCD language) is settings rows
  stored on the board, never overwritten by an update (compile-time values are first-boot defaults). Official images
  carry all five LCD languages. A custom build (no `OAFE_RELEASE`) gets no WiFi updates on either board: update it with
  the installer (USB, ST-Link).
- 2026-12-01 The Link has a USB console (native USB CDC, loop task, same gates as the page) for a home PC with only the
  Link's USB in; then the camera module's Mini-360 must be disconnected first (wiki Advanced Usage). No automatic
  protection circuit.
- 2026-12-01 Parts renamed: OAFE Drive (mount controller, was "Robin firmware", folder `firmware/drive/`, was
  `firmware/robin/`) and OAFE Link (ESP32 module, was "bridge", folder `firmware/link/`, was `firmware/esp32/`); the
  names say what each part does, "Robin E3" still names the board. Own WiFi default became `OAFE-Link` / `oafe12345`
  (a stored old `oae12345` still counts as the public default). Kept for field compatibility: release asset names
  (`bridge-firmware.bin`, `robin-<env>-firmware.bin`, `robin-<env>-full.bin`, `.sig`), signed-image prefixes
  `"oae-bridge "` and `"oafe-robin "`, NVS namespace `oae`, API paths (`/api/robin/...`) and JSON keys, LX200 commands,
  `oafe.local`, SD paths, code identifiers (`RobinFw`, `kBridgeVersion`, `OAFE_BRIDGE_VERSION`, `Configuration_bridge.hpp`).
- 2026-12-04 Home is runtime only (per-axis flags, Focus counts only while shown); GoTo/track/sync wait for date/time,
  site and home; Go home waits for home (`core::setupLock`, `:XU` fields 15-17).
- 2026-12-04 Own WiFi defaults to Auto (was On); a stored choice is kept. A Link with no `:XNG` answer (no Drive)
  still assumes On.
- 2026-12-04 Boot: after the splash the LCD shows "Connecting to Link" until the first `:XNM` (15 s at most, any input
  skips it; no Link: the old flow). The Link's `ClockSync` sets the Drive clock once per Drive boot, also after a Drive
  reset with the Link up (date and time unset again after set), same guards.
- 2026-12-05 RA + = the direction RA increases = east = `:Me`, on the phone pad, `:XCM`, the LCD Adjust page and the readouts
  (the position rises while RA + runs; `core::raCounterSign` makes the hemisphere follow `:Me`). Every later surface that
  moves RA follows it.
- 2026-12-05 The phone Adjust page has Step · Hold · Align sub-tabs; Align (automatic alignment, solve and sync) moved in,
  the bottom Align tab and Easy start are gone. The automatic alignment runs on the Link (`hw/Solve`), gated by `:XU#`
  before every move and by a run lease renewed only by the starting phone; leaving the page for another one does not end
  it (STOP is docked on every page), locking the phone, switching apps or closing the page does.
- 2026-12-06 Guiding has no Start button: "Guide automatically" (default on) guides every light session at the eyepiece
  and, at the finder, whenever the mount tracks, decided on the Link (no phone needed). STOP, park, home and tracking off
  stop it until tracking is on again; every other move pauses it and it resumes after the settle time (5 s).
- 2026-12-06 One guide calibration per camera position (eyepiece, finder), rescaled within a position (30 % rule). The
  finder is an optics preset with its own focal length.
- 2026-12-06 SD layout: every image under `/OAFE/NIGHTS/<night>/` (`SHOTS`, `SESSIONS`, `DARKRUNS`), master darks in
  `/OAFE/DARKS`; every name in UTC, the night noon to noon UTC (changed 2026-12-07: below), `NODATE` with no clock. Replaces `DCIM/OAE_nnnn.jpg`
  and `OAFE/RAW`, `STACK`, `DARK`: old cards are moved by renames at mount, never deleted (dropped 2026-12-07: below).
- 2026-12-06 Frame presets: one exposure x gain list for the session picker and Create dark frames.
- 2026-12-06 Centre on target moves by an offset GoTo in the mount's coordinates, never a Sync (a bad solve would skew
  every later GoTo). The Link centres after every GoTo with the camera behind an eyepiece (seen in its `:XU#` poll, so
  LCD and Stellarium GoTos get it too; the LCD needs no change).
- 2026-12-06 The object catalog (`objects.bin`, OpenNGC) and the Tycho IDs (`stars.ids`) are built on the Link or a PC,
  never shipped; the IAU proper names ship as a table.
- 2026-12-07 No HTTPS and no PWA for now: the Link stays plain HTTP (D1). A certificate made on the device is
  self-signed (warnings, no app install without a hand-installed CA on every phone); a trusted one needs a public
  domain and renewals; each TLS session costs ~40 KB of internal RAM and a 1-2 s handshake. "Add to Home Screen" (an
  icon; full screen on iOS) covers most of it. Revisit only if a PWA-only browser feature becomes necessary.
- 2026-12-07 The Link is built with `framework = arduino, espidf` and its own lwIP settings (`TCP_SND_BUF`/`TCP_WND`
  23360, the prebuilt core's sdkconfig otherwise), component versions pinned: file downloads went from ~90-250 to
  ~390 KB/s (sends sliced to 16 KB, the next card block read while sending). Release builds take ~11 min longer.
- 2026-12-07 Card layout per night: `NIGHTS/<night>/STACKED/<base>.jpg` and `RAWS/<base>/` (frames `<base>_001.fits`,
  stack `<base>.fits`, text `<base>.txt`), `<base>` = `<target|NT>_<exp|auto<exp>>_x<gain>_n<count>_<yyyymmddhhmmss>`
  (full UTC; no clock: `S<nnnn>`). The night switches at 10:00 local solar time from the Drive's site longitude (only
  when the Drive says a site is set; else noon UTC) and is named by the evening's local date. Single shots are 1-frame
  sessions; dark runs go to `OAFE/DARKS/RUNS/<base>/` beside the masters (changed 2026-12-11; an older Link's
  `NIGHTS/<night>/DARKRUNS/` stays readable and is never moved). No migration of old cards (user, 2026-12-07): a card with anything under
  `/OAFE` the Link does not make gets a phone offer, Format or Use anyway (the old files stay untouched and unlisted,
  a marker on the card stops the offer); until the choice the Link writes nothing to it. Files outside `/OAFE` are
  ignored. No renames at mount at all (the 2026-12-06 moves and `/OAE` to `/OAFE` are gone).
- 2026-12-09 Sessions, single shots and dark runs shoot hardware 2x2 binned ISP RAW set B (1280x948, 8-bit) and are
  calibrated on the Link (bias, master dark scaled per frame, hot/cold repair, sigma-clip kappa 3); masters keyed by
  exposure x gain x mode x sensor temperature step (`notemp` until a sensor); the guide loop, Frame loop and solve stay
  full-resolution SNR RAW; exposures capped at 26 s (26.8 s at the 10 MHz sensor clock).
- 2026-12-11 One controlling phone (user; m12, `plans/m12-prime-phone/design.md`): the first page to open `/ws` with
  its id is the prime, stored in NVS; other pages watch, STOP and Take control (30 s to refuse while the prime has a
  socket, at once without one); Stellarium runs as the prime and shows its moves on the prime page with Stop; tools
  without `Origin`, TCP :4030 and the USB console always control; the signed `/update` upload stays open to every phone.
  The Drive LCD is never gated (LX200 refusal during an LCD move: later).
- 2026-12-11 No database of the card's files on the Link (SQLite or text index): the folder names already carry target,
  exposure, gain, count and time, so the tree is the index; a database would go stale after PC edits, need a rebuild at
  every mount and add writes that can corrupt on a card pull. Revisit only if listings measure slow.
- 2026-12-19 Camera temperature (m14): an NTC on the camera module (GPIO2, Off by default, set on the phone) keys master darks
  in 5 C steps (`_t<C>`, `notemp` without a reading); every subtraction takes its master from one pick (own step, nearest
  within 10 C, colder on a tie, then `notemp`, then none); dark masters are keyed by the median of their frames' readings.
- 2026-12-11 OpenNGC on GitHub Pages only (changes 2026-12-06's "never shipped" for Pages): `pages.yml` builds a reduced
  table (`tools/make_pages_ngc.py`, CC BY-SA 4.0, credited on the page) for the Pages calculator; never committed or
  attached to a release, and the Link still builds `objects.bin` itself. The calculator's model (`pages/reach.js`) is
  `reach_estimate.py`'s, kept equal by a test.
- 2026-12-19 Drive LCD priority (m15, user): while a move the Drive's LCD started runs (GoTo, Go home, Adjust step moves,
  driver check), one pre-dispatch gate in the Drive (`MeadeLcdGate`) refuses LX200 motion from every other input and `:XU#`
  field 21 `lcd` says so; every STOP still works, only `:Q#` and the LCD's STOP clear the flag, Link runs end `"lcd"` with
  no `:Q#`, guiding pauses, the phone shows a banner (`docs/lx200-extensions.md`, "LCD priority"). Built, not bench-tested.
- 2026-12-19 Compare page (m16) on GitHub Pages only: files are read in the browser and never uploaded; they stay in memory unless
  the user switches on Keep on this device (m17: IndexedDB `oafe-cmp`, files unchanged plus records); the
  site's location (SITELAT/SITELONG, GPS, foreign site keys, SKYALT/SKYALTB) is never shown or copied (`pages/labels.js`).
- 2026-12-19 Camera temperature sensor On by default (user): trusted only after the pull-down probe sees a divider and 15 steady readings (30 s, spread <= 2 C, -25..60 C); untrusted = notemp.
- 2026-12-20 No USB mass-storage drive on the Link (m19 dropped, user): the Link stays fixed on the telescope; files go
  over WiFi, or by taking the SD card out for speed. The native port keeps USB Serial/JTAG.
- 2026-12-20 Sky meter (m18): the Link measures the sky (SQM, mag/arcsec², no Bortle) on a light session's last frames
  before the stack (30 s budget, never fails the stack) and writes it with the optics as separate cards; SKYALT in
  whole degrees only in location mode `exact`, else the 10° SKYALTB band. The zenith Measure sky is m27.
- 2026-12-20 Reach filter (m22): the phone shows what the selected optics can reach (SNR 10 within 999 frames) with the
  Pages calculator's model (`app/reach.js` is a byte copy of `pages/reach.js`, constants marked "estimate" until the
  sky nights); `objects.bin` v2 adds minor axis and SurfBr (v1 still read); the default Frame presets are
  10/20/25 s at x2 and x4; a ready-made session starts after this phone's GO, from the Arrived card or the Camera picker.
- 2026-12-20 Sky test (m21): the standard short test on the North Polar Sequence (`NPS1`), the long test optional; the Link
  shoots on its own (guiding off, a missing master dark refuses, too few stars repeats once), the phone measures the
  stack at the end in a Worker and posts the result to the card; the location is asked before each test (default
  Latitude only, that test only); results carry raw and zenith values and `BENCHVER` (`oafe-bench 1`, compared within
  one version only).
- 2026-12-20 Measure sky (m27): a phone-only zenith run on the Link (HA -0.3 h, Dec = latitude, RA-ring check, refused
  without a master dark before any move); one in-memory frame, m18's photometry, one line in the night's `SKY.txt`
  (no frame, pointing or time on the card); back to the tracked target with a Centre, or home. Idle arrival within 1°
  of the zenith still returns (no frame), farther counts as a STOP.
- 2026-12-20 Pointing model (m25): the Link fits six TPoint-form terms (IH, ID, CH, NP, MA, ME) from solved points, the Drive applies them
  to every GoTo (`firmware/common/oafe_pointing` is the one formula); one model per camera position, RAM only, a side mask (a
  one-sided fit corrects only its side), cleared by every geometry change (`:XU#` field 18), not by STOP.
- 2026-12-20 Moon sessions (m23): a Moon (x1) preset on the Camera page; the Link meters the disc with up to 4 short probes
  and locks only a measured unclipped exposure, shoots 50 or 100 frames at gain x1 with no master dark and no guiding,
  refuses (nomoon, moonedge, moonbig, field under 40′) before writing to the card, aligns by the disc centroid (moonlost
  after 10 lost frames) and stacks with its own Moon look.
- 2026-12-20 Southern sites (m24, host-simulated, untested on a real mount): the true-home stage and Set home from a solve
  run in both hemispheres; the southern home reference is LST - 6 h (`core::homeRaOffsetHours`), the GoTo flip window,
  RA tracking limit and ring ends are hemisphere-free in counter space; the equator counts south on the Drive and the
  Link. The southern `:Me` / RA + direction is a known open item (BACKLOG).
- 2026-12-20 GoTo RA ring guard (U1): the GoTo step target and the flip test wrap the same way with tracked hours
  (`core::gotoMoveRaHours`), the flip limits count only within [12 h - raphys, raphys] (`core::gotoFlipLimit`), and a GoTo
  whose RA target still falls outside the ring ends is refused before anything moves (`core::gotoRaInRing`; `:MS`
  `1Invalid target#`, LCD "Past the limit"). Upstream's GoTo could drive RA ~24 h past the ring after hours of tracking.
- 2026-12-21 Camera vs WiFi (m30): the esp32-camera driver task runs on core 1 (`CONFIG_CAMERA_CORE1`), never with
  WiFi and lwIP on core 0, and the live view captures nothing while nobody watches (`CAMERA_GRAB_WHEN_EMPTY`). The
  camera ribbon, extension included, stays at 15 cm or shorter at the 20 MHz XCLK (`docs/wiring.md`).
- 2026-12-21 Temperature log (m30, user): chip and camera every 10 s, the last 6 h in PSRAM for the phone
  (`GET /api/temps`, Settings > Camera), every sample appended at once to `/OAFE/LOGS/TEMP_<yyyymmdd>.csv` (UTC;
  `TEMP_NODATE.csv` without a clock) by its own task; the loop never waits on it. A stack carries the median camera
  temperature (`CCD-TEMP`) and its JPEG the EXIF Temperature tag.
- 2026-12-21 A tool controls a GET only with no `Origin` and `X-OAFE-Tool: 1` (m30); a request with neither header is
  a navigation or an image load, never control (POSTs keep the no-`Origin` rule of 2026-12-11).
- 2026-12-21 `:XU#` fields are append-only: a field number is never reused or moved once released (bench day: m03's
  `stops` had taken m25's field 18). After `pmEpoch` (18): 19 `stops`, 20 `nets`, 21 `lcd`, 22 `lcdn`; a shorter reply
  means "no info" for each missing field, never an event.
- 2026-12-21 Every STOP (the LCD's and `:Q#` from any client, user) halts AZ and ALT at once, not by the stepper's ramp;
  the hold-pad release `:XSQ` keeps its ramp. A hold release is matched to its run by the phone's page id, not the
  WebSocket slot (a reconnected phone can stop its own run).
