# Architecture — OAE on MKS Robin E3 (unofficial)

The vision, architecture and roadmap. Read before non-trivial work. Settled decisions are in
[CLAUDE.md](../CLAUDE.md) under `## Decisions`; wiring in [wiring.md](wiring.md).

## 1. Goal

Drive an **OpenAstroExplorer (OAE)** mount from an **MKS Robin E3 v1.1** board and control it
entirely from a phone over **WiFi**, with no internet required:

- manual jog and automatic GoTo to celestial objects, respecting the mount's mechanical limits;
- a guided startup sequence (phone time + GPS → home on microswitches → ready to track);
- every motor / gear / driver parameter editable from the phone and persisted on the board;
- optional plane tracking from free ADS-B data when the phone has internet;
- optional Stellarium Mobile PLUS / desktop control.

Phones and browsers are fixed: **only stock Safari, Chrome and Firefox** on the phone — no extra
browser, no native app. **Both phones link over WiFi** (no Bluetooth): the ESP32 joins **the
phone's own hotspot** as a WiFi client, so the phone keeps its cellular internet. When no hotspot
shows up within ~20 s (an iPhone hotspot may refuse joins without cellular signal), the ESP32 starts
**its own access point** and the phone joins it, without internet (Own WiFi **On** by default: always
the access point; **Auto** tries the hotspot first, **Off** never starts it; set on the LCD).

Non-goals (for now): ASCOM/INDI drivers of our own (OAT's LX200 over USB already works with
them), plate solving, autoguiding, a native iOS/Android app.

## 2. System overview

```
 Phone (web app)                 ESP32-S3 CAM (on the telescope)    MKS Robin E3 v1.1 (STM32F103RC)
 ─────────────                   ───────────────────────────────    ───────────────────────────────
 Safari / Chrome / ── WiFi ────► WiFi STA on the phone's  ─UART─►   OAT firmware port (LX200 parser,
 Firefox (page served             hotspot, or its own       USART2    mount model, limits, homing)
  by the ESP32 over plain         access point (Own WiFi    USB-C   ├ TMC2209 X  → RA   (NEMA17 0.9°)
  HTTP, WebSocket /ws)            Auto/On/Off): HTTP app    cable   ├ TMC2209 Y  → DEC
 Stellarium ── TCP :4030 ─────►   + WS pipe + TCP :4030,            ├ TMC2209 Z  → AZ    (bipolar 28BYJ-48)
                                  all through one arbiter;          ├ TMC2209 E  → ALT   (bipolar 28BYJ-48)
 Phone does: catalog,             camera                            │
 ephemerides, RA/Dec↔Az/Alt,                                        │
 GPS + time, plane fetch,                                           ├ ULN2003 A (PB13/PB14/PB15/PA15) → unused
 settings UI (EN/TR)                                                ├ ULN2003 B (PA7/PC4/PC5/PC10) → Focus fallback (now in the camera module)
                                                                    ├ endstops X-/Y-/Z-/Z+ (microswitch)
                                                                    ├ stock Ender 3 LCD (ST7920, knob, buzzer)
                                                                    │   on the "Ender-3 EXP1" header
                                                                    ├ AT24C32 I²C EEPROM (settings)
                                                                    └ USB (CH340, USART1) → LX200 / debug
```

**Authority split.** The STM32 firmware owns motion, limits, homing and persistent settings — it
is safe on its own (a dropped WiFi link never leaves a slew running unchecked). The phone owns
astronomy math, catalogs, plane data and UI. The ESP32 is a thin bridge (it frames client bytes into LX200 commands, lets several clients share
the one Robin link through an arbiter, and adds only its own `:XN` polls) so the firmware protocol
stays the single source of truth and USB clients (ASCOM, Stellarium desktop, N.I.N.A.) keep working
unchanged.

## 3. Firmware (`firmware/`)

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
  BLTouch-servo headers) for the ESP32 bridge;
- flashed at `0x08000000` over ST-Link (the factory image is backed up in `backup/`).

