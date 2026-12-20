# m24 southern sky: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** the automatic alignment's true-home stage and Set home from a solve work at southern sites, proven by a host
simulation of the mount in both hemispheres, shipped marked "southern sites untested on a real mount".

**Architecture:** a Drive host test (`test_south_sim.cpp`) models the OAE physically (unit vectors, the pole of the
site's hemisphere, the Drive's motor senses) and checks the Drive's position model, GoTo flip, Sync, RA limits and
`homeFix` against it. The Drive fixes only what it proves wrong on the alignment path (`homeFix`'s south refusal always;
the home reference, `checkRALimit`, the ring ends if the sim says so), guarded `#if OAFE_STM32`. The Link drops its
`lat > 0` guard and the phone its southern skip.

**Tech Stack:** Drive (OAT fork, C++17, GoogleTest `pio test -e native` in `firmware/drive`, clang-format v12), Link
(C++17, GoogleTest in `firmware/link/test/test_core`), phone page `app/` (five languages).

**Spec:** `plans/m24-southern-sky/design.md` (Rulings 1-8; open questions 1-2 for the user).

Branch `feature/m24-southern-sky` off `dev`, worktree `.claude/worktrees/m24-southern-sky`. One commit per task.

- Sizes: S ≈ 1 h, M ≈ 1.5-2 h of agent work. Elapsed: (t01 ∥ t03 ∥ t04) ~1 h; t02 ~0.5-1 h, t07 ~0.3 h if needed;
  t05 ~0.3 h; review and one fix round ~0.5 h. **About 2.5-3 h elapsed, plus ~1 h gate and release.** Bench (t06) about 1 h with the user.
- Order: (t01 ∥ t03 ∥ t04) → t02 (needs t01's findings; its H1 step needs the user's answer to the design's open
  question 1) → t07 (only if t02 changed the home reference, `ends()` or `checkRALimit`) → t05 → review → gate, squash
  to `dev`, beta tag and release.
- H wording: each H1-H8 states the code is right; "fails" always means fix (or stop and report).
- Single owners: `firmware/drive/src/Mount.cpp`, `src/core/HomeFix.*`, `unit_tests/test_core/test_home_fix.cpp`: t02
  only (t01 adds a new test file and touches no source). `firmware/link/src/hw/Solve.cpp`, `app/solve.js`,
  `app/lang/*.js`: t03 only. `firmware/link/src/core/Solve.cpp`, `app/axes.js`, `app/adjust.js`: t07 only (t04 only
  reports). `docs/`, `CHANGELOG.md`, BACKLOG: t05 only.
- **Against m21/m23/m27:** they touch `firmware/link/src/hw/Solve.cpp` (m21 a read-only accessor, m27 job kind
  `Zenith`, m23 t02 the Moon re-centre) and `app/lang/*.js`; m24 changes a few lines of `trueHome` and deletes one key.
  Whoever lands second merges `dev` before its gate. None of them changes the Drive.
- **Stop and report:** if t01 shows `currentRA`'s +12 h rule or the GoTo flip itself wrong in the south (H2/H3 beyond
  the home reference), t02 stops after the `homeFix` part and reports the failing cases to the lead (design ruling 6).

## Global Constraints

- Read `CLAUDE.md`, `firmware/drive/CLAUDE.md` and `firmware/link/CLAUDE.md` first. Never flash; never modify `.venv`.
  No personal details in tracked files (bench sites are a neutral typed latitude such as -33.9, never a real home).
- Drive changes are guarded `#if OAFE_STM32`, small, clang-format v12, and a no-op when `inNorthernHemisphere` is true;
  a test pins the northern values before and after.
- Drive fixes cover the alignment path only. `Declination::FromSeconds`, `Mount::calculateStepperPositions` and the POI
  menu stay as they are (BACKLOG, t05).
