# Bridge + phone web UI — design (umbrella)

Date: 2026-11-28. Status: draft for approval. Covers the ESP32-S3 CAM bridge (`bridge/`), the phone web UI
(`app/`), the GitHub Pages location page, the camera live view and stacking, and the firmware prerequisites they
need. Research notes: [findings.md](findings.md). Each slice below ships as its own branch and release; this
document is the shared spec they plan from.

## 1. Intent

Run the mount from any stock phone browser (Safari, Chrome, Firefox on iOS and Android) **with no internet, no PC
step and no preparation on the phone**: join the bridge's WiFi (or let the bridge join the phone's hotspot), open
one address, control the mount. The phone gives the board its clock automatically and its GPS position when it
can. Stellarium (iOS) sends GoTos over the same WiFi; once pointed, the Robin tracks on its own. The camera module
gives a live view and a stacked photo. The web UI looks and behaves like the onboard LCD, so either one is
familiar after using the other.

## 2. Goals, non-goals, anti-goals

Goals
- Phone ↔ mount over WiFi in both network modes (phone hotspot, bridge's own access point), on iOS and Android.
- Date/time from the phone clock automatically; location from the phone GPS when the phone has internet (via the
  GitHub Pages hop), typed otherwise.
- Web pages mirror the LCD: Status, Main menu, Point, Adjust (per-axis steps, Options stop, Axis row), Settings
  (Setup, Network, rows generated from the firmware settings table).
- Stellarium Mobile and the web app connected at the same time.
- Camera: live view; stacking on the ESP32 that keeps going while the phone is locked.
- Polar altitude shown on the LCD Setup screen and the web Setup page.

Non-goals (now)
- HTTPS / WSS on the bridge, a project CA, any certificate on phones (dropped, see D1).
- Driving ALT to the polar angle (needs a tilt sensor; backlog MPU-6050 idea).
- Sending elevation to the board (it changes the polar angle by < 0.01°; see D3).
- Plate solving, autoguiding, a native app, full-resolution stacking on the ESP32 (Siril on a PC does that).
- Plane tracking (slice `planes`, later).

Anti-goals (a failure even if it works)
- Any step that needs a PC or a settings change on the phone before first use (except flashing the ESP32 once).
- Silently clearing a Sync or re-referencing the sky because the phone pushed its clock or site.
- The web UI drifting from the LCD (different names, ranges, page structure for the same function).
- A second source of truth for motion or settings: the firmware stays the authority; the bridge never moves motors
  except the focus motor it owns (slice `focus-esp32`).

## 3. Constraints

- Phones: stock Safari, Chrome, Firefox only (root `CLAUDE.md`). iOS Chrome/Firefox are WebKit, so Safari rules
  apply to all iOS browsers.
- Browsers give GPS (Geolocation) only to HTTPS pages. Safari and Firefox block `ws://`/`http://` to a LAN device
  from an HTTPS page (mixed content); only Chrome allows it behind its Local Network Access prompt. A page served
  over plain HTTP from the bridge has the phone clock, WebSocket, WebGL, local storage and `<img>` streams.
- Chrome's HTTPS-by-default (Chrome 154, Oct 2026) exempts private addresses; `.local` names are unconfirmed (spike).
- iPhone hotspot refuses joins without cellular signal: Own WiFi Auto/On/Off already exists (LCD, `:XNG`).
- Bridge ↔ Robin: USART2 (PA2/PA3) at 115200 over the USB-C cable, LX200 replies unframed (`1`/`0` with no
  terminator, strings ending `#`, some commands silent), one command in flight.
- ESP32-S3 CAM, 8 MB PSRAM, OV5640, microSD; dual core. Robin: 48 KB RAM, LX200 command server, no RTOS.
- Repo is public (`birkanozer/oae-firmware`): GitHub Pages is free; no secrets in the repo.
- MIT repo: no GPL code copied in.

## 4. Decisions (made with the user in the brainstorm, 2026-11-28)

| # | Decision | Rejected and why |
|---|---|---|
| D1 | **Bridge serves the app over plain HTTP** (`http://oae.local`, `http://<ip>`), WebSocket `ws://` on the same origin. No certificates anywhere. | Project CA (needs an install step per phone and a PC to make it: user wants zero preparation). Publicly trusted cert on an own domain (needs a domain, renewals, a private key that cannot live in a public repo). Pages-hosted app talking to the bridge (blocked as mixed content on Safari and Firefox). |
| D2 | **Location: GPS via a GitHub Pages hop when the phone has internet, typed otherwise.** The board keeps the last site (it already stores it). | GPS module on the ESP32 (extra hardware). Type only (loses the automatic GPS the user wants). |
| D3 | **Polar altitude: show only now, automatic ALT later** (tilt sensor). Shown value = \|latitude\|, no refraction, no elevation. | Move ALT by a typed reading (user chose to wait for a real ALT reference). Elevation input (effect ~6″ per 1000 m, far below ALT resolution). |
| D4 | **Stacking runs on the ESP32** (translation-only, preview resolution), provisional until the camera test. | Phone stacking (stops when the phone locks, every frame crosses WiFi). |
| D5 | **Phone-only extras live inside the matching LCD page**: catalog in Point, hold-to-move pad in Adjust, Camera as one extra Main menu entry, STOP pinned on every page. | A separate "Phone" tab (splits GoTo and jog across two places). |
| D6 | **Several clients at once**: web app(s), Stellarium and the bridge's own polls share the Robin through one arbiter. Supersedes "one client owns the pipe". | One owner at a time (web app would have to disconnect for Stellarium). |
| D7 | **Own WiFi uses a fixed default name and password** (documented), changeable from the app. Phone-hotspot credentials are entered in the app's Network page and kept on the ESP32. | Random password shown on the LCD with a QR code; open network. |
| D8 | **Order: camera test right after the bridge spike** (user: camera earlier). | Camera last. |

Superseded by D1/D6: the HTTPS + WSS + project CA text in `docs/architecture.md` §2/§6/§7 and the "dumb bridge,
one client at a time" wording. Updating those is a task of slice `bridge-core` (section 11), not done now.

## 5. Network and serving (bridge)

- **Modes** (unchanged from v0.5.0): STA on the phone hotspot (SSID/password in NVS); Own WiFi **On** (the default) always
  runs the access point, Auto starts it after ~20 s without a hotspot, Off never (read from the Robin with `:XNG#`).
- **First run, no PC, no preparation**: no hotspot stored → On (the default; Auto too) starts the access point at once with the default name and
  password (D7, e.g. `OAE-Bridge` / `oae12345`, printed in the README). The phone joins it, opens
  `http://192.168.4.1` (or `http://oae.local`), and can then store its hotspot name/password and change the
  access-point password on the Network page. The only PC step in the product is flashing the ESP32 once (stated
  assumption; the user can correct it).
- **Staying on a WiFi with no internet** (own access point): iOS keeps the WiFi and reaches its own subnet over it;
  Android may prefer cellular or ask "stay connected?". The spike measures both. Fallback if Android drops the
  bridge: the bridge answers the phones' connectivity checks (DNS catch-all + `generate_204`-style replies) so the
  WiFi stays the phone's network; the cost is no cellular internet on that phone while joined (typed location then).
  No captive-portal sign-in sheet: the bridge never sends the redirect that opens one. *(builder's call, spike-gated)*
- **Default password in use**: the app shows a banner "WiFi password is the default — change it" until it is changed,
  because anyone who joins the WiFi can drive the mount (accepted with D7). *(builder's call)*
- **Addresses**: mDNS `oae.local` in both modes; the LCD Network page already shows the IP (`:XNI`). The app works
  from either address; the spike decides which one the docs lead with.
- **HTTP server**: static app from LittleFS (gzip), a small JSON API (`/api/info` version and mode, `/api/wifi`
  store credentials, `/api/update` OTA upload of bridge firmware and app image picked from the phone's files),
  WebSocket `/ws` for the LX200 pipe (a browser `Origin` header must name the bridge itself, so a page from another
  site open on the phone cannot drive the mount, e.g. after granting Chrome's local-network prompt; this does not
  stop a device on the WiFi, the WiFi password does), MJPEG stream on its own port so a stream never blocks the API.
- **Flash**: plan for an 8 MB flash board (N8R8; N16R8 also fits): two OTA app slots plus LittleFS for the app files.
  The spike reads the real flash size. *(builder's call)*
- **No service worker on the bridge**: a plain-HTTP origin cannot register one, so the app is a web page loaded from
  the bridge each time ("Add to Home Screen" gives a shortcut). Offline is inherent: the app lives on the bridge.
- **Stellarium**: raw LX200 over TCP :4030 (plain TCP; browser rules do not apply).
- **Updates without a PC**: the phone downloads the release files from GitHub while it has internet and uploads them
  on the bridge's Update page. App and bridge firmware carry one version; the app shows a warning when
  `/api/info` reports a different one.

## 6. The Robin link: one arbiter for all clients (D6)

Clients: up to 2 WebSocket sessions, up to 2 TCP :4030 sessions, and the bridge itself (`:XN` polls once a second,
later focus queue polls).

- **Framing**: client bytes are cut into commands `:…#` (and the single-byte `0x06` ACK query). Bytes outside a
  command are dropped. A command over 31 characters is refused locally with `0`.
- **One in flight**: the arbiter sends one command, collects its reply by the reply shape, routes it back to the
  sender, then sends the next. Order: STOP class first, then round-robin across clients, bridge polls only between
  commands.
- **Reply-shape table** (built from `firmware/src/core/meade/MeadeProtocol.hpp`): none / one char unterminated /
  `#`-terminated / special (`:MS` replies `0` or `1<msg>#`). **Unknown command**: forwarded, the reply is collected
  until `#` or 150 ms of silence (max 1 s); only that client waits. The table lives in one bridge source file with a
  native test that every command the web app sends has an entry.
- **STOP jumps the queue**: `:Q#`, `:Qe#`, `:Qw#`, `:Qn#`, `:Qs#` go out ahead of everything queued. Budget: STOP
  reaches the Robin within 20 ms. A STOP is written to the Robin at once, even while a reply is in flight (R20): the
  Robin executes and answers strictly in order and a STOP has no reply, so the in-flight command keeps its owner and
  its reply (known or unknown shape) is still framed and delivered. The web app's STOP button sends `:Q#`.
  *(builder's call)*
- **Target hold**: a target is a sequence (`:Sr…#`, `:Sd…#`, then `:MS#` or `:CM#`). When a client sends `:Sr` or
  `:Sd`, it holds the target until its `:MS`/`:CM` or 2 s; another client's `:Sr`/`:Sd`/`:MS`/`:CM` waits, its reads
  and moves pass. `:SY` (one-shot sync) needs no hold.
- **Disconnect**: a client's queued commands are dropped when it goes; nothing is sent on its behalf (a STOP it
  already sent still goes out).

Added during `bridge-core` (rulings R8-R20 in `progress.md`):
- **Stray bytes**: Robin bytes with nothing in flight are discarded; after a reply cap, the link drains until 150 ms
  of silence before the next send (STOP still goes out).
- **Reply cap** (R20): silence never ends the wait for an owed reply, because the Robin reads nothing while it
  decelerates after `:Q#`. A known-shape reply waits up to 3 s (`kReplyCapMs`, to be tuned from the bench's
  worst-case Robin reply time); only then is the command orphaned and the link drained. An unknown command keeps its
  `#`-or-150 ms-silence rule (max 1 s); one sent while the Robin is still deaf from a STOP can end on that silence
  and misroute its late reply (open, see the ponytail note in `Arbiter.hpp`).
- **Bridge-only commands**: clients cannot send `:XN…` (refused with `0`, or `0#` for `#`-terminated leaves).
- **Framer**: spaces inside a command are dropped (the firmware strips them too), so the checks see what the Robin
  acts on; an over-long command is discarded up to its `#`.
- **STOP outcome**: no motion-starting command submitted before a STOP reaches the Robin. The motion set comes from
  the firmware handlers and is flagged in the reply-shape table (one source for STOP and motion). Queued motion
  commands are dropped (R11); the STOP itself is written at once and never orphans the reply in flight (R20).
- **Reply invariant**: each client gets exactly one reply per reply-bearing command, in submission order, and Robin
  bytes are credited only to the command that caused them. Dropped or refused commands keep their slot with a canned
  reply in their own shape (`1Stopped#`/`1Queue full#` for `:MS`, `0#` for `#`-terminated, `0` for one-char and
  `:SC`); malformed forms of commands that would answer are refused locally. A full queue (8) never refuses a silent
  non-motion command (`:XSX0#` ends a manual slew); it takes a slot past the 8, still bounded by the 16-slot ring.
- `:SC` has its own reply shape (`1…#` padding `#`).

## 7. Web UI (`app/`)

Plain HTML/CSS/JS ES modules, no build step (architecture §7), served gzipped by the bridge. EN/TR text table with
the LCD's wording. The project's own `app/astro.js` (shipped choice) for Sun/Moon/planets; a compact offline catalog (bright stars, Messier,
bright NGC/IC).

Page map (mirrors the LCD, D5 extras in italics):

```
Status ── state + clock, RA, Dec, HA, Alt/Az, LST, UTC                [STOP pinned on every page]
Main menu ── [Track here | Stop tracking | STOP]  Point  Adjust  Camera  Settings
Point ── RA / Dec editors, *catalog search*  → confirm: Alt, Az, Sun distance → GO / SYNC
Adjust ── axis tabs RA DEC AZ ALT Focus | Options, step size list per axis, [−] [+] one step
          *hold-to-move pad (continuous jog)*
   Options ── Axis, Step size, Sync on target, Set <AXIS> home, Set home all, Go home
Camera ── *Live view* │ *Stack (start/stop, frames, preview, stretch, save)*
Settings ── Setup (date, time, UTC offset, latitude, longitude, Polar alt read-only,
            *Use phone time*, *Use phone location*, typed entry)
          ─ Network (mode, IP, WiFi name, Own WiFi Auto/On/Off, *hotspot credentials*, *AP password*)
          ─ rows from the firmware settings table (language, min altitude, beep, supply, …)
```

- Moves use the LCD's LX200 list (architecture §3a): `:MXr<n>#` etc. for steps, `:SHP#`/per-axis home (from
  `fix/set-home-axis`), `:hF#`/`:hP#` go home. Continuous jog uses upstream `:Me/:Mw/:Mn/:Ms` + `:Q` with a
  release-stops rule (stop on pointer up, page hide and WebSocket loss).
- Locks match the LCD: GoTo/Sync/Track need date and time set; moves need no fault; Set home needs idle. The app
  reads these from `:XU` (section 9).
- **Time** (automatic): on connect the app reads the board's time state. Board time unset since boot → push phone
  date, time and UTC offset (`:SG`, `:SC`, `:SL`) at once. Set but off by more than 2 s → push silently only when
  idle and not synced; otherwise show "Board clock off by N s — Update (clears Sync)".
- **Location** (D2): "Use phone location" opens the Pages hop (section 8); typed entry always available. A new site
  is applied with `:St`/`:Sg` after a confirm that shows the values, and with the "Clears Sync" confirm when synced.
  Altitude from GPS is shown and kept in the phone for its own Alt/Az display; it is not sent to the board (D3).
- **Polar alt**: \|latitude\| to 0.1°, read-only, next to Latitude on Setup (same row on the LCD, slice
  `fw-ui-protocol`).

## 8. GitHub Pages location hop (D2)

- One static page in the repo published to Pages (e.g. `pages/loc.html` → `https://birkanozer.github.io/oae-firmware/loc.html`),
  plus README/docs if wanted. Pages hosts nothing else (a full app copy there cannot reach the HTTP bridge from
  Safari/Firefox).
- Flow: the bridge app opens the hop with `?r=<return address>`; the hop asks for GPS (it is HTTPS), then hands back
  `lat, lon, alt, accuracy, time`:
  1. to `window.opener.postMessage` when the bridge page opened it as a window (preferred, no reload), else
  2. by navigating to `<return address>#loc=<lat>,<lon>,<alt>,<acc>` (the fragment never reaches a server).
- The hop only returns to `http://` addresses in 10/8, 172.16/12, 192.168/16 or `*.local`; anything else is refused
  (no open redirect). The bridge page checks the message origin is the Pages origin.
- Offline: the hop has a service worker so it also works without internet once opened before; best effort (a phone
  on the bridge's own WiFi may still have cellular data, spike checks it). Getting GPS on the bridge's own WiFi is a
  nice-to-have, not a promise: the board's stored site and typed entry are the offline path.

## 9. Firmware prerequisites (slice `fw-ui-protocol`, firmware branch, can run alongside the spike)

Found missing while mapping the LCD pages to LX200:
1. **`:XU#` UI state**: date+time set since boot, synced, driver fault per axis, fitted axes, last target. Today these
   live in `UiController`/`UiMountAdapter` only. `_synced` must also follow LX200 syncs and time/site changes, not
   just LCD actions.
2. **`:XC` settings table**: list rows (id, type, min, max, default, value, EN/TR label), get, set; plus the per-axis
   step lists Adjust uses. Formats are that slice's design.
3. **GoTo safety on LX200**: `:MS` today skips the minimum-altitude and Sun checks the LCD runs (`checkTarget`), so a
   Stellarium GoTo bypasses them. Run the same check and reply with the Meade error form.
4. **Polar alt row** on the LCD Setup screen (read-only, \|latitude\|).
5. Later, with `focus-esp32`: the LCD focus-move queue the bridge picks up (new `:XN` command).

Every new `:X…` reply ends with `#`, so the bridge arbiter handles them as `#`-terminated without waiting for that
slice's formats; `bridge-core` treats them as pass-through. `fw-ui-protocol` gets its own short design in its own
plan folder. *(builder's call)*

## 10. Camera (slices `camera-live`, `camera-stack`; provisional)

- Opens with the camera test from BACKLOG: longest exposure the esp32-camera driver allows on the OV5640, RAW vs
  JPEG noise, MJPEG frame rate over HTTP while the WebSocket pipe is busy, PSRAM accumulate speed at ~800x600.
- Live view: MJPEG over HTTP on its own port in an `<img>`; resolution/exposure/gain controls; capture full frames to
  the SD card.
- Stacking (D4): an ESP32 task aligns each new frame to the first by translation (brightest-star centroids; the mount
  is equatorial, no field rotation), adds it to a uint16 accumulator in PSRAM at preview size, saves every full
  frame to SD. The phone polls a preview JPEG and does stretch/levels in WebGL, then saves. Full-size stacking later
  in Siril from the SD frames. If the test shows the OV5640 cannot expose long enough for stacking to help, this
  slice is re-decided with the user before it is planned.

## 11. Slices and order

| # | Slice | Kind | Testable when |
|---|---|---|---|
| 1 | `spike-bridge` | throwaway spike, no release | ESP32-S3 CAM + USB-C cable to the Robin |
| 2 | `fw-ui-protocol` | firmware feature, alongside 1 | native tests + bench |
| 3 | camera test | throwaway spike (D8) | camera module on an eyepiece |
| 4 | `bridge-core` | feature | after 1 |
| 5 | `camera-live` | feature | after 3, 4 |
| 6 | `webui-core` | feature | after 2, 4 |
| 7 | `camera-stack` | feature | after 5 (re-decided if 3 says so) |
| 8 | `focus-esp32` | feature | after 4 |
| later | `planes`, MPU-6050 ALT, built-in object list | | |

**Spike 1 answers** (each a yes/no with notes, written to `plans/bridge-webui/spike-bridge.md`):
`http://192.168.4.1` and `http://oae.local` open with no warning on iPhone Safari, Android Chrome, Android Firefox
(both network modes, Android hotspot included); WebSocket to the Robin answers `:GVP#`; the Pages hop returns
coordinates by postMessage and by redirect on each browser, launched from a browser tab and from an iOS home-screen
icon; whether the phone keeps cellular data on the bridge's own WiFi; Stellarium Mobile GoTo over :4030 while the
web app polls; rough MJPEG rate with the stock camera example.

Docs tasks owned by `bridge-core`: `docs/architecture.md` §2/§6/§7/§8 (HTTP, arbiter, Pages hop, slices),
root `CLAUDE.md` decisions (D1, D2, D6, D7 as dated lines superseding the HTTPS/CA and one-client text),
`README.md` (default WiFi, first run), `docs/wiring.md` only if pins change, `BACKLOG.md`.

## 12. Left to the builder

Library choices on the ESP32 (Arduino core + ESPAsyncWebServer or esp_http_server, LittleFS, ESPmDNS), the exact
arbiter data structures, file layout under `bridge/` and `app/`, CSS look (dark, red-light night mode), the catalog
file format, the default SSID/password strings, page-level layout details inside the page map above, and the
`:XU`/`:XC` wire formats (in the `fw-ui-protocol` design).
