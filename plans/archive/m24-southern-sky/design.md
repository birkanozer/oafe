# m24-southern-sky: design

Status: draft for the user, 2026-12-20. `plan.md` is the build plan. User rulings are marked (user); the orchestrator's
rulings of 2026-12-20 are marked (lead); this design's own calls are marked (ruling). Recon:
`.progress/20261219_1149_backlog-round/draft-m24-southern-sky.md` (facts with file:line, approach A).

## Intent

The automatic alignment's true-home stage (Go home, DEC 20° off the pole, solve, `:XHS`, Go home) and Set home from a
solve work at southern sites, as they do at northern ones. Today the Link skips the stage when the latitude is not
positive, the phone shows "skipped: northern sites only" and the Drive refuses `:XHS` in the south (result `5`). No one
can test this on a real southern mount yet, so a host simulation of the mount in both hemispheres proves the maths. The
milestone ships marked "southern sites untested on a real mount" (user).

## Goals

1. A host kinematic simulation (t01): a physical model of the OAE (polar axis toward the pole of the site's hemisphere,
   the same mechanical home, the Drive's motor senses) checked against the Drive's position model, its GoTo maths,
   its Sync, its RA limits and `homeFix`, in both hemispheres. It answers the questions below with a test, not with
   reading.
2. The Drive faults that the simulation proves on the alignment path are fixed, guarded `#if OAFE_STM32`. `homeFix`
   takes a home-side solve in the south (no `!in.north` refusal), and its test runs both hemispheres.
3. The Link runs the true-home stage at every site (the `lat > 0` guard goes), and the phone shows the stage's result in
   the south as in the north (the `agSouth` skip goes, in all five languages).
4. The polar loop gets a southern end-to-end case in its host test (the maths is already hemisphere-aware).
5. Wiki, architecture, `lx200-extensions`, bench-test and CHANGELOG say southern sites are supported and **untested on
   a real mount** (user). The beta release note says it too.

## Non-goals

- No fix for the other `Declination::FromSeconds` users: the stock 16x2 POI menu (`c722_menuPOI.hpp:86`) and the
  target-info query (`Mount::calculateStepperPositions`, `Mount.cpp:5122`, `MeadeCommandProcessor.cpp:599`). They are
  wrong in the south (opposite sign to the wire path) but not on the alignment path. They go into BACKLOG (lead).
- No compatibility gate for an older Drive: there are no field users, and the user updates both parts (lead). No
  "Drive too old" verdict and no `:GVP#` check (the draft's fact 6 and question 2 are dropped).
- No southern sky test on the bench rig: it cannot give one (Bench).
- No change to the northern behaviour of any rule. Every Drive change is a no-op when `inNorthernHemisphere` is true,
  and a test proves it.
- No new phone text beyond removing `agSouth` (the "untested" note lives in the release note, the wiki and CHANGELOG).

## Constraints and facts (from the code)

- **The native Drive env builds only `src/core`, `ports` and `adapters`** (`firmware/drive/platformio.ini:308-329`).
  `Mount::currentRA` (`Mount.cpp:1535`), `currentDEC` (`:1566`), `syncPosition` (`:1582`), `calculateRAandDECSteppers`
  (`:5139`), `checkRALimit` (`:5927`), `raStepMoveAllowed`'s `ends()` (`:2730-2755`) and `setHome` (`:4910`) live in
  `Mount.cpp`, which no host test builds. `test_home_fix.cpp` already mirrors `currentRA` by hand (`modelRa`) and
  feeds `core::calculateStepperPositions` (`core/CoordinateMath.cpp`, the GoTo flip) as Mount does.
- **The wire path's DEC convention** (`:Sd` -> `Declination::fromCelestialSeconds` -> `celestialToAxisSeconds`,
  `core/types/Declination.cpp:67`): south axis non-positive (dec -80 -> axis -10). `calculateRAandDECSteppers` negates
  it in the south (`Mount.cpp:5202`), so the DEC counter goes to +10: the home-side DEC counter is positive in both
  hemispheres. `currentDEC` reads +10 and formats as -80 (`axisToCelestialSeconds` takes `labs`). `:MXd` (the Link's
  DEC turn) moves the raw DEC counter with no hemisphere sign (`MeadeCommandProcessor.cpp:1337`,
  `moveStepperBy(DEC_STEPS, steps)`).
- **`configureHemisphere`** (`Mount.cpp:284`) inverts only the RA and TRK direction pins and zeroes the RA and TRK
  counters; DEC is never inverted. The equator counts south (`latitude > 0`, `Mount.cpp:1464`).
- **The home reference is LST + 6 h in both hemispheres** (OAE/OAM): `setHome` (`:4930`), `:1450`, `setHomeAxis`
  (`:4994`), `applyPendingHomeReference` (`:5045`), `homeFromSolve` (`:5062`), all inside `#if defined(OAM) ||
  defined(OAE)`. Upstream's southern fixes (`firmware/drive/CHANGELOG.md`: "Fixed all known issues related to running
  in the southern hemisphere", the Sync, the flip) are for the OAT, whose home faces the meridian (no +6 h) and is
  symmetric under a 180° turn; they say nothing about the OAM/OAE's +6 h. Hypothesis H1 below questions it.
- **`checkRALimit`** (`Mount.cpp:5940`) takes 12 h off when `inNorthernHemisphere ? degreePos < 0 : degreePos > 0`,
  while `currentRA` adds 12 h when `degreePos < 0` in both. On the southern home side (`degreePos > 0`) it compares the
  wrong RA. It runs every 5 s while idle (`:4533`) and stops tracking at the RA tracking limit.
- **The RA limits**: GoTo swaps left and right in the south (`RALimitL/R`, `Mount.cpp:5224`); the RA ring ends of a step
  move take `sign = inNorthernHemisphere ? 1 : -1` (`:2745`).
- **`core::homeFix`** (`core/HomeFix.cpp:32`) models the south with the `FromSeconds` axis (`90 + dec`, positive) and
  refuses the south outright (`!in.north`, `:51`). It is otherwise sign-free (`fabs` on both axes). Its test feeds the
  GoTo maths `-axis` in the south (`test_home_fix.cpp:173-208`), the `FromSeconds` convention, not the wire one.
- **Link:** `trueHome` (`firmware/link/src/hw/Solve.cpp:1036`) runs the DEC turn, solve and `:XHS` only when
  `j.req.lat > 0`. `turnDec` turns +20° (`cfg::kAlignDecTurnDeg`, `BridgeConfig.hpp:194`), "positive the way `:XHS`
  counts DEC": the same sign in both hemispheres if the wire convention holds. Result `5` becomes `homeside`
  (`core/Solve.cpp:264`); there is no `homesouth` anywhere (the BACKLOG t03 text is stale). Set home from a solve
  outside the alignment (`runSync(true)`, `hw/Solve.cpp:1118`) has no hemisphere rule of its own.
- **The Link's polar maths** is hemisphere-aware and host-tested at lat 41 and -33.9 (`core/Solve.cpp:346-364, 388,
  1436, 1462-1466, 1508`; `test_solve.cpp:855, 897, 1377, 1390, 1444`).
- **The phone** skips stage 5 when `S.site.lat < 0` (`app/solve.js:182-183`, key `agSouth` in five languages). The page
  says `< 0`, the Link `> 0`: they disagree at lat 0; with both rules gone, so is the disagreement.

## Design

### The simulation (t01)

A host test in `firmware/drive/unit_tests/test_core/test_south_sim.cpp`. It is a physical model, not sign bookkeeping
(a model that copies the firmware's conventions would pass whatever the mount does):

- **The mount**, as unit vectors in the local horizon frame: the polar axis points at the visible pole (north: azimuth
  0, altitude lat; south: azimuth 180, altitude |lat|). The base stays upright, so the mount body is the northern body
  turned 180° in azimuth and tilted to |lat|. The same mechanical home: the RA ring at its mark, the tube along the
  polar axis. The DEC axis at home lies where the body puts it (the same mechanical side in both hemispheres).
- **The motors:** RA counter steps turn the RA axis in the northern mechanical sense, reversed in the south
  (`configureHemisphere`'s pin inversion); TRK turns with RA; DEC counter steps turn the DEC axis in one fixed
  mechanical sense (never inverted). The user's Invert rows are at their defaults; the wiki tells a southern user
  nothing else (an assumption the test names).
- **The sky:** LST from a fixed clock; the pointing vector -> (HA, Dec) -> RA = LST - HA.
- **The firmware under test:** `core::calculateStepperPositions` (the real code) fed as `calculateRAandDECSteppers`
  feeds it; `core::homeFix` (the real code); and hand mirrors of `currentRA`, `currentDEC`, `syncPosition`,
  `checkRALimit`, the RA limit swap and the ring ends, each with its `Mount.cpp` line in a comment. A rule t02 changes
  is extracted to `core/` instead (below), so the test runs the real code.

Each hypothesis states that the code is right; "fails" always means a fix (or a stop and report). It checks, in both
hemispheres and on both sides of the flip:

- **H1, the home reference: LST + 6 h is right in the south.** Where does DEC counter + point at home: hour angle -6 h
  (RA = LST + 6 h, the code) or +6 h (RA = LST - 6 h)? Reading the mechanics: looking along the polar axis toward the
  pole, the body's right is east in the north and west in the south, so the same DEC turn faces the other way: H1
  likely fails. That follows from the model's mechanical assumption (the same DEC sense, the body turned 180°), not
  from evidence on a southern mount. If H1 fails, every southern
  position the Drive shows after Set home at the marks is 12 h off in RA until a Sync (a Sync takes a 12 h RA shift,
  so upstream users who sync would never see it). The true-home stage would then end in `Big` (result `4`) on a real
  mount, and a GoTo before any Sync could aim below the horizon.
- **H2, model round trip: right.** GoTo to (RA, Dec), then the model reads the same (RA, Dec), and the simulated tube points
  there; home side and flipped side; targets on both sides of the RA limits.
- **H3, the flip side: right.** After the flip (`moveRA ± 12`, `moveDEC` negated) the tube points at the target; the
  `RALimitL/R` swap puts the flip on the right physical side (the side where the RA ring end is near).
- **H4, the RA tracking limit: right.** `checkRALimit`'s delta in the south, home side and flipped: it must equal the
  simulated hours of RA travel toward the limit, as it does in the north.
- **H5, the RA ring ends: right.** `ends()`'s sign: a step move toward a physical ring end is refused at the same mechanical
  angle in both hemispheres.
- **H6, `homeFix`: right once the refusal goes.** With the south refusal gone and the wire convention: after the fix, a GoTo to the solve asks for
  the new counters (`GotoToTheSolveStaysPut`, both hemispheres), and the counters match the simulated true home.
- **H7, the Link's DEC turn: right.** `:MXd +20°` from home lands on the side `:XHS` takes (`axisDec > 0`) in both
  hemispheres, and the simulated tube is 20° off the pole.
- **H8, the northern no-op.** Every candidate fix leaves every northern result unchanged.

### Drive fixes (t02, from t01's findings; lead: the alignment path only)

The fix list is decided by t01's results. Candidates, each guarded `#if OAFE_STM32` and a no-op in the north:

| Finding | Fix |
|---|---|
| H1 fails (+6 h is wrong in the south), **after the user's yes** (open question 1) | One helper `core::homeRaOffsetHours(bool north)` (+6 north, -6 south, OAE/OAM only) used at all five `addHours(6)` / `+= 6.0f` sites; `HomeFixIn.zeroRaHours` follows. |
| H4 fails | `checkRALimit`'s branch made hemisphere-free (`degreePos < 0`, as `currentRA`), in a small `core/` helper the sim calls. |
| H5 fails | `ends()`'s sign fixed in the same helper file, tested in the sim. |
| H6 (always) | `homeFix`: the `!in.north` refusal goes, nothing else in the code (its `solvedAxis` is `fabs`-ed, so the wire convention negated, `90 + dec`, gives the same number); the test's GoTo feed takes the wire convention; the header comment and result `5` ("DEC on the side GoTos do not use") lose "or the southern hemisphere". |

- **Extraction (ruling):** a rule that t02 changes moves to `core/` (`core/MountModel.hpp/.cpp`, a few pure functions)
  so the sim runs the code Mount runs; rules that stay unchanged stay in `Mount.cpp` and are mirrored with their line.
- **Stop and report (ruling):** if t01 shows that `currentRA`'s +12 h rule or the GoTo flip itself is wrong in the
  south (H2 or H3 fails beyond the home reference), t02 does not rework them. The builder reports to the lead with the
  failing cases; the user decides (that is upstream's model, and a rework without hardware is the draft's approach B).
- **`FromSeconds` users** (target-info query, POI menu) stay as they are, listed in BACKLOG with t01's finding (lead).
- **If the user says no to the H1 fix:** the H1 cases stay `DISABLED_` with the finding, and the release note says the
  true-home stage will likely end with "the correction is over 5°" on a real southern mount until it is fixed.
- **Link parity of the conditional fixes:** the Link and the page mirror the Drive's RA signs (`core/Solve.cpp:346-364`
  `raAxisHours`/`polarTurnFits`, `latDeg >= 0`; `app/axes.js:37-39`; `app/adjust.js:160`). A change to the home
  reference, `ends()` or `checkRALimit` is followed there in the same milestone (plan t07), and m27 reuses
  `polarTurnFits`. Pre-existing: the Link counts the equator north (`latDeg >= 0`), the Drive south (`latitude > 0`);
  t07 aligns the Link to the Drive.

