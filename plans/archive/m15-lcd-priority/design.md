# m15-lcd-priority: the Drive LCD has priority over LX200 moves

Source: user 2026-12-11 ("the Drive LCD always has priority"), spec `plans/m12-prime-phone/plan.md` "Later: t06",
research `.progress/20261219_0050_m15-lcd-priority/agent-research.md` (local). Branch `feature/m15-lcd-priority` on
top of `feature/m08-lcd-network` (contains m03): `:XU#` field 20 follows m08's field 19 (t06: 21 `lcd` and 22 `lcdn` after dev's 18 pmEpoch, m03's 19 stops, m08's 20 nets). Reaches `dev` only after m08.

## Outcome
While a move started from the Drive's LCD runs, no phone, Stellarium, tool or Link run can start or steer motion;
every STOP still works. The phone says why ("The mount's LCD is in use").

## Design
1. **Who started the move (Drive, OAFE's own `adapters/UiMountAdapter`).** A flag set in the LCD branch of
   `lcdUiUpdate` -> `UiMountAdapter::apply`/`moveAngle` for the four LCD motion kinds: GoTo, Go home, Adjust step
   moves (MoveAngle) and the driver check. Not in `moveAngle` itself (`:XCM` shares it). Not set by Track on, the boot
   auto-track, Supply Auto or the Focus page (Focus is an `:XNF` order for the Link, not Drive motion).
   **Start latch:** the mount snapshot lags one tick, so the flag clears only after the mount has been seen moving
   and then not moving (`state()` Idle, Tracking, Parked or Fault: a GoTo that ends in tracking counts as ended), or
   500 ms after the start with no motion seen (a step too short to show). **STOP clear (ruling 2026-12-19):** only `:Q#` (stop all) and the LCD's own STOP clear it directly; `:Qe/:Qw/:Qn/
   :Qs/:Qa/:Qq` and `:XSQ` pass but leave it to the motion rule (a jog release after a refused jog must not hand control
   back while the LCD move runs). The flag is evaluated inside the same `fill()` that builds the `:XU#` reply, so the reply that first shows
   the slew ended also shows `lcd=0`: the Link's automatic Centre after an LCD GoTo is never refused (test it).
2. **One gate (Drive, upstream `MeadeCommandProcessor::processCommand`, guarded `#if OAFE_STM32`).** Before
   dispatch, a pure classifier (OAFE core, host-tested) maps the command to pass or a canned refusal, one gate for
   USB, the Link UART and WiFi. Refused while the flag is set (handler lines from the research file):
   | Command | Refusal |
   |---|---|
   | `:MS#` | `1LCD in use#` (the gate's own literal; the `GotoVerdict::LcdInUse` mirror was dropped in the final review: nothing produced it) |
   | `:MXr/d/z/l/f<steps>#` | `0` |
   | `:MT1#` | `0` |
   | `:MAA#` | `0` (the gate answers before the parser's hard-coded `1`) |
   | `:MHR*`, `:MHD*` (hall auto-home) | `0` |
   | `:XCM<a>,<size>,<rate>#`, `:XCR<a><+/-><r>#` | `0#` |
   | `:XSX<speed>#`, `:XSY<speed>#` with a non-zero speed (manual RA/DEC run), `:XSM1#` (arming a manual run stops all slewing: a start, not a STOP; final review) | nothing (silent commands) |
   | `:Me/:Mw/:Mn/:Ms`, `:MG*`/`:Mg*` guide pulses, `:MAZ`/`:MAL<arcmin>`, `:hF#`, `:hP#`, `:FM<steps>`, `:F+#`, `:F-#` | nothing (silent commands) |
   Never refused: `:Q#`, `:Qe/:Qw/:Qn/:Qs/:Qa`, `:Qq`, `:MT0#`, `:XSQ<axis>#`, `:XSX`/`:XSY` with speed 0 (the manual
   run's STOP; "0", "0.0", "+0", "-0" or empty, read as the handler reads it), `:FQ#`, every read (`:G*`, `:D#`,
   `:XU`, `:XCA/CI/CL/CG/CD/CN`), every setting (`:XCS`, `:S*`, `:XS*` other than `:XSX`/`:XSY` with a speed and `:XSM1`; `:XSM0` included), `:XN*`, `:XHC/:XHS/:XHP`,
   `:CM`. Anything not in the refused table passes (refuse-list, not allow-list, so a new STOP form is never caught).
   **Drift guard:** a native test runs every command of both lists through the real parser and the classifier.
3. **`:XU#` field 21 `lcd`** (0/1), appended; a missing field reads 0 (older Drive).
4. **Link.** Parse field 21. A Link run that moves the mount (automatic alignment, Centre on target, Keep centred,
   guiding) treats `lcd=1` like any other move: guiding pauses and resumes after the settle time; alignment and
   Centre end with the reason "LCD in use" instead of a generic failure; the arbiter passes `1LCD in use#` through.
5. **Page.** `parseXu` reads `lcd`; a banner "The mount's LCD is in use" while it is 1; `MS_REPLY` maps the new
   refusal; five languages; wiki shots re-rendered where the banner shows.
6. **Docs.** `docs/lx200-extensions.md` (field 21, the refusal replies), the wiki pages for the LCD and the phone
   page, CHANGELOG.

## Rulings (main loop, 2026-12-19)
- One pre-dispatch gate, not 17 handler guards (smaller upstream diff, one place to test).
- The flag covers the four LCD motion kinds only; tracking and focus are not "moves" here.
- Start latch 500 ms; `:Q#` and the LCD's STOP clear the flag at once, other STOP forms do not (2026-12-19).
- `:XSX`/`:XSY` with a non-zero speed refused while the flag is set, silent; speed 0 is a STOP and passes (2026-12-19).
- Out: an LCD refusal while a phone move runs (the reverse direction), any timeout that hands control back mid-move.

## Rulings after the t02 review (main loop + advisor, 2026-12-19)
- **`:XU#` field 22 `lcdn`**: a counter of LCD-move starts (incremented where the flag is set, reported from the same
  `fill()`, wrapping like field 19 `stops`; absent = old behaviour). Polling alone misses an LCD step that starts and
  ends between two `:XU#` reads, and a refusal counter would miss an LCD step that refused nothing.
- **The Link stamps it** like `stops`: at a run's gate read; `lcd=1` then, or a changed `lcdn` afterwards, means
  "lcd": checked in `waitStill`, `alignGate`, `moveAltAz` and `refusedWhy`; never `:XHS` after a changed count; no
  `:Q#`. Guiding: `lcd=1` or a changed count pauses and resumes (never Failed), also during a nudge.
- **Directional stops during an LCD move** (changed after the Opus re-review): they always act. `:Qe/:Qw/:Qn/:Qs`,
  `:Qa`, `:XSM0` (every `:XSM` form but `:XSM1`) and `:XSX0/:XSY0` pass the gate; a phone's jog release may cut an axis of an LCD GoTo
  (`Mount::stopSlewing` stops that RA or DEC axis, and any direction ends a driver check), accepted: a swallowed STOP
  is worse (a jog or manual run left running with nobody controlling it). Only `:Q#` and the LCD STOP clear the flag.
