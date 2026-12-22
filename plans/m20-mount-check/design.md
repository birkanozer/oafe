# m20-mount-check: design

Status: approved to build 2026-12-22 (the user asked for the code before the belt hand test). Tasks and contracts: `plan.md`.

## Amendments 2026-12-22 (they win over the text below)

1. **The hand test is still open.** t01 showed that `SG_RESULT` is valid in stealthChop and repeats (SD 0.6 % RA, 1.1 % DEC at
   60 full steps/s), not that a belt notch is visible. So every limit is provisional and lives in one header, the page
   and the LCD show the measured percent next to the verdict, texts say "experimental", and the **automatic check after Align
   is off by default**. If the hand test fails, the feature is taken out or stays a plain load graph.
2. **Load mean = full steps 24-224 of a leg** (bins 3-27), not bins 7-31: the last bins hold the ramp-down. About 8-12 reads
   per bin at 60 full steps/s.
3. One speed only (60 full steps/s): the reading rises with speed, so a baseline holds for one speed.
4. Provisional limits: 20 % high/low, 25 % balance, near stall below 10 counts (means were about 120 RA, 70 DEC).
5. Open questions: 1 (a) the user sets the balance pose; 2 `dev` (the chain is merged); 3 (a) short check only; 4 does not apply.
6. LCD-started check = an LCD move (m15's gate). DEC warms up by about 3 % over 20 runs: far below the limits, not corrected.

## Intent

A belt that is too loose skips teeth; one that is too tight, or a binding gear, makes the motor skip steps. Both show
up only as bad pointing or guiding, long after the cause. Motus measures the load on the RA and DEC motors itself
(TMC2209 StallGuard4); the user sets up the rig against it once, a good run becomes the rig's expected load
(baseline), and from then on the mount says when a re-adjustment is needed (user 2026-12-20).

## Goals

1. **First setup (manual):** run the check, see a load profile per axis and direction and a suggestion (belt
   tighter/looser, binding spot, balance), adjust, re-run; a good run is saved as the baseline.
2. **Every night (automatic):** right after a successful automatic alignment (Adjust > Align), a ~20 s check (both axes
   back and forth, the baseline's speed and angle) compares actual against expected load.
3. **Any time (manual):** from the phone and Motus LCD (Settings > Drivers); the LCD judges without Iris.
4. **During imaging:** RA corrections repeating with a period, or DEC backlash growing, suggest running the check.
   Tension = load combined with the DEC backlash Iris measures: low load alone is not "loose".

## Non-goals

- No GoTo-time reading (user: spreadCycle above `TMC_TPWMTHRS`); no AZ, ALT or focus; no CoolStep or current change.
- No RA backlash measurement (Ruling 6), no balance verdict at home, no check over a whole worm or pulley turn (Q3).

## Constraints and facts (from the code)

- **Driver check** (`core/DriverCheck.hpp/.cpp`, `Mount.cpp:2524-2700`): a sequencer behind a port (`DriverPort`:
  register reads, `setTestChopper`, `startMove`, `moving`, `testSteps`), one UART transaction per `loop()` pass
  (`Mount.cpp:4421`), the chopper restored once the axis stands still, the back leg returning to the out leg's start
  (`startMove`, `:2669-2690`), cancelled by any STOP (`_drvStop`, `:3742-3746`) or foreign motion, tracking included
  (`driverCheckLoop`, `:2577-2607`). It forces spreadCycle at 50 full steps/s, the opposite of what StallGuard needs.
  LCD start only (`UiMountAdapter.cpp:256`), result over `:XCD<id>#`; `:XU#` state `3` while it runs.
- **Driver setup** (`Mount.cpp:598-622`, `:705-729`): `semin(0)` (CoolStep off: `CS_ACTUAL` stays at IRUN, so
  `SG_RESULT()` is the only load reading), `TCOOLTHRS(0xFFFFF)`, `TPWMTHRS(1500)`, stealthChop by default
  (`Configuration_adv.hpp:74-81`); the Chop row can select spreadCycle.
- **TSTEP:** 12 MHz clocks per 1/256 microstep, so `TPWMTHRS 1500` = **31.25 full steps/s** in any microstep mode
  (0.28 deg/s RA, 0.25 deg/s DEC). At that ceiling four ~20 s legs would cover only ~1.3 deg each.
- **Gearing (stock OAE, `oae_mechanics.hpp`, `Configuration.hpp:142`):** RA 1.8 deg motor x 9 (two pulley stages) x
  704.97 mm / (16T x 2 mm) = 110.15 full steps/deg; a motor turn = 1.82 deg = **7.24 min** at sidereal, the output
  pulley 16.3 deg = 65 min; the split of the 9 is not in the firmware. DEC 1.8 deg x 50:1 worm x 4.5 = 125 full
  steps/deg; motor turn 1.6 deg, worm turn 7.2 deg. Gravity reaches the motor reduced ~198:1 (RA) and 225:1 (DEC,
  through a self-locking worm).
- **UART:** single-wire SoftwareSerial per driver, 19200 baud (`pins_MKS_ROBIN_E3.hpp:9`, `Mount.cpp:576`, `:683`):
  ~7 ms per register read, ~130 reads/s at most.
- **Tracking around a step move** (`Mount.cpp:5365-5382`, `:4607-4619`): an RA `moveStepperBy` while tracking stops the
  TRK stepper, notes `_trackerStoppedAt`, and on arrival catches up the missed sidereal steps (blocking) and resumes
  tracking; a STOP drops the catch-up (`:2462`).
- **Gravity at home:** the shaft (DEC axis) lies in the meridian plane, the tube points at the pole: an imbalance pulls
  about the east-west axis, which neither RA nor DEC carries. Balance needs the pose (shaft and tube horizontal).
- **DEC backlash** (`core/Guide.hpp:37-43`): `GuideCal.backlashMs` in guide-pulse ms at 0.5x sidereal (~7.5"/s), from
  each calibration's long first South (up to ~10 s), one per camera position with its UTC (`GDE2`), overwritten by the
  next calibration; calibrations are not nightly. There is no RA backlash and no solve-based figure anywhere.
- **Guiding data:** 60 samples (`kGuideHistory`), too short for 7.24 min; no guide log on the card. The DEC drift fit
  rebuilds the uncorrected offset and cuts at dithers and nudges (`DriftFit::cut`).
- **Alignment end:** `runPolar` (`hw/Solve.cpp:945-971`): `Kind::Align` = `autoLoop`, then `trueHome` (`:900-943`),
  ending with Go home (at home, tracking); moves behind `alignGate` (`:751-762`), under the phone's lease.
- **Budgets:** `SettingId::Count` 50, block 103 of 255 bytes (`UiSettings.hpp:201-202`); appended rows load at their
  defaults. Robin E3: RAM 10.6 of 48 KB, flash 197.6 of 256 KB. Replies at most 126 characters plus `#`. `:XU#` fields
  18-21 are taken on the unmerged m03 -> m08 -> m15 chain: m20 adds none. `:XK` is free (`:X` letters in use: FR, D, G,
  S, L, N to `handleMeadeExtra`, `MeadeParserExtra.cpp:371-411`; U, C, H to the UI parser, `MeadeParser.cpp:131-137`).
- **Not verified** (two datasheet fetches failed): `SG_RESULT` valid in stealthChop only, updated per full step, higher
  at lower load, bits 0 and 9 zero, unreliable at low speed. t01 measures it first.

## Approaches

**A (chosen by the user):** Motus moves the axis and samples the load itself, on the driver check's machinery,
returns a short profile over a new LX200 extension and keeps the baseline means in its settings, so the LCD judges
alone. Iris starts it after alignment, adds backlash, logs profiles, runs the guiding watch; the phone graphs it.

**B (rejected):** Iris jogs and polls: a few samples per leg, speed not repeatable, no LCD check.

## Design

### Motus: the load check (`core/LoadCheck`, new, host-tested)

- A sequencer beside `DriverCheck` (same port pattern, one UART transaction per `step()`); either refuses to start
  while the other runs, so they share Mount's restore fields; `setTestChopper` gains a third mode.
- **Chopper:** `en_spreadCycle(0)` and `TPWMTHRS(0)` (stealthChop at every speed, whatever the Chop row says) for the
  legs, both restored once the axis stands still. This frees the speed from the 31.25 full steps/s ceiling.
- **Speed and angle (proposed; t01 fixes them):** 60 full steps/s (0.54 deg/s RA, 0.48 deg/s DEC), normal acceleration.
  Each leg is **256 full steps** (RA 2.32 deg, DEC 2.05 deg), out and back, RA then DEC: 4 x 4.3 s plus settles =
  **~19 s**. 32 bins of 8 full steps per leg, ~12 reads per bin, cruise-speed samples only. Bins 7-31 are the last 200
  full steps, exactly one motor turn: their mean is the leg's **load mean** (a whole turn averages the motor's own
  ripple). Bins 0-6 hold the reversal through the gear slack: the low-load width there is logged as `slack`.
- **Tracking:** from tracking the check reuses the step move's TRK stop and catch-up; the catch-up and the resume are
  held until the last leg has arrived (new, t02), so pointing is kept and the check never sees its own tracking as
  foreign. A cancel by a STOP drops the catch-up as today; tracking stays off only if the cancel turned it off.
- **Cancel:** any STOP, any motion it did not start (LX200, LCD, guide pulse, home), a 15 s leg timeout, a refused or
  clamped leg (RA ring `raphys`, DEC limit: `short`, no verdict). Chopper and TPWMTHRS restored on every path.
- **Refused at start:** a fault, a failed RA or DEC driver, no TMC UART (`MOUNT_DRIVER_CHECK` 0: the command answers
  `#`), a moving mount (state 2-5), the driver check running. Not setup-locked (it ends where it began).
- **Verdicts (in Motus: one implementation for LCD, Iris and phone):** per direction `d = (base - sg) / base`
  (positive = more load): `|d| <= 0.20` normal, `> 0.20` high, `< -0.20` low; a leg mean under `kNearStall` (t01) is
  **near stall**, baseline or not. Tension is judged only for a run started with home set since boot (`:XU#` field 15)
  and within 5 deg of it on both axes; otherwise "profile only". **Balance** only in the pose (home set; RA 60-120 deg
  from home; for DEC also the tube within 30 deg of horizontal, from the latitude): `|sgF - sgR| / mean > 0.25` =
  heavy side (the direction with more load lifts it). Balance needs no baseline.
- **Baseline:** four appended plain Int rows on the RA and DEC Motors pages, `RaLoadF`, `RaLoadR`, `DecLoadF`,
  `DecLoadR` (0-510 SG counts, 0 = none), editable like any row (0 clears it; no read-only flag added), plus one row
  `LoadSupply` (the supply step it was taken at). `:XKB#` (or the LCD row) copies the last home run's four means and
  the sensed supply. A change of that axis's Current, Steps or Invert clears its rows; a run at another sensed supply
  reads "no baseline for this supply". The rows ride in Iris's settings backup. RAM ~260 B, flash ~5-6 KB.

### LX200 extension (`docs/lx200-extensions.md`; Iris `ReplyShape`)

| Command | Reply | Meaning |
|---|---|---|
| `:XKS<mask>#` | `1#` / `0#` | start: 1 RA, 2 DEC, 3 both |
| `:XKR#` | `<state>,<seq>,<why>,<raF>,<raR>,<decF>,<decR>,<raV>,<decV>,<raBal>,<decBal>,<raPos>,<decPos>,<raFpd>,<decFpd>#` | state 0 none, 1 RA, 2 DEC, 3 done, 4 cancelled; `seq` +1 per finished run; `why` a cancel letter; means in SG counts; verdict and balance codes; position from home (0.1 deg, empty without home) and full steps/deg (x10) at the start |
| `:XKP<axis><+/->#` | `<n>,<slack>,<64 hex>#` | one leg: 32 bins as `SG/2`, `..` = empty (~75 characters) |
| `:XKB#` | `1#` / `0#` | save the last home run as the baseline |

`:XKS`/`:XKB` are control rows (`prime::watchCmd`); `:XKS` is a motion row (`isMotion`: `guideCmdOf` Pause class);
`:XKR`/`:XKP` are reads. After the chain merge `:XKS` joins m15's LCD-move gate, and an LCD-started check is an LCD move.

### Iris (`core/MountCheck` new, host-tested; `hw/Solve` job kind `Check`)

- **The run:** a `hw/Solve` job (`solve::nextCommand`, `Poll::Solve`; every STOP ends it), with the phone's lease when
  the phone starts it. Before `:XKS` a fresh `:XU#` must show idle or tracking and no client move or STOP since the
  start; `guide::yieldNow()` around it; `:XKR#` once a second, then the four `:XKP`. State `3` with tracking off during
  the run is the check, not an LCD STOP: Motus's `why` says how it ended.
- **After alignment:** only after `trueHome` succeeded in `Kind::Align`, as polar step 12 in the same job and lease;
  its refusal or failure shows beside the alignment and never fails it (a Iris setting can turn it off; default on).
- **LCD runs:** when `:XU#` state leaves `3`, one `:XKR#`; a new `seq` fetches the profiles.
- **Tension (DEC):** "grown" = the newest calibration's `backlashMs` >= 1.5 x the one stored with the baseline and
  >= 500 ms more (~3.7"); a calibration older than the baseline = unknown. High + not grown: too tight or binding
  (motor may skip steps). Low + grown: too loose (belt may skip teeth). Low + not grown or unknown: lighter than the
  baseline, fine after a rebalance. Normal + grown: backlash grew. Near stall comes first. **RA:** high = too tight or
  binding; low = "check the belt tension" (Ruling 6).
- **Binding spots:** bins over the leg's median by 3 x its MAD and 10 % of the mean, by angle; "every motor turn" when
  they repeat 200 full steps apart.
- **Stored:** the baseline profile, means, DEC backlash and UTC in NVS (`mntbase`, ~150 B); every run as one line in
  `/OAC/NIGHTS/<night>/MOUNT.txt` (UTC, kind, position, means, verdicts, slack, backlash, supply, four profiles in hex),
  added to the card check's scan list. No card: nothing logged, the check still runs.
- **Routes:** `GET /api/mount/check` (status, last run, baseline, history); `POST` start, baseline, setting (`readPost`).

### Iris: the guiding watch (`core/MountWatch`, new, host-tested; fed by `hw/Guide`)

- A ring of 1024 settled samples per guiding run (time, uncorrected RA offset = measured minus RA pulses sent x guide
  rate), 8 KB in PSRAM, cut at dithers and nudges as `DriftFit::cut`: 34-85 min at the finder's 2-5 s frames, hours at
  the eyepiece's 10-26 s session frames.
- **RA period:** a sine scan over 4-40 min periods suggests the check when one has >= 3" semi-amplitude, explains >= 50 %
  of the detrended variance and spans >= 3 periods; named "RA motor turn" within 10 % of 200 full steps at sidereal
  (from `raFpd`; 7.24 min stock).
- **DEC backlash:** after each DEC reversal (take-up added), the star's move against rate x pulse; a mean shortfall over
  5 reversals >= 50 % of the calibrated backlash and >= 300 ms suggests the check. Either is a flag in `/api/guide` and
  a line in the session text, once per session; it never stops guiding. The scan grid is left to the builder.

### Phone page and LCD

- Adjust gets a fourth sub-tab, **Check** (it moves the mount): Run, Save as baseline (confirm), the setting, the last
  nights. An SVG graph per axis, both legs against the baseline (dashed), x in degrees, binding spots marked; verdicts
  and suggestions in words; the balance pose explained when the mount is not in it. The watch's suggestion shows on
  the Camera page while guiding, linking to Adjust > Check. Five languages, wiki ("Mount check": tension, balance),
  shots.
- Motus LCD: Settings > Drivers gets **Load check** (a result page per axis: normal / low / high / near stall / no
  baseline / profile only, balance in the pose) and **Save as baseline** (confirm); five languages, `lcd_render`, wiki.

## Safety

- Legs go through `moveStepperBy` (ring refusal, DEC clamp), return to their start, never change the current; any STOP
  cancels at once and restores the chopper; Iris's run also ends on its gate, its lease and the reply cap.
- Iris starts it only from idle or tracking and never during a session, dark run, solve, calibration or autofocus.
  The LCD may start it at any idle or tracking moment, a session included (the LCD has priority, m15): the move pauses
  guiding as any move does.

## Rulings (for the user to check)

1. t01 is a bench spike that gates the milestone: `SG_RESULT` at 25, 60 and 120 full steps/s, free, braked by hand, belt
   one notch tighter, at home and in the balance pose with a weight, and no lost step after 20 runs; it fixes the speed,
   `kNearStall`, the 20 % / 25 % thresholds and whether balance shows at all through ~200:1. No movement: m20 stops.
2. Legs in stealthChop with `TPWMTHRS 0`, 60 full steps/s, 256 full steps, 32 bins, the mean over one motor turn.
3. Load verdicts live in Motus; Iris adds backlash and periodicity only.
4. Tension only at home (with home set); balance only in the pose; neither shows gravity at home.
5. Baseline: four plain Int rows plus the supply step, cleared by a Current, Steps or Invert change.
6. **RA has no backlash figure**, so the user's "low load alone is not loose" holds for DEC only; on RA low load says
   "check the belt tension". The `slack` width is logged for RA and DEC as an experimental figure, judged after t07.
7. Motus holds the step move's catch-up and resume until the last leg.
8. The nightly check runs only after a successful Align, as its last step; it never fails the alignment.
9. Cold grease raises friction: a "high" shows the camera temperature (when known) beside the baseline's; no correction.
10. Release: a beta tag at the end (release-per-milestone); the rig bench (t07) after it, with the user's go to flash.

## Order and estimate

About 4.5 days of work, ~2.5 elapsed (the BACKLOG's 1.5 d predates the automatic, LCD and guiding parts):
- t01 bench spike: Motus debug build printing `SG_RESULT` over USB (**needs the user's go to flash**), 0.5 d.
- t02 Motus `core/LoadCheck`, port, tracking hold, `:XK`, settings rows, native tests; the doc section first, 1.25 d.
- t03 Motus LCD page, five languages, `lcd_render` (after t02), 0.5 d
  ∥ t04 Iris `core/MountCheck`, `ReplyShape`/`watchCmd`/`guideCmdOf` rows, `hw/Solve` `Check` and Align step 12, card
  log, routes, host tests (after t02's doc), 1 d
  ∥ t05 Iris `core/MountWatch` and the `hw/Guide` feed, host tests, 0.5 d.
- t06 page Adjust > Check, graph, Camera hint, five languages, wiki, CHANGELOG (after t04), 0.75 d. t07 rig bench:
  baseline, a looser and a tighter belt, the balance pose with a weight, a nightly run after Align.

## Open questions

1. **Balance pose:** (a) the user puts the mount there (Adjust or GoTo) and runs the check; (b) the check moves there
   itself (~90 deg RA and back, ~1 min more, limits to check). Recommend (a): the nightly check stays at home.
2. **Base branch:** (a) on `feature/m15-lcd-priority` (the chain: m20 touches the same stop path, `UiController`,
   `UiScreens`, LCD languages and run gates); (b) off `dev`, merged after the chain. Recommend (a), merged after the
   chain's bench.
3. **Long check:** (a) the short check only, RA periods left to the guiding watch; (b) an extra manual long check over a
   DEC worm turn and an RA pulley turn (~1.5 min). Recommend (a).
4. **If t01 shows little sensitivity at the run current:** (a) stop m20 there; (b) check at a reduced current (more
   sensitive, risks lost steps and so the home position). Recommend (a), decided on the t01 numbers.
