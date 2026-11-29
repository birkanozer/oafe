# Task 1 report: driver check core + Settings > Drivers page

Status: DONE_WITH_CONCERNS (small interpretation notes below).

## Built

- `firmware/src/core/DriverCheck.hpp/.cpp` (new): `DriverHealth`, `DriverAccum`, `decodeDriver`, `DriverPort`,
  `DriverCheck` exactly as the brief's signatures. The sequencer is a phase machine (Begin, Gstat, Ifcnt0, Chopper,
  Ifcnt1, Out, Sample, Finish); each phase makes at most one port call and returns, non-UART transitions loop on.
  Axis order RA, DEC, AZ, ALT; Focus (3) is `NotFitted` and never touched. Leg timeout 15 s (signed millis difference).
- UI: `MountSnapshot` drv fields, `UiAction::Kind::DriverCheck`, `Screen::Drivers`, Settings row "Drivers" after
  Network (`kDriversRow`, Back stays last), `driversLock()`, `renderDrivers()`, 18 new `TextId`s (EN + TR, ASCII).
  The page reuses `list()`, `row()`, `footer()`, `FootCheck` and `MsgStopFirst`; result words map by
  `TextId::DrvUnknown + health` (same order as `DriverHealth`).
- Existing tests adjusted for the new Settings row (`SettingsFromTable`, `NetworkRowSitsAboveBack` renamed
  `NetworkRowSitsAboveDrivers`).

## Files

New: `firmware/src/core/DriverCheck.hpp`, `firmware/src/core/DriverCheck.cpp`,
`firmware/unit_tests/test_core/test_driver_check.cpp`.
Changed: `firmware/src/core/ui/UiController.hpp/.cpp`, `UiScreens.cpp`, `UiText.hpp/.cpp`,
`firmware/unit_tests/test_core/ui/test_ui_flows.cpp`, `test_ui_controller.cpp`.
No list to update: pio picks up every `.cpp` in `test_core`.

## Tests

RED (tests written first, no implementation):
`PATH="$PWD/.tools/mingw64/bin:$PATH" .venv/Scripts/pio.exe test -e native -d firmware -f test_core`
-> `unit_tests\test_core\test_driver_check.cpp:4:10: fatal error: core/DriverCheck.hpp: No such file or directory`,
`native test_core ERRORED`.

After the implementation one UI test failed (my own test bug: `drivers()` called from Settings instead of Status);
fixed. GREEN:
`================ 590 test cases: 590 succeeded ================`, no warnings.

Gate: `bash tools/gate.sh` -> exit 0, native 590/590, robin_e3 build SUCCESS (RAM 16.9 %, flash 64.2 %).

Coverage of the brief: decoder priorities (every decoded value), debounce (1/4 Ok, 2/4 OpenA, n<2 NoSample),
stst/stealth ignored for open-load but short bits counted, saturation; sequencer order and Focus untouched, one UART
call per step (asserted in the `run()` helper), exact call sequence out-and-back, IFCNT mismatch / +2 / wrap,
GSTAT failure (no move, no chopper), refused move, failed DRV read, 15 s timeout, cancel (restore, Unknown, no
more calls), NotFitted, raw values, reset not cleared. UI: row opens page, every word EN and TR with no canvas
violations, knob selection and raw hex footer, click starts, click while checking = Stop, locks (tracking, parked,
fault), moving click = normal stop, long press back to the row.

## Self-review

- Brief complete; nothing extra built. `start(uint32_t)` ignores its argument (signature kept for Task 2).
- `step()` tail-calls itself once when an axis is NotFitted so the next axis acts in the same step (at most 4 deep).

## Concerns / interpretations

- Header text is `DRIVERS` (TR `SURUCULER`), uppercase like every other header (`SETTINGS`, `NETWORK`); the row is
  `Drivers`. The brief wrote "Drivers".
- A locked click pushes `BeepError` like the other locks (plus the footer message); it emits no `DriverCheck`.
- Click while `drvChecking` pushes only `Stop` (plus the click tick) and stays on the page. If the snapshot reports the
  test move as Jogging/Slewing, the existing global STOP path takes the click first (Stop, BeepLong, back to Status).
  Task 2 should decide what state the check's moves report.
- Both shorts at once report `ShortA`.
- A refused back-move (leg 2) also ends as `Unknown`.
- clang-format is not installed here: formatted by hand to the 140-column style, not machine-checked.

## Fix round: read retry and review cleanups

Status: DONE_WITH_CONCERNS.

Change (core only, plus callers):
- `DriverCheck`: a failed port read (GSTAT, IFCNT n0, IFCNT n1, DRV_STATUS) is retried once on the next `step()`
  (`lost()` + `_retry`, still one port call per step). A good read clears the pending retry. IFCNT n1 mismatch is not a
  failed read and is not retried. DRV_STATUS: one failed sample is skipped, two in a row give NoUart.
- One private `reset()` shared by the constructor and `start()`; `start()` lost its unused argument (Mount.cpp caller updated).
- `step()` reads `ax` inside the loop; the NotFitted tail-call recursion is gone.
- `DriverCheck.hpp` include moved from `UiController.hpp` to `UiScreens.cpp` (nothing else needed it).
- `UiScreens.cpp`: static_asserts tie every `TextId::Drv*` result word to its `DriverHealth` value.

Tests (test_driver_check.cpp): FakePort gained one-off failure knobs (gstatFails, ifcntSkip/ifcntFails, drvFailMask,
refuseBack). New: single failure recovers (GSTAT, IFCNT n0, IFCNT n1, DRV sample), two consecutive failures give NoUart
(GSTAT, IFCNT n0 without chopper change, IFCNT n1 with chopper restored, DRV), two DRV failures apart are skipped, refused
back-move, timeout across the millis wrap (start 0xFFFFFF00), NoSample end to end (axis never moving). The permanent-GSTAT
test now expects two reads. Red run before the code change: 8 failed (the retry tests), the rest already passed.

Command: `bash tools/gate.sh` from the worktree root, exit 0.

Output tail:
```
================ 602 test cases: 602 succeeded in 00:00:16.253 ================
robin_e3       SUCCESS   00:00:10.879
```

Concern: the retry cannot help a deterministic reject. IFCNT 173/174 give CRC 0 every time, so if n0 or n1 is 173/174 the
retry fails the same way and the axis still reads NoUart (a rerun changes IFCNT, so it clears). It only fixes transient bad
replies. Not bench-tested.

## Fix round 2: unreadable IFCNT skips the write proof

Change: an IFCNT read (n0 or n1) that still fails after its retry no longer gives NoUart (GSTAT was already read fine on
that axis). The write proof is skipped (`_noProof`) and the test move goes on, with the chopper set and restored as usual.
If n0 is unreadable the n1 read is skipped too. A real mismatch (both reads OK, n1 != n0+1) is still NoUart.

Tests: the two "two failed IFCNT reads are NoUart" tests became "unreadable IFCNT before / after the chopper skips the
proof and still tests" (result Ok, both moves made, chopper restored last). Red before the code change: those 2 failed.

Command: `bash tools/gate.sh` from the worktree root, exit 0.

```
================ 602 test cases: 602 succeeded in 00:00:18.022 ================
robin_e3       SUCCESS   00:00:14.383
```

Concern: with the proof skipped, a lost chopper write on that axis (IFCNT 173/174 only) goes undetected; the check
then runs in the configured chopper mode (open-load flags are less reliable in stealthChop). Rare (about 2 in 256 axes).
