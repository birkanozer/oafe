# Driver check: final branch review

Branch `feature/driver-check` vs `dev` (9 commits, 16 files, +1514/-6). Read-only review: no gate run, nothing flashed.
Inputs: design.md, task1/task2 briefs, progress.md rulings, task1/task2 reports, task1-review.md, the package diff, the
HEAD sources, and the TMCStepper and AccelStepper copies in `firmware/.pio/libdeps/robin_e3`.

## Verdict: fix first

Nothing here causes unexpected motion beyond the approved out-and-back. Every exit path restores the chopper mode, and
no TMC UART traffic can come from an ISR in this config. Three correctness problems remain and should be fixed before
the bench test:

- A driver that reports Reset is still moved, with part of its configuration rewritten.
- The open-load debounce breaks once the counters saturate, which happens in a normal run.
- The fault lock makes the boot-failed path unreachable.

The ponytail lens also finds two Important items: dead UI code with tests for a state that cannot happen, and a
second retry layer stacked on the one inside TMCStepper.

## What holds (verified in code)

- **Chopper restore.** `_chopper` is set only in `Phase::Chopper`. It is cleared and restored in `Finish`, which every
  post-chopper exit reaches: IFCNT mismatch, refused move, DRV failure, timeout and the normal end. `cancel()` restores
  it too. The GSTAT and IFCNT0 failures never set it. No path sets `_running = false` with the chopper still set.
- **Hook placement.** `driverCheckLoop()` sits at the top of `Mount::loop()`, ahead of every early return.
- **No re-entry.** `step()` cannot re-enter itself: none of the port calls reach `loop()`. `waitUntilStopped()` and
  `disableAzAltMotors()` can re-enter `loop()` from LX200 or park code, but they reach the hook only after a STOP has
  set `_drvStop`, so that pass cancels the check.
- **No ISR traffic.** `interruptLoop()` (TIM6, read to its end) only runs steppers. The end-switch and hall-homing calls
  in it are compiled out: `USE_HALL_SENSOR_RA/DEC_AUTOHOME` and `USE_RA/DEC_END_SWITCH` are 0 in `Configuration_adv.hpp`
  (lines 573-619), and neither the Robin config nor the board files override them. So neither `stopSlewing()` nor
  `moveStepperBy()` runs from an ISR.
- **Tests assert something.** By count, every test in `test_driver_check.cpp` and every Drivers test in
  `test_ui_flows.cpp` has at least one EXPECT or ASSERT. The `run()` helper also asserts one UART call per step. None
  is vacuous; the only problem is the impossible-state test in finding 4.
- **Runtime driver writes.** They are `microsteps()`, `pwm_ofs()`/`pwm_autoscale()` and this check. All of them run in
  main-loop context, LX200 `processCommand` or the LCD adapter, and each SoftwareSerial transaction finishes before it
  returns, so nothing interleaves.
- **Supply Auto** is held off by the `Jogging` state. A SetSupplyVoltage pushed in the same tick as DriverCheck lands
  before the first IFCNT read, so it is harmless.
- **IFCNT proof window.** The RA/DEC arrival writes (RA tracking and DEC guide microsteps) always land at least one pass
  before the next axis's `Ifcnt0` read. I traced both orderings of the leg-2 end against the arrival block.
- **STOP and cancel paths.**
  - UI Stop goes through `stopAll()`. LX200 `:Q`/`:Qn`/`:Qe`... go through `stopSlewing(dir)`. Park, `startPark()`,
    set home and hemisphere change all call `stopSlewing(ALL_DIRECTIONS…)`. Each of these sets `_drvStop`, and the
    next pass cancels the check.
  - `checkRALimit()` sends TRACKING alone and does not trigger it.
  - Park retargets RA/DEC before the cancel, so the check's `stop()` (target equal to `_drvTarget`) leaves the park
    slew alone.
- **Foreign motion.** Tracking, guiding, manual slew, parking, finding home, TRK, Focus, and any other checked axis
  running or retargeted all cancel the check.
- **Tracking after the check.** `moveStepperBy` sets `_suppressTrackingOnArrival` (tracking is off, because the lock
  requires Idle), so the arrival block does not start tracking after RA/DEC legs.
- **TRK stops fast enough.** TRK stops within one step after tracking is turned off (acceleration 15000), so a check
  started right after tracking is not cancelled by a phantom TRK.
- **Guards.** Every upstream change in `Mount.cpp`/`Mount.hpp` sits under `#if BOARD == BOARD_STM32_MKS_ROBIN_E3`. The
  `adapters/` and `core/` files are ours.