### Link (t03)

- `trueHome` (`hw/Solve.cpp:1036`): the `lat > 0` guard goes; the stage runs at every site. The function comment
  loses "A southern site (:XHS refuses it) only goes home".
- **A refused `:XHS` (ruling):** unchanged and the same in both hemispheres: the run ends where it is (DEC 20° off the
  pole, tracking) with the verdict shown, and the user goes home from Adjust. It is a safe resting place (inside the
  limits, tracking), and a southern-only "go home anyway" would be a branch nobody can test. The user may overrule
  (Open questions).
- `turnDec`'s sign stays (H7 proves it). `runSync(true)` needs no change; a host test checks the verdict mapping of a
  southern `:XHC` reply as for a northern one.
- Phone: `app/solve.js` drops the `south` branch (stage 5 shows the shift as in the north); `agSouth` is removed from
  all five `app/lang/*.js` (`check_app_text.py`).

### Polar loop (t04)

Review only, plus a new host test built from the core functions (the loop itself, `autoLoop`, is in `hw/` and has no
host test): a typed southern site (lat -33.9), a
mount error, the loop's ALT/AZ commands (`:MAL`/`:MAZ` signs) shrinking the error round after round in the simulated
sense. What the host cannot settle (the ALT/AZ motor sense on a real southern rig) is a bench item for a southern tester.

