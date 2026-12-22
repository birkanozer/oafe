# CLAUDE.md

Guidance for working in this repo. Keep it SHORT: a line belongs here only if a session that does not know it would
break something or waste an hour before finding out. The rest: `docs/architecture.md` (design, roadmap),
`docs/DECISIONS.md` (dated decision log), `docs/iris-code-map.md` (Iris modules), `CHANGELOG.md` and git (history).

## What this is

OpenAstroCam (OAC), an independent camera and mount controller for the OpenAstroExplorer (OAE) mount, not affiliated
with OpenAstroTech or OpenAstro (openastro.net). "OAE" names the mount, "Robin E3" the board.

- **OAC Motus**, `firmware/motus/`: the mount controller, an OpenAstroTracker-Firmware (OAT) v1.14.0 fork on the MKS
  Robin E3 v1.1 (STM32F103RC) and other 3D-printer boards. It owns motion, limits, homing and settings.
- **OAC Iris**, `firmware/iris/`: the ESP32-S3 camera module (phone hotspot or own access point, HTTPS with its own
  certificate, WebSocket, TCP :4030). It shares the Motus UART between clients through one arbiter, one command in flight. **Read
  `firmware/iris/CLAUDE.md` before touching it.**
- `app/`: the phone page Iris serves; it owns the astronomy math and the UI. `pages/`: the GitHub Pages site (imaging
  calculator and explainer, image compare).
- `firmware/loader/` the Motus loader, `firmware/common/` code both parts link, `tools/`, `docs/`, `hardware/`.

## Workflow

Feature work follows the global **`feature-workflow`** skill. Keys it reads:

- plans: plans/<slug>/
- plans-after-ship: archive
- ledger: .progress/
- gate: bash tools/gate.sh
- version-files: none
- release: github
- notes: `firmware/motus/Version.h` is upstream OAT's version; leave it, our product version is the git tag.
- notes: Never flash without the board on its 12/24 V supply (ST-Link alone back-powers it at ~2 V).
- notes: Branches: feature branches -> `dev` (beta) -> `main` (stable). `main` only fast-forwards from `dev`
  (`git push origin dev:main`), never a merge commit or a commit of its own.
- notes: Release: follow `docs/releasing.md`. In short: set `OAC_IRIS_VERSION` (`firmware/iris/src/core/Version.hpp`)
  to the tag without `v`, commit, push, tag (`vX.Y.Z-beta.N` on `dev`, `vX.Y.Z` on `main`), push the tag; GitHub
  Actions builds; then locally `.venv/bin/python tools/sign_release.py release <tag> --upload`, read the draft,
  `sign_release.py publish <tag>`. The key is in `~/.oac-keys/`, never in the repo or GitHub secrets. Never sign a
  local build; never rebuild after signing.
- notes: Once per clone: `git config core.hooksPath tools/githooks` (syncs `docs/wiki` to the GitHub wiki after `dev`
  commits).

## Commands

- Tools live in this folder, nothing global: `.venv/` (`.venv/bin/pio`; Windows `.venv/Scripts/pio.exe`), `.pio-core/`
  (toolchains, OpenOCD), on Windows `.tools/` (MinGW for the native tests, put on PATH by `tools/gate.sh`).
- Build, flash, test by hand: `docs/wiki/Manual-Installation.md`; installer: `docs/installer.md`. Robin E3 over
  ST-Link: loader + app (`motus-robin_e3-full.bin`, made by `tools/motus_image.py combine`) at `0x08000000` once; the
  app alone at `0x08004000`.
- Read-only chip probe: `.pio-core/packages/tool-openocd/bin/openocd -s
  .pio-core/packages/tool-openocd/openocd/scripts -f interface/stlink.cfg -c "transport select swd" -f
  target/stm32f1x.cfg -c "init; reset halt; flash probe 0; resume; shutdown"`.

## Rules and traps

- `firmware/motus/CLAUDE.md` is upstream's guide to the OAT code: read it before touching Motus.
  `firmware/motus/CHANGELOG.md` is upstream's; ours is the root one.
- Keep diffs to upstream files small and guarded (`#if OAC_STM32`, the STM32 board family in `Constants.hpp`),
  formatted with clang-format v12 (`firmware/motus/.clang-format`), so upstream merges stay easy. Upstream stays
  pinned to v1.14.0, not `develop`.
- `backup/robin_e3_factory_full.bin` is the only copy of the factory flash: never overwrite it.
- The cable between the boards is USB-C but carries serial and 15 V, **not USB**: never plug it into a computer
  (`docs/wiring.md`, README safety note).
- Pins: `docs/wiring.md` is the single source for the Robin E3; update it with every pin change. Boards follow
  `docs/porting-a-board.md`: pins from the vendor's pinout plus a cross-check, never copied from Marlin/Klipper, never
  guessed; status in `docs/boards.md` and the README table. Shared code tests `OAC_STM32`, never a board id. User
  options: `docs/configuration.md` (one `#define` per line).
- Public repo, no personal details in tracked files: no WiFi names, LAN IPs, user or home-folder paths, e-mail, real
  names beyond the GitHub owner. Neutral names in plans, BACKLOG and bench scripts; local values in git-ignored files
  (`leak_scan --repo` in the gate checks it).
