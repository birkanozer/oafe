# Driver check: design

Approved with the user 2026-11-28 (placement, test move, branch base, bench state).

## Why

On the bench the DEC and ALT motors buzzed from the first step; a swap test showed the fault follows the motors
(coil or cable). The firmware never noticed: after boot nothing reads TMC2209 state back
(`plans/archive/adjust-per-axis/stall-investigation.md`, item 1). This adds a check the user runs from the LCD that names
the faulty coil.

## User decisions

- Lives in **Settings > Drivers**, a new row after Network, modelled on the Network page. No status-screen fault.
- A **short out-and-back test move** per axis is acceptable, through the normal step-move path, in spreadCycle for
  the move, then the configured chopper mode is restored.
- Branch `feature/driver-check` stacked on `feature/adjust-per-axis` @ 27179f4 (worktree
  `.claude/worktrees/driver-check`); rebase on `dev` once adjust-per-axis ships.
- Bench: DEC and ALT are still wired as when they buzzed, so the page should name the fault there. Limitation told
  to the user: a crossed coil pair reads OK; only open or shorted coils are named.

## What is read (TMC2209 datasheet)

- `GSTAT` (0x01): bit0 `reset` (IC reset since last clear: config lost), bit1 `drv_err` (driver shut down by
  overtemp or short, latched), bit2 `uv_cp` (charge pump undervoltage). Write 1 to clear.
- `IFCNT` (0x02): +1 per accepted UART write, wraps at 255. Used to prove the spreadCycle write landed.
- `DRV_STATUS` (0x6F): bit0 `otpw`, bit1 `ot`, bit2 `s2ga`, bit3 `s2gb`, bit4 `s2vsa`, bit5 `s2vsb`, bit6 `ola`,
  bit7 `olb`, bits16-20 `cs_actual`, bit30 `stealth`, bit31 `stst`.
- Open load (`ola`/`olb`) is only meaningful in spreadCycle while moving; it can flicker, so it is debounced: a coil
  is open when its flag is set in at least half of the valid samples and there are at least 2 valid samples. A
  sample is valid for open-load when `stst` = 0 and `stealth` = 0 (gate on the register, not firmware state).
- "No UART" = a read failed (TMCStepper `CRCerror` set, or no reply), or IFCNT did not advance by exactly 1 around
  the spreadCycle write.
- At boot, after each UART driver is configured, GSTAT is cleared (guarded), so a later `reset` means the driver
  re-initialised (power dip) and lost its configuration. The check reports it and does not clear it.

## Result per axis (priority, highest first)

`NoUart` > `ShortA`/`ShortB` (s2ga|s2vsa / s2gb|s2vsb, any sample) > `Overtemp` (ot) > `DrvErr` (GSTAT drv_err or
uv_cp) > `Reset` (GSTAT reset) > `OpenAB` / `OpenA` / `OpenB` > `Hot` (otpw) > `NoSample` (fewer than 2 valid
samples: coil state unknown) > `Ok`. Also `Unknown` (not run yet), `NotFitted`, `Testing`.

## Shape

- `core/DriverCheck.{hpp,cpp}` (pure, native-tested): the decoder (`DriverAccum` + `decodeDriver`) and a sequencer
  (`DriverCheck`) driven by a small port interface. The sequencer does at most one UART transaction per `step()`
  call, so `loop()` is never blocked for more than one SoftwareSerial transaction (~ a few ms at 19200 baud).
- `Mount` implements the port for RA, DEC, AZ, ALT (Focus excluded), guarded `#if BOARD == BOARD_STM32_MKS_ROBIN_E3`,
  and calls `step()` from `Mount::loop()`. Register reads happen only there, never in the stepper ISR.
- UI: `MountSnapshot` gets per-axis health + raw values + a running flag; `UiAction::Kind::DriverCheck` starts it;
  STOP cancels it (restores the chopper mode). Settings > Drivers page: header, four axis rows (RA, DEC, AZ, ALT)
  with the result word, knob selects a row, footer shows the selected axis' raw `DRV_STATUS`/`GSTAT` in hex when
  not testing; while running the mount reports Jogging, so the STOP bar shows and a click is the global STOP
  (cancels the check). Click runs the check, long press goes back.
- Locks: the check runs only when the mount is Idle; a boot driver fault (faultCode 1-3) does not lock it, so a
  silent driver reads No UART. Other states show the existing "stop the mount first" message.
- Test legs: 150 full steps out and back to the saved start, at 50 full steps/s, in spreadCycle; previous max speed
  and chopper restored once the axis stands still. A driver showing GSTAT.reset is not written or moved (its
  registers are at reset defaults). GSTAT.reset and drv_err are reported until reboot.