- No compatibility gate for an older Drive, no `:GVP#` check, no "Drive too old" verdict.
- Parity: the Drive's `:XHS` south refusal and the Link's `lat > 0` guard go in this same milestone.
- STOP and the run's gates (`alignGate`, the lease) are unchanged.
- Text keys in all five `app/lang/*.js` (`tools/check_app_text.py`); m24 only deletes `agSouth`.

## Review Focus

1. The simulation is physical: the pointing comes from rotations of unit vectors, never from the firmware's own
   formulas; each mirrored Mount rule cites its `Mount.cpp` line; the mechanical assumptions (body turned 180° in
   azimuth, DEC never inverted, RA/TRK inverted, Invert rows at default) are written in the test's head comment.
2. Northern no-op: every changed rule gives the same northern numbers as before (pinned cases in t01/t02).
3. `homeFix` south: `Done` on the home side, `Side` below home, `Pole`/`Far`/`Big`/`Idle` as in the north; a GoTo to the
   solve after the fix asks for the new counters in both hemispheres; the counters match the simulated true home.
4. If H1 was fixed: all five home-reference sites (`Mount.cpp` 1450, 4930, 4994, 5045, 5062) use the one helper, and
   `HomeFixIn.zeroRaHours` agrees with `setHome`'s.
5. If `checkRALimit` was fixed: in the south its delta equals the simulated RA travel toward the limit on both sides,
   and tracking stops at the limit (sim), not 12 h early or never.
6. The Link stage runs at lat -33.9, 0 and 41 alike; a refused `:XHS` ends the run where it is (unchanged), and the page
   no longer shows "skipped" for any latitude.
7. Parity: every Drive sign t02 changed (home reference, ring ends, `checkRALimit`) has its Link and page mirror changed
   in t07 (`raAxisHours`, `polarTurnFits`, `app/axes.js`, `app/adjust.js`), and the Link counts the equator as the
   Drive does (south).

---

### t01 The simulation (M, opus/high; parallel with t03, t04)

**Files:** create `firmware/drive/unit_tests/test_core/test_south_sim.cpp`. No source change.

**Consumes:** `core::calculateStepperPositions` / `SlewGeometry` (`src/core/CoordinateMath.hpp`), `core::homeFix`
(`src/core/HomeFix.hpp`), `core::Declination::celestialToAxisSeconds` / `axisToCelestialSeconds`
(`src/core/types/Declination.hpp`); hand mirrors of `Mount::currentRA` (`Mount.cpp:1535`), `currentDEC` (`:1566`),
`syncPosition` (`:1582`), `calculateRAandDECSteppers`' feed (`:5139-5268`, the south negation at `:5202`, the limit swap
at `:5224`), `checkRALimit` (`:5927`), `raStepMoveAllowed`'s `ends()` (`:2745`), `setHome`'s reference (`:4930`).

**Produces (for t02):** a findings block in the test's head comment and in the task's report: H1-H8 each "holds" or
"fails" with the failing case. Tests for a fault t02 will fix are written now and marked `DISABLED_` with the
finding, so t02 enables them (the gate stays green between commits).

- [ ] Step 1: the model. A mount struct: site latitude, LST; polar axis vector (az 0 / 180, alt |lat|); the body frame
  from it (base upright); RA angle from the RA counter (northern sense, reversed in the south: the pin inversion), plus
  TRK; DEC angle from the DEC counter (one fixed sense). Pointing vector -> (HA, Dec) -> RA = LST - HA. Fix the DEC
  axis direction at home by the northern case: north, home, DEC counter + must face RA = LST + 6 h, as the code
  assumes and the northern bench confirms (the test says so).
- [ ] Step 2: H1. South, home, DEC counter +20°: the simulated RA against `currentRA`'s mirror. Report the difference
  (0 h or 12 h).