Upgrade work (later slices):
- **Runtime configuration.** Today most motor/gear values are compile-time `#define`s. Move them
  into a versioned settings struct in EEPROM, defaults = stock OAE: per axis — driver slot
  (TMC X/Y/Z/E, ULN2003 A/B, none), motor steps/rev, gear chain (pulley teeth, gearbox ratio,
  worm ratio, belt pitch / wheel circumference, lead-screw pitch), microstepping (slew / track),
  run current, hold %, direction invert, max speed, acceleration, backlash; plus limits, home
  offsets, site, tracking calibration. Exposed through new `:XC…#` get/set commands. Changing a
  driver slot takes effect after reboot.
- **One settings table, two UIs.** Every setting is a row in one firmware table (id, EN/TR
  name, group, type, min/max/step, unit, default). The onboard screen's Settings menu is
  generated from it, and the phone app downloads the same table (`:XC` list command) and
  generates its settings page from it — the two always show the same settings, names, ranges
  and grouping. Screen-only conveniences (language, beep) are rows too.
- **ULN2003 driver type** (AccelStepper `HALF4WIRE`) alongside TMC2209, selectable per axis. The
  focuser already uses it at compile time (`DRIVER_TYPE_ULN2003`, Robin E3 focus only). Since 2026-11-26 the
  focus ULN2003 lives in the camera module and the ESP32 drives it (section 6); this Robin focus is the fallback.
- **Microswitch homing** for RA, DEC (and AZ). OAT's hall-sensor routine finds both edges of a
  sensor zone and homes to the midpoint — a microswitch pressed by a printed cam of known width
  gives the same two edges, so the routine is reused, with debounce tuned for contacts.

## 3a. Onboard screen (stock Ender 3 LCD)

Lets the mount be set up and run with no phone. The stock Ender 3 display (ENH12864Z-1): ST7920
128×64 monochrome, rotary knob with click, buzzer. It plugs into the board's "Ender-3 EXP1"
header ([wiring.md](wiring.md)). Drawn with **U8g2** (BSD-2-Clause) over software SPI. Steppers
run in the timer ISR, so redraws never stall motion.

A **graphical UI** for the knob, not OAT's 16×2 menus (OAT's `DISPLAY_TYPE` stays NONE). Pure
logic lives in `src/core/ui/` (host-tested); the STM32 glue is in `src/adapters/`.

- **Status** (home): state and clock, RA, Dec, HA, Alt/Az, LST and UTC.
- **Main menu**: Track here / Stop tracking / STOP (row 0), Point, Adjust, Settings. A long press
  goes back one level on every screen (it still stops a moving mount); there is no park.
- **Point**: RA and Dec editors, then a confirm screen where the knob picks GO (GoTo, with a
  minimum-altitude and Sun-distance check) or SYNC (to the entered coordinates). The coordinates
  become the target for Adjust's Sync on target.
- **Adjust**: turn moves the selected axis (RA, DEC, AZ, ALT, Focus) by exactly one step size per
  detent (no knob acceleration), with a step size list per axis; click picks the axis (a click while a
  move runs is STOP and stays on Adjust); after the last axis an Options stop opens Axis, Step size,
  Sync on target, Set <axis> home (one axis), Set home all, Go home; a long press on Adjust is the main
  menu, a long press on the options returns to Adjust on the chosen axis. Go home is
  started and polled, so the UI never blocks, and it ends idle at the markers (no tracking, no
  catch-up move). Date and time are not needed.
  The LX200 list below is what the phone uses for the same moves.
