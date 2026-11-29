# Task 2 report: Mount port, adapter wiring, boot GSTAT clear, docs

Status: DONE_WITH_CONCERNS (bench items below; nothing flashed).

## What

- `Mount` implements `core::DriverPort` (private base, Robin E3 only) for RA 0, DEC 1, AZ 2, ALT 4; Focus 3 and any
  non-TMC2209-UART or unfitted axis report `testSteps` 0 (NotFitted). All per-axis `#if`s sit in one helper,
  `Mount::checkAxis()` (driver, stepper, test steps, boot-failed flag, configured chopper mode).
- `Mount::driverCheckLoop()` runs at the top of `Mount::loop()`, above the guiding early return. On each pass it
  either cancels the check (STOP flag or foreign motion) or calls `step(port, millis())`. Accessors:
  `startDriverCheck()`, `driverCheck()`.
- Boot: `GSTAT(0b111)` at the end of the RA, DEC, AZ and ALT SoftwareSerial configure functions, guarded.
- Adapter: `fill()` copies health, raw values, gstat, running and axis from `driverCheck()` with no UART access.
  `apply(Kind::DriverCheck)` starts the check. `Kind::Stop` ends it through `stopAll()` (see decisions).
- Docs: `docs/wiring.md` driver-check note under the stepper table, a README bullet under Settings, and a root
  CHANGELOG `[Unreleased]` Added entry.

## Files

- `firmware/src/Mount.hpp`: guarded include, guarded private base, 2 public accessors, private port block.
- `firmware/src/Mount.cpp`: 4 boot GSTAT clears, STOP flag in `stopSlewing(int)`, loop hook, and the
  "Driver check" section after `isAxisRunning()`.
- `firmware/src/adapters/UiMountAdapter.cpp`.
- `docs/wiring.md`, `README.md`, `CHANGELOG.md`.

## Decisions

1. **State while running: `Jogging` for the whole run**, set in `UiMountAdapter::state()`, also during the UART phases
   and between legs.
   - A click or long press on any screen is the global STOP (Stop, then back to Status). Knob turns are ignored.
   - Supply Auto (`!moving()`) is held off, so its PWM_OFS writes cannot break the IFCNT +1 proof.
   - No other UI motion can start.
   - The footer shows the STOP bar instead of "Testing <axis>". The axis row still reads "Testing".
   - Task 1's "click while drvChecking pushes Stop" branch is effectively unreachable now. That is harmless.
   - `Jogging` rather than `Slewing`, so there is no ARRIVED path.
2. **STOP from anywhere ends the check.**
   - `stopSlewing(int)` sets `_drvStop` when the direction has `ALL_DIRECTIONS` bits. TRACKING alone does not count,
     because `checkRALimit()` sends that every 5 s while idle past the RA limit.
   - The callers are UI Stop (`stopAll`), LX200 `:Q`/`:Qn`, park, set home, hemisphere change and manual slew mode.
   - It only sets a flag, because `stopSlewing` can run from the ISR when end switches or hall homing are enabled.
     `loop()` then cancels, which restores the chopper.
   - The adapter's Stop needs no extra line. `stopAll()` covers it, and the comment says so.
3. **Foreign motion ends the check (controller point 4)**, checked each pass before `step()`. Any of these cancels it:
   - the tracking, guide-pulse, manual-slew, parking, park-position or finding-home flag;
   - the TRK or Focus stepper running;
   - any checked axis's stepper running when it is not the axis under test, or not heading to the target the check
     set (`_drvTarget`).
   This covers LX200 `:MS`, `:Mn`, `:MX`, AZ/ALT moves, focus, tracking on and guiding, including a command on the
   axis under test itself.
4. **Leg timeout and cancel stop the check's own move (controller point 3).**
   - `setTestChopper(axis, false)` (the restore) calls `stop()` if the axis still runs toward `_drvTarget`. A move
     someone else started is left alone.
   - A leg-1 timeout needs no stop: leg 2 retargets from `stepMoveBase` (the running target), so it goes back to the
     start.
   - After a leg-2 timeout, the axis is still decelerating when the next axis begins. The foreign-motion test then
     cancels the rest of the run (remaining axes stay Unknown). I accepted that: with the speed fix below, legs take
     2-3 s against a 15 s timeout, so a timeout means something is already wrong.
