# m25-pointing-model: design

Status: draft for the user, 2026-12-20. `plan.md` is the build plan. User rulings of 2026-12-20 are marked (user); the
orchestrator's rulings are marked (lead); this design's own calls are marked (ruling). Recon:
`.progress/20261219_1149_backlog-round/draft-m25-pointing-model.md` (approach B). m24 (southern sky) lands first.

## Intent

Every plate solve already pairs where the mount thinks it points with where it really points. The Link collects those
pairs as points, fits a pointing model (TPoint-style terms) and sends it to the Drive. The Drive applies it to every
GoTo, the LCD's included, so the first frame after a GoTo already holds the target. The model loads by itself, refits
as points arrive and is cleared when the mount's geometry changes. The phone shows its state, with Off and Clear. The
wiki explains each corrected error with a drawing.

## Goals

1. The Link captures a point from every good solve taken with the mount tracking and still. A point is the Drive's raw
   mount position (no model) read just before the exposure, the solved centre, the pier side, the Drive's LST and the
   Drive's geometry epoch.
2. The Link fits the six BACKLOG terms by least squares: index offsets IH and ID, cone CH, non-perpendicularity NP,
   and polar error MA (azimuth) and ME (altitude). Terms switch on by point count and sky spread. A degenerate set gives
   no fit. One pass drops outliers.
