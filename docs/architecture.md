# Architecture — OAC (OpenAstroCam): an OAE on the MKS Robin E3 (unofficial)

The vision, architecture and roadmap. Read before non-trivial work. Settled decisions are in
[DECISIONS.md](DECISIONS.md); wiring in [wiring.md](wiring.md).

## 1. Goal

Drive an **OpenAstroExplorer (OAE)** mount from an **MKS Robin E3 v1.1** board and control it
entirely from a phone over **WiFi**, with no internet required:

- manual jog and automatic GoTo to celestial objects, respecting the mount's mechanical limits;
- a guided startup sequence (phone time + GPS → home set at the OAE marks, refined by plate solving → ready to track);
- every motor / gear / driver parameter editable from the phone and persisted on the board;
- optional Stellarium Mobile PLUS / desktop control.

Phones and browsers are fixed: **only stock Safari, Chrome and Firefox** on the phone — no extra
browser, no native app. **Both phones link over WiFi** (no Bluetooth): the ESP32 joins **the
phone's own hotspot** as a WiFi client, so the phone keeps its cellular internet. When no hotspot
shows up within ~20 s (an iPhone hotspot may refuse joins without cellular signal), the ESP32 starts
**its own access point** and the phone joins it, without internet (Own WiFi **Auto** by default since v0.20: it tries the hotspot first and starts the access point only when none links, and drops it once one has stayed linked (~20 s, mount at rest, no session, download or update); **On** always runs the access point, **Off** never starts it; set on the LCD).

Non-goals (for now): ASCOM/INDI drivers of our own (OAT's LX200 over USB already works with
them), blind plate solving, autoguiding, a native iOS/Android app.

## 2. System overview

```
 Phone (web app)                 ESP32-S3 CAM (on the telescope)    MKS Robin E3 v1.1 (STM32F103RC)
 ─────────────                   ───────────────────────────────    ───────────────────────────────
 Safari / Chrome / ── WiFi ────► WiFi STA on the phone's  ─UART─►   OAT firmware port (LX200 parser,
 Firefox (page served             hotspot, or its own       USART2    mount model, limits, homing)
  by the ESP32 over plain         access point (Own WiFi    USB-C   ├ TMC2209 X  → RA   (Ender 3 V2 extruder, 1.8°)
  HTTP, WebSocket /ws)            Auto/On/Off): HTTP app    cable   ├ TMC2209 Y  → DEC
 Stellarium ── TCP :4030 ─────►   + WS pipe + TCP :4030,            ├ TMC2209 Z  → AZ    (bipolar 28BYJ-48)
                                  all through one arbiter;          ├ TMC2209 E  → ALT   (bipolar 28BYJ-48)
 Phone does: catalog,             camera                            │
 ephemerides, RA/Dec↔Az/Alt,                                        │
 GPS + time,                                                        ├ ULN2003 A (PB13/PB14/PB15/PA15) → unused
 settings UI (EN/TR)                                                ├ ULN2003 B (PA7/PC4/PC5/PC10) → Focus fallback (now in the camera module)
                                                                    ├ stock Ender 3 LCD (ST7920, knob, buzzer)
                                                                    │   on the "Ender-3 EXP1" header
                                                                    ├ AT24C32 I²C EEPROM (settings)
                                                                    └ USB (CH340, USART1) → LX200 / debug
```

**Authority split.** The STM32 firmware owns motion, limits, homing and persistent settings — it
is safe on its own (a dropped WiFi link never leaves a slew running unchecked). The phone owns
astronomy math, catalogs and UI. The ESP32 is OAC Iris (the camera module) (it frames client bytes into LX200 commands, lets several clients share
the one OAC Motus (the mount controller) link through an arbiter, and adds only its own `:XN`/`:XU` polls, guide pulses, plate-solve syncs and an SNTP clock set (once per Motus boot), §6 "Time sources") so the firmware protocol
stays the single source of truth and USB clients (ASCOM, Stellarium desktop, N.I.N.A.) keep working
unchanged.

**Motion ownership.** The phone and Stellarium are optional: Motus owns motion. Stellarium only sends the target
(`:Sr`/`:Sd`/`:MS`) and Motus does the GoTo and the tracking, so closing the app or dropping the WiFi never stops a
GoTo, tracking, park or home. A client's disconnect stops only a jog or focus run that client was holding (§6).

## 3. Firmware (`firmware/motus/`)

Fork of OpenAstroTracker-Firmware **v1.14.0** (MIT), imported at commit `6a40302`. Arduino
framework on PlatformIO (`ststm32` platform, STM32duino core). **No RTOS**: OAT is a main loop
plus a stepper timer interrupt; FreeRTOS would cost RAM (48 KB) for no gain.