- **LX200 for Adjust, Sync and home** (same `Mount` calls as the screen; replies in brackets):
  - Move by steps, signed, microsteps of that axis in slew mode: `:MXr<n>#` RA, `:MXd<n>#` DEC,
    `:MXz<n>#` AZ, `:MXl<n>#` ALT (upstream's letter), `:MXf<n>#` Focus, e.g. `:MXr-100#` [`1`]. RA
    keeps tracking when it was on and stays idle when it was not. AZ, ALT and a TMC2209 Focus refuse while their
    driver failed its UART test (a ULN2003 Focus has no fault detection). Upstream's ALT commands (`:MAL`, `:MAAH`) keep working.
  - Sync to coordinates: `:SrHH:MM:SS#` then `:SdsDD*MM:SS#` then `:CM#`, or in one go
    `:SYsDD*MM:SS.HH:MM:SS#`. Home stays at the markers.
  - Set home here: `:SHP#` [`1`]. Works without date and time (the sky reference is taken when
    both are set) and drops any Sync offset.
  - Go home: `:hF#` goes home and keeps or starts tracking; `:hP#` (the old park) goes home and
    ends untracked. `:hU#` (unpark) only replies `1`.
- **Settings**: language, minimum altitude, beep, supply voltage (12, 15, 20 or 24 V) and Network (Own
  WiFi). They are kept across power cycles in the EEPROM store (written on change only, never at boot).
- **Safety**: any click stops motion; GoTo, Sync and Track need date and time set since boot; a
  driver fault shows a fault page with motors stopped.

The full layout and interaction rules, with the bench checklist, are in
`plans/archive/dwin-ui/2026-11-10-lcd-ui-design.md`. The screen and the phone can be connected at once;
the firmware stays the single authority, and the screen redraws from mount state, so either side's
command shows up on both.

## 4. Mechanical limits and safety

- Software limits from OAT: RA ±1 h around the 6 h home (`RA_LIMIT_LEFT/RIGHT`), RA tracking
  limit 6.75 h, DEC ±135° from home — all editable and persisted.
- The home microswitches double as **sanity checks**: hitting one outside a homing run stops
  the slew.
- The phone checks every target before sending it: below the horizon (with a settable minimum
  altitude), outside RA/DEC reach, or **within N° of the Sun (default 15°)** → refused, with
  "reachable at HH:MM" when it rises into reach.
- The firmware rejects GoTo until time, site and home are set (no slewing from a random state).

### Endstop placement (four inputs: X- PA12, Y- PA11, Z- PC6, Z+ PB1)

| Input | Use | Placement |
|---|---|---|
| X- | RA home | microswitch on the RA base, pressed by a printed cam on the RA ring at the OAE home marker (counterweight-down / meridian). Cam spans a few degrees so both edges are found. |
| Y- | DEC home | microswitch on the DEC body, cam at DEC home (pointing at the pole). |
| Z- | AZ home / centre | microswitch at the AZ centre position, cam on the moving AZ plate. |
| Z+ | spare | ALT home, or a hard RA end-of-travel limit. |

Exact bracket geometry is a hardware task once the switches are in hand
([wiring.md](wiring.md)).

## 5. Startup sequence

1. Power on → firmware boots, motors disabled, state `UNREADY`.
2. Phone connects over WiFi → sends UTC time, date, UTC offset, latitude, longitude, altitude
   (from phone GPS + clock).
3. User confirms the mount is roughly level and polar-aligned (OAE ALT/AZ adjust) → **Home**:
   RA then DEC seek their microswitches (bounded search, abort on timeout).
4. Optional AZ home; optional polar-alignment helper.
5. State `READY` → tracking on, GoTo enabled.

## 6. ESP32 bridge (`bridge/`)

One **ESP32-S3 CAM** board (8 MB PSRAM) on the telescope does camera and bridge. Arduino on
PlatformIO (FreeRTOS underneath). It is linked to the Robin's USART2 by a **standard USB-C cable
that carries serial and 15 V (the camera module's own Mini-360 makes 5.1 V from it), not USB** (two free GPIOs at the ESP32 end, 220 Ω on each
data line at the Robin end; [wiring.md](wiring.md), safety note in the README). The ESP32 end is
GPIO41 (RX) and GPIO42 (TX) on UART1. WiFi feeds the Robin through one arbiter that several clients
share (below):

- **Network.** It joins a phone's hotspot as a station: up to 5 saved hotspots (SSID/password, one NVS
  blob; the single hotspot of earlier versions migrates on first boot). It scans, then tries the saved
  hotspots the scan saw in list order (the list order is the priority, signal strength plays no part),
  10 s each, straight to the channel and BSSID the scan found; a lost link starts a new round. Scans
  wait while the mount is busy (a client command or motion in the last 5 s) and are aborted when a motion
  command goes out (not for reads), and run every 10 s while nothing is joined. While phones are on the
  access point there are no periodic scans (a scan takes the radio off its channel for up to 100 ms at a
  time, and a long GoTo still looks quiet after 5 s): only at boot, after a lost link or a list edit. Own
  WiFi is **On** by default: it always runs the access point; with **Auto** it starts it only when no
  hotspot shows up within ~20 s, **Off** never does. Both phones are served the same way.