5. **Leg speed.** `startMove` re-applies `_maxRASpeed` / `_maxDECSpeed` (as GoTo does) before `moveStepperBy`.
   `setSlewRate()` can leave RA/DEC at 5 %, which would make a 1° leg take about 30 s and time out. Later slews
   re-apply their own speeds.
6. **`_homeReferencePending` is saved and restored around `moveStepperBy`.** An out-and-back is not a "locate", so a
   pending Set-home sky reference survives a check.
   - `applyPendingHomeReference()` only maps step 0 to LST + 6 h (`_zeroPosRA`) and sets `_targetRA`. The reference is
     tied to the step counters, not to where the axis stands.
   - So an axis left off origin (cancel, leg-2 timeout, DEC clamp) does not make the restored flag wrong.
7. **Boot-failed drivers**: `readGstat` returns false (NoUart) before any read. RA uses `_driverFault == 1`, DEC
   `== 2`, AZ/ALT their flags. `_driverFault` keeps only the first failure. A DEC that failed after RA did is not
   flagged, but its dead UART reads as a CRC error, which is NoUart too.
8. **Read failure**: `CRCerror` set after the read. TMCStepper sets it on a bad CRC and on no reply (zero frame, CRC
   0). DRV_STATUS also fails on 0xFFFFFFFF.
9. **Chopper**: `en_spreadCycle(test || configured)`.
   - It is exactly one GCONF write (TMCStepper `SET_REG` = one `write()`), so IFCNT rises by 1 (controller point 2).
   - Restore = the setup expressions: RA `RA_UART_STEALTH_MODE == 0`, DEC `DEC_UART_STEALTH_MODE == 0`, AZ/ALT
     `false`.
   - TPWMTHRS is untouched; `en_spreadCycle` 1 overrides it anyway.
10. **`moving(axis)` right after `startMove()` (controller point 1).**
    - `startMove` returns `stepper->isRunning()` after `moveStepperBy`, the same expression `moving()` uses. AccelStepper
      `isRunning()` is `!(speed == 0 && target == current)`, so it is true as soon as `moveTo` sets a non-zero
      distance.
    - It returns false (refused, so the axis reads Unknown) only if AZ/ALT `enable*Motor()` refused, or if the move is
      zero (DEC clamped at a limit).
11. **Boot GSTAT clear** only for the four checked drivers. Focus is a ULN2003 on this board and never checked.
12. **No UART from an ISR (requirement 2), verified for this config.**
    - `Mount::interruptLoop()` (TIM6) only runs steppers here. `USE_RA/DEC_END_SWITCH` and
      `USE_HALL_SENSOR_RA/DEC_AUTOHOME` are 0 (Configuration_adv defaults; nothing in the Robin config or board file
      overrides them).
    - When enabled, upstream's `HallSensorHoming::processHomingProgress()` runs from the ISR and calls
      `moveStepperBy()`, which writes RA/DEC microsteps. That would put UART writes in the ISR and could interleave
      with a check read. Keep this in mind for the planned microswitch homing.
    - The runtime driver writes are microsteps in `moveStepperBy`, `startSlewing*`, `setManualSlewMode` and the loop
      arrival block, plus `applySupplyVoltage`. They are reached only from `loop()`, from LX200 `processCommand`
      (main loop, `f_serial.hpp`) or from the LCD adapter (main loop, after `mount.loop()`).
    - Each transaction completes before control returns, so check reads never interleave with another transaction.
    - `loop()` re-entry (`disableAzAltMotors`, `waitUntilStopped`) never happens inside `step()`. The port calls do not
      reach those paths: no tracking is on during a check, otherwise the check would already be cancelled.
13. **Ordering with the arrival block.** The hook sits at the top of `loop()`. Leg 2 starts in the same pass that sees
    leg 1 stop, so AZ/ALT stay enabled between legs and RA/DEC handle a single arrival. The arrival's RA/DEC microstep
    writes always happen at least one pass before the next axis's first IFCNT read.

## testSteps per axis (moveStepperBy units)

