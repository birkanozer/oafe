# m25 pointing model: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** the Link fits a pointing model (IH, ID, CH, NP, MA, ME) from solved points and sends it to the Drive by
itself. The Drive applies it to every GoTo and reports corrected positions. Every change of the mount's geometry
clears it. The phone shows its state with Off and Clear. The wiki explains each error with a drawing.

**Architecture:**

- One formula in `firmware/common/oafe_pointing/`, linked by both parts.
- The Link: `core/Pointing` (point ring, term groups, least squares, outliers) and the wiring in `hw/Solve` (capture
  through `:XPR#`, push through `:XPT`/`:XPA`, clears).
- The Drive: `core/PointingState` (terms, staging, epoch), the `:XP` commands, the hooks in `Mount.cpp` (the GoTo
  path, readings, geometry events) and an `:XU#` epoch field.
- The phone: a card on Adjust › Align fed by `/api/cam/solve`.

**Tech Stack:**

- Drive: OAT fork, C++, `ETL_NO_STL`, GoogleTest `pio test -e native` in `firmware/drive`, clang-format v12.
- Link: C++17, GoogleTest in `firmware/link/test/test_core`.
- Phone page `app/` in five languages.
- `tools/` Python, stdlib.

**Spec:** `plans/archive/m25-pointing-model/design.md` (Rulings 1-15; open questions 1-3 for the user).

Branch `feature/m25-pointing-model` off `dev` after m24 has landed, in worktree
`.claude/worktrees/m25-pointing-model`. One commit per task.

- **Sizes:** S ≈ 1 h, M ≈ 1.5-2 h, L ≈ 2-3 h of agent work.
- **Elapsed:** t01 ~0.5 h; t02 ∥ t03 ∥ t06 ~2 h; t04 ∥ t05 ~1.5 h; t07 ~0.3 h; review and one fix round ~0.5 h.
  **About 4.5 h elapsed, plus ~1 h gate and release.** The bench (t08) takes about 1 h with the user, after a flash of
  both parts. t09 runs on a sky night.
- **Order:** t01 → (t02 ∥ t03 ∥ t06) → (t04 ∥ t05) → t07 → review → gate, squash to `dev`, beta tag and release.
  - t06 needs only t01's formula (for the arrow fields) and can start with t01's header.
  - t04 consumes t02's API and t03's wire contract. It can be written against the contract and merges t02 and t03
    before its tests.
  - t05 consumes t04's `pm` body contract and uses the fake in `tools/wiki_shots/serve.py`.
- **Single owners:**

  | Files | Owner |
  |---|---|
  | `firmware/common/oafe_pointing/*`, Link `platformio.ini` | t01 |
  | Drive `platformio.ini`, `Mount.cpp`/`.hpp`, `MeadeCommandProcessor.*`, `core/meade/*`, `core/ui/UiProtocol.*`, Drive `core/PointingState.*` | t03 |
  | Link `core/Pointing.*`, `test_pointing.cpp` | t02 |
  | Link `hw/Solve.*`, `core/Solve.*` (`:XU#` and `:XPR#` parsing), `core/ReplyShape.cpp`, `hw/Optics.cpp`, `main.cpp` | t04 |
  | `app/*`, `app/lang/*.js`, `tools/wiki_shots/serve.py` | t05 |
  | `tools/pointing_diagrams/`, `docs/wiki/Pointing-Model.md`, `docs/wiki/images/pointing-*` | t06 |
  | `docs/lx200-extensions.md` | t03 |
  | other `docs/*`, `CHANGELOG.md`, `firmware/link/CLAUDE.md`, BACKLOG | t07 |
- **Against m21/m23/m27** (`hw/Solve.cpp`) and **m03/m08/m15** (`:XU#` fields): whoever lands second merges `dev`
  before its gate. The `:XU#` epoch takes the next free field at build time (dev: 18; the m15 branch already has 21
  fields, so 22 if the three land first).

## Global Constraints

- Read `CLAUDE.md`, `firmware/drive/CLAUDE.md` and `firmware/link/CLAUDE.md` first. Never flash; never modify `.venv`.
  No personal details in tracked files (test sites are neutral latitudes, 41 and -33.9).
- Drive changes are guarded `#if OAFE_STM32`, small and clang-format v12. `oafe_pointing` is pure C++ with `<cmath>`
  only: no STL, no Arduino, built under `ETL_NO_STL`.
