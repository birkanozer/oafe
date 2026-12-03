# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Next

- **v0.18: per-session TLS out-of-memory test.** `tlsmem::fails()` is one global counter; `net/Update.cpp` (open, ~350) and
  `net/Planes.cpp` (~171) call a failed session "tlsmem" when it rose since the session opened, so an allocation failure in
  another task (the WiFi supplicant, a parallel session) during that time is blamed on it. Count per calling task instead
  (a task-local counter bumped in `tlsCalloc`, read by the session task); needs a bench check that the handshake allocates
  in the session's own task before it replaces the global one. Cosmetic: only the error text differs.
- **v0.18: out-of-memory errors on the Link (user report 2026-12-02).** Too many out-of-memory errors; e.g. after one
  image session the second one fails. To do: (1) measure: free and largest block of internal RAM and PSRAM at session
  start/end, after each stack, after a solve/guide run, in the USB console `status` and the session log (v0.17 adds the
  first heap logging for TLS); find what a session leaves behind (buffers not freed, task stacks, a frame queue, a
  fragmented PSRAM block too small for the next full-size frame) and free it at session end; allocate the big
  per-session buffers once and reuse them instead of malloc/free per session; a native test that runs two sessions
  back to back over the fake camera and checks the heap returns to its start value. (2) fewer phone connections: the
  whole page in ONE file (index.html with the bundled script and the CSS inlined at build; language files stay
  separate and load on demand, or inline them if the size is fine: ~12 KB gzip each); merge the page's HTTP polls into
  pushes over the one WebSocket; the live view (:81 MJPEG, one socket held open) only while the Camera page is visible
  and stopped when the page is hidden. (3) a "low memory" state shown on the page instead of a generic failure, and
  the Link refusing a new session with a clear reason rather than crashing it. Decision: no Preact or other framework:
  it would not reduce requests or Link memory (the bundle already makes one script), it adds a dependency to the
  build, and the page is plain modules today.