## Parity (CLAUDE.md)

`:XHS`/`:XHC` result `5` changes meaning (no longer "or the southern hemisphere"): the Link's `homeside` text already
says only "DEC was turned the other way"; it stays. The Link guard and the Drive refusal go in the same change. The
LCD needs nothing: it starts the alignment, the Link runs it.

## Safety

- **Limits:** the RA ring ends, the RA tracking limit and the DEC limits are part of t01 (H4, H5). A southern
  `checkRALimit` that compares the wrong RA is a tracking-into-the-ring-end risk: fixed if t01 confirms it. The AZ/ALT
  windows count mechanically from home and are hemisphere-free.
- **Meridian flip in the south:** H3 checks the flip lands on the side away from the near ring end. No change to the flip
  rule unless the stop-and-report path says so.
- **H1 is a safety finding if it fails:** before a Sync, a southern GoTo would aim 12 h off in RA, possibly below the
  horizon. m27's zenith GoTo (`core/Zenith`, RA = LST) would aim at the horizon's far side in the south. The fix
  removes that; until it ships, southern use stays as today (skipped stage).
- **STOP** is untouched: the stage's gates (`alignGate`, the run lease) are the same at every site.
- **Untested label:** the beta note, the wiki (Onboarding, Camera-and-Imaging) and CHANGELOG say "southern sites:
  untested on a real mount; please report" (user).