- New logic goes to `core/` (both parts) or `oafe_pointing` first, with a host test; `hw/`, `net/` and `Mount.cpp`
  only wire it.
- The model never moves the mount by itself. STOP does not clear it and is untouched.
- The Drive validates every `:XP` value (|term| ≤ 7200″, k 0..5) and caps the applied shift at 2°. Any client may send
  `:XP`.
- Every geometry event (design list) calls `PointingState::geometryChanged()` on the Drive. `:XPC#` never bumps the
  epoch.
- Drive ↔ Link parity in the same change: `:XP` ReplyShape row, `:XU#` field parse, `docs/lx200-extensions.md`.
- Text keys in all five `app/lang/*.js` (`tools/check_app_text.py`). In Turkish, mount is "kundak" and magnitude is
  "mag".

## Review Focus

1. **The physical test is physical.** t02's synthetic mount builds pointing from rotations of unit vectors (polar axis
   off the pole, DEC axis not perpendicular, cone, index), never from `oafe_pointing`'s formula. It covers both pier
   sides and both hemispheres, and its assumptions are in the head comment. The applied model is checked end to end
   on it: fit, then `rawFromSky(target)`, then the physical mount at those raw coordinates points at the target within
   1′ (both sides, both hemispheres).
2. **Every geometry event is hooked.** Grep `Mount.cpp` for writes of `_zeroPosRA`, `_zeroPosDEC`, every
   `setCurrentPosition` on RA, DEC and TRK, every write of `_stepsPerRADegree` and `_stepsPerDECDegree`, the invert
   rows, `:XFR`, and every AZ/ALT move start (`_stepperAZ`/`_stepperALT` `move`/`moveTo`). Each one calls
   `geometryChanged()` or is listed as not needing it, with the reason. STOP paths do not call it.