Port work:
- new board `BOARD_STM32_MKS_ROBIN_E3` + `pins_MKS_ROBIN_E3.hpp` + `[env:robin_e3]`;
- stepper interrupt backend on `HardwareTimer` (modelled on the RP2040 port, PR #298);
- TMC2209 UART on four **separate single-wire** PDN pins (PC7, PD2, PC12, PC11) via half-duplex
  software serial — the riskiest piece, spiked first;
- settings on the onboard **AT24C32** (I²C PB6/PB7) — verify presence by I²C scan on the
  `_0003` board before relying on it; fall back to flash emulation;
- LX200 on USB (USART1, PA9/PA10) **and** on USART2 (PA2 TX / PA3 RX, the NeoPixel and
  BLTouch-servo headers) for Iris (ESP32);
- flashed at `0x08000000` over ST-Link (the factory image is backed up in `backup/`).

Upgrade work (later slices):
- **Runtime configuration.** Today most motor/gear values are compile-time `#define`s. Move them
  into a versioned settings struct in EEPROM, defaults = stock OAE: per axis — driver slot
  (TMC X/Y/Z/E, ULN2003 A/B, none), motor steps/rev, gear chain (pulley teeth, gearbox ratio,
  worm ratio, belt pitch / wheel circumference, lead-screw pitch), microstepping (slew / track),
  run current, hold %, direction invert, max speed, acceleration, backlash; plus limits, home
  offsets, site, tracking calibration. Exposed through the `:XC…#` get/set commands (today they
  serve the LCD's Settings rows, [lx200-extensions.md](lx200-extensions.md)). Changing a
  driver slot takes effect after reboot.
  **Done so far (Motors rows, group M):** per motor RA, DEC, AZ, ALT the run current, hold %, stealthChop/spreadCycle,
  direction invert, slew speed and acceleration, plus RA and DEC steps/deg (the mount's own stored value, as
  `:XSR`/`:XSD`). All apply at runtime from the main loop (`Mount::applyMotorConfig`, only what changed, only while that
  motor stands still) and are refused unless the mount is idle; defaults are the compile-time values, so a board at
  defaults writes nothing new. Not rows: microstepping (compile-time throughout the step maths), driver slots, gear
  chain parts (the steps rows cover them), limits.
  **Backlash (rows `rabl` `decbl` `azbl` `altbl`, appended, the last row of each LCD motor page).** Gear slack per motor in
  slew microsteps, 0 = off (the default). `core/Backlash` models the dead band of each motor: the RA, TRK, DEC, GUIDE, AZ
  and ALT steppers are `CountingStepper`s that count every step they put out (immune to `setCurrentPosition`), and
  `loop()` books the steps first thing every pass (RA tracking and DEC guide microsteps scaled to slew microsteps).
  A counted step that only crossed the dead band becomes debt, taken off the counter once that motor stands still, so
  any run (jog, manual slew, a STOP half way through the take-up, the driver check) ends with the counter on the axis'
  real position; DEC guide steps move the slack only (they never reach the DEC position, as upstream). Positional moves
  (GoTo, home, park, `:MX` step moves and the LCD's Adjust, AZ/ALT `:MAZ`/`:MAL`/`:MAAH`, the jog targets)
  aim past their target by the take-up they cross (after the DEC limit clamp), so they stop on it. On an arrival that
  resumes tracking with RA against the tracking direction, RA first takes up its slack at slew speed (it shows as
  slewing for that moment), so tracking turns the axis from its first step; tracking switched on by hand after such a
  move takes it up at the tracking rate (the position stays true, the sky drifts for that long). The side is unknown at
  boot: the first move counts as already against its flank. During a move the counter can read up to the take-up
  ahead of the axis; it is exact at rest. Backlash rows change at once, also while the mount tracks (no driver
  write), never while it slews. Upstream's blocking RA overshoot (`_correctForBacklash`) is compiled out on Motus;
  `:XGB#`/`:XSB` read and set `rabl`. Guide pulses: Iris owns DEC backlash (below, autoguiding).
- **One settings table, two UIs.** Every setting is a row in one firmware table (id, EN/TR
  name, group, type, min/max/step, unit, default). The onboard screen's Settings menu is
  generated from it, and the phone app downloads the same table (`:XC` list command) and
  generates its settings page from it — the two always show the same settings, names, ranges
  and grouping. Screen-only conveniences (language, beep) are rows too.
- **ULN2003 driver type** (AccelStepper `HALF4WIRE`) alongside TMC2209, selectable per axis. The
  focuser already uses it at compile time (`DRIVER_TYPE_ULN2003`, Robin E3 focus only). Since 2026-11-26 the
  focus ULN2003 lives in the camera module and the ESP32 drives it (section 6); this Motus focus is the fallback.
- **Home by eye, refined by plate solving** (no microswitches, no level sensor since v0.19): see §4a.

## 3a. Onboard screen (stock Ender 3 LCD)

Lets the mount be set up and run with no phone. The stock Ender 3 display (ENH12864Z-1): ST7920
128×64 monochrome, rotary knob with click, buzzer. It plugs into the board's "Ender-3 EXP1"
header ([wiring.md](wiring.md)). Drawn with **U8g2** (BSD-2-Clause) over software SPI. Steppers
run in the timer ISR, so redraws never stall motion.

A **graphical UI** for the knob, not OAT's 16×2 menus (OAT's `DISPLAY_TYPE` stays NONE). Pure
logic lives in `src/core/ui/` (host-tested); the STM32 glue is in `src/adapters/`.

- **Status** (the first screen): state and clock, RA, Dec, HA, Alt/Az, LST and UTC; one bar for the warning slot (fault,
  rebooted, `SET DATE & TIME`, `SET SITE`, `SET HOME`, below min alt, not saved). A click on `SET SITE` opens the
  latitude then longitude editors on the stored site (one click each, applied together); on `SET HOME` it opens Adjust.
  The screen saver shows the same bar; its first input wakes it to Status and does nothing else.
- **Main menu**: Track here / Stop tracking / STOP (row 0), Point, Adjust, Set home | Go home (Set home opens Adjust
  until home is set on every counted axis, then Go home), Settings, Status. Five rows in view, it scrolls; locked rows
  carry the first missing setup item as a tag. A long press goes back one level on every screen (it still stops a
  moving mount); there is no park. "Home" names only the mount's home position, never a screen.
- **Point**: RA and Dec editors, then a confirm screen where the knob picks GO (GoTo, with a
  minimum-altitude and Sun-distance check) or SYNC (to the entered coordinates). The coordinates
  become the next Point's prefill.
- **Adjust**: three states (m33). Axes: a turn walks the axis strip (RA, DEC, AZ, ALT, Focus, then an options cell `≡`
  that lists Set home, Go home), no motor moves; a click on an axis is Step, on `≡` the options (Axis, Set <axis> home,
  Set home all, Go home); a long press is the main menu. Step: a turn sets that axis's step size (a list per axis, stops
  at its ends); click is Move, hold is Axes. Move: a turn moves the axis by exactly one step size per detent (no knob
  acceleration); click is Step, hold is Axes. A click or hold while a motor runs is STOP and keeps the state. The page
  opens in Axes on the axis last selected; Set home, Back or a hold on the options return to Axes on `≡`. Go home is
  started and polled, so the UI never blocks, and it ends idle at the markers (no tracking, no
  catch-up move). Date, time and site are not needed, home on every counted axis is (§4a "Setup locks").
  The LX200 list below is what the phone uses for the same moves.
- **LX200 for Adjust, Sync and home** (same `Mount` calls as the screen; replies in brackets):
  - Move by steps, signed, microsteps of that axis in slew mode: `:MXr<n>#` RA, `:MXd<n>#` DEC,
    `:MXz<n>#` AZ, `:MXl<n>#` ALT (upstream's letter), `:MXf<n>#` Focus (answered by Iris when it drives the
    focus, section 6), e.g. `:MXr-100#` [`1`]. RA
    keeps tracking when it was on and stays idle when it was not. AZ, ALT and a TMC2209 Focus refuse while their
    driver failed its UART test (a ULN2003 Focus has no fault detection). Upstream's ALT commands (`:MAL`, `:MAAH`) keep working.
  - Sync to coordinates: `:SrHH:MM:SS#` then `:SdsDD*MM:SS#` then `:CM#`, or in one go
    `:SYsDD*MM:SS.HH:MM:SS#`. Home stays at the markers.
  - Set home here: `:SHP#` [`1`]. Works without date and time (the sky reference is taken when
    both are set) and drops any Sync offset. One axis: `:XHP<id>#`, all: `:XHPA#` [`1#`/`0#`], as the LCD's rows.
  - Go home: `:hF#` goes home and keeps or starts tracking (only with setup ready); `:hP#` (the old park) goes home
    and ends untracked; both wait for home (§4a). `:hU#` (unpark) only replies `1`.
  - GoTo: `:MS#` runs Point's checks (fault, the setup locks, 15° from the Sun, minimum altitude) and
    replies `1<reason>#` instead of slewing when one fails, so Stellarium cannot bypass them.
  - The phone reads the screen's state (`:XU#`) and settings table (`:XC…#`) and gets the Adjust step
    lists from it; formats in [lx200-extensions.md](lx200-extensions.md).
- **Settings**: Setup (date, time, UTC offset, latitude, a read-only Polar alt = |latitude|, longitude),
  language (one of the two LCD languages picked at build: `OAC_LCD_LANG1/2`, en, tr, fr, de, es; no row with one),
  minimum altitude, beep, supply voltage (12, 15, 20 or 24 V), Network (Own WiFi), Drivers and Motors (one page per motor:
  steps, current, hold, mode, invert, speed, acceleration; a click cycles a choice or edits a number: turn, click saves,
  long press cancels; locked unless the mount is idle). The rows
  come from one settings table the phone reads too (`:XC`). They are kept across power cycles in the EEPROM
  store (written on change only; at boot only once, to move an older block to the current layout).
- **LCD settings block** (`EEPROMStore::UI_SETTINGS_ADDR` 74, up to 182 bytes = addresses 74..255, the most a `uint8_t`
  address reaches; the AT24C32 or the 2 KB flash emulation page, both far larger). OAT's own items keep 0..73. Layout
  `0xA7` (`core::UiSettings::save`): byte 0 marker; 1..78 rows 0..38, two bytes each, low byte first; 79 flags (was bit 0
  level calibrated, bit 1 DEC calibrated: written 0, no longer read); 80 the number of rows stored; 81.. rows 39 on, two bytes each. 103 bytes
  today (50 rows: 39..47 are the user's setup rows, RA/DEC limits and the System page, 48 and 49 the AZ/ALT limits; 5, 6, 7, 34 and 47 are the retired
  level rows, kept in place so every other row loads after an update from v0.18), 79 free (39 more rows). These rows are never reset by an update: a row appended later needs no new marker: a block with fewer rows loads the rest at
  their defaults, a newer firmware's longer block loads the rows this one knows. Bytes 0..79 are the old `0xA6`
  block, so the migration writes byte 80 and the marker and a power cut at any point leaves a valid `0xA6` or
  `0xA7` block with the saved values; older markers (`0xA1`..`0xA5`) still load and are written back once, marker
  cleared first. `:XFR#` zeroes 0..153 (OAT's `STORE_SIZE`), which clears the marker; the tail is rewritten with the
  next store. Packing was not needed for the room (values stay `int16_t`).
- **Safety**: any click stops motion; GoTo, Sync and Track need date and time, the site and home set since boot
  (§4a "Setup locks"); a driver fault shows a fault page with motors stopped.

The full layout and interaction rules, with the bench checklist, are in
`plans/archive/dwin-ui/2026-11-10-lcd-ui-design.md`. The screen and the phone can be connected at once;
the firmware stays the single authority, and the screen redraws from mount state, so either side's
command shows up on both.

## 4. Mechanical limits and safety

- Software limits from OAT: RA ±1 h around the 6 h home (`RA_LIMIT_LEFT/RIGHT`), RA tracking
  limit 6.75 h, DEC ±135° from home — all editable and persisted. There are no end switches (decision 2026-11-30):
  the limits are software limits only.
- The phone checks every target before sending it: below the horizon (with a settable minimum
  altitude), outside RA/DEC reach, or **within N° of the Sun (default 15°)** → refused, with
  "reachable at HH:MM" when it rises into reach.
- The firmware refuses a GoTo, from the screen or LX200 `:MS#`, without date and time, the site and home set since
  boot, under a driver fault, within 15° of the Sun or below the minimum altitude ([lx200-extensions.md](lx200-extensions.md)).

## 4a. Home

No microswitches and no level sensor (the MPU-6050 level of v0.12-v0.18 was removed in v0.19). Home is set at the OAE
marks by eye: RA with the counterweight down, DEC with the tube along the polar axis (LCD Adjust > Set home, the
phone's Adjust > Set home for all, `:XHPA#`); the step counters are zeroed there and the RA software limits and the meridian
flip count from it. Plate solving then refines the pointing: Solve & Sync for RA/DEC (an OAT sync offset), polar
alignment (the automatic loop on Adjust > Align) for ALT/AZ. ALT and AZ are set by the knobs or their motors.

**Setup locks** (v0.20, decided 2026-12-04; `core::setupLock`/`homeReady` in `core/ui/UiProtocol`, one rule for the LCD
and LX200). Home is runtime only: each axis has a "home set since boot" flag in RAM (`Mount::homeSetMask`), set by its
Set home (LCD rows, `:SHP#` RA+DEC, `:hZ#` AZ+ALT, `:XHP`, Set home all; Iris's focus also by `:XNZ#` after a
client zeroed it). The AZ/ALT step counters stay stored (they follow the axis unless the knobs are turned by hand), so
their software limits count from the last home until it is set again. An axis counts when it is fitted as `:XU` shows
it: RA, DEC, AZ/ALT when configured, Focus while shown (Iris's focus while it reports by `:XNF` within 5 s). The site
counts once both halves are set since boot (`:St` and `:Sg`, or the LCD's two rows), though the stored one still loads. GoTo (`:MS`, Point GO), tracking
(`:MT1`, Track here, Start track) and syncing (`:CM`, `:SY`, Point SYNC, `:XHS`) need date and time,
site and home; Go home (`:hF`, `:hP`, `:MAA`, the LCD's) needs home only. Stop, jogs, step moves, Adjust and Settings are
never locked. Refusals keep each command's reply shape; `:XU` fields 15-17 say why. Start track no longer starts at
boot: once, the first time setup becomes ready, from idle. Knock-ons: Set home from solve and guiding need tracking, so
setup; the RA limits count from home as before (the counters are zero at boot until home is set); there is no park.

**Set home from solve** (Adjust > Align's automatic alignment, its true-home stage, `:XHC`/`:XHS`, [lx200-extensions.md](lx200-extensions.md)): a Sync shifts only
the sky reference, so the limits and the flip would keep counting from the home set by eye. After a solve near home
Motus moves the RA and DEC step counters instead (`core/HomeFix`, host-tested): with the sky reference at its home
value (DEC 0; RA = LST + 6 h - tracked hours at northern sites, LST - 6 h - tracked hours at southern ones: the mechanical home faces that now) the counters become what the mount's
own model (`currentRA`/`currentDEC` and the Sync's DEC rule) needs to show the solved position, so home = current
position - solved offset. "Near home": both axes within 30° of home by the counters (a steps-per-degree error adds
little), the solve at least 15° from the pole (at home the tube points at the pole, where the frame's centre does not
show the RA angle and the polar alignment error would land in the RA home: move DEC 15-30° off home first), the
correction at most 5° per axis (more is a bad solve or the other side of the pole), DEC turned the way GoTos turn it
(the DEC counter up, in both hemispheres; on the other side upstream's `currentRA` (+12 h below home) and its GoTo maths
disagree, so it is refused there: a host test checks that a GoTo to the solve after the fix asks for the new counters),
and only while the mount tracks (the solve was exposed a while before `:XHS`; the tracked hours
cancel the sky's turn meanwhile, idle nothing would). Use it after fine polar alignment: the polar error, scaled by
1/sin(15-30°), would otherwise land in the RA home. It counts as a Sync.

**Southern sites (m24; host-simulated, untested on a real mount).** The mount's own position model (`test_south_sim.cpp`
simulates the body in both hemispheres) fixed these rules, each a small helper in `core/CoordinateMath.hpp` that
`Mount.cpp` calls: the home reference is LST + 6 h in the north and LST - 6 h in the south (`homeRaOffsetHours`: the
body is turned 180°, so home faces the other side; five sites set it, and `configureHemisphere` shifts it by 12 h whenever
the site's hemisphere changes); the GoTo flip window (`gotoFlipLimit`), the RA tracking limit
(`raLimitHourPos`, `checkRALimit`) and the ring ends of a step move (`raRingEnds`, `ends()`) are the same in both
hemispheres, in counter space, with no southern swap, so after a southern GoTo the tracking room before the ring end is
the north's for the mirrored target. The southern RA and tracking motors are reversed by the DIR inversion alone, which
keeps counter space identical. Iris mirrors this (`core::raAxisHours`, `polarTurnFits`: no hemisphere sign), and its
equator rule follows Motus's (latitude 0 counts south). Still open, in BACKLOG: `:Me`, the RA + pad and
`core::raCounterSign` move west at southern sites (E1).

## 4b. Pointing model (m25; not bench-tested)

The pointing model corrects every GoTo for the mount's own errors: hour-angle and declination index offsets (IH, ID),
cone (CH), non-perpendicularity (NP) and the polar error (MA, ME), in TPoint form (hour angle H, declination d, pier side
s = +1 home, -1 flipped): `dH = IH + s*CH*sec d + s*NP*tan d - MA*cos H*tan d + ME*sin H*tan d`,
`dD = s*ID + MA*sin H + ME*cos H`, sky = raw + delta, RA_sky = RA_raw - dH. Design: `plans/archive/m25-pointing-model/design.md`
(archived with the milestone).

- **One formula, two users.** `firmware/common/oac_pointing` (templates, float on Motus, double on Iris) holds
  `delta`, `skyFromRaw`, `rawFromSky` (iterated to 1e-5 deg) and the fit's `basis`; both parts link the same files.
- **Iris fits, Motus applies.** Every good plate solve taken while tracking and still adds a point (raw `:XPR#`
  against the solved position) to `core/Pointing` (ring of 64, RAM only). The fit picks the largest of three term groups
  the points support (A: IH, ID; B: adds MA, ME; C: adds CH, NP), refuses one that is not better than no model or past
  2 deg, and carries a side mask (a side counts with 2 used points). Iris pushes the terms (`:XPT`, `:XPA<epoch>,<sides>`)
  while Motus is idle or tracking, when they change by more than 5 arcseconds.
- **Motus applies it inside `calculateRAandDECSteppers`**, so the ring guard checks the corrected steps; the side
  mask decides per target side (the identity on an uncovered side). `:GR`, `:GD`, `:GX` and the LCD read the sky position
  (model applied), so after a corrected GoTo they read the target; `:XPR#` reads the raw one.
- **Per camera position, RAM only.** Eyepiece and finder each have their own points; a position change clears the model.
  Nothing is stored: a Motus or Iris restart starts empty.
- **Cleared by every geometry change** (a geometry epoch in `:XU#` field 18): Sync, Set home, `:SS`/`:SH`, a park, a hemisphere change (latitude
  across the equator only), date, time, UTC offset or longitude, steps and invert rows, `:XST`, `:XFR`, any ALT/AZ move. A STOP does not clear it. Wire: `:XP` in
  `docs/lx200-extensions.md`. User guide: wiki Pointing Model.

## 5. Startup sequence

1. Power on → firmware boots, motors disabled. The LCD shows the splash (3 s), then "Connecting to Iris" until
   Iris's first `:XNM` (15 s at most; a click skips it; no Iris: the status screen with the setup bars as before).
2. Phone connects over WiFi → sends UTC time, date, UTC offset, latitude, longitude, altitude
   (from phone GPS + clock); or typed on the LCD. With no phone, Iris on a hotspot with internet sets the date
   and time from SNTP (§6 "Time sources"); the site stays the last one stored, but counts only once set or confirmed.
3. **Home** at the OAE marks by eye (§4a): RA counterweight down, DEC along the polar axis, Set home; ALT to |latitude|
   and AZ by the knobs (polar alignment refines both later).
4. Track here / GoTo (locked until 2 and 3 are done since this power-up, §4a). The phone's Adjust > Align aligns from the sky and tests on a bright star (§6, §7
   "Alignment").

## 6. OAC Iris (ESP32, `firmware/iris/`)

One **ESP32-S3 CAM** board (8 MB PSRAM) on the telescope does camera and link. Arduino on
PlatformIO (FreeRTOS underneath). It is linked to the Robin E3's USART2 by a **standard USB-C cable
that carries serial and 15 V (the camera module's own Mini-360 makes 5.1 V from it), not USB** (two free GPIOs at the ESP32 end, 220 Ω on each
data line at the controller end; [wiring.md](wiring.md), safety note in the README). The ESP32 end is
GPIO41 (RX) and GPIO42 (TX) on UART1. WiFi feeds Motus through one arbiter that several clients
share (below):

- **Network.** It joins a phone's hotspot as a station: up to 5 saved hotspots (SSID/password, one NVS
  blob; the single hotspot of earlier versions migrates on first boot). It scans, then tries the saved
  hotspots the scan saw, 10 s each, straight to the channel and BSSID of the strongest record the scan
  found; a lost link starts a new round. Scans wait while the mount is busy (a client command or motion in
  the last 5 s, Motus's own `:XU` motion state, an Iris run, the focus) and are aborted as soon as anything moves
  (not for reads). Own WiFi is **Auto** by
  default (since v0.20; a stored choice is kept). At boot Iris raises no access point until Motus's first `:XNG#` answer or 5 s without one (`cfg::kOwnWifiWaitMs`, then On; saved hotspots join meanwhile). Auto starts the access point only when no hotspot shows up within
  ~20 s and stops it again once one has stayed linked for ~20 s with the mount at rest and no session, download, catalog upload or update running; **On** always runs the access point, **Off** never starts it. An Iris unit that gets no `:XNG` answer (no Motus) assumes On. Both phones are served the same way (`core/WifiPolicy`: `WifiPolicy`, `JoinCycle`).
  - *Access point down* (Off, Auto before its fallback): the station is the only way in. Saved hotspots in
    list order (the priority), rounds every 10 s while nothing is joined, at once at boot, after a lost link
    or a list edit.
  - *Access point up: auto-join* (On, Auto after its fallback; AP+STA until a join; On keeps the access point, Auto stops it). A join
    moves the access point to the station's channel and a scan takes the radio off its channel for up to
    100 ms at a time, so nothing scans while the mount moves (Motus's own `:XU` state or a motion command in
    the last 5 s) and nothing scans or joins while the
    access point has a client, and a client arriving aborts a running scan or try (not a failure); **Auto's** fallback
    access point is the exception (a join ends it, so clients hold nothing: the phone rejoins through the hotspot),
    except while the mount or the focus moves or a session, download, catalog upload or update runs: then nothing starts,
    and a scan or try already running ends at once (not a failure; the scan gap stays); a move started on
    Motus's LCD shows only in the next `:XU#` (up to 1 s). The first
    scan runs 10 s after the access point comes up or its last client leaves, then every 60 s
    (`kAutoJoinFirstMs`, `kAutoJoinScanMs`); a lost link or a list edit skips the gap. The saved hotspots
    seen at -80 dBm or stronger are tried strongest first, the list order breaking ties (`kAutoJoinMinRssi`);
    a hotspot whose join timed out 3 times in a row is skipped for 10 min after its last failure
    (`kAutoJoinMaxFails`, `kAutoJoinBackoffMs`; a list edit clears it). Once joined nothing scans (no
    roaming). With On, a hotspot added from a phone on the access point is joined only after that phone leaves.
  - `GET /api/info` carries the station: `sta` (SSID), `staIp`, `staRssi` (0 when not joined) and `join`
    (`idle`, `scanning`, `joining`); the Network page shows it as the hotspot link.
- **Serving over HTTPS with one self-signed certificate (m32; reverses D1 and 2026-12-07).** The web app is built into
  the firmware (gzipped from `app/` at build time) and served from flash over `https://oac.local` (mDNS, both modes) or
  `https://<ip>`; the LX200 pipe is a WebSocket `wss://` at `/ws` on the same origin, the camera's live view is
  `GET /stream` on it too, and TCP :4030 carries raw LX200 for Stellarium (plain, as is the USB console). Nothing to
  install on the phone; the page needs HTTPS for the browser's location, Share and wake lock. There is still no service
  worker and no PWA install (D1's other half).
  - **The certificate** (`core/Cert`, `net/Cert`): ECDSA P-256, self-signed, made on the device at the first boot and kept in NVS with its key, which never leaves it. Names (SAN): `oac.local`
    (`OAC_MDNS_HOST`) and `192.168.4.1`. The dates are fixed, 2019-01-01 to 2099-12-31: the clock may be unset at first boot,
    and Apple's 825-day limit is said to apply only to certificates starting from 2019-07-01 (iPhone Safari 27.2 accepted these exact dates after the usual warning, 2026-12-22; Android not tried). It is never remade when the IP address changes or the
    firmware is updated, only after an erased NVS, which costs each phone one more warning. A damaged stored entry
    gives a pair for that boot only; with no certificate at all port 443 stays closed and port 80 answers 503 in plain
    text, while :4030 and the USB console work. A phone warns once per address, because no authority vouches for it;
    there is no `Strict-Transport-Security` header, ever: with it browsers no longer let the user pass the warning.
  - **The front door** (`net/FrontDoor`, `net/Tls`, `core/FrontDoor`): one task owns ports 443 and 80. It accepts, runs
    the TLS handshake (mbedTLS straight on the lwIP sockets, TLS 1.2, ECDHE-ECDSA, AES-128-GCM in software because
    hardware AES finds no DMA RAM with the camera on, session tickets so a resumed handshake takes about 45 ms against
    about 0.46 s) and hands only a finished session to httpd. Up to 3 handshakes run side by side; a silent client
    is dropped after 2 s (1 s when all three places are taken), a talking one after 5 s (3 s). Before, the handshake ran
    in the httpd task and a client that connected and said nothing held every request, STOP included, for about 4 s.
    httpd's own listener is closed; the hand-over uses the component's internals (`httpd_sess_new`), so an ESP-IDF
    upgrade must recheck `net/FrontDoor`.
  - **Port 80** answers every request with a 302 to `https://` and the same host if that host is one of Iris's own
    (`oac.local`, the station or access-point IP), else to the address the client reached; it serves nothing else
    (2 clients, 2 s, a 1 KB head). Iris runs no DNS server, so the phones' captive-portal probes never reach it by
    name and nothing special is done for them.
  - **Memory.** An HTTPS session takes about 2 KB of internal RAM besides its task stack; its short-lived blocks (about
    40 KB) go to PSRAM, in `net/TlsMem`'s own 320 KB piece first so that long-lived sessions never split the 4.9 MB block a
    full RAW frame needs (`docs/iris-code-map.md` "Internal RAM and TLS"). Before the front door the log ring, FITS headers,
    optics reply and update buffer (37 KB) moved to PSRAM and a plain `malloc` over 512 bytes comes from PSRAM. The
    acceptance is a lowest internal free RAM of 20 KB (a chosen margin) with a camera session, the live view and one
    phone: measured on the board 2026-12-22 (m32 t10): lows of 45 KB (session, stack, live view), 26.5 KB
    (live view, page, card download) and, with 24 WiFi send buffers, 30.5 KB (a page reloading in a loop).
  - **Sockets and STOP.** lwIP has 22 sockets, all spoken for (`docs/iris-code-map.md` "Sockets"). A full pool closes
    the least recently used session, never an async one or a WebSocket. A request waits for a slow client at most 3 s
    (`core/HttpWait`), so STOP's worst case is about 7 s behind a pool full of the slowest possible clients and a
    normal client holds it not measurably; TCP :4030 and the Motus LCD never wait for any of it.
  Guards: `/ws` and every `POST /api/*` (wifi, update, sd/format, cam, cam/session, focus, focus/auto) accept a browser request only when its
  `Origin` is Iris itself (`https://oac.local`, the station or access-point IP), so a page from
  another site open on the phone cannot drive the mount; `/api/*` also checks `Host` (anti DNS
  rebinding), and so does the live view. The origin is `https://` with the same strict host list and the default port; an `http://` origin is refused. A device on the WiFi is stopped by the WiFi password, not by these checks. A TCP :4030
  connection whose first byte is not `:`, `#`, `0x06` or `K` (the Celestron probe `Ka` of Stellarium Mobile) is closed (a web page cannot fetch it).
  At most 2 WebSocket and 2 TCP clients.
  Iris pings each WebSocket client every 5 s and closes one that sent no frame for 12 s (a locked phone),
  so its slot and arbiter state free in about that time instead of after the TCP keepalive.
  Status pushes (`core/Push`, `net/Ws`, `app/push.js`): the page holds no HTTP polls. It names the topics it shows in one
  text frame, `{push info,mnt,cam,ses}` (info and mnt on every page; camera, session, guide and solve on Camera; focus and
  autofocus on Adjust; saved networks, SD card and catalog on their Settings tabs; nothing while hidden), and Iris
  sends each topic's GET body as a binary frame `<topic> <json>` at once, when it changes (checked every second; info's
  `staRssi` jitter does not count) and at least every 10 s; `mnt` (`GET /api/mount`: `{"xu","ra","dec","age"}`,
  Iris's own last `:XU#`, `:GR#`, `:GD#` replies without `#` and the ms since that `:XU#` reply) goes right after each
  fresh reply pair and otherwise every second even unchanged (a heartbeat: its growing `age` tells a deaf Motus from a quiet one; the page's 4 s stale rule counts it
  plus the time since the frame came), and while it comes the page sends no `:XU#`/`:GR#`/`:GD#` polls (a tap's own
  `:XU#` read before a start stays; an Iris build without the topic, or 5 s without a frame, gets the old polls); one frame per httpd work item, never while LX200 replies
  wait, each send waiting at most 100 ms (nothing taken: next round; part taken: the client is closed); the guider's
  state is read only if its mutex is free. LX200 replies stay text frames and an unsubscribed socket (a v0.17 page) gets
  no push. A page that gets no push, or none for a topic for 25 s, polls the GET routes as before; after its own POST to
  a route it ignores that topic's pushes until 1.5 s after the answer. Update progress (`/api/update`,
  `/api/motus/...`) stays on HTTP polls.
- **Activity banner (`GET /api/jobs`, push topic `jobs`, `POST /api/jobs/cancel`).** One strip above STOP lists what
  Iris runs: `{"jobs":[{"kind":"light|dark|restack|iris|motus|all|catalog|check","state":...,"cancel":bool,...}]}`
  (`core/Jobs`, built from the status accessors of `hw/Session`, `net/Update`, `hw/MotusUpdate`, `hw/Catalog`; `jobs` is
  on every page). `cancel` says whether the job is still before its safe point; `POST /api/jobs/cancel {"kind":...}`
  (restack, iris, motus, all, check) stops it, or answers `409 notnow` (past that point) / `409 nojob`. The rules
  (`cancelVerdict`): an Iris update only before its first OTA write, a Motus update until Motus enters its loader
  (the cancel and that hand-over meet under one lock), Update all in its Motus download step; a catalog upload never
  (the phone that sends it stops it). A session or dark run stops through its
  own `POST /api/cam/session {"stop":true}`. The page confirms every stop (Stop / Keep going).
- **One controlling phone (m12, `core/Prime`, `net/Prime`, `app/prime.js`; design `plans/m12-prime-phone/design.md`).**
  The first page to open `/ws` with a phone id (`/ws?id=<16 hex>`, kept per origin in `localStorage` `oac-pid`) becomes
  the prime phone, stored in NVS (`prime`); until then every client controls. Other pages watch:
  - They read every GET and push, press STOP (`:Q#` on the WebSocket, a directional `:Qx#` is dropped; `POST /api/stop` without a socket, the docked
    STOP's `{"stop":true}` on `/api/guide`, `/api/cam/solve`, `/api/focus/auto`, `/api/focus`), and may tap
    Take control.
  - Every other POST answers `409 notprime` (`http::controlAllowed` in `readPost` and on the upload routes). The
    signed Iris image upload (`/api/update?...`, the built-in `/update` page) is open to every phone, so a broken page
    never locks Iris.
  - Their other LX200 commands are answered by the arbiter in their own shape (`:MS#` `1Not in control#`) before
    anything sees them (`prime::watchCmd`, a default-deny read list).
  - GETs that take something are control too: the live view (`GET /stream?id=`), `/api/cam/frame?img=1`, lease renewals.
    A tool's such GET (no `Origin`) sends `X-OAC-Tool: 1` (a navigation, an `<img>` or a cross-site page cannot set it).
  - Watchers hold at most one of the two WebSocket slots, so the prime always gets one.

  Takeover: `POST /api/prime {"take":true}`. With the prime's socket live (open, or closed under 5 s ago), the prime
  page gets a prompt (Keep control / Hand over) and the request hands over after 30 s without an answer; with no prime
  socket it hands over at once. The requester keeps its request by polling `GET /api/prime`. A handover kicks the old
  prime's sockets (its held runs end) and lapses its leased runs. Clients without `Origin` (tools, the self-test), TCP
  :4030 and the USB console always control; each Stellarium move or Sync shows on the prime page with Stop (push topic
  `prm`). No endpoint ever gives the stored id. It coordinates people at one rig, not access control. Motus's LCD is
  never gated; refusing LX200 moves during an LCD move is a later task.
- **First run and default WiFi (D7).** With no hotspot stored, the own access point comes up at once
  as **`OAC-Iris`**, password **`oac12345`**. Join it, open `https://192.168.4.1` (or
  `https://oac.local`; the browser warns once about the certificate) and change the password on the Network page (the app shows a banner while the
  default is still in use). The phone hotspots are added, removed and reordered there too
  (`GET`/`POST /api/wifi`; passwords never leave Iris).
- **Phone updates (`/api/update`), signed images only.** App and Iris ship in one image
  (`firmware/iris/tools/embed_app.py`, a PlatformIO pre-script, gzips `app/` into a generated header at every build:
  `tools/app_bundle.py` turns the ES modules into one script and puts it, with `style.css`, inline into index.html: the
  whole page is one request (Iris has few sockets); the other languages stay `lang/<code>.<hash8>.js`, loaded on
  demand, immutable; index.html is no-cache (revalidated on every open, a 304 of a few bytes, so a
  cached page never outlives Iris's, even after a rollback), manifest.json and the icon are cached 7
  days; every file has an ETag (SHA-256 of its raw bytes) and answers If-None-Match with 304; `/api/info` `"page"`
  carries the build fingerprint the bundle also holds, and `app/fresh.js` refreshes a shell from another build once
  (a second guard); an unknown `/app.*.js` gets a stub that does the same; both retry and then show "Could not load the
  page from Iris" with a Reload button instead of reloading blindly, and an inline watchdog in index.html shows the
  same message when the script has not started within 8 s; a language file that fails is retried under a new URL
  (`?r=n`), then a banner says so), published
  as the GitHub release assets `iris-firmware.bin` and `iris-firmware.bin.sig`. Release images are built only by GitHub Actions
  (`.github/workflows/release.yml`, from the tag) with `tools/build_release.sh`: a clean `git worktree` export with
  `-DOAC_RELEASE`, which stops the build (`#error`) if a git-ignored local config (WiFi passwords, a personal
  controller setup) is present; build paths are stripped and every image is leak-scanned before it is uploaded and
  again before it is signed locally (`docs/releasing.md`).
  - *Signature.* The release step signs the image with an Ed25519 key that never enters the repo
    (`tools/sign_release.py`, wiki Updates "Releases", `docs/wiki/Updates.md`): the `.sig` is `<version>:<128 hex digits>`, the Ed25519 signature
    over SHA-512("oac-iris " + version + NUL + SHA-512 of the whole `.bin`). The tool takes the version from the
    image's own marker (`OAC_IRIS_VERSION=...`, `core/Version.hpp`), so the version cannot be swapped. Iris
    hashes every image while it writes it to the OTA slot and selects the slot only when the signature checks out
    against `cfg::kReleasePubKey` (`core/ImageSig`, verify only, after TweetNaCl, public domain); an unsigned or
    wrongly signed image is refused (`signature`, `nosig`) and the old image keeps running (the Update library writes
    the image's first 16 bytes only at the end, so a refused one is never bootable).
  - *Motus images.* `motus-robin_e3-firmware.bin` (the app) and `motus-robin_e3-full.bin` (loader + app) are signed with
    the same key over SHA-512("oac-motus " + version + NUL + SHA-512 of the file) (same `.sig` format; the version is
    the release's, from `Version.hpp`), so an Iris signature never passes for a Motus image or the other way round.
    Iris checks the app's signature before it installs it, and the OAC loader checks it again before it commits
    it (below); `tools/installer.py --release` verifies the full image before it flashes it.
  - *No silent rollback.* An image whose signed version is not newer than the running Iris (an older release with
    known bugs, or a reinstall) is refused (`older`) unless the request says so (`"downgrade":true`, upload
    `&downgrade=1`); the page asks the user first and names both versions. A downloaded release's signed version
    must also match its tag. Hardware anti-rollback (the IDF secure-version eFuse) is not used: burning eFuses cannot
    be undone (backlog follow-up only).
  - *From GitHub (online).* With the station joined to a hotspot (the only way out; the access point alone has no
    internet) `POST /api/update {"check":true}` reads the latest release's tag from github.com's redirect of
    `/releases/latest`, and `{"github":"latest"}` or `{"github":"vX.Y.Z"}` downloads `/releases/download/<tag>/`
    `iris-firmware.bin.sig`, then the `.bin`, over HTTPS (the IDF certificate bundle; Iris has no clock, so
    certificate dates are not checked) in a task of its own; `GET /api/update` reports the phase (idle, checking,
    downloading, verifying, done, failed), current and latest version, bytes, `internet`, `quiet` and `rebooting`.
    No GitHub API (no JSON, no rate limit). The download takes one socket from the httpd pool. A release from before
    signing (v0.12.0 and older) has no `.sig` and cannot be installed (`nosig`). Only `vX.Y.Z` tags are firmware
    versions: when the redirect names any other tag, the newest `vX.Y.Z` among the links of the releases Atom feed
    (`/releases.atom`, `core/UpdateApi` `TagScan`) is the latest instead.
  - *Background check.* The loop starts a check (`update::tick`, the same job, silent: it sets `latest`/`newer` and
    never touches the page's phase or error) on each new hotspot connection and then every 6 h while joined; a failed
    check is tried again after 10 min, a busy outbound slot after 30 s (`core/UpdateApi` `OnlineTimer`). It never
    installs. `GET /api/info` carries `"newer":"vX.Y.Z"` (else `""`), so the page shows a banner and a dot on
    Settings > Update. It also carries `"motusOld"`: Motus (its `:XNV#`) is older than this Iris or than that
    latest release, so the banner ("Motus firmware update available") stays after an Iris-only update or an upload
    until both match.
  - *Update all.* One job of Iris (`hw/MotusUpdate` `Job::All`; the page's **Update all**, `POST
    /api/motus/update {"install":"all"}`, the console's `update all`) takes both parts to the channel's latest release,
    Motus first. Both images are downloaded and checked before anything changes: the Motus image first (PSRAM,
    then `/OAC/FIRMWARE`), then the Iris image streamed into the inactive OTA slot, signed but not selected
    (`net/Update` `stage`: the Update library still holds its first 16 bytes, so it is not bootable; staged last so its
    4 KB internal sector buffer is not held through Motus's TLS sessions). Then the Motus install (settings backup,
    loader, until `:XNV#` reports the new version), then `update::select()` selects the slot and Iris restarts
    once the mount is quiet. A part already on the release is skipped (`core/MotusFw` `allPlan`); one ahead of it
    goes back only with `downgrade`. Any failure before the restart drops the staged image: Iris stays as it was
    and Motus can be retried. Mixed versions stay allowed both ways. `GET /api/motus/update` reports it as
    `"all":{phase,step,steps,name,percent,iris,motus,error}` (steps `iris`, `motus`, `install`, `restart`).
  - *From files (offline).* The Update form and the built-in page `/update` (a broken app page never leaves USB as
    the only way back) take both files: the body is the `.bin`, the `.sig` text goes in the query
    (`?target=app&sig=<version>:<hex>`); a request without it, or an older version without `downgrade=1`, is refused
    before the body is read.
  - *Gate.* An update (upload or GitHub install; a check is always allowed) is refused (409 `mount busy`) and its
    reboot waits while the mount is not quiet: a client command pending, a motion command in the last 5 s,
    Motus's `:XU` state moving (GoTo, park, home, manual slew), Iris's focus or autofocus moving, or
    an imaging session. One image at a time (409 `busy`). An upload slower than 120 s in all is dropped. A refusal
    sends its reply, then a FIN, then reads and drops at most 64 KB of the body; a big body refused late can still
    end in a reset, so the page asks `GET /api/update` (`quiet`, `current`) before it uploads and stops on its own.
    A catalog upload also refuses an install (409 `busy`): the reboot would cut it.
- **microSD (`/api/sd`).** The board's slot on SDMMC 1-bit at 40 MHz, mounted at `/sd`, never formatted on its own. One
  priority-1 task on core 0 owns the card (above the idle task, which halved its throughput when they shared a
  priority): it probes every 3 s (no card-detect line), mounts, counts free space and
  formats, so a slow card never holds the loop or the server task; `GET /api/sd` returns its cached
  `{present,sizeMB,freeMB,busy,error?}`. `POST /api/sd/format` with `{"confirm":"format"}` queues a FAT32 format
  (202, `busy` until done; 409 while busy or during an imaging session, 503 with no card); it TRIMs the whole card, so it
  may take a while on a big card. FatFs here has no exFAT, so a new card over 32 GB shows `"error":"unformatted"`
  (after 3 failed mounts in a row) until it is formatted.
  - *Folder check at every mount* (boot, card inserted, after a format; `core/SdCheck`, the SD task before the card is
    published as mounted, so nothing else touches it yet). First the layout: a card with the marker `/OAC/LAYOUT` is
    Iris's; without it, everything under `/OAC` is scanned and only what Iris makes may be there
    (`NIGHTS/<night>/{STACKED/<run>.jpg, RAWS/<run>/, DARKRUNS/<run>/}`,
    `DARKS/*.fits|*.txt`, `DARKS/RUNS/<run>/`, files in `CATALOG`, `FIRMWARE`, `BACKUP`, `LOGS`, `boot-check.txt`, `*.part`; run folders' own files
    are not looked into; nothing outside `/OAC` is looked at). Anything else (an older layout's `SESSIONS`, `SHOTS`, `RAW`,
    `STACK`, `DARK`, another tool's files), or a folder that cannot be read, makes the layout unknown (the scan stops
    after more than 8 such entries): nothing is written, not even the folders or `boot-check.txt`; `sd::writable()`
    stays false, so every writer (sessions, re-stack, darks, catalog uploads, Motus update
    downloads and backups, deletes) refuses with `"layout"`, while reads go on (`sd::mounted()`: solves, catalogs,
    lists, downloads, backups, the Motus image). The phone offers Format (the format below) or Use anyway
    (`POST /api/sd/layout {"confirm":"use"}` -> 202: the marker first, then the check as Iris's card; a marker that
    cannot be written leaves it unknown with `"error":"marker"`; 400 invalid, 403 origin, 409 busy | notpending, 503
    nocard). The unknown entries stay untouched and are never listed. An empty card (a fresh format) or one holding only
    Iris's files gets the marker at once (a failed write: `"error":"marker"` too). No
    migration of older layouts: nothing is renamed or moved at mount (decision 2026-12-07). Then the expected tree
    `/OAC`, `/OAC/NIGHTS`, `/OAC/DARKS`, `/OAC/CATALOG`, `/OAC/FIRMWARE`, `/OAC/BACKUP`, `/OAC/LOGS`: a missing folder is
    made (a file in its way is an error, left as it is); leftover `*.part` files (the catalog's) in `CATALOG`, `DARKS`, `FIRMWARE`, `BACKUP` (never `/OAC` itself) are
    removed (at mount no writer can hold one, and Iris has no clock to compare dates); a catalog swap cut by a
    power loss is finished or undone (`stars.bin.old`); a run folder in a night's `RAWS` or `DARKRUNS`, or in `DARKS/RUNS`, without its stack
    JPEG (`STACKED/<name>.jpg`; a dark run's in its folder) or FITS (`<name>.fits`, old form `stack.jpg`/`stack.fits`)
    is listed, never removed. Nothing is ever deleted. The result goes to `/OAC/boot-check.txt` and into
    `GET /api/sd` as `"check":{"state":"unknown|errors|repaired|ok","created","removed","restored","unstacked",
    "errors","strangers","sessions":[...],"foreign":[...]}` (`foreign`: the first unknown entries). A card that answers
    but does not mount is never formatted on its own: `"check":{"state":"unreadable"}` and the page offers the Format
    (with its confirm).
  - *Temperature log* (`hw/TempLog`, `core/TempLog`; m30). The loop task samples every 10 s at the die timer: the ESP32 die
    (`temperatureRead()`, loop task only) and the camera NTC (`camtemp::read()`, only when trusted, else none) with the
    SNTP UTC seconds (0 before the clock is set) and the uptime. The newest 2160 samples (6 h, 12 bytes each) live in a PSRAM
    ring under a mutex; each sample also goes into a 12-deep queue (a full queue drops its oldest and counts it) to a
    writer task (core 0, idle priority + 1, a 4 KB stack in PSRAM: it never touches flash, so no permanent internal RAM) that appends one line through `sd::job`, only while `sd::writable()`, to
    `/OAC/LOGS/TEMP_<yyyymmdd>.csv` (UTC date of the sample; `TEMP_NODATE.csv` with no clock): header
    `utc,uptime_s,chip_c,camera_c`, `utc` as `YYYY-MM-DDTHH:MM:SSZ` (empty with no clock), `camera_c` empty with no
    reading; the file is opened and closed per line (a pulled card loses one line) and a file that does not end in a
    newline gets one first (a torn last line; readers skip a line that does not parse). No card: RAM only.
    `GET /api/temps` (read-only, open to every page): `{"step":60,"now":<utc s of the end of the current UTC minute>,
    "chip":[45.2,...],"cam":[null,23.4,...]}`: 360 one-minute slots of the 6 h before `now` (slot i covers
    `[now - (360 - i) x 60, +60)`), oldest first, one decimal, `null` = no clocked sample in that minute (camera
    absent or untrusted, or a power-off: the chart shows it as a gap); no clock yet: `{"step":60,"now":0,"chip":[],"cam":[]}`.
    The slots are placed by time and are the means of the 10 s samples that have a clock (`core/TempLog slotMeans`;
    samples without one stay out of the chart and in `TEMP_NODATE.csv`; ~2-5 KB, so the httpd task is not held by a 25 KB
    reply; the ring and the card CSV stay at 10 s). Across a reboot: when the clock first becomes valid the loop gives
    this boot's earlier samples their time (`Ring::stampClock`: now - (uptime now - uptime then)), and the writer task
    (once, when the card is writable) reads the tail of today's and, if the window reaches back, yesterday's
    `TEMP_<yyyymmdd>.csv` (the last ~86 KB through `sd::job`, PSRAM buffers), takes the rows of the last 6 h older than this
    boot's first sample (`core/TempLog csvRows`, a torn or unparsable row is skipped) and puts them in the ring before it
    (`Ring::prepend`, the oldest drop when the ring is full). The ring is copied under the
    mutex into a second PSRAM buffer (the loop's push never waits for it: a busy mutex skips the ring push, the card still gets the sample), then sent in 1 KB chunks (never built whole in internal RAM). The files
    API lists and downloads `OAC/LOGS` (`text/csv`). An image older than this one treats `/OAC/LOGS` as a foreign
    folder (Format or Use anyway on the phone) only on a card without the `/OAC/LAYOUT` marker: a marked card skips the
    scan, and the marker is written for every empty or Iris-only card. `TEMP_NODATE.csv` collects every boot with no clock
    (own access point only): the `uptime_s` column going back down marks a reboot.
  - *The nights tree* (`core/Nights`; v0.21). Every name is UTC; the night is the local date of the evening, from
    10:00 local solar time (`nightOf`: the date of `utc + lon/15 h - (12 h - cfg::kNightSwitchBeforeNoonH)`, the
    longitude Iris reads from Motus with `:Gg#` at boot and after a client's `:Sg`), noon to noon UTC with no
    site; a run's night is decided at its start (the site goes into its request). The clock: the phone's `time` in the POST, else Iris's SNTP clock, else none: `NODATE` and `S<nnnn>` heads
    from one counter (scanned at mount over NODATE's RAWS, STACKED and DARKRUNS, and DARKS/RUNS). `x` is the gain, `n` the count; a
    single shot (the Camera page's camera button) is a session of one frame, `n1`: there is no shots folder.
    ```
    /OAC/NIGHTS/<YYYY-MM-DD|NODATE>/STACKED/<base>.jpg                     the stacked JPEGs (nights stackJpg)
    /OAC/NIGHTS/<night>/RAWS/<base>/       <base>_001.fits ..., <base>.fits, <base>.txt (named as its JPEG)
    /OAC/DARKS/<exp>s_x<gain>_b2ispB_<notemp|t<C>>.fits + .txt               master darks, shared by every night (mode and temperature keys)
    /OAC/DARKS/RUNS/<base>/                 a dark run: the same with <base>.jpg in it (preview; a stack FITS only when the master was kept, else it is in DARKS)
    /OAC/NIGHTS/<night>/DARKRUNS/<base>/   an older Iris's dark run (read, listed, deleted, re-stacked; never written or moved)
    <base> = <target>_<exp>s_x<gain>_n<count>_<yyyymmddhhmmss>   (core/Session sessionId; NT, auto<exp>s, DARK; S<nnnn> with no clock)
    ```
    The target is cut to `[A-Za-z0-9-]`, 16 at most (`NT` is refused: it names no target); the exposure text is the
    requested one (`0.5`, `20`; an Auto session's the locked one, `auto50s`, so its folder is made at the lock). Folders
    made before the base names (`<HHMMSS|Snnnn>[_<TARGET>]_<exp>s_x<gain>_n<count>` with `0001.fits`, `stack.jpg`,
    `stack.fits`, `session.txt`) are read as they are: `core/Nights` `parseLeaf` takes both forms by the end of the name,
    `runFile` names a folder's files by its form (the writers and every reader use it); old names were
    filed noon to noon UTC (an HHMMSS head is dated that way). Inside a night runs
    sort newest first (a new name by its UTC time, an old one by the time since noon UTC); NODATE sorts above
    every date. The session text starts with key=value
    lines (`mode=custom|preset|auto`, `type`, `target`, `exposure`, `exposure_set`, the Auto probe and lock, `gain`,
    `count`, `start_utc`, `night_noon_utc` (with a site only when the location setting lets the longitude out, from that
    longitude), `start_local` with the page's offset, `target_name`, `site_lat`/`site_lon`
    only as the location setting allows, `mount_ra`/`mount_dec` when fresh, `camera` (eyepiece|finder), `optics`,
    `iris`, `motus` (its `:XNV#` version)), then the human log, then the end keys
    (`frames_saved`, `end_utc`, `end_reason` = `done`, `cancel`, `nudge` or an error token, `end_local`, `guide_rms`
    RA/Dec/total arcsec over the guider's last `guide_rms_n` corrections (at most 60) or `none`, `sat_max_pct`,
    `sat_frames` over 1 %) and the stack's (`dark` or
    `master`, `frames_kept`, `stack`); a re-stack appends a block starting `restack=` (a reader takes the last value of a
    key).
- **Star catalog (`/api/catalog`, `hw/Catalog`, `core/Catalog`, `core/Tycho`).** The plate solver's
  `OAC/CATALOG/stars.bin` lives on Iris's card only (never Motus). Tycho-2 is CC BY-NC 3.0 IGO data (credit
  Høg et al. 2000, CDS), not under the code's licence, and the project never ships or redistributes it: the phone
  page downloads it and builds the file (below), or the user uploads or copies one made on a PC with
  `make_catalog.py`. Iris itself builds nothing (since 2026-12-22). Every write goes to `stars.bin.part` through SD jobs, is checked (the header's layout must add up
  to the exact file size) and hashed (SHA-256) on the way in, then swapped in (`stars.bin` -> `.old`, `.part` ->
  `stars.bin`, `.old` removed) with a sidecar `stars.bin.sha256` (hash, size, date; a later card-reader copy is not
  mistaken for it). A page-built file hashes the same as a PC build with the same defaults.
  - *Build* on the phone page (`app/catwork.js` in a Worker, `buildCat` in `app/net.js`; design
    `plans/m29-phone-catalogs/design.md`), only on the user's tap and a yes: while the card has no good catalog,
    `GET /api/info` says `"catMissing":true` and the page shows a banner offering it. About 150 MB from VizieR with the
    phone's internet, in parts (ranges of TYC1) kept in IndexedDB until the upload is through, so a reload goes on from them; the same
    bytes as `make_catalog.py`, a minimum count, then the upload below. One build or upload per browser
    (`BroadcastChannel`), and none while another phone uploads.
  - *Upload* `POST /api/catalog/upload?offset=&total=`: the phone sends the file in 64 KB pieces, in order, one request
    each; the httpd task receives and writes one piece, so a WebSocket STOP waits at most one piece (not 16 MB).
    Offset 0 starts over; a piece out of step is 409 `offset`; the last one swaps the file in. An upload with no piece
    for 30 s no longer counts (its `.part` goes at the next start or mount).
  - *Interlocks.* An upload starts only with no session, solve, format or firmware update running (the finder's
    automatic guide loop uses no card and runs beside it). While it runs,
    sessions, re-stacks, solves, formats and firmware installs are refused (409 `busy`). `GET /api/catalog` → `{"card","present","stars","bytes","mag","source",
    "sha","phase":"idle|upload|done|failed","got","total","piece","error"?}`; since v0.21 also `"what":"stars|objects|ids"` (the file the
    job is about), `"objects":{"present","count","bytes","source","sha","time","ver"}` and `"ids":{"present","stars"}`.
  - *Tycho IDs* (v0.21, `stars.ids`): a 16-byte header (`OACTYCID`, version, stars) and one u32 per `stars.bin` record
    in the same order, `TYC1 << 17 | TYC2 << 3 | TYC3` (0 = none), 8.0 MB for 2,008,703 stars; written by the same
    build (Tycho ID as the last sort key, so `stars.bin` hashes as before) and uploaded after its `stars.bin`. Any
    `stars.bin` swap removes the old one first; it is used only while its count matches. Upload `?file=ids` (409 `count` when its header does not count `stars.bin`'s
    stars).
  - *Object catalog* (v0.21, `objects.bin`, `core/Objects` reads it; `app/catwork.js` and `firmware/iris/tools/make_objects.py` build it, the same bytes):
    OpenNGC (CC BY-SA 4.0, by Mattia Verga and contributors) pinned to release v20260501 (`NGC.csv` and `addendum.csv`
    from raw.githubusercontent.com; `NGC` in `catwork.js` and the tool's URLs change together).
    Uploaded (`?file=objects`, every record walked as it arrives); the builders refuse fewer than 10,000 objects. A 40-byte header (`OACNOBJ1`, version 2, objects, bytes, source text), then one
    variable record per kept row (v2, little-endian, offsets in bytes): length u8 @0, RA u32 in 0.01 s @1, Dec i32 in
    0.1″ @5, magnitude i16 (V, else B) in 0.01 @9, major axis u16 in 0.1′ @11, minor axis u16 in 0.1′ @13, SurfBr i16 in
    0.01 mag/arcsec² @15, type u8 @17, Messier number u8 @18, then the id (`NGC 224`) NUL @19 and the common names; a
    missing mag or SurfBr is 32767, a missing axis 0. Integers only, so Python and JavaScript agree; the raw OpenNGC values are
    stored and the phone derives a missing SurfBr itself. Version 1 (15 fixed bytes: no minor axis, no SurfBr, type @13,
    Messier @14, id @15) is still read, for search only; only v2 is written. NonEx rows and
    rows without a position are dropped; Dup rows keep their id but lose the Messier number. 14,023 objects, 390 KB.
    Never committed (the test fixture rows are made up). The header is written last, then the whole `.part` is walked
    and hashed before the swap; every read walks the records with bounds checked.
  - *`GET /api/objects?q=&limit=1..50`* (net/Files worker, 8 KB SD jobs; `q` 1..32 letters, digits, space and
    `' - . & +`): rank 0 an exact id, `M<n>` or whole common name, 1 a prefix, 2 a substring; then brightness, then file
    order -> `{"ok","total","results":[{"id","m"?,"type","ra","dec","mag"?,"size"?,"names"?}]}` (J2000 degrees). 404
    `noobjects`, 503 `nocard`/`busy`/`lowmem`.
  - *`GET /api/objects?raw=1`* (m22): the whole `objects.bin` as a worker download (`application/octet-stream`,
    `ETag: "<sha256>"` when the sidecar knows it, `Cache-Control: no-cache`, 304 on a matching `If-None-Match`; 404
    `nocatalog`, the card refusals as the other routes); the phone filters and lists on its own. `GET /api/catalog`
    `objects.ver` is the file's header version (1 or 2, 0 absent).
  - *`GET /api/stars?ra=&dec=&r=`* (J2000 degrees; `core/Stars` over the solver's tile reader, `stars::search`, one SD
    job for `stars.bin` and `stars.ids`): the 300 brightest stars to magnitude 11 within `r`, capped at the RAW frame's
    full diagonal at the optics scale and at 5°; `&wide=1` skips that field cap and goes to 10° (a cone over `kMaxTiles`
    shrinks x0.7, up to 4 times, `stars::searchFit`) -> `{"ok","ra","dec","r" (the radius used),"ids","count","stars":[{"ra",
    "dec","mag","tyc"?,"name"?}]}`. `name` is an IAU WGSN proper name from `core/StarNames.inc` (449 names of the
    2022-04-04 list, which ships: facts, credited in THIRD_PARTY_NOTICES), matched to the nearest unnamed star within
    120″ and 1.5 mag. 404 `nocatalog`, 500 `catalog`/`tiles`.
  - Since v0.21 a `stars.bin` whose band table or tile ranges do not add up fails the solve and the cone with `catalog`
    instead of being read on.
- **Camera (`/api/cam`, live view `GET /stream`).** esp32-camera from the Arduino core (Apache-2.0), sensor detected at
  init (OV5640, OV2640, OV3660 and the driver's others), JPEG, two frame buffers in PSRAM sized for the sensor's
  largest frame. One camera task on core 0 owns the sensor (the esp32-camera driver's own capture task runs on core 1, `CONFIG_CAMERA_CORE1`, away from WiFi and lwIP, and the driver grabs with `CAMERA_GRAB_WHEN_EMPTY`: no capture while nobody reads frames, the live view drains the stale pair on start, autofocus drops two frames): init (at boot; after a failure only on
  `POST /api/cam {"init":true}`), settings, frame grabs and the MJPEG live view. The live view
  (`GET /stream` on the page's HTTPS port, `multipart/x-mixed-replace`) is answered by the camera task on the request's own
  session, not the httpd task (the request is left as an async one, which takes one of the page's sockets), so a slow viewer
  (dropped when a frame has not gone out within 2 s) never holds up a page, a WebSocket STOP or the loop; one viewer,
  another connection gets 503. The separate :81 server and `streamPort` are gone. `GET /api/cam` reports sensor, frame size, quality, exposure, gain, flips, viewer and
  `ntc` (the camera temperature sensor's setting, On by default, and its trusted reading, `hw/CamTemp`: a pin probe and 30 s of steady values first, else `c` null); `POST /api/cam` changes them (202, applied
  between frames; an `ntc`-only body is applied at once, also during a session, and never claims the camera). There is no capture route (v0.21.x): a single shot is an
  imaging session of one frame (`POST /api/cam/session` with count 1, below). No camera, or a failed init: `ok:false`,
  everything else works. The frame size and quality in `/api/cam` are the live view's only.
- **Photo rule: the session RAW mode.** Every photo Iris keeps (session frames and stacks, single shots included;
  dark runs and masters) uses the session RAW mode by default in the code, never a setting: hardware 2x2 binned ISP
  RAW set B, 1280x948, 8-bit (ruling 2026-12-09). A full-resolution mode, when added, is its own mode key. The guide
  loop, Frame loop and plate solve keep the full 2560x1920 SNR RAW frame (they keep no photo). A limit that keeps a
  photo below the sensor's 2592x1944 / 10 bits is reported, never silent. OV5640 limits on this board (bench
  2026-11-30): the sensor is 2592x1944 with a 10-bit ADC, the esp32-camera driver caps it at 2560x1920 (QSXGA; the
  DMA must receive exactly the frame's bytes, which the vendored driver's size override sets for 1280x948), and the
  DVP bus has 8 data lines (sensor D9..D2), so RAW is 8-bit. A RAW10 mode packed over two DVP bytes was not tested.
- **Imaging sessions (`/api/cam/session`, `/api/cam/stack`, `/api/cam/file`).** Long RAW exposures to the card,
  then a stack (`hw/Session`, math in `core/Session`, `core/Stack`, `core/Fits`).
  - RAW: the driver has no `PIXFORMAT_RAW` on the S3, so the camera task re-inits it in GRAYSCALE (one byte per pixel).
    Sessions, single shots and dark runs use the binned set: `FRAMESIZE_HD` with the vendored driver's size override
    (1280x948), two 1.2 MB frame buffers, sensor 2x2 hardware binning and the ISP's RAW mode with defect-pixel cleanup
    only (set B, `OACMODE` `b2ispB`; Bayer GRBG, measured with the sensor's colour bar pattern on bin2 + set B; the
    full-resolution SNR RAW reads BGGR); each frame is copied
    out of the driver's buffer before it is saved. The guide loop, Frame loop and plate solve keep the full-resolution
    setup: GRAYSCALE at 2560x1920 with one 4.9 MB frame buffer and SNR RAW (`0x501F=4`: no ISP lens correction, colour
    gains or defect correction), sensor window 2560x1920 at (32,16) (SNR RAW skips the ISP crop), 2556 columns kept (the
    window's last 3 are invalid). At the finder the guide loop (v0.22) narrows that window to its 1280x960 middle at (672,496), same
    phase and scale, with two 1.2 MB buffers through the size override (cadence = exposure, a quarter of the star search;
    a window that does not start falls back to the whole frame for that loop). Both: black level calibration off (with it on, the black level and the clip point moved
    between runs and faint pixels clipped to 0, cause unknown; off, the raw black sits at about 67 ADU), no flip or
    mirror (they move the Bayer phase).
  - Exposure: SYSCLK is 10 MHz, a line is HTS/10 us (2844 -> 284.6 us, bench: VSYNC every 560.1 ms at VTS 1968).
    Exposure (0x3500-02, whole lines) up to 32759 lines, VTS (0x380E/F) 8 lines more (the sensor saturates VTS at
    0x7FFF), HTS stretched to 8191 past 9.3 s: 0.01 to 26 s (26.8 s is the maximum at this clock). Frame timing
    measured on the bench equals VTS x line (1, 2, 4, 8 s); the level rises with exposure until the 8-bit clip. With two
    buffers a binned frame takes its exposure: the card write (a 2.4 MB binned frame in about 1.3 s) overlaps the next
    exposure (the one-buffer full-resolution setup kept every other frame and added a ~5 s write of 9.8 MB). Frames are
    dropped for `cfg::kSessionSettleMs` (60 s) after the RAW setup: the level above black, light and dark alike, falls
    after the setup (about 20 % in 10 s, 47 % in 54 s; hot pixels too), so early frames matched neither later ones
    nor a dark.
  - `GET`/`POST /api/cam/darks` (`hw/Darks`, `core/Darks`): Create dark frames. The pair list is the Frame presets
    list (v0.21), also the session card's preset picker. `GET` -> `{"state":"idle|running|done|stopped|failed",
    "pairs":"10x1,...","frames":10,"todo","made","skipped"[,"error"],"chk":{"seq","todo","skip","secs","have"}}`
    (`have`: one `1`/`0` per pair in list order, a master there or not; filled by a whole-list check, set when a master is
    written, cleared when the list text changes). `POST`:
    `{"start":true[,"exp","gain","time"]}` (the list, or one pair; `time` names the runs) -> 202 | 409 busy | 503 nocam/nocard; `{"check":true[,"exp","gain"]}`
    -> 202 `{"ok":true,"seq":n}`, its answer in `chk` of `GET ?chk=n` (pairs without a master dark, estimated seconds;
    each phone's check has its own seq and waits its turn, four at most, `core/Darks DarkChecks`; the card is read by
    the module's own task, never the httpd task); `{"stop":true}`; `{"pairs":"10x1,20x4","frames":10}` stores the list in NVS
    (`darkpairs2`, `darkfrm2`; blank pairs = the defaults). The run is an on-demand task with a 4 KB PSRAM stack (it never writes flash; it suspends itself at its end and the
    next start deletes it with `vTaskDeleteWithCaps`), the check and the NVS save are short self-deleting tasks with an
    internal stack, like Optics' saver, created by the request; 503 lowmem when it cannot be created, and then nothing is held) calling `session::start(chain)` for
    each pair without a master dark (one dark run of `frames` frames in `OAC/DARKS/RUNS`, its UTC start the POST's
    `time` plus the time since), under
    `session::holdBegin()` so `busy()` and `active()` stay true between pairs (camera settings wait: 409 session); any stop (`POST /api/cam/session {"stop"}`) ends the
    pair and the run (`holdCancelled`). A dark session that ends early or is stopped is not stacked (no partial master
    dark). `GET /api/cam/session` carries `"pair","pairs","gain"` while a run holds the camera, from the 202 on (`pair` 0 =
    starting), so a run that fails before its first pair still reaches the page.
    `{"check":true,"bench":"short"|"long"}` and `{"start":true,"bench":...}` (m21) work on the sky test's fixed pairs
    instead of the list, which stays as it is, and leave the `have` marks alone.
  - `GET`/`POST /api/cam/bench` (`hw/Bench`, `core/Bench`; m21 sky test, `plans/m21-sky-benchmark/design.md`). `POST
    {"test":"short"|"long","loc":"off"|"fuzzy"|"lat"|"exact"[,"time","tz"]}` -> 202 | 409 `busy` (a batch, dark run,
    session, stack or solve) | 409 `notpointed` (no solve or Centre round under 2 min old within 5' of NPS1 in J2000 with
    no move since, `solve::lastFix`; the last `:XU#` not tracking; or Motus's GoTo/Sync target in `:XU#` changed since
    the fix, an LCD GoTo too) | 503 `nocam`/card/`lowmem` | 400. The batch
    (PSRAM-stack task, as the dark run) checks each pair's master with the session's own pick (missing: `failed`, `err`
    `nodark`, `missing` `"25x2,25x4"`, before any exposure), then holds the camera and starts one session per pair
    (target `BENCH-NPS1`, 10 frames, `bench`, its `loc`, no guiding or dither); each run's text gets a `bench:` end line
    (`end=ok|tracking|cancel|error|retried`, then `meth=oac-bench <ver>`; the run's frames, stacks and EXIF also carry
    `BENCHVER`, `core/Bench` `kBenchVer`, bumped by any change to the test). Tracking lost (the loop's `:XU#` not tracking, or a client move or STOP)
    stops a run still exposing with its frames stacked and starts no further pair. A short test whose stack says
    `SKYERR fewstars` is shot once more (`try` 2; the first run `end=retried` once the repeat ends `ok`, else `ok`: it stays the
    result). The pre-check does not refuse a held camera's guide loop: `holdBegin` takes the hold over the finder's automatic loop, as
    for dark frames. Cancel is the session's stop. `POST
    {"result":{"night","id","meas":{"stars","fwhm","fwhmpx","bg","noise","snr","lim","limmag","sqm","limz","sqmz","am"}}}`
    (`lim` ADU/s, `limmag` and the stack's `sqm` raw, `limz`/`sqmz` the zenith values at airmass `am`, the phone's
    estimate k 0.25 mag; the three null for a run with location Off) (512 B at most; fixed
    keys, finite plain numbers in range or null) appends `bench result: stars=... meas=oac-measure 1` (null as `-`) to
    that run's text -> 202 `{"ok":true,"queued":true}` (the body checked on the httpd task; the append runs later in a
    short task through one `sd::job`, so a STOP never waits behind card work; a run that is missing, has no `bench:` line
    or says `end=run`/`retried` gets nothing, logged; the page re-reads `GET /api/images?group=bench`) | 409 `busy`
    (four results waiting) | 503 card/`lowmem` | 400. `GET` -> `{"state":"idle|checking|
    shooting|done|failed","test","try","pair","n","sessions":[ids],"end"[,"err"][,"missing"]}`.
  - `POST /api/cam/session {"exp":s,"count":1..999,"gain":1..8,"target":"M42","time":"YYYYMMDDTHHMMSSZ","dark":bool}` -> 202
    `{"ok":true,"id":...}`; 409 busy (a session or its stacking, a format, autofocus), 503 nocam/nocard/lowmem (no room for the RAW frame),
    507 space (the frames, the stack and a 32 MB margin do not fit the card's free space; `/api/sd` `freeMB` is counted
    again after each session and stack). `{"stop":true[,"stack":false]}` ends it; frames so far stay and are stacked
    unless `"stack":false`. A stop while stacking ends the stack at its next strip or frame (`failed`, error `stopped`,
    no stack files, noted in session.txt); `POST /api/cam/stack` redoes it from the frames.
    Modes (v0.21, decisions 0001 and 0002 in `plans/archive/camera-page/decisions/`): the body above is **custom**;
    **preset** `{"preset":true,"exp","gain","count":1|10|20[,"target","time"]}` (a Frame preset; Iris checks the pair
    only for the dark advice, never to refuse); **Auto** `{"auto":true,"gain":1|2|4,"count":1|10|20[,"target","time"]}` (count 1: the camera button's single
    shot, any mode, with everything a session does).
    A flag that is not `true`, both flags, Auto with `exp`, `dark` or `stack` with either, other counts or gains: 400.
    Every start may add `"tz"` (the phone's UTC offset, minutes east, -840..840) and `"name"` (the target's common
    name, 1..40 printable ASCII without `"` or `\`), both for the session text only; out of range: 400. And
    `"dither":true` (v0.22, never with `"dark"`): after every 3rd frame (`cfg::kGuideDitherEvery`) the guider moves the
    star toward the next Halton (2,3) point within +-12 sensor px of the run's origin, carried by that frame's correction
    pulse (`Guider::ditherNext`: no second pulse sender, so the Tracking-only, STOP, pause and take-up rules hold); the
    first settled frame after it becomes the reference as measured (a move cut short by DEC backlash is no error and no
    jump) and the polar drift fit starts a new segment there (`DriftFit::cut`: own offset, same slope); the session waits for the pulse
    plus 2 s (30 s at most) and drops the frames that began before the move settled; no guiding, no dither;
    session.txt `dither=on` and a summary line.
    Auto (`core/Session sessionAutoExposure`, `sessionAutoLock`): after the settle one probe frame at 5 s, only its
    median read; exposure = 5 s x (170 - 67) / (median - 67), rounded down to 1, 2, 5, 10, 20 s (a median at
    or below the 67 ADU black: 20 s; 250 or more: 1 s); the sensor is set up again at that exposure, only then is the run
    named and its folder made, two frames are dropped, and the exposure stays locked (FITS, session.txt, the guider's
    timing). The probe never reaches the stack, the guider, the alignment reference or the card. The 202 has `"id":""`
    for Auto until the lock.
    `GET /api/cam/session` -> `{"state":"idle|metering|exposing|saving|stacking|done|failed","mode":"custom|preset|auto",
    "id","dir","exp","count","done","stacked","error"?,"stack":"<dir>/<name>.jpg","fits":"<dir>/<name>.fits","sat":%,
    "over":bool[,"darkAdvice":{"exp","gain"[,"temp"[,"used","gap"]]}]}` (`exp` 0 while metering; `darkAdvice` after a complete
    Auto, custom or off-list preset light session with no master dark of its own temperature step; `temp` the run's step
    with the sensor On, `used`/`gap` the other step's or the `notemp` master it subtracted instead; `fits`: a dark run's master `OAC/DARKS/...`; both "" until written; `sat`: the last frame's pixels at 250 ADU or more,
    percent, `over` above 1 %: the page warns "Overexposed"). Live view (503), autofocus and camera settings
    wait meanwhile (409); a phone update waits like for autofocus; the user's camera settings come back afterwards.
    Mount STOP does not stop imaging (it stops or pauses guiding). The guide loop and the Frame loop count as a session
    here (409 busy).
  - Files (the nights tree above): the id is the run folder's name, the `<base>` above, in its
    night's `RAWS` (dark runs `OAC/DARKS/RUNS`), its JPEG in the night's `STACKED`. `<base>_001.fits ...` (BITPIX 16,
    BZERO 32768, ADU << 8, BAYERPAT GRBG, EXPTIME, GAIN, DATE-OBS per frame when the phone sent a time, OBJECT),
    `<base>.txt` (the key=value head, then settings, registers, timing, per frame: time, mean (the scene's light level), median,
    sd, min, max, zero and clipped counts, hot pixels (median + 20 ADU or more), stars, shift; then the stack's
    alignment, master dark, noise check, mean level and result),
    `<base>.fits` (BITPIX -32, mean ADU / 255, STACKCNT) and `<base>.jpg` (the full binned 1280x948 in
    colour, `core/Stack` `StackLook` as `firmware/iris/tools/stack_jpeg_proto.py`: three reads of the stack FITS after
    the strip loop (one open each, rows in order, 32 a card job, a 48-row ring, ~570 KB with the work block,
    `kMemStackJpeg`): (1) per Bayer phase the hot-pixel
    noise and a background model (medians of 48 px cells over the sensor's valid area, interpolated; skipped for a
    dark), (2) with hot pixels (or pairs) brighter than all but one of their 8 same-colour neighbours by 4 sigma (not a
    star's core: the photosites beside it lit with it) and holes below all but one by as much replaced by their median,
    the model subtracted, the bilinear demosaic's per-channel medians (subtracted: a neutral background; then the white
    balance gains) and the luminance's noise and 99.99 % point, all measured on the full image's valid area, (3) the
    rows: full-size luminance plus the colour per Bayer cell (R, mean G, B less the cell's luminance) in a 5 x 5-cell
    box mean (the prototype's 9 x 9 pixel box, on a grid that stays in the cache), stretched black -2.8 sigma
    (background at 12 %), white at the 99.99 % point; baseline JPEG quality 90, 4:2:0, sixteen rows at a time (`core/Jpeg`, the
    project's own encoder from ITU-T T.81); the phone shows it scaled by CSS). The card's files go out through `net/Files` (below): the Camera page's Last
    stack card links the stack JPEG and FITS and session.txt; Images lists the frames. All card I/O runs as
    jobs in the SD task (`sd::job`).
  - Stacking (its own idle+1 task after the last frame, design `plans/archive/camera/design.md` §5): the frames' k, sigma,
    stars and shifts come from the camera task's live calibration (stars on the calibrated 640x474 star image, 2x2
    cells of the binned frame, inside the sensor's valid area, minus k x the master's binned X, the master check
    dropping dark blobs; translation to frame 1 by pair voting, rounded to even pixels; fewer than 3 stars in frame 1,
    too few agreeing pairs or a shift over a tenth of the frame: zero offset, logged). The stack reads the frames back in
    strips of R rows (R = clamp(2 MiB / (N x 2560), 8, 40), even; `core/MemBudget` `memStackRows`): per frame and strip
    C = L - bias - k x X with the master's rows, the master's hot list repaired (`core/Calib` `calibListRepair`, 4
    unrepaired rows each side), shifted into the N-frame strip buffer (int16 ADU x 16); each strip combined with the
    sigma clip (kappa 3, 3 rounds, floor = the run's temporal sigma; N <= 4 or no temporal sigma: the plain mean; over
    50 frames two passes, each strip's frames read twice); the stack rule (star-safe hot, cold) 18 rows behind the
    combine, per part of up to R rows with its own sigma, the reference frame's stars masked (`calibRuleAdd`). Then the
    float FITS (ADU above the bias), the preview, the colour JPEG, both written as `.part` and renamed once both are
    whole (a failed or stopped stack leaves the run's earlier ones; `core/SdCheck` removes a part a power cut left, or puts it back when a failed swap left it as the only copy). Without a matching master (or a session that did
    not prepare it): no bias, dark or list repair, combine and stack rule only. session.txt: the calibration (k
    range, list repairs per frame), the combiner and `rejected_pct=` (over the sensor's valid area), `repair_hot=`/`repair_cold=`, `bias=`,
    `temporal_sigma=`, step times (`stack: reads ... jpeg ... s`); the FITS two `HISTORY` cards for them besides the
    white balance one. Noise check in session.txt: one-frame temporal noise (frame 1 - 2) against the mean of half
    the frames (odd minus even), expected sqrt(N/2) better. `POST /api/cam/stack {"dir":"<run folder>"}` stacks a
    binned run again: pass 1 reads each frame once (k refitted to today's matching master, sigma, stars and shifts, the
    hot list, the temporal sigma from frames 1-2), pass 2 is the stack above, the run's date from frame 1's `DATE-OBS`; a
    dark run's re-stack makes the master as its session would (the bias from the last `bias=` line of its text, written
    as `OACBIAS`; with none, or fewer frames than the run's name counts, the master is kept; a master already there is
    replaced only by a run strictly newer than the one that made it, its name's UTC start against the master's
    `DATE-OBS`); a full-resolution run is refused `oldrun`
    (503 `lowmem` when the stack buffers do not fit: `kMemStackPsram`, the peak over every N, ~5.8 MB at N = 20, and
    the largest strip buffer as one block; a session is checked for its own N, `memStackPsram(N)`).
  - Master darks: a session with `"dark":true` (cap on, a dark run in `OAC/DARKS/RUNS`) writes IMAGETYP DARK frames and stacks
    them without alignment into `/OAC/DARKS/<exp>s_x<gain>_b2ispB_<key>.fits` (`notemp`, or `t<C>` from the frames' median
    sensor reading in 5 C steps) with a `.txt` (exposure, gain, frames, run, start, bias)
    (`core/Session` `darkName`: the exposure as set in whole lines, so lights and darks of the same request meet; a run with at least as many frames
    replaces it, via a `.part` swap, a failed one leaves none) instead of the run's `stack.fits`; the colour JPEG stays in the run
    folder. A light stack takes the master `pickMaster` picks (its own step, the nearest within 10 C, `notemp`, none)
    (`darkMatches`: float, 1280x948, IMAGETYP DARK, same gain, exposure within 0.5 %, same `OACMODE` and `OACTEMP`) and calibrates
    each frame with it at the frame's own sensor pixels before the shift (above), reading per strip the master rows the
    frames' shifts need (ADU x 256 in PSRAM, R + 64 rows); frames drifting more than 56 rows apart, no memory, or no
    match: not calibrated. session.txt says which. A dark run's frames go through the same combiner raw (no
    alignment, calibration or stack rule; floor = the dark run's temporal sigma), so hits never enter a master; its
    `HISTORY` gives the share rejected. The mean may go below 0 after a dark (kept in the float FITS, 0 in the JPEG).
  - White balance (`core/Stack` `stackWhiteBalance`), the colour JPEG only: the gains, measured above each channel's
    median of the 4x4-binned preview (the JPEG's own blacks are StackLook's full-image medians), a grey-world gain over
    the blocks clearly above the background (R + 2G + B above the medians over 5 sigma: a block
    holds 4 R, 8 G and 4 B pixels, so this pick favours no colour's noise), no channel at 250 ADU raw or more (250
    minus the bias on a dark-subtracted stack), G = 1,
    clamped to 0.25..4; fewer than 20 such blocks (a dark, cap on, an empty field): no change. The optics settings'
    `wbR`/`wbB` (both > 0) replace the measured gains. The FITS data is never changed: session.txt and a second `HISTORY` card (the header
    written again in place, same size) give the gains. The MJPEG live view is the sensor's own ISP output
    and is not white-balanced by Iris (no sensor registers written for it).
- **Card files (`/api/cam/file`, `/api/files`, `/api/images`; `net/Files`, rules in `core/Files`).**
  The phone's Images page, the Camera page's Last stack links and Settings > SD card's folder list reach the card's
  `OAC/NIGHTS` (the nights, their `STACKED`, `RAWS`, `DARKRUNS` and one level of run folders; NIGHTS and a night
  folder hold no reachable files), `OAC/DARKS` (and `RUNS` with one level of dark run folders), `OAC/BACKUP`, `OAC/FIRMWARE` and `OAC/LOGS`, nothing else: card-relative paths of
  `[A-Za-z0-9._-]` parts (1..96 chars, no leading or trailing dot, no `..`), checked after %-decoding. One worker task
  (the old `camfile` task; now a 6 KB stack in PSRAM, as it never writes flash or NVS, logging its low-water mark)
  does every request, one at a time with one more waiting (503 busy beyond that; each holds its httpd session); GETs reach it through `httpd_req_async_handler_begin`, so the httpd task never touches the card and a
  WebSocket STOP never waits behind it; each card step is its own SD job, so session frame writes interleave.
  `session::fileBusy()` (= `files::busy()`) holds a card format and Iris's reboot gate while it works.
  - `GET /api/cam/file?path=` the file at full size in 16 KB chunks (`cfg::kCamFileChunk`, a PSRAM buffer per
    download, 4 KB internal only when PSRAM has none: no standing internal buffer, the RAW re-init needs a ~30 KB
    internal DMA block), always
    `Content-Disposition: attachment; filename="<name>"` (a JPEG too: iOS Safari saves it instead of leaving the page).
  - `GET /api/files?dir=&after=&n=` one page (1..50, default 20) of a folder, names largest first (numbered frames
    newest first). FAT
    keeps no order, so each page reads the whole folder through FatFs `f_readdir` (name, size and date in one pass, 64
    entries per SD job; a stat per name would rescan the folder) and keeps only the page (`core/Files` `Page`, PSRAM);
    the next page starts below the last name. Dates come from FAT and count only when Iris's clock was set (SNTP
    over a hotspot with internet), else `time` is 0.
  - `GET /api/images` (v0.21, the Images page; query keys `offset`, `limit`, `per`, `night`, `group`, each at most once,
    values `[A-Za-z0-9-]`, else 400 `query`): the nights page `?offset&limit=1..5&per=1..10` ->
    `{"total","offset","nights":[{"night","sessions":{"total","items"},"darkruns":{...}}]}`; one group
    `?night=<night>&group=sessions|darkruns&offset&limit=1..20`; master darks `?group=darks&offset&limit=1..20`.
    A run item `{"name","date","target","exp","gain","count","stack","fits","running"}` (two stats, no folder walk: the
    frames are `GET /api/files?dir=<run folder>`), a master `{"name","size",
    "time"}`. Nights newest first with NODATE on top; masters shortest exposure, then lowest gain. One pass per folder
    keeps the first `offset+limit` in order (`core/Files` `Window`); `offset+limit` <= 400.
  - `POST /api/files {"delete":"<path>"}` (a file, or a run folder: that whole run with its stacks) or `{"session":"<run
    folder>"}` (the same; a dark run's master in `OAC/DARKS` stays; a master's own delete takes its `.txt`; a night
    folder the run leaves empty goes too, with its empty group folders, unless a session runs; `"raw":true` with a dark
    run's folder, the page's Delete RAW: the worker checks the run's master dark first and answers 409 `nomaster`,
    nothing deleted, when it is not on the card) answers 202
    and deletes in
    the worker, a file per SD job (FAT rescans the folder for every unlink, so a 999-frame folder takes tens of
    seconds); the routes answer 503 busy until it is done, and `GET /api/files` with no `dir` answers (from the httpd
    task, no card access) `{"busy","deleting","last":"ok|failed|"}` for the page to wait on. A delete starts only when the worker is idle, so it never
    races a download (FatFs file locking is off).
  - Refusals: 409 `writing` for a folder being written (compared with ASCII case folded, as FAT does; the running
    run's folder and its `STACKED` JPEG, `OAC/DARKS` while it stacks, `OAC/FIRMWARE` and `OAC/BACKUP`
    during a controller update, everything during a format; a night stays listable; a guide loop writes nothing;
    `/api/images` refuses by the folder it lists), 503 `nocard`, 400 `path`, 404 `gone`, 403
    `origin` for a delete from another page.
- **Optics (`/api/optics`, `hw/Optics`, `core/Optics`).** Settings > Optics on the phone builds the optics in three
  steps: the telescope (name, focal length, aperture; `tel` 0 = none yet, and then the lists and presets are empty and
  steps 2-3 are disabled), its eyepieces (up to 8, optional apparent field) and Barlows/reducers (up to 6 factors; "none"
  is implicit, index -1, never a list entry), then the presets: a matrix of eyepiece x Barlow cells (prime focus: one
  row, a preset per Barlow with no eyepiece, `e` -1), up to 16, unique, optionally named (23 UTF-8 bytes). The camera
  block keeps the pixel pitch (1.4 um, the OV5640 datasheet), the module lens focal length (3.6 mm default: OV5640
  modules ship 3.3-3.7 mm lenses; the old 1.4"/px estimate implied ~3.7 mm), afocal (default) or prime focus and the
  stack JPEG white balance, and the location setting (`off` by default, `fuzzy` whole degrees, `lat` latitude only,
  `exact`: how much of Motus's site the images and session texts carry, `core/Optics opticsSite`). One preset is active, always of the camera mode's kind (afocal presets have an eyepiece),
  or none (`active` -1: scale 0, so plate solving and polar alignment are refused with `nooptics`, the guider uses its
  calibration's scale and the FITS get no optics cards). Stored as one NVS blob (layout `OPT7`: `OPT6` plus the finder's
  aperture (`finderAp`, whole mm, 0 = not set; the `APTDIA` of every finder preset), an `OPT6` blob migrates with it unset; `OPT6`: `OPT5` plus the
  telescope type, an `OPT5` blob migrates as a mirror; `OPT5` since v0.22: `OPT4` plus
  the location setting, an `OPT4` blob migrates with it off; `OPT4` since v0.21: each preset
  carries its camera position and a finder's focal length; an `OPT3` blob migrates with every preset on the eyepiece;
  an `OPT2` blob from v0.13.0 is read once by `opticsFromV2`:
  the Barlow list without its 1x entries, the eyepiece / Barlow selected then as the only preset, active, stored again),
  written by a short task of its own (never httpd's or the loop's); every task reads a copy under one lock.
  Derived from the active preset: effective focal length (afocal `F x barlow / f_eye x f_lens`, prime `F x barlow`),
  pixel scale `206.265 x pitch / EFL` "/px, the 2556x1920 field, f-ratio, visual magnification, exit pupil (`aperture
  x f_eye / (F x barlow)`) and, with an apparent field, the true field and the eyepiece's field circle on the sensor
  (`2 f_lens tan(afov/2) / pitch`). Warnings (afocal): `pupil` when the exit pupil is over 1.1x the lens opening
  (`kOpticsLensOpeningMm`, ~1.5 mm: light lost, vignetting off the eye point), `field` when the circle is narrower than
  the frame height. Defaults (`opticsDefaults()`): empty, no telescope, lists or presets, only the camera hardware's
  pitch (1.4 um) and lens (3.6 mm); a stored `OPT3` blob is never replaced, there is no reset request. Upgrade: v0.16.0 and older stored the optics only after an edit, so an Iris unit that has earlier firmware's keys in NVS (`nets`, `ssid`, `appass`, `updch`, read before `wifi::begin` writes anything), no optics blob and no `optboot` marker gets `opticsLegacyKit()` (the old 76/700 kit) once, saved at once; a fresh Iris unit stays empty. The first boot writes `optboot` either way, so a later boot never decides again.
  - Removing an eyepiece or Barlow removes its presets and shifts the others' indices; when the active preset goes,
    the mode's first preset becomes active, or none. A camera mode change makes the new mode's first preset active (or
    none). Adding a preset while none is active (of that kind) makes it active.
  - Finder presets (v0.21): a preset's `pos` is the eyepiece (default) or the finder; a finder preset needs its own
    focal length `ffl` (30-2000 mm), which replaces the telescope's in the scale, the solver window, the guide rescale
    and the FITS cards (`TELESCOP` "finder 200 mm", no aperture, so no f-ratio, exit pupil or autofocus ratio). Presets
    are unique by eyepiece, Barlow and position; a finder preset needs no telescope; `measured` is refused on one
    (`finder`: correct `ffl` instead). The active preset's position picks the guide calibration and the Camera page's
    layout (`optics::finder()`).
  - Switching (phone): the Status page's **Optics** chip and the Camera page's Optics dropdown (the mode's presets with their "/px). Every
    change of the active preset (the chip, Use in the preset list, the camera mode, unticking the active cell, removing
    what it rests on) re-reads `GET /api/optics` and refuses with a message while `busy`, else asks in the page's one
    confirm box ("Switch to 12.5 mm + 3x? Pixel scale 0.48"/px, plate solving and guiding use it.") and POSTs only
    after Switch; a removal that moved the active preset says what is in use now.
  - Busy rule (Iris): a POST that changes the active preset's pixel scale or camera position (switch, mode, telescope,
    lens, pitch, an edit or removal under the active preset, `measured`, clear, `posPreset`) is refused with 409 `inuse`
    while an imaging session runs (`session::imaging()`), a solve, Centre or polar run goes (`solve::busy()`) or a guide
    calibration runs (`guide::calibrating()`); automatic guiding restarts with the new position's calibration instead.
  - Consumers: plate solving searches the optics scale +-15 % first (or the last good solve's +-8 % while the optics
    are the same: NVS `slvOpt` tags the stored `slvScale`; an untagged one from v0.13.0 counts while it lies in the
    window), then `kSolveScaleMin..Max` stretched to hold that window (the catalog margin follows the largest scale).
    After a solve 1-30 % off the optics scale the phone offers **Use measured**: `{"measured":"/px}` sets the lens
    focal length that gives it (afocal, active preset only). Guiding converts px to arcsec with the optics scale (the
    calibration's DEC-rate scale stays as `calScale`). Session frames and stacks get `TELESCOP` ("76/700 mm Newtonian", the type after the sizes), `APTDIA`, `FOCALLEN`
    (effective), `XPIXSZ`/`YPIXSZ`, `PIXSCALE` and `COMMENT optics: <eyepiece, Barlow, lens>` (lights only; the optics
    at the session's start; a re-stack copies them from frame 1), session.txt one `optics:` line (names stay out of
    FITS: ASCII only). The live view and autofocus show the full RAW frame's field and scale (not checked: whether
    every live view size shows the whole sensor).
    Light frames and stacks also get the pointing, `OBJCTRA`/`OBJCTDEC` ('HH MM SS.s', '+DD MM SS'; the mount's
    `:GR#`/`:GD#` at the start, JNow precessed to J2000; only when a page showed the mount within 10 s and the start
    time is known), and the site cards `SITELAT`/`SITELONG` (degrees, north and east positive) only as the location
    setting allows (`core/Optics opticsSite`; the latitude is Motus's `:Gt#`, read by `SiteRead` right after
    `:Gg#`). A re-stack copies frame 1's pointing and filters its site again with today's setting (only ever narrower).
    The header budget (one 2880-byte block) is full at the fullest light frame and stack: the 16-bit frames left out
    `BSCALE` (the default 1) and `DATAMIN`, the stack the JPEG white balance `HISTORY` card (the session text keeps it).
    The stack JPEG carries an EXIF block (`core/Exif`, APP1 in place of the JFIF APP0) built from the same header:
    target, stack count and pointing in ImageDescription, the telescope in Make, the optics note in Model, the UTC date
    with OffsetTimeOriginal +00:00, exposure, ISO (100 x gain), the effective focal length, the other cards as
    `KEY=value` text in UserComment, and a GPS IFD only with a site.
  - **`POST /api/optics`** a flat body, all or nothing -> 200 with the GET body; 400 `invalid`, 409 `full` / `notel`
    (no telescope yet) / `dup` (that preset exists) / `prime` / `nopreset` / `inuse`. Keys: `{"name":"..","tel":mm,
    "ap":mm,"type":"mirror|refractor|catadioptric"}` (`type` alone is fine; no `type` keeps the stored one; `clear` resets it to
    `mirror`; stored layout `OPT7`, older blobs read as mirror), `{"clear":true}`; `"pitch":um,"lens":mm,"fap":mm (the finder's aperture, 0 = not set),"mode":"afocal|prime","wbR":x,"wbB":x` (stack
    JPEG white balance gains, 0 and 0 = grey world, else both 0.25..4), `"location":"off|fuzzy|lat|exact"`, `"measured":"/px`; `"addEye":mm[,"afov":deg]`,
    `"setEye":i,"fl":mm[,"afov":deg]`, `"delEye":i`, `"addBarlow":x`, `"setBarlow":i,"factor":x`, `"delBarlow":i`
    (never 1); `{"addPreset":true,"pe":i|-1,"pb":i|-1[,"pname":"..","pos":"eyepiece|finder","ffl":mm]}`, `"delPreset":i`,
    `"preset":i` (active), `{"namePreset":i,"pname":".."}`, `{"posPreset":i,"pos":"eyepiece|finder"[,"ffl":mm]}` (`ffl`
    only and always with the finder).
    **`GET /api/optics`** -> `{"name","tel","ap","type","pitch","lens","mode" (the active preset's: "afocal"|"prime"|"" for
    none),"camMode","eyes":[[fl,afov],...],"barlows":[...],"presets":[{"e","b","n","pos","ffl","scale","fovW","fovH",
    "mag","warn":[...]},...],"active","position","busy","opening","w","h","efl","scale","fovW","fovH","fRatio","exitPupil","mag",
    "trueField","circlePx","location","wbR","wbB","warn":[...]}` (the derived values of the active preset, 0 with none).
- **Autoguiding (`/api/guide`).** One camera images and guides: Iris keeps a star field on the same pixels with
  LX200 guide pulses (`hw/Guide`, math and state machine in `core/Guide`). Its own idle+1 task runs the guider on what
  the camera task hands over (it never touches the sensor):
  - Automatic guiding (v0.21, `core/Guide GuideAuto`, run by the guide task every 200 ms and on each event; no phone
    needed): there is no Start. With "Guide automatically" on (default) it guides every light session at the eyepiece
    (dark runs and the guide loop do not count), at the eyepiece the Frame loop's frames while Keep centred is on, and
    at the finder whenever the mount tracks (its own guide loop). Display order: `off`, `calibrating`, `nocamera`,
    `nocal` / `nocal:scale`, `waiting:<why>` (a stop: `stop`, `park`, `home`, `tracking-off`, `nomount`), `paused:moving`
    / `paused:settling`, `nosession`, `live`, `paused:busy`, `failed:<error>`, `guiding`. A Pause resumes after the
    settle time (`settle`, 5 s, 2-120) once an `:XU#` whose poll went out after the move shows Tracking; a stop waits
    for a real transition (a fresh not-tracking reply or a client `:MT1#`, then a fresh Tracking). A failed run is not
    retried until the next interruption. At the finder the loop yields (`paused:busy`, then a settle) to solves (Align,
    polar, Centre), autofocus and Iris or Motus installs, and to Live view (a refused stream request or
    `POST /api/cam` stamps a 15 s claim, `cam::liveHeld`); their refusals and the update gates leave the automatic loop
    out (`guide::autoLoop`), and `POST /api/cam` answers 409 `guiding` meanwhile.
  - Source `session`: after each imaging session frame, its star-field offset (the stacker's binned stars and pair
    voting, as floats: about 0.1 binned pixel, no even rounding), handed over before the card write so a correction runs
    during the ~5 s write; a run measures from the first frame it accepts, so a resume after a move never pulls back to
    where the session started. Long subs mean one correction per frame.
  - Source `loop` and every calibration: the guide loop, RAW exposures (0.1-10 s, default 2 s at x8, the stored `exp`
    and `gain`; at the finder the sensor's 1280x960 centre window since v0.22) run by the camera task as a session job, nothing saved; its first frame is the reference (again at each
    calibrate and resume). Live view, autofocus, camera settings and sessions are refused meanwhile, as during
    a session (at the finder they preempt it, above); `POST /api/cam/session {"stop":true}` ends it.
  - One calibration per camera position (`GuidePosCal`: the calibration, the pixel scale it was made at, its UTC date),
    stored in NVS `GDE2` with the settings and prefs (a `GDE1` calibration becomes the eyepiece's, at that boot's optics
    scale). v0.22 keeps each one's mount DEC and recalibrate baseline in its own key `gdCalX` (`GuideMeta`, keyed to the
    calibration's date and RA rate), so v0.21 Iris still reads `GDE2` after a downgrade, and a calibration it makes
    then reads as "DEC unknown" back on v0.22. It is rescaled when used (`guideCalAt`:
    rates x made/now; the RA rates x cos(DEC now) / cos(DEC made at), each |DEC| held at 60 deg, the DEC from Iris's
    `:GD#` (sent after `:XU#` while a page shows the mount or guiding runs or calibrates), kept through a run), never rewritten; 30 % or
    more apart is `nocal:scale`; an unknown scale or DEC is not rescaled for.
  - Recalibrate hint (v0.22): after every good solve (`guide::solved`) the frame direction of sky east
    (`solvePixelOf`) against the position's calibration axis (`guideRotation`); solves more than 60 deg from the
    equator say nothing (the axis there carries the polar error). The first solve after a calibration checks it to 180
    deg (either RA sign) and becomes the baseline (NVS); later ones compare over 360 deg; more than 10 deg: `rotated`.
  - Settle rule: a frame counts only when the last pulse (plus 300 ms) covered at most 25 % of its exposure (none at
    all during calibration) and the frame ended after the pulse began. Frame times are estimated safely: the start
    is the earlier of the previous buffer return minus a frame period and the frame's timestamp minus a frame period
    (the guide loop's two buffers, v0.22).
  - Calibration (`{"calibrate":true}`, stored in NVS with the settings): West, East, North, North, South, South, 5 s each
    but the first South, 9.999 s (v0.22, the longest `:Mg`), at the guide rate (the firmware's defaults: RA 1.5x / 0.5x sidereal, DEC 0.5x, so +-0.5x sidereal, about 7.5"/s,
    about 27 px at 1.4"/px); RA from (West - East) / 2 and DEC from the second North and South (tracking drift
    cancels), the DEC backlash from how short the first South fell (the drift over its frame interval taken out, by the frames' times). Fails on less than 6 px per step
    (`nora`, `nodec`: tracking off, pulses refused, RA near the pole) or axes more than 30 degrees off square (`axes`).
    The graph and RMS convert px to arcsec with the optics' pixel scale (above); the DEC guide rate over the measured
    DEC px/s is a second measure (`calScale`). Redo it after turning the camera (later: plate solving can tell the
    rotation).
  - Correction per frame: the offset split along the calibrated axes (2x2 inverse), minus aggressiveness (default 0.7
    each) times the error (RA blended 10 % with the previous one), nothing inside the min move (0.5 px) or under 20 ms,
    at most the max pulse (2000 ms), DEC optionally North or South only. DEC backlash: a DEC pulse that reverses the
    last one gets the calibration's backlash added (at most the max pulse); the first pulse of a run gets none.
    Iris is the only owner of guide-pulse backlash (Motus never lengthens a pulse and only books the guide steps
    for its own DEC slack). The page's **Use as DEC backlash** converts the measured ms to DEC steps (ms x rateDec x
    scale / 3600 x `decsteps`) and stores it in Motus's `decbl` row with `:XCS` (GoTos and jogs). The calibration
    measures at most the first South's 9.999 s (about 75", 40 DEC steps; 5 s before v0.22): at that ceiling the page says "over n steps" and offers
    nothing. Any stored calibration adds its backlash from the next guiding run on; North or South only avoids it. A match of fewer than 3 stars counts only
    within 8 px of the last offset, any offset over 200 px is a false match; 5 frames in a row without a usable star end
    guiding (`lost`; `lost` state meanwhile).
  - Pulses: the loop task asks Iris's `:XU#` poll first (at once, between client commands) and sends
    `:Mgw/e<ms>#` and `:Mgn/s<ms>#` only when the mount state is 1 (Tracking): the firmware ignores pulses while not
    tracking, and a pulse during a slew would hold the slew's steps. Not tracking ends guiding (`notracking`), no
    reply too (`nomotus`). Pulses are silent motion commands: a STOP drops them from the queue.
  - Every client motion command ends the guiding run at submit (`Arbiter::setWatch` -> `core/Guide guideCmdOf` ->
    `guide::command`) and Iris's queued pulses go with it (`Arbiter::dropMotionOf(0)`). `guideCmdOf` classes:
    **Stop** `:Q#` and other `:Q...` (`waiting:stop`), **Park** `:hP#`, **Home** `:hF#`/`:MHR`/`:MHD`, **TrackOff**
    `:MT0#`; **Pause** the jog releases `:Qa/e/w/n/s#` (Motus leaves tracking on) and every other move (`:MS#`,
    `:Mn/s/e/w`, `:MX..`, `:MAZ`/`:MAL`/`:MAA`, `:XCM` but focus, `:XCR`, `:XD`, manual slews); **TrackOn** `:MT1#`;
    **None** pulses, focus, reads and sets. A calibration interrupted by one fails `stopped`, `tracking` or `moved`
    (`guideCmdError`). Every `:XU#` reply reaches the supervisor (`guide::mountState`), so the LCD's moves pause and its
    STOP (tracking off) stops it; a poll sent during the guider's own polar nudge does not count. Iris's own moves
    (Centre, nudges, Align, polar) call `guide::yieldNow()`.
  - **`POST /api/guide`** `{"calibrate":true[,"exp":s,"gain":n,"time":"YYYYMMDDTHHMMSSZ"]}` -> 202 (stored for the
    active position at its scale, dated by `time`, else SNTP; at the finder it takes over the automatic loop);
    `{"start":...}` -> 409 `auto` (v0.21: no manual start); `{"stop":true}` -> 200, a STOP; settings alone
    `{"aggrRa":0..1,"aggrDec":0..1,"minPx":0..10,"maxMs":20..9999,"decMode":"auto|north|south","exp":0.1..10,
    "gain":1..8,"auto":bool,"settle":2..120,"centreGoto":bool}` (any subset) -> 200. 400 `invalid`, 409 `busy`,
    503 `nocam`, `lowmem`. **`GET /api/guide`** ->
    `{"state":"idle|calibrating|guiding|lost|failed","source","calibrated","angle" (deg),"rateRa","rateDec" (px/s),
    "backlash" (ms),"scale" ("/px, the optics'),"calScale" ("/px, the calibration's, 0 without),"step","last":{"dx","dy" (px),"raMs","decMs","stars"}|null,"rms":{"ra","dec",
    "total"},"history":[[ra,dec],...],"period":s,"set":{...},"auto":{"state","reason"},"position":"eyepiece|finder",
    "cals":{"eyepiece":{"present","date","scale","dec" (made at, null unknown),"rotated"},"finder":{...}},"error"?}` (the calibration fields are the active
    position's, rescaled; rms and the last 60 history points in arcsec along the axes; `period` the mean spacing of
    the history's frames, 0 with fewer than two, for the graph's time marks; `error` after a failed run).
- **Frame loop and Centre on target (`/api/cam/frame`, `hw/Frame`, `core/Frame`; v0.21).**
  - The Frame loop is the guide loop's camera job with `frame` (`hw/Session`): short RAW exposures (0.05-10 s, default
    2 s at x8; a running loop takes new values), each turned into a preview between frames on the camera task: the
    4x4-binned luminance, a 64-bin histogram, core/Stack's automatic stretch, a grey 639x480 JPEG at quality 60 (cap
    192 KB; a bigger one is skipped, `"preview":"big"`) into one of two PSRAM buffers (the latest wins). `GET
    /api/cam/frame?img=1` hands it to a small send task (`httpd_req_async_handler_begin`, 6 KB PSRAM stack), so the httpd
    task never sends it; 204 before the first preview or while one is being sent. PSRAM about 430 KB over the guide
    loop, freed when it ends, so a later session's RAW buffers fit (a preview download still running 2 s after the end
    gets them and frees them when it ends).
  - `POST {"start":true[,"exp","gain","keep"]}` -> 202 `{"run":n}`; a lease (`?run=n` on the 1 s status GET, 15 s); 409
    `busy` (a session, stack, dark run, solve, autofocus, calibration), 409 `live`, 503 `nocam`/`lowmem`; at the
    finder the automatic guide loop hands the camera over (`loop` stays `starting`, up to 20 s). A Live request ends it
    (`live`); STOP does not. `{"stop":true}`, `{"keep":bool}`, `{"nudge":"ra+|ra-|dec+|dec-"}` (5″ by `:XCM<axis>,±5,0#`
    at the Guide rate, `cfg::kNudgeArcsec`; a fresh `:XU#` idle or tracking first; 409 `rate` within 250 ms),
    `{"centre":true[,"ra","dec","time","lease"]}` / `{"centre":false}`, `{"mark":"object|solar|typed","ra","dec"}`.
    `GET` -> `{"loop","error"?,"run","frame","exp","gain","w","h","black","white","hist":[64],"preview","keep":{"on",
    "state","reason"},"centre":{"state","error"?,"source":"page|goto|keep","round","rounds","seq","run"?,"off","pa",
    "rot"},"nudge":{"error"},"star"?:{"x","y","snr"},"dist"?}`. `star`: the frame's brightest star (binned px) and its SNR
    (`frameStarSnr`: 5x5 sum over the 7x7..11x11 ring's median and MAD; the finder's Guide view boxes it). `dist`: the
    target's distance from centre, arcmin: a page or automatic Centre's solve puts the target on the solved frame
    (`solvePixelOf`) with that frame's stars (`frame::aim`); each later frame's stars carry it by the field's shift
    (`frameAimDist`: `stackOffset`, at least 3 pairs and half the smaller list); dropped by another GoTo or Sync (the
    `:XU#` last target changed, not by a Centre's own GoTo) and by an optics scale change. Start is refused `busy`
    while autofocus runs (its JPEG sweep).
  - Centre on target (`hw/Solve` jobs `Centre`, `Step`): a solve of the loop's next frame begun after the last move and
    the settle (else one RAW exposure with Auto exposure), the offset to the target (the request's RA/Dec, else
    Motus's `:Gr`/`:Gd`), then a GoTo to `mountReading + (target - solved)` with `:Sr`, `:Sd`, `:MS#` in the mount's own
    coordinates, never a Sync (a bad solve would re-base every later GoTo; `:XCM` is not used because its DEC sign
    flips with the pier side). Before every `:Sr`/`:Sd` and again before `:MS#` a fresh `:XU#` passes `alignMoveGate`
    (tracking, no client move or STOP since the start), with the target read back (within 20″) in between;
    `guide::yieldNow()` before and after; `waitStill`, then the settle time. Up to 3 moves until within 1′;
    ends `rounds`, `diverging` (grew by more than 0.2′), `far` (over 3°), `moved`, `trackoff`,
    `goto`, `move`, `stopped`, `lease` or a solver token. Any STOP ends it (`solve::stop()`). `centreTargetOf` maps
    Motus's target, now the aim, back to the original for later Centres; other clients reading `:Gr`/`:Gd` see the aim.
  - Centre after every GoTo (`centreGoto`, default on): `GotoWatch` on every `:XU#` reply fires once on Slewing ->
    Tracking (a client STOP or move during the slew cancels it), and on a client GoTo shorter than one poll (`xuTarget`:
    the last target changed between two Tracking polls with one accepted client `:MS#`, `Arbiter::gotos`, as the only intervention; a Sync has none, so it never
    counts; an LCD GoTo that short is missed). Iris's own GoTos never trigger one (`centreOwnArrival`: a Centre runs
    and the arrival's target is its last aim); another GoTo ending during a Centre ends it without the halt its move
    would owe (`solve::centreDrop`) and the automatic Centre follows once the solve task is free (`ArrivalWait`, 15 s). Skips, each a `centre.seq` event with `source:"goto"`: `off`, `finder`,
    `nocam`, `session`, `busy`, then in the solve job `solar`/`typed` (the page's mark within 1′ and 10 min of the
    target), the optics' scale tokens, `nocatalog`. No lease. A GoTo from the LCD or Stellarium gets it too; the
    LCD needs no change.
  - Keep centred (eyepiece, no session, its own switch): the loop's frames go to the guider (`GuideAutoIn::keep`) with
    the eyepiece calibration, paused and resumed like guiding (a nudge sets a new spot); `KeepTimer` solves a frame every
    5 min: the first anchors the field, later ones Centre on that anchor with one move at most.
- **Plate solving and polar alignment (`/api/cam/solve`, `hw/Solve`, `core/Solve`).** On Iris, so it works
  without the phone's maths and for Stellarium users; its own idle+1 task. Near solving only (no blind solve):
  - Hint: the mount's position, `:GR#`/`:GD#` sent as Iris's own commands through the arbiter (one at a time,
    between client commands), or `"ra"`/`"dec"` in the request (JNow). Precession JNow <-> J2000 as `app/astro.js`
    (`core/Solve` port, tested against astro.js numbers); the time is the phone's `"time"` plus the time since, else
    (v0.21) Iris's SNTP clock, else the build date.
  - Stars: one RAW exposure taken by the camera task with the session setup (`session::snapStars`: two frames
    dropped, as a session does, so about 3x the exposure), or the last imaging session frame's stars
    (`"source":"session"`, allowed while a session runs). The stacker's star finder on the 4x4-binned luminance
    (hot pixels are not stars), brightest 40, those beyond `kSolveMaskPx` from the centre (vignetting) dropped.
  - Catalog: `OAC/CATALOG/stars.bin` on the card (Tycho-2 to VT 12, 2 deg Dec bands of RA tiles, stars brightest first;
    `firmware/iris/tools/make_catalog.py`, wiki Star Catalog; built on the phone page or a PC, "Star catalog" above). The tiles within the radius plus a field are loaded into PSRAM, at most
    `kSolveDensity` stars per square degree.
  - Search: triangles of the 12 brightest image stars (side ratios: scale and rotation free, either parity) against
    triangles of the 16 brightest catalog stars in field-sized patches laid out from the hint outwards, every scale
    band of the window at once (the optics window first, then the wide range, above); a match proposes a similarity, a quick check wants a 4th star, then the
    least-squares fit is refined three times with all stars (tolerance 3 %, 1.2 %, 0.6 % of the field radius; a radial
    distortion term from 8 pairs). Accepted with `kSolveMinMatch` stars and 30 % of the image's stars matched and the
    rms under half the last tolerance. The scale and parity of a good solve go to NVS (tagged with the optics scale)
    and are tried first next time while the optics stay the same (about 10x faster). Host numbers: no false solution in 21 M tries on random star lists of 8-40 stars; real catalog, random
    fields, 1.4"/px: 33/40 solved when stars to mag 11.5 are detected, 18/40 to 10.5, 2/40 to 9.5 (Tycho-2 is thin:
    14-17 stars in a 0.45 deg circle at the galactic poles); 0.4 s per solve over the whole scale range, 0.04 s with
    the stored scale (host, -O2). The ESP32 is estimated 40-60x slower (single-precision FPU, 240 MHz).
  - Sync: `:Sr`, `:Sd`, `:CM#` as Iris's own commands, each only after the previous reply (`1`, `1`, `...#`), so
    a lost reply never shifts onto the next. A STOP from any client (`Arbiter::stops`, seen in the same loop pass) or the panel's Stop ends a run: a queued solver
    command is dropped and none but a STOP is handed out afterwards (`core/SolveLink`), so a STOP between `:XCA0#` and
    `:MXr` never lets the turn out; a turn already going gets `:Q#` on any end but the normal one (panel Stop, timeout,
    a failed step), written by the loop at once (`solve::takeStop`), never as a queued Iris
    command. A Sync to a stale solve is refused (`"syncError":"moved"`): a client's move or STOP since the solve
    (`Arbiter::interventions`, which also drops the solve at once), or the mount's `:GR`/`:GD` re-read before the
    Sync more than `kSolveSyncMoveArcmin` from the solve's (as it was, or with RA following the sky when tracking is
    off), which covers the LCD and Iris's own GoTos.
  - Set home from solve: `POST {"sync":true,"home":true}` is the same job with the same stale check, sending
    Motus's `:XHS<raSec>,<decArcSec>#` instead of the Sync triple (§4a); its refusals come back as `syncError`
    (`homerefused`, `homefar`, `homepole`, `homebig`, `homeside`, `hometrack`, `nohome` for a Motus build without it). Since
    v0.20 the phone no longer offers it as a button: the automatic alignment's true-home stage sends `:XHS` itself.
  - Polar alignment: solve, turn RA by an angle (`:XCA0#` for the steps per degree, `:MXr<n>#`, `:XU#` until idle or
    tracking), solve again. The firmware checks no limit on a step move, so before it Iris reads the RA axis
    (`:GX#` RA and tracking steps, `:XGT#` tracking speed: hours from home as the firmware's own slew limits count
    them) and turns the other way (toward home) when the asked turn would end past `kRaPhysicalLimitH` -
    `kPolarLimitGuardH` (7 - 0.5 h), or fails with `limit` when neither way fits. Each solve is the camera's orientation in Earth-fixed axes (its centre and image-up vector,
    of date (the J2000 up direction precessed with the centre, `rotOfDate`), turned by the local sidereal time); the rotation between the two is about the mount's RA axis, whatever tracking
    did meanwhile, and that axis against the pole gives the ALT and AZ errors (arcmin). "Solve again" after turning
    the knobs: the axis moves with the frame (rotation between the last frame and the new one; DEC must not move).
    Refraction (`core/Solve` `refractOrient`, `polarErrorRefracted`; Saemundsson at 10 C, 1010 hPa): each solved frame
    is lifted whole (centre and up direction) to where the camera points, so the rotation gives the mount's real axis
    (unlifted, frames 14 deg up biased it by up to ~2'), and the errors are against the refracted pole (|lat| plus the
    refraction there, ~1' at 45 deg), where the sky near the pole appears to turn; frames near the pole used to aim
    near the true pole, so their result moves by about that 1'. Correct ALT
    (`{"alt":true,"run":n}`) is sent by Iris, `:MAL<arcmin>#` (positive raises, as the ALT motor's direction
    setting has it, at most 120'), once per polar result: each result counts up `polarRun`, a second Correct ALT for
    the same one (or an older one) is refused `altused`; it drops the last solve (no Sync to it). Correct AZ
    (`{"az":true,"run":n}`, `azused`) is the same with `:MAZ<arcmin>#` (the sky error over cos latitude, as AZ-axis
    arcmin; the sign is `kMazRightSign`, not bench-verified). Both first read `:XU#` (`nomotor` when the motor is not
    fitted or its driver failed; `nomount` with Motus built with `USE_LCD_UI 0`, whose `:XU#` is `#`; `moved` when a
    client moved or stopped the mount since the POST) and wait until the motor stopped, then read `:XU#` again: a move
    Motus's AZ/ALT software limit refused (rows `azlim`/`altlim`, default 5 deg from home) ends the run
    `altazlimit` (`:MAL`/`:MAZ` are silent, so Iris compares `:XU#` field 14, Motus's refusal count, before and
    after; a guider's polar nudge turns off for the run instead of ending guiding; the RA turn's `limit` is another
    token); a refusal that sent nothing gives the result back. The automatic loop (`{"polar":true,"auto":true}`) needs a tracking mount (`notracking`):
    the polar alignment, then Correct ALT + AZ and a refresh, until both errors are under 3', at most 5 rounds, or
    stops with `diverging` when the total error grew twice in a row (`rounds` when not there after the last one).
  - The automatic alignment (v0.20, `{"polar":true,"auto":true,"align":true}`, Adjust > Align's one button after its
    own autofocus stage): the automatic loop, then `homing` (`:hF#`, the wait until the mount tracks again at home),
    at every site (v0.22: southern sites too, untested on a real mount) `decturn` (`:XCA1#`, `:MXd`: DEC `kAlignDecTurnDeg` = 20° off the pole, positive in Motus's
    own DEC sign, the side `:XHS` takes), `homesolve` (a solve, then `:XHS`: `homeRa`/`homeDec` the shifts), then
    `return` (`:hF#`). Every move is Iris's (`setTurning`: any end but the normal one halts it with `:Q#`), checked
    against a client's move since the start (`moved`), the LCD's STOP (tracking -> idle) and every STOP; a failure
    keeps its step in `polarAt`. Before each move it starts (the first RA turn, both `:hF#`, `:MXd`) and before `:XHS`
    it reads `:XU#` and needs Tracking with no client intervention since the run began (`core/Solve alignMoveGate`:
    `trackoff`, `moved`): the LCD's STOP reaches Iris only as tracking off. The page sends the status `iv`
    (`Arbiter::interventions`) it read before its autofocus as `since`; the POST is refused `moved` when it changed, and
    the run counts from it. The page never sends a move or `:MT1#` between the stages (tracking is a readiness item the
    user starts), so a STOP the page did not see cannot be undone or missed.
  - Auto exposure (v0.20): a solve POST without `exp` or `gain` takes up to `kAutoExpTries` frames from the last auto
    frame's values (first 2 s at x8): the exposure doubles (then the gain, up to x8, the sensor's limit) under `kAutoExpStars` stars and halves over
    `kAutoExpSatPct` % clipped pixels (`session::snapStars` reports them), never back above half of one that clipped
    (`core/Solve autoExposureNext`); the frame with the most stars is solved and the status shows `exp`/`gain`.
  - Lease (v0.20, `core/Lease`): a solve or autofocus POST with `"lease":true` answers `"run":n` and stops (`lease`)
    when no GET with `?run=n` (its own phone; other phones and pushes do not renew it) came for `kRunLeaseMs` (15 s; the loop's `solve::tick`/`autofocus::tick` call the usual `stop()`), so a phone that
    locks, switches apps or closes the page never leaves a run going; the page also stops its jobs on `hide`
    (`visibilitychange`/`pagehide`); tapping another page keeps the run, STOP is docked on every page.
    Before every move a fresh `:XU#` goes through `core/Solve altAzGate`: the LCD's STOP (stopAll, tracking off) ends
    it `stopped` wherever it came, a client's move or STOP since the start (`Arbiter::interventions`) ends it `moved`.
  - Polar correction while guiding (opt-in `polarFix`, `core/Guide`): the DEC drift without the guider's corrections,
    fitted over windows of 5 min and 20 frames, is the polar error's component along (s sin H, cos H) (drift method:
    dDec/dt = -w (s E sin H + A cos H)); its size needs no hour angle. A nudge of at most 2' (and a field shift of half
    the guider's 200 px; 20' per Iris boot) goes through hw/Solve between frames only (the camera task waits): it reads
    Motus's LST (`:XGL#`), RA (`:GR#`) and latitude (`:Gt#`) for the hour angle at the window's middle, splits the
    nudge into ALT and AZ and moves only while guiding runs, the mount tracks with its clock set and no client moved
    it. RA/DEC guiding then re-centres the star (no jump rule meanwhile). The first window after a nudge must drift
    less the same way, else the correction turns off (`diverging`). Host-tested only.
  - Memory: `POST` is refused 503 `lowmem` when the frame or the catalog does not fit; a run can still end with error
    `lowmem` (RAW init, catalog load) or `catstars` (more catalog stars in the cone than the room sized for them).
  Socket budget: `docs/iris-code-map.md` "Sockets". One outbound HTTPS client is shared by the Iris and Motus update
  downloads (`net/Outbound`, one at a time; the other gets busy).
- **One arbiter for all clients (D6).** Web app(s), Stellarium and Iris's own polls share the
  Motus link:
  - Client bytes are framed into `:…#` commands (and the `0x06` ACK query); other bytes are dropped,
    a command over 31 characters is dropped with no reply, up to its `#` (a local `0` would overtake
    replies still queued for that client).
    Clients cannot send `:XN…` (Iris's own).
  - **One command in flight.** Its reply is collected by a per-command reply-shape table (built from
    the firmware's Meade parser; unknown `:X…` commands are `#`-terminated, other unknown commands
    end on `#` or 150 ms of silence) and goes back to the sender only, one reply per reply-bearing
    command in submission order. Order: STOP class first, then round-robin across clients,
    Iris's own commands (`:XN` and `:XU#` polls, guide pulses and plate-solve commands, the SNTP clock set) only between commands.
  - **STOP first.** `:Q#`, `:Qe#`, `:Qw#`, `:Qn#`, `:Qs#` are written at once, even with a reply in
    flight (Motus answers in order and a STOP has no reply), and queued motion commands are
    dropped. Budget: within 20 ms of reaching Iris.
  - **A client's runs end with it.** When a client goes (disconnect, a WebSocket silent for 12 s, a kick), each jog
    direction whose `:Me/:Mw/:Mn/:Ms#` it was the last to send to Motus gets its `:Qe/:Qw/:Qn/:Qs#` written at
    once (as a STOP), so does an axis whose manual slew (`:XSX`/`:XSY` with a speed) it set last (`:Qe#` for RA, `:Qn#`
    for DEC: the firmware ramps a manual slew down on any STOP and tracking comes back on arrival; a jog, `:hF#`, `:hP#`
    or `:MXr`/`:MXd` from anyone ends the manual slew in the firmware and the owner with it), manual mode it armed last
    with `:XSM1#` (which stops tracking) is left with `:XSM0#` so tracking comes back if it was on before (skipped and handed over while
    another client still owns a manual slew; Motus ignores `:XSM0#` once a GoTo, home or jog disarmed it),
    and a focus run it started with `:F+#`/`:F-#` is halted (the motor stops, which also ends an autofocus run). A later `:Qx#`, `:Qa#`, `:FQ#` or `:Q#` from anyone clears what it stopped, so nothing is
    stopped twice; a jog still queued when the client went was never sent and needs nothing.
  - **Target hold.** `:Sr`/`:Sd` hold the target for the sender until its `:MS`/`:CM` or 2 s
    (paused while the holder's command waits for a reply); another client's target commands wait,
    reads and moves pass.
  - A reply Motus never gives is given up after 3 s and the link drains to 150 ms of silence; a
    client that disconnects loses its queue (and its runs, above); one that falls 16 commands behind is kicked.
  - Tunables (hold, caps, queue sizes, ports) are compile-time constants in
    `firmware/iris/include/IrisConfig.hpp`; pins come from the board file (`include/boards/<board>.hpp`) and the
    user options (WiFi defaults, focus, features, release repo) from `include/Configuration_iris.hpp`
    (`docs/configuration.md`): change, rebuild and flash.
- **Status to Motus (`:XN`).** Motus stays a plain LX200 command server; the ESP32 polls it
  about once a second. Every command fits the 31-character LX200 limit:

  | Command | Meaning | Reply |
  |---|---|---|
  | `:XNM<m>,<clients>,<rssi>#` | status: m 0 Off, 1 Hotspot, 2 Own WiFi, 3 Connecting; clients 0..9; rssi -127..0 dBm (0 = unknown) | `1`, `0` if malformed |
  | `:XNI<a.b.c.d>#` | IPv4 address | `1`, `0` if malformed |
  | `:XNN<ssid>#` | WiFi name, cut to 20 printable ASCII characters by the ESP32 (it must replace `#`, 0x06 and every other control byte, which Motus's serial reader would drop or act on, with `?`); spaces are kept | `1` |
  | `:XNG#` | the Own WiFi choice from the LCD | `0#` Auto, `1#` On, `2#` Off |
  | `:XNF<pos>,<m>#` | Iris's focus motor: position in half steps, m 1 while moving (its own period ahead of the rotation: 250 ms while the motor moves, an autofocus run is live or for 10 s after a reply with an order, else 1 s) | the LCD's focus orders since the last poll, `[S][Z]<n>#`: S stop, then Z set zero, then move by n (n may be 0), e.g. `0#`, `-120#`, `S0#` (repeated until confirmed), `Z40#`; `0#` without `FOCUS_ON_IRIS`; `#` if malformed |
  | `:XNZ#` | v0.20: a client zeroed Iris's focus (phone Set zero, `:FP0#`); sent once per zero, not a poll, fire and forget | `1#` (Motus's Focus home flag); v0.19 Motus is silent |
  | `:XNS<tag><count>[<index><joined><ssid>]#` | after v0.22.0: one saved network for the LCD (no password), in turn every 250 ms while Motus's `:XU#` field 20 is not the list's tag, only to a Motus build with that field | `1#`, `0#` malformed |
  | `:XNC<channel>#` | after v0.22.0: the update channel, every second, only to a Motus build whose `:XU#` has field 20 | the LCD's orders, `<channel>[J<index><tag>]#`: the channel to use (Settings > System > Updates), a join from Settings > Network > Saved networks |
  | `:XNP<n>#` | v0.20: Iris's focus half steps per mm * 10 (Focus card settings), for the LCD's Focus sizes in mm; at boot, on a change and once Motus answers after a lost `:XU#` reply, only to a Motus build whose `:XU#` has the lock field | `1#` (`0#` malformed) |

  Iris is not a pure byte pipe: its polls share the stream with client traffic, so it sends one
  only between complete commands, with one command in flight at a time (Motus buffers up to `#`,
  and the `1`/`0` replies have no terminator, so a poll sent mid-command or before a reply has fully
  arrived would corrupt both). `:XN` is accepted on USB serial too; it is meant for the Iris port
  only (the values are bounded and only displayed).

  An `:XNF` that gets no reply (Motus firmware without it) pauses that poll for 30 s instead of costing a 3 s
  reply cap every poll.

  Beside the `:XN` polls Iris reads Motus's UI state `:XU#` (docs/lx200-extensions.md) every second
  (`kXuPollMs`, its own timer; 3 unanswered in a row pause it 10 s). Its `state` field is the mount's real motion:
  Slewing, Jogging (jogs, step moves, manual slew, driver check), Parking or Homing (home) gate
  phone updates, their reboot and WiFi scans (`core/XnPoller` `MotusMotion`), on top of the motion commands of the
  last 5 s (a GoTo shows one poll late) and Iris's own runs (guiding, a plate solve or polar run;
  an imaging session, its stacking and a file download hold phone updates only). Tracking does not. No Motus, or a
  firmware that answers `#`, counts as not moving once the last moving state is 15 s old (`kXuStaleMs`).
  This is Iris's only `:XU#`: guiding (tracking before each pulse), the SNTP clock set (clock unset) and the polar run (RA turn over) wait for it instead of sending their own;
  `XnPoller::uiNow` sends the poll at once for them and each takes the reply of a poll sent after it asked. Guiding
  and polar runs refuse each other (409 busy). The page gets this poll's reply as the `mnt` push (below:
  the reply text, `:GR#` and `:GD#` sent after each answered `:XU#` only while a page subscribes or guiding runs (v0.22), at most once a second,
  and the age of the `:XU#` reply), so it sends no mount polls of its own.

  The LCD's Settings > Network page shows the status and **No Iris** after 5 s without `:XNM`; turning the knob there
  picks the click bar, Own WiFi or Saved networks (the list, a click joins one: `:XNC`), and Settings > System has
  Iris's update channel (Updates). Both lock without `:XNC` for 5 s.
  The values are untrusted (Iris is a trust boundary): Motus checks digits, ranges and
  separators strictly and keeps them in fixed buffers.

- **Time sources.** Motus's clock (its crystal keeps it and the sidereal rate between sets) comes from:
  1. **The phone** (normal case): on connect the page sends `:SG` (UTC offset from the phone's zone), `:SC`, `:SL`
     when the board has no clock since boot, and silently re-sets it when it is over 2 s off while idle and not
     synced (§7). A phone, the LCD's Setup or Stellarium always win.
  2. **SNTP on Iris** (no phone needed, `core/ClockSync`, `net/Sntp`): once the station first has an address
     (a hotspot with internet, auto-join included) Iris starts SNTP (`pool.ntp.org`, `time.google.com`; lwIP's
     raw UDP, no socket slot). After its first sync, once per Motus boot (Iris's own, or a Motus reset with Iris up:
     every `:XU#` reply goes to `ClockSync::observeXu`, and date and time unset after they were seen set start it over,
     forgetting the old boot's client clock commands), it reads `:GG#` and a fresh `:XU#` poll as its own
     commands (between client commands, like the `:XN` polls) and, only if `:XU` shows Motus's date **and** time
     both unset since its boot and no Sync in effect (a new clock would shift the alignment; tracking or moving: it
     reads again later), and no client has sent `:SC`, `:SL` or `:SG` since then
     (`Arbiter::clientClock`), sends `:SC<MM/DD/YY>#` and `:SL<HH:MM:SS>#` as UTC plus Motus's own stored offset
     (`local = UTC - :GG`). It never sends `:SG`: Iris has no time zone, the offset the phone or the LCD set last
     stays in Motus's EEPROM (a fresh board keeps 0, so its LCD shows UTC until a phone connects; the page sends its zone when the board's differs, idle and not synced; the sky math
     uses UTC either way). Midnight between `:SC` and `:SL` resends `:SC`; an unanswered or refused command is sent
     again after 30 s. With no internet (own access point only) nothing happens: the phone sets the clock as before.
  3. **The LCD** (Settings > Setup), by hand.

- **Location: read by the page (m32; reverses D2).** The page is a secure context over HTTPS, so "Use phone location"
  calls the browser's own location (`navigator.geolocation`, 30 s limit, the browser asks the user once) and sends the
  fix to Iris only; there is no GitHub Pages page in the path and no internet is needed. A denied, unavailable or timed-out
  request says so on the page and the site is typed (the board keeps the last one). The earlier hop (`pages/loc.html`) is
  removed: a v0.24.0-beta.1 page still opens it, so its location button stops working once the Pages site is updated,
  until Iris is updated.

- **Camera module and focus (decision 2026-11-26; camera since `camera-live`, focus since `focus-esp32`).** The ESP32-S3 CAM, its OV5640, a ULN2003 board and the
  USB-C breakout sit in one magnetic module that snaps onto a kinematic ring left on each eyepiece
  (`hardware/camera-cap/`). The focus 28BYJ-48 plugs into that ULN2003 and the ESP32 drives it (IN1..IN4 on
  GPIO 1, 14, 21, 47; [wiring.md](wiring.md)). Power: about 0.5 A ESP32 + 0.24 A motor = about 0.75 A at 5.1 V
  from the module's own Mini-360, fed with 15 V (about 0.3 A) over the USB-C cable's VBUS.
  - **Motor (`firmware/iris/src/hw/Focus`, `core/FocusStepper`).** Half steps from an `esp_timer` (never the loop), with
    a start and stop ramp (800 half steps/s at rate 4, 1000/s^2); `:F1#`..`:F4#` pick 5, 20, 50 or 100 % of the
    speed as on Motus. Moves stay within 0..`kFocusMaxSteps` (100 000 by default; a fresh board starts at 50 000,
    as OAT's focuser, so set zero at the racked-in end). The position (and the coil phase) goes to NVS when a move
    ends or zero is set, never per step; the coils go low 0.5 s after a move. All in `IrisConfig.hpp`.
  - **LX200.** Iris answers every `:F...` command and `:MXf<n>#` itself, with the firmware's reply forms
    (`:Fp#` `nnn#`, `:FB#` `0`/`1`, `:FP<n>#` `1`, `:MXf<n>#` `1`, the rest silent): they never reach Motus. The
    effect is immediate, the reply waits for the client's earlier replies. `:Q#` stops the focus too (as the
    firmware's stop-all; `:Qe#` etc. do not). A client's `:F+#`/`:F-#` run is halted when it disconnects. While an
    autofocus run is live, `:XNF` reports moving the whole time (gaps between samples too), so an LCD click then is a
    focus STOP. With `kFocusOnIris` false they go to Motus as before.
  - **LCD.** With `FOCUS_ON_IRIS` (the robin_e3 example config; Motus's own focuser off there, its code kept as
    the fallback) the LCD's Focus axis shows Iris's position from `:XNF` and is hidden after 5 s without it;
    its Focus moves, STOP and Set Focus home are queued on Motus and handed over in the `:XNF` reply (Set home
    all leaves the Iris focus zero alone). Iris's focus motion is not mount motion: while only it moves, the
    LCD shows the STOP bar and a click stops just the focus (tracking goes on); a mount STOP stops the focus too.
  - **`GET /api/focus`** returns `{"pos":n,"moving":bool,"target":n,"max":n,"backlash":n}`. **`POST /api/focus`** with
    exactly one of `{"move":n}` (relative), `{"to":n}` (absolute), `{"stop":true}`, `{"zero":true}` (halts and sets 0),
    `{"backlash":n}` (half steps 0..2000, NVS; 0 = off, the default) returns 200 `{"ok":true}`; else `{"ok":false,"error":...}`: 400 `invalid`, 403 `host`/origin, 503 `off` (focus
    not on Iris). The `:XNF` poll is in [lx200-extensions.md](lx200-extensions.md).
  - **Autofocus (`firmware/iris/src/hw/Autofocus`, `core/Autofocus`; since `autofocus`).** Its own task (core 0, priority 1:
    above the SD task, below the camera task and httpd) sweeps the focuser from pos-range/2 to pos+range/2 (clamped to 0..max) every `step`, 5 to 41 positions.
    At each it waits for rest, 0.3 s, then asks the camera task for a live view frame (two dropped first, so it began
    after the move) and decodes only the centre 256x256 crop at full resolution to gray with the ROM's TJpgDec (the
    sensor stays in JPEG at the user's size, exposure and gain; the live view keeps running). The brightest star there
    (3x3 box after a hot-pixel filter; the aperture grows until the ring around it is flat; local ring background)
    gives HFD = 2 x the flux-weighted mean radius (2.5 sigma for a Gaussian). HFD^2 against position is a parabola
    for the V-curve's hyperbola: a weighted least-squares fit on the samples within 2.5x of the smallest HFD gives the
    best position. Every sample and the final move are approached upward from 200 half steps below, or the focus
    backlash setting when larger (`core/FocusStepper` also takes the slack up uncounted on every reversal; the
    one-sided approach stays as the margin for a setting that is a little short).
    Fails cleanly back to the start position: `nostar` (fewer than 3 samples with a star), `saturated` (a fitted
    sample's star >= 250), `nominimum` (smallest HFD at an end, a flat curve, no vertex inside), `frame`. `:Q#`, `:FQ#`,
    the LCD's focus STOP and `POST /api/focus {"stop":true}` end it as `stopped` with no further move; another focus
    move ends it as `interrupted`. **`POST /api/focus/auto`** `{"start":true,"range":n,"step":n}` → 202
    `{"ok":true}`, `{"stop":true}` → 200 `{"ok":true}`; 400 `invalid`, 409 `busy` (a run, or the focus moving), 503
    `off` / `nocam`. **`GET /api/focus/auto`** → `{"state":"idle|running|done|failed","samples":[[pos,hfd],...],
    "best":n|null,"error":"..."}` (`error` only when failed). Phone updates wait while it runs.

Open risks: Android Chrome's `.local` resolution and WiFi throughput with the camera streaming.

## 6a. Controller updates (OAC loader)

The Robin E3 runs our own loader in its first 16 KB (`firmware/loader/`, `robin_e3_loader`) and the app at
`0x08004000`; protocol, header, commit marker and threat model in [loader-protocol.md](loader-protocol.md).

- **Why.** BOOT0 is tied low on the board (no ROM bootloader) and the Motus-Iris cable is RX/TX only: the loader is the only
  way to reflash without an ST-Link.
- **Update path.** Phone > `POST /api/motus/update` > Iris (`hw/MotusUpdate`): the signed release image
  (`motus-<env>-firmware.bin` from GitHub or uploaded, kept in `/OAC/FIRMWARE/`), checked against the board Motus
  reports (`:XNV#`); every settings row backed up to `/OAC/BACKUP/`; `:XNB#` (refused while anything moves or tracks)
  resets Motus into its loader; Iris owns the UART (the arbiter answers clients with refusals, so nothing can
  move) and runs the session (HELLO, START erases the image range, WRITE with the first page last, VERIFY, COMMIT with
  the signature, BOOT); then `:XNV#` and the rows again, and the page lists what changed.
- **Recovery.** From START until COMMIT Motus has no bootable app and waits in its loader; the image stays on the
  card and the next install (or a power cycle: the loader listens 300 ms for Iris at every boot) finishes it.
- **First install** is the combined `motus-robin_e3-full.bin` at `0x08000000` by ST-Link (installer). Custom builds
  stay on the ST-Link (the app alone at `0x08004000`; the loader commits an ST-Link-written app by its CRC).
- **Other boards** keep their vendor SD bootloader (no OAC loader yet).

## 7. Phone app (`app/`)

One plain web app (HTML, CSS, ES modules), served over HTTPS by the ESP32 from its firmware image and loaded
from it each time ("Add to Home Screen" is only a shortcut). There is no service worker and no PWA install (decided
against, D1); offline works because the app lives on Iris. Because the origin is HTTPS the page keeps the screen on during
long jobs (wake lock, released at their end and asked again when the page shows), offers Share for a viewed image (the
phone's share sheet, Photos on an iPhone; Download stays) and reads the location itself. No framework
build step unless it earns its place. Pages (slice `webui-core`, they mirror the LCD, §3a): Status, Point (RA/Dec editors, catalog search, confirm with Alt, Az and Sun distance, GO / SYNC),
Adjust (three tabs. Step: axis tabs, the LCD's angle lists from `:XCI` moved by `:XCM` (v0.19 Motus: `:XCA`
and `:MX`), the position from home and Set home per axis; Hold: the 3x3 pad (RA/DEC jog, AZ/ALT `:XCR`/`:XSQ`) and the
focuser; one speed bar; the Iris focuser and autofocus; Go home, Set home for all. Align: the automatic alignment
card: readiness, optics advice, the one-button run, Test on a bright star, Solve and sync here, Camera and focus
settings), Camera (v0.21: the Optics dropdown, the target line, the Frame / Live view (Guide view at the finder)
with overlays, the view settings sheet and the camera button (a single shot: a session of one frame), the Framing card (Centre on target, nudges, Keep centred), the
Imaging session card (Frame presets, Auto, Advanced, dark box and advice), Last stack and Guiding (automatic, no
Start; the opt-in drift polar correction); one card with no camera), Images (nights, groups and master darks, paged,
`/api/images`) and Settings (Setup with the clock and site, Mount rows and the Own WiFi row from `:XC`, Optics
(telescope, eyepieces and Barlows, the preset matrix, finder presets, the camera), Camera (Frame presets and Create
dark frames, a guide calibration per position, the guide settings), Network, SD card (with the object catalog, the
Tycho IDs and the BACKUP and FIRMWARE folders), Update). Point (v0.21) adds the Arrived card after a GoTo, Camera view,
the star chart and the card's objects in the search. Status carries the optics preset chip too. Phone first: a bottom tab bar reaches every page and the mount bar
is pinned above it on every page (lifted above the iOS keyboard, which also hides the tab bar): the only mount button,
showing the `:XU` state and one action, STOP (`:Q#`) while anything moves (the page's own moves and holds at once,
`lx.js` `pageMoving`; the Iris focuser's Go to and tap moves, `focus.moving` without autofocus), while a confirm box
is open, on a fault, with `:XU` older than 4 s and with the link down (latched; the first 3 s of such a stall keep the last
state words, with STOP as the action, so a short network stall does not flicker the bar and a tap in it stops); otherwise Stop tracking
(`:MT0#`, after a confirm), Start tracking (`:MT1#`, needs the setup locks clear) or Unpark (`:hU#`), the two starts only 2.5 s
after the last motion or tap and only after a fresh `:XU#` read at the tap still offers them (else STOP). Software jobs never change it; their own buttons are each card's Cancel. The locks come
from `:XU` (lx200-extensions.md). Five languages, one file each in `app/lang/` (`text.js` loads English plus the chosen one; `docs/adding-a-language.md`), night theme. Modules: `lx.js` (LX200 link), `astro.js`, `catalog.js`,
`app.js` (router, Status, mount bar, clock), `align.js` (the alignment pick) and one module per page. `tools/astro_check.html` checks `astro.js`.

- **Transport:** WebSocket `ws://` to `/ws` on the page's own origin (all phones). The socket carries raw reply bytes,
  so `lx.js` frames each reply by the command's shape (as `firmware/iris/src/core/ReplyShape.cpp`), one reply-bearing command
  in flight. The jog pad starts `:Me/:Mw/:Mn/:Ms#` and releases with the matching `:Qe/:Qw/:Qn/:Qs#` (`:Q#` would also
  stop tracking) on pointer up, page hide and blur; the focus hold pad sends `:F4#` then `:F+#` (in) or `:F-#` (out)
  and releases with `:FQ#` (taps and Go use `POST /api/focus`). Iris stops a gone client's jog and focus run
  (§6); the page also owes every stop it sends (a release, STOP, the held run's stop when the socket drops) until the
  reply to a later command proves it went out, and writes the owed ones first on every reconnect. A STOP pressed with
  the link down is latched that way and shown in a banner until it goes out.
- **Setup:** time from the phone → firmware; the phone's location (§6) or typed; status.
- **Manual:** jog pad with speed steps per axis, stop button always visible.
- **GoTo:** offline catalog (Messier and about 120 bright stars, J2000, precessed to date) + Sun, Moon (topocentric)
  and planets computed on the phone (`astro.js`, own code: JPL approximate Keplerian elements, truncated Meeus lunar
  series; a few arc-minutes); search, "above the horizon" filter.
  Catalog rows checked 2026-11-30: stars against Hipparcos (VizieR I/239) and the IAU star-name list, Messier positions
  checked against published lists, the 31 rows v0.13.0 had taken from OpenNGC re-derived from SIMBAD (no OpenNGC),
  magnitudes against the Wikipedia Messier table; sources in `app/catalog.js`.
- **Alignment (Adjust > Align, `solve.js` + `align.js`):**
  the bright-star test after the automatic alignment picks from 50 bright, well-known stars named from the catalog (no
  second copy of their data; spread so a few stand well up in any season from 36-42 N). A candidate must be at least the
  `minalt` row + 5 deg and 20 deg up, 30 deg from the Sun and 10 deg from the Moon while it is up; the cost (lower first)
  is 10 per magnitude (brighter than -1.5 counts as -1.5), 5 within 30 min of the meridian, up to 5 below 30 deg
  altitude and 15 above Dec 75. The best one gets a GoTo, a solve there, and its offset (the solve's `dRa`/`dDec`
  against the mount) in arc-minutes; Solve and sync here takes it out. `tools/align_check.html` checks the pick.
- **Settings:** every firmware setting (§3) with stock defaults and reset; site; Sun avoidance;
  language **English / Turkish**.

## 8. Roadmap (slices)

Each slice is its own feature branch, plan, and release. The Iris and phone app slices (5 onward)
are specified in `plans/archive/bridge-webui/design.md` §11 (the rows marked – follow its order).

| # | Slice | Testable when |
|---|---|---|
| 0 | Scaffold: repo, docs, OAT import, toolchain, native test gate | now |
| 1 | `stm32-port`: board env, pins, timer ISR, TMC UART, EEPROM, LX200 on USB + USART2 | board on a 12/24 V PSU |
| 2 | `dwin-ui`: Ender 3 V2 screen driver + status, setup wizard, jog, point & track | screen wired (adapter cable) |
| 3 | `runtime-config`: settings struct + `:XC` commands, ULN2003 driver type, screen settings page | slice 1 |
| 4 | `robin-level`: MPU-6050 on the RA axis, ALT auto-level, RA home by the sensor, startup sequence (screen + LX200 + phone); replaces microswitch homing. Removed in v0.19 (home by eye, refined by plate solving) | sensor wired |
| – | `spike-bridge`: throwaway bench spike (board facts, XMC flash fix, a phone joined the spike's access point 2026-11-29); its answers checklist is not written up | bench |
| – | `fw-ui-protocol`: `:XU` UI state, `:XC` settings table, LX200 GoTo safety checks, polar altitude row | native tests + bench |
| – | camera test: throwaway spike (longest exposure, MJPEG rate, stacking speed) | camera module on an eyepiece |
| – | `bridge-core`: HTTP + `/ws` + TCP :4030 through the arbiter, WiFi, phone updates, first-run page | ESP32 wired (USB-C serial cable), bench |
| – | `camera-live`: MJPEG live view, camera controls, frames to SD | after camera test, `bridge-core` |
| – | `webui-core`: the pages (Status, Point, Adjust, Settings, ...), EN/TR | after `fw-ui-protocol`, `bridge-core` |
| – | `camera-stack`: long RAW exposures (register timing), sessions to SD as FITS, ESP32 stacking, preview | after `camera-live` |
| – | `focus-esp32`: Iris drives the camera module's focus motor, LCD focus queue | after `bridge-core` |
| – | `autofocus`: HFD V-curve sweep on Iris, `/api/focus/auto` | after `camera-live`, `focus-esp32` |
| – | `autoguide`: guide pulses from the session's frames or a guide loop, calibration, `/api/guide`, phone graph | after `camera-stack`, night sky bench |
| – | `plate-solve`: near plate solving on Iris (Tycho-2 on the card), Sync, re-centre, polar alignment by two solves, `/api/cam/solve` | after `camera-stack` |

Shipped in v0.11.0: `fw-ui-protocol`, `camera-live`, `webui-core`, `focus-esp32` and `autofocus`, on top of `bridge-core`
(v0.9.0) and slices 0-4. `robin-level` (slice 4: MPU-6050 level and RA home) and `camera-stack` (long exposures by sensor
registers up to 50 s then, sessions, stacking) shipped in v0.12.0. v0.13.0 ships `autoguide`, `plate-solve` (with polar
alignment), the alignment pick, Motors rows, the DEC sensor and signed Iris updates; none of it has run
under a sky yet (`docs/first-night.md`).