| Axis | Steps | Motion | Approx. leg time |
|---|---|---|---|
| RA | `lroundf(_stepsPerRADegree)` = 1762 µsteps at 8 | 1°, 220 full steps | ~2 s at 1200 µsteps/s |
| DEC | `lroundf(_stepsPerDECDegree)` = 2000 µsteps at 16 | 1°, 125 full steps | ~2 s at 1300 µsteps/s |
| AZ | 200 × `AZ_MICROSTEPPING` = 3200 | 200 full steps, ~0.05° | ~2 s (peak ~200 full steps/s) |
| ALT | 200 × `ALT_MICROSTEPPING` = 3200 | 200 full steps, ~0.054° | ~2.8 s (peak ~140 full steps/s) |

- RA and DEC are taken from the runtime steps/deg, so a stored calibration is honoured.
- AZ and ALT do not get "about 1°". 1° is about 4000 full steps on AZ (~12 s a leg) and about 3700 on ALT (~21 s a
  leg, over the 15 s leg timeout). I sized them by full steps instead: at least 100, and slow, which also suits
  open-load detection.

## Flash / RAM (robin_e3)

- Before: RAM 8312 B (16.9 %), flash 168348 B (64.2 %).
- After: RAM 8384 B (17.1 %), flash 170372 B (65.0 %).
- Delta: RAM +72 B, flash +2024 B. Most of the flash is Task 1's `DriverCheck` code, now linked for the first time,
  plus the port and its vtable.

## Gate tail (`bash tools/gate.sh`, exit 0)

```
================ 590 test cases: 590 succeeded in 00:00:22.684 ================
...
========================= [SUCCESS] Took 14.11 seconds =========================

Environment    Status    Duration
-------------  --------  ------------
robin_e3       SUCCESS   00:00:14.109
========================= 1 succeeded in 00:00:14.109 =========================
```

No new native tests. The port is hardware glue in `Mount` (Robin-only, not in `env:native`), and the sequencer is
covered by Task 1's tests.

## Concerns

1. **Open-load detection at AZ/ALT current.**
   - From memory of the TMC2209 datasheet (not re-read here): `ola`/`olb` mean the chopper did not reach the target
     current. The datasheet warns of false detection in fast motion and at standstill, and says to check only during
     slow motion.
   - At IRUN 2 (vsense on, about 130 mA peak, a sense voltage near 17 mV), comparator offset and blanking could
     either mask a real open coil or fire falsely.
   - On a healthy 28BYJ-48 (50 Ω, high inductance), not reaching even that current at speed or on 12 V can raise
     false Open A/B. AZ's 400 full steps/s is the risk; the 200-full-step test peaks lower.
   - Bench control: RA and AZ (healthy) must read OK while DEC and ALT read Open or Short. If AZ reads Open, the
     detection is not trustworthy at this current. Currents are unchanged.
2. **Crossed pairs.** If the bench DEC/ALT fault is a crossed coil pair (wires of the two coils mixed), the check can
   read OK: current flows through both coils via the other output. Then the continuity check in `docs/wiring.md` is
   the next step. The wiring note's "coil A = pins 1-2, B = 3-4" follows the brief. I did not verify it against a
   board schematic.
3. **IFCNT 174.** TMCStepper treats a reply whose CRC byte is 0 as an error, and the IFCNT reply with value 174 has
   CRC 0 (computed). If IFCNT is 173 or 174 at the check, that axis reads No UART on a healthy driver, about 2 in
   256. A rerun clears it. GSTAT values 0-7 are not affected. The library is not patched.
   - DRV_STATUS has the same trap: one failed sample means No UART for the axis.
   - Enumerated: the values a moving spreadCycle axis returns do not collide. These are `cs_actual` 2 or 7 with no
     flags, `ola`, `olb`, both, or `otpw`, with stst/stealth 0, for example `0x00070000`, `0x00020040` and
     `0x000700c0`.
   - The colliding values found all carry unlikely flag mixes, for example `0x20043` = otpw + ot + ola, and
     `0x20444`.
4. **DEC near a limit.** An out-leg clamped by a DEC limit comes back by the full `-steps`, so DEC ends below its start
   by the clamped amount. A zero out-leg reads Unknown. This only matters within 1° of a limit (default ±135°).
