# Task 2: Mount port, adapter wiring, boot GSTAT clear, docs

Repo worktree: `<repo>\.claude\worktrees\driver-check`, branch `feature/driver-check`.
Consumes Task 1's `core/DriverCheck.hpp` (DriverPort, DriverCheck) and the snapshot/action fields it added.
Read `plans/driver-check/design.md`, `firmware/CLAUDE.md`, and
`plans/archive/adjust-per-axis/stall-investigation.md` (exact driver setup lines, ISR facts, pins).

## Goal

On the Robin E3 build (`[env:robin_e3]`, config `Configuration_local_examples/Configuration_local_robin_e3.hpp`),
Settings > Drivers runs a real check: RA, DEC, AZ, ALT TMC2209s over their SoftwareSerial half-duplex UARTs.

## Requirements

1. **Port in Mount.** Implement `core::DriverPort` for axis ids 0 RA, 1 DEC, 2 AZ, 4 ALT (3 Focus → testSteps 0),
   only for drivers that are `DRIVER_TYPE_TMC2209_UART` and fitted; a driver that failed the boot UART test
   (`_driverFault` RA/DEC, `_azDriverFailed`, `_altDriverFailed`) → readGstat returns false (NoUart), never moves.
   - Reads via TMCStepper (`GSTAT()`, `IFCNT()`, `DRV_STATUS()`); a read is failed when `CRCerror` is set after it
     (check the TMCStepper copy in `firmware/.pio/libdeps/robin_e3/TMCStepper` for the exact member/semantics) or
     the value is 0xFFFFFFFF for DRV_STATUS.
   - `setTestChopper(axis, true)` = `en_spreadCycle(true)`; `false` = the axis' configured mode (the same expression
     its setup uses: `*_UART_STEALTH_MODE`; AZ/ALT stealthChop). Keep TPWMTHRS untouched.
   - `startMove` uses the same call as the UI MoveSteps path (`moveStepperBy`), so enable pins, refusals and the
     DEC/RA microstep switch come for free. `moving(axis)` from the axis stepper's running state.
   - `testSteps`: about 1° of axis motion in the units `moveStepperBy` takes, at least ~100 full steps of motion so
     several DRV_STATUS samples land while moving, at most ~2°. State the chosen numbers per axis in the report.
2. **Run it from `Mount::loop()`** (never from `interruptLoop()` or any ISR): `step(port, millis())` each pass.
   Expose start/cancel/result accessors the adapter needs. Verify no TMC UART traffic can happen from an ISR and
   that `loop()` is the only caller context of the existing runtime driver writes (microsteps etc.), so check reads
   never interleave with another transaction.
3. **Boot GSTAT clear**: at the end of each UART driver's configuration in the Robin E3 branch, write GSTAT = 0b111
   (clear reset/drv_err/uv_cp) so a later `reset` means the driver re-initialised.
4. **Adapter** (`firmware/src/adapters/UiMountAdapter.*`): `fill()` copies health/raw/gstat/running/axis from the
   mount (no UART reads in fill); `apply()` handles `Kind::DriverCheck` (start) and makes `Kind::Stop` also cancel
   a running check.
5. **Guards**: every upstream-file change wrapped `#if BOARD == BOARD_STM32_MKS_ROBIN_E3` (and the TMC2209_UART
   driver-type checks already used around those drivers), minimal diff. Native build (`env:native` builds
   `core`, `ports`, `adapters`) must still compile.
6. **Docs**: `docs/wiring.md` (short "Driver check" note per TMC socket: what Open A/B means, coil A = pins 1-2 /
   B = 3-4 per the socket order there, crossed pairs read OK), `README.md` (one line under the LCD/settings
   features), root `CHANGELOG.md` `[Unreleased]` Added entry.

## Checks

- `bash tools/gate.sh` passes (native tests + robin_e3 build). Paste the tail lines in the report.
- Report the flash/RAM delta from the robin_e3 build output vs before the change.
- Do not flash; the controller does the bench test.

Commit `feat(firmware): tmc2209 driver check on the robin e3`.
