# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Next

- **v0.19: Drive update download from GitHub on some networks: logging + one retry shipped, field check pending
  (field 2026-12-03, v0.18.0-beta.1).** On `home-wifi` the release lookup worked (6-17 s handshakes) but the
  signature download (github.com release asset, redirected to release-assets.githubusercontent.com) failed after
  18-23 s with `Failed to open a new connection` -> `net`; memory fine. v0.19 logs every hop (`update: <step> <host>
  status|failed: esp .. mbed .. errno .. after .. ms`, USB console `log`) and retries a failed connection once after
  2 s. The Link's own install goes through the same `open()` and would fail the same way. Field check, on that network
  (or any that failed): Settings > Update > Drive firmware, then `log`: (a) `status 200` on the second try: the retry
  fixed it; (b) both tries fail on the redirect host at ~15000 ms: raise `kGhTimeoutMs` for the redirect hop, or the
  network blocks the host (then only the phone upload works: say so in the error text); (c) errno 0 / esp 0x8001-class
  at once: DNS for that host fails there. Also: a normal home network still updates both parts, and the 2 s pause shows
  in the log only after a real failure. Workaround meanwhile: upload the `.bin` + `.sig` from the phone. Delete the
  item once (a) or the text of (b)/(c) is settled.
- **v0.19 bench test (nothing of v0.19 ran on hardware or on a real phone; host tests, builds and the page on the mock
  only).** Flash the Drive and the Link together unless stated.
  1. Move from idle ends idle (F1). Idle mount, tracking off: `:MXr1000#`, `:MXd-500#`, the LCD Adjust step moves, a phone
     pad hold and release of each direction: all end idle (`:XU#`, LCD IDLE). `nc oafe.local 4030`: `:XSM1#`, `:XSX1.0#`,
     `:XSX0#`, `:XSM0#` stays idle; `:Q#` after a manual slew from idle stays idle. The same with tracking on: each ends
     TRACKING. `:XSM1#` while tracking, then `:MXd10#` or a pad jog: ends tracking. `:XSM1#` while tracking, then LCD
     STOP (and separately `:MT0#`, LCD Park), then `:MXd10#`: ends idle; `:XSM1#`, `:XSX1.0#`, LCD STOP, `:XSX1.0#`,
     `:XSM0#`: stays off. **A lone step move from idle is unexplained** (the code path already ended idle): if it still
     ends tracking on the bench, log the sequence (Link `:XU` polls, the LCD path), the cause is not in `moveStepperBy`.
     Known narrow cases, no change planned: `:MT0#` during a manual run armed from tracking restarts tracking at
     arrival; the `checkRALimit` stop does not clear the record.
  2. Default-password banner (F3). Tap Ignore on one phone: the banner goes on a second phone (push) and stays after a
     Link reboot; set the AP password to `oafe12345` again: the banner returns; Settings > Network keeps its note while
     dismissed; `POST /api/wifi {"ignoreDefault":false}` answers 400.
  3. Own WiFi Auto (F4). Auto tears the access point down at run time for the first time: with a saved hotspot linked
     for ~20 s and the mount at rest, the AP goes, the station link survives `softAPdisconnect` + the mode change, and
     `oafe.local` resolves on the hotspot right after (`MDNS.end()` + restart, ~1 s of re-probing); the phone rejoins
     through the hotspot. Hotspot off: the AP returns ~20 s later; on again: the first scan 10 s after the AP is up, then
     once a minute, with a phone on the AP. A marginal hotspot must not bounce the phone (join, 20 s stable, AP down, link
     lost, 20 s, AP up, 10 s, join): watch the period (>= ~55 s expected; backoff counts only timed-out joins).
     Nothing joins or tears down during motion, a session, a download or an update (a download that starts in the
     middle of a ~10 s try is still cut). **STOP latency from a phone on the Auto fallback AP during a scan** (a scan
     takes ~100 ms per channel, each failed try pulls the AP off-channel up to 10 s; estimate 0.2-1 s from the TCP
     retransmit). On with a phone on the AP: no scans, as before.
  4. Update all (S1). End to end, Drive and Link both behind (v0.19 Link + v0.19 Drive after a test release), Drive only,
     Link only; after the Link update from v0.18 the banner's Update all installs the Drive part. The order is Drive
     download, Link download (staged in the spare slot, not selected), Drive install, Link select + restart:
     force a failure at each step (pull the hotspot during each download, cut the Drive cable during the install) -> the
     Link unchanged and the message says so, the Drive retries from the card; a power cut between stage and select boots
     the old Link; `Update.end()` still works minutes after the last write (after a real Drive install); the page may
     miss "done" (the Link restarts ~1 s after select) and just reconnect. The Drive install waits for `:XNV#` to report
     the new version (`noanswer` otherwise); with the AP on and the hotspot joined, check the Link keeps serving the page.
  5. Set home from solve and the MPU-6050 removal (S2). (a) A board with level rows set and calibrated on v0.18 updated
     to v0.19, from a v0.18 Link and from a v0.19 Link: every setting kept, the diff says "All settings kept", restoring
     an old backup works, no fault with the sensor plugged in. (b) Under the sky: Set home at the marks, Go home, tracking
     on, DEC 15-30 deg off home with N on the pad, fine polar alignment first, Solve, Set home from solve: shifts plausible,
     a GoTo lands better, the RA limit / flip points moved by the RA shift (e.g. `:MXr` to the ring end stops where
     expected). Repeat after idling a few minutes (the drift term), with the DEC on both sides (the wrong side answers the
     hint and moves nothing) and idle (answers "start tracking first"). `Mount::homeFromSolve` re-bases the RA counter while
     the TRK stepper runs (`setHomeAxis(0)` stops and restarts tracking first): watch for a tracking glitch. A v0.18
     Drive does not answer `:XHC` (one ~10 s queue wait per solve, then no button).
  6. Mount bar (S3), iPhone Safari and Android Chrome: every state (MOVING, TRACKING, IDLE, PARKED, FAULT, NO REPLY, NOT
     CONNECTED), the Stop tracking confirm, a quick double tap after STOP starts nothing, the offline STOP latch, landscape
     text, German and French width. Motion the page did not send (LCD, Stellarium, Link moves) reaches the bar with the `:XU`
     poll lag (~1 s, 2 s with the queue busy). **Grey band** (user's iPhone screenshot, Settings > Mount, not connected):
     the page draws nothing there, cause unverified (an empty Mount tab, or the iOS picker with the `--kb` lift, which S7
     removed); the page now has `html { background }` and an empty-state line: check on the iPhone and close it.
  7. Select sheet (S7), real iPhone (Safari) and Android (Chrome, Firefox): open every kind of select (optics chips, language,
     rates, camera size, guiding, settings rows, update channel), the sheet sits above the dock, the on-screen keyboard
     case (`--kb`), VoiceOver/TalkBack read name + value + listbox, Escape / back gesture, a poll that changes the value
     while the sheet is open. Not run on any real browser; the 390/360 px sweep was on the mock only.
  8. Polar, Link side (S4a; the page controls are S5's): the **`:MAZ` sign** (`kMazRightSign`): Correct AZ once, the AZ error
     must shrink, else flip the constant; the **`:MAZ` unit** (AZ-axis arcmin divided by cos lat: if the Drive's AZ
     calibration already counts sky arcmin it overshoots by 1/cos lat, which the loop shows as oscillation or divergence
     at high latitude); `:XU#` returns to Tracking after `:MAL`/`:MAZ` and `:MXr` (the Link fails `stopped` and writes `:Q#`
     if tracking reads off twice); the automatic loop end to end (rounds, convergence, `diverging`, STOP from the phone and
     from the LCD mid-round); the AZ skip note (`AZ_STEPPER_SPEED`, v0.11.0 bench). **LCD STOP during Correct ALT/AZ or the
     polar RA turn started from idle is missed** (`:XU#` reads idle either way; the loop and the guide nudge need tracking
     and see it): confirm, then the STOP counter below.
  9. Drift correction (S4a), over a night, `polarFix` on: the 5 min / 20 frame window and thresholds, the nudge sign, the
     re-centring (~12 frames of 2 s after a 2' nudge at 1.4"/px, longer with session frames), the session.txt line, no
     smeared light frame, `diverging` after a wrong sign; that `:Mgn` moves toward celestial north on both pier sides (the
     drift sign assumes it); the Drive's `:XGL#` LST matches the phone's LST and the mount's RA is right (synced or
     homed), else the nudge splits wrongly.
  10. Optional (S8): NVS persistence of an untick: tick 12.5 mm + 3x, untick every eyepiece-alone preset, reboot: they
     stay gone (`hw/Optics.cpp` `save()` failures are silent).
  11. Align tab and the polar controls (S5), iPhone Safari and Android Chrome/Firefox, with a real Link: the five cards open
     one at a time (`<details name>`, the `toggle` fallback on an older browser), Easy start's live view stops when its card
     closes, another opens or a solve/polar job holds the camera, and comes back after it; Correct AZ, Automatic (round k of n,
     Cancel, `diverging`), the polarFix toggle and its drift line; **Start guiding under a running session guides from the
     session's frames** (no `busy`, one correction per frame) and with no session from Guide from; Home > Refine by solving;
     the Files link on Camera and Settings > SD card. German tab label "Abgleich": ask a native speaker (it clips less
     than "Ausrichten" at 360 px, but may not be the word). es/fr/tr at 360 and 390 px were not re-audited after the last
     layout fixes (`SHOT_AUDIT=1 tools/wiki_shots/shoot.py`, all five languages); iOS large text.
  12. Create dark frames (S6), real card and camera: the default 12 pairs back to back (about 88 min estimated: compare
     `session.txt` with the constants of `darkPairSeconds`: init 5 s, write 3 s/frame, stack 60 s; the 60 s settle is real),
     one "Lens cap on?" confirm with the GB shown matching the RAW folders on the card (frames x pairs x 9.8 MB), Cancel in each
     state (exposing, stacking, between pairs, during the busy retry) keeping the finished masters and stacking no partial
     one, the card-space refusal visible on the page, memory between pairs (RAW deinit/init 12 times; `log` `heap` line before
     pair 1, the run task's 4 KB stack high-water mark), **a second run right after the first** (the PSRAM-stack run task is
     suspended at its end and deleted by the next start: no crash, no 503 `lowmem`), a capture tapped between pairs (busy
     retry), the phone locked during the run, a mount STOP not stopping it. A light start with no master dark: the box keeps
     [Make now][Later][Skip] across the 1 s poll (a fix of the final review, only checked on the mock), at 360 px; Now ->
     cap off -> session starts; Later -> prompt after a complete session; Escape or STOP starts nothing.
  13. Open points of the final review (no change made, decide on the bench). (a) A phone/Link `:Q#` during a move begun
     while tracking returns to tracking after the ramp-down and a blocking catch-up (upstream behaviour, `onStopAll`; the LCD
     STOP leaves tracking off): a 60 s GoTo gives ~15' and ~1.4 s deaf; the wiki now says so. Consider changing `onStopAll`
     (clear `_compensateForTrackerOff`, set `_suppressTrackingOnArrival` while an axis runs, as `Mount::stopAll()`); no host
     test covers `:Q#` mid-slew. (b) `:Q#` does not clear the manual-slew record when no axis runs (`_manual.resumed()` is only
     in the LCD `stopAll()`): a client arms `:XSM1#` from tracking, sends `:Q#`, disconnects: `:XSM0#` restarts tracking after
     the user's STOP; the fix is `_manual.resumed()` in `onStopAll`. (c) The bar's STOP during a Link focuser move while
     tracking sends `:Q#` and ends tracking (no confirm); documented; a focus-only stop (`:FQ#`) would not. (d) Update all holds
     the Update library's 4 KB internal buffer from the Link stage through the whole Drive install, beside `oafe_rfw`'s 12 KB
     stack: read `heap tasks up` and the heap lines of a real Update all. (e) Add a reply-shape test for `:XGL#` (no `XG` row:
     it is framed as text by the rule for unknown `:X` commands; `:XGT#` the same). (f) F4 `idle` now also covers the Link's own
     update, an upload and a catalog build: bench an AP-side Link upload under Auto with the hotspot linked (the AP must stay).
     (g) The banner's Update all asks in the page's box: with the mount moving, a STOP on the bar closes it in one tap.
- **v0.18 bench: memory.** Confirm the RAW DMA block with the heap lines (`log` after two sessions back to back; `heap session start` DMA largest vs `heap session RAW and buffers`); `esp_camera_set_psram_mode` for the RAW run if it is the limit. If the DMA largest in `heap live view back after the session` / `heap stack end` shows the live-view re-init splitting the RAW block, free the session's card buffer before the live view comes back (the stack then takes its own).
- **Phone connections.** Run the page-entry loads one after another or close idle HTTP keep-alive sessions on the Link (bench: handshakes, TIME_WAIT pcbs). Bench: push rate, STOP latency while guiding with the Camera page open, Safari/Firefox binary frames and MJPEG close.
- **v0.18 fixes bench test.** (1) A Robin E3 on flash emulation (no AT24C32 answering): v0.17 with changed settings, then v0.18 over the air: settings kept (log "settings moved from the old flash page"), not moved again, a factory reset not undone; note which store the board logs at boot. (2) Flash-emulated board: change a setting while tracking: LCD NOT SAVED YET and the phone banner, gone once the mount stops. (3) `:MXr` past the RA ring end answers `0` and does not move, a step back inside moves; LCD Adjust RA at the limit does nothing; a mid-range polar turn still works. (4) No splash after a watchdog reset (nor after a long press on REBOOTED); splash after power-on, the reset button and an update. (5) An allocation failure in an update session still reports `tlsmem` (per-task count).
- **Files page bench check.** Delete speed of 999-frame sessions, list speed of a big DCIM, STOP latency during downloads/deletes, iOS/Android download behaviour, FITS preview of a full frame on a phone; selftest coverage of /api/files and /api/sessions; refuse a re-stack while its session is being deleted.
- **UI audit follow-ups.** iOS large text not rendered yet (the audit runs `SHOT_AUDIT=1 tools/wiki_shots/shoot.py`).
- **Camera calibration (with the user, before the bench tests).** Camera rotated 90 deg in the module: set the
  orientation (rotate/flip) for live view, stacks and FITS. White balance: store measured R/B gains (`wbR`/`wbB`) from a
  grey/white target and check the grey-world fallback; live-view white balance (sensor registers). Black level and a
  hot/defect pixel map from cap-on darks; bias and dark library per gain/exposure (cap on, user present); flat field
  (evenly lit target); gain check (lower gain + longer exposure for noise). Finish with a test stack, sent full size.
- **Camera module fit test.** Print the 12.5 mm ring and the module base (PETG), glue the balls and magnets (polarity rule in `hardware/camera-cap/README.md`), check the module sits on the ring without rocking, the three magnets hold it upside down, the ESP32 / ULN / USB-C boards and the motor plug fit their seats, then measure the real eye relief per eyepiece and edit the table.
- **OAFE loader bench test (Robin E3).** Nothing of the loader has run on hardware. (1) Board on its supply, ST-Link:
  write `robin-robin_e3-full.bin` at `0x08000000`; the Drive boots as before (about 0.3 s later), settings intact,
  `:XNV#` says `...,3001,O,1` for a release build. (2) Link on: Settings > Update > Drive firmware shows the version;
  install a newer signed release from the card and from GitHub: backup file written, the arbiter refuses clients,
  progress to 100 %, the Drive restarts, the diff list is right; time the COMMIT (the Ed25519 check on the 72 MHz M3:
  the Link waits 10 s). (3) Pull the Drive's power during WRITE: the LCD stays dark/frozen, the Link's next "Install
  from the card" (power the Drive first) finishes it. (4) Power-cycle with the Link offering an update (HELLO within
  300 ms). (5) A custom build (`pio run -e robin_e3 -t upload`) boots behind the loader and the page says custom.
  (6) An unsigned image uploaded with a forged `.sig` is refused by the Link; a session driven by hand with a wrong
  signature leaves the Drive in its loader (BadSig). (7) HSE start on a cold board, the HSI fallback with the crystal
  shorted out. (8) `RCC->CSR`: no "rebooted" warning after an update, still one after a watchdog reset.
- **Round 10 setup bench test (setup rows, five languages, channels, console; nothing of it ran on hardware).** Flash
  robin_e3 and the Link over boards with saved settings: every old row survives, the new rows show the build's
  defaults (Settings > Motors > RA/DEC limits, Settings > System); the boot splash says Custom build; Settings >
  Language offers five languages and Deutsch/Espanol/Francais render. Change an RA limit, power-cycle: kept; a GoTo
  past the new limit flips as expected; DEC limit rows follow `:XSDLU#`. Start track On: tracks after a power-up.
  Knob invert flips the knob. Phone: Update channel Beta then Stable (the "newer beta" note and Install (older)); a
  custom Link shows the disabled boxes and refuses `/update`. Restore a backup (a row out of range is listed). USB
  console per the wiki's Advanced Usage page (Mini-360 disconnected first): `status`, `update check`, `log`, and check
  opening the port with `tools/oafe_console.py` does not reset the ESP32 (a terminal that toggles DTR/RTS may).
- **robin-size bench test (LTO, LCD languages, settings block 0xA7).** Flash the new robin_e3 over a board that runs
  v0.14.0 with changed settings (a Motors current, a backlash, Language Turkish): every value
  survives the first boot (the 0xA6 block is rewritten once as 0xA7: `:XCL` rows and the
  LCD agree); power-cycle twice more. LTO: tracking for 10 min (RA steps steady, no stalls), slews on all four axes
  with STOP mid-slew, the knob (all EXTI lines), the buzzer (TIM4), TMC UART reads on every driver (Settings >
  Drivers check: SoftwareSerial on TIM7), USB and Link serial both answering under load, the AT24C32
  on I2C. Languages: switch EN <-> TR on the LCD; then build once with `OAFE_LCD_LANG1 fr` / `OAFE_LCD_LANG2 de` and
  once with `OAFE_LCD_LANG2 none`, look at every screen (accents drawn, nothing cut off, no Language row with one).
  Optional, size: `-Os` + LTO would bring robin_e3 to ~139 KB; only with the tracking and slew checks above.
  Rollback warning: once the new image has booted, flashing v0.14.0 back reads the 0xA7 block as unknown and resets
  every LCD setting: note the values before the test. LTO also inlined the weak init
  hooks (clock, tick): check the board boots, both serial ports run at their baud and the LCD clock ticks in time.
- **v0.13.0 bench test (first night).** Nothing of v0.13.0 has run under a sky yet. The order and the steps are in
  `docs/first-night.md`; the per-feature entries below hold the details. Cross-cutting checks for the same night: STOP
  from the phone, `:Q#` and the LCD each ends guiding, a plane track and a solve run at once (the LCD's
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
- **robin-config bench test (Motors rows, `:XSM1#` drop; v0.13.0).** Flash robin_e3 and the Link together.
  1. Upgrade: power-cycle after flashing; Language, Min alt, Supply and Own WiFi
     come back from the old block; Settings > Motors > each motor shows the defaults (RA current 707 mA,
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
  8. `:XSM1#` drop: open a client (`nc oafe.local 4030`), with tracking on send `:XSM1#` (tracking stops), close it:
     tracking comes back within a second (the Link writes `:XSM0#`); with tracking off before `:XSM1#` it stays off
     (v0.19). With a second client holding `:XSY1#`, closing the first leaves DEC
     moving until the second closes. Start a GoTo from the LCD after `:XSM1#`, then close the client: the GoTo goes on.
- **Backlash bench test (Motors rows rabl/decbl/azbl/altbl, focus backlash, guide pulses).** Flash robin_e3 and the
  Link together.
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
     a `calScale` near the optics scale (about 1.4"/px). `nora`/`nodec`: tracking off or pulses not reaching the Drive (check its log for `[GUIDE]`).
  2. Start guiding from short exposures: the graph stays near 0, RMS a few arcsec at most; STOP on the phone, a GoTo, a
     jog and tracking off each end it (stopped / moved / tracking). Turn tracking off on the LCD: the next correction
     ends it (`notracking`).
  3. Start an imaging session (10-30 s subs), then Start guiding from the session's frames: one correction per frame;
     the session's dx/dy in session.txt stay small; stack sharper than an unguided run.
  4. Note the real px/s and scale, then tune aggressiveness, min move and max pulse.
  - Follow-ups: RA rate changes with cos(dec) between the calibration and the target (calibrate near the target until
    the Link rescales it from the mount's DEC); a centre crop or a
    smaller window for faster guide-loop frames; dithering between session frames; a "recalibrate" hint when the
    camera is rotated (from plate solving); `/api/guide` in the on-device self-test.
- **v0.11.0 bench test (Drive flashed; the Link was only self-tested over USB).**
  - Drive over the Link: `:XU#`, `:XCN#`/`:XCL`/`:XCS`, `:MS` refusals, the Polar alt row on the LCD Setup screen, the
    Drivers footer, RA moving 15° in 1 h, no skips in Adjust and GoTo (if AZ still skips: `AZ_STEPPER_SPEED` 400 → ~250,
    then spreadCycle on AZ/ALT), motor heat (touch-check DEC after a long session), and `:XGR#` showing 881.2 after the upgrade.
  - Phone pages on iPhone Safari and Android Chrome: every page, GO M31 then SYNC, the hold pad with release and with the
    WiFi dropped mid-hold, the automatic clock, the GPS hop after enabling Pages, catalog spot checks.
  - Focus motor direction and `kFocusInvert`, LCD focus moves over `:XNF`, autofocus on a real star with manual exposure.
  - Live view on phones.
- **Drive motion fixes bench test (manual slews, RX ring).** By reading, `:XSM1#` + `:XSX` never ran an axis before
  (`Mount::loop()` cleared the manual flag on its first idle pass); now `:XSM1#` arms manual mode and a non-zero
  `:XSX`/`:XSY` starts the run (tracking off, RA slew microsteps). Over the Link (`nc` on `:4030` or the WebSocket):
  `:XSM1#`, `:XSX1.0#`: RA turns. `:Q#`: RA ramps down within ~0.3 s, `:XU#` shows tracking again after it (only when tracking was on before
  `:XSM1#`; from idle it stays idle, v0.19), and
  `:GVP#` answers at once (the LCD STOP instead leaves tracking off, as after a GoTo STOP). Same with `:XSY1.0#`, with
  both axes and `:Qe#` only (RA stops, DEC goes on until `:Qn#`), and `:XSX1.0#` then `:XSX0#` (RA stops dead, tracking
  returns, mode stays armed: `:XSX1.0#` moves again). A speed without `:XSM1#` first does nothing; `:XSM0#` returns at
  once (tracking restarts only if it was on). Open a client, `:XSM1#`, `:XSX1.0#`, `:XSY1.0#`, then close the tab or drop the WiFi: both axes ramp down within
  the 12 s WebSocket timeout and tracking resumes (only if it was on). Burst: with `:GR#` polls running, send 60+ bytes of `:GVP#` at once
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
- **WiFi auto-join bench test.** Save a phone hotspot, keep the phone off the access point: the Link joins within
  ~1 min; with the phone on the access point no scans run; both interfaces serve `oafe.local`, the page and :4030.
- **Link bench test (Link core, needs the ESP32 on the Drive and phones).** First run: join `OAFE-Link`, open
  `http://192.168.4.1` and `http://oafe.local` on iPhone Safari and Android Chrome and Firefox; change the password, the
  banner goes; store a hotspot, the Link joins it within seconds without a reboot (and again after a reboot; Auto: AP only after ~20 s without it); a new AP password restarts the AP and the phone must rejoin. `:GVP#` over the WebSocket and over :4030
  (`nc`) at the same time. Upload a Link `.bin` from each phone (the page's Update form and `/update`); a JPEG is refused and the old
  image keeps running. Bench-check the WebSocket guards by status: `403` for a foreign Origin, `101` for the Link's
  own, `503` when a third client connects. Measure the STOP latency (within 20 ms at the Link) while an upload is
  running (the httpd task serves uploads and WebSocket frames; its 1 s timeouts bound the wait) and while a
  long reply is streaming; the worst-case Drive reply time against the 3 s cap; Android keeping the Link's WiFi
  without internet.
- **Link v0.10.0 bench test.** Every route answers on a phone: `/`, `/update`, `/api/info`, `/api/wifi`, `/api/sd`,
  `/manifest.json`, `/icon-180.png`. Saved hotspots: add three, the Link joins the first one it sees, move up, remove,
  a 6th is refused, the old single hotspot shows as entry 1 after the upgrade, Own WiFi Off refuses removing the last.
  A locked phone frees its WebSocket slot in ~12 s. Night page: no white areas on iPhone Safari and Android Chrome;
  Add to Home Screen shows the red icon. microSD (needs a card; pins 38-40 unverified): size and free match a PC,
  a new exFAT card shows "unformatted", Format gives FAT32, a card pulled mid-format reports "format failed" and the
  Link keeps running, STOP stays fast during a format.
- **Link signed updates bench test (v0.13.0).** On the bench board still running v0.12.0, upload the signed v0.13.0
  `bridge-firmware.bin` from the Update form (the old page sends only the `.bin`). Then on v0.13.0: Settings > Update
  shows `0.13.0`; with only the access point "No internet" shows and Check is greyed; join a phone hotspot with mobile
  data, Check shows the latest release (Install appears only when it is newer; a later release, or the curl below,
  exercises the download: progress, signature check, restart; serial log `update: vX.Y.Z signed and selected`). Offline form: the `.bin` with a `.sig` from
  another release is refused (`signature`), the `.bin` alone is refused (`nosig`) at once, a JPEG with a valid `.sig`
  is refused (`type`); the Link keeps running the old image each time. Both good paths must pass before the rig goes
  out (after v0.13.0 they are the only OTA routes): the offline form with the matching `.bin` + `.sig` (the page asks
  to confirm a same-version reinstall, then installs and restarts), and
  `curl -X POST -H "Origin: http://oafe.local" -H "Content-Type: application/json" -d '{"github":"v0.13.0","downgrade":true}' http://oafe.local/api/update`
  then `curl http://oafe.local/api/update` until `done`. Without `downgrade` the same request ends `older`. Start a GoTo (or Go home, a
  manual slew from the Adjust page) and try to install: `mount busy`; a long GoTo still slewing after 5 s is still
  refused (the Drive's `:XU` state), and with an install already done the restart waits until the mount stops.
  With a phone on the access point the auto-join scans stay off; with none, a scan does not run during a GoTo. A
  refused large upload (e.g. while the mount moves) shows the error on the phone, not a network error. Note the
  internal heap during the HTTPS download (`ST HEALTH` in a self-test build) and how long a download takes.
- **Supply sense bench test.** Fit the J8 divider (100k from the supply after the fuse, 10k to GND, 1 %), check PA1 stays below 3.3 V at the highest supply, compare the shown `Auto` voltage with a meter on the power bank (15 V) and the wall adapter (20 V) and set `SUPPLY_SENSE_CAL` if it is off by more than ~0.3 V; check Auto switches 15 <-> 20 within a few seconds while idle or tracking but waits during a slew; check `Auto --` without the plug and that an old settings block (v0.5.0) keeps its values after the upgrade.
- **v0.5.0 bench test.** Power-cycle: language, min altitude, beep, supply and Own WiFi come back; blank store / `:XFR` loads defaults with no write-back; `:XNM1,2,-60#`, `:XNI…#`, `:XNNMy iPhone#`, `:XNG#` over USART2 with a USB-UART adapter (page shows Hotspot, No Link after 5 s); the USB-C serial cable (continuity both plug orientations, 220 ohm, ESP32 5 V current).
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
  - Flash: `cd firmware/drive && ../../.venv/Scripts/pio.exe run -e robin_e3 -t upload`. Then re-attach the ST-Link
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
    `firmware/drive/Configuration_local_robin_e3.hpp` and add
    `#define DEBUG_LEVEL (DEBUG_INFO|DEBUG_EEPROM|DEBUG_STEPPERS)` (default is `DEBUG_NONE`,
    Configuration_adv.hpp), then build/upload `robin_e3`. The log goes to USB Serial (19200);
    LX200 replies are muted on USB in this build, so run any LX200 check over Serial2
    (USB-UART adapter, 115200).
    - Boot log names the active store: `[EEPROM]: STM32: Using AT24C32 (I2C)` or `flash emulation`.
    - Boot log has `[STEPPERS]: UART connection to RA driver successful.` and the same for DEC
      (Mount.cpp:451). `:XGMS#` is not evidence: it returns compile-time strings. Cross-check that
      the motor holds noticeably softer than at VREF current.
  - Z socket pins (PC14/PC15/PB8) on the real `_0003` board.
- **Release pipeline (round 10).** (3) GitHub Pages is not enabled (Settings > Pages > Source: GitHub Actions). (4) The leak scan's path and e-mail patterns could hit by chance in compressed data (the gzipped app): an exact `ALLOW` entry, never a broad one.
- **Round 9 review follow-ups (deferred).** (3) SKR Mini E3 V2 over ST-Link connects under reset (NRST wired): untested. (4) A pre-0xA7 block (0xA1-0xA5) is migrated at the first boot with the marker cleared first: a power cut in that window loses the LCD settings (only users who skip versions); optionally migrate after a few seconds of uptime.
- **Phone page left open (v0.12.0).** Try on a real iPhone Safari, Android Chrome and Firefox: keyboard lift, notch insets, slider styling, the landscape Point layout (card beside the list, uses `:has`), the inert tab bar under the confirm box, the "?" inside buttons (`:has`; older browsers keep it beside the button).
- **Smaller follow-ups (v0.11.0):**
  - One unexplained USB log stall seen in a self-test run.
- **Round 10 follow-ups.** (1) The polar RA turn reads the Drive's `raphys` (`:XCL42#`), but the plane track still uses the compile-time `OAFE_RA_LIMIT_LEFT_H`/`RIGHT_H` mirrors (planes are off): read `raliml`/`ralimr` before re-enabling planes. (2) The installer could back up and restore the Drive's settings over USB (`:XCL`/`:XCS` on USART1). (3) The Drive LCD has no Update channel row (phone only).
- **Link updates: follow-ups.** Hardware anti-rollback (IDF secure-version eFuse) only if ever wanted: irreversible,
  decide with the user first. A refusal of a big upload after the 64 KB drain can still reset the socket (the page
  now checks `quiet` and the version first; `/update` and other clients do not). TLS heap, the redirect handling and
  the verify time are untested on the device.

## Later

- **v0.19 follow-ups.**
  - Drive: a STOP counter field in `:XU#` so the Link sees every LCD STOP (today only a tracking mount shows it: Correct
    ALT/AZ and the plain polar RA turn from idle miss it). Drive <-> Link parity: both sides in one change.
  - Update downloads: if the log shows read-phase `net` failures, restart a Drive download whose read broke mid-way from the
    start (reset its `BufSink`); the Link image and catalog downloads would need their own restart (`Writer` / `Update` slot).
    Worst case per failed step is now about a minute (two passes + 2 s).
  - Own WiFi Auto: hysteresis for a marginal hotspot if the bench shows bouncing; abort a running scan or try when a
    download/session starts (today `idle` gates only the start, a cut is bounded by the ~10 s try); a STOP from a phone on the
    fallback AP can wait up to `kScanChanMs` in a scan.
  - Update all: the failure rules of `allJob` (order of calls on TLS, `Update`, the SD task, the loader session) have no host
    test (no seam); after a failed install that leaves the Drive in its loader Update all refuses `norobin`, the retry is the
    Drive box's "Install from the card"; a custom or loader-less Drive older than the Link keeps the banner although Update
    all refuses it (the reason is shown); the `older` text reads "not newer than this Link" also when the Drive is the part
    ahead; the banner's check refused (`busy`) leaves `#allMsg` empty (optional fallback); a corrupt-but-signed Link image
    would only surface as `end` after the Drive was updated (not possible with a correct signature).
  - Set home from solve: the RA home estimate carries cone error and polar misalignment / sin(pole distance), about 3x the polar
    error at 20 deg: consider a two-point fit if the sky test shows scatter. Southern sites are refused (upstream's `currentRA`
    +12 h rule and its GoTo flip disagree there; look at it when a southern user appears). Retired settings rows stay listed in
    `:XCL` (ids reserved, never reused) so a v0.18 Link's diff stays quiet; drop them from the list in a later release.
  - Mount bar: `:XU#` has no guiding-pulse state (the bar cannot say "Guiding pulse"); parking, parked and fault (4/6/7) do not
    occur on the Robin E3 (Unpark sends `:hU#`, a no-op there).
  - Polar loop and drift: "per night" is per Link boot (a reboot resets the 20' budget); the divergence check looks only at the
    first window after a nudge, and only when it is significant; the drift fit takes one window's drift along one direction (minimum
    norm), not a two-axis fit across hour angles; session frames offset by the re-centring pulses may smear.
  - Select sheet: browser Back / Android back gesture does not close it (no history entry); no typeahead; a disabled trigger
    (language load) loses keyboard focus; no JS test runner in the repo for it.
  - Optics (S8, only if it comes up again): unticking the preset in use falls to another eyepiece-alone preset, so three such presets
    mean three confirms in a row; prefer an eyepiece + Barlow preset as the fallback or hint at it. `tools/wiki_shots/serve.py`
    does not model POST /api/optics.
  - Tooling: `.venv/Scripts/pio.exe` fails in this checkout and every worktree ("uv trampoline failed to canonicalize script path";
    `python.exe -m platformio` works): reinstall the venv shim. The native tests need MinGW on PATH (a first run errored without it).
  - Align/Camera page: Easy start's Solve & Sync still uses a fixed 2 s at gain 8, not the Align > Advanced exposure and gain;
    `gdExpBad` and `gdNoCal` do not say the fields are under Advanced; the autofocus curve's "?" still sits on its own line;
    **Use measured** lives only in the usually closed Align > Advanced card, so the offer after a solve is easy to miss (a
    one-line hint on the Solve card); `cam.js` starts the live view when the user opens Camera while an Automatic loop exposes
    (no gate there, as before the Align tab).
  - Dark frames: a dark run leaves ~1.2 GB of RAW (`OAFE/RAW/S...DARK...`, 120 x 9.8 MB): offer deleting a pair's RAW folder once
    its master exists (never for a stopped or failed pair); no "Stack again" button on the page (only `POST /api/cam/stack`), so a
    light session made before its dark stays without it ("Later" says so); the Later prompt fires only while the Camera page is
    open and is dropped when a different session ends first; `chk` is one global slot, so two clients checking at once can read
    each other's answer, and a check already in flight starts the light session without the box; darks carry no DATE-OBS
    (numbered ids, no phone time); `session::active()` (not `busy()`) is false between pairs, so camera settings can change there.
- **Easy start follow-ups (v0.13.0).**
  - Bench under the sky: the pick's weights (`app/align.js` `rank`) are a first guess; Easy start's Solve & Sync (`/api/cam/solve`) needs its first run under the sky.
  - A real two/three-star pointing model (cone, polar error) instead of OAT's single sync offset; the second star only
    checks and re-syncs today. Plate solving makes this cheaper (many solved points).
  - Meridian side: the cost only avoids bodies within 30 min of the meridian; read the firmware's side rule and
    prefer bodies on the side the next target will use.
  - The LCD has no alignment-star offer (the 3 best stars are a phone page feature); add it if the phone is not at hand.
  - The live view on the Easy start page has no exposure or gain controls: set them on the Camera page first (a 1 s
    exposure shows bright stars).
  - SNTP clock: a fresh board keeps UTC offset 0 (LCD shows UTC) until a phone connects while idle and not synced; the Link could take a
    zone from a setting if that matters. It sets the clock once per Link boot, so a Drive reset while the Link
    stays up waits for a phone.
- Runtime config left out of the Motors rows: microstepping (compile-time throughout the step maths: steps/deg storage,
  the RA tracking switch, the driver check), AZ/ALT steps/deg (past the 4-digit `:XCS`), driver slots, limits.
- Telescope: National Geographic (Bresser) 76/700 EQ Newtonian, f/9.2, 1.25" focuser; eyepieces 25,
  12.5, 8 mm; 3x Barlow. Camera plan: OV5640 afocal behind the 12.5 mm (exit pupil 1.4 mm < ~1.5 mm
  module lens opening: full light, ~f/2.6 effective, ~1 deg field in a ~0.9 deg circle, 1.4"/px) or 8 mm
  (f/4.1, 0.57 deg circle); 25 mm wastes ~70 %. 12.5 mm + 3x Barlow for Moon/planets. Needs a 3D-printed
  clamp on the 1.25" eyepiece barrel holding the board centred at eye relief, lens at infinity. Focus
  presets "Eyepiece"/"Camera" on the focus motor.
- Link and phone app slices: `fw-ui-protocol`, `camera-live`, `webui-core` and `focus-esp32` shipped in v0.11.0,
  `camera-stack` in v0.12.0, and plate solving, autoguiding, `planes` (experimental), signed updates and Easy start in
  v0.13.0. The Link core (HTTP, `/ws`, TCP :4030, arbiter, WiFi, phone updates) shipped in v0.9.0.
- Imaging and catalog follow-ups: a deeper catalog (Gaia DR3 to G ~13, same `stars.bin` layout) if Tycho-2 is too thin
  for the camera's reach; a 16-bit RGB FITS of the stack (NAXIS3 = 3; the CFA stack FITS is written today); a
  white-balance calibration on a white target for the manual stack JPEG gains (grey world is the default); white
  balance for the MJPEG live view (sensor AWB registers, needs the bench); refraction in the polar error; the
  recalibrate hint (above, under Autoguide).
- Star catalog and SD follow-ups (catalog upload, the on-Link Tycho-2 build and the SD folder check shipped in
  `sd-catalog`): bench the build on the board (time, TLS heap beside the live view, tinfl speed with its window in
  PSRAM, the ROM CRC-32 against the gzip trailer: only logged until confirmed) and the 64 KB piece upload rate; a
  build resumes per source file (a lost link costs at most one 8 MB file; HTTP Range could resume inside one); stacks
  and JPEGs are still written in place (a power loss mid-stack leaves a cut file the folder check cannot tell from a
  good one: temp names plus a rename would let it).
- Pointing model: a real two/three-star model (cone, polar error) instead of OAT's single sync offset (under Easy
  start; plate solving makes it cheaper).
- Sockets: lwIP has 16, all spoken for (httpd 5 + 3, :4030 4, live view 3, one outbound HTTPS): no headroom for another
  listener or client class (`firmware/link/CLAUDE.md` "Sockets").
- LCD STOP and `:MS` race: an LCD STOP in the few ms between the Link's `:XU#` check and its `:MS#` (plane track,
  Solve + GoTo) is overridden by that one GoTo; the next update then ends the track. A GoTo from another client in the
  window between the LCD STOP and the next `:XU#` is not seen either.
- Planes follow-ups (v0.13.0 built the list and the Link's tracker, experimental, none of it run on the board yet):
  - Bench: TLS fetch on this board (internal heap while the live view streams), a real pass with a hand on STOP; tune
    `kTrackPeriodMs`/`kTrackLeadMs`/`kTrackMaxRateDegS` from it (one GoTo per second makes the RA/DEC ramps restart).
  - Ask the Drive for the RA solution it would pick (a small `:X` query) instead of modelling the flip with home RA =
    LST + 6 h and a 1 h guard; that guard also ends tracks of planes that cross the meridian from the east.
  - A firmware "follow" mode (target + rate, smooth) instead of repeated GoTos; the arrival catch-up after a chain of
    GoTos is a blocking TRK move (~4 s deaf at the 3 min limit).
  - airplanes.live needs registration now (403); register or drop it. adsb.lol plans API keys for feeders.
  - The camera on the plane: live view at short exposure while tracking; the Moon/Sun transit predictor.

## Plans

## Bugs

- User report 2026-12-01 (5), TLS out of internal RAM (`mbedtls_ssl_setup returned -0x7F00`, every GitHub update
  failed): fixed in code for v0.17.0-beta.1 (`net/TlsMem`: mbedTLS's big blocks from PSRAM; `tlsmem` error code;
  heap logging), **not yet verified on the board**. After the beta, on the field Link (camera ready, live view open,
  joined to the hotspot): USB console `update check` must end in `update: ... latest vX` (no `-0x7F00`), the log must
  show `heap tls open: internal free ...` and `heap tls up (session low N)` with N >= 12288; `status` shows the
  `memory` line; repeat a few checks and one Link + one Drive download without a reboot, then a catalog build file.
  Also run the self-test build once on a bench joined to a hotspot (`ST PASS tls.github`, margin in its `ST NOTE`).
  Check the boot lines `heap boot` / `wifi up` / `httpd up` / `tasks up` / `cam ready` to see what the camera's DMA
  buffers and the task stacks really take. If the margin is thin: PSRAM stacks (`xTaskCreatePinnedToCoreWithCaps`)
  for tasks that never write flash/NVS (solve 12 KB, stack 8 KB, autofocus 8 KB, camfile 4 KB), never for `oafe_gh`,
  `oafe_cat`, `oafe_rfw`, guide, focus or the NVS savers. Residual risk, catalog build: its task (18 KB stack) and two
  8 KB internal buffers are taken before the per-file gate (`cfg::kTlsMinInternal`, 24 KB free): if the boot lines
  show only ~40-50 KB free, the build may stop with `memory` (Waiting) and log `heap catalog: too little for HTTPS`;
  then move those two buffers to PSRAM (card writes through the SD task) or lower the gate.
- Step move during a GoTo started from idle makes the GoTo end idle (accepted in point-adjust). A pad jog from idle while a GoTo that started from idle runs now
  ends idle too (F1), same family.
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
  4-wire UART (TX, RX, GND, 5 V) to the Drive; (b) Raspberry Pi Zero 2 W + Pi HQ (IMX477) or
  IMX462 at prime focus for real RAW long exposures, serving images to the PWA over WiFi, with the
  ESP32-S3 kept as the LX200 Link (~2 W more). Video needs WiFi on Android too (BLE is too slow).
  Decide before the Link/PWA slices. (Superseded 2026-11-29: no PWA and no HTTPS, the app is plain HTTP from the Link.)
  2026-11-25: goal is faint objects; user rules out a Raspberry Pi (software upkeep), ESP32 only.
  Images go to the camera board's own SD card, never through the Drive (UART 11-200 KB/s, 48 KB RAM,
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
  Compatibility" on); iPhone hotspot switches off with no clients, so Link and camera auto-reconnect;
  Android Chrome resolves .local poorly, so discovery needs a fallback. Web Bluetooth is dropped (both
  phones over WiFi, one ESP32-S3 CAM does camera and Link: CLAUDE.md Decisions). Stellarium (mobile or desktop on
  the same hotspot) talks LX200 over TCP to the Link; the Link must serialise commands from several
  clients (app + Stellarium), one command in flight.