- **TMCStepper `CRCerror`.** `read()` sets `CRCerror = false` at the start of each attempt and `true` on a CRC mismatch
  or a zero CRC (`crc == 0`), and then returns 0. It tries `max_retries = 2` times. A missing reply returns a zero
  frame, whose CRC is 0, so it counts as an error. Using `!CRCerror` as the read result is therefore correct.
- **IFCNT 174.** I re-computed the CRC: of the IFCNT values, only 174 has CRC 0. So `n0` = 173 or 174 makes one of the
  two reads fail every time, as the report says. No GSTAT value 0..7 has CRC 0.
- **Decoder.** Priorities match design.md. `stst`/`stealth` samples are excluded from open-load but still count for
  shorts. A lost spreadCycle write gives `stealth=1` samples and so `No data`, never a false `OK`. The register-gating
  design is good.

## Findings

### Important

1. **A driver with GSTAT.reset is still moved, and its config is half-rewritten.**
   Code: `firmware/src/core/DriverCheck.cpp:126` (`Phase::Gstat` never looks at the value).
   - After a supply dip the chip is at reset defaults. The check then writes GCONF from the TMCStepper shadow
     (`en_spreadCycle`, `GCONF.cpp:4` `SET_REG` writes the whole shadow). That sets `i_scale_analog=0` (internal
     reference) and `mstep_reg_select=1`. IHOLD_IRUN stays at reset values, IRUN=31 (datasheet reset default, from
     memory).
   - RA/DEC also get CHOPCONF back from `moveStepperBy`'s `microsteps()` (vsense=1). That allows about 0.98 A RMS at
     0.11 Ω, against a configured ~250 mA RMS (470 mA rating, 75 %). Afterwards RA/DEC hold at the reset IHOLD
     indefinitely, because their EN stays low.
   - AZ/ALT keep the reset CHOPCONF (vsense=0, MRES 0 = 256 µsteps). The chopper then targets ~1.8 A, limited only by
     the coil: about 0.48 A at 24 V over 50 Ω, against 150 mA peak configured. Every later AZ/ALT move until reboot
     runs at 256 µsteps, 1/16 of the commanded distance.
   - Without the check, a reset driver would sit on VREF current. The check makes it worse, and the result is "Reset"
     anyway, because Reset outranks Open.
   - The same applies to a second driver that failed the boot UART test: `_driverFault` only stores the first one.
   - Fix: in `Phase::Gstat`, when the reset bit (`gstat & 1`) is set, go straight to `Finish`, with no chopper write and
     no move. The decode then gives Reset, or DrvErr if bit 1 or 2 is also set. Make `ResetIsReportedNotCleared`
     assert no `M`/`C` entries in the log.
   - Keep moving on `drv_err` alone. A short leaves that bit latched and the check never clears it, so skipping the
     move on it would turn every rerun after a short into "Drv err" and never name Short A/B. Decode ranks shorts above
     DrvErr for exactly this case.

2. **The open-load debounce breaks after 255 valid samples.**
   Code: `firmware/src/core/DriverCheck.hpp:29`, `DriverCheck.cpp:20`.
   - `n` saturates at 255 while `olaN`/`olbN` keep counting up to 255. Past that point the rule `flagged*2 >= n`
     becomes "128 flagged out of any total".
   - One `readDrvStatus` takes about 10 ms: 4 bytes out and 8 back at 19200 baud, plus 2×`delay(2)`. The LCD frame gap
     is 500 ms while moving.
   - A 2-2.8 s leg therefore gives about 200 samples, and two legs give about 400 per axis. A normal run saturates, and
     a coil flagged in about 32 % of samples reads Open, not ≥ 50 % as the design says.
   - `CountersSaturate` only tests all-flagged or none-flagged, so it misses this.
   - Fix: make `n`/`olaN`/`olbN` `uint16_t`, which drops `bump()`. Add a test with 400 samples, 140 of them flagged,
     that expects Ok.

