# Task 1 review: driver check core + Settings > Drivers page

Reviewed commit 3a9ed82 (package diff) against `task1-core-ui.md` and `design.md`. Read-only, gate not run.

## Verdict 1: spec compliance — PASS (one justified deviation)

Met:
- Enum, `DriverAccum`, `decodeDriver`, `DriverPort`, `DriverCheck` signatures match the brief.
- Priority order matches design.md: NoUart > ShortA > ShortB > Overtemp > DrvErr (bit1|bit2) > Reset > Open* > Hot > NoSample > Ok.
- Open load: `n >= 2 && flagged*2 >= n`, per coil; both give OpenAB. Samples with stst or stealth are skipped for open-load; `orBits` takes every sample. Counters saturate at 255.
- Sequencer: Begin(testSteps 0 -> NotFitted) -> GSTAT (fail -> NoUart, no move, no chopper) -> IFCNT n0 -> chopper(true) -> IFCNT n1 (fail or `!= uint8_t(n0+1)` -> NoUart, Finish restores chopper) -> +steps leg -> -steps leg -> Finish (restore, decode). Refused move -> Unknown with restore. Failed DRV read -> NoUart at the end. Order RA, DEC, AZ, ALT; Focus never touched. 15 s per-leg timeout with `int32_t(now - legFrom) < 15000`. Cancel restores the chopper only if it was set. `step()` while idle does nothing.
- One port call per step, traced path by path. Begin->Gstat, Sample->Out and Sample->Finish each make one counted call (moving/testSteps excluded). The NotFitted tail call lands in one first action of the next axis. The `run()` helper asserts it on every step.
- UI: `MountSnapshot` fields, `Kind::DriverCheck`, `Screen::Drivers`, Settings row after Network (`kDriversRow`, Back last), 18 TextIds EN+TR ASCII. Rows RA, DEC, AZ, ALT (axis ids 0,1,2,4). Knob clamps. Footer is "Testing <axis>", `DS %08lx G %x`, or the hint for Unknown/NotFitted. Click: lock -> BeepError + message, no action; else `DriverCheck`. Click while checking -> `Stop`. Long press -> Settings at the Drivers row.
- Widths: the longest row is "DEC" + "Surucu hata" = 14 columns (limit 19). Footer text is at most 15 columns (limit about 21). The tests assert zero canvas violations in EN and TR for every word.
- No test list to update (pio globs `test_core`).

Changed:
- Header text is `DRIVERS` / `SURUCULER` (brief: "Drivers"). It matches every other header (SETTINGS, NETWORK). Justified, reported by the implementer.
- All non-idle states use `MsgStopFirst`, not distinct moving/tracking/parked messages. The brief says "where one fits"; this matches `optionLock` rows 2/3. Fine.

Extra unrequested work: none (the defensive clamps in `renderDrivers` are tiny).

## Verdict 2: code quality — approved, Minor findings only

No Critical, no Important.

State machine walk-through, every path:
- Chopper restore: set only at Phase::Chopper (`_chopper = true`). Restored in Finish (all exits after the chopper write: IFCNT fail, refused, DRV fail, normal, timeout) and in `cancel()`. Gstat and Ifcnt0 failures never set it. No leak found.
- Timeout: unsigned subtraction cast to int32 and compared to 15000. Correct across the 2^32 wrap (see test gap below).
- No stuck state: every Sample iteration either returns after a read with the timeout bounding it, or advances the phase. `next()` ends with `_running = false`.
- A failed GSTAT read becomes NoUart and starts no move.
- `step(p, nowMs)` recursion in Begin is at most 4 deep.

### Findings

- `firmware/src/core/DriverCheck.cpp:109` Minor: the `return step(p, nowMs)` tail call exists only because `const uint8_t ax = axis();` is hoisted above the loop and goes stale after `next()`. Move `ax` inside the `while` (or re-read it) and use `break`: no recursion, no "at most 4 deep" caveat.
- `firmware/src/core/DriverCheck.cpp:61-77` Minor: the constructor and `start()` repeat the same four-line reset (`_res/_raw/_gstat`, Focus = NotFitted). Have the constructor call `start(0)`-style shared private `reset()`, or init in one place.
- `firmware/src/core/DriverCheck.cpp:68` Minor: `start(uint32_t)` ignores its argument (dead parameter). It is brief-mandated, so keep it; say so in a comment or drop it in Task 2 if the adapter does not need it.
- `firmware/src/core/ui/UiScreens.cpp:752` Minor: the result word is found by `TextId::DrvUnknown + health`, which relies on two enums staying in the same order, with only the test as a guard. Add `static_assert(TextId::DrvShortB - TextId::DrvUnknown == DriverHealth::ShortB)` style check next to the mapping. The clamp `h <= ShortB ? h : 0` is a second silent guard.
- `firmware/src/core/ui/UiController.hpp:5` Minor: `#include "core/DriverCheck.hpp"` pulls `DriverPort`/`DriverCheck` into every UI includer, but only `UiScreens.cpp` needs `DriverHealth::Unknown/NotFitted/ShortB`. Include it in `UiScreens.cpp` instead.
- `firmware/unit_tests/test_core/test_driver_check.cpp:356` Minor: the timeout test starts the clock at 1000, so the signed-difference wrap (the constraint named in the brief) is not tested. Add a run that starts with `now` near `0xFFFFFF00` and crosses 0.
- `firmware/unit_tests/test_core/test_driver_check.cpp:153` Minor: `FakePort::readIfcnt` always succeeds. Failure of the n0 read and of the n1 read (no reply) is untested; only a mismatch is. Add an `ifcntOk` flag with two cases (n1 failure must also restore the chopper).
- `firmware/unit_tests/test_core/test_driver_check.cpp:327` Minor: the refused-move test refuses the first leg only. The implemented behavior that a refused back-move gives Unknown (and leaves the axis displaced by +steps, discarding the samples) is untested and arguably surprising. Cover it, or report the decoded result instead of Unknown.
- `firmware/unit_tests/test_core/test_driver_check.cpp` Minor: no sequencer test where the axis never reports moving (`legPolls = 0`) to prove the NoSample path end to end.

## Cannot verify (Task 2 / not run)

- Gate, clang-format and -Werror/-Wshadow/-Wpedantic on the native build were not run (read-only). The implementer reports gate green with 590/590 tests.
- `DriverPort` has no way to halt an axis. On a leg timeout the sequencer only "ends the leg"; the axis may still be moving, and the next `startMove` could be refused (giving Unknown) or compound. Task 2's `startMove` needs to define that, or the port needs a stop.
- A real `startMove` followed immediately by `moving()` must already read true. Otherwise every leg has 0 samples and every healthy axis shows "No data".
- Real `setTestChopper` must be exactly one accepted UART write, or the "IFCNT advances by exactly 1" proof will flag good drivers as NoUart.
- UI/STOP interaction depends on what the adapter reports as `state` during the check:
  - If the test move shows as Jogging/Slewing, `applyClick` takes the global stop path first (STOP, BeepLong, back to Status), `renderDrivers` never draws the "Testing X" footer (`moving()` shows the bar), and `list()` hides the fifth row.
  - If it shows Idle, long press leaves the page with the check still running, and other screens can start motion in the background. The adapter must cancel the check on any other motion command.
- The click-while-checking path pushes `Stop` without `stop()`'s beep, "Stopped" transient or Status redirect. This matches the brief; confirm on the bench.