5. **SoftwareSerial vs the stepper ISR.** DRV_STATUS reads during a leg run the TIM7 SoftwareSerial interrupt
   (priority 14) over the stepper ISR (priority 15). The test move may sound rougher than a normal move. This was
   already true of every runtime write.
6. **Leg-2 timeout** stops the axis short of its start (the restore calls `stop()`), and ends the rest of the run
   (decision 4).
8. **Design deviation (decision 1).** The footer never shows "Testing <axis>" during a run; it shows the STOP bar, and
   only the axis row reads "Testing". A click during the check is the global STOP and returns to Status, not to the
   Drivers page.
9. **Formatting** is by hand to the 140-column clang-format style. It is not machine-checked (clang-format v12 is not
   installed).
7. **`docs/wiring.md` has one stray non-UTF-8 byte (0xB5, "µs")** near `LCD_SPI_HALF_PERIOD_NS`. It is pre-existing
   and was left alone; my insert is UTF-8.

## Final review fix round (final-review.md)

Status: DONE. Gate passes; nothing flashed. Controller rulings 1-6 plus the minors.

1. **Leg speed (finding 6).** `startMove` sets max speed 50 full steps/s × the axis' microsteps, and every leg is
   150 full steps × microsteps (`kCheckFullSteps`, `kCheckFullStepsPerSec` in `Mount.cpp`). `CheckAxis.steps` became
   `microsteps`, so the per-axis numbers come from one place.
   - RA: 8 µsteps (`RA_SLEW_MICROSTEPPING`), 400 µsteps/s, 1200 µsteps a leg, accel 6000: about 3.1 s.
   - DEC: 16 µsteps, 800 µsteps/s, 2400 µsteps a leg, accel 6000: about 3.1 s.
   - AZ: 16 µsteps, 800 µsteps/s, 2400 µsteps a leg, accel 3200: about 3.3 s.
   - ALT: 16 µsteps, 800 µsteps/s, 2400 µsteps a leg, accel 1600: about 3.5 s.
   - All are well under the 15 s timeout. RA/DEC no longer follow steps/deg; a leg is ~0.7° RA and 1.2° DEC.
   - `setTestChopper(true)` saves `maxSpeed()`. The restore (below) sets it back. Every exit after the chopper write
     goes through `setTestChopper(false)` (Finish and `cancel()`), and the speed only changes after that write.
2. **GSTAT.reset (finding 1).** `Phase::Gstat` goes straight to `Finish` when bit 0 is set: no chopper write, no move.
   The decode gives Reset, or DrvErr with bit 1/2 too. `drv_err` alone still moves.
   - Tests: `ResetIsReportedNotCleared` asserts the log is only `G0`. New `ResetWithDrvErrIsDrvErrWithoutMoving`.
     `RawValuesAreOrOfSamplesAndGstat` now uses GSTAT 2 and asserts the move (drv_err alone still names ShortB).
3. **Retry layer (finding 5).** `lost()`/`_retry` are gone, along with their 7 tests and the `gstatFails`/`drvOk`
   knobs.
   - A failed GSTAT read means NoUart, and so does any failed DRV_STATUS sample (the leg still finishes).
   - An unreadable IFCNT before the chopper sets `_noProof`; after it, the proof is skipped.
   - Comments now say only IFCNT 174 has CRC 0.
4. **Counters (finding 2).** `DriverAccum::n/olaN/olbN` are `uint16_t`, saturating at 65535, and `open()` multiplies
   in 32 bits. New `TwoLegsOfSamplesKeepTheHalfRule`: 400 samples with 140 flagged reads Ok, 200 flagged reads OpenA.
   `CountersSaturate` now runs 70000 samples.
5. **Dead UI (finding 4).** Deleted:
   - the `drvChecking` click branch;
   - the "Testing <axis>" footer;
   - `TextId::DrvTesting` and its table row;
   - `MountSnapshot::drvChecking`/`drvAxis` and the adapter lines that filled them;
   - `DriversFooterNamesTheAxisUnderTestAndClickStopsIt`.

   The row word "test" (`DriverHealth::Testing`, `TextId::DrvTest`) stays: `list()` still draws rows while the
   mount reports Jogging. `DriversClickWhileMovingIsTheNormalStop` now asserts the DEC row reads "test" under Jogging.