3. **The fault lock makes the boot-failed path unreachable.**
   Code: `firmware/src/core/ui/UiScreens.cpp:383`.
   - `connectToDriver()` sets `_driverFault` (1 RA, 2 DEC, 3 any other) on the first boot UART failure, and that
     includes AZ and ALT (`Mount.cpp:471-473`). `faultCode != 0` then locks the check until reboot.
   - So `CheckAxis::failed` and the "boot-failed reads No UART" requirement (Task 2 req. 1) can never run. The page is
     unusable exactly when a driver is silent, and for AZ/ALT the fault page only says "driver".
   - The design rule ("refuses … active fault") and Task 2 req. 1 contradict each other.
   - Fix: lock on `_m.state != Idle` only, and let the port report boot-failed axes as No UART without moving them.
     This depends on fix 1, or on per-axis boot-failed flags: `_driverFault` keeps only the first failure, so a second
     failed RA/DEC driver is not flagged, and with the lock gone it would be read and moved. Fix 1 covers that case,
     because a driver that powered up late shows GSTAT.reset.
   - The alternative is to keep the lock and delete the `failed` plumbing. Pick one.

4. **Dead UI path, tested in a state that cannot happen.**
   Code: `firmware/src/core/ui/UiController.cpp:352`, `UiScreens.cpp:782`.
   - The adapter reports `Jogging` for the whole run (`UiMountAdapter.cpp:47`). `applyClick`/`applyHold` therefore take
     the global STOP first, and `list()` draws the STOP bar.
   - So none of these is ever reached: the `drvChecking` click branch, the "Testing <axis>" footer, `TextId::DrvTesting`
     and `MountSnapshot::drvAxis`. `drvChecking` is used only by those branches.
   - `DriversFooterNamesTheAxisUnderTestAndClickStopsIt` (`test_ui_flows.cpp:2733`) sets `state = Idle` with
     `drvChecking = true`, which the adapter can never produce.
   - Fix: delete the branch, the footer case, `DrvTesting`, `drvChecking`/`drvAxis` and that test. The axis row's
     "test" word already shows progress.

5. **Second retry layer on top of TMCStepper's own.**
   Code: `firmware/src/core/DriverCheck.cpp:97` (`lost()`, `_retry`, plus the FakePort failure knobs).
   - `TMC2208Stepper::read()` already tries twice back to back (`max_retries = 2`).
   - Among the IFCNT and GSTAT replies, the only deterministic reject is IFCNT 174, and a retry cannot fix it;
     `_noProof` handles that case. GSTAT values 0-7 never hit CRC 0. A few rare DRV_STATUS flag combinations also have
     CRC 0 (Task 2 report, concern 3), and a retry cannot fix those either.
   - So `lost()` only adds a third or fourth attempt against transient noise. It is a symptom patch.
   - This reverses Task 1 fix round 1, which added the retry.
   - The comment at :95 and :141 says "173 and 174 have CRC 0". Only 174 does; 173 matters only as `n0`.
   - Fix: drop `lost()`/`_retry`. A failed GSTAT gives NoUart, a failed IFCNT sets `_noProof`, and a failed DRV sample
     is skipped (or two give NoUart via a counter). Delete the retry tests.

6. **The test legs run at full slew speed, against the datasheet's open-load hint.**
   Code: `firmware/src/Mount.cpp:2369`.
   - `startMove` raises RA/DEC to `_maxRASpeed`/`_maxDECSpeed` (150 and 81 full steps/s). AZ peaks near 200 full
     steps/s.
   - The TMC2209 datasheet (from memory) warns that ola/olb can false-trigger in fast motion and advises checking only
     during slow motion. The stall investigation (item 4) also planned a *slow* DEC read.
   - With the saturation bug, flicker during cruise reads as Open.
   - Fix: set a fixed low leg speed for the check, say ~50 full steps/s, and restore max speed after (RA ~4.4 s a leg,
     well inside 15 s). If the bench shows RA and AZ reading OK at the current speed, downgrade this to Minor.

### Minor

7. **A DEC out-leg clamped by a limit ends off origin.**
   Code: `firmware/src/Mount.cpp:2369`.
   - The back leg is `-steps`, not a return to the start. An out-leg clamped by `_decUpperLimit`/`_decLowerLimit` ends
     off origin by the clamped amount (≤ 1°). If DEC starts beyond a limit, both legs go the same way.
   - The position stays known, so this is not lost steps.
   - Fix: save `stepMoveBase()` on the out-leg in `startMove`, and on the back leg move by `start - stepMoveBase()`.

8. **`_drvTarget` is one value shared by all axes.**
   Code: `firmware/src/Mount.cpp:2384`.
   - Before each axis's first move it is stale (0, or the previous axis's last target).
   - A foreign move on the axis under test, started during its UART phases, goes unnoticed if its target happens to
     equal that value. The check then hijacks it (`moveStepperBy` retargets from `stepMoveBase`). Far-fetched.
   - Fix: keep a per-run "own move" flag set in `startMove` and cleared at `Finish`, or reset `_drvTarget` to a sentinel
     at `Begin`.

