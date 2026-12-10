# Camera round: plan

Design: `design.md` (revised 2026-12-09 with the user's rulings). Ledger: (`.progress/<STAMP>_camera/main.md`). One brief per task in this
folder (`NN-<slug>.md`), written so an implementer can work from it alone. Branch `feature/camera`; each task is one or
more commits on it, gate green at every commit.

## Commands (every task)

- Full gate, from the repo root: `bash tools/gate.sh` (about 3 min with a warm PlatformIO cache on Linux; a clean
  ESP32 build takes 14-22 min, run it in the background).
- Focused native tests, from `firmware/link/`: `../../.venv/bin/pio test -e native -a "--gtest_filter=SessionTest.*:DarksTest.*"`
  (Windows: `../../.venv/Scripts/pio.exe`, with `../../.tools/mingw64/bin` on PATH). Suite names are the `TEST(<Suite>, ...)`
  names in `test/test_core/test_*.cpp`.
- Link build only: `../../.venv/bin/pio run -e esp32s3cam` from `firmware/link/`.
- Phone page text check: `python3 tools/check_app_text.py`; leak scan: `python3 tools/leak_scan.py --repo` (both in the
  gate).

## Rules for every task

- Read root `CLAUDE.md` and `firmware/link/CLAUDE.md` first. New logic goes into `src/core/` with a test.
- No Drive change in this round. Do not touch `firmware/drive/`, `firmware/loader/`, `firmware/common/`.
- Do not flash and do not talk to the bench Link unless the task says so and the user gave the go for it (ask before
  every flash; ask before downloading frames from the bench Link).
- Do not touch the guide loop, the Frame loop or the solve exposure (`snapStars`) beyond what a brief names: they stay
  full-resolution SNR RAW (ruling 2026-12-09).
- Phone text: `app/lang/en.js` is the reference; every changed or new key goes into all 5 `app/lang/*.js`.
- No personal details in tracked files (names, paths, WiFi, IPs).

## Tasks

Execution order: **2**, then **3** and **5** (no bench, any order), then **1** when the user gives the flash go (it can
run any time before 4), then **4, 6, 7, 8, 9, 10**.

| # | Brief | Goal | Size | Depends on | Bench / hardware |
|---|---|---|---|---|---|
| 1 | `01-bench-spike.md` | Release boot heap log, HD init DMA size, B1 exact 1280x948 (which rows), B2 Bayer under set B, B3 cadence, HTS pair | M | - | **yes: flashes the bench Link twice (user's go)** |
| 2 | `02-exposure-fix.md` | Exposures over 9.3 s are real; cap 26 s; old masters over 9.3 s count as missing; ships alone | S | - | no |
| 3 | `03-vendor-driver.md` | Patched esp32-camera vendored for every env, new API unused, behaviour unchanged | M | - | no |
| 4 | `04-binned-raw.md` | Sessions, single shots and dark runs shoot binned ISP RAW set B; two geometries in `hw/Session`; Photo rule and Decisions line | L | 1, 2, 3 | B1/B2 results needed; a bench smoke run with the user's go |
| 5 | `05-calib.md` | `core/Calib`: every calibration, repair and combine formula, native tests against the reference | L | - | no |
| 6 | `06-masters.md` | Bias frames, master names and cards with mode and temperature keys, replacement rule, presets and 30 frames under new NVS keys, estimates | M | 4, 5 | no |
| 7 | `07-live-calib.md` | Per-frame k, sigmas and calibrated star search in the camera task | M | 4, 5, 6 | no |
| 8 | `08-stack.md` | Stack rewrite: calibrate, repair, sigma clip per strip; masters through the combiner; re-stack; `oldrun` | L | 4, 5, 6, 7 | B2 for the colour JPEG |
| 9 | `09-page-wiki.md` | Phone page, help texts in 5 languages, wiki pages and screenshots | M | 2, 6, 8 | no |
| 10 | `10-rules-records.md` | BACKLOG (incl. the guide/Frame/solve item), CHANGELOG, bench checks B4/B6/B7, final gate | M | all | **yes: flash and a rig night (user's go)** |

Sizes: S under a day, M one to two days, L two to four days of implementer time.

## Done for the round

- Every task's done criteria met, gate green on the last commit.
- B4, B6, B7 recorded in the ledger (`.progress/<STAMP>_camera/main.md`) and `docs/bench-test.md`; B8 waits for the first sky night (BACKLOG).
- `design.md` updated where a bench check changed a value (B1 geometry, reserve size, R rows).
