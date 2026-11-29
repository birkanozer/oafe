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
 Phone (PWA)                     ESP32-S3 CAM (on the telescope)    MKS Robin E3 v1.1 (STM32F103RC)
 ─────────────                   ───────────────────────────────    ───────────────────────────────
 Safari / Chrome ── WiFi ──────► WiFi STA on the phone's  ─UART─►   OAT firmware port (LX200 parser,
  (app served by the ESP32        hotspot, or its own       USART2    mount model, limits, homing)
   over HTTPS, WSS link)          access point (Own WiFi    USB-C   ├ TMC2209 X  → RA   (NEMA17 0.9°)
                                  Auto/On/Off): HTTPS app   cable   ├ TMC2209 Y  → DEC
                                  + WSS byte pipe; LX200            ├ TMC2209 Z  → AZ    (bipolar 28BYJ-48)
 Phone does: catalog,             TCP :4030; camera                 ├ TMC2209 E  → ALT   (bipolar 28BYJ-48)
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
astronomy math, catalogs, plane data and UI. The ESP32 is a dumb bridge (it pipes client bytes and adds only its own `:XN` polls) so the
firmware protocol stays the single source of truth and USB clients (ASCOM, Stellarium desktop,
N.I.N.A.) keep working unchanged.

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
data line at the Robin end; [wiring.md](wiring.md), safety note in the README). WiFi feeds one byte
pipe to the firmware (one client at a time owns it; others are refused):

- **Network.** It joins the phone's hotspot as a station (SSID/password stored in NVS). Own
  WiFi is **On** by default: it always runs the access point; with **Auto** it starts it only when no
  hotspot shows up within ~20 s, **Off** never does. Both phones are served the same way.
- Serves the PWA from LittleFS over **HTTPS** and the byte pipe over **WSS** on the same origin.
  HTTPS is required for GPS and the service worker; it uses a project CA generated once and
  installed on each phone, and a device certificate for the hotspot / access-point address and
  `oae.local`. The same link also exposes LX200 TCP :4030 for Stellarium Mobile / desktop.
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

One PWA codebase, served over HTTPS by the ESP32 (HTTPS is needed for GPS and service workers), cached for
offline use. No framework build step unless it earns its place.

- **Transport** behind one interface (`send(bytes)`, `onData`):
  - Both phones (Chrome, Safari, Firefox): WSS to the ESP32; app installed from the ESP32's HTTPS
    origin.
- **Setup:** GPS + time from the phone → firmware; homing; status.
- **Manual:** jog pad with speed steps per axis, stop button always visible.
- **GoTo:** offline catalog (bright stars, Messier, bright NGC/IC, named objects) + Sun, Moon
  and planets computed on the phone (`astronomy-engine`); search, "visible now" filter,
  reachability marked per object.
- **Planes:** with internet, adsb.lol / airplanes.live within a radius → list, select → poll
  every few seconds, dead-reckon between fixes, stream target updates to the mount.
- **Settings:** every firmware setting (§3) with stock defaults and reset; site; Sun avoidance;
  language **English / Turkish**.

## 8. Roadmap (slices)

Each slice is its own feature branch, plan, and release.

| # | Slice | Testable when |
|---|---|---|
| 0 | Scaffold: repo, docs, OAT import, toolchain, native test gate | now |
| 1 | `stm32-port`: board env, pins, timer ISR, TMC UART, EEPROM, LX200 on USB + USART2 | board on a 12/24 V PSU |
| 2 | `dwin-ui`: Ender 3 V2 screen driver + status, setup wizard, jog, point & track | screen wired (adapter cable) |
| 3 | `runtime-config`: settings struct + `:XC` commands, ULN2003 driver type, screen settings page | slice 1 |
| 4 | `homing`: microswitch homing, startup sequence (screen + LX200), end-stop sanity stops | switches mounted |
| 5 | `esp32-bridge`: ESP32-S3 CAM, hotspot STA or own access point, HTTPS/WSS, `:XN` status | ESP32 wired (USB-C serial cable) |
| 6 | `pwa`: connect (WSS), setup, jog, catalog GoTo, settings, EN/TR, offline | slice 5 |
| 7 | `planes`: ADS-B tracking | slice 6 |
| 8 | `stellarium`: LX200 TCP :4030 on the hotspot link | slice 5 |
