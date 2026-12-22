# Bench test plan

One test plan for the hardware, current to v0.19.0-beta.1, grouped by area. It collects the bench checklists of every
release from Slice 1 on; nothing has been bench-tested since about v0.4, so **nothing marked `[ ]` here has been
confirmed on hardware** (host tests, builds and the phone page on the mock only). Tick a check `[x]` with the date when
it passes on the bench (e.g. `[x] 2026-12-10`); a check that fails becomes a bug in `BACKLOG.md` (and stays `[ ]` here
until the fix passes). Tags like "since v0.18" say where a check came from. Unless stated, flash OAC Motus (the mount controller) and OAC Iris (the camera module)
together from the same release. The first-night order under the sky is in [first-night.md](first-night.md).

## Before you start

- Never flash without the board on its 12/24 V supply: the ST-Link alone back-powers it at ~2 V.
- Tooling: `.venv/Scripts/pio.exe` fails in this checkout ("uv trampoline failed to canonicalize script path"); use
  `.venv/Scripts/python.exe -m platformio` until the shim is reinstalled. Native tests need MinGW on PATH
  (`tools/gate.sh` puts it there).
- USB transmit on the bench board is dead (BACKLOG Debate): run LX200 checks over USART2 (PA2/PA3, USB-UART adapter at
  115200) or over Iris.