## Tests

- **Drive native (`pio test -e native` in `firmware/drive`):** `test_south_sim.cpp` (H1-H8); `test_home_fix.cpp`:
  `RefusedOnTheOtherSideAndInTheSouth` becomes `RefusedOnTheOtherSide` (both hemispheres, `axisDec < 0` only), the
  southern home side is `Done`, `GotoToTheSolveStaysPut` loops over both hemispheres with the wire convention; any new
  `core/MountModel` helper gets its own cases, northern values pinned.
- **Link native (`pio test -e native` in `firmware/link`):** `homeFixVerdict` on a southern reply; the polar loop's
  southern case (t04). `trueHome` lives in `hw/` (not host-built): its guard removal is checked by review and the bench.
- **Build:** `tools/build_boards.sh` (every Drive env, the guards), the Link env, `bash tools/gate.sh`.
- **Phone:** `check_app_text.py` after `agSouth` goes; a browser check of stage 5 with a southern site on
  `tools/wiki_shots/serve.py`.

## Docs

`docs/wiki/Onboarding.md:121`, `docs/wiki/Camera-and-Imaging.md:397` (no "Northern sites only"; the untested note),
`docs/architecture.md:218-229` (Set home from solve: south supported, the home reference if H1), `docs/lx200-extensions.md:484`
(result `5`), `docs/bench-test.md` (a southern block, below), `CHANGELOG.md`, BACKLOG (m24 tasks rewritten; the
`FromSeconds` follow-up), `HomeFix.hpp`'s comment. Screens: no LCD screen changes; the phone's Align stage text changes
only in the south, so no wiki screenshot is re-rendered (ruling).