- Phone side: only stock Safari, Chrome and Firefox. No extra browsers, no native app.
- User guide: `docs/wiki/` is the source of the GitHub wiki; the README stays short (install, index, boards, safety,
  licence). A change to the phone page, the LCD screens or the settings table updates its wiki pages in the same
  change: `tools/lcd_render/render.sh` (LCD screens and Field Reference), `tools/wiki_shots/run.sh` (phone page).
  `docs/configuration.md`, `boards.md`, `porting-a-board.md`, `adding-a-language.md` and `installer.md` have wiki
  copies: change both.
- Page text: `app/lang/en.js` is the reference; a new key goes into every `app/lang/*.js` (the gate runs
  `tools/check_app_text.py`). New language: `docs/adding-a-language.md`.
- GPL-3.0-or-later: GPL-compatible code may be used with its notice (`THIRD_PARTY_NOTICES.md`); upstream files keep
  their MIT headers. Never add Tycho-2 (CC BY-NC) or other non-commercial data to the repo or a release.
- Loader (`firmware/loader/`, env `robin_e3_loader`; `docs/loader-protocol.md`): it never erases its own 16 KB, must
  fit in it (the gate links it), and commits only release-signed images (Ed25519, `OacReleaseKey.hpp`).
  `firmware/common/oac_loader` is the one implementation of the header, the protocol and both state machines (tested
  in `firmware/iris/test/test_core/test_loader.cpp`). The app header's layout is fixed, loaders in the field read it:
  append in the reserved bytes only.
- Motus ↔ Iris parity: a Motus change to something Iris or the page also handles (LX200 commands, `:XN`/`:XU`/`:XC`,
  settings, reply shapes in `firmware/iris/src/core/ReplyShape.cpp`, motion/STOP rules) updates the Iris side in the
  same change. The Motus LCD needs an Iris feature only when it moves the rig (GoTo, jog, STOP, home, park, tracking);
  camera, SD card and WiFi lists stay Iris-only.

## Decisions in force

Reasons, dates and the decisions not listed here: `docs/DECISIONS.md`.

Motion
- Motus owns motion and works without a phone. No RTOS on it. Limits are software limits (no switches, no level
  sensor).
- Every STOP halts AZ and ALT at once, without a ramp; only the hold-pad release `:XSQ` ramps.
- RA + = east = `:Me` on every surface. Centring is an offset GoTo, never a Sync.
- A GoTo past the RA ring ends is refused before anything moves. Home is runtime only; GoTo, track and sync wait for
  date/time, site and home.
- The pointing model has one formula, `firmware/common/oac_pointing`; a geometry change clears it, a STOP does not.
- Southern sites are host-simulated only; the southern `:Me` / RA + direction is an open item (BACKLOG).
- While a move from the Motus LCD runs, LX200 motion from everyone else is refused; STOP always works.
- `:XU#` fields are append-only: never reuse or move a number; a missing field means "no info".

Settings and data
- One settings table in Motus generates the LCD menu and the phone page. Rows are stored on the board and survive
  updates; a retired row's id and store slot are never reused. Board pins and drivers stay compile-time, one official
  image per board.
- Star data never goes into Motus. Camera frames never pass through it: solving and guiding run on Iris.
- No name or format from before the 2026-12-22 rename is read, and old card layouts are not migrated. No database on
  the card: the folder names are the index.
- `objects.bin` is never shipped; only the Pages calculator gets a reduced OpenNGC table, built by `pages.yml`, never
  committed. `app/reach.js` is a byte copy of `pages/reach.js`, equal to `reach_estimate.py`.

Phone and network
- HTTPS only, one self-signed certificate per device kept in NVS; port 80 only redirects, no HSTS ever. No PWA or
  service worker. The phone reads its own location. TCP :4030 and the USB console stay plain (m32, reverses D1, D2).
- One controlling phone; the others watch, STOP or take control. Tools without `Origin`, TCP :4030 and the USB console
  control too, but a tool's GET needs `X-OAC-Tool: 1`.
- Guiding is automatic, with no Start button: a STOP ends it until tracking is on again, any other move pauses it.
- STOP is docked on every page. The LCD's Adjust page moves by steps only; continuous jog is the phone's.
- Own WiFi `OAC-Iris` / `oac12345` is a public default (D7); the page warns while it is in use.
- The compare page never uploads a file and never shows or copies the site's location; Share reads the latitude once
  (`pages/contrib.js`) to round it to 5 degrees, and makes three files for a GitHub pull request (m26).
- Shared images live in `openastrocam-images` (CC BY-NC 4.0, a CLA, pull requests only, never in this repo or a release);
  the Gallery and Share stay closed (`SHARE_OPEN`) until that repo is public.
- Dropped, do not add back: plane tracking, USB mass storage on Iris, astronomy-engine.

Hardware and releases
- Camera ribbon, extension included, 15 cm at most. The camera driver task stays on core 1, away from WiFi.
- With only Iris's USB in a PC, the module's Mini-360 must be disconnected first.
- Official images are built only by GitHub Actions and signed only locally. Custom builds get no WiFi updates. No
  eFuse anti-rollback (irreversible).
