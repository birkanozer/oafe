# Bench test plan

One test plan for the hardware, current to v0.19.0-beta.1, grouped by area. It collects the bench checklists of every
release from Slice 1 on; nothing has been bench-tested since about v0.4, so **nothing marked `[ ]` here has been
confirmed on hardware** (host tests, builds and the phone page on the mock only). Tick a check `[x]` with the date when
it passes on the bench (e.g. `[x] 2026-12-10`); a check that fails becomes a bug in `BACKLOG.md` (and stays `[ ]` here
until the fix passes). Tags like "since v0.18" say where a check came from. Unless stated, flash the Drive and the Link
together from the same release. The first-night order under the sky is in [first-night.md](first-night.md).

## Before you start

- Never flash without the board on its 12/24 V supply: the ST-Link alone back-powers it at ~2 V.
- Tooling: `.venv/Scripts/pio.exe` fails in this checkout ("uv trampoline failed to canonicalize script path"); use
  `.venv/Scripts/python.exe -m platformio` until the shim is reinstalled. Native tests need MinGW on PATH
  (`tools/gate.sh` puts it there).
- USB transmit on the bench board is dead (BACKLOG Debate): run LX200 checks over USART2 (PA2/PA3, USB-UART adapter at
  115200) or over the Link.
- [ ] Re-probe over SWD with the supply on: target voltage ≈ 3.3 V.
- [ ] First install with the loader: write `robin-robin_e3-full.bin` at `0x08000000` over the ST-Link (see
      [Loader and Drive updates](#loader-and-drive-updates)). A custom app alone: `cd firmware/drive &&
      ../../.venv/Scripts/pio.exe run -e robin_e3 -t upload` (goes to `0x08004000`).
- [ ] Re-attach the ST-Link over SWD after the first boot: JTAG is remapped off at the top of `setup()`, SWD must still
      work; if not, recover with connect-under-reset.
- Debug build (store and UART evidence): copy the example config to `firmware/drive/Configuration_local_robin_e3.hpp`,
  add `#define DEBUG_LEVEL (DEBUG_INFO|DEBUG_EEPROM|DEBUG_STEPPERS)` (default `DEBUG_NONE`, `Configuration_adv.hpp`),
  build and upload `robin_e3`. The log goes to USB Serial at 19200; LX200 replies are muted on USB in this build, so run
  LX200 checks over Serial2 (USB-UART, 115200).
  - [ ] The boot log names the active store: `[EEPROM]: STM32: Using AT24C32 (I2C)` or `flash emulation`.
  - [ ] The boot log has `[STEPPERS]: UART connection to RA driver successful.` and the same for DEC (Mount.cpp:451).
        `:XGMS#` is no evidence (compile-time strings). The motor holds noticeably softer than at VREF current.
- Link USB console (wiki Advanced Usage; disconnect the camera module's Mini-360 first): `status`, `update check`, `log`.
  - [ ] Opening the port with `tools/oafe_console.py` does not reset the ESP32 (a terminal that toggles DTR/RTS may).
- Link self-test build: prints `ST HEALTH`, `ST PASS ...` and `ST NOTE` lines (used below).

## Drive board and LCD

- [ ] Driver enables at boot: measure the RA/DEC/Z/E EN pins and motor current at boot, before and after driver config.
      Z and E EN read HIGH (disabled). With a TMC UART wire unplugged that axis stays disabled
      (`UART_CONNECTION_TEST_TXRX 1` in the example config), not running on VREF current.
- [ ] Z socket pins (PC14/PC15/PB8) on the real `_0003` board.
- [ ] Release build (default `robin_e3`, no debug output, LX200 on USB): USB serial at 19200 answers `:GVP#` and
      `:GVN#`; `:SY` sync (21 chars) gets a `1`/`0` reply. Blocked while USB transmit is dead.
- [ ] The same `:GVP#` over USART2 (PA2/PA3) with a USB-UART adapter at 115200.
- [ ] USART2 network commands with a USB-UART adapter (since v0.5): `:XNM1,2,-60#`, `:XNI…#`, `:XNNMy iPhone#`, `:XNG#`;
      the LCD page shows Hotspot, then No Link after 5 s.
- [ ] USB-C serial cable: continuity in both plug orientations, 220 ohm.
- LCD: stock 12864 on "Ender-3 EXP1" (`docs/wiring.md`), supply off while plugging in.
  - [ ] Boot: the status screen appears. Blank or garbled: check the cable key, try a slower U8g2 SPI bus delay (the
        ST7920 at 3.3 V logic is the known risk).
  - [ ] Knob: one detent = one step in the right direction (else `ENCODER_INVERT` or counts per detent). Settings >
        System > Knob invert flips it.
  - [ ] Buzzer beeps on click.
  - [ ] Fast path: click the alert, set date and time, GoTo unlocks.
  - [ ] GoTo a star, confirm: ARRIVED then TRACKING; Sync on target.
  - [ ] Park: PARKING screen; click: STOP works mid-park.
  - [ ] Setup screen shows the Polar alt row; Settings > Drivers shows its footer (since v0.11).
  - [ ] Splash (since v0.18): shown after power-on, the reset button and an update; not after a watchdog reset, nor after
        a long press on REBOOTED. The boot splash of a custom build says Custom build.
  - [ ] Start track On (Settings > System): the mount tracks after a power-up.
- [ ] ALT on the E socket answers at boot (no DRIVER FAULT) and moves in Adjust; AZ and ALT quiet while moving
      (stealthChop at all speeds) (since v0.4).
- [ ] Supply row offers 12/15/20/24 V (and Auto).
- [ ] Focus fallback on the Drive (ULN group B), only if used: before wiring the ULN2003 meter PC10 (EXP2 7), it may be
      the board's SD-card detect line; then coil order and direction, coils cold when idle.
- Supply sense (J8 divider: 100k from the supply after the fuse, 10k to GND, 1 %):
  - [ ] PA1 stays below 3.3 V at the highest supply.
  - [ ] The shown `Auto` voltage against a meter on the power bank (15 V) and the wall adapter (20 V); set
        `SUPPLY_SENSE_CAL` if it is off by more than ~0.3 V.
  - [ ] Auto switches 15 <-> 20 within a few seconds while idle or tracking, waits during a slew; `Auto --` without the
        plug.
- LCD languages:
  - [ ] Official image: Settings > Language offers five languages; switch EN <-> TR; Deutsch, Espanol, Francais render.
  - [ ] Custom builds: once with `OAFE_LCD_LANG1 fr` / `OAFE_LCD_LANG2 de`, once with `OAFE_LCD_LANG2 none`: every
        screen, accents drawn, nothing cut off, no Language row with one language.
- LTO build (since robin-size; LTO also inlined the weak init hooks, clock and tick):
  - [ ] The board boots, both serial ports run at their baud, the LCD clock ticks in time.
  - [ ] Tracking for 10 min (RA steps steady, no stalls); slews on all four axes with STOP mid-slew.
  - [ ] The knob (all EXTI lines), the buzzer (TIM4), TMC UART reads on every driver (Settings > Drivers check:
        SoftwareSerial on TIM7), USB and Link serial both answering under load, the AT24C32 on I2C.
  - Optional, size: `-Os` + LTO would bring robin_e3 to ~139 KB; only with the tracking and slew checks above.
- [ ] Motor heat: touch-check DEC after a long session (since v0.11).

## Drive motion

- [ ] Next round (once driver check results reach the phone, BACKLOG Next): run Settings > Drivers, then Claude reads
      the results from the PC over the Link API and reviews every axis (result, A %, B %, n, GSTAT). AZ/ALT are loud
      during the check (spreadCycle at 50 full steps/s): expected. Coil pairs and JST plugs already passed continuity.

- [ ] Direction of every axis (for the help texts, BACKLOG Adjust redesign): from the Step page, move each axis + and −
      and write down the turn, looking at each axis head on (as the OAE wiki's "Verifying direction"). Expected: RA +
      anticlockwise, DEC + anticlockwise (DEC − clockwise), ALT + the telescope looks higher, AZ + the telescope looks
      right (clockwise from above), focus Out + lengthens. Fix a wrong one with Invert, not in the text.
- [ ] Manual slew (`:Q#`, Slice 1): RA and DEC both ways; `:Q#` stops. Watch for missed or garbled driver writes when a
      slew starts with Serial2 traffic flowing.
- [ ] LCD jog RA and DEC: let go and it stops within ~0.3 s; a click while moving, on any screen, is STOP.
- [ ] RA moves 15° in 1 h while tracking; no skips in Adjust and GoTo. If AZ still skips: `AZ_STEPPER_SPEED` 400 ->
      ~250, then spreadCycle on AZ/ALT (since v0.11).
- [ ] Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s).
- [ ] `:MS` refusals over the Link answer as documented.
- [ ] RX ring burst: with `:GR#` polls running, send 60+ bytes of `:GVP#` at once over USART2 (or
      `printf ':GVP#:GVN#...'` on USB) while the LCD redraws: every reply arrives, none lost.
- Manual slews (`:XSM`/`:XSX`/`:XSY`, `nc oafe.local 4030` or the WebSocket). `:XSM1#` arms manual mode; a non-zero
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
        second (the Link writes `:XSM0#`); with tracking off before `:XSM1#` it stays off.
  - [ ] With a second client holding `:XSY1#`, closing the first leaves DEC moving until the second closes.
  - [ ] A GoTo started from the LCD after `:XSM1#`, then the client closed: the GoTo goes on.
- A move from idle ends idle (F1, since v0.19). Idle mount, tracking off:
  - [ ] `:MXr1000#`, `:MXd-500#`, the LCD Adjust step moves, a phone pad hold and release of each direction: all end idle
        (`:XU#`, LCD IDLE).
  - [ ] `:XSM1#`, `:XSX1.0#`, `:XSX0#`, `:XSM0#` stays idle; `:Q#` after a manual slew from idle stays idle.
  - [ ] The same with tracking on: each ends TRACKING.
  - [ ] `:XSM1#` while tracking, then `:MXd10#` or a pad jog: ends tracking.
  - [ ] `:XSM1#` while tracking, then LCD STOP (separately: `:MT0#`, LCD Park), then `:MXd10#`: ends idle.
  - [ ] `:XSM1#`, `:XSX1.0#`, LCD STOP, `:XSX1.0#`, `:XSM0#`: tracking stays off.
  - A lone step move from idle that still ends tracking is unexplained (the code path already ends idle): log the
    sequence (Link `:XU` polls, the LCD path); the cause is not in `moveStepperBy`. Known narrow cases, no change
    planned: `:MT0#` during a manual run armed from tracking restarts tracking at arrival; the `checkRALimit` stop does
    not clear the record.
- Limits:
  - [ ] `:MXr` past the RA ring end answers `0` and does not move; a step back inside moves; LCD Adjust RA at the limit
        does nothing; a mid-range polar turn still works (since v0.18).
  - [ ] Change an RA limit (Settings > Motors > RA limits), power-cycle: kept; a GoTo past the new limit flips as
        expected. DEC limit rows follow `:XSDLU#`.
- Motors rows (since v0.13). Defaults: RA current 707 mA, hold 50 %, Stealth, Invert Off, speed 1200, accel 6000;
  AZ/ALT 162 mA, hold 30 %. Currents only go down from the configured (rated) value; more needs the config and a rebuild.
  - [ ] After the upgrade each motor (Settings > Motors) shows these defaults.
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
- [ ] `:XCN#` gives the row count of the build: `48#` on v0.19 (39 on v0.13, 35 before the backlash rows); retired rows
      keep their id and stay listed.
- [ ] Over a board with saved settings (since Round 10): every old row survives; the new rows show the build's defaults
      (Settings > Motors > RA/DEC limits, Settings > System).
- [ ] Restore a backup from the phone: a row out of range is listed.
- Flash emulation (a Robin E3 with no AT24C32 answering; since v0.18):
  - [ ] v0.17 with changed settings, then v0.18 or later over the air: settings kept (log "settings moved from the old
        flash page"), not moved again, a factory reset not undone. Note which store the board logs at boot.
  - [ ] Change a setting while tracking: LCD NOT SAVED YET and the phone banner, gone once the mount stops.
- [ ] MPU-6050 removal (S2, since v0.19): a board with level rows set and calibrated on v0.18, updated to v0.19 from a
      v0.18 Link and from a v0.19 Link: every setting kept, the diff says "All settings kept", restoring an old backup
      works, no fault with the sensor still plugged in.

## Loader and Drive updates

Board on its supply, ST-Link attached for the first install.

- [ ] Write `robin-robin_e3-full.bin` at `0x08000000`: the Drive boots as before (about 0.3 s later), settings intact,
      `:XNV#` says `...,3001,O,1` for a release build.
- [ ] Link on: Settings > Update > Drive firmware shows the version. Install a newer signed release from the card and
      from GitHub: backup file written, the arbiter refuses clients, progress to 100 %, the Drive restarts, the diff list
      is right. Time the COMMIT (the Ed25519 check on the 72 MHz M3; the Link waits 10 s).
- [ ] Pull the Drive's power during WRITE: the LCD stays dark or frozen; the Link's next "Install from the card" (power
      the Drive first) finishes it.
- [ ] Power-cycle the Drive with the Link offering an update: HELLO within 300 ms.
- [ ] A custom build (`pio run -e robin_e3 -t upload`) boots behind the loader and the page says custom.
- [ ] An unsigned image uploaded with a forged `.sig` is refused by the Link; a session driven by hand with a wrong
      signature leaves the Drive in its loader (BadSig).
- [ ] HSE start on a cold board; the HSI fallback with the crystal shorted out.
- [ ] `RCC->CSR`: no "rebooted" warning after an update, still one after a watchdog reset.

## Link core and phones

Phones: iPhone Safari, Android Chrome and Firefox, unless stated.

- [ ] First run: join `OAFE-Link`, open `http://192.168.4.1` and `http://oafe.local`; a new AP password restarts the AP
      and the phone must rejoin.
- [ ] Every route answers on a phone: `/`, `/update`, `/api/info`, `/api/wifi`, `/api/sd`, `/manifest.json`,
      `/icon-180.png`.
- [ ] `:GVP#` over the WebSocket and over :4030 (`nc`) at the same time.
- [ ] Drive over the Link: `:XU#`, `:XCN#`, `:XCL`, `:XCS`.
- [ ] WebSocket guards by status: `403` for a foreign Origin, `101` for the Link's own, `503` when a third client
      connects. A locked phone frees its WebSocket slot in ~12 s.
- [ ] STOP latency within 20 ms at the Link while an upload runs (the httpd task serves uploads and WebSocket frames;
      its 1 s timeouts bound the wait) and while a long reply streams; the worst-case Drive reply time against the 3 s
      cap.
- [ ] Android keeps the Link's WiFi without internet.
- [ ] Phone connections: handshakes and TIME_WAIT pcbs at page entry; push rate; STOP latency while guiding with the
      Camera page open; Safari/Firefox binary frames and MJPEG close.
- [ ] Sockets: free heap and the 5 httpd sockets with the live view, a download and a WebSocket open at once.
- [ ] Every page (since v0.11): GO M31 then SYNC; the hold pad with release and with the WiFi dropped mid-hold; the
      automatic clock (SNTP over a joined hotspot, or the phone); the GPS hop after Pages is enabled; catalog spot
      checks.
- [ ] Night page: no white areas; Add to Home Screen shows the red icon.
- [ ] Page details (since v0.12): keyboard lift, notch insets, slider styling, the landscape Point layout (card beside
      the list, uses `:has`), the inert tab bar under the confirm box, the "?" inside buttons (`:has`; older browsers
      keep it beside the button).
- Default-password banner (F3, since v0.19):
  - [ ] Change the AP password: the banner goes.
  - [ ] Tap Ignore on one phone: the banner goes on a second phone (push) and stays after a Link reboot; set the AP
        password to `oafe12345` again: the banner returns. Settings > Network keeps its note while dismissed.
        `POST /api/wifi {"ignoreDefault":false}` answers 400.
- Mount bar (S3, since v0.19), iPhone Safari and Android Chrome:
  - [ ] Every state (MOVING, TRACKING, IDLE, PARKED, FAULT, NO REPLY, NOT CONNECTED), the Stop tracking confirm, a quick
        double tap after STOP starts nothing, the offline STOP latch, landscape text, German and French width.
  - [ ] Motion the page did not send (LCD, Stellarium, Link moves) reaches the bar with the `:XU` poll lag (~1 s, 2 s
        with the queue busy).
  - [ ] Grey band (user's iPhone screenshot, Settings > Mount, not connected): the page draws nothing there, cause
        unverified (an empty Mount tab, or the iOS picker with the `--kb` lift, which S7 removed). The page now has
        `html { background }` and an empty-state line: check on the iPhone and close it.
- Select sheet (S7, since v0.19; never run on a real browser, the 390/360 px sweep was on the mock only):
  - [ ] Open every kind of select (optics chips, language, rates, camera size, guiding, settings rows, update channel):
        the sheet sits above the dock; the on-screen keyboard case (`--kb`).
  - [ ] VoiceOver/TalkBack read name + value + listbox; Escape and the back gesture; a poll that changes the value while
        the sheet is open.
- Align tab (S5, since v0.19), with a real Link:
  - [ ] The five cards open one at a time (`<details name>`, the `toggle` fallback on an older browser).
  - [ ] Easy start's live view stops when its card closes, another opens or a solve/polar job holds the camera, and
        comes back after it.
  - [ ] Correct AZ, Automatic (round k of n, Cancel, `diverging`), the polarFix toggle and its drift line.
  - [ ] Start guiding under a running session guides from the session's frames (no `busy`, one correction per frame);
        with no session it guides from Guide from.
  - [ ] Home > Refine by solving; the Files link on Camera and on Settings > SD card.
  - [ ] German tab label "Abgleich": ask a native speaker (it clips less than "Ausrichten" at 360 px, but may not be the
        word).
- UI audit:
  - [ ] es/fr/tr at 360 and 390 px after the last layout fixes (`SHOT_AUDIT=1 tools/wiki_shots/shoot.py`, all five
        languages).
  - [ ] iOS large text (the audit does not render it).

## WiFi

- [ ] Hotspots: store a hotspot, the Link joins it within seconds without a reboot, and again after a reboot.
- [ ] Saved hotspots: add three, the Link joins the first one it sees; move up, remove; a 6th is refused; the old single
      hotspot shows as entry 1 after the upgrade; Own WiFi Off refuses removing the last.
- Own WiFi On (default):
  - [ ] Save a phone hotspot, keep the phone off the access point: the Link joins within ~1 min (strongest, -80 dBm or
        better). With a phone on the access point no scans run.
  - [ ] Both interfaces serve `oafe.local`, the page and :4030.
  - [ ] With no phone on the AP, a scan does not run during a GoTo.
- Own WiFi Auto (F4, since v0.19: hotspot first, the AP is torn down at run time):
  - [ ] Boot: saved networks first; the AP comes up only when none links within ~20 s.
  - [ ] Teardown: with a saved hotspot linked for ~20 s and the mount at rest, the AP goes; the station link survives
        `softAPdisconnect` + the mode change; `oafe.local` resolves on the hotspot right after (`MDNS.end()` + restart,
        ~1 s of re-probing); the phone rejoins through the hotspot.
  - [ ] Hotspot off: the AP returns ~20 s later. Hotspot on again: the first scan 10 s after the AP is up, then once a
        minute, with a phone on the AP.
  - [ ] A marginal hotspot must not bounce the phone (join, 20 s stable, AP down, link lost, 20 s, AP up, 10 s, join):
        watch the period (>= ~55 s expected; the backoff counts only timed-out joins).
  - [ ] Nothing joins or tears down during motion, a session, a download or an update (a download that starts in the
        middle of a ~10 s try is still cut).
  - [ ] STOP latency from a phone on the Auto fallback AP during a scan (a scan takes ~100 ms per channel; each failed
        try pulls the AP off-channel up to 10 s; estimate 0.2-1 s from the TCP retransmit).

## Link and Drive updates

Both good update paths must pass before the rig goes out.

- [ ] Settings > Update shows the running version. With only the access point: "No internet", Check greyed. Joined to a
      phone hotspot with mobile data: Check shows the latest release; Install appears only when it is newer.
- [ ] GitHub download: progress, signature check, restart; serial log `update: vX.Y.Z signed and selected`. Note the
      internal heap during the HTTPS download (`ST HEALTH` in a self-test build), the redirect handling, the verify time
      and how long a download takes.
- [ ] Download by hand: `curl -X POST -H "Origin: http://oafe.local" -H "Content-Type: application/json"
      -d '{"github":"vX.Y.Z","downgrade":true}' http://oafe.local/api/update`, then `curl http://oafe.local/api/update`
      until `done`. Without `downgrade` the same request ends `older`.
- [ ] Offline form, from each phone (page form and `/update`): the matching `.bin` + `.sig` installs and restarts (a
      same-version reinstall asks to confirm). Refused, the old image running on each time: a `.sig` from another
      release (`signature`), the `.bin` alone (`nosig`, at once), a JPEG with a valid `.sig` (`type`).
- [ ] Mount busy: start a GoTo (or Go home, a manual slew from Adjust) and install: `mount busy`; a long GoTo still
      slewing after 5 s is still refused (the Drive's `:XU` state); with an install already done the restart waits until
      the mount stops.
- [ ] A refused large upload (e.g. while the mount moves) shows the error on the phone, not a network error.
- [ ] An allocation failure in an update session reports `tlsmem` (per-task count; since v0.18).
- [ ] Channels: Update channel Beta, then Stable (the "newer beta" note and Install (older)); Beta -> Stable never
      downgrades without the confirm. A custom Link shows the disabled boxes and refuses `/update`.
- Update all (S1, since v0.19). Order: Drive download, Link download (staged in the spare slot, not selected), Drive
  install, Link select + restart.
  - [ ] End to end with Drive and Link both behind (v0.19 Link + v0.19 Drive after a test release), Drive only, Link
        only. After a Link update from v0.18 the banner's Update all installs the Drive part.
  - [ ] Force a failure at each step (pull the hotspot during each download, cut the Drive cable during the install):
        the Link is unchanged and the message says so; the Drive retries from the card.
  - [ ] A power cut between stage and select boots the old Link.
  - [ ] `Update.end()` still works minutes after the last write (after a real Drive install).
  - [ ] The page may miss "done" (the Link restarts ~1 s after select) and just reconnects.
  - [ ] The Drive install waits for `:XNV#` to report the new version (`noanswer` otherwise).
  - [ ] With the AP on and the hotspot joined, the Link keeps serving the page.
- [ ] Drive download from GitHub on a network that failed before. Field 2026-12-03 (v0.18.0-beta.1, `home-wifi`):
      the release lookup worked (6-17 s handshakes) but the signature download (github.com release asset, redirected to
      release-assets.githubusercontent.com) failed after 18-23 s with `Failed to open a new connection` -> `net`;
      memory fine. v0.19 logs every hop (`update: <step> <host> status|failed: esp .. mbed .. errno .. after .. ms`, USB
      console `log`) and retries a failed connection once after 2 s. On that network (or any that failed): Settings >
      Update > Drive firmware, then `log`; read the outcome against the (a)(b)(c) rules in BACKLOG Next. Also: a normal
      home network still updates both parts, and the 2 s retry pause shows in the log only after a real failure.
- TLS memory (BACKLOG Bugs, report 2026-12-01 (5); fixed in v0.17.0-beta.1, not verified on the board). On the field
  Link: camera ready, live view open, joined to the hotspot.
  - [ ] USB console `update check` ends in `update: ... latest vX` (no `-0x7F00`); the log shows
        `heap tls open: internal free ...` and `heap tls up (session low N)` with N >= 12288; `status` shows the
        `memory` line.
  - [ ] Repeat a few checks and one Link + one Drive download without a reboot, then a catalog build file.
  - [ ] Self-test build once on a bench joined to a hotspot: `ST PASS tls.github`, margin in its `ST NOTE`.
  - [ ] Read the boot lines `heap boot` / `wifi up` / `httpd up` / `tasks up` / `cam ready`: what the camera's DMA
        buffers and the task stacks really take.
  - If the margin is thin: PSRAM stacks (`xTaskCreatePinnedToCoreWithCaps`) for tasks that never write flash/NVS
    (solve 12 KB, stack 8 KB, autofocus 8 KB, camfile 4 KB), never for `oafe_gh`, `oafe_cat`, `oafe_rfw`, guide, focus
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
- Focus (Link-driven 28BYJ-48):
  - [ ] Motor direction and `kFocusInvert`; LCD focus moves over `:XNF`; autofocus on a real star with manual exposure.
  - [ ] Focus backlash (Adjust > Focus) set to the gearbox slack (step in, then out in single taps until the image
        changes). Autofocus twice from different sides: the same best position within a few half steps. Reboot: the
        setting and the last direction are kept.
- Sessions and stacks. Done 2026-11-30 (indoors, lit room): 5-50 s sessions run and stack, frame period +0.13 % of the
  set one; master darks subtract (same scene: 150 -> 1.9 ADU); full-size downloads and the full-size colour JPEG work.
  - [ ] Under the sky: darks (cap on) at 20-50 s, x1 and x4: hot pixels, noise, whether x1 leaves faint signal under
        1 ADU (8-bit bus); `stars=` on capped frames stays 0 (hot clusters must not pass as stars).
  - [ ] The level drop after the RAW setup (about half in the first minute, light and dark alike, cause unknown; frames
        are dropped for 60 s now): compare the first kept frames with the last ones of a long session.
  - [ ] Frames showed no scene even with the cap off: check focus, lens and light path.
  - [ ] Open the FITS in Siril/DSS. The Bayer order is unconfirmed in the raw (SNR RAW) mode; the colour JPEG assumes
        BGGR.
  - [ ] Downloads run at about 0.35 MB/s on loopback (a 9.8 MB RAW frame in 32 s): measure over WiFi on a phone.
- [ ] Memory (since v0.18): `log` after two sessions back to back; compare `heap session start` DMA largest with
      `heap session RAW and buffers` (the RAW DMA block); `esp_camera_set_psram_mode` for the RAW run if it is the limit.
      If the DMA largest in `heap live view back after the session` / `heap stack end` shows the live-view re-init
      splitting the RAW block: free the session's card buffer before the live view comes back (the stack then takes its
      own).
- Create dark frames (S6, since v0.19), real card and camera:
  - [ ] The default 12 pairs back to back (about 88 min estimated): compare `session.txt` with the constants of
        `darkPairSeconds` (init 5 s, write 3 s/frame, stack 60 s; the 60 s settle is real).
  - [ ] One "Lens cap on?" confirm, the GB shown matching the RAW folders on the card (frames x pairs x 9.8 MB).
  - [ ] Cancel in each state (exposing, stacking, between pairs, during the busy retry) keeps the finished masters and
        stacks no partial one. The card-space refusal is visible on the page.
  - [ ] Memory between pairs (RAW deinit/init 12 times): the `log` `heap` line before pair 1, the run task's 4 KB stack
        high-water mark.
  - [ ] A second run right after the first (the PSRAM-stack run task is suspended at its end and deleted by the next
        start): no crash, no 503 `lowmem`.
  - [ ] A capture tapped between pairs (busy retry); the phone locked during the run; a mount STOP does not stop it.
  - [ ] A light start with no master dark: the box keeps [Make now][Later][Skip] across the 1 s poll (checked on the mock
        only), at 360 px. Now -> cap off -> the session starts; Later -> the prompt after a complete session; Escape or
        STOP starts nothing.
- [ ] Files page: delete speed of 999-frame sessions, list speed of a big DCIM, STOP latency during downloads and
      deletes, iOS/Android download behaviour, FITS preview of a full frame on a phone.
- microSD (pins 38-40 unverified; since v0.10):
  - [ ] Size and free match a PC; a new exFAT card shows "unformatted"; Format gives FAT32.
  - [ ] A card pulled mid-format reports "format failed" and the Link keeps running; STOP stays fast during a format.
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
  - [ ] Sync, and Solve + GoTo again landing on the target.
  - [ ] "Too few stars" fields: how often Tycho-2 is too thin.
- Easy start:
  - [ ] Under the sky: the pick's weights (`app/align.js` `rank`) are a first guess; Easy start's Solve & Sync
        (`/api/cam/solve`) has never run under a sky.
- Polar alignment (Link side S4a; page controls in [Link core and phones](#link-core-and-phones)):
  - [ ] The **`:MAZ` sign** (`kMazRightSign`): Correct AZ once, the AZ error must shrink, else flip the constant.
  - [ ] The **`:MAZ` unit**: AZ-axis arcmin divided by cos lat. If the Drive's AZ calibration already counts sky arcmin it
        overshoots by 1/cos lat, which the loop shows as oscillation or divergence at high latitude.
  - [ ] The `:MAL` sign for Correct ALT.
  - [ ] A 60 deg turn; the arcmin error against a drift check; the hints (raise/lower, left/right) against the knobs.
  - [ ] `:XU#` returns to Tracking after `:MAL`/`:MAZ` and `:MXr` (the Link fails `stopped` and writes `:Q#` if tracking
        reads off twice).
  - [ ] The automatic loop end to end: rounds, convergence, `diverging`, STOP from the phone and from the LCD mid-round.
  - [ ] The AZ skip note (`AZ_STEPPER_SPEED`, v0.11.0 bench).
  - [ ] **LCD STOP gap**: an LCD STOP during Correct ALT/AZ or the polar RA turn started from idle is missed (`:XU#` reads
        idle either way; the loop and the guide nudge need tracking and see it). Confirm; the fix is the STOP counter in
        BACKLOG Later.
- Drift correction (S4a), over a night with `polarFix` on:
  - [ ] The 5 min / 20 frame window and thresholds, the nudge sign, the re-centring (~12 frames of 2 s after a 2' nudge
        at 1.4"/px, longer with session frames), the session.txt line, no smeared light frame, `diverging` after a wrong
        sign.
  - [ ] `:Mgn` moves toward celestial north on both pier sides (the drift sign assumes it).
  - [ ] The Drive's `:XGL#` LST matches the phone's LST and the mount's RA is right (synced or homed), else the nudge
        splits wrongly.
- Autoguiding:
  - [ ] Star field near the meridian and the equator, tracking on. Camera > Advanced: exposure 2 s, Calibrate: 6 pulses in
        about a minute, then "Calibrated" with RA and DEC near 5 px/s each, an angle, a backlash and a `calScale` near
        the optics scale (about 1.4"/px). `nora`/`nodec`: tracking off or pulses not reaching the Drive (its log:
        `[GUIDE]`).
  - [ ] Guiding from short exposures: the graph stays near 0, RMS a few arcsec at most. STOP on the phone, a GoTo, a jog
        and tracking off each end it (stopped / moved / tracking); tracking off on the LCD ends it at the next correction
        (`notracking`); `:Q#` and the LCD STOP each end it.
  - [ ] An imaging session (10-30 s subs), then Start guiding from the session's frames: one correction per frame; the
        session's dx/dy in session.txt stay small; the stack sharper than an unguided run.
  - [ ] Note the real px/s and scale, then tune aggressiveness, min move and max pulse.
  - [ ] DEC backlash from the calibration (reported in ms): **Use as DEC backlash** sets `decbl` in steps. Guide with
        decMode both directions: the DEC graph settles without the long dead time after each reversal. The calibration
        measures at most 5000 ms (about 38", 20 DEC steps): a reading at that ceiling means more; then the guide pulses
        get at most maxMs per reversal and North/South-only decMode is the better cure.
- Set home from solve (S2, since v0.19), under the sky:
  - [ ] Set home at the marks, Go home, tracking on, DEC 15-30 deg off home with N on the pad, fine polar alignment
        first, Solve, Set home from solve: shifts plausible, a GoTo lands better, the RA limit / flip points moved by the
        RA shift (e.g. `:MXr` to the ring end stops where expected).
  - [ ] Repeat after idling a few minutes (the drift term); with the DEC on both sides (the wrong side answers the hint
        and moves nothing); and idle (answers "start tracking first").
  - [ ] `Mount::homeFromSolve` re-bases the RA counter while the TRK stepper runs (`setHomeAxis(0)` stops and restarts
        tracking first): watch for a tracking glitch.
  - [ ] A v0.18 Drive does not answer `:XHC`: one ~10 s queue wait per solve, then no button.
- Optics presets:
  - [ ] After flashing over v0.13.0: Settings > Optics shows the old telescope and lists (the 1x Barlow entry gone) and
        one preset, the eyepiece / Barlow selected before, in use, with the same "/px as before (solve log still
        `window ... (solve)`).
  - [ ] Tick 12.5 mm + 3x, switch from the Status chip (confirm; Cancel keeps it); a switch during an imaging session and
        during guiding is refused with the message.
  - [ ] Remove the eyepiece of the preset in use: the confirm names the one that takes over.
  - [ ] Prime focus mode: one row, presets per Barlow.
  - [ ] Reboot: the presets and the one in use come back. Untick (S8): tick 12.5 mm + 3x, untick every eyepiece-alone
        preset, reboot: they stay gone (`hw/Optics.cpp` `save()` failures are silent).
  - [ ] Phone: the matrix at 375 px with 5+ eyepieces and 3 Barlows (scrolls sideways only inside the grid); Turkish
        names in presets.

## First night

The order under the sky and the per-night notes are in [first-night.md](first-night.md). Cross-cutting checks for the
same night:

- [ ] STOP from the phone, `:Q#` and the LCD each end guiding, a solve and (planes on only) a plane track running at once
      (the LCD's STOP is seen at the next `:XU#`, within ~1 s).
- [ ] Both signed-update paths ([Link and Drive updates](#link-and-drive-updates)) pass before the rig goes out.
- [ ] The clock (SNTP over a joined hotspot, or the phone) is set before the first GoTo.
- [ ] Free heap and the 5 httpd sockets with the live view, a download and a WebSocket open at once.
- [ ] Save `session.txt`, the solve results and the guiding RMS.
- [ ] Planes (only once re-enabled, `OAFE_PLANES 1`): the TLS fetch on this board
      (internal heap while the live view streams); a real pass with a hand on STOP; tune
      `kTrackPeriodMs`/`kTrackLeadMs`/`kTrackMaxRateDegS` from it (one GoTo per second makes the RA/DEC ramps restart).

## Open points of the v0.19 final review

No change made; decide on the bench.

- [ ] (a) A phone/Link `:Q#` during a move begun while tracking returns to tracking after the ramp-down and a blocking
      catch-up (upstream behaviour, `onStopAll`; the LCD STOP leaves tracking off): a 60 s GoTo gives ~15' and ~1.4 s
      deaf; the wiki says so. Consider changing `onStopAll` (clear `_compensateForTrackerOff`, set
      `_suppressTrackingOnArrival` while an axis runs, as `Mount::stopAll()`); no host test covers `:Q#` mid-slew.
- [ ] (b) `:Q#` does not clear the manual-slew record when no axis runs (`_manual.resumed()` is only in the LCD
      `stopAll()`): a client arms `:XSM1#` from tracking, sends `:Q#`, disconnects: `:XSM0#` restarts tracking after the
      user's STOP. The fix is `_manual.resumed()` in `onStopAll`.
- [ ] (c) The bar's STOP during a Link focuser move while tracking sends `:Q#` and ends tracking (no confirm);
      documented. A focus-only stop (`:FQ#`) would not.
- [ ] (d) Update all holds the Update library's 4 KB internal buffer from the Link stage through the whole Drive install,
      beside `oafe_rfw`'s 12 KB stack: read `heap tasks up` and the heap lines of a real Update all.
- [ ] (e) Add a reply-shape test for `:XGL#` (no `XG` row: it is framed as text by the rule for unknown `:X` commands;
      `:XGT#` the same).
- [ ] (f) F4 `idle` also covers the Link's own update, an upload and a catalog build: an AP-side Link upload under Auto
      with the hotspot linked: the AP must stay.
- [ ] (g) The banner's Update all asks in the page's box: with the mount moving, a STOP on the bar closes it in one tap.