- **v0.18: "?" help buttons stretched into ovals (user report 2026-12-02).** Guiding card (Calibrate / Start guiding
  row): the two "?" next to the buttons are wide ovals instead of circles. The button is `.hq` (`app/help.js:24`,
  `app/style.css:155`: 24 × 24 px, `flex:none`), but a row rule for buttons (a `button` width/flex/min-width rule in
  that row's container) wins over it. Fix: fixed size that no row rule can override (`flex:0 0 24px; width:24px;
  min-width:24px; max-width:24px; aspect-ratio:1`, raise specificity or scope the row rule to `button:not(.hq)`);
  check every page (`tools/wiki_shots`) for other stretched or squashed "?" buttons, and keep the 44 px touch target.
- **v0.18: session file links must download, not open (user report 2026-12-02).** Camera page, finished session:
  "Stack JPEG" opens the image in the same page (leaving the app); the user wants it saved to the phone, and "Stack
  FITS" and "session.txt" must download too. Cause: `app/cam.js:77` sets `download` on every link except `.jpg`, and
  `hw/Session.cpp:1741` sends the JPEG as `Content-Disposition: inline` (FITS/txt are already `attachment`). Fix: all
  three (and the RAW frame links) get `download` with the file name, the Link sends `attachment; filename=...` for
  every type, and the page never navigates away (iOS Safari: a same-origin `download` link with an attachment response
  goes to Files/Downloads; check Chrome/Firefox on iOS and Android). Full-size files only, never a downscaled copy.
  Keep the stack preview image on the page as is. Belongs with the session viewer item above.
- **v0.18: UI audit and retouch of every page in every language on phone sizes (user request 2026-12-02).** Render
  every page and state (tabs, cards, open help sheets, dialogs, error/empty/busy states, Easy start, Update, Telescope,
  Camera with a finished session, Guiding, Settings rows) in all 5 languages at phone viewports (375 × 812 iPhone,
  390 × 844, 430 × 932, 360 × 800 Android; plus iOS large text if practical), with the existing mock Link
  (`tools/wiki_shots/serve.py`, `shoot.py`, `jobs.py`: extend jobs to languages × viewports, output to a scratch
  folder, not the wiki). Analyse for consistency: one spacing scale, one type scale, button heights and widths,
  "?" sizes (see the stretched-help item), input widths, card padding, alignment of label/field/help, wrapping and
  truncation of long German/French/Spanish strings, overflow and horizontal scroll, the STOP dock and tab bar overlap,
  tap targets >= 44 px, contrast in the red night mode and the normal mode. Write the findings (with screenshots) to a
  report, then retouch `app/style.css` (design tokens: spacing, radii, font sizes as CSS variables) and the markup
  where needed; re-shoot and compare before/after; update the wiki shots. Shorten translations that do not fit rather
  than shrinking text.
- **v0.18: "Create dark frames" button with preset pairs (user request 2026-12-02).** Drop the **Dark** tickbox from
  the session form (`sesDark`). Camera page gets one **Create dark frames** button: it runs a dark session (cap on, 10+
  frames each) for every exposure/gain pair in a preset list, back to back, one master dark per pair
  (`OAFE/DARK/<exp>s_g<gain>_dark.fits` as today). The list is editable (Settings > Optics > Camera or next to the
  button), with defaults covering the usual light exposures (e.g. 10/20/30/50 s at x1/x4/x8; pick from the bench).
  When a light session starts with an exposure/gain that has no master dark, a modal offers "Make the dark now (cap
  on, ~N min)" / "Later" / "Skip" (Later: after the session, ask to cap and run it). Progress shows pair k of n and
  frame i of m; Stop keeps the darks finished so far. One confirm ("cap on?") before the run, not one per pair. All 5
  languages, help texts, wiki (Camera and Imaging, first-night checklist).
- **v0.18: remove the MPU-6050 (user decision 2026-12-03).** Home is set at the OAE marks by eye (Adjust > Set home),
  then plate solving refines it: Solve & Sync for RA/DEC, polar alignment (Correct ALT/AZ, the automatic loop) for
  ALT/AZ. Remove: the Drive's level code (`USE_GYRO_LEVEL`, the RA/DEC sensors, Home RA/DEC, Level ALT, calibration),
  the LCD Level page and Settings > System > MPU-6050 row, the `:XL...` commands (with their `ReplyShape` rows and
  the Link's handling: Drive <-> Link parity), the phone's Settings > Level card and Easy start's level offer, the
  first-night/wiki steps, `docs/wiring.md` (I2C PB6/PB7 sensor lines; the AT24C32 stays), `docs/configuration.md` and
  its wiki copy, the board examples. Keep the settings table's row ids and the store layout readable: retire the level
  rows (ids reserved, never reused) so a board updated from v0.17 keeps every other setting. Add **Set home from
  solve**: after a solve near home, correct the RA/DEC home step position (not only the sync offset), so the RA
  limits and the meridian flip stay right. Update the 2026-11-30 "No microswitches. An MPU-6050..." decision in
  `CLAUDE.md` when it ships, and the robin-level / DEC sensor bench items leave the backlog.
- **v0.18: dismiss the default WiFi password warning (user request 2026-12-02).** The `defaultPass` banner gets an
  **Ignore** button (stored on the Link, so every phone sees it gone; shows again if the password changes back to a
  default). Keep the hint on Settings > Network.
- **v0.18: one STOP, with the mount state and a state-dependent action (user request 2026-12-02).** Today there are
  six: the docked bar (`#stop`), the main menu's `mStop`, and the task stops `afStop`, `sesStop`, `gdStop`,
  `slvStop`; touching one by accident is easy. Keep the docked bar as the only mount button and drop `mStop`. The
  bar shows the state (Idle, Tracking, Moving / GoTo, Parking, Homing, Guiding, Parked, Fault) and its action follows
  it: moving for any reason (GoTo, jog, step move, park, home, level, polar turn) = STOP (`:Q#`, as today, always
  first); tracking = Stop tracking (asks or needs a long press, so a stray tap does not end a session's tracking);
  idle = Start tracking at the current position; parked = Unpark. The task stops (session, guide, solve, autofocus)
  stay as each card's own Cancel but are not red and not labelled STOP. Safety: a moving mount must stop with one tap
  from every page, even while the state is stale or the link is lost (offline: the bar is STOP, latched as today);
  never a start action from a stale state. **The bar shows and acts on the mount's mechanical state only** (user
  decision 2026-12-03): software jobs (session, guiding, solve, polar run, autofocus, catalog build) never change its
  label or action; each job keeps its own Cancel on its card, and a mount STOP still ends the jobs that move the mount
  (guiding, polar turn) as today.
  Screenshot from the user (2026-12-03, iPhone, Settings > Mount, not connected): the dock is a full-width red
  `STOP` with the tab bar under it, and above it an empty grey band (roughly 230 px on a 390 px wide screen) that
  holds nothing: the user's arrow points at it. Find what draws it (the dock's
  background or padding, the `.kb` keyboard lift, the safe-area inset, the help sheet's reserved space) and remove
  it, so the page content runs down to the bar. Design: the bar's text is the state and the action in one line
  (`TRACKING · Stop tracking`, `MOVING · STOP`, `IDLE · Start tracking`, `PARKED · Unpark`), colour by kind (red =
  stop, neutral = start), the same height as today (44 px or more); offline (as in the screenshot) it is a plain
  STOP, latched as today, with the "Not connected" state shown on it instead of a start action.
- **v0.18 bug: an Adjust step move leaves the mount tracking (user report 2026-12-02).** After a step move (`:MX`) or a
  pad jog from idle, the mount goes into tracking by itself. Find the path (likely `Mount.cpp` ~2046 leaving manual
  slew mode calls `startSlewing(TRACKING)`, or the step move's end); a move from idle must end idle, a move while
  tracking must go back to tracking. Host test for both; check the LCD Adjust page too.
- **v0.18: optics dropdown ignores the night colours on iOS (user report 2026-12-02).** The `<select>`s (`optChip`,
  `optChipCam`, and the others: `lang`, `adRate`, `esRate`, `camSize`, `gdSource`, `gdDecMode`, `optMode`, `plRadius`)
  open the iOS native picker, which uses system colours (white sheet in the red night theme). CSS cannot style the iOS
  picker: replace them with the page's own sheet/list (a bottom sheet in the night palette, 44 px rows, keyboard and
  screen-reader accessible), at least for the optics chips; check Android Chrome/Firefox too.
- **v0.18: optics presets of eyepiece + Barlow only (user request 2026-12-02, corrected).** The user wants to keep only
  eyepiece + Barlow presets (e.g. 12.5 mm + 3x) with no eyepiece-alone preset, and could not. Reading the code it should
  work: every matrix cell (`app/optics.js` `renderMatrix`/`toggle`) ticks and unticks on its own, and the Link
  (`core/Optics.cpp` `addPreset`/`delPreset`) needs no eyepiece-alone preset. So reproduce first, on the mock
  (`tools/wiki_shots/serve.py`) and on the Link: tick the Barlow cell, untick the eyepiece-alone cell that is in use
  (the confirm, then the switch to the next preset), and check that the Optics chips list only the Barlow preset. Suspects:
  unticking the preset in use (it needs the confirm, and is refused with `optInUse` while a session, solve or guiding runs),
  the migrated preset coming back after a reboot (`OPT2` migration, `firstOfMode`), or the chip offering the
  eyepiece-alone combination anyway. Ask the user what they saw (the message, or nothing happened) if it does not
  reproduce.
- **v0.18: tracking a star on four axes, RA, DEC, ALT and AZ (user request 2026-12-02/03; Focus stays manual).** Goal:
  while the mount tracks one star, the Link corrects every error it can measure from the frames, with all four
  motors. Three parts, in this order:
  1. **Correct AZ** next to Correct ALT in polar alignment (`hw/Solve.cpp` `runAlt` has only `:MAL`; the AZ error is
     already computed): send `:MAZ` with the error, once per result. Bench: the sign ("right" turns right), arc-minutes
     per step, and the AZ skip note (v0.11.0 bench test: `AZ_STEPPER_SPEED`).
  2. **Automatic polar loop**: solve, correct ALT and AZ, solve again, until both are under a set error (a few
     arc-minutes) or N rounds; STOP ends it; no DEC move in between (as today).
  3. **Polar correction during guiding**: a steady DEC drift in the guide log is a polar error (the drift method).
     Fit the drift over minutes (the DEC rate against the hour angle gives the ALT and AZ parts), then nudge ALT/AZ by a
     small capped amount **between frames only** (never during an exposure), re-centre the star with RA/DEC, and keep
     guiding (the calibration stays valid: ALT/AZ moves do not rotate the RA/DEC axes against the camera). Logged in
     session.txt; a limit on the total correction per night; any STOP ends it.
  Limits to state in the UI and wiki: RA/DEC guiding fixes the short-term errors (periodic error, gear slop, wind);
  ALT/AZ fixes the polar error, which is the cause of slow DEC drift and of field rotation. Field rotation already in
  the frames cannot be undone by moving the mount (the stack aligns it out); a good polar alignment keeps it small.
  Focus stays manual (user decision 2026-12-03): no automatic refocus while tracking; autofocus runs only when the user
  starts it. Host tests for the drift fit and the nudge rules
  (`core/Guide`); bench under the sky.
- **v0.18: simpler Camera page, a new Align tab (user request 2026-12-02; layout proposed by Fable, confirmed by the user
  2026-12-03).** The Camera page has seven stacked blocks: live view, optics, session, guiding, guide tuning, plate solve and
  polar. The user suggested moving auto-alignment, solving and guiding into Adjust as "Auto | Manual". Fable advises
  against that: Adjust already has an axis tab strip (`adTabs`), so it would be two tab levels on a phone; Easy start is
  also auto-alignment; and guiding belongs with imaging (`gdSource` = session, the guide loop pauses the Camera
  stream). Proposal, the same idea at tab level, **Align = auto, Adjust = manual**: the single STOP empties the Menu
  tab (`mTrack`, `mStop` go, the rest duplicates the tabs), so Menu becomes **Align** and the bar stays at six (Status,
  Align, Point, Adjust, Camera, Settings). Align reuses `data-page="start"`, which keeps `start.js`'s stream gate.
  - **Align** (collapsed cards, one open at a time): Home (`adHomeRD`/`adHomeAA`/`adHomeAll` move here: set at the
    marks, then "Refine by solving"), Easy start (the wizard with `esSolve`), Solve & sync (`slvGo`, `slvSync`,
    `slvRegoto`, `slvGrid`), Polar alignment (`paGo`, `paAdvice`, `paAgain`, `paAlt`), Advanced (`slvExp`, `slvGain`,
    solve radius, `paAngle`, `slvUseScale`).
  - **Adjust**: `adTabs`, steps, ±, pad, focus and autofocus, then `adSyncT` and `adGoHome`. Advanced: `fcBacklash`,
    `afRange`, `afStep`.
  - **Camera**: live view and `camShot`; Session, with a "Guide during session" row (`gdStart`, `gdRms`, `gdGraph`);
    **Create dark frames** (replaces `sesDark`); Advanced: `camCtl`, the optics chip, `gdCal`, `gdSource`, `gdExp`, the
    five guide tuning fields, `gdBlApply`.
  - Risks: (1) STOP meaning: decided, the bar follows the mount's mechanical state only (one-STOP item above); Fable's
    job-first STOP is not taken. Jobs keep a Cancel on their card and still end on a mount STOP via `emit("stop")`
    (`app.js:41`), as `planes.js:151` does. (2) The live view stream: keep the two owners (`cam.js:13`, `start.js:212`). Solve and polar
    take their own exposures, so add no third. Opening a solve card while `esCentre` streams calls `stopStream()`
    first. (3) Hard-coded page checks: `solve.js:147,151`, `optics.js:340`, `PAGES`/`TITLE` in `app.js:19-20`, the
    tab highlight in `style.css:137-138`. (4) Text: help is keyed by `data-help`, so moves cost nothing. There are
    about 10-15 new keys in all 5 languages; `sesDark`, `help_sesDark`, `pMenu` and the per-job stop strings are
    deleted. (5) Wiki: rewrite Camera and Imaging (Plate solving, Polar alignment, Dark frames, Autoguiding). In the
    Link and Phone Guide, Main menu goes and Easy start, Adjust, Camera and Page layout change. Re-shoot
    (`tools/wiki_shots`). Do this together with the UI audit item.
- **Files on the phone (user request 2026-12-02): there is no file explorer; at least the long-exposure sessions must
  be viewable.** Today the SD card (`/OAFE/RAW`, `/OAFE/STACK`, `/OAFE/DARK`, `/DCIM`, `/OAFE/BACKUP`,
  `/OAFE/FIRMWARE`) is only reachable by taking the card out; the Link has `/api/sd` (status, format) but no listing
  or download. Minimum: a Sessions view (Camera page or its own tab) listing each long-exposure session (date, target,
  frame count, exposure, gain, stacked or not) with a full-size preview of the stack and single frames, download of the
  stack and frames at full resolution and bit depth (FITS/TIFF as stored; never a downscaled copy as the download),
  and delete with a confirm. Then a plain file browser for the folders above (list, size, date, download, delete with
  confirm; no upload except where a flow already accepts one). Mind the Link: list in pages, stream files in chunks
  through the 5 HTTP sockets without blocking the WebSocket/STOP path (the bundle review noted big responses delay
  WebSocket frames), no listing or download while a session writes to the same folder, path checks so nothing outside
  the card's OAFE/DCIM tree is reachable. Previews: generate small JPEG thumbnails on the Link (PSRAM) or reuse the
  stack's preview if one is stored. All 5 languages, wiki page.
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
  Knob invert flips the knob. MPU-6050 Off (and with no sensor plugged): no Level page, no fault, the phone's Easy
  start offers no levelling. Phone: Update channel Beta then Stable (the "newer beta" note and Install (older)); a
  custom Link shows the disabled boxes and refuses `/update`. Restore a backup (a row out of range is listed). USB
  console per the wiki's Advanced Usage page (Mini-360 disconnected first): `status`, `update check`, `log`, and check
  opening the port with `tools/oafe_console.py` does not reset the ESP32 (a terminal that toggles DTR/RTS may).
- **robin-size bench test (LTO, LCD languages, settings block 0xA7).** Flash the new robin_e3 over a board that runs
  v0.14.0 with changed settings (a Motors current, a backlash, Language Turkish, Level calibrated): every value and
  the Level/DEC calibration survive the first boot (the 0xA6 block is rewritten once as 0xA7: `:XCL` rows and the
  LCD agree); power-cycle twice more. LTO: tracking for 10 min (RA steps steady, no stalls), slews on all four axes
  with STOP mid-slew, the knob (all EXTI lines), the buzzer (TIM4), TMC UART reads on every driver (Settings >
  Drivers check: SoftwareSerial on TIM7), USB and Link serial both answering under load, the MPU-6050 and AT24C32
  on I2C. Languages: switch EN <-> TR on the LCD; then build once with `OAFE_LCD_LANG1 fr` / `OAFE_LCD_LANG2 de` and
  once with `OAFE_LCD_LANG2 none`, look at every screen (accents drawn, nothing cut off, no Language row with one).
  Optional, size: `-Os` + LTO would bring robin_e3 to ~139 KB; only with the tracking and slew checks above.
  Rollback warning: once the new image has booted, flashing v0.14.0 back reads the 0xA7 block as unknown and resets
  every LCD setting (Level calibration included): note the values before the test. LTO also inlined the weak init
  hooks (clock, tick): check the board boots, both serial ports run at their baud and the LCD clock ticks in time.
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
- **robin-config bench test (Motors rows, DEC sensor, `:XSM1#` drop; v0.13.0).** Flash robin_e3 and the Link together.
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
     within a second (the Link writes `:XSM0#`). With a second client holding `:XSY1#`, closing the first leaves DEC
     moving until the second closes. Start a GoTo from the LCD after `:XSM1#`, then close the client: the GoTo goes on.
  9. DEC sensor absent: `:XLGS#` ends `,0,0.00`; Level page DEC rows locked ("No DEC sensor"); Home + level is Home RA
     then Level ALT as before. With a second GY-521 at 0x69 (AD0 to 3.3 V, docs/wiring.md) on the DEC body: it shows
     within 5 s; `:XLGS#` field 7 is `1`. Home RA, point at the pole by eye, Calibrate DEC (LCD or phone): DEC reads 0.0.
     Move DEC 30 deg by hand, Home DEC: DEC returns to the pole, DEC home is set (the LCD Point shows Dec +90 there).
     Change ALT by a degree: the DEC reading stays (within ~0.2 deg). Then Home + level from RA 15 deg and DEC 30 deg
     off: RA, DEC, then ALT. STOP mid DEC run from the LCD, the phone and `:Q#`: DEC stops at once.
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
  then `curl http://oafe.local/api/update` until `done`. Without `downgrade` the same request ends `older`. Start a GoTo (or Go home, a level run, a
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
- **Release pipeline: first real runs (round 10).** (1) `.github/workflows/ci.yml` and `release.yml` have never run:
  no actionlint or YAML parser was at hand, and the scripts were tested on Windows only. Push to `dev`, watch `ci`
  (Linux native tests, the gate, `.pio-core` cache); then a manual `release` run (artifact `release-images-test`), then
  the first real tag through `tools/sign_release.py release <tag> --upload`. (2) No beta tag (`vX.Y.Z-beta.N`) until the
  Link's channel work lands (a Stable/Beta setting, the release check, `-beta.N` ordering, downgrade rules): current
  Links know only `X.Y.Z`. (3) GitHub Pages is not enabled (Settings > Pages > Source: GitHub Actions). (4) The leak
  scan's path and e-mail patterns could hit by chance in compressed data (the gzipped app): an exact `ALLOW` entry, never
  a broad one. (5) `actions/*` versions are pinned by major tag, not by commit SHA.
- **Round 9 review follow-ups (deferred).** (1) The next release is the first with `robin-firmware.bin.sig`: until it
  is out, `install --release` refuses the Drive image (fails closed); cut it with the release workflow (`docs/releasing.md`). (2) Boards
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
- **Phone page left open (v0.12.0).** Try on a real iPhone Safari, Android Chrome and Firefox: keyboard lift, notch
  insets, slider styling. A comma decimal in coordinates is refused by `parseCoord`; the landscape confirm card covers
  the catalog; the tab bar is tappable under the confirm overlay.
- **Smaller follow-ups (v0.11.0):**
  - One unexplained USB log stall seen in a self-test run.
- **Round 10 follow-ups.** (1) The polar RA turn reads the Drive's `raphys` (`:XCL42#`), but the plane track still
  uses the compile-time `OAFE_RA_LIMIT_LEFT_H`/`RIGHT_H` mirrors (planes are off): read `raliml`/`ralimr` before
  re-enabling planes. A `:MXr` step move is not checked against the RA limits by the firmware. (2) The installer could back up and restore the
  Drive's settings over USB (`:XCL`/`:XCS` on USART1). (3) The Drive LCD has no Update channel row (phone only). (4)
  The splash shows for 3 s at every boot, also after a watchdog reset.
- **Link updates: follow-ups.** Hardware anti-rollback (IDF secure-version eFuse) only if ever wanted: irreversible,
  decide with the user first. A refusal of a big upload after the 64 KB drain can still reset the socket (the page
  now checks `quiet` and the version first; `/update` and other clients do not). TLS heap, the redirect handling and
  the verify time are untested on the device.

## Later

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
- Upgrade path if the MPU-6050 is not good enough: Murata SCL3300 inclinometer (SPI, new driver). Azimuth stays manual
  (magnetometers are useless near steel and motors).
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
- Step move during a GoTo started from idle makes the GoTo end idle (accepted in point-adjust).
- DEC and ALT motors buzz from the first step and barely turn (bench 2026-11-28). The fault follows the motor to
  any socket (swap test), and spreadCycle or half speed did not help. 2026-11-29: Settings > Drivers reads OK on all
  four axes (no open coil, short, overtemp or reset), and the ohm check found every coil pair correct (RA 2.9 Ω,
  DEC 6.3 Ω, ALT 42 Ω; AZ read 42 Ω on all pairs = centre trace not cut, since fixed on both 28BYJ-48). Open-load
  flags flicker on healthy axes too at these currents, so the check cannot separate a weak motor. Most likely too
  little current (the fitted-motor currents shipped in v0.11.0, see its bench test in Next). Still to try: run DEC/ALT unloaded; smooth free = torque,
  buzz free = motor or gearbox. Code check: `plans/archive/adjust-per-axis/stall-investigation.md`.
- Settings flash fallback (no AT24C32): STM32duino puts the EEPROM-emulation page at `0x0807F800` (F103xE header,
  512 KB bank), above the F103RC's specified 256 KB. It works only on chips that carry the extra flash. Decide: pin
  `FLASH_BASE_ADDRESS` to `0x0803F800` (the page the loader layout already keeps free) or require the AT24C32.
- Round 10 review lows left open: L3 a lost BOOT reply makes a good install report nosync (ask `:XNV#` before
  retrying); L4 vector checks accept SP up to 0x20020000 (F103RC RAM ends 0x2000C000, per-board ramEnd); L5
  `build_release.sh` sets `OAFE_RELEASE` on local and test runs too (only with `OAFE_RELEASE_TAG`); L6
  `sign_release.find_run` could filter `event == push` (the `headBranch == tag` sort covers the usual case); L7 a
  clear loader size message in the gate (the 16 KB link region already fails the build); L8 `:XNB#` accepted on
  USART1 sends the board into a loader that listens on USART2 only (30 s, motors off).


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