- [ ] Step 3: H2 and H3. For a grid of targets (Dec -10..-85 south, +10..+85 north; HA both sides, across both RA
  limits): the GoTo feed -> `core::calculateStepperPositions` -> counters -> simulated pointing equals the target
  (within 0.01°), and the model's mirror reads the target back; the flip lands on the side away from the near ring end.
  Run once with the code's home reference and, if H1 failed, once with the corrected one.
- [ ] Step 4: H4 and H5. Tracking from a home-side and a flipped target: `checkRALimit`'s mirror delta against the
  simulated RA travel; `ends()` against a fixed mechanical ring angle in both hemispheres.
- [ ] Step 5: H6 and H7. From the simulated true home off by (1.5°, 2°): Go home, `:MXd +20°` (counter +), a "solve"
  = the simulated pointing, `core::homeFix` with the wire convention (expect `Side` today in the south: the finding);
  the side `:MXd +20°` lands on is `axisDec > 0` in both hemispheres.
- [ ] Step 6: H8. Pin the northern numbers of every case (they must not change in t02).
- [ ] `pio test -e native` in `firmware/drive` passes (faults as `DISABLED_` tests); commit
  `test(drive): host simulation of the mount in both hemispheres`.

### t02 Drive fixes from t01 (M, opus/high; after t01)

**Files:** `firmware/drive/src/core/HomeFix.hpp/.cpp`, `firmware/drive/unit_tests/test_core/test_home_fix.cpp`,
`test_south_sim.cpp` (enable the `DISABLED_` tests); if H1/H4/H5 failed: create `src/core/MountModel.hpp/.cpp` (or add to
`CoordinateMath`, the smaller diff), `src/Mount.cpp` (guarded call sites).