- **Serving over plain HTTP, no certificates (D1).** The web app is built into the firmware (gzipped from `app/` at build time) and served from flash over
  `http://<ip>` or `http://oae.local` (mDNS, both modes); the LX200 pipe is a WebSocket `ws://` at
  `/ws` on the same origin, and TCP :4030 carries raw LX200 for Stellarium. No HTTPS, no project CA,
  nothing to install on the phone. Because the page is plain HTTP there is no service worker (the app
  loads from the bridge each time) and the browser gives it no GPS (see the Pages hop below).
  Guards: `/ws`, `POST /api/wifi`, `POST /api/update` and `POST /api/sd/format` accept a browser request only when its
  `Origin` is the bridge itself (`http://oae.local`, the station or access-point IP), so a page from
  another site open on the phone cannot drive the mount; `/api/*` also checks `Host` (anti DNS
  rebinding). A device on the WiFi is stopped by the WiFi password, not by these checks. A TCP :4030
  connection whose first byte is not `:`, `#` or `0x06` is closed (a web page cannot fetch it).
  At most 2 WebSocket and 2 TCP clients.
  The bridge pings each WebSocket client every 5 s and closes one that sent no frame for 12 s (a locked phone),
  so its slot and arbiter state free in about that time instead of after the TCP keepalive.
- **First run and default WiFi (D7).** With no hotspot stored, the own access point comes up at once
  as **`OAE-Bridge`**, password **`oae12345`**. Join it, open `http://192.168.4.1` (or
  `http://oae.local`) and change the password on the Network page (the app shows a banner while the
  default is still in use). The phone hotspots are added, removed and reordered there too
  (`GET`/`POST /api/wifi`; passwords never leave the bridge).
- **Phone updates (`/api/update`).** The Update form uploads the bridge firmware `.bin`
  (`target=app`, the only target: the page is part of it); the bridge checks the file type,
  keeps the old image on a refusal and reboots after a good upload. An update is refused (409) while a
  client command is pending or the mount moved in the last 5 s, the reboot waits for the same, and an upload
  slower than 120 s in all is dropped. A built-in page at `/update` has the same upload, so a broken app page
  never leaves USB as the only way back. `bridge/tools/embed_app.py` (a PlatformIO pre-script) gzips `app/` into
  a generated header at every build. App and bridge ship in one image. Images are not signed (backlog).
- **microSD (`/api/sd`).** The board's slot on SDMMC 1-bit, mounted at `/sd`, never formatted on its own. One
  idle-priority task on core 0 owns the card: it probes every 3 s (no card-detect line), mounts, counts free space and
  formats, so a slow card never holds the loop or the server task; `GET /api/sd` returns its cached
  `{present,sizeMB,freeMB,busy,error?}`. `POST /api/sd/format` with `{"confirm":"format"}` queues a FAT32 format
  (202, `busy` until done; 409 while busy or while a capture runs, 503 with no card); it TRIMs the whole card, so it
  may take a while on a big card. FatFs here has no exFAT, so a new card over 32 GB shows `"error":"unformatted"`
  (after 3 failed mounts in a row) until it is formatted.