6. **Fault lock (finding 3).** `driversLock()`: Idle with `faultCode` 0-3 is allowed. Otherwise the fault text shows
   when a fault is active, and "Stop the mount first" when there is none.
   - Verified: `faultCode` comes only from `Mount::driverFault()`, which is set only in `connectToDriver()` (1 RA,
     2 DEC, 3 any other) on a boot UART failure. The adapter's `state()` never returns `MountState::Fault`.
   - So a boot-failed RA or DEC (`_driverFault` 1/2) or AZ/ALT (`_az/_altDriverFailed`) now reaches
     `readGstat()` → `CheckAxis::failed` → false → NoUart, with no write and no move.
   - A second failed RA/DEC driver (not flagged) fails its GSTAT read (NoUart), or, if it came up late, shows Reset
     and is not moved (fix 2).
   - Tests: `DriversCheckRunsWithADriverFault` (codes 1, 2, 3), `DriversCheckIsLockedByAMountFault` (code 4),
     `DriversClickDuringACheckWithADriverFaultIsTheStop` (Jogging plus fault: the click is the global STOP).

Minors:

- **Back leg (7):** `startMove` saves `stepMoveBase()` on the out leg; the back leg moves by
  `start - stepMoveBase()`, so a DEC clamp or a leg-1 timeout still returns to the start. The core still passes
  `-steps`, and the port doc says what it means. `stepMoveBase` is forward-declared above the section.
- **`_drvTarget` (8):** reset to `INT32_MIN` in `testSteps()`, which the sequencer calls as each axis begins.
- **Dead guard (9):** `v != 0xFFFFFFFF` removed.
- **`_drvStop` (10):** made `volatile`.
- **Restore (11):** `setTestChopper(false)` stops the check's own move, then sets `_drvRestore`.
  - `restoreAfterCheck()` (speed plus `en_spreadCycle`) runs at once if the axis stands still. Otherwise it runs
    from the top of `driverCheckLoop()`, before the `!running()` return, once the stepper stops.
  - A new check's chopper write first restores any axis still pending.
  - The restore also waits out a foreign move on that axis; spreadCycle is harmless meanwhile.
- **Guard (12):** `Mount.hpp` defines `MOUNT_DRIVER_CHECK` with the `pwmOfsFor` condition. It guards the include,
  the private base, the accessors, the port block, the `Mount.cpp` section, the loop hook, the `_drvStop` write and
  the three adapter uses.
- **Wiring (15, 16):** the note reads:
  - "one coil per pair (pins 1-2 and 3-4)", with no A/B claim (no board doc in the repo shows it);
  - No UART adds "or a write to it did not land";
  - Reset: "that axis is not moved";
  - Drv err and Reset stay until reboot.

  The CHANGELOG entry is updated to match. README unchanged (still accurate).
- **Left alone (notes only):** 13 (`:MT1` during an RA leg, `Mount.cpp` tracking microsteps), the arrival-block
  ordering (16) and 14 (LX200 cannot see the check).

Flash/RAM (robin_e3): RAM 8400 B (+16), flash 170772 B (+400) against Task 2.

Gate tail (`bash tools/gate.sh`, exit 0):

```
================ 598 test cases: 598 succeeded in 00:00:16.289 ================
RAM:   [==        ]  17.1% (used 8400 bytes from 49152 bytes)
Flash: [=======   ]  65.1% (used 170772 bytes from 262144 bytes)
========================= [SUCCESS] Took 13.69 seconds =========================
robin_e3       SUCCESS   00:00:13.694
```

Concerns:

- **Lost boot GSTAT clear.** If the boot `GSTAT(0b111)` write does not land, every later check reads Reset and never
  moves that axis. A reboot clears it.
- **Foreign move on a pending axis.** That move runs at the check's slow max speed until it stops. Only AZ/ALT are
  affected, because RA/DEC GoTos set their own speed. Restoring the speed mid-deceleration risks an AccelStepper
  overshoot, so it was not done.
- **Formatting** is still by hand (no clang-format v12 here).