**Interfaces (only those t01's findings call for):**
- `float core::homeRaOffsetHours(bool north)`: `north ? 6.0f : -6.0f` (OAE/OAM; used at `Mount.cpp` 1450, 4930, 4994,
  5045, 5062 inside the existing `#if defined(OAM) || defined(OAE)`, and the call sites guarded `#if OAFE_STM32`).
- `float core::raLimitHourPos(float hourPos, float degreePos)`: `checkRALimit`'s 12 h step, hemisphere-free.
- `ends()`' sign: one expression in Mount or a helper beside the two above.
- `homeFix`: same signature; only the `!in.north` term goes from the `Side` test (its `solvedAxis` is `fabs`-ed, so the
  wire convention negated, `90 + dec`, is the same number). The sign change is in the test's GoTo feed.

- [ ] Step 1 (always): `homeFix` south. Tests first in `test_home_fix.cpp`: `RefusedOnTheOtherSideAndInTheSouth` ->
  `RefusedOnTheOtherSide` (both hemispheres, `dec < 0` only); `SouthHomeSideIsTaken`; `GotoToTheSolveStaysPut` over both
  hemispheres with the wire convention (`g.moveDEC = north ? axis : -axis` where the south axis is non-positive);
  `RefusedNearThePole` south. Then the code; `HomeFix.hpp`'s comment and `Side`'s enum comment lose the south.
- [ ] Step 2 (H1 failed **and the user said yes** to the design's open question 1; ask through the lead and wait): the
  helper, its five call sites, `homeFromSolve`'s `zeroRaHours`; enable the sim's H1/H2/H6 cases; northern pins
  unchanged. If the user says no: the H1 cases stay `DISABLED_` with the finding, and t05's release note says the
  stage will likely end with "the correction is over 5°" on a real southern mount.
- [ ] Step 3 (H4 / H5 failed): the helper(s) and Mount's calls; enable the sim cases.
- [ ] Stop and report instead of changing `currentRA`'s +12 h rule or the flip (design ruling 6).
- [ ] `pio test -e native` (Drive) and `bash tools/build_boards.sh` pass; clang-format v12 on the touched files; commit
  `fix(drive): set home from a solve and the alignment path at southern sites`.

### t03 Link and phone (S, sonnet/high; parallel with t01, t04)

**Files:** `firmware/link/src/hw/Solve.cpp` (`trueHome` and its comment, the `runSync` comment if it names the south),
`firmware/link/test/test_core/test_solve.cpp` (a southern `homeFixVerdict` case), `app/solve.js`, `app/lang/*.js` (five:
delete `agSouth`).

- [ ] Remove `if (j.req.lat > 0)` in `trueHome` (the block always runs); the comment says the stage runs at every site
  and a refused `:XHS` ends the run where it is (unchanged).
- [ ] Test: `homeFixVerdict` maps the replies `1,…`, `5,…`, `4,…` the same whatever the site (no site input exists; the
  case documents it). `lxBuildHomeFix` with a southern Dec (-70°) builds the right `:XHS` text.
- [ ] `app/solve.js:182-183`: drop `south`; stage 5 shows `agShift` or the stage state as in the north. Delete `agSouth`
  from the five language files.
- [ ] Link native tests, `pio run -e esp32s3cam` (background, slow), `check_app_text.py`, `test_app_bundle.py` pass;
  browser check on `tools/wiki_shots/serve.py` with a southern site: stage 5 not "skipped". Commit
  `feat(link,app): the alignment's true-home stage at southern sites`.

### t04 Polar loop southern case (S, sonnet/high; parallel with t01, t03)

**Files:** `firmware/link/test/test_core/test_solve.cpp` only, unless a fault appears (then report it; a fix goes in
`core/Solve.cpp` in t07 with the lead's go). There is no polar loop host test today (`autoLoop` is in `hw/`): this is a
new test built from the core functions.

- [ ] Review `raAxisHours`, `polarTurnFits`, `polarAxis`, `polarError`, `polarErrorRefracted`, `lxBuildMaz` and the
  `:MAL` sign for lat < 0 (`core/Solve.cpp:346-364, 388, 1436, 1462-1466, 1508`).
- [ ] One loop case at lat -33.9 (and the same at 41): a known ALT/AZ error, the two solves the RA turn gives, the
  computed `:MAL`/`:MAZ`, applied to the simulated axis, round after round: the error shrinks below 3'. Name in the test
  what only a southern rig can confirm (the motor sense).
- [ ] Link native tests pass; commit `test(link): polar loop at a southern site`.

### t07 Link parity of the conditional Drive fixes (S, sonnet/high; after t02, only if it changed a sign)

**Files:** `firmware/link/src/core/Solve.cpp` (`raAxisHours`, `polarTurnFits`, `:346-364`), `firmware/link/test/test_core/
test_solve.cpp` (`PolarLimit` cases), `app/axes.js:37-39`, `app/adjust.js:160`.

- [ ] `grep -rn` `firmware/link/src` and `app/` for mirrors of the +6 h home reference, the +12 h rule, the RA ring-end
  and limit signs, and `lat`/`latDeg` sign tests; list each with its line in the commit message.
- [ ] Follow every sign t02 changed; tests first (`PolarLimit`, `AxisHoursAsTheFirmwareCountsThem` at a southern
  site). Align `latDeg >= 0` to the Drive's equator rule (`> 0` is north). m27 reuses `polarTurnFits`: note it for m27.
- [ ] Link native tests and `test_app_bundle.py` pass; commit `fix(link,app): follow the Drive's southern RA signs`.

### t05 Docs and BACKLOG (S, sonnet/medium; after t02, t03, t07)

**Files:** `docs/wiki/Onboarding.md` (:121 "(northern sites)" goes), `docs/wiki/Camera-and-Imaging.md` (:397 "Northern
sites only" -> the untested note), `docs/architecture.md` (:218-229, and the home reference if H1 was fixed),
`docs/lx200-extensions.md` (:484 result `5`), `docs/bench-test.md` (the southern block of t06), `CHANGELOG.md`
("southern sites: untested on a real mount; please report"), BACKLOG (m24 tasks to this plan; a follow-up for the
`FromSeconds` users with t01's finding; a southern tester's checklist: the design's "cannot be checked" list).

- [ ] Edit; no screenshots change (no LCD screen, phone text only in the south). Commit `docs: southern sites`.

### After t05

One final review (opus/high) against the Review Focus, one fix round, `bash tools/gate.sh`, squash to `dev`, beta tag
and release with the note "Southern sites: the automatic alignment's true-home stage now runs there; untested on a real
mount" (release per milestone).

### t06 Bench (with the user's go to flash; typed southern site on the northern rig)

- [ ] Go home; type the southern site (-33.9) on the phone; check the Drive holds it (LCD or `:Gt#`); Set home at the
  marks. Hand on STOP: tracking turns backwards against the real sky.
- [ ] Start the alignment's true-home stage (or the whole run, expecting the polar loop to be meaningless): not skipped;
  Go home; DEC counter +20° (`:XU#`, LCD DEC Pos); the real solve gives `4` (expected: ~140° in DEC against a southern
  model), the run ends 20° off the pole with that verdict.
- [ ] By hand (USB console or LX200), tracking on, after the DEC turn (at home `:XHC` answers `3`, the pole): `:XHC`
  with `:GR#`/`:GD#`'s position plus ~1° answers `1,…`; with the DEC counter 20° below home it answers `5`.
- [ ] STOP mid-stage from the phone and from the LCD.
- [ ] Go home, type the northern site back, Set home at the marks; one northern alignment passes as before.
- [ ] Not checkable here (BACKLOG, southern tester): H1 on hardware, the flip against the sky, the RA tracking limit at
  the ring, the polar loop's motor sense, a solve near the south celestial pole.

## Amendment after t01 (main loop, 2026-12-20)

t01 findings (`test_south_sim.cpp` head comment): H1 fails (southern home faces LST - 6 h), H2 holds with the corrected
reference, H3 fails (the `RALimitL/R` swap at `Mount.cpp:5224` keeps the northern window in the mount's own frame, so a
southern GoTo can leave ~0 h of tracking before the ring end), H4 fails (`checkRALimit`'s southern branch, 12 h off),
H5 fails while tracking (`ends()`'s southern sign), H6 fails only by `!in.north`, H7 holds.

Rulings:
- **H3 is fixed in t02**, not stopped on. Ruling 6 guarded against the +12 h rule or the flip itself being wrong; t01
  shows both right (H2) and the fault in the limit-window swap, the same counter bookkeeping as H4/H5. A throwaway run
  with the three rules hemisphere-free passed H3-H5 with the northern pins unchanged. This changes every southern GoTo's
  flip choice and tracking room, not only the alignment path (design ruling "alignment path only" widens to these three
  rules; `FromSeconds`, `calculateStepperPositions` and the POI menu still stay).
- t02 scope: H6, H1 (home reference helper), H4, H5 and the `:5224` swap. Each changed rule becomes a small `core/`
  helper that `Mount.cpp` calls (guarded `#if OAFE_STM32`) and the sim's H8 pins point at the helpers, so the northern
  no-op is proven on the real code. The northern branch stays textually as it is where a south-only branch does the job.
- clang-format v12 is not installed here and CI does not check it: format the touched lines by hand to
  `firmware/drive/.clang-format`.
- Out of m24: U1 (a GoTo flip after long tracking may drive RA past the ring end, both hemispheres; verified
  separately, its own fix) and E1 (`:Me` / RA + direction in the south, from reading only: southern tester list).
- t07 is now certain: it mirrors the home reference, the limit window and the ring-end signs on the Link and page
  (`raAxisHours`, `polarTurnFits`, `app/axes.js`, `app/adjust.js`) and the equator rule (`latDeg >= 0` -> `> 0`, t04).
- Review Focus adds: 8. The `:5224` window in the south: after a southern GoTo on either side the tracking room before
  the ring end equals the north's for the mirrored target (sim), and the flip lands away from the near end.
