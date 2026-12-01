# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Next

- **robin-size bench test (LTO, LCD languages, settings block 0xA7).** Flash the new robin_e3 over a board that runs
  v0.14.0 with changed settings (a Motors current, a backlash, Language Turkish, Level calibrated): every value and
  the Level/DEC calibration survive the first boot (the 0xA6 block is rewritten once as 0xA7: `:XCL` rows and the
  LCD agree); power-cycle twice more. LTO: tracking for 10 min (RA steps steady, no stalls), slews on all four axes
  with STOP mid-slew, the knob (all EXTI lines), the buzzer (TIM4), TMC UART reads on every driver (Settings >
  Drivers check: SoftwareSerial on TIM7), USB and bridge serial both answering under load, the MPU-6050 and AT24C32
  on I2C. Languages: switch EN <-> TR on the LCD; then build once with `OAFE_LCD_LANG1 fr` / `OAFE_LCD_LANG2 de` and
  once with `OAFE_LCD_LANG2 none`, look at every screen (accents drawn, nothing cut off, no Language row with one).
  Optional, size: `-Os` + LTO would bring robin_e3 to ~139 KB; only with the tracking and slew checks above.
  Rollback warning: once the new image has booted, flashing v0.14.0 back reads the 0xA7 block as unknown and resets
  every LCD setting (Level calibration included): note the values before the test. LTO also inlined the weak init
  hooks (clock, tick): check the board boots, both serial ports run at their baud and the LCD clock ticks in time.
- **Round 9 review follow-ups (deferred).** (1) The next release is the first with `robin-firmware.bin.sig`: until it
  is out, `install --release` refuses the Robin image (fails closed); cut it with `tools/build_release.sh`. (2) Boards
  with flash-emulated EEPROM (Nano V3, SKR Mini E3 V1.2, V2 without AT24C32) now keep stores in RAM until the mount
  is idle: a change made while tracking is lost at power-off. Show "not saved yet" (LCD / `:XU`), note it in
  `docs/boards.md`; on the F407 a 128 KB sector erase still blocks the loop ~1-2 s and wears (10k cycles): prefer an
  I2C EEPROM there. Bench: change a setting while tracking, stop, power-cycle. (3) SKR Mini E3 V2 over ST-Link
  connects under reset (NRST wired): untested. (4) A pre-0xA7 block (0xA1-0xA5) is migrated at the first boot with
  the marker cleared first: a power cut in that window loses the LCD settings (only users who skip versions);
  optionally migrate after a few seconds of uptime. (5) LTO may inline AccelStepper's non-volatile `_currentPos` /
  `_speed` into the busy waits (`waitUntilStopped`): consider a compiler barrier in those loops or `-fno-lto` for
  AccelStepper; the robin-size bench test above covers STOP mid-slew. (6) The LCD language value is a slot: swapping
  `OAFE_LCD_LANG1`/`2` swaps the shown language; note it in `docs/configuration.md`. (7) `install.ps1` defaults to
  `~\oafe`, which fails the installer's new ASCII-path check under a profile such as `C:\Users\Özlem`: default to
  `C:\oafe` there.
- **Rename the GitHub repository to `oafe`.** Deferred by the user (2026-11-30). When done: set `OAFE_RELEASE_REPO`
  (`firmware/esp32/include/Configuration_bridge.hpp`) and `HOP_URL` (`app/setup.js`) to the new name in the same release, check
  the Pages URL (Pages does not redirect), update README links and the git remote.
- **Re-enable planes (quota, key, UX).** Switched off 2026-11-30 (`OAFE_PLANES` 0 in `Configuration_bridge.hpp`: no ADS-B
  requests, plane routes 404 "disabled", the page hides the section). Before turning it back on: the adsb.lol daily
  quota and the API-key flow, how the list and the track feel on a phone, then the bench steps of the planes entry below.
- **v0.13.0 bench test (first night).** Nothing of v0.13.0 has run under a sky yet. The order and the steps are in
  `docs/first-night.md`; the per-feature entries below hold the details. Cross-cutting checks for the same night: STOP
  from the phone, `:Q#` and the LCD each ends guiding, a plane track, a solve run and a level run at once (the LCD's
  STOP is seen at the next `:XU#`, within ~1 s); both signed-update paths (below) before the rig goes out; the clock
  (SNTP over a joined hotspot, or the phone) before the first GoTo; free heap and the 5 httpd sockets with the live
  view, a download and a WebSocket open at once. Save `session.txt`, the solve results and the guiding RMS.
- **Optics presets bench test.** After flashing over v0.13.0: Settings > Optics shows the old telescope and lists
  (the 1x Barlow entry gone) and one preset, the eyepiece / Barlow selected before, in use, with the same "/px as
  before (solve log `window ... (solve)` still). Tick 12.5 mm + 3x, switch from the Status chip (confirm, Cancel keeps
  it), then try a switch during an imaging session and during guiding (refused with the message). Remove the eyepiece
  of the preset in use (confirm names the one that takes over). Prime focus mode: one row, presets per Barlow. Reboot:
  presets and the one in use come back. Phone: the matrix at 375 px with 5+ eyepieces and 3 Barlows (scrolls sideways
  only inside the grid), Turkish names in presets.