3. **No double correction.** A Centre round after a corrected GoTo converges: the reading is corrected, the aim is in
   sky coordinates and the Drive corrects it once. A Sync after a push: `syncStale` does not say "moved" because a
   model loaded between the solve and the Sync (compare raw `:XPR#` reads, or the builder's equivalent). No push
   while a solve job runs (Centre, Align, Keep centred, a nudge, a plain solve): never between a mount read and the
   GoTo built from it.
4. **Flip and limits.** The side helper switches to the other side once when the corrected position passes that
   side's RA limit, and never back. DEC is clamped on the corrected steps. Min altitude and the Sun check stay on the
   sky target. Points near the pole (|d| > 85°) are not captured, and sec/tan use the ±85° clamp.
5. **Stale models.** An LCD Sync between a fit and its push: `:XPA` is refused and the Link drops its points. A Drive
   reset drops points. A Link boot clears the Drive. A camera position change clears both. A `:XPC#` without `1#`
   is re-sent each poll, and the page shows the model on until it is confirmed.
6. **Wire bounds.** `:XPT` over 7200, k > 5, junk, missing comma, or a 32-byte line give `0#` or the overflow rule.
   They never crash and never change the model.
7. **Groups.** Every degenerate set of the tests gives no fit, and the page says so.

---

### t01 The shared formula `oafe_pointing` (S, opus/high; first)

**Files:**

- Create `firmware/common/oafe_pointing/library.json` and `src/oafe_pointing.hpp/.cpp`.
- Edit `firmware/link/platformio.ini` (`symlink://../common/oafe_pointing` beside `oafe_loader`, in the board env
  and the native env).
- Create `firmware/link/test/test_core/test_oafe_pointing.cpp`.

**Produces (contract for t02, t03, t06):**

```cpp
namespace oafe_pointing {
enum Term { IH, ID, CH, NP, MA, ME, kTerms };       // :XPT index order
constexpr float kMaxTermArcsec = 7200, kMaxShiftDeg = 2, kPoleClampDeg = 85;
struct Terms { float v[kTerms]; };                    // arcsec; zero = identity
struct Shift { double dHdeg, dDdeg; };                // hour angle and dec shift, degrees
Shift delta(const Terms&, double haDeg, double decDeg, int side);   // side +1 home, -1 flipped; clamps and caps
void skyFromRaw(const Terms&, double lstDeg, double raRaw, double decRaw, int side, double& ra, double& dec);
void rawFromSky(const Terms&, double lstDeg, double ra, double dec, int side, double& raRaw, double& decRaw); // 2 iterations
double basis(int term, int row, double haDeg, double decDeg, int side);  // row 0: dH*cos d, row 1: dD (for the fit)
}
```

The float-or-double choice is the builder's; the Drive may wrap it in float.

- [ ] Tests first: zero terms give the identity exactly; the round trip within 0.5″ on a grid (H -12..12 h, d -84..84,
  both sides); the clamp at |d| > 85; the 2° cap on the shift; `basis` matches `delta` by finite differences; the
  sign of each s term flips with the side.
- [ ] Implement; Link `pio test -e native` passes; `pio run -e esp32s3cam` links. Commit
  `feat(common): oafe_pointing, the pointing model formula both parts share`.

### t02 Link `core/Pointing`: points and fit (M, opus/high; after t01, parallel with t03, t06)

**Files:** create `firmware/link/src/core/Pointing.hpp/.cpp`, `firmware/link/test/test_core/test_pointing.cpp`.

**Produces (for t04):**

```cpp
struct PmPoint { double haDeg, decDeg; int side; double dRaDeg, dDecDeg; uint16_t epoch; uint32_t ms; };
class Pointing {
  bool add(const PmPoint&);           // false: refused (|d| > 85); replaces a point within 2 deg on the same side
  void epochSeen(uint16_t e);         // a different epoch drops every point
  void clear();
  struct Fit { bool ok; char group; /* 'A','B','C', 0 */ const char* why; /* "few","degenerate","worse","cap" */
               oafe_pointing::Terms t; int used; double rms0, rms1; };
  Fit fit() const;                    // largest passing group, one outlier pass
  int points() const;
};
const char* pmBody(...);              // the `pm` JSON object for /api/cam/solve (t04 wires it)
```

- [ ] Tests first:
  - the physical vector mount of Review Focus 1, lat 41 and -33.9: 20 spread points on both sides, residual rms
    < 1′, rms before > 10′;
  - the applied model on the same mount: `rawFromSky(target)` points at the target within 1′ (Review Focus 1);
  - exact-basis recovery (noise 0 and 10″);
  - groups (3 points → A; 6 at one H → not B; 10 at one d, one side → not C; identical or collinear → no fit,
    "degenerate");
  - the outlier pass; 2° replacement; ring of 64; epoch change; the cap ("cap"); not better ("worse"); the `pm` body.
- [ ] Implement (normal equations with column scaling, a stated conditioning test); commit
  `feat(link): pointing model fit from solved points`.

### t03 Drive: `:XP`, state, hooks, readings, `:XU#` field (L, opus/high; after t01, parallel with t02, t06)

**Files:**

- Edit `firmware/drive/platformio.ini`: `oafe_pointing` in the OAFE STM32 envs and `native`.
- Create `firmware/drive/src/core/PointingState.hpp/.cpp`.
- Side helper: in m24's `core/MountModel` if it exists, else `core/CoordinateMath`.
- `core/meade/MeadeParserExtra.cpp`, `MeadeParser.hpp` (handler interface), `MeadeCommandProcessor.hpp/.cpp`.
- `core/ui/UiProtocol.cpp` (`formatUiState` epoch field), `Mount.hpp/.cpp`.
- Tests: `unit_tests/test_core/test_pointing_state.cpp` and the meade parser tests.
- `docs/lx200-extensions.md` (the `:XP` section and the field).

**Produces (wire contract for t04):**

- `:XPR#` → `<raArcsec 0..1295999>,<decArcSec>,<side 0|1>,<epoch 0..65535>,<lstSec 0..86399>#`
- `:XPT<k 0..5>,<arcsec -7200..7200>#` → `1#` / `0#`
- `:XPA<epoch>#` → `1#` / `0#`
- `:XPC#` → `1#`
- `:XPG#` → `<on>,<epoch>,<ih>,<id>,<ch>,<np>,<ma>,<me>#`
- `:XU#` gains `pmEpoch` as the next free field.

Steps:

- [ ] Step 1: `PointingState` tests first:
  - stage, then activate with the current epoch → on;
  - activate with a stale epoch → refused, staging dropped;
  - `clear` keeps the epoch;
  - `geometryChanged` bumps the epoch (wrapping) and drops the model and staging;
  - unstaged terms are zero.

  Then the code.
- [ ] Step 2: the parser and handlers (Review Focus 6); `formatUiState` with the field; tests.
- [ ] Step 3: the side helper (tests first: corrected past `RALimitR` → flip side; past `RALimitL` → the other flip;
  never twice; limits swapped in the south as `calculateRAandDECSteppers` does).
- [ ] Step 4: the GoTo path in `calculateRAandDECSteppers` (design steps 1-4), on local copies only.
  `Mount::calculateStepperPositions` gets the same, so the target-info query predicts the real steps.
- [ ] Step 5: readings. `currentRA`/`currentDEC` stay raw for internal use. `:GR`/`:GD`
  (`MeadeCommandProcessor`) and `UiMountAdapter`'s RA/DEC apply `skyFromRaw` while on. `:XPR#` reads raw.
- [ ] Step 6: geometry events (Review Focus 2's grep, each site a one-line guarded call). `syncPosition` calls it
  before computing.
- [ ] Drive `pio test -e native` and `bash tools/build_boards.sh` pass (flash and RAM numbers in the report);
  clang-format v12 on touched files. Commit `feat(drive): pointing model applied to every GoTo, cleared by every
  geometry change`.

### t04 Link wiring: capture, push, clears, `pm` (M, opus/high; after t02 and t03's contract)

**Files:**

- `firmware/link/src/hw/Solve.cpp/.hpp`: capture in `solveOnce`, push and clear through the loop's own commands,
  `syncStale` on raw.
- `firmware/link/src/core/Solve.cpp/.hpp`: the `:XPR#` parse, the `:XU#` epoch field in `lxParseXuMotors` or a
  sibling parser, `lxBuild` for `:XPT`/`:XPA`.
- `firmware/link/src/core/ReplyShape.cpp` (`{"XP", Shape::Hash}`).
- `firmware/link/src/hw/Optics.cpp`: a position change calls `pointing clear`.
- `firmware/link/src/main.cpp`: the epoch from each `:XU#` poll, `ClockSync::observeXu` reset, `:XPC#` at boot.
- Tests: `test_solve.cpp`, `test_reply_shape.cpp`.

Steps:

- [ ] Parsers and builders, tests first:
  - `:XPR#` good and bad;
  - `:XU#` with and without the field (without: no epoch known, so no points captured: an older Drive);
  - `:XPT` text for each term and its rounding to whole arcseconds.
- [ ] Capture rules (design "Points"): tracking at the read, unmoved, fresh exposure, not Session or Sky, |d| ≤ 85.
  `:XPR#` is read right after `:GR`/`:GD`.
- [ ] Push: after a refit that changes a term by more than 5″, while idle or tracking and no solve job runs (Centre,
  Align, Keep centred, a nudge, a plain solve): six `:XPT` then `:XPA<epoch>`, each only after the previous reply. A
  refused `:XPA` drops the points. Off sends `:XPC#`; On pushes the fit. A `:XPC#` without `1#` is re-sent each poll;
  the `pm` state says on until it is confirmed.
- [ ] Clears: epoch change, Drive reset, position change, Link boot (`:XPC#` once the Drive answers), Clear (points +
  `:XPC#`).
- [ ] `syncStale` compares raw reads (Review Focus 3).
- [ ] The `pm` object in the `/api/cam/solve` GET body; POST `pm: on|off|clear` (prime only, as the other control
  POSTs).
- [ ] Link native passes; `pio run -e esp32s3cam` builds. Commit `feat(link): pointing model points, fit and push to
  the Drive`.

### t05 Phone card (M, sonnet/high; parallel with t04)

**Files:** `app/solve.js` (or the Align module that holds Solve & Sync), `app/index.html`, the page CSS,
`app/lang/*.js` (five), `tools/wiki_shots/serve.py` (a fake `pm` with states collecting, on, off, no fit).

- [ ] The card shows:
  - the state line;
  - points, terms in use, rms before → after (′), and the camera position;
  - [Off]/[On] and [Clear], with a confirm on Clear.

  Watchers see it read-only. Help text: what loads it, what clears it, one model per camera position.
- [ ] Five languages (Turkish: "kundak", "mag"); `check_app_text.py` and `test_app_bundle.py` pass.
- [ ] Browser check (Playwright on `serve.py`): each state; Off and Clear post the right action. Commit
  `feat(app): pointing model card on Align`.

### t06 Drawings and the wiki page (M, sonnet/high; after t01's header, parallel with t02, t03)

**Files:**

- Create `tools/pointing_diagrams/diagrams.py` and `tools/tests/test_pointing_diagrams.py`.
- Create `docs/wiki/images/pointing-*.svg` and `.png`.
- Create `docs/wiki/Pointing-Model.md`.
- Edit `docs/wiki/_Sidebar.md`.

- [ ] `diagrams.py` (stdlib, as `tools/wiring_diagrams/diagrams.py`, `--png` through headless Chrome) draws six
  pictures:
  1. index offsets (RA and DEC panels);
  2. cone;
  3. non-perpendicularity;
  4. polar error in altitude;
  5. polar error in azimuth;
  6. a base that is not level.

  Each shows the mechanism (side or pole view) and the GoTo shift as arrows over a sky grid, with both pier sides where
  the term flips. Pictures 1-5 also show the corrected after-state. Picture 6 shows that once polar aligned, the base
  tilt leaves only polar error. The arrow fields come from a Python twin of `delta`.
- [ ] The test checks the twin against vectors printed from `oafe_pointing` (a fixed table in the test, written once
  from the C++ test) and the committed SVGs against fresh output.
- [ ] `Pointing-Model.md`, with one section per error, each saying what it is, how it shifts a GoTo and how the model
  corrects it:
  - what it is, that it loads by itself, the card;
  - what clears it (and that STOP does not);
  - one model per camera position;
  - the error sections;
  - the base that is not level.
- [ ] Commit `docs(wiki): pointing model page with drawings of each corrected error`.

### t07 Docs (S, sonnet/medium; after t04, t05)

**Files:**

- `docs/wiki/Field-Reference.md` (card rows; screenshot re-rendered with `tools/wiki_shots/run.sh`, the card only).
- `Camera-and-Imaging.md`, `Drive-LCD-Guide.md` (what clears the model), `FAQ.md`, `Glossary.md`.
- `docs/architecture.md` (pointing model section), `firmware/link/CLAUDE.md` layout (`Pointing`, `oafe_pointing`).
- `CHANGELOG.md`, BACKLOG m25 (tasks rewritten; "reset by STOP" and "(target, solved)" go).

- [ ] Edit, re-render, commit `docs: pointing model`.

### After t07

One final review (opus/high) against the Review Focus, one fix round, then `bash tools/gate.sh`, squash to `dev`, beta
tag and release (release per milestone).

### t08 Bench (with the user's go to flash both parts)

Tools: USB console or LX200.

- [ ] `:XPG#` after boot: `0,0,...`. `:XPR#` reads raw and the epoch.
- [ ] Push a synthetic model by hand (`:XPT0,600#`, `:XPA<epoch>,3#`):
  - IH +600″ means RA_sky = RA_raw - 10′, so the GoTo goes to RA_raw = target RA + 40 s of time: `:XPR#` on
    arrival reads the target's RA plus 40 s, and the RA counter target differs by 10′ of axis from a GoTo with no
    model;
  - `:GR`/`:GD` read the target on arrival;
  - `:XPG#` shows it.
- [ ] Each of these bumps the epoch and clears (`:XPG#`): an LCD Sync, an LCD Set home, an ALT jog, typing the
  latitude across the equator only (else the longitude), `:SS`.
- [ ] A STOP does not clear the model.
- [ ] A finder ↔ eyepiece position change clears it.
- [ ] Off clears it; On reloads it.
- [ ] A GoTo near the RA limit with a large RA term takes the other side, inside the limits.
- [ ] Indoors with the camera: page states "Collecting", then "No fit" (points at one place), then "On" with synthetic
  spread.

### t09 Sky night (with m21's night)

- [ ] Ten GoTos across the sky (both sides) with Off: log the first Centre solve's distance. Then let points collect,
  turn On, and repeat the ten. Report the rms before and after, the terms used and the Centre rounds saved. If a
  residual pattern points to a seventh term (scale, flexure), add a BACKLOG item.

## Amendment (main loop, 2026-12-20, from t02's findings)

- No "degenerate" state: group A's two offsets are independent for any 3 distinct points; the phone has no "too close"
  text.
- A fit from one pier side only can be tens of arcminutes wrong on the other side (CH and NP change sign there). The
  model carries a side mask (bit 0 side +1, bit 1 side -1; a side counts with at least 2 used points): the Drive applies
  the terms only on a covered side and uses the identity on the other; the Link sends the mask with the terms, `pm`
  carries `"sides"`. The ring guard still checks every final target.