## Order and estimate

- **Order:** m24 before m25 (lead): the pointing model would otherwise inherit an unchecked southern GoTo. m24 also
  before m27 ships its zenith GoTo south of the equator, or m27 is marked untested there (H1).
- **Shared files:** `firmware/link/src/hw/Solve.cpp` with m21 (a read-only last-fix accessor), m27 (job kind `Zenith`)
  and m23 t02 (re-centre the Moon). m24's Link change there is a few lines in `trueHome`: whoever lands second merges
  `dev` before its gate. `app/lang/*.js` with m21, m22, m23 (m24 only deletes one key). No other milestone in this
  round changes the Drive (m21, m22, m27 say "No Drive change"), so the Drive side has no overlap.
- **Estimate (elapsed, agent work):** t01 simulation ~1 h; t02 Drive fixes ~0.5-1 h (after t01; H1 after the user's
  answer) with t07's Link parity ~0.3 h beside it; t03 Link and page ~0.5 h and t04 polar case ~0.5 h, both in parallel
  with t01; t05 docs ~0.3 h; review and one fix round ~0.5 h.
  **About 2.5-3 h elapsed, plus ~1 h gate and release.** The stop-and-report path adds a user decision, not hours here.

## Bench (separately, with the user's go to flash)

A typed southern site on the northern bench rig checks the sequence and the Drive's replies, never the sky:

- **What changes when the site is typed:** `setLatitude` runs `configureHemisphere`: it zeroes the RA and TRK counters
  where the mount stands and reverses RA and tracking. Typing the northern site back does it again. So: Go home before
  each site change, Set home at the marks after each, and do not trust the tracking direction (it turns backwards
  against the real sky; keep runs short, a hand on STOP).
- **Both must hold the typed site:** the Link reads the phone's site for the run, the Drive its stored one. Set it on
  the phone and check the Drive shows it (LCD or `:Gt#`).