- [ ] Re-probe over SWD with the supply on: target voltage ≈ 3.3 V.
- [ ] First install with the loader: write `motus-robin_e3-full.bin` at `0x08000000` over the ST-Link (see
      [Loader and Motus updates](#loader-and-motus-updates)). A custom app alone: `cd firmware/motus &&
      ../../.venv/Scripts/pio.exe run -e robin_e3 -t upload` (goes to `0x08004000`).
- [ ] Re-attach the ST-Link over SWD after the first boot: JTAG is remapped off at the top of `setup()`, SWD must still
      work; if not, recover with connect-under-reset.
- Debug build (store and UART evidence): copy the example config to `firmware/motus/Configuration_local_robin_e3.hpp`,
  add `#define DEBUG_LEVEL (DEBUG_INFO|DEBUG_EEPROM|DEBUG_STEPPERS)` (default `DEBUG_NONE`, `Configuration_adv.hpp`),
  build and upload `robin_e3`. The log goes to USB Serial at 19200; LX200 replies are muted on USB in this build, so run
  LX200 checks over Serial2 (USB-UART, 115200).
  - [ ] The boot log names the active store: `[EEPROM]: STM32: Using AT24C32 (I2C)` or `flash emulation`.
  - [ ] The boot log has `[STEPPERS]: UART connection to RA driver successful.` and the same for DEC (Mount.cpp:451).
        `:XGMS#` is no evidence (compile-time strings). The motor holds noticeably softer than at VREF current.
- Iris USB console (wiki Advanced Usage; disconnect the camera module's Mini-360 first): `status`, `update check`, `log`.
  - [ ] Opening the port with `tools/oac_console.py` does not reset the ESP32 (a terminal that toggles DTR/RTS may).
- Iris self-test build: prints `ST HEALTH`, `ST PASS ...` and `ST NOTE` lines (used below).

## Motus board and LCD

- [ ] Driver enables at boot: measure the RA/DEC/Z/E EN pins and motor current at boot, before and after driver config.
      Z and E EN read HIGH (disabled). With a TMC UART wire unplugged that axis stays disabled
      (`UART_CONNECTION_TEST_TXRX 1` in the example config), not running on VREF current.
- [ ] Z socket pins (PC14/PC15/PB8) on the real `_0003` board.
- [ ] Release build (default `robin_e3`, no debug output, LX200 on USB): USB serial at 19200 answers `:GVP#` and
      `:GVN#`; `:SY` sync (21 chars) gets a `1`/`0` reply. Blocked while USB transmit is dead.
- [ ] The same `:GVP#` over USART2 (PA2/PA3) with a USB-UART adapter at 115200.
- [ ] USART2 network commands with a USB-UART adapter (since v0.5): `:XNM1,2,-60#`, `:XNI…#`, `:XNNMy iPhone#`, `:XNG#`;
      the LCD page shows Hotspot, then No Iris after 5 s.
- [ ] USB-C serial cable: continuity in both plug orientations, 220 ohm.
- LCD: stock 12864 on "Ender-3 EXP1" (`docs/wiring.md`), supply off while plugging in.
  - [ ] Boot: the status screen appears. Blank or garbled: check the cable key, try a slower U8g2 SPI bus delay (the
        ST7920 at 3.3 V logic is the known risk).
  - [ ] Knob: one detent = one step in the right direction (else `ENCODER_INVERT` or counts per detent). Settings >
        System > Knob invert flips it.
  - [ ] Buzzer beeps on click.
  - [ ] Fast path: click the alert, set date and time, GoTo unlocks.
  - [ ] GoTo a star, confirm: ARRIVED then TRACKING; centre it, Point > SYNC.
  - [ ] Menu, bars and the options cell (v0.20, Motus board and LCD, no phone):
    - [ ] Power-up bars in order: `SET DATE & TIME`, then (after the fast path) `SET SITE`, then `SET HOME`; a click on
          `SET SITE` shows the stored latitude with N/S selected, one click, the stored longitude, one click: the bar
          moves on to `SET HOME` (the site counts); a click on `SET HOME` opens Adjust.
    - [ ] The menu has six rows and scrolls to Status: Track here and Point tagged `(home)` before home is set; the
          fourth row reads Set home (opens Adjust), after Set home all it reads Go home (moves home); Status returns to
          the status screen. Moving: STOP on row 0, four rows over the STOP bar, a click stops.
    - [ ] Adjust (m33): the strip reads `RA DEC AZ ALT FOCUS ≡` (FOCUS only with Iris connected), nothing cut off. The page
          opens in Axes (footer `click:pick hold:menu`): a turn moves the inverted cell both ways, stops at both ends and
          moves no motor; on `≡` (three dark lines on light) Set home / Go home are listed and a click opens the options
          (Axis, Set home, Set home all, Go home, Back: no Step row). Click on an axis: Step (the `Step` line inverted,
          footer `click:move hold:axes`): a turn changes the size, stops at the list ends, no motor moves. Click: Move
          (`Pos` inverted, `click:step hold:axes`): a turn moves the axis one size per detent, both directions; click
          goes back to Step, a change there shows on the next move. Hold in Step or Move: Axes; in Axes: the menu. STOP
          (a click or a hold while it moves) in each of the three states stays in that state. Set home returns to Axes on
          `≡`; reopening the page starts in Axes on the axis last selected. Unplug the link cable while FOCUS is selected,
          in each state: within ~5 s FOCUS leaves the strip and the page is in Axes on `≡`.
    - [ ] Screen saver: from Settings, wait 2 min, turn the knob: the status screen, not Settings or the menu.
  - [ ] Park: PARKING screen; click: STOP works mid-park.
  - [ ] Setup screen shows the Polar alt row; Settings > Drivers shows its footer (since v0.11).
  - [ ] Splash (since v0.18): shown after power-on, the reset button and an update; not after a watchdog reset, nor after
        a long press on REBOOTED. The boot splash of a custom build says Custom build.
  - [ ] Start track On (Settings > System): the mount tracks after a power-up.
  - [ ] Boot with Iris (v0.20, Own WiFi Auto, a saved hotspot with internet): splash, then **Connecting to Iris**,
        then the status screen within ~15 s with the clock set by Iris by itself (SET DATE & TIME clears, SET SITE
        shows). Press the reset button with Iris left on: Iris sets the clock again within a few seconds
        (no phone). A clock set from the phone or the LCD is never overwritten. No Iris (cable out): Connecting to
        Iris for 15 s, then the status screen with SET DATE & TIME as before; a click during it skips at once.
- [ ] ALT on the E socket answers at boot (no DRIVER FAULT) and moves in Adjust; AZ and ALT quiet while moving
      (stealthChop at all speeds) (since v0.4).
- [ ] Supply row offers 12/15/20/24 V (and Auto).
- [ ] Focus fallback on Motus (ULN group B), only if used: before wiring the ULN2003 meter PC10 (EXP2 7), it may be
      the board's SD-card detect line; then coil order and direction, coils cold when idle.
- Supply sense (J8 divider: 100k from the supply after the fuse, 10k to GND, 1 %):
  - [ ] PA1 stays below 3.3 V at the highest supply.
  - [ ] The shown `Auto` voltage against a meter on the power bank (15 V) and the wall adapter (20 V); set
        `SUPPLY_SENSE_CAL` if it is off by more than ~0.3 V.
  - [ ] Auto switches 15 <-> 20 within a few seconds while idle or tracking, waits during a slew; `Auto --` without the
        plug.
- LCD languages:
  - [ ] Official image: Settings > Language offers five languages; switch EN <-> TR; Deutsch, Espanol, Francais render.
  - [ ] Custom builds: once with `OAC_LCD_LANG1 fr` / `OAC_LCD_LANG2 de`, once with `OAC_LCD_LANG2 none`: every
        screen, accents drawn, nothing cut off, no Language row with one language.
- LTO build (since robin-size; LTO also inlined the weak init hooks, clock and tick):
  - [ ] The board boots, both serial ports run at their baud, the LCD clock ticks in time.
  - [ ] Tracking for 10 min (RA steps steady, no stalls); slews on all four axes with STOP mid-slew.
  - [ ] The knob (all EXTI lines), the buzzer (TIM4), TMC UART reads on every driver (Settings > Drivers check:
        SoftwareSerial on TIM7), USB and Iris serial both answering under load, the AT24C32 on I2C.
  - Optional, size: `-Os` + LTO would bring robin_e3 to ~139 KB; only with the tracking and slew checks above.
- [ ] Motor heat: touch-check DEC after a long session (since v0.11).

## Motus motion

- [ ] Driver check results (v0.20): run Settings > Drivers on the LCD (mount idle), then Claude reads `:XCD0#`,
      `:XCD1#`, `:XCD2#`, `:XCD3#`, `:XCD4#` over TCP :4030 (reply `<health>,<A%>,<B%>,<n>,<gstat>#`, health numbers in
      docs/lx200-extensions.md) and reviews every axis. The health word and A % / B % match the LCD page, and the sample count
      too up to 999 (the LCD footer caps `n` at 999 and shows `A - B - n0` when there are no samples); GSTAT is a
      decimal number on the wire and the low hex nibble (`G<x>`) on the LCD. The phone's Settings > Mount > Drivers >
      Read results shows the same as the wire. A v0.19 Motus answers `#` and the card
      says so. AZ/ALT are loud during the check (spreadCycle at 50 full steps/s): expected. Coil pairs and JST plugs
      already passed continuity.

- [ ] Move by angle (v0.20): on the LCD's Adjust page (a click on the axis is Step: set `5"`; another click is Move) RA and DEC: each detent visibly moves the ring a little
      (about 40 fine steps), never nothing; 10 detents one way then 10 back return to the same mark; `2'` is still fine,
      `10'` runs at slew microsteps. Repeat from tracking (it resumes after each move, `:XU#` state 1) and from idle (stays
      idle). `:XCM0,5,0#` over TCP :4030 answers `1#`; `:GR#` changes by about 0.3 s of RA once the
      move ends. A STOP during a 2' move at Guide (`:XCM0,120,0#`, ~4 s) stops it. AZ/ALT at `1"` and `2°`: `2°` past the limit
      answers `0#` and does not move. Focus `0.5 mm` on the LCD moves Iris's focus by ~410 half steps (819.2 / mm).
      Claude reads the axis positions and `:XCI0#`..`:XCI4#`; the user watches the rings and the RA tracking.
      Set home during a fine move: from tracking, `:XCM0,120,0#` (~4 s), then `:SHP#` mid-move: afterwards `:XU#`
      positions read RA 0 / DEC 0 and a GoTo and Go home land where expected (the fine move is booked before the reset).
      Same with `:XCM1,120,0#` and Set home DEC on the LCD. A DEC `:XCM1,600,3#` during an RA `:XCM0,120,0#` leaves the
      RA move to finish.
- [ ] AZ/ALT hold run (v0.20): over TCP :4030 `:XCR2+1#` (`1#`): AZ runs and stops by itself at +azlim (5° from home by
      default, `:XU#` position); `:XCR2+1#` there answers `0#`; `:XCR2-3#` runs back; `:XSQ2#` stops it at once (ramps down);
      `:Q#` and an LCD click stop it too. Same for ALT (`:XCR4...`). Close the :4030 connection (or drop a phone's WiFi)
      mid-run: Iris writes `:XSQ2#` and the run stops within a second. A `:MAZ` from the polar loop after a run is not
      stopped by that client's later disconnect. Claude reads `:XU#` positions; the user watches the adjusters.
- [ ] Direction of every axis (for the help texts, BACKLOG Adjust redesign): from the Step page, move each axis + and −
      and write down the turn, looking at each axis head on (as the OAE wiki's "Verifying direction"). Expected: RA +
      anticlockwise, DEC + anticlockwise (DEC − clockwise), ALT + the telescope looks higher, AZ + the telescope looks
      right (clockwise from above), focus Out + lengthens. Fix a wrong one with Invert, not in the text.
- [ ] Phone Adjust Step and Hold tabs (v0.20): on the Hold pad hold each of the nine squares and check the turn against
      its help text (the OAE wording: RA + anticlockwise and RA − clockwise looking at the RA ring head on; DEC + toward
      the pole, anticlockwise at its home marker; ALT + the telescope looks higher; AZ + the telescope looks right,
      clockwise from above; Focus Out + lengthens). Each stops within ~0.3 s of letting go, of a finger sliding off and
      lifting, of locking the phone and of the STOP bar; AZ/ALT also while another client's command is in flight (Iris
      writes the `:XSQ` at once). With the phone's WiFi switched off mid-hold the page cannot send: Iris stops
      the run when it drops the client (a socket error, else its 12 s pong timeout), unless the page saw the loss first. AZ and ALT held at Max stop
      by themselves at ±azlim / ±altlim (5° from home by default) and the square there then answers "Refused by the
      mount." At once. The readout under the pad rises on the + square of each axis and falls on − (RA + is east, as `:Me#`,
      on both tabs and the LCD: to confirm on the bench) (Claude reads `:GX#`
      and `:XGAA#`). Step: RA 5″ at Guide moves visibly, 10° at Max slews; the speed bar's choice shows on both tabs and
      in the pad's centre. Set home for ALT sets only ALT (`:XU#` field 15); Go home stays grey with "Set home first"
      under it until every axis has its home. With home unset and the site not confirmed, the banner's "Use <lat>,
      <lon>" button sends Motus's stored site and the lock moves on to home. On a v0.19 Motus the Step sizes are
      motor steps, AZ/ALT squares are grey and the top line asks for a Motus update.
- [ ] Manual slew (`:Q#`, Slice 1): RA and DEC both ways; `:Q#` stops. Watch for missed or garbled driver writes when a
      slew starts with Serial2 traffic flowing.
- [ ] LCD jog RA and DEC: let go and it stops within ~0.3 s; a click while moving, on any screen, is STOP.
- [ ] RA moves 15° in 1 h while tracking; no skips in Adjust and GoTo. If AZ still skips: `AZ_STEPPER_SPEED` 400 ->
      ~250, then spreadCycle on AZ/ALT (since v0.11).
- [ ] Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s).
- [ ] `:MS` refusals over Iris answer as documented.
- [ ] RX ring burst: with `:GR#` polls running, send 60+ bytes of `:GVP#` at once over USART2 (or
      `printf ':GVP#:GVN#...'` on USB) while the LCD redraws: every reply arrives, none lost.
- Manual slews (`:XSM`/`:XSX`/`:XSY`, `nc oac.local 4030` or the WebSocket). `:XSM1#` arms manual mode; a non-zero
  `:XSX`/`:XSY` starts the run (tracking off, RA slew microsteps).
  - [ ] `:XSM1#`, `:XSX1.0#`: RA turns. `:Q#`: RA ramps down within ~0.3 s and `:GVP#` answers at once; `:XU#` shows
        tracking again only if tracking was on before `:XSM1#` (from idle it stays idle). The LCD STOP instead leaves
        tracking off, as after a GoTo STOP.
  - [ ] The same with `:XSY1.0#`, with both axes, and with `:Qe#` only (RA stops, DEC goes on until `:Qn#`).
  - [ ] `:XSX1.0#` then `:XSX0#`: RA stops dead, tracking returns if it was on, the mode stays armed (`:XSX1.0#` moves
        again).
  - [ ] A speed without `:XSM1#` first does nothing; `:XSM0#` returns at once (tracking restarts only if it was on).
  - [ ] Client drop: open a client, `:XSM1#`, `:XSX1.0#`, `:XSY1.0#`, close the tab or drop the WiFi: both axes ramp
        down within the 12 s WebSocket timeout; tracking resumes only if it was on.
  - [ ] `:XSM1#` drop: with tracking on send `:XSM1#` (tracking stops), close the client: tracking comes back within a
        second (Iris writes `:XSM0#`); with tracking off before `:XSM1#` it stays off.
  - [ ] With a second client holding `:XSY1#`, closing the first leaves DEC moving until the second closes.
  - [ ] A GoTo started from the LCD after `:XSM1#`, then the client closed: the GoTo goes on.
- A move from idle ends idle (F1, since v0.19). Idle mount, tracking off:
  - [ ] `:MXr1000#`, `:MXd-500#`, the LCD Adjust step moves (axis, Step, Move), a phone pad hold and release of each direction: all end idle
        (`:XU#`, LCD IDLE).
  - [ ] `:XSM1#`, `:XSX1.0#`, `:XSX0#`, `:XSM0#` stays idle; `:Q#` after a manual slew from idle stays idle.
  - [ ] The same with tracking on: each ends TRACKING.
  - [ ] `:XSM1#` while tracking, then `:MXd10#` or a pad jog: ends tracking.
  - [ ] `:XSM1#` while tracking, then LCD STOP (separately: `:MT0#`, LCD Park), then `:MXd10#`: ends idle.
  - [ ] `:XSM1#`, `:XSX1.0#`, LCD STOP, `:XSX1.0#`, `:XSM0#`: tracking stays off.
  - A lone step move from idle that still ends tracking is unexplained (the code path already ends idle): log the
    sequence (Iris `:XU` polls, the LCD path); the cause is not in `moveStepperBy`. Known narrow cases, no change
    planned: `:MT0#` during a manual run armed from tracking restarts tracking at arrival; the `checkRALimit` stop does
    not clear the record.
- Limits:
  - [ ] `:MXr` past the RA ring end answers `0` and does not move; a step back inside moves; LCD Adjust RA at the limit (in Move)
        does nothing; a mid-range polar turn still works (since v0.18).
  - [ ] Change an RA limit (Settings > Motors > RA limits), power-cycle: kept; a GoTo past the new limit flips as
        expected. DEC limit rows follow `:XSDLU#`.
  - [ ] AZ/ALT limits (Settings > Motors > AZ / ALT > Limit, default 5 deg from home, v0.20): step AZ and ALT toward
        +-5 deg from home, the move past it is refused on the LCD (error beep, "Past the limit") and over `:MAZ`
        (nothing moves; `:MXz<n>#` answers `0`; `:XU#` field 14 counts up). A step back toward home is taken; lower the
        limit below where the axis stands: only steps toward home move. Check that 5 deg of the OAE's AZ/ALT really is
        free travel before relying on the default. Settings > Drivers with an axis within about 150 full steps of its +
        limit: the check's out leg reads "refused" (the driver is not at fault); move it toward home first.
- Setup locks (v0.20: date and time, site and home since power-up):
  - [ ] Power up with Iris connected and Start track On: nothing tracks or slews. LCD Track here and Point say
        `Set date+time first`, then (clock set) `Set the site first` (still after Latitude alone), then (site set; on
        the LCD open Settings > Setup > Latitude and Longitude and click through each) `Set home first`; Go home stays locked until home is set, without clock or site.
        `:XU#` fields 15-17 follow (`00000,0,c` ... `11111,1,0`; Focus `-` with Iris unplugged).
  - [ ] Over LX200 before setup: `:MT1#` answers `0`, `:CM#` `FAIL#`, `:MS#` `1Set the site first#` / `1Set home first#`,
        `:hF#`/`:hP#` silent and nothing moves, `:MAA#` `1` and nothing moves. Stellarium shows the refused GoTo. Stop,
        jogs, `:MX` steps and Adjust still move.
  - [ ] Per-axis home: `:XHP0#` .. `:XHP4#` answer `1#` while idle (`0#` while tracking, `:XHP2#` with no AZ motor), each
        sets its `:XU#` field-15 digit; `:XHPA#` all of them. Phone focus Set zero sets the Focus digit (Iris's `:XNZ#`).
        Once the last one is set with Start track On, tracking starts once (not again after unplugging and replugging
        Iris, which drops and restores the Focus count).
  - [ ] Phone: the banner and Point say `Set the site first.` / `Set home first.`; the mount bar offers STOP, not Start
        tracking; Adjust > Go home says `Set home first.`; Adjust > Set home for all sets every axis (Focus included);
        Adjust > Align's readiness row and the automatic alignment show the lock reason, not a Motus error.
        Adjust > Set home for all while tracking says `Stop tracking first: ...` and sends nothing.
  - [ ] Version skew (Update all installs Motus first): v0.20 Motus with v0.19 Iris and page. v0.19 Iris
        reports its focus, so Focus counts, but neither the v0.19 page's Set home all nor its focus zero sets the Focus
        flag (no `:XNZ#`, no `:XHPA#`): the page shows `Set home first` as a raw refusal and Start tracking as plain
        "refused". Clear it on the LCD (Adjust > `≡` > Set Focus home or Set home all) or finish Update all (Iris
        installs right after Motus). v0.20 Iris sends `:XNZ#` only to Motus when its `:XU#` has the lock field.
- Motors rows (since v0.13). Defaults: RA current 707 mA, hold 30 % (50 % until v0.20), Stealth, Invert Off, speed 1200, accel 6000;
  AZ/ALT 162 mA, hold 30 %. Currents only go down from the configured (rated) value; more needs the config and a rebuild.
  - [ ] After the upgrade each motor (Settings > Motors) shows these defaults; RA and DEC Hold show 30 % after `:XFR#`
        or on a fresh board (a board that stored 50 keeps it: set it by hand). A long tracking session at 707 mA run
        current: recheck the RA and DEC motors for heat (hold only matters at standstill, DEC most of the time).
  - [ ] At defaults nothing changes: motors as quiet and strong as before (no new driver writes at boot).
  - [ ] LCD: Settings > Motors > DEC > Current, click, turn (10 mA per detent), click: `:XCG16#` shows it; the hold torque
        changes by hand. A long press during an edit cancels it. While tracking the rows are locked ("Stop the mount
        first") and `:XCS16,800#` answers `0#`.
  - [ ] Phone: Settings > Mount > Motors lists every row with units. DEC Mode Spread: DEC slews louder and stronger;
        back to Stealth. Invert RA: `:MXr1000#` goes the other way; invert back. RA Speed 600: a GoTo slews at half
        speed.
  - [ ] `:XFR#`: every Motors row back to its default, applied once the motors stand still.
  - [ ] RA Steps 881.0 from the phone: `:XGR#` shows 881.0; power-cycle: it stays; set it back to 881.2.
- DEC/ALT buzz: **closed 2026-12-04** (no buzz at standstill any more; history kept below). Bench 2026-11-28: DEC and ALT buzz from the first step and barely turn; the fault
  follows the motor to any socket (swap test); spreadCycle or half speed did not help. 2026-11-29: Settings > Drivers
  reads OK on all four axes (no open coil, short, overtemp or reset); the ohm check found every coil pair correct (RA
  2.9 Ω, DEC 6.3 Ω, ALT 42 Ω; AZ read 42 Ω on all pairs = centre trace not cut, since fixed on both 28BYJ-48).
  Open-load flags flicker on healthy axes too at these currents, so the check cannot separate a weak motor. Code check:
  `plans/archive/adjust-per-axis/stall-investigation.md`.
  - [ ] Run DEC and ALT unloaded: smooth = torque problem, buzz = motor or gearbox.
  - [ ] Try Spread on DEC and ALT and lower speeds (DEC 600, ALT 1600); note whether the buzz stops.
- Backlash (Motors rows `rabl`/`decbl`/`azbl`/`altbl`, focus backlash, guide pulses):
  - [ ] With backlash 0 every move behaves exactly as before.
  - [ ] Measure DEC: jog North, then MoveSteps South in 10-step taps while watching the live view; count the steps until
        the stars move; set Settings > Motors > DEC > Backlash to that. North 500, South 500 (`:MXd500#`, `:MXd-500#`):
        the stars come back to the same pixel within a few; with 0 they stop short by the backlash.
  - [ ] GoTo a star from each side (East then West of it): it lands on the same pixel both times.
  - [ ] STOP in the middle of a reversal (tap a jog the other way and STOP at once): `:GD#` stays where it was.
  - [ ] RA: GoTo West of the current position, tracking on arrival: the RA motor turns briefly before tracking starts and
        the star does not drift for the first minute.
  - [ ] AZ and ALT with `:MAZ`/`:MAL` both ways (polar alignment) take up their backlash.
  - The Mount wiring (aim sites, the RA take-up before tracking, the settle) is only bench-tested; the model is
    host-tested.

## Settings store and upgrades

Rollback warning: once an image with the 0xA7 block has booted, flashing v0.14.0 back reads it as unknown and resets
every LCD setting. Note the values before an upgrade test.

- [ ] `:XSR…#` then power-cycle: `:XGR#` returns the new value.
- [ ] Power-cycle: language, min altitude, beep, supply and Own WiFi come back; a blank store or `:XFR` loads the
      defaults with no write-back.
- [ ] Old blocks load: a 0xA5 block keeps everything, the four backlash rows read 0; a v0.5.0 block keeps its values.
      After the upgrade `:XGR#` still shows 881.2 and RA Steps the same.
- [ ] From v0.14.0 with changed settings (a Motors current, a backlash, Language Turkish): every value survives the first
      boot (the 0xA6 block is rewritten once as 0xA7: `:XCL` rows and the LCD agree); power-cycle twice more.
- [ ] `:XCN#` gives the row count of the build: `50#` on v0.20 (`48#` on v0.19, 39 on v0.13, 35 before the backlash rows); retired rows
      keep their id and stay listed.
- [ ] Over a board with saved settings (since Round 10): every old row survives; the new rows show the build's defaults
      (Settings > Motors > RA/DEC limits, Settings > System).
- [ ] Restore a backup from the phone: a row out of range is listed.
- Flash emulation (a Robin E3 with no AT24C32 answering; since v0.18):
  - [ ] v0.17 with changed settings, then v0.18 or later over the air: settings kept (log "settings moved from the old
        flash page"), not moved again, a factory reset not undone. Note which store the board logs at boot.
  - [ ] Change a setting while tracking: LCD NOT SAVED YET and the phone banner, gone once the mount stops.
- [ ] MPU-6050 removal (S2, since v0.19): a board with level rows set and calibrated on v0.18, updated to v0.19 from
      v0.18 Iris and from v0.19 Iris: every setting kept, the diff says "All settings kept", restoring an old backup
      works, no fault with the sensor still plugged in.

## Loader and Motus updates

Board on its supply, ST-Link attached for the first install.

- [ ] Write `motus-robin_e3-full.bin` at `0x08000000`: Motus boots as before (about 0.3 s later), settings intact,
      `:XNV#` says `...,3001,O,1` for a release build.
- [ ] Iris on: Settings > Update > Motus firmware shows the version. Install a newer signed release from the card and
      from GitHub: backup file written, the arbiter refuses clients, progress to 100 %, Motus restarts, the diff list
      is right. Time the COMMIT (the Ed25519 check on the 72 MHz M3; Iris waits 10 s).
- [ ] Pull Motus's power during WRITE: the LCD stays dark or frozen; Iris's next "Install from the card" (power
      Motus first) finishes it.
- [ ] Power-cycle Motus with Iris offering an update: HELLO within 300 ms.
- [ ] A custom build (`pio run -e robin_e3 -t upload`) boots behind the loader and the page says custom.
- [ ] An unsigned image uploaded with a forged `.sig` is refused by Iris; a session driven by hand with a wrong
      signature leaves Motus in its loader (BadSig).
- [ ] HSE start on a cold board; the HSI fallback with the crystal shorted out.
- [ ] `RCC->CSR`: no "rebooted" warning after an update, still one after a watchdog reset.

## Iris core and phones

Phones: iPhone Safari, Android Chrome and Firefox, unless stated.

- [ ] First run: join `OAC-Iris`, open `http://192.168.4.1` and `http://oac.local`; a new AP password restarts the AP
      and the phone must rejoin.
- [ ] Every route answers on a phone: `/`, `/update`, `/api/info`, `/api/mount`, `/api/wifi`, `/api/sd`, `/manifest.json`,
      `/icon-180.png`.
- [ ] `:GVP#` over the WebSocket and over :4030 (`nc`) at the same time.
- [ ] Motus over Iris: `:XU#`, `:XCN#`, `:XCL`, `:XCS`.
- [ ] WebSocket guards by status: `403` for a foreign Origin, `101` for Iris's own, `503` when a third client
      connects. A locked phone frees its WebSocket slot in ~12 s.
- [ ] STOP latency within 20 ms at Iris while an upload runs (the httpd task serves uploads and WebSocket frames;
      its 1 s timeouts bound the wait) and while a long reply streams; the worst-case Motus reply time against the 3 s
      cap.
- [ ] Android keeps Iris's WiFi without internet.
- [ ] Phone connections: handshakes and TIME_WAIT pcbs at page entry; push rate; STOP latency while guiding with the
      Camera page open; Safari/Firefox binary frames and MJPEG close.
- [ ] Sockets: free heap and the 5 httpd sockets with the live view, a download and a WebSocket open at once.
- Network stalls (60 s bursts; USB console, `docs/wiki/Advanced-Usage.md`): Iris answers pings 0.5-1.9 s late in ~20 s
  bursts on an exact 60 s period while the loop task stays responsive (console replies ~55 ms).
  - [ ] Iris on the bench, PC on its WiFi, phone pages closed. Run `status` and `wifi`: note the station and access
        point addresses, the channel, the station RSSI, the **power-save mode** and the `ws` line (clients, kicks by
        outbox and silence, refused).
  - [ ] With the camera on: 130 s of pings 0.5 s apart from the PC (`ping -c 260 -i 0.5 <ip>` on Linux or macOS;
        Windows `ping` cannot go faster than 1 s, so there `ping -n 130 <ip>`, which still shows 20 s bursts); note the
        slow replies and when they start.
  - [ ] `cam off` (the console prints `cam: off by console`; `status` still shows Iris, the Camera page says the camera
        is off), then the same 130 s of pings. Then `cam on` (`cam: on by console`) and check the camera comes back.
  - [ ] `cam off` during an autofocus run or an imaging session is refused with its reason (`cam off: refused: ...`); the
        camera and the run go on. `cam off` then `cam on` leaves no session, guide loop or dark run stuck as queued.
  - [ ] Mount bar through a stall (v0.20): one phone on Status, mount tracking. During a ping burst (a 1-2 s stall) the
        bar keeps `TRACKING`, its action turns to STOP and back without `NOT CONNECTED` / `NO REPLY` flashes; a tap in
        that time stops (tracking ends, no start). The page sends no `:XU#`/`:GR#`/`:GD#` of its own (the `mnt` push;
        Stellarium's polls are its own). `:XNF` goes about once a second with the focus idle and 4/s while it moves or
        after an LCD Focus click. After an idle hour with that one phone, `status`'s `ws` line shows no kicks.
  - [ ] Read the outcome: the bursts **gone with the camera off** = camera DMA or PSRAM traffic (next: lower the frame
        rate or size, or deinitialise the camera when idle); **unchanged** = the radio or driver side (next suspects: the
        WiFi power-save mode in `status`, then the router's rekey or broadcast interval, and the channel). `ws` kicks
        during the run point at a client, not the radio. Record the numbers in BACKLOG.
- [ ] Every page (since v0.11): GO M31 then SYNC; the hold pad with release and with the WiFi dropped mid-hold; the
      automatic clock (SNTP over a joined hotspot, or the phone); the GPS hop after Pages is enabled; catalog spot
      checks.
- [ ] Night page: no white areas; Add to Home Screen shows the red icon.
- [ ] Page details (since v0.12): keyboard lift, notch insets, slider styling, the landscape Point layout (card beside
      the list, uses `:has`), the inert tab bar under the confirm box, the "?" inside buttons (`:has`; older browsers
      keep it beside the button).
- Default-password banner (F3, since v0.19):
  - [ ] Change the AP password: the banner goes.
  - [ ] Tap Ignore on one phone: the banner goes on a second phone (push) and stays after an Iris reboot; set the AP
        password to `oac12345` again: the banner returns. Settings > Network keeps its note while dismissed.
        `POST /api/wifi {"ignoreDefault":false}` answers 400.
- Mount bar (S3, since v0.19), iPhone Safari and Android Chrome:
  - [ ] Every state (MOVING, TRACKING, IDLE, PARKED, FAULT, NO REPLY, NOT CONNECTED), the Stop tracking confirm, a quick
        double tap after STOP starts nothing, the offline STOP latch, landscape text, German and French width.
  - [ ] Motion the page did not send (LCD, Stellarium, Iris moves) reaches the bar with the `:XU` poll lag (~1 s, 2 s
        with the queue busy).
  - [ ] Grey band (user's iPhone screenshot, Settings > Mount, not connected): the page draws nothing there, cause
        unverified (an empty Mount tab, or the iOS picker with the `--kb` lift, which S7 removed). The page now has
        `html { background }` and an empty-state line: check on the iPhone and close it.
- Select sheet (S7, since v0.19; never run on a real browser, the 390/360 px sweep was on the mock only):
  - [ ] Open every kind of select (optics chips, language, rates, camera size, guiding, settings rows, update channel):
        the sheet sits above the dock; the on-screen keyboard case (`--kb`).
  - [ ] VoiceOver/TalkBack read name + value + listbox; Escape and the back gesture; a poll that changes the value while
        the sheet is open.
- Adjust > Align (v0.20, was the Align tab), with a real Iris:
  - [ ] The Step · Hold · Align tabs: a held pad button stops when switching to Align or leaving the page; the speed bar
        hides on Align; Go home and Set home for all under every tab.
  - [ ] A running session at the eyepiece is guided by itself (automatic guiding, one correction per frame).
  - [ ] The polarFix toggle and its drift line; Images and the BACKUP / FIRMWARE folders in Settings > SD card.
  - [ ] German tab label "Abgleich": ask a native speaker (it clips less than "Ausrichten" at 360 px, but may not be the
        word).
- UI audit:
  - [ ] es/fr/tr at 360 and 390 px after the last layout fixes (`SHOT_AUDIT=1 tools/wiki_shots/shoot.py`, all five
        languages).
  - [ ] iOS large text (the audit does not render it).
- One controlling phone (m12, t08), from a PC with no phones:
  `python firmware/iris/tools/bench_prime.py --console <port>` (each "phone" is its own id over HTTP and WebSocket; the
  address comes from the console's `status`, or give `--host`). Every line PASS (SKIP only for the live view with no
  camera, and for the WebSocket STOP count with Motus before the STOP counter). First run 2026-12-11 on 2a66282:
  24 pass, 1 skip (STOP count).
  - [ ] Claim: the first socket with an id is the prime; `GET /api/prime` says prime / watch; console `prime`.
  - [ ] Watcher refusals: `409 notprime` on POSTs (with an id and without), `1Not in control#` for `:MS#` on its
        socket, reads still answered; a second watcher socket gets 503 (watchers hold one slot).
  - [ ] Watcher STOP: `:Q#` on its socket and `POST /api/stop` are both taken (Motus's STOP count moves, Motus
        after v0.22.0, `:XU#` field 19); its `:Qe#` is dropped.
  - [ ] Stellarium: a zero-size `:MXr0#` on :4030 shows as `stel` "move" for the prime.
  - [ ] Takeover with a live prime: pending, Keep control refuses, then 30 s without an answer hands over and the old
        prime's socket is closed; with no prime socket (closed over 5 s ago) the handover is immediate.
  - [ ] The signed `/update` upload is open to a watcher (refused for the signature or a custom build, never notprime).
  - [ ] Live view: the prime's stream runs, a watcher's gets 409, a handover closes the old prime's stream.
  - [ ] Console `prime clear` forgets it (`has` false).
  - [ ] Two real phones once: the banner, Take control, the prompt (Keep control / Hand over / Cancel), STOP from the
        watcher, the Stellarium line with STOP.

## WiFi

- [ ] Hotspots: store a hotspot, Iris joins it within seconds without a reboot, and again after a reboot.
- [ ] Saved hotspots: add three, Iris joins the first one it sees; move up, remove; a 6th is refused; the old single
      hotspot shows as entry 1 after the upgrade; Own WiFi Off refuses removing the last.
- Own WiFi On (set on the LCD; Auto is the default since v0.20, a fresh or reset board loads it):
  - [ ] Save a phone hotspot, keep the phone off the access point: Iris joins within ~1 min (strongest, -80 dBm or
        better). With a phone on the access point no scans run.
  - [ ] Both interfaces serve `oac.local`, the page and :4030.
  - [ ] With no phone on the AP, a scan does not run during a GoTo.
- Own WiFi Auto (F4, since v0.19: hotspot first, the AP is torn down at run time):
  - [ ] Boot: saved networks first; the AP comes up only when none links within ~20 s.
  - [ ] Teardown: with a saved hotspot linked for ~20 s and the mount at rest, the AP goes; the station link survives
        `softAPdisconnect` + the mode change; `oac.local` resolves on the hotspot right after (`MDNS.end()` + restart,
        ~1 s of re-probing); the phone rejoins through the hotspot.
  - [ ] Hotspot off: the AP returns ~20 s later. Hotspot on again: the first scan 10 s after the AP is up, then once a
        minute, with a phone on the AP.
  - [ ] A marginal hotspot must not bounce the phone (join, 20 s stable, AP down, link lost, 20 s, AP up, 10 s, join):
        watch the period (>= ~55 s expected; the backoff counts only timed-out joins).
  - [ ] Nothing joins or tears down during motion, a session, a download or an update; with a phone on the AP, a
        download or session started in the middle of a scan or a ~10 s try ends it at once (`join` back to `idle`).
  - [ ] STOP from a phone on the Auto fallback AP: start a jog or GoTo from that phone while a scan or try runs
        (`wifi` shows `join scanning|joining`): the move itself may arrive late (a scan takes ~100 ms per channel, a try
        can hold the AP off-channel up to 10 s), but it ends the scan or try at once, and the STOP after it lands as
        fast as with no scan. Also a focus run (`:F+#`). Known gap: a GoTo started on Motus's LCD is seen at the next
        `:XU#` (up to 1 s).

## Network stalls

The bench showed ping bursts of 0.5-2 s stalls and a few percent loss, ~20 s long on an exact 60 s period, joined to the
home router (design of round v0.20, section 1). Ruled out already: the camera (`cam off`), loop starvation, Iris's
own WiFi logic, power save, the router for other devices. These four tests say which side of the radio path it is.
Run them in order; each takes 5 min. Iris console: `.venv/Scripts/python.exe tools/oac_console.py` over Iris's USB
COM port (the camera module's Mini-360 disconnected, see the wiki's Advanced Usage). `<iris-ip>` is Iris's address
as `status` prints it (`net     station ...`); keep the mount idle and no phone page open during a run.

PowerShell on the PC, one run (`<iris-ip>` and the file name change per test; Windows ping sends one echo a second):

```powershell
$f = "stall-1.txt"   # stall-2.txt, stall-3.txt, ...
ping.exe -n 300 -w 1000 <iris-ip> | ForEach-Object { if ($_ -match 'time|timed out|unreachable|failed') { "{0:HH:mm:ss} {1}" -f (Get-Date), $_ } } | Tee-Object -FilePath $f
$t   = Get-Content $f
$ms  = $t | Select-String 'time[=<](\d+)ms' | ForEach-Object { [int]$_.Matches[0].Groups[1].Value }
"lost {0} of 300, max {1} ms, over 200 ms: {2}" -f ($t | Select-String 'timed out|unreachable|failed').Count, ($ms | Measure-Object -Maximum).Maximum, ($ms | Where-Object { $_ -gt 200 }).Count
```

A clean run is 0-1 lost, nothing over ~100 ms. A stalled run shows bursts of timeouts and slow replies about 60 s
apart in the time-stamped file. The reference (home router, PC on it): 3-7 lost of 130 s, max ~2.3 s.

1. **Iris's own access point.** On Iris set Own WiFi On (LCD) and make sure `wifi` says `not joined` (switch the
   router's WiFi off or move to a place where no saved network is in range), so only the access point path runs. Join
   the PC to `OAC-Iris` (password `oac12345`, unless changed) and run the ping against `192.168.4.1`.
   - [ ] Stalls here: Iris or its ESP32 radio side (driver, lwIP, antenna), not the router. Go to test 4.
   - [ ] None: Iris's radio and the PC's WiFi card are fine; the problem is in the station path (router) or its
         ARP/DHCP handling. Go to tests 2 and 3.
2. **Phone hotspot instead of the router.** Save the phone's hotspot on Iris (phone page, WiFi; remove or move down
   the home network), `wifi` shows `joined <hotspot>`. Join the PC to the same hotspot, read Iris's address from
   `status` and ping it.
   - [ ] No reply at all: the hotspot isolates clients, the test is void (try another phone).
   - [ ] Stalls gone: the home router (group-key rekey, broadcast or multicast interval, its client table).
   - [ ] Stalls still there on a different network: Iris's station side (driver or lwIP), same as test 1.
3. **Static ARP entry.** Back on the home router with the stalls reproduced, put Iris's address in the PC's ARP
   table by hand. In an **administrator** PowerShell:

   ```powershell
   Get-NetNeighbor -IPAddress <iris-ip>                      # State and LinkLayerAddress (Iris's MAC, aa-bb-cc-dd-ee-ff)
   Get-NetIPInterface -AddressFamily IPv4                    # the PC WiFi adapter's name, e.g. Wi-Fi
   netsh interface ipv4 add neighbors "Wi-Fi" <iris-ip> aa-bb-cc-dd-ee-ff
   Get-NetNeighbor -IPAddress <iris-ip>                      # State must read Permanent
   # ... run the 5 min ping ...
   netsh interface ipv4 delete neighbors "Wi-Fi" <iris-ip>   # remove it afterwards (a reboot or reconnect also clears it)
   ```

   Keep Iris's address fixed for the run (a DHCP reservation, or check `status` first).
   - [ ] Stalls gone: ARP resolution (Iris answers ARP requests late or not at all, or the PC's entry goes stale
         and re-probes near the burst). Run `Get-NetNeighbor -IPAddress <iris-ip>` in a loop during an unmodified run to
         see the state change, and look at the router's ARP/DHCP lease handling.
   - [ ] Unchanged: not ARP; the frames themselves are lost or delayed (driver or air).
4. **Iris facts across a burst.** The Iris console has no WiFi driver counters line: espressif32 8.0.0 only has
   `esp_wifi_statis_dump`, which prints many lines to the IDF log (not to the console), and lwIP's own statistics are
   compiled out (`CONFIG_LWIP_STATS` is not set). So read the existing facts: in the Iris console run `status` just
   before a run, again within a few seconds of a burst starting (watch the ping window), and again after it ends. Note
   the `wifi` line (joined or not, access point up or down), the `net` line (station address, channel, `rssi`, power
   save), the `ws` kicks and the free internal RAM. Iris logs no WiFi joins or drops, so a re-association shows only
   as `not joined` or a changed station address.
   - [ ] `not joined`, or a new station address, at a burst: Iris re-associates or renews its lease on the 60 s
         period; look at the router's lease time and group-key interval.
   - [ ] `rssi` falls or the channel changes at the bursts: the air (a neighbour network, the router's auto channel).
   - [ ] Everything flat and the console answers throughout: the radio driver's queue is the candidate; the next bench
         build adds `esp_wifi_statis_dump(WIFI_STATIS_ALL)` to the USB log.

Write the four results (lost, max ms, the verdict) in the ledger or `BACKLOG.md`; the point is which side to fix.

## Iris and Motus updates

Both good update paths must pass before the rig goes out.

- [ ] Settings > Update shows the running version. With only the access point: "No internet", Check greyed. Joined to a
      phone hotspot with mobile data: Check shows the latest release; Install appears only when it is newer.
- [ ] GitHub download: progress, signature check, restart; serial log `update: vX.Y.Z signed and selected`. Note the
      internal heap during the HTTPS download (`ST HEALTH` in a self-test build), the redirect handling, the verify time
      and how long a download takes.
- [ ] Download by hand: `curl -X POST -H "Origin: http://oac.local" -H "Content-Type: application/json"
      -d '{"github":"vX.Y.Z","downgrade":true}' http://oac.local/api/update`, then `curl http://oac.local/api/update`
      until `done`. Without `downgrade` the same request ends `older`.
- [ ] Offline form, from each phone (page form and `/update`): the matching `.bin` + `.sig` installs and restarts (a
      same-version reinstall asks to confirm). Refused, the old image running on each time: a `.sig` from another
      release (`signature`), the `.bin` alone (`nosig`, at once), a JPEG with a valid `.sig` (`type`).
- [ ] Mount busy: start a GoTo (or Go home, a manual slew from Adjust) and install: `mount busy`; a long GoTo still
      slewing after 5 s is still refused (Motus's `:XU` state); with an install already done the restart waits until
      the mount stops.
- [ ] A refused large upload (e.g. while the mount moves) shows the error on the phone, not a network error.
- [ ] An allocation failure in an update session reports `tlsmem` (per-task count; since v0.18).
- [ ] Channels: Update channel Beta, then Stable (the "newer beta" note and Install (older)); Beta -> Stable never
      downgrades without the confirm. A custom Iris shows the disabled boxes and refuses `/update`.
- Update all (S1, since v0.19). Order: Motus download, Iris download (staged in the spare slot, not selected), Motus
  install, Iris select + restart.
  - [ ] End to end with Motus and Iris both behind (v0.19 Iris + v0.19 Motus after a test release), Motus only, Iris
        only. After an Iris update from v0.18 the banner's Update all installs the Motus part.
  - [ ] Force a failure at each step (pull the hotspot during each download, cut the Motus cable during the install):
        Iris is unchanged and the message says so; Motus retries from the card.
  - [ ] A power cut between stage and select boots the old Iris.
  - [ ] `Update.end()` still works minutes after the last write (after a real Motus install).
  - [ ] The page may miss "done" (Iris restarts ~1 s after select) and just reconnects.
  - [ ] The Motus install waits for `:XNV#` to report the new version (`noanswer` otherwise).
  - [ ] With the AP on and the hotspot joined, Iris keeps serving the page.
- [ ] Motus download from GitHub on a network that failed before. Field 2026-12-03 (v0.18.0-beta.1, the home WiFi):
      the release lookup worked (6-17 s handshakes) but the signature download (github.com release asset, redirected to
      release-assets.githubusercontent.com) failed after 18-23 s with `Failed to open a new connection` -> `net`;
      memory fine. v0.19 logs every hop (`update: <step> <host> status|failed: esp .. mbed .. errno .. after .. ms`, USB
      console `log`) and retries a failed connection once after 2 s. On that network (or any that failed): Settings >
      Update > Motus firmware, then `log`; read the outcome against the (a)(b)(c) rules in BACKLOG Next. Also: a normal
      home network still updates both parts, and the 2 s retry pause shows in the log only after a real failure.
- TLS memory (BACKLOG Bugs, report 2026-12-01 (5); fixed in v0.17.0-beta.1, not verified on the board). On the field
  Iris: camera ready, live view open, joined to the hotspot.
  - [ ] USB console `update check` ends in `update: ... latest vX` (no `-0x7F00`); the log shows
        `heap tls open: internal free ...` and `heap tls up (session low N)` with N >= 12288; `status` shows the
        `memory` line.
  - [ ] Repeat a few checks and one Iris + one Motus download without a reboot, then a catalog build file.
  - [ ] Self-test build once on a bench joined to a hotspot: `ST PASS tls.github`, margin in its `ST NOTE`.
  - [ ] Read the boot lines `heap boot` / `wifi up` / `httpd up` / `tasks up` / `cam ready`: what the camera's DMA
        buffers and the task stacks really take.
  - If the margin is thin: PSRAM stacks (`xTaskCreatePinnedToCoreWithCaps`) for tasks that never write flash/NVS
    (solve 12 KB, stack 8 KB, autofocus 8 KB, camfile 4 KB), never for `oac_gh`, `oac_cat`, `oac_rfw`, guide, focus
    or the NVS savers.
  - Catalog build residual risk: its task (18 KB stack) and two 8 KB internal buffers are taken before the per-file gate
    (`cfg::kTlsMinInternal`, 24 KB free). If the boot lines show only ~40-50 KB free, the build may stop with `memory`
    (Waiting) and log `heap catalog: too little for HTTPS`; then move those two buffers to PSRAM (card writes through
    the SD task) or lower the gate.

## Camera and imaging

- Calibration (with the user, before the other camera checks):
  - [ ] Camera rotated 90 deg in the module: set the orientation (rotate/flip) for live view, stacks and FITS.
  - [ ] White balance: store measured R/B gains (`wbR`/`wbB`) from a grey/white target; check the grey-world fallback;
        live-view white balance (sensor registers).
  - [ ] Black level and a hot/defect pixel map from cap-on darks; bias and dark library per gain/exposure (cap on, user
        present); flat field (evenly lit target); gain check (lower gain + longer exposure for noise).
  - [ ] Finish with a test stack, sent full size.
- [ ] Module fit: print the 12.5 mm ring and the module base (PETG), glue the balls and magnets (polarity rule in
      `hardware/camera-cap/README.md`); the module sits on the ring without rocking, the three magnets hold it upside
      down, the ESP32 / ULN / USB-C boards and the motor plug fit their seats. Measure the real eye relief per eyepiece
      and edit the table.
- [ ] Live view on phones.
- Focus (Iris-driven 28BYJ-48):
  - [ ] Motor direction and `kFocusInvert`; LCD focus moves over `:XNF`; autofocus on a real star with manual exposure.
  - [ ] Focus backlash (Adjust > Focus) set to the gearbox slack (step in, then out in single taps until the image
        changes). Autofocus twice from different sides: the same best position within a few half steps. Reboot: the
        setting and the last direction are kept.
- Sessions and stacks. Done 2026-11-30 (indoors, lit room): 5-50 s sessions ran and stacked (the sensor cut exposures over 9.3 s then; the cap is 26 s now), frame period +0.13 % of the
  set one; master darks subtract (same scene: 150 -> 1.9 ADU); full-size downloads and the full-size colour JPEG work.
  - [ ] Under the sky: darks (cap on) at 10-20 s, x2 and x4: hot pixels, noise, whether x1 leaves faint signal under
        1 ADU (8-bit bus); `stars=` on capped frames stays 0 (hot clusters must not pass as stars).
  - [ ] The level drop after the RAW setup (about half in the first minute, light and dark alike, cause unknown; frames
        are dropped for 60 s now): compare the first kept frames with the last ones of a long session.
  - [ ] Frames showed no scene even with the cap off: check focus, lens and light path.
  - [ ] Open the FITS in Siril/DSS: a binned frame debayered as its BAYERPAT (GRBG, bench B2) shows the right colours,
        as the colour JPEG does.
  - [ ] Downloads run at about 0.35 MB/s on loopback (a 9.8 MB full-resolution frame in 32 s; a binned frame is 2.4 MB): measure over WiFi on a phone.
- [ ] Memory (since v0.18): `log` after two sessions back to back; compare `heap session start` DMA largest with
      `heap session RAW and buffers` (the RAW DMA block); `esp_camera_set_psram_mode` for the RAW run if it is the limit.
      If the DMA largest in `heap live view back after the session` / `heap stack end` shows the live-view re-init
      splitting the RAW block: free the session's card buffer before the live view comes back (the stack then takes its
      own).
- Camera round checks (design `plans/archive/camera/design.md` section 8; binned ISP RAW, calibration; B8 waits for a
  sky night):
  - [ ] **B1 geometry**: frames arrive as 1280x948 with the exact override, no drops over 50 frames, `fb->len` logged;
        which 12 rows are missing (compare a binned and a full-resolution frame of the same scene).
  - [x] **B2 Bayer phase**: the colour bar test pattern on bin2 + set B: GRBG (2026-12-10), `kBayer` follows it.
  - [ ] **B3 cadence**: 20 x 10 s and 20 x 20 s frames at the exposure; settle and nudge drops by timestamp.
  - [ ] **B4 heap**: boot `heap tasks up` / `cam ready`; a session's `session RAW and buffers` and `stack buffers
        taken` lines; the self-test's `tls.github` margin right after a session (`-DOAC_SELFTEST`, its own flash); a
        GitHub update check during a dark run (refused or waits; the RAW init never breaks).
  - [ ] **B6 Iris vs PC**: the 2026-12-08 frames of one pair (20 s x4, 50 lights, 10 darks) arranged as a run folder
        and master with the new names and cards (true EXPTIME, `OACMODE`, `OACTEMP`, `OACVTS`, `OACBIAS`),
        re-stacked on Iris: bg sigma, hot/cold counts and star-4 SNR within 10 % of the stacking report's (d)
        column; k per frame within 2 % of `plans/archive/camera/reference/export_stacks.py` on the same frames; the 7 dark blobs
        outside the lit disc are not stars, the 10 rig stars are.
  - [ ] **B7 rig night** (release build): Create dark frames (4 pairs x 30), sessions of 10 and 20 frames per pair, the
        `oldrun` refusal on an old full-resolution run, the replacement rule (a 10-frame run does not replace a
        30-frame master), step times from `session.txt` against design section 5.8 (off by more than 25 %: update
        `core/Darks` `kStackS` and the page estimates).
  - [ ] **B8 first sky night**: in-session guide star SNR and stack star peaks against a full-resolution SNR RAW session
        on the same field (the defect-pixel cleanup question); `k=`, `sigma=`, `rejected_pct=` per frame in the cold.
- Create dark frames (S6, since v0.19), real card and camera:
  - [ ] The default 6 pairs (10, 20 and 25 s at x2 and x4) of 30 frames back to back (about 80 min estimated; 47 min for the old 4): compare
        `session.txt` with the constants of `darkPairSeconds` (init 5 s, bias 8 s, save 1.3 s hidden behind the next
        exposure, stack 30 s + 5 s per frame from the t10 bench; the 60 s settle is real).
  - [ ] One "Lens cap on?" confirm, the GB shown matching the RAW folders on the card (frames x pairs x 2.4 MB).
  - [ ] Cancel in each state (exposing, stacking, between pairs, during the busy retry) keeps the finished masters and
        stacks no partial one. The card-space refusal is visible on the page.
  - [ ] Memory between pairs (RAW deinit/init 12 times): the `log` `heap` line before pair 1, the run task's 4 KB stack
        high-water mark.
  - [ ] A second run right after the first (the PSRAM-stack run task is suspended at its end and deleted by the next
        start): no crash, no 503 `lowmem`.
  - [ ] A single shot tapped between pairs (refused busy); the phone locked during the run; a mount STOP does not stop it.
  - [ ] A light start with no master dark: the box keeps [Make now][Later][Skip] across the 1 s poll (checked on the mock
        only), at 360 px. Now -> cap off -> the session starts; Later -> the prompt after a complete session; Escape or
        STOP starts nothing.
- [ ] Images page: delete speed of 999-frame sessions, list speed of a night with many sessions, STOP latency during downloads
      and deletes, iOS/Android download behaviour, FITS preview of a full frame on a phone.
- Round v0.21 (Camera page, nights tree, Frame loop, catalogs; host tests and the page mock only so far):
  - [ ] **Card layout** (v0.21.1): a v0.21.0 card (a night's `SESSIONS`, `OAC/RAW`): the Images page shows the
        offer with the first names, `boot-check.txt` is not rewritten, a session, a single shot, a dark run and a catalog
        build are refused "layout". Use anyway: the marker `OAC/LAYOUT`, the folders made, the old files untouched and
        not listed, sessions work. Format: the empty card gets the marker, no offer. A new card: no offer. Note the
        mount time of the scan on a full card (`sd: check:` line, `sd stack left`).
  - [ ] **FAT timestamps in UTC**: files Iris writes show UTC times on a PC (its clock is UTC).
  - [ ] **Names**: a session, a single shot and a dark run on the own access point (the phone's time) are dated, not
        `NODATE`; with no phone time and no SNTP they go to `NODATE` with `S` numbers; a session past midnight UTC stays in
        its evening's folder.
  - [ ] **`/api/images` on many nights** (20+ nights, a night with 100+ sessions): time per page on the phone, Older
        nights and More, a delete, the `files: stack low` log of the 6 KB worker.
  - [ ] **Frame loop RAM and cadence**: `log` heap lines while it runs (about 430 KB of PSRAM over the guide loop, about
        6 MB in all); the preview cadence at 0.5, 2 and 5 s (the JPEG encode time on the S3 is unmeasured); then a
        session right after a Frame loop: the session's RAW buffers (2 x 1.2 MB) still fit (no `lowmem`).
  - [ ] **STOP latency during a preview send**: a WebSocket STOP while a ~150 KB preview goes out on a weak link (it can
        wait behind it); a TCP :4030 STOP does not.
  - [ ] **Single shot**: the camera button (Frame and Live, eyepiece) starts a 1-frame session with the card's choice
        (preset, Auto, Advanced): `..._n1_<ts>` in RAWS with its stack FITS and text, its JPEG in STACKED, guided as a
        session; a refusal shows in the alert at the top.
  - [ ] **Auto exposure under the sky**: the 67 ADU black (BLC off) and the 5 s probe; the locked exposure against the
        stack background (130-170 of 255 in session.txt); whether dropping 2 frames after the probe -> locked change is
        enough (compare the first kept frames' level with the last ones; `ponytail:` in `hw/Session.cpp`).
  - [ ] **Objects and Tycho IDs builds over a hotspot**: Build from OpenNGC (about 4 MB) and Build from Tycho-2 (now
        also `stars.ids`, 2 M records): time, no stack overflow in `oac_cat` (its line buffer grew by 384 B), the 64 MB
        free-space rule; uploads of `objects.bin` and `stars.ids` from the PC tools.
  - [ ] **Star chart cone**: query time at the field's radius and at 5° (one SD job on the SD task's 10 KB stack); names
        and Tycho IDs right for a few bright stars (Alnilam, Polaris, Arcturus).
  - [ ] **NVS migrations**: Iris with a v0.20 optics blob (`OPT3`) and calibration (`GDE1`) updated: the presets are
        on the eyepiece, the calibration is the eyepiece's and still `calibrated` with unchanged optics; a reboot keeps
        `OPT4` and `GDE2`; Settings > Camera shows the eyepiece row calibrated (no date). A v0.21 / v0.22 beta Iris
        (`OPT4`) keeps its optics after the update with Location Off, and an `OPT5` Iris (v0.24.0-beta.1) with the
        telescope type Mirror, both stored again as `OPT6`.
- microSD (pins 38-40 unverified; since v0.10):
  - [ ] Size and free match a PC; a new exFAT card shows "unformatted"; Format gives FAT32.
  - [ ] A card pulled mid-format reports "format failed" and Iris keeps running; STOP stays fast during a format.
- [ ] Catalog build on the board: time, TLS heap beside the live view, tinfl speed with its window in PSRAM, the ROM
      CRC-32 against the gzip trailer (only logged until confirmed); the 64 KB piece upload rate.

## Solving, polar and guiding

- Plate solving:
  - [ ] Real scale against the optics scale (12.5 mm: ~1.43"/px with the 3.6 mm lens default). **Use measured** once:
        the solve log then shows `window ... (solve)`.
  - [ ] Switch to the 8 mm or the 12.5 mm + 3x preset (Optics chip) before the next solve: `window ... (optics)`, still
        solves.
  - [ ] Parity; the vignetting mask radius `kSolveMaskPx`; ESP32 solve times (first solve slower, then a few seconds
        with the stored scale).
  - [ ] **Solve and sync here** (v0.20): the solve, then the Sync; a GoTo afterwards lands closer.
  - [ ] **Auto exposure** (no exposure or gain typed): the log's `solve: RAW ... s gain x.. : n stars, p % clipped` lines,
        how many frames it takes on a dark sky, in twilight and near the Moon; the exposure the next solve starts from.
  - [ ] "Too few stars" fields: how often Tycho-2 is too thin.
- Test on a bright star (Adjust > Align):
  - [ ] Under the sky: the pick's weights (`app/align.js` `rank`) are a first guess.
- Polar alignment (Iris side S4a; page controls in [Iris core and phones](#iris-core-and-phones)):
  - [ ] The **`:MAZ` sign** (`kMazRightSign`): in the automatic loop's first round the AZ part of the error must shrink (the
        per-round error in the stage list), else flip the constant.
  - [ ] The **`:MAZ` unit**: AZ-axis arcmin divided by cos lat. If Motus's AZ calibration already counts sky arcmin it
        overshoots by 1/cos lat, which the loop shows as oscillation or divergence at high latitude.
  - [ ] The `:MAL` sign: the ALT part of the error must shrink round after round, else flip it.
  - [ ] A 60 deg turn; the arcmin error against a drift check; the direction of the ALT and AZ turns against the knobs.
  - [ ] `:XU#` returns to Tracking after `:MAL`/`:MAZ` and `:MXr` (Iris fails `stopped` and writes `:Q#` if tracking
        reads off twice).
  - [ ] The automatic loop end to end: rounds, convergence, `diverging`, STOP from the phone and from the LCD mid-round.
- Automatic alignment (v0.20, Adjust > Align, under the sky, a northern site (the southern one: below), home set at the marks):
  - [ ] Readiness: each item crossed then ticked (clock and stored-site one taps, home, `stars.bin`, camera); the button
        locked until all are ticked. The optics advice names the 12.5 mm preset (about 1°, 1.4"/px).
  - [ ] Autofocus stage at the pole: Auto range and step (log `af: a..b step s`); a "no star in the centre" ending goes on
        with the focus kept.
  - [ ] The whole run: solve at home, RA 60° turn, the ALT/AZ rounds to under 3', then Go home (the mount tracks at home
        afterwards), DEC 20° off the pole **on the side `:XHS` takes** (no `homeside`; if it says `homeside`, the DEC
        sign in `turnDec` is wrong), the solve and `:XHS` taken (the home shift shown, a few tenths of a degree), Go home.
  - [ ] STOP mid-run from the phone's bar (it shows STOP for the whole run), from the LCD and from Stellarium, at each
        stage: the move halts, the stage shows the reason, nothing moves after it.
  - [ ] Lock the phone mid-run: the run ends within about 15 s (`solve: nobody read the status` in the log) and the move
        going halts at once (`:Q#`). A second phone with Align open does not keep it going.
  - [ ] LCD STOP between moves (during a solve of the loop, of the true home, right after a Go home): the run ends
        "the mount stopped tracking" at the next move, which never goes out.
  - [ ] Test on a bright star: the GoTo lands within a few arc-minutes; Solve and sync here takes it out.
  - [ ] The AZ skip note (`AZ_STEPPER_SPEED`, v0.11.0 bench).
  - [ ] **LCD STOP gap**: an LCD STOP during the loop's ALT/AZ correction or the polar RA turn started from idle is missed (`:XU#` reads
        idle either way; the loop and the guide nudge need tracking and see it). Confirm; the fix is the STOP counter in
        BACKLOG Later.
- Southern site on the northern rig (m24; a typed site, -33.9, home set at the marks; hand on STOP: tracking turns
  backwards against the real sky, so nothing here proves a real southern mount):
  - [ ] Type the site on the phone; Motus holds it (`:Gt#`, LCD). Set home at the marks.
  - [ ] The alignment's true-home stage (or the whole run, the polar loop meaningless here) is not skipped: Go home, DEC
        counter +20 deg (`:XU#`, LCD DEC Pos), the real solve gives `4` (about 140 deg in DEC against a southern model);
        the run ends 20 deg off the pole with that verdict.
  - [ ] By hand (USB console or LX200), tracking on, after the DEC turn (at home `:XHC` answers `3`): `:XHC` with
        `:GR#`/`:GD#`'s position plus about 1 deg answers `1,...`; with the DEC counter 20 deg below home it answers `5`.
  - [ ] STOP mid-stage from the phone and from the LCD.
  - [ ] Go home, type the northern site back, Set home at the marks: one northern alignment passes as before.
- Drift correction (S4a), over a night with `polarFix` on:
  - [ ] The 5 min / 20 frame window and thresholds, the nudge sign, the re-centring (~12 frames of 2 s after a 2' nudge
        at 1.4"/px, longer with session frames), the session.txt line, no smeared light frame, `diverging` after a wrong
        sign.
  - [ ] `:Mgn` moves toward celestial north on both pier sides (the drift sign assumes it).
  - [ ] Motus's `:XGL#` LST matches the phone's LST and the mount's RA is right (synced or homed), else the nudge
        splits wrongly.
- Autoguiding:
  - [ ] Star field near the meridian and the equator, tracking on. Settings > Camera: guide exposure 2 s, Calibrate on
        the eyepiece row: 6 pulses in
        about a minute, then "Calibrated" with RA and DEC near 5 px/s each, an angle, a backlash and a `calScale` near
        the optics scale (about 1.4"/px). `nora`/`nodec`: tracking off or pulses not reaching Motus (its log:
        `[GUIDE]`).
  - [ ] Guiding from short exposures (Keep centred at the eyepiece, or a finder preset): the graph stays near 0, RMS a
        few arcsec at most.
  - [ ] An imaging session (10-30 s subs) guided automatically: one correction per frame; the session's dx/dy in
        session.txt stay small; the stack sharper than an unguided run.
  - [ ] **Automatic guiding resume** (v0.21): during a guided session a GoTo, Centre on target, a nudge and a jog each
        show `Paused: the mount is moving`, then `settling after a move` (5 s), then guiding again with a fresh
        reference (no pull back to the old spot); an LCD move the same. STOP on the phone, `:Q#`, the LCD's STOP and
        tracking off show `Waiting: after STOP, until tracking starts again` and resume only after tracking is started.
        A DEC pulse's deceleration never reads as Slewing (no spurious pause).
  - [ ] **One calibration per position**: calibrate the eyepiece, switch to another eyepiece preset (rescaled, still
        calibrated), to one 30 % or more off (`nocal:scale`, calibrate again).
  - [ ] **Finder guiding hand-over**: a finder preset (its focal length typed), tracking on: guiding starts by itself.
        Live view takes the camera (the page retries the stream; guiding `Paused: Live video uses the camera`, back
        after Live ends and the settle); a solve and autofocus each preempt the loop
        (`paused:busy`) and guiding comes back after them; camera settings during it answer `guiding`, then go through.
  - [ ] **Centre on target** under the sky: rounds to within 1′ from a few arc-minutes off; a GoTo from the phone, the
        LCD and Stellarium each get the automatic Centre; a planet and a typed position are skipped with the reason; STOP
        mid-Centre halts it; Motus answers `:Gr#` in high precision (else every Centre ends `moved`).
  - [ ] **Centre after a short GoTo** (m09): a phone or Stellarium GoTo of a few arc-minutes (ends inside one poll) gets
        the automatic Centre; a Sync (Solve & Sync, Stellarium's sync) never does; a GoTo from the phone while a Centre
        runs ends that Centre ("stopped") and the automatic one follows (the Arrived card gets it).
  - [ ] **Distance on every frame** (m09): after a Centre the top-left line shows the distance; nudges change it by
        ~0.08′ a tap in the right direction, a GoTo elsewhere hides it until the next Centre, clouds hide it.
  - [ ] **Finder Guide view** (m09): the box sits on a real star of the frame, its SNR moves with the guide exposure and
        gain (Settings > Camera); compare with the guiding state's star count.
  - [ ] **Nudges**: 5″ a tap shows on both axes and repeats cleanly; RA + is east, DEC + north on both pier sides.
  - [ ] **Keep centred** over 30 minutes without a session: the star stays put, the 5-minute drift solve, a nudge moves
        the held spot.
  - [ ] Note the real px/s and scale, then tune aggressiveness, min move and max pulse.
  - [ ] DEC backlash from the calibration (reported in ms): **Use as DEC backlash** sets `decbl` in steps. Guide with
        decMode both directions: the DEC graph settles without the long dead time after each reversal. The calibration
        measures at most 9999 ms (its longer first South, v0.22; about 75", 40 DEC steps): a reading at that ceiling
        means more; then the guide pulses get at most maxMs per reversal and North/South-only decMode is the better cure.
- Guiding follow-ups (m11, v0.22), under the sky:
  - [ ] **RA rate with cos(DEC)**: calibrate the eyepiece near DEC 0, then GoTo a field near DEC +50 with the Camera page
        open (it shows the mount, so Iris reads `:GD#`): `GET /api/guide` `cals.eyepiece.dec` near 0 and `rateRa`
        about 0.64 x the calibration's; a guided session there holds RA without oscillation (RMS as near the equator).
        With the phone locked from the start: the same (Iris polls `:GR#`/`:GD#` while guiding runs or calibrates).
  - [ ] **Calibration end**: the longer first South leaves the star about one 5 s step south of where it began (the
        steps no longer cancel); guiding then starts from there (a new reference), with no pull back.
  - [ ] **Dithering**: a session of 10 x 10 s with **Dither between frames** on: session.txt has `dither=on` and
        `dither: 3 of 3 moved...`; the frames' dx/dy step by a few px after frames 3, 6 and 9, one slot after each is
        reported dropped; guiding stays `Guiding` (no `lost`, also on a sparse field); the master dark is still applied
        (no `drift ... rows` warning); the stack shows fewer hot pixels than the same session without dither. Off: no
        `dither` lines. A dark run never dithers.
  - [ ] **Guide window** (finder only): finder guiding logs `guide loop: ... window 1280x960` (no `window failed`); a frame per
        exposure (2 s: the graph's period about 2 s, was about 4 s); a calibration completes in it; `log` heap lines show
        two 1.2 MB buffers. If `the 1280x960 window failed` shows, note the error: the loop ran on the whole frame.
  - [ ] **Window against the whole frame** (finder): before the update note the finder calibration made on the whole
        frame (`GET /api/guide`: `rateRa`, `rateDec`, `angle`); after it calibrate at the finder again (window): rates
        within ~3 %, angle within ~2 deg, the scale the same (same pixels, no binning). Star positions: a 5″ nudge moves
        the guide loop's `last.dx/dy` by the same px as the Guide view (whole frame) shows, in the same direction; the
        window's star count (`last.stars`) is about a quarter of the Guide view's on a uniform field.
  - [ ] **Recalibrate hint**: calibrate, then Centre on target: the log's `guide: solve` line shows the turn within 10
        deg of 0 or 180 (the RA sign; it becomes the baseline) and no hint. Turn the camera about 30 deg in its holder
        and solve (within 60 deg of the equator): "the camera turned since: calibrate again" on the Guiding card and in Settings > Camera; calibrate
        again: gone after the next solve.
  - [ ] **Backlash past 5 s**: a calibration's first South is 10 s; with Motus's DEC slack large (or `decbl` 0 on a
        worn gear) the backlash can read over 5000 ms, up to 9999; **Use as DEC backlash** says "over" only at 9999.
  - [ ] **Self-test** (`-DOAC_SELFTEST`): `ST PASS http.guide`, `post.guide.start`, `post.bad.guide`,
        `post.origin.guide`, `post.guide.stop`.
- Set home from solve (`:XHS`, with `:XHC` as its dry run, since v0.19; since v0.20 only the automatic alignment's true-home stage sends it,
  there is no button), under the sky:
  - [ ] Set home at the marks, tracking on, run the automatic alignment: at the true-home stage (DEC 20 deg off the pole,
        the solve, `:XHS`) the shifts are plausible, a GoTo lands better afterwards, the RA limit / flip points moved by
        the RA shift (e.g. `:MXr` to the ring end stops where expected).
  - [ ] Repeat the run after idling a few minutes (the drift term). By hand over TCP :4030: `:XHC` on the wrong DEC side
        answers the hint and moves nothing; with the mount idle it answers "start tracking first" (the readiness row
        keeps the button locked then).
  - [ ] `Mount::homeFromSolve` re-bases the RA counter while the TRK stepper runs (`setHomeAxis(0)` stops and restarts
        tracking first): watch for a tracking glitch.
  - [ ] A v0.18 Motus does not answer `:XHS`: one ~10 s queue wait, then the true-home stage fails.
- Optics presets:
  - [ ] After flashing over v0.13.0: Settings > Optics shows the old telescope and lists (the 1x Barlow entry gone) and
        one preset, the eyepiece / Barlow selected before, in use, with the same "/px as before (solve log still
        `window ... (solve)`).
  - [ ] Tick 12.5 mm + 3x, switch from the Status chip (confirm; Cancel keeps it); a switch during an imaging session, a
        solve or a guide calibration is refused with the message (during guiding it is taken).
  - [ ] Remove the eyepiece of the preset in use: the confirm names the one that takes over.
  - [ ] Prime focus mode: one row, presets per Barlow.
  - [ ] Reboot: the presets and the one in use come back. Untick (S8): tick 12.5 mm + 3x, untick every eyepiece-alone
        preset, reboot: they stay gone (`hw/Optics.cpp` `save()` failures are silent).
  - [ ] Phone: the matrix at 375 px with 5+ eyepieces and 3 Barlows (scrolls sideways only inside the grid); Turkish
        names in presets.

## First night

The order under the sky and the per-night notes are in [first-night.md](first-night.md). Cross-cutting checks for the
same night:

- [ ] STOP from the phone, `:Q#` and the LCD each stop guiding (until tracking is on again) and end a solve running at once (the LCD's STOP is seen at the next `:XU#`, within ~1 s).
- [ ] Both signed-update paths ([Iris and Motus updates](#iris-and-motus-updates)) pass before the rig goes out.
- [ ] The clock (SNTP over a joined hotspot, or the phone) is set before the first GoTo.
- [ ] Free heap and the 5 httpd sockets with the live view, a download and a WebSocket open at once.
- [ ] Save `session.txt`, the solve results and the guiding RMS.

## Open points of the v0.19 final review

No change made; decide on the bench.

- [ ] (a) A phone/Iris `:Q#` during a move begun while tracking returns to tracking after the ramp-down and a blocking
      catch-up (upstream behaviour, `onStopAll`; the LCD STOP leaves tracking off): a 60 s GoTo gives ~15' and ~1.4 s
      deaf; the wiki says so. Consider changing `onStopAll` (clear `_compensateForTrackerOff`, set
      `_suppressTrackingOnArrival` while an axis runs, as `Mount::stopAll()`); no host test covers `:Q#` mid-slew.
      Step and fine moves (`:MXr`/`:MXd`, `:XCM`, the LCD's Adjust) and every move begun from idle (a GoTo from idle and a
      jog or step inside it) no longer resume (m03, `Mount::lxStop`): only a GoTo or jog begun while tracking keeps the
      upstream rule; still open for those.
- [ ] (b) `:Q#` does not clear the manual-slew record when no axis runs (`_manual.resumed()` is only in the LCD
      `stopAll()`): a client arms `:XSM1#` from tracking, sends `:Q#`, disconnects: `:XSM0#` restarts tracking after the
      user's STOP. The fix is `_manual.resumed()` in `onStopAll`.
- [ ] (c) The bar's STOP during an Iris focuser move while tracking sends `:Q#` and ends tracking (no confirm);
      documented. A focus-only stop (`:FQ#`) would not.
- [ ] (d) Update all holds the Update library's 4 KB internal buffer from the Iris stage through the whole Motus install,
      beside `oac_rfw`'s 12 KB stack: read `heap tasks up` and the heap lines of a real Update all.
- [ ] (e) Add a reply-shape test for `:XGL#` (no `XG` row: it is framed as text by the rule for unknown `:X` commands;
      `:XGT#` the same).
- [ ] (f) F4 `idle` also covers Iris's own update, an upload and a catalog build: an AP-side Iris upload under Auto
      with the hotspot linked: the AP must stay.
- [ ] (g) The banner's Update all asks in the page's box: with the mount moving, a STOP on the bar closes it in one tap.