9. **Dead CRC guard.**
   Code: `firmware/src/Mount.cpp:2355`. `v != 0xFFFFFFFF` can never decide anything: TMCStepper returns 0 on any CRC
   error and needs a sync frame first. Fix: drop it.

10. **`_drvStop` is not `volatile`.**
    Code: `firmware/src/Mount.cpp:3084` (`Mount.hpp:766`). The comment says it may be written from an ISR, which
    happens once end switches or hall homing are enabled. Fix: `volatile bool`.

11. **Chopper restored mid-deceleration.**
    Code: `firmware/src/Mount.cpp:2359`.
    - On cancel or a leg-2 timeout, `setTestChopper(false)` calls `stop()` and then switches back to stealthChop
      (AZ/ALT, and RA/DEC by default) while the axis is still decelerating.
    - The datasheet (from memory) advises switching spreadCycle to stealthChop only at low speed, so a jerk or lost
      step is possible.
    - Fix: on cancel, keep the chopper until `moving()` is false, then restore. Or accept it and note it.

12. **Driver check section not guarded on TMC2209.**
    Code: `firmware/src/Mount.cpp:2257`. The section is guarded only on BOARD, but it dereferences `TMC2209Stepper`. A
    Robin config with no TMC2209 UART driver would not compile, because `<TMCStepper.h>` is included only under the
    driver-type `#if`. Fix: add the same driver-type condition `pwmOfsFor` uses.

13. **LX200 tracking-on during an RA leg.**
    Code: `firmware/src/Mount.cpp:2972` (pre-existing, upstream).
    - `:MT1` during an RA leg switches the RA driver to tracking microsteps while `_stepperRA` is still running in slew
      units. The cancel's deceleration is then counted wrongly.
    - The same thing happens today with any RA step move. The check only adds RA moves the client did not start.
    - Fix (optional): in `startSlewing(TRACKING)`, cancel the check before the microstep write. Otherwise note it.

14. **LX200 cannot see the check.**
    `:GX`/`:GU` show SlewToTarget during RA/DEC legs (`moveStepperBy` sets STATUS_SLEWING) and Idle between legs and
    on AZ/ALT legs. Nothing tells the phone a check is running. A command from the app cancels it cleanly, so this is
    informational.

15. **Coil-to-pin mapping and "No UART" wording in the wiring note.**
    Code: `docs/wiring.md:34`.
    - "Coil A is connector pins 1-2, coil B pins 3-4" is stated as fact, but it was never checked against the Robin E3
      schematic (Task 2 concern 2).
    - "No UART: the driver does not answer" leaves out the IFCNT case, where a write did not land.
    - Fix: verify the pins on the bench (Open A with a known coil unplugged), or write "one coil on pins 1-2, the other
      on 3-4". Add "or a write did not land".

16. **Small leftovers.**
    - `drv_err` is never cleared by the check, so a fixed short reads "Drv err" until reboot. That is consistent with
      the reset ruling, but not stated anywhere.
    - When a leg-1 arrival races with the hook, it writes the RA/DEC microsteps back and forth, and AZ/ALT get disabled
      plus one EEPROM position write between legs. It is harmless, but it costs flash-emulated EEPROM writes.

## Docs

- `CHANGELOG.md` `[Unreleased]`: accurate.
- `README.md` bullet: accurate. "Any click stops it" is true via the global STOP.
- `docs/wiring.md`: see finding 15.

## Cannot verify

- Gate at HEAD (native tests, robin_e3 build), clang-format v12, and the -Werror build were not run. This review is
  read-only.
- Bench behaviour:
  - ola/olb at the AZ/ALT currents (~106 mA RMS, vsense on) and at slew speed;
  - whether healthy RA and AZ read OK;
  - whether DEC and ALT name their fault;
  - how the move sounds with SoftwareSerial (TIM7, priority 14) preempting the stepper ISR during sampling.
- These TMC2209 facts are quoted from memory of the datasheet, not re-read:
  - the reset defaults: IRUN=31, the OTP IHOLD, and CHOPCONF vsense=0 with MRES 0 (256 µsteps);
  - the "slow motion only" open-load hint;
  - the advice to switch to stealthChop only at low speed.
- The coil A/B to connector-pin mapping on the Robin E3.
- The loop period while a check runs, which sets the real sample count per leg. It was estimated from the TMCStepper
  timings.
