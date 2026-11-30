# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Next

- **Next round: plate solving and autoguiding (user 2026-11-30).** The MPU-6050 sets the polar axis to ~0.1-0.3 deg and
  the steppers track at sidereal rate, but neither can see where the telescope really points or correct drift. Both
  come from the camera (OV5640 behind the 12.5 mm eyepiece: ~1 deg field, ~1.4"/px).
  - **Plate solving:** star centroids from a frame (the stacker and autofocus already find stars) matched against a
    star catalog to get the real RA/DEC and field rotation, then sync the Robin (`:CM`) and correct GoTo errors. Near
    solving only (the mount's own position is the hint, search a few degrees around it); a small catalog cut
    (Tycho-2 / Gaia to ~mag 11-12 around the field size) on the SD card. Decide where it runs: the ESP32 (PSRAM,
    catalog on SD) or the phone (JS, faster, but needs the frame). Use it for polar alignment too (solve at two RA
    positions, show the azimuth/altitude error to turn the knobs; the ALT part can drive the ALT motor).
  - **Autoguiding:** measure a guide star's drift every few seconds and send pulse-guide corrections to the Robin
    (LX200 `:Mg<dir><ms>#`, OAT supports them; ReplyShape rows and the arbiter must allow them while imaging). One
    camera does imaging and guiding, so guide between short frames (frame-to-frame offsets from the session's star
    centroids) or from fast crops of the live stream between exposures; RA and DEC gains, min/max pulse, star-lost
    handling, guiding graph on the phone. STOP and disconnect rules as for other runs.
  - Builds on the camera-stack session pipeline (v0.12.0) and needs a night sky for the bench test.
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
- **Camera-stack bench and follow-ups (v0.12.0 sessions ran only under the bench build).**
  - The level above black halves within each session and restarts each session: sensor warm-up after the live view?
    Discard ~60 s of frames first, then run a covered-sensor session to tell light from sensor.
  - Frames show no scene even with the cap off: check focus, lens and light path.
  - Open the FITS in Siril/DSS. The Bayer order is unconfirmed in the raw (SNR RAW) mode.
  - Full 2592x1944 and 10-bit are not possible with the prebuilt driver (packed 10-bit untested); a 50 s exposure
    never ran; sessions only ran under the bench build.
  - Full-size `DCIM` captures cannot be fetched through `/api/cam/file` (413, 256 KB cap).
- **Phone page left open (v0.12.0).** Try on a real iPhone Safari, Android Chrome and Firefox: keyboard lift, notch
  insets, slider styling. A comma decimal in coordinates is refused by `parseCoord`; the landscape confirm card covers
  the catalog; the tab bar is tappable under the confirm overlay.
- **Manual slew: a client that sends only `:XSM1#` and drops leaves tracking off.**
- **WiFi auto-join bench test.** Save a phone hotspot, keep the phone off the access point: the bridge joins within
  ~1 min; with the phone on the access point no scans run; both interfaces serve `oae.local`, the page and :4030.
- **Smaller follow-ups (v0.11.0):**
  - `net/Update.cpp` refusal past its drain limit can still reset the socket.
  - The catalog rows were typed from memory: check them row by row.
  - Motor and gear settings are not rows in the `:XC` table yet.
  - One unexplained USB log stall seen in a self-test run.
  - `:XU` state 3 no longer covers bridge focus (note only, in case it matters for a client).
- **Bridge bench test (bridge core, needs the ESP32 on the Robin and phones).** First run: join `OAE-Bridge`, open
  `http://192.168.4.1` and `http://oae.local` on iPhone Safari and Android Chrome and Firefox; change the password, the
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
- **Bridge updates only from GitHub releases (user 2026-11-29).** Updates come from the release files on GitHub
  (`bridge-firmware.bin`, which carries the page too), not from any file on the phone. Plan how: the phone downloads the
  release assets and the page uploads them, or the GitHub Pages page (the GPS hop) fetches the latest release and
  pushes it to the bridge.
- **Bridge: signed update images (later, after the GitHub-only flow).** `/api/update` accepts any file that looks
  like an ESP image, so anyone with the WiFi password can flash the bridge. Sign release images
  in the release step (private key outside the repo) and check the signature on the bridge with a public key built
  into the firmware, for the firmware image.
- **Bridge: a GoTo still slewing does not block an update.** The update gate ("mount quiet") counts only motion
  commands the bridge sent in the last 5 s; a GoTo started earlier can still be moving when the update reboots the
  bridge. Read the real moving state from the Robin (`:XU` in `fw-ui-protocol`, or `:GU#`/slewing status) and refuse
  updates and the reboot while it moves. The same state should gate WiFi hotspot scans (v0.10.0 works around it:
  no periodic scans while a phone is on the access point).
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
  - Flash: `cd firmware && ../.venv/Scripts/pio.exe run -e robin_e3 -t upload`. Then re-attach the ST-Link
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
    `firmware/Configuration_local_robin_e3.hpp` and add
    `#define DEBUG_LEVEL (DEBUG_INFO|DEBUG_EEPROM|DEBUG_STEPPERS)` (default is `DEBUG_NONE`,
    Configuration_adv.hpp), then build/upload `robin_e3`. The log goes to USB Serial (19200);
    LX200 replies are muted on USB in this build, so run any LX200 check over Serial2
    (USB-UART adapter, 115200).
    - Boot log names the active store: `[EEPROM]: STM32: Using AT24C32 (I2C)` or `flash emulation`.
    - Boot log has `[STEPPERS]: UART connection to RA driver successful.` and the same for DEC
      (Mount.cpp:451). `:XGMS#` is not evidence: it returns compile-time strings. Cross-check that
      the motor holds noticeably softer than at VREF current.
  - Z socket pins (PC14/PC15/PB8) on the real `_0003` board.

## Later

- Slice 3 `runtime-config` (settings struct, `:XC` commands).
- Telescope: National Geographic (Bresser) 76/700 EQ Newtonian, f/9.2, 1.25" focuser; eyepieces 25,
  12.5, 8 mm; 3x Barlow. Camera plan: OV5640 afocal behind the 12.5 mm (exit pupil 1.4 mm < ~1.5 mm
  module lens opening: full light, ~f/2.6 effective, ~1 deg field in a ~0.9 deg circle, 1.4"/px) or 8 mm
  (f/4.1, 0.57 deg circle); 25 mm wastes ~70 %. 12.5 mm + 3x Barlow for Moon/planets. Needs a 3D-printed
  clamp on the 1.25" eyepiece barrel holding the board centred at eye relief, lens at infinity. Focus
  presets "Eyepiece"/"Camera" on the focus motor.
- DEC home by a second MPU-6050 at 0x69 (AD0 high) on the DEC body: DEC homes by hand today. Same I²C bus and
  calibration idea; not built. Upgrade path if the MPU-6050 is not good enough: Murata SCL3300 inclinometer (SPI, new
  driver). Azimuth stays manual (magnetometers are useless near steel and motors).
- Bridge and phone app slices: `fw-ui-protocol`, `camera-live`, `webui-core` and `focus-esp32` shipped in v0.11.0 and
  `camera-stack` in v0.12.0; `planes` remains (`docs/architecture.md` §8 and `plans/bridge-webui/design.md` §11). The bridge core
  (HTTP, `/ws`, TCP :4030, arbiter, WiFi, phone updates) shipped in v0.9.0.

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