- **What can be checked:** the stage is no longer skipped; Go home; the DEC turn moves the DEC counter + by 20° (`:XU#`,
  the LCD's DEC Pos); `:XHC` at home side by hand (USB console or LX200) with a position the Drive's own model shows
  (`:GR#`/`:GD#`) plus a small offset, after the DEC turn (at home it answers `3`, the pole), answers `1` with the
  shift; the same with the DEC counter below home answers `5`; a real solve on the northern sky answers `4` (expected:
  the sky does not match a southern model, a correction of ~140° in DEC) and the run
  ends 20° off the pole with that verdict; STOP mid-stage from the phone and the LCD; the RA pad turns the other way
  (wiki); after typing the northern site back and Set home, a normal northern alignment still passes (no-op check).
- **What cannot be checked:** H1 on real hardware, the flip side against the sky, the RA tracking limit against the
  ring, the ALT/AZ motor sense of the polar loop in the south, the solve 20° off the south celestial pole. These wait
  for a southern tester (BACKLOG item with a short checklist).

## Rulings

1. (user) Approach A: build now with host tests (the simulation) and a typed southern site; ship marked "southern sites
   untested on a real mount" in the beta note, the wiki and CHANGELOG.
2. (lead) Drive fixes cover the alignment path only (`homeFix` and what the simulation proves wrong); the POI menu and
   the other `FromSeconds` users go into BACKLOG.
3. (lead) No compatibility gate for an older Drive (no field users; both parts are updated together).
4. (lead) m24 before m25. The Drive/Link parity rule applies.
5. (ruling) The simulation is a physical vector model; rules t02 changes are extracted to `core/`, unchanged ones are
   mirrored with their line.
6. (ruling) If `currentRA`'s +12 h rule or the GoTo flip itself is wrong in the south, stop and report; no rework of
   upstream's model in this milestone.
7. (ruling) A refused `:XHS` ends the run where it is in both hemispheres, as today in the north.
8. (ruling) The "untested" note is not phone text: no new keys.

## Open questions for the user

1. **If H1 fails** (the home reference must be LST - 6 h in the south), may t02 fix it in this milestone? The result
   follows from the simulation's mechanical assumption (the same DEC sense, the body turned 180°), not from a southern
   mount. The fix changes every southern position the Drive shows after Set home, not only the alignment (recommended:
   yes; one helper at five sites; without it the stage likely ends with "over 5°" on a real southern mount).
2. **A refused `:XHS` at a southern site:** end 20° off the pole as in the north (recommended, ruling 7), or go home
   first at every site?

## Left to the builder

- The vector maths' layout in the sim, the clock and site values, tolerances (state them in the test).
- Whether the `core/MountModel` helpers are one file or sit in `CoordinateMath` (the smaller diff wins).
- The exact BACKLOG wording of the `FromSeconds` follow-up and the southern tester's checklist.

## Rulings on the draft's open questions (main loop, 2026-12-20)

- If t01 shows the RA home reference (LST + 6 h) is wrong in the south, m24 fixes it in t02: southern GoTos and the
  true-home stage cannot work without it, and the user approved southern support (A).
- After a refused `:XHS` at a southern site the run stops as in the north (no extra go-home).

## Where the implementation deviated (t05, 2026-12-20)

- The simulation (t01) failed H1, H3, H4, H5 and H6, so the amendment widened "alignment path only": the home reference
  (LST - 6 h in the south), the flip window (the `RALimitL/R` swap goes), `checkRALimit` and `ends()` are fixed for
  every southern GoTo and step move, not only the alignment. `FromSeconds`, `calculateStepperPositions` and the POI
  menu stay (BACKLOG).
- Each changed rule is a small helper in `core/CoordinateMath.hpp`, not a new file: `homeRaOffsetHours`, `raLimitHourPos`,
  `raRingEnds` and `raLimitWindow` (the last added so the simulation's H3 pins call the real rule). Open question 1 was
  answered yes (fixed in t02).
- Extra to the plan: `configureHemisphere` shifts `_zeroPosRA` by the 12 h difference when the hemisphere changes after a
  located home. It has no host test (`Mount.cpp` is not host-built); on the southern tester's list.
- Link (t07): `raAxisHours` and `polarTurnFits` lost their hemisphere sign (`latDeg` stays in the signature); the polar
  axis and error use `latDeg > 0`, as the Drive's equator rule. No app change was needed.
- U1 (a GoTo flip after long tracking may drive RA past the ring end, both hemispheres) is a separate patch; E1 is
  in BACKLOG.