- **One arbiter for all clients (D6).** Web app(s), Stellarium and the bridge's own polls share the
  Robin link:
  - Client bytes are framed into `:…#` commands (and the `0x06` ACK query); other bytes are dropped,
    a command over 31 characters is dropped with no reply, up to its `#` (a local `0` would overtake
    replies still queued for that client).
    Clients cannot send `:XN…` (the bridge's own).
  - **One command in flight.** Its reply is collected by a per-command reply-shape table (built from
    the firmware's Meade parser; unknown `:X…` commands are `#`-terminated, other unknown commands
    end on `#` or 150 ms of silence) and goes back to the sender only, one reply per reply-bearing
    command in submission order. Order: STOP class first, then round-robin across clients, the
    bridge's polls only between commands.
  - **STOP first.** `:Q#`, `:Qe#`, `:Qw#`, `:Qn#`, `:Qs#` are written at once, even with a reply in
    flight (the Robin answers in order and a STOP has no reply), and queued motion commands are
    dropped. Budget: within 20 ms of reaching the bridge.
  - **Target hold.** `:Sr`/`:Sd` hold the target for the sender until its `:MS`/`:CM` or 2 s
    (paused while the holder's command waits for a reply); another client's target commands wait,
    reads and moves pass.
  - A reply the Robin never gives is given up after 3 s and the link drains to 150 ms of silence; a
    client that disconnects loses its queue; one that falls 16 commands behind is kicked.
  - Tunables (hold, caps, queue sizes, ports, pins, WiFi defaults) are compile-time constants in
    `bridge/include/BridgeConfig.hpp`: change, rebuild and flash.
- **Status to the Robin (`:XN`).** The Robin stays a plain LX200 command server; the ESP32 polls it
  about once a second. Every command fits the 31-character LX200 limit:

  | Command | Meaning | Reply |
  |---|---|---|
  | `:XNM<m>,<clients>,<rssi>#` | status: m 0 Off, 1 Hotspot, 2 Own WiFi, 3 Connecting; clients 0..9; rssi -127..0 dBm (0 = unknown) | `1`, `0` if malformed |
  | `:XNI<a.b.c.d>#` | IPv4 address | `1`, `0` if malformed |
  | `:XNN<ssid>#` | WiFi name, cut to 20 printable ASCII characters by the ESP32 (it must replace `#`, 0x06 and every other control byte, which the Robin's serial reader would drop or act on, with `?`); spaces are kept | `1` |
  | `:XNG#` | the Own WiFi choice from the LCD | `0#` Auto, `1#` On, `2#` Off |

  The bridge is not a pure byte pipe: its polls share the stream with client traffic, so it sends one
  only between complete commands, with one command in flight at a time (the Robin buffers up to `#`,
  and the `1`/`0` replies have no terminator, so a poll sent mid-command or before a reply has fully
  arrived would corrupt both). `:XN` is accepted on USB serial too; it is meant for the bridge port
  only (the values are bounded and only displayed).

  The LCD's Settings > Network page shows the status and **No bridge** after 5 s without `:XNM`.
  The values are untrusted (the bridge is a trust boundary): the Robin checks digits, ranges and
  separators strictly and keeps them in fixed buffers.

- **Location: the GitHub Pages hop (D2).** A plain-HTTP page gets no GPS, and an HTTPS page cannot
  talk to the HTTP bridge from Safari or Firefox. So "Use phone location" opens one static HTTPS page
  on GitHub Pages (`pages/loc.html`, slice `webui-core`) that asks for GPS and hands the position back
  to the bridge page (`postMessage`, or a `#loc=` fragment redirect) to private addresses only
  (10/8, 172.16/12, 192.168/16, `*.local`, `http://`). It needs the phone to have internet; with none,
  the site is typed (the board keeps the last one). Not built yet.

- **Camera module and focus (decision 2026-11-26, docs only so far).** The ESP32-S3 CAM, its OV5640, a
  ULN2003 board and the USB-C breakout sit in one magnetic module that snaps onto a kinematic ring left on
  each eyepiece (`hardware/camera-cap/`). The focus 28BYJ-48 plugs into that ULN2003 and the ESP32 drives it
  with 4 GPIOs (pins chosen per board in the bridge slice). The ESP32 then serves the LX200 focus commands
  (`:F...`) from clients, and the LCD's Focus axis through the poll: the Robin queues LCD focus moves and the
  ESP32 picks them up with its status poll. The Robin's own focus code stays as a fallback and the example
  config switches it off when the bridge slice lands. Power: about 0.5 A ESP32 + 0.24 A motor = about 0.75 A
  at 5.1 V from the module's own Mini-360, fed with 15 V (about 0.3 A) over the USB-C cable's VBUS
  ([wiring.md](wiring.md)).

Open risks (spiked in the bridge slice): CORS on the ADS-B APIs from the ESP32 origin, Android
Chrome's `.local` resolution, and WiFi throughput with the camera streaming.

## 7. Phone app (`app/`)

One plain web app (HTML, CSS, ES modules), served over plain HTTP by the ESP32 from its firmware image and loaded
from it each time ("Add to Home Screen" is only a shortcut). There is no service worker (a plain-HTTP origin
cannot register one) and no PWA install; offline works because the app lives on the bridge. No framework
build step unless it earns its place. Today `app/` is the first-run page: connection state, Network form,
default-password banner, saved-network list (add, remove, move up), SD card section (size, free space,
format), Update form (EN/TR). The full pages come with slice `webui-core`.

- **Transport** behind one interface (`send(bytes)`, `onData`):
  - Both phones (Chrome, Safari, Firefox): WebSocket `ws://` to `/ws` on the page's own origin.
- **Setup:** time from the phone → firmware; GPS through the Pages hop (§6) or typed; homing; status.
- **Manual:** jog pad with speed steps per axis, stop button always visible.
- **GoTo:** offline catalog (bright stars, Messier, bright NGC/IC, named objects) + Sun, Moon
  and planets computed on the phone (`astronomy-engine`); search, "visible now" filter,
  reachability marked per object.
- **Planes:** with internet, adsb.lol / airplanes.live within a radius → list, select → poll
  every few seconds, dead-reckon between fixes, stream target updates to the mount.
- **Settings:** every firmware setting (§3) with stock defaults and reset; site; Sun avoidance;
  language **English / Turkish**.

## 8. Roadmap (slices)

Each slice is its own feature branch, plan, and release. The bridge and phone app slices (5 onward)
are specified in `plans/bridge-webui/design.md` §11 (the rows marked – follow its order).

| # | Slice | Testable when |
|---|---|---|
| 0 | Scaffold: repo, docs, OAT import, toolchain, native test gate | now |
| 1 | `stm32-port`: board env, pins, timer ISR, TMC UART, EEPROM, LX200 on USB + USART2 | board on a 12/24 V PSU |
| 2 | `dwin-ui`: Ender 3 V2 screen driver + status, setup wizard, jog, point & track | screen wired (adapter cable) |
| 3 | `runtime-config`: settings struct + `:XC` commands, ULN2003 driver type, screen settings page | slice 1 |
| 4 | `homing`: microswitch homing, startup sequence (screen + LX200), end-stop sanity stops | switches mounted |
| – | `spike-bridge`: throwaway bench spike (board facts, XMC flash fix, a phone joined `OAE-Bridge` 2026-11-29); its answers checklist is not written up | bench |
| – | `fw-ui-protocol`: `:XU` UI state, `:XC` settings table, LX200 GoTo safety checks, polar altitude row | native tests + bench |
| – | camera test: throwaway spike (longest exposure, MJPEG rate, stacking speed) | camera module on an eyepiece |
| – | `bridge-core`: HTTP + `/ws` + TCP :4030 through the arbiter, WiFi, phone updates, first-run page | ESP32 wired (USB-C serial cable), bench |
| – | `camera-live`: MJPEG live view, camera controls, frames to SD | after camera test, `bridge-core` |
| – | `webui-core`: the pages (Status, Point, Adjust, Settings, ...), Pages location hop, EN/TR | after `fw-ui-protocol`, `bridge-core` |
| – | `camera-stack`: ESP32 stacking, preview, phone stretch | after `camera-live` (re-decided if the camera test says so) |
| – | `focus-esp32`: the bridge drives the camera module's focus motor, LCD focus queue | after `bridge-core` |
| later | `planes` (ADS-B), MPU-6050 ALT, built-in object list | |