- **Plate solve and polar alignment bench test.** Real scale against the optics scale (12.5 mm: ~1.43"/px with the
  3.6 mm lens default; **Use measured** once, then the solve log shows `window ... (solve)`), switching to the 8 mm or the
  12.5 mm + 3x preset (Optics chip) before the next solve (`window ... (optics)`, still solves), parity, the vignetting mask radius
  `kSolveMaskPx`, ESP32 solve times (first solve slower, then a few seconds with the stored scale), the `:MAL` sign for
  Correct ALT, Sync and Solve + GoTo again landing on the target. "Too few stars" fields: how often Tycho-2 is too thin.
  Polar: a 60 deg turn, the arcmin error against a drift check, the hints (raise/lower, left/right) against the knobs.
- **robin-config bench test (Motors rows, DEC sensor, `:XSM1#` drop; v0.13.0).** Flash robin_e3 and the bridge together.
  1. Upgrade: power-cycle after flashing; Language, Min alt, Supply, Own WiFi and the level calibration (Settings > Level:
     runs not locked) come back from the old block; Settings > Motors > each motor shows the defaults (RA current 707 mA,
     hold 50 %, Stealth, Invert Off, speed 1200, accel 6000; AZ/ALT 162 mA, 30 %); `:XGR#` still shows 881.2 and RA
     Steps the same; `:XCN#` gives `39#` (35 before the backlash rows).
  2. At defaults nothing changes: motors as quiet and strong as before (no new driver writes at boot).
  3. LCD: Settings > Motors > DEC > Current, click, turn (10 mA per detent), click: `:XCG16#` shows it; the motor's hold
     torque changes by hand. Long press during an edit cancels it. While tracking the rows are locked ("Stop the mount
     first"), and `:XCS16,800#` answers `0#`.
  4. Phone: Settings > Mount > Motors lists 30 rows with units; change DEC Mode to Spread, DEC slews louder and stronger;
     back to Stealth. Invert RA: a `:MXr1000#` goes the other way; invert back. RA Speed 600: a GoTo slews at half speed.
  5. DEC/ALT stall bug (Bugs): try Spread on DEC and ALT, and lower speeds (DEC 600, ALT 1600); note whether the buzz
     stops. Currents can only go down from the configured (rated) values; more current needs the config and a rebuild.
  6. `:XFR#`: every Motors row back to its default and applied once the motors stand still.
  7. Steps: set RA Steps to 881.0 on the phone, `:XGR#` shows 881.0, power-cycle: it stays; set it back to 881.2.
  8. `:XSM1#` drop: open a client (`nc oafe.local 4030`), send `:XSM1#` (tracking stops), close it: tracking comes back
     within a second (the bridge writes `:XSM0#`). With a second client holding `:XSY1#`, closing the first leaves DEC
     moving until the second closes. Start a GoTo from the LCD after `:XSM1#`, then close the client: the GoTo goes on.
  9. DEC sensor absent: `:XLGS#` ends `,0,0.00`; Level page DEC rows locked ("No DEC sensor"); Home + level is Home RA
     then Level ALT as before. With a second GY-521 at 0x69 (AD0 to 3.3 V, docs/wiring.md) on the DEC body: it shows
     within 5 s; `:XLGS#` field 7 is `1`. Home RA, point at the pole by eye, Calibrate DEC (LCD or phone): DEC reads 0.0.
     Move DEC 30 deg by hand, Home DEC: DEC returns to the pole, DEC home is set (the LCD Point shows Dec +90 there).
     Change ALT by a degree: the DEC reading stays (within ~0.2 deg). Then Home + level from RA 15 deg and DEC 30 deg
     off: RA, DEC, then ALT. STOP mid DEC run from the LCD, the phone and `:Q#`: DEC stops at once.
- **Backlash bench test (Motors rows rabl/decbl/azbl/altbl, focus backlash, guide pulses).** Flash robin_e3 and the
  bridge together.
  1. Boot: an old 0xA5 settings block loads with everything kept and all four backlash rows 0; `:XCN#` gives `39#`;
     with backlash 0 every move behaves exactly as before.
  2. Measure DEC: jog North, then MoveSteps South in 10-step taps while watching the live view: count the steps until the
     stars move. Set Settings > Motors > DEC > Backlash to that. Now North 500, South 500 (`:MXd500#`, `:MXd-500#`): the
     stars come back to the same pixel within a few; with 0 they stop short by the backlash.
  3. GoTo a star from each side (East then West of it): it lands on the same pixel both times. STOP in the middle of a
     reversal (tap a jog the other way and STOP at once): `:GD#` stays where it was.
  4. RA: GoTo West of the current position, tracking on arrival: the RA motor turns briefly before tracking starts and
     the star does not drift for the first minute. Same for AZ and ALT with `:MAZ`/`:MAL` both ways (polar alignment).
  5. Guide: calibrate (it reports the DEC backlash in ms), tap **Use as DEC backlash**: `decbl` shows the steps. Guide
     with decMode both directions: the DEC graph settles without the long dead time after each reversal. The
     calibration measures at most 5000 ms (about 38", 20 DEC steps): a reading at that ceiling means more; then the
     guide pulses get at most maxMs per reversal and North/South-only decMode is the better cure.
  - Follow-ups: a longer first South in the calibration (or a dedicated backlash probe) to measure past 5 s; the
    Mount wiring (aim sites, the RA take-up before tracking, the settle) is bench-tested only, the model is host-tested.
  6. Focus: set the focus backlash (Adjust > Focus) to the gearbox slack (step in, then out in single taps until the
     image changes). Autofocus twice from different sides: the same best position within a few half steps. Reboot: the
     setting and the last direction are kept.
- **Autoguide bench test and follow-ups (v0.13.0).**
  1. Point at a star field near the meridian and the equator, tracking on. Camera page > Guide: exposure 2 s, Calibrate.
     Expect 6 pulses in about a minute, then "Calibrated" with RA and DEC near 5 px/s each, an angle, a backlash and
     a `calScale` near the optics scale (about 1.4"/px). `nora`/`nodec`: tracking off or pulses not reaching the Robin (check its log for `[GUIDE]`).
  2. Start guiding from short exposures: the graph stays near 0, RMS a few arcsec at most; STOP on the phone, a GoTo, a
     jog and tracking off each end it (stopped / moved / tracking). Turn tracking off on the LCD: the next correction
     ends it (`notracking`).
  3. Start an imaging session (10-30 s subs), then Start guiding from the session's frames: one correction per frame;
     the session's dx/dy in session.txt stay small; stack sharper than an unguided run.
  4. Note the real px/s and scale, then tune aggressiveness, min move and max pulse.
  - Follow-ups: RA rate changes with cos(dec) between the calibration and the target (calibrate near the target until
    the bridge rescales it from the mount's DEC); a centre crop or a
    smaller window for faster guide-loop frames; dithering between session frames; a "recalibrate" hint when the
    camera is rotated (from plate solving); `/api/guide` in the on-device self-test.
- **robin-level bench test (MPU-6050 on the RA housing, docs/wiring.md).** Flash robin_e3 (a local
  `Configuration_local_robin_e3.hpp` copied from an older example needs `USE_GYRO_LEVEL 1`).
  1. Without the sensor: boot, jog and GoTo as before; Settings > Level shows No sensor, its runs refuse; `:XLGS#` gives
     `0,0.00,0.00,0,0,0#`. Plug it in: it shows within ~5 s.
  2. I²C: the AT24C32 still works (change a setting, power-cycle, it stays) with the MPU on the bus.
  3. Readout: tilt the RA housing by hand; ALT stays put while RA turns (within ~0.3 deg), the RA angle follows.
  4. Calibrate at the home mark with an inclinometer or a phone level app on the polar axis; ALT and RA read the
     typed angle and 0.00.
  5. Home RA from about 20 deg each side: ends at the mark (check by eye), RA home set; first move goes the right way or
     the run flips once.
  6. Level ALT from 2-3 deg off: ends within the tolerance of |latitude|; time per degree (~19 s expected); direction
     right or flipped once. Calibrate once more, then Level ALT again.
  7. Home + level (LCD, phone `:XLR#`), and STOP mid-run from the LCD, the phone and `:Q#` each: stops at once, Stopped.
  8. A GoTo or `:MXr` sent from another client mid-run ends it (Stopped); tracking on refuses a start.
  9. Temperature drift: read ALT at the start and end of a night, note the change.
- **v0.11.0 bench test (Robin flashed; the bridge was only self-tested over USB).**
  - Robin over the bridge: `:XU#`, `:XCN#`/`:XCL`/`:XCS`, `:MS` refusals, the Polar alt row on the LCD Setup screen, the
    Drivers footer, RA moving 15° in 1 h, no skips in Adjust and GoTo (if AZ still skips: `AZ_STEPPER_SPEED` 400 → ~250,
    then spreadCycle on AZ/ALT), motor heat (touch-check DEC after a long session), and `:XGR#` showing 881.2 after the upgrade.
  - Phone pages on iPhone Safari and Android Chrome: every page, GO M31 then SYNC, the hold pad with release and with the
    WiFi dropped mid-hold, the automatic clock, the GPS hop after enabling Pages, catalog spot checks.
  - Focus motor direction and `kFocusInvert`, LCD focus moves over `:XNF`, autofocus on a real star with manual exposure.
  - Live view on phones.
- **Robin motion fixes bench test (manual slews, RX ring).** By reading, `:XSM1#` + `:XSX` never ran an axis before
  (`Mount::loop()` cleared the manual flag on its first idle pass); now `:XSM1#` arms manual mode and a non-zero
  `:XSX`/`:XSY` starts the run (tracking off, RA slew microsteps). Over the bridge (`nc` on `:4030` or the WebSocket):
  `:XSM1#`, `:XSX1.0#`: RA turns. `:Q#`: RA ramps down within ~0.3 s, `:XU#` shows tracking again after it, and
  `:GVP#` answers at once (the LCD STOP instead leaves tracking off, as after a GoTo STOP). Same with `:XSY1.0#`, with
  both axes and `:Qe#` only (RA stops, DEC goes on until `:Qn#`), and `:XSX1.0#` then `:XSX0#` (RA stops dead, tracking
  returns, mode stays armed: `:XSX1.0#` moves again). A speed without `:XSM1#` first does nothing; `:XSM0#` returns at
  once. Open a client, `:XSM1#`, `:XSX1.0#`, `:XSY1.0#`, then close the tab or drop the WiFi: both axes ramp down within
  the 12 s WebSocket timeout and tracking resumes. Burst: with `:GR#` polls running, send 60+ bytes of `:GVP#` at once
  over USART2 (or `printf ':GVP#:GVN#...'` on USB) while the LCD redraws: every reply arrives, none lost.
- **Camera-stack bench and follow-ups.** Bench 2026-11-30 (indoors, lit room): 5-50 s sessions run and stack, frame
  period +0.13 % of the set one; master darks subtract (same scene: 150 -> 1.9 ADU); full-size downloads and the
  full-size colour JPEG work.
  - Under the sky: dark frames (cap on) at 20-50 s, x1 and x4: hot pixels, noise, and whether x1 leaves faint signal
    under 1 ADU (8-bit bus); `stars=` on capped frames must stay 0 (hot clusters must not pass as stars).
  - The level drop after the RAW setup (about half in the first minute, light and dark alike, cause unknown; frames
    are dropped for 60 s now): check the first kept frames against the last ones of a long session.
  - Frames show no scene even with the cap off: check focus, lens and light path.
  - Open the FITS in Siril/DSS. The Bayer order is unconfirmed in the raw (SNR RAW) mode; the colour JPEG assumes BGGR.
  - Full 2592x1944 and 10-bit are not possible with the prebuilt driver (packed 10-bit untested).
  - Downloads run at about 0.35 MB/s on loopback (a 9.8 MB RAW frame in 32 s): measure over WiFi on a phone.
  - A 16-bit RGB FITS of the stack (NAXIS3 = 3) is not written: the CFA stack FITS is full size, Siril debayers it.
- **Phone page left open (v0.12.0).** Try on a real iPhone Safari, Android Chrome and Firefox: keyboard lift, notch
  insets, slider styling. A comma decimal in coordinates is refused by `parseCoord`; the landscape confirm card covers
  the catalog; the tab bar is tappable under the confirm overlay.
- **WiFi auto-join bench test.** Save a phone hotspot, keep the phone off the access point: the bridge joins within
  ~1 min; with the phone on the access point no scans run; both interfaces serve `oafe.local`, the page and :4030.
- **Smaller follow-ups (v0.11.0):**
  - One unexplained USB log stall seen in a self-test run.
- **Bridge bench test (bridge core, needs the ESP32 on the Robin and phones).** First run: join `OAFE-Bridge`, open
  `http://192.168.4.1` and `http://oafe.local` on iPhone Safari and Android Chrome and Firefox; change the password, the
  banner goes; store a hotspot, the bridge joins it within seconds without a reboot (and again after a reboot; Auto: AP only after ~20 s without it); a new AP password restarts the AP and the phone must rejoin. `:GVP#` over the WebSocket and over :4030
  (`nc`) at the same time. Upload a bridge `.bin` from each phone (the page's Update form and `/update`); a JPEG is refused and the old
  image keeps running. Bench-check the WebSocket guards by status: `403` for a foreign Origin, `101` for the bridge's
  own, `503` when a third client connects. Measure the STOP latency (within 20 ms at the bridge) while an upload is
  running (the httpd task serves uploads and WebSocket frames; its 1 s timeouts bound the wait) and while a
  long reply is streaming; the worst-case Robin reply time against the 3 s cap; Android keeping the bridge's WiFi
  without internet.
- **Bridge v0.10.0 bench test.** Every route answers on a phone: `/`, `/update`, `/api/info`, `/api/wifi`, `/api/sd`,
  `/manifest.json`, `/icon-180.png`. Saved hotspots: add three, the bridge joins the first one it sees, move up, remove,
  a 6th is refused, the old single hotspot shows as entry 1 after the upgrade, Own WiFi Off refuses removing the last.
  A locked phone frees its WebSocket slot in ~12 s. Night page: no white areas on iPhone Safari and Android Chrome;
  Add to Home Screen shows the red icon. microSD (needs a card; pins 38-40 unverified): size and free match a PC,
  a new exFAT card shows "unformatted", Format gives FAT32, a card pulled mid-format reports "format failed" and the
  bridge keeps running, STOP stays fast during a format.
- **Bridge signed updates bench test (v0.13.0).** On the bench board still running v0.12.0, upload the signed v0.13.0
  `bridge-firmware.bin` from the Update form (the old page sends only the `.bin`). Then on v0.13.0: Settings > Update
  shows `0.13.0`; with only the access point "No internet" shows and Check is greyed; join a phone hotspot with mobile
  data, Check shows the latest release (Install appears only when it is newer; a later release, or the curl below,
  exercises the download: progress, signature check, restart; serial log `update: vX.Y.Z signed and selected`). Offline form: the `.bin` with a `.sig` from
  another release is refused (`signature`), the `.bin` alone is refused (`nosig`) at once, a JPEG with a valid `.sig`
  is refused (`type`); the bridge keeps running the old image each time. Both good paths must pass before the rig goes
  out (after v0.13.0 they are the only OTA routes): the offline form with the matching `.bin` + `.sig` (the page asks
  to confirm a same-version reinstall, then installs and restarts), and
  `curl -X POST -H "Origin: http://oafe.local" -H "Content-Type: application/json" -d '{"github":"v0.13.0","downgrade":true}' http://oafe.local/api/update`
  then `curl http://oafe.local/api/update` until `done`. Without `downgrade` the same request ends `older`. Start a GoTo (or Go home, a level run, a
  manual slew from the Adjust page) and try to install: `mount busy`; a long GoTo still slewing after 5 s is still
  refused (the Robin's `:XU` state), and with an install already done the restart waits until the mount stops.
  With a phone on the access point the auto-join scans stay off; with none, a scan does not run during a GoTo. A
  refused large upload (e.g. while the mount moves) shows the error on the phone, not a network error. Note the
  internal heap during the HTTPS download (`ST HEALTH` in a self-test build) and how long a download takes.
- **Bridge updates: follow-ups.** Hardware anti-rollback (IDF secure-version eFuse) only if ever wanted: irreversible,
  decide with the user first. A refusal of a big upload after the 64 KB drain can still reset the socket (the page
  now checks `quiet` and the version first; `/update` and other clients do not). TLS heap, the redirect handling and
  the verify time are untested on the device.
- **Supply sense bench test.** Fit the J8 divider (100k from the supply after the fuse, 10k to GND, 1 %), check PA1 stays below 3.3 V at the highest supply, compare the shown `Auto` voltage with a meter on the power bank (15 V) and the wall adapter (20 V) and set `SUPPLY_SENSE_CAL` if it is off by more than ~0.3 V; check Auto switches 15 <-> 20 within a few seconds while idle or tracking but waits during a slew; check `Auto --` without the plug and that an old settings block (v0.5.0) keeps its values after the upgrade.
- **Camera module fit test.** Print the 12.5 mm ring and the module base (PETG), glue the balls and magnets (polarity rule in `hardware/camera-cap/README.md`), check the module sits on the ring without rocking, the three magnets hold it upside down, the ESP32 / ULN / USB-C boards and the motor plug fit their seats, then measure the real eye relief per eyepiece and edit the table.
- **v0.5.0 bench test.** Power-cycle: language, min altitude, beep, supply and Own WiFi come back; blank store / `:XFR` loads defaults with no write-back; `:XNM1,2,-60#`, `:XNI…#`, `:XNNMy iPhone#`, `:XNG#` over USART2 with a USB-UART adapter (page shows Hotspot, No bridge after 5 s); the USB-C serial cable (continuity both plug orientations, 220 ohm, ESP32 5 V current).
- **v0.4.0 bench test.** ALT on the E socket answers at boot (no DRIVER FAULT) and moves in Adjust; AZ and ALT quiet while moving (stealthChop at all speeds); Supply row 12/15/20/24 V. Before wiring the focus ULN2003: meter PC10 (EXP2 7), it may be the SD-card detect line on the board; then check coil order and direction, and that the coils go cold when idle.
- **Slice 2 bench test (needs the LCD on the Ender-3 header).** Stock 12864 LCD on "Ender-3 EXP1"
  (docs/wiring.md), PSU off while plugging in, then:
  1. Boot: status screen appears. If blank or garbled, check the cable key and try a slower U8g2
     SPI bus delay (the ST7920 at 3.3 V logic is the known risk).
  2. Knob: one detent = one step in the right direction (else `ENCODER_INVERT` or counts per detent).
  3. Buzzer beeps on click.
  4. Fast path: click the alert, set date and time, GoTo unlocks.
  5. Jog RA and DEC; let go and it stops within ~0.3 s; click while moving anywhere = STOP.
  6. GoTo a star, confirm, ARRIVED then TRACKING; Sync on target.
  7. Park, PARKING screen, click, STOP works mid-park.
- **Slice 1 bench test (needs PSU).** Board on a 12/24 V PSU, then:
  - Re-probe over SWD with the PSU on: target voltage ≈ 3.3 V; dump flash again, compare SHA-256
    with `backup/robin_e3_factory_full.bin`.
  - Flash: `cd firmware/robin && ../../.venv/Scripts/pio.exe run -e robin_e3 -t upload`. Then re-attach the ST-Link
    over SWD after the first boot (JTAG is remapped off at the top of `setup()`; SWD must still work;
    if not, recover with connect-under-reset).
  - Measure RA/DEC/Z/E EN pins and motor current at boot, before and after driver config. Z and E EN
    must read HIGH (disabled). With a TMC UART wire unplugged, that axis must stay disabled
    (`UART_CONNECTION_TEST_TXRX 1` in the example config), not run on VREF current.
  - **Release build** (the default `robin_e3`; no debug output, LX200 replies on USB):
    - USB serial at 19200 answers `:GVP#` and `:GVN#`; `:SY` sync (21 chars) gets a `1`/`0` reply.
      Blocked while USB transmit is dead (see Debate); the USART2 check below covers it meanwhile.
    - Manual slew moves RA and DEC both ways; `:Q#` stops. Watch for missed or garbled driver
      writes when a slew starts with Serial2 traffic flowing.
    - `:XSR…#` then power-cycle; `:XGR#` returns the new value.
    - Same `:GVP#` over USART2 (PA2/PA3) with a USB-UART adapter at 115200.
  - **Debug build** for store and UART evidence: copy the example config to
    `firmware/robin/Configuration_local_robin_e3.hpp` and add
    `#define DEBUG_LEVEL (DEBUG_INFO|DEBUG_EEPROM|DEBUG_STEPPERS)` (default is `DEBUG_NONE`,
    Configuration_adv.hpp), then build/upload `robin_e3`. The log goes to USB Serial (19200);
    LX200 replies are muted on USB in this build, so run any LX200 check over Serial2
    (USB-UART adapter, 115200).
    - Boot log names the active store: `[EEPROM]: STM32: Using AT24C32 (I2C)` or `flash emulation`.
    - Boot log has `[STEPPERS]: UART connection to RA driver successful.` and the same for DEC
      (Mount.cpp:451). `:XGMS#` is not evidence: it returns compile-time strings. Cross-check that
      the motor holds noticeably softer than at VREF current.
  - Z socket pins (PC14/PC15/PB8) on the real `_0003` board.

- **Bench-test the new controller boards.** SKR Mini E3 V2.0 / V1.2 and Robin Nano V3 build (`tools/build_boards.sh`)
  but never ran on a board. Someone with the board follows `docs/porting-a-board.md` A8 (save the factory flash first)
  and moves the status in `docs/boards.md` and the README to "Under testing", then "Fully supported". Open points to
  watch: SKR V2 native USB needs PA14 (SWCLK) low for its D+ pull-up, so setup() turns SWJ off and ST-Link needs "connect
  under reset"; the TFT header as USART2 PA2/PA3 and the V1.2's PC13 pull-up level are inferred; the
  Robin Nano V3's generic F407 clock runs USB from the HSI (may not enumerate reliably: add an HSE clock setup like
  `RobinClock.cpp` if so); the shared TMC bus on the SKR V2 (addresses 0-3) and the Robin Nano's plug-in modules need
  the Settings > Drivers check; SD-card flashing behind the vendor bootloaders (0x7000 / 0xC000 offsets) is untested.

## Later

- **More boards (docs/boards.md "Planned").** Robin E3D v1.1 (check it runs `robin_e3`), SKR Mini E3 V3.0 (G0B1:
  replace the LCD's DWT delay, add a board json), SKR Pico (RP2040: OAFE LCD, storage and clock ports), a second camera
  board (XIAO ESP32S3 Sense). Each through `docs/porting-a-board.md`.

- **Easy start follow-ups (v0.13.0).**
  - Bench under the sky: the pick's weights (`app/align.js` `rank`) and the level thresholds (RA 1 deg, polar axis
    0.5 deg) are first guesses; Easy start's Solve & Sync (`/api/cam/solve`) needs its first run under the sky.
  - A real two/three-star pointing model (cone, polar error) instead of OAT's single sync offset; the second star only
    checks and re-syncs today. Plate solving makes this cheaper (many solved points).
  - Meridian side: the cost only avoids bodies within 30 min of the meridian; read the firmware's side rule and
    prefer bodies on the side the next target will use.
  - The LCD has no alignment-star offer (the 3 best stars are a phone page feature); add it if the phone is not at hand.
  - The live view on the Easy start page has no exposure or gain controls: set them on the Camera page first (a 1 s
    exposure shows bright stars).
  - SNTP clock: a fresh board keeps UTC offset 0 (LCD shows UTC) until a phone connects while idle and not synced; the bridge could take a
    zone from a setting if that matters. It sets the clock once per bridge boot, so a Robin reset while the bridge
    stays up waits for a phone.
- Runtime config left out of the Motors rows: microstepping (compile-time throughout the step maths: steps/deg storage,
  the RA tracking switch, the driver check), AZ/ALT steps/deg (past the 4-digit `:XCS`), driver slots, limits.
- Telescope: National Geographic (Bresser) 76/700 EQ Newtonian, f/9.2, 1.25" focuser; eyepieces 25,
  12.5, 8 mm; 3x Barlow. Camera plan: OV5640 afocal behind the 12.5 mm (exit pupil 1.4 mm < ~1.5 mm
  module lens opening: full light, ~f/2.6 effective, ~1 deg field in a ~0.9 deg circle, 1.4"/px) or 8 mm
  (f/4.1, 0.57 deg circle); 25 mm wastes ~70 %. 12.5 mm + 3x Barlow for Moon/planets. Needs a 3D-printed
  clamp on the 1.25" eyepiece barrel holding the board centred at eye relief, lens at infinity. Focus
  presets "Eyepiece"/"Camera" on the focus motor.
- Upgrade path if the MPU-6050 is not good enough: Murata SCL3300 inclinometer (SPI, new driver). Azimuth stays manual
  (magnetometers are useless near steel and motors).
- Bridge and phone app slices: `fw-ui-protocol`, `camera-live`, `webui-core` and `focus-esp32` shipped in v0.11.0,
  `camera-stack` in v0.12.0, and plate solving, autoguiding, `planes` (experimental), signed updates and Easy start in
  v0.13.0. The bridge core (HTTP, `/ws`, TCP :4030, arbiter, WiFi, phone updates) shipped in v0.9.0.
- Imaging and catalog follow-ups: a deeper catalog (Gaia DR3 to G ~13, same `stars.bin` layout) if Tycho-2 is too thin
  for the camera's reach; a 16-bit RGB FITS of the stack (NAXIS3 = 3; the CFA stack FITS is written today); a
  white-balance calibration on a white target for the manual stack JPEG gains (grey world is the default); white
  balance for the MJPEG live view (sensor AWB registers, needs the bench); refraction in the polar error; the
  recalibrate hint (above, under Autoguide).
- Star catalog and SD follow-ups (catalog upload, the on-bridge Tycho-2 build and the SD folder check shipped in
  `sd-catalog`): bench the build on the board (time, TLS heap beside the live view, tinfl speed with its window in
  PSRAM, the ROM CRC-32 against the gzip trailer: only logged until confirmed) and the 64 KB piece upload rate; a
  build resumes per source file (a lost link costs at most one 8 MB file; HTTP Range could resume inside one); stacks
  and JPEGs are still written in place (a power loss mid-stack leaves a cut file the folder check cannot tell from a
  good one: temp names plus a rename would let it).
- Pointing model: a real two/three-star model (cone, polar error) instead of OAT's single sync offset (under Easy
  start; plate solving makes it cheaper).
- Sockets: lwIP has 16, all spoken for (httpd 5 + 3, :4030 4, live view 3, one outbound HTTPS): no headroom for another
  listener or client class (`firmware/esp32/CLAUDE.md` "Sockets").
- LCD STOP and `:MS` race: an LCD STOP in the few ms between the bridge's `:XU#` check and its `:MS#` (plane track,
  Solve + GoTo) is overridden by that one GoTo; the next update then ends the track. A GoTo from another client in the
  window between the LCD STOP and the next `:XU#` is not seen either.
- Planes follow-ups (v0.13.0 built the list and the bridge's tracker, experimental, none of it run on the board yet):
  - Bench: TLS fetch on this board (internal heap while the live view streams), a real pass with a hand on STOP; tune
    `kTrackPeriodMs`/`kTrackLeadMs`/`kTrackMaxRateDegS` from it (one GoTo per second makes the RA/DEC ramps restart).
  - Ask the Robin for the RA solution it would pick (a small `:X` query) instead of modelling the flip with home RA =
    LST + 6 h and a 1 h guard; that guard also ends tracks of planes that cross the meridian from the east.
  - A firmware "follow" mode (target + rate, smooth) instead of repeated GoTos; the arrival catch-up after a chain of
    GoTos is a blocking TRK move (~4 s deaf at the 3 min limit).
  - airplanes.live needs registration now (403); register or drop it. adsb.lol plans API keys for feeders.
  - The camera on the plane: live view at short exposure while tracking; the Moon/Sun transit predictor.

## Plans

## Bugs

- Step move during a GoTo started from idle makes the GoTo end idle (accepted in point-adjust).
- DEC and ALT motors buzz from the first step and barely turn (bench 2026-11-28). The fault follows the motor to
  any socket (swap test), and spreadCycle or half speed did not help. 2026-11-29: Settings > Drivers reads OK on all
  four axes (no open coil, short, overtemp or reset), and the ohm check found every coil pair correct (RA 2.9 Ω,
  DEC 6.3 Ω, ALT 42 Ω; AZ read 42 Ω on all pairs = centre trace not cut, since fixed on both 28BYJ-48). Open-load
  flags flicker on healthy axes too at these currents, so the check cannot separate a weak motor. Most likely too
  little current (the fitted-motor currents shipped in v0.11.0, see its bench test in Next). Still to try: run DEC/ALT unloaded; smooth free = torque,
  buzz free = motor or gearbox. Code check: `plans/archive/adjust-per-axis/stall-investigation.md`.


## Debate

- Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s) not checked on the bench.

- USB transmit dead on our board (2026-11-10): USART1 configured and receiving (PC → board works), but
  nothing reaches COM6, even bytes written straight to USART1 DR over SWD; PA9 idles high as AF push-pull.
  Suspect the PA9 → CH340C RXD (pin 3) trace/resistor. Skipped for now: bench LX200 runs over USART2 via the
  ESP32-S3. Continuity check later (PSU and USB off).
- Other boards (ramps, esp32, rp2040) are not compiled locally after the STM32 changes to shared files
  (`f_serial.hpp`, `MeadeParserSet.cpp`, `SiderealClock.cpp`, `Configuration_adv.hpp`); only native tests and
  `robin_e3` run in the gate. Run them once those toolchains are installed, or rely on upstream CI.
- Camera (2026-11-25): wanted as a live viewer and for long exposures, placed at the eyepiece.
  ESP32 OV-series sensors (OV2640/OV5640) are webcam parts: small pixels, noisy, IR-cut filter, JPEG,
  short maximum exposure (exact limit unchecked, depends on the sensor driver), so live view of
  Moon/planets only. Afocal (over the eyepiece) needs a lens focused at infinity and is fiddly;
  prime focus (bare sensor with a 1.25" nosepiece, focus motor does the focusing) is better.
  Options: (a) ESP32-S3 camera board as viewer only, mounted at the camera with a short ribbon and a
  4-wire UART (TX, RX, GND, 5 V) to the Robin; (b) Raspberry Pi Zero 2 W + Pi HQ (IMX477) or
  IMX462 at prime focus for real RAW long exposures, serving images to the PWA over WiFi, with the
  ESP32-S3 kept as the LX200 bridge (~2 W more). Video needs WiFi on Android too (BLE is too slow).
  Decide before the bridge/PWA slices. (Superseded 2026-11-29: no PWA and no HTTPS, the app is plain HTTP from the bridge.)
  2026-11-25: goal is faint objects; user rules out a Raspberry Pi (software upkeep), ESP32 only.
  Images go to the camera board's own SD card, never through the Robin (UART 11-200 KB/s, 48 KB RAM,
  step timer). XIAO ESP32S3 Sense not sold in Turkey: use any ESP32-S3 camera board with 8 MB octal
  PSRAM (N8R8/N16R8), a 24-pin DVP camera socket, a microSD slot and USB-C (e.g. Freenove
  ESP32-S3-WROOM CAM or a generic "ESP32-S3 CAM N16R8"). Next: camera spike on that board + OV5640 (fixed focus): measure the longest
  exposure the esp32-camera driver allows (low XCLK/PCLK, long VTS), RAW noise, and live-stack ~100
  frames on a bright DSO (M42, M13). Also try a UVC low-light camera (IMX291/IMX462) on the S3's USB
  host (full-speed only, may not enumerate). Decide the camera from the measurements.
  Camera features to plan (2026-11-25): three modes switched from the app. (1) Live view: JPEG stream,
  ~15-30 fps at 640x480, slower at higher resolution; at night frame rate = 1/exposure. (2) Focus aid:
  full-resolution crop around a star with a star-width (HFD/FWHM) number, driving the Focus motor
  from the app. (3) Capture: RAW (driver `PIXFORMAT_RAW`, 8-bit over the DVP bus; confirm the Bayer
  order) to the camera's SD card, independent of the phone; the phone live-stacks binned/cropped frames
  (WebGL/WebGPU, star alignment) and fetches missed frames when it wakes (PWAs and iOS native apps are
  suspended in the background). Full RAWs stacked later in Siril. Optional: running stack on the
  camera in PSRAM. Spike also measures: WiFi throughput (~1-2 MB/s expected) and live-view rate over
  HTTPS/WSS with the project CA (an HTTPS page cannot load a plain-HTTP stream).
  Network: everything joins the phone's hotspot. ESP32 is 2.4 GHz only (iPhone: "Maximize
  Compatibility" on); iPhone hotspot switches off with no clients, so bridge and camera auto-reconnect;
  Android Chrome resolves .local poorly, so discovery needs a fallback. Web Bluetooth is dropped (both
  phones over WiFi, one ESP32-S3 CAM does camera and bridge: CLAUDE.md Decisions). Stellarium (mobile or desktop on
  the same hotspot) talks LX200 over TCP to the bridge; the bridge must serialise commands from several
  clients (app + Stellarium), one command in flight.