3. The fit goes to the Drive automatically and again after every refit, with no user step (user). The Drive applies it
   to every GoTo (phone, Stellarium, LCD Point GO, Centre's offset GoTo) on the side the GoTo takes, and reports
   corrected positions (`:GR`/`:GD`, the LCD).
4. The model is cleared by every change of the mount's geometry (rulings below). STOP does not clear it. It is RAM
   only.
5. One model per camera position (eyepiece, finder). It is never applied with the other position selected.
6. The phone shows the state: points, terms in use, rms before and after. It has Off and Clear. Five languages.
7. A wiki page explains each corrected error with an SVG drawing made by a script (user): what it is, how it shifts a
   GoTo, how the model corrects it. It also says that a mount base that is not level is not a separate error.

## Non-goals

- No Link-side correction of client targets (approach A) and no change to the arbiter (user ruling 1: B).
- No storage across reboots: each night's polar alignment and home change the geometry (lead).
- No terms beyond the BACKLOG six in v1: no RA/DEC scale error, no flexure, no DEC backlash term (backlash is
  `core/Backlash`'s job). The sky night (t09) shows whether a seventh term is worth a later milestone.
- No tracking-rate correction (drift from polar error while tracking stays the guider's job).
- No new LCD screen, row or text (ruling). The LCD GoTo gets the model because the Drive applies it. The LCD's Sync,
  Set home and AZ/ALT moves clear it like any other source.
- No "Use model" confirm (user ruling 2) and no per-term switches on the page.

## Constraints and facts (from the code)

Line numbers are dev's on 2026-12-20. m24 t02 may move the home reference into `core/MountModel`, so the plan cites
functions.

- **OAT's only model today is a sync offset**: `Mount::_zeroPosRA` / `_zeroPosDEC`. They are written by
  `syncPosition`, `setLST` (`:SS`, `:SH` through `setHA`), `setHome`, `setHomeAxis`, `applyPendingHomeReference` (date,
  time, UTC offset and longitude while the home is pending) and `homeFromSolve`. `configureHemisphere` (from
  `setLatitude`) zeroes the RA and TRK counters. All of these are RAM only.
- **Sky to steps** is `Mount::calculateRAandDECSteppers` (const). Its callers are `syncPosition`,
  `startSlewingToTarget` (every `:MS#`, LCD Point GO, Centre) and `Mount::calculateStepperPositions` (the target-info
  query). It subtracts `_zeroPosRA`, then picks flip solution 1, 2 or 3 from `homeTargetDeltaRA` against `RALimitL/R`.
  It does **not** call `core::calculateStepperPositions` (`core/CoordinateMath`), which duplicates the same choice for
  host tests. `moveSteppersTo` clamps DEC to the DEC limits on the final step targets.
- **Readings**: `:GR`/`:GD` come from `currentRA()`/`currentDEC()` (`MeadeCommandProcessor.cpp:146,156`). The LCD
  reads them through `UiMountAdapter` (`:85-86`). `:Gr`/`:Gd` and `:XU#` fields 10-12 hold the client's target.
- **GoTo checks**: `onStartSlewToTarget` runs `lcdUiGotoCheck` (min altitude, Sun, clock, site, home, fault) on the
  sky target before `startSlewingToTarget`.
- **Command length**: the Drive's `SerialBuffer` holds 32 bytes (`f_serial.hpp:19`); the Link's framer and
  `Arbiter::kCmd` take at most 31 characters. Six terms do not fit one command.
- **`:XP` is free**: the `:X` dispatch (`core/meade/MeadeParser.cpp:131`) sends `U`, `C`, `H` to `MeadeParserUi.cpp`
  and the rest to `handleMeadeExtra` (`FR`, `D`, `G`, `S`, `L`, `N`). The Link's ReplyShape takes an unlisted `:X...`
  as `Hash`; parity still wants a row. Prime watchers may send only the reads in `core/Prime watchCmd`. `:XP` is not
  among them and does not need to be.
- **`:XU#` has 17 fields on dev** (`core/ui/UiProtocol.cpp formatUiState`). The built-but-unbenched branches append
  more: `feature/m03-drive-stop-rules` has 18 fields, `feature/m08-lcd-network` 19 and `feature/m15-lcd-priority` 21
  (their format strings, checked 2026-12-20). The Link's `lxParseXuMotors` reads up to 17 and ignores the rest.
- **A point already exists on the Link**: `hw/Solve.cpp solveOnce` reads `:GR`/`:GD` just before the exposure
  (`mount`, `mountMs`) and gets the solved centre (`now`, JNow). It keeps them as `solvedMount` for `syncStale`.
  Solve kinds: a plain exposure, the Frame loop's stars of a frame begun after the last move (`freshMs`), and a
  session's last stars (`Kind::Session`, up to `kSolveSessionAgeMs` old). The sky meter (`runSky`) solves a stack.
- **Centre** (`core/Frame centreAim`) aims at `mount + (target - solved)` and sends `:Sr`/`:Sd`/`:MS#`
  (`hw/Solve.cpp`). It assumes the reading and the GoTo use the same frame.
- **Camera position**: `hw/Optics` `finder()`. A position change is refused while a session, a solve or a calibration
  runs (`inUse`), and is seen in the optics POST (`wasFinder != nowFinder`).
- **The Drive's reset** is seen by the Link through `ClockSync::observeXu` (the date and time unset after being set).
- **Budgets**: Robin E3 RAM 10.6 KB of 48 KB, app flash ~198 KB (m15 build). The model adds ~60 B RAM. Its flash cost
  (trigonometry, possibly in double) is not measured: t03 reports it from `build_boards.sh`. The Drive builds with
  `ETL_NO_STL`.
- **Shared code precedent**: `firmware/common/oafe_loader` is one implementation used by the Link and the loader
  through `symlink://` in `lib_deps`. The Drive does not use `firmware/common` yet.
- **`max_uri_handlers` 56** (`net/Http.cpp:515`): a new route needs a raise. This design adds none.
- **Wiki drawings precedent**: `tools/wiring_diagrams/diagrams.py` (stdlib SVG, `--png` through headless Chrome; the
  pages show the PNG and link the SVG). `tools/tests/test_wiring_diagrams.py` checks the committed SVGs against fresh
  output.

## Design

### The model (ruling)

Equatorial, TPoint form. It works in hour angle H = LST - RA (the Drive's clock) and declination d, with pier side
s = +1 on the home side and -1 flipped:

```
dH = IH + s*CH*sec d + s*NP*tan d - MA*cos H*tan d + ME*sin H*tan d
dD = s*ID + MA*sin H + ME*cos H
sky = raw + (dH, dD), with RA_sky = RA_raw - dH
```

- The signs of the s terms (CH, NP, ID flip with the side) are fixed by a test against a physical vector mount
  (Tests), not by this text. In the south the polar terms keep their form: the fitted values take the hemisphere's
  sign, and nothing tells the user to turn a knob.
- **Near the pole**, sec d and tan d use d clamped to ±85°. Points above |d| 85° are not captured.
- **Cap**: each term is at most 2° (7200″) and the applied shift (dH·cos d, dD) at most 2° in all. The Drive clamps; a
  fit past it is refused on the Link.
- **One implementation** (ruling): `firmware/common/oafe_pointing/` (pure C++, `<cmath>` only, no STL) holds the terms
  struct, `delta(terms, H, d, s)`, `skyFromRaw` and `rawFromSky` (fixed-point iterations: raw = T - delta(raw), to 1e-5 deg, at most 20 rounds; see "Where the implementation deviated").
  The Link (fit, residuals) and the Drive (apply, readings) link the same files through `symlink://` in `lib_deps`
  (the Drive's OAFE envs and its native env), so the fit and the apply cannot drift apart.

### Points (Link, ruling)

- **Captured** in `hw/Solve solveOnce` after a good solve when the exposure began after the mount read (a plain
  exposure or the Frame loop's fresh frame, not `Kind::Session`, never `runSky`), the mount was tracking at the read
  (`:XU#` state 1), no client moved it during the solve (`solvedInterv == interv`), and |d| ≤ 85°.
- **The raw read**: next to `:GR`/`:GD` (the solve's hint, unchanged), the Link sends `:XPR#`. It returns the raw
  position, the side, the epoch and the Drive's LST at the read. The point is (H_raw = LST - RA_raw, d_raw, s,
  dRA = RA_solved - RA_raw, dD = d_solved - d_raw, epoch, ms). Raw readings mean the model never feeds back into its
  own points.
- **Store**: a ring of 64 in RAM for the active camera position. A new point within 2° of a stored point on the same
  side replaces it, so Centre rounds and Keep centred do not stack weight in one place.
- **Dropped**: all points when the epoch in `:XU#` or `:XPR#` changes, on a Drive reset (`ClockSync::observeXu`), on a
  camera position change, on a Link boot, and on Clear.

### The fit (Link `core/Pointing`, ruling)

- Unweighted least squares on the sky: two rows per point, dH·cos d and dD. At most 6 unknowns, doubles, normal
  equations with column scaling.
- **Term groups**, the largest that passes is used:

  | Group | Terms | Needs |
  |---|---|---|
  | A | IH, ID | ≥ 3 points |
  | B | A + MA, ME | ≥ 6 points, H spread ≥ 3 h, d spread ≥ 20° |
  | C | B + CH, NP | ≥ 10 points, and both sides with ≥ 2 points each or d spread ≥ 40° |

  A group passes only when its scaled normal matrix is well conditioned (the measure and threshold are left to the
  builder, stated in the code and tested). With no group passing there is **no fit** ("degenerate"); the Drive keeps
  whatever it has from before, or nothing.
- **Outliers**: one pass drops points with a residual over 3 σ and over 2′, then refits.
- **Accept**: the rms after must beat the rms before, and every term must be within the cap. Otherwise there is no fit.
- **rms before** = the points' raw error on the sky (|solved - raw|); **rms after** = their residual after the model.
  Both are in arcminutes, over the points used.

### Push and apply (Link -> Drive)

- **Wire** (ruling; Drive `MeadeParserExtra`, `:XP` branch):

  | Command | Reply | Meaning |
  |---|---|---|
  | `:XPR#` | `<raArcsec>,<decArcSec>,<side 0/1>,<epoch>,<lstSec>#` | raw position (no model; RA in arcseconds, 0..1295999, so the fit's floor is 1″, not the 15″ of a time second), side (1 = flipped), geometry epoch, the Drive's LST |
  | `:XPT<k>,<arcsec>#` | `1#` / `0#` | stage term k (0 IH, 1 ID, 2 CH, 3 NP, 4 MA, 5 ME), \|arcsec\| ≤ 7200 |
  | `:XPA<epoch>#` | `1#` / `0#` | make the staged terms the model if `epoch` is current, else refuse; staging resets to zeros either way |
  | `:XPC#` | `1#` | no model (Off, Clear, Link boot); the epoch is unchanged |
  | `:XPG#` | `<on 0/1>,<epoch>,<ih>,<id>,<ch>,<np>,<ma>,<me>#` | state (console, bench) |

  The longest command, `:XPT5,-7200#`, is 12 characters. Staged terms never apply until `:XPA`, so a half-sent model
  is never used. Unstaged terms are zero. Every geometry event also drops the staging.
- **Epoch** (ruling): a 16-bit counter the Drive bumps on every geometry event (below). It starts at 0 at boot. It is
  appended to `:XU#` as field **`pmEpoch`** after the last field at build time (dev has 17; field 22 if m03, m08 and
  m15 land first). Correctness does not need it (`:XPR#` and `:XPA` carry the epoch), but without it the page would
  show "On" after an LCD Sync until the next solve; one appended field keeps the state true within a poll, and the
  numbering is a merge chore only.
- **When the Link pushes**: after a refit that changed a term by more than 5″, the Link sends six `:XPT` and one `:XPA`
  as its own commands (client 0, one in flight). It does this only while `:XU#` shows idle or tracking **and no solve
  job runs** (Centre, Align, Keep centred's drift solve, a nudge, a plain solve): a push never falls between a mount
  read and the GoTo built from it (a Centre round's aim was read under the old model; at the first fit the gap is the
  whole index offset). A refused `:XPA` drops the points (stale epoch). Off sends `:XPC#` and keeps collecting; On
  pushes the current fit. Off lasts until the Link reboots.
- **Clears are confirmed**: the Link re-sends `:XPC#` (each poll) until it gets `1#`, and shows the model as on until
  then, so a lost reply never leaves another camera position's model applied.
- **Link boot** (ruling): sends `:XPC#` once the Drive answers. RAM only: a model the Link no longer has points for is
  not kept.

### The Drive

- **State** `core/PointingState` (host-tested, no Arduino): terms, staged terms, on, epoch; `stage`, `activate(epoch)`,
  `clear()`, `geometryChanged()` (bump the epoch, drop the model and the staging).
- **GoTo** (`calculateRAandDECSteppers`, guarded `#if OAFE_STM32`): on a local copy of the target (`_targetRA` and
  `_targetDEC` stay the client's: `:Gr`/`:Gd`, `:XU#` and Centre's memo are unchanged):
  1. Pick the side from the target as today.
  2. raw = `rawFromSky(target, H from calculateLst(), s of that side)`.
  3. If raw's `homeTargetDeltaRA` passes that side's RA limit, take the other side and recompute raw for it. The other
     side's position is ~12 h from that limit, so it never switches back.
  4. The steps come from raw. `moveSteppersTo` still clamps DEC, and the ring end still stops RA, on the corrected
     steps.

  The side choice moves into a small `core/` helper (beside m24's `core/MountModel` if it exists, else
  `CoordinateMath`) so the native test runs the code Mount runs. `syncPosition` calls `geometryChanged()` first, so its
  call computes with no model.
- **Readings** (ruling): `:GR`/`:GD` and the LCD's RA/DEC report `skyFromRaw(raw, H, s)` while a model is on, with s
  from the DEC counter (`degreePos >= 0`: home side, as `syncPosition` reads it). The mount then reads the target
  after a corrected GoTo, so:
  - Centre's `mount + (target - solved)` is in the same frame as the GoTo that follows (no double correction);
  - Stellarium's reticle and the phone's position sit on the target;
  - points still use raw (`:XPR#`).

  Readings jump by the model's shift when it is pushed or cleared. That is shown, never a move.
- **Geometry events** that call `geometryChanged()` (user list + rulings):
  - (user) Sync (`syncPosition`); Set home (`setHome`, `setHomeAxis` RA or DEC, `:SHP#`, `:XHP`); home from a solve
    (`homeFromSolve` applied); a Drive boot (epoch 0, no model).
  - (ruling) every other write of `_zeroPosRA` / `_zeroPosDEC` (`setLST` through `:SS`/`:SH`,
    `applyPendingHomeReference`); every `setCurrentPosition` on the RA, DEC or TRK counter (`configureHemisphere`
    through `:St`); a change of `rasteps`/`decsteps` or the RA/DEC invert rows; `:XFR`.
  - (ruling) **the start of any AZ or ALT motor move**, from any source (`:MAZ`/`:MAL`, `:MXz`/`:MXl`, the hold run,
    the LCD's Adjust): these turn the polar axis, which is exactly what MA/ME measure. The automatic alignment's polar
    loop therefore clears the model, and its true-home `:XHS` does again. Points start counting after it. This includes
    **the guider's polar nudge** (`hw/Solve runNudge`, `:MAL`/`:MAZ` during a guided session): a nudge clears the model
    built so far (open question 3).
  - (lead) **STOP does not clear it**: a STOP changes no geometry.
  - A camera position change and Clear are Link events. The Link sends `:XPC#` and drops its points; the epoch stays.
- **Parity** (CLAUDE.md): the new `:XP` replies get a ReplyShape row (`XP`, `Hash`). The `:XU#` field is read by the
  Link's parser. `docs/lx200-extensions.md` gets the `:XP` section and the field.

### Camera position (user ruling, design call)

- One model per position. A position change clears the Drive's model and the Link's points (ruling): the camera
  module comes off and goes on again, so its axis moves. Keeping the other position's points for a switch-back would
  apply an index from before the re-seat.
- An eyepiece or Barlow change at the same position keeps the model. The camera sits on kinematic rings and the
  telescope axis does not move; a small shift refits through the 2° replacement and the outlier pass (open question 1).

### Phone (Adjust › Align, beside Solve & Sync)

A "Pointing model" card shows:

- the state line: "Collecting (2 of 3 points)" / "On: offsets + polar (8 points)" / "Off" / "No fit: points too close
  together";
- the points, the terms in use, rms before → after in arcminutes, and the camera position it belongs to;
- [Off]/[On] and [Clear]; Clear needs a confirm.

The card is fed by a `pm` object in the `/api/cam/solve` status body (`{on, state, pos, points, used, terms, rms0,
rms1, epoch}`), with two POST actions on the same route (`pm: "on"|"off"|"clear"`, prime only as every control POST):
no new URI handler. Help text in five languages. In Turkish, mount is "kundak" and magnitude is "mag".

### Wiki (user ruling 4)

- A new page `docs/wiki/Pointing-Model.md` (sidebar, Glossary, links from Camera-and-Imaging and the Adjust rows of
  Field-Reference) covers: what it is, that it loads by itself, the card, what clears it, one model per camera
  position, and what to expect.
- One section per error, each with a drawing: **index offsets** (RA and DEC, one picture with two panels), **cone**,
  **non-perpendicularity of the axes**, **polar error in altitude** and **in azimuth**. Each section says what the
  error is (the mount from the side or the pole), how it shifts a GoTo (arrows over a sky grid, both pier sides where
  it flips), and how the model corrects it (the term's formula in words and the after-picture).
- One more section and drawing: **a mount base that is not level**. Once the polar axis is aligned to the pole, the
  base's tilt has no effect of its own. Whatever the alignment left shows as polar error (MA/ME), so it is not a
  separate term.
- `tools/pointing_diagrams/diagrams.py` (stdlib, as `tools/wiring_diagrams`) writes `docs/wiki/images/pointing-*.svg`
  and with `--png` the PNGs. The arrow fields are computed from `oafe_pointing`'s formula (a Python twin of `delta`,
  checked against C++ vectors by the test). `tools/tests/test_pointing_diagrams.py` checks the committed SVGs against
  fresh output. The wiki takes as many pictures as it needs and no more: six drawings and one phone screenshot of the
  card (`tools/wiki_shots/run.sh`).

## Safety

- **No new motion**: the model only changes where a GoTo that a user or client started goes. A refit, push or clear
  never moves anything. STOP is untouched.
- **Limits on the corrected target**: the DEC clamp and the RA ring end see the corrected steps. The side is picked so
  the corrected position stays inside that side's RA limit. Min altitude and the Sun check stay on the sky target,
  where the tube really points.
- **Bounded**: each term and the applied shift are capped at 2° on the Drive. Any client can send `:XPT` (TCP :4030,
  USB, the controlling phone), so the Drive validates every value. A bad fit cannot move a GoTo more than 2°.
- **Stale models cannot apply**: every geometry event bumps the epoch and drops the model on the Drive itself. The
  LCD's Sync and Set home are covered without the Link.
- **Southern sites** inherit m24's "untested on a real mount" label. The model's H comes from the clock, and its side
  from the DEC counter's sign (home side positive in both hemispheres, m24).

## Tests

- **Shared (`oafe_pointing`, built in the Link's native env as `oafe_loader` is, and in the Drive's native env)**:
  zero terms give exactly the identity; `rawFromSky(skyFromRaw(x)) == x` within 0.5″ over a grid of H, d, both sides;
  the ±85° clamp; the 2° cap; Python-twin vectors for the diagrams.
- **Link `core/Pointing` (`test_pointing.cpp`)**:
  - **Physical mount** (the m24 t01 pattern, Review Focus 1): unit vectors with a polar axis off the pole (alt and az),
    a DEC axis not perpendicular, a tube with cone, index offsets on both axes, both pier sides, lat 41 and -33.9.
    Points come from rotations, never from the model's formula. Fitted from 20 spread points, the residual rms is
    under 1′ for errors of 10-30′, and the rms before is tens of arcminutes.
  - **The applied model lands on target** (the end-to-end check the `Mount.cpp` hooks cannot get on the host): after
    the fit, `rawFromSky(target)` on the side the side helper picks, fed to the physical mount, points within 1′ of the
    target, on both sides and in both hemispheres.
  - **Exact basis**: points from the formula recover every term within 1″ (noise 0) and within 3σ/√n with 10″ noise.
  - **Groups**: 3 points give A; 6 points at one H refuse B; 10 points at one d on one side refuse C; identical or
    collinear sets give no fit.
  - An outlier is dropped; a point within 2° replaces; the ring keeps 64; an epoch change drops points; a fit over the
    cap is refused; an rms after that is not better is refused.
- **Drive native**: `core/PointingState` (stage, activate with matching and stale epoch, clear keeps the epoch,
  geometry bumps it and drops staging); the `:XP` parser (each command, malformed, over 7200, k past 5, `:XPA` with a
  stale epoch); `formatUiState` with the epoch field; the side helper (a corrected position past `RALimitR` takes the
  flip side; never twice; northern and southern limits as m24 swaps them).
- **Link native**: `:XPR#` parse; `lxParseXuMotors` reads the epoch field and accepts a reply without it (older
  Drive: no epoch, no points); ReplyShape row; the `pm` body.
- **Not host-built** (review and bench): the `Mount.cpp` hooks (every geometry event, readings, the GoTo path) and
  `hw/Solve` capture.

## Docs

New `docs/wiki/Pointing-Model.md` with the drawings; Field-Reference (the card's rows, screenshot re-rendered);
Camera-and-Imaging (Centre after a GoTo gets better with the model); Drive-LCD-Guide (Sync, Set home and AZ/ALT moves
clear the model); FAQ ("why did my GoTo get worse after a Sync": it cleared the model); Glossary (pointing model, cone,
non-perpendicularity). Also `docs/lx200-extensions.md` (`:XP`, the `:XU#` field), `docs/architecture.md` (the
pointing model: where it is fitted and applied, what clears it), `firmware/link/CLAUDE.md` layout (`Pointing`,
`oafe_pointing`), `CHANGELOG.md`, and BACKLOG m25 rewritten to this design (t03's "(target, solved)" becomes "(raw
reading, solved)"; "reset by STOP" goes).

## Order and estimate

`plan.md` holds the tasks:

- t01, the shared formula `oafe_pointing`, first.
- Then in parallel: t02 the Link fit, t03 the Drive (`:XP`, state, hooks, readings, `:XU#` field), and t06 the
  diagrams and wiki page.
- Then in parallel: t04 the Link wiring (capture, push, clears, `pm` body) and t05 the phone card.
- Then t07 docs, review, gate, release.

About **4.5 h elapsed** of agent work plus ~1 h gate and release. The bench (t08, needs a flash of both parts) is ~1 h
with the user. The sky night (t09) goes separately, best on an m21 night.

**Against other milestones:**

- m24 changes `homeFromSolve`, the home reference and maybe `core/MountModel` (m25 lands after it, lead).
- m21, m23 and m27 touch `hw/Solve.cpp`: whoever lands second merges `dev` first.
- m03, m08 and m15 append `:XU#` fields: m25 takes the next free one when it is built.
- `app/lang/*.js` is shared with every UI milestone.

## Rulings (user, 2026-12-20, and lead)

1. (user) B: the Link fits, the Drive applies to every GoTo (LCD too), with Drive and Link parity.
2. (user) Automatic: once enough points exist the Link fits and sends, and refits as points arrive. The page shows the
   state with Off and Clear.
3. (user) Terms: IH, ID, CH, NP, MA, ME, switched on by point count and sky spread. A degenerate set gives no fit.
4. (user) Wiki drawings made by a script for each error, including the base that is not level.
5. (lead) Cleared by Sync, Set home, home from a solve, a Drive boot, a camera position change and Clear. STOP does
   not clear it.
6. (lead) One model per camera position, never applied with the other position selected.
7. (lead) RAM only.

## Rulings (this design)

8. Readings report the corrected sky position. Points use the raw read `:XPR#`.
9. The wire is per-term staging plus a commit carrying the epoch. The epoch is in `:XU#`, and `:XPC#` leaves it alone.
10. Geometry events beyond rule 5: every `_zeroPos*` write, every RA/DEC/TRK counter set, steps or invert row changes,
    `:XFR`, and the start of any AZ/ALT move.
11. One formula in `firmware/common/oafe_pointing`, linked by both parts.
12. The side is picked from the target, and switched once if the corrected position passes that side's RA limit.
13. Points only from tracking, unmoved, fresh-exposure solves; |d| ≤ 85°; 2° replacement; a ring of 64.
14. A Link boot clears the Drive's model.
15. No new URI handler: the `pm` object and actions ride on `/api/cam/solve`.

## Open questions for the user

1. **Eyepiece or Barlow change at the same camera position**: keep the model (recommended: the camera sits on
   kinematic rings and the telescope axis is the same), or clear it on any optics preset change?
2. **Readings after a corrected GoTo** (ruling 8): the phone, LCD and Stellarium show the corrected position, so they
   read the target, and the shown position jumps by up to the model's shift when it loads or clears. Recommended as
   ruled. The other way (raw readings) needs a raw GoTo for Centre and leaves Stellarium's reticle off the target.
3. **The guider's polar nudge** (ALT/AZ during a guided session) clears the model like every ALT/AZ move
   (recommended: it really changes the polar axis; the model refills from the next GoTos' Centre solves). The other
   way is to keep the model through moves under a few arcminutes and accept a small polar-term error until the next
   clear.

## Left to the builder

- The conditioning measure and its threshold; the 5″ push threshold; the exact spread tests (H spread across the 0/24 h
  wrap).
- The `oafe_pointing` API shape (float for the Drive, double for the fit: a template or two overloads).
- The card's layout and wording; where the state line sits on Align.
- The diagrams' style and grid density.
- Whether `:XPG#` goes into Prime's watcher read list (harmless, not needed).

## Rulings on the draft's open questions (main loop, 2026-12-20)

- An eyepiece or Barlow change at the same camera position keeps the model (kinematic rings; the geometry is the mount's).
- Readings (phone, LCD, Stellarium) show the corrected position; the jump when the model loads or clears is accepted.
- The guider's polar nudge clears the model (it moves the polar axis).
- The widened clear list stands (every `_zeroPos*` write incl. `:SS`/`:SH` and the pending home reference, counter sets,
  steps and invert rows, `:XFR`, any AZ/ALT move, a Link boot): all change the geometry the model was fitted to.
- t06 (drawings and wiki page) stays in the m25 branch: the user's separate-branch request was for the wiki screenshot
  patch; milestone docs ship with their milestone (CLAUDE.md wiki rule).

## Where the implementation deviated

- `rawFromSky` iterates to 1e-5 deg (at most 20 rounds), not two: two rounds left up to 263" at d=84 with 30' terms.
  The functions are templates (float on the Drive, double on the Link).
- **Side mask.** The fit carries `sides` (bit 0 side +1 home, bit 1 side -1 flipped; a side counts with at least 2 used
  points). The Drive applies the terms only on a covered side and uses the identity on the other, because a one-side fit
  can be tens of arcminutes wrong on the other side (CH, NP and ID change sign there). `pm` carries `"sides"`.
- **No degenerate state.** Group A's two offsets are independent for any 3 distinct points; identical points collapse
  to "few". The phone has no "too close" text; `why` is few, worse or cap.
- **`:XPA<epoch>,<sides>#`** requires the mask (1..3); `0` is refused. `:XPG#` appends `sides`. `:XPC#` clears without
  changing the epoch.
- **Clear list as built.** A latitude clears only when the hemisphere changes (`configureHemisphere`); every date, time,
  UTC offset or longitude set clears (`setLST` always rewrites `_zeroPosRA`, not only while the home is pending); a park
  clears (its `setHome`).
- **`:XU#` field 18** is `pmEpoch` (dev already used 17).
- **Side rule at the ring end (Drive).** The side comes from the target, the raw position for that side; if it passes
  that side's limit (home side: the flip limits; flipped side: the RA ring end) the other side is used once, only if
  the raw position fits there. The ring guard checks the corrected steps.
- **Link wiring.** The Link owes `:XPC#` first (Off, Clear, a position change, Link boot) and pushes (six `:XPT`, then
  `:XPA`) only while the Drive is idle or tracking, from the solve task between jobs. A point is taken only with
  tracking at the read and no intervention since the start; `:XPR#` (raw) is read with `:GR`/`:GD`.
