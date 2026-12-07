# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Next

- **Bench test: [`docs/bench-test.md`](docs/bench-test.md)** (nothing since ~v0.4 has run on hardware). First: the
  `:MAZ` sign and unit and the LCD STOP gap during polar moves from idle (Solving, polar and guiding); Update all on
  hardware, the Drive GitHub download field check and the TLS memory check (Link and Drive updates); Own WiFi Auto
  teardown (WiFi). Then by area:
  - [Before you start](docs/bench-test.md#before-you-start): supply, SWD, first flash, debug build, USB console.
  - [Drive board and LCD](docs/bench-test.md#drive-board-and-lcd): driver enables, serial, LCD, supply sense, LTO.
  - [Drive motion](docs/bench-test.md#drive-motion): manual slews, idle (F1), limits, Motors rows, buzz, backlash.
  - [Settings store and upgrades](docs/bench-test.md#settings-store-and-upgrades): old blocks, 0xA7, flash emulation.
  - [Loader and Drive updates](docs/bench-test.md#loader-and-drive-updates): first install, power cuts, BadSig.
  - [Link core and phones](docs/bench-test.md#link-core-and-phones): routes, guards, STOP latency, F3, S3, S7, S5.
  - [WiFi](docs/bench-test.md#wifi): saved hotspots, Own WiFi On, Own WiFi Auto (F4).
  - [Link and Drive updates](docs/bench-test.md#link-and-drive-updates): signed, channels, Update all (S1), TLS memory.
  - [Camera and imaging](docs/bench-test.md#camera-and-imaging): calibration, fit, focus, darks (S6), Images, the v0.21 checks, SD.
  - [Solving, polar and guiding](docs/bench-test.md#solving-polar-and-guiding): solve, polar (S4a), guiding (automatic since v0.21), Centre on target, S2, S8.
  - [First night](docs/bench-test.md#first-night) and the [v0.19 open points](docs/bench-test.md#open-points-of-the-v019-final-review).
- **Phone STOP bar flickers: router test and wiki note left (bench 2026-12-04, cause found 2026-12-05).** Page side
  fixed in v0.20 (A1 kick log and IP in status, A2 mount-state push, `:XNF` slow poll, bar grace). What is left: change
  one setting at a time on `home-wifi` (list under "To try") with a 150 s ping after each, then write a wiki
  note for users with WPA3 / 802.11ax routers. Record of the measurements:
  - Measured from the PC 2026-12-04 (Link 0.19.0-beta.1 on `home-wifi`, RSSI -52 dBm, mount idle, no live
    view viewer):
    - Ping to the Link averages ~245 ms, with spikes to 1.1-2.3 s and no loss. Another ESP device on the same network
      (another LAN device) answered in 2-17 ms (average 4 ms) at the same time. Correction 2026-12-05: that was a weak
      control, not proof that the router is fine. another LAN device is an Espressif device (probably a smart plug or
      sensor) that uses WiFi power saving, so the router delivers to it when it wakes up. The Link never sleeps
      (`WiFi.setSleep(false)`), and the router treats it differently.
    - `:XU#` over TCP :4030, 45 polls 1 s apart: median 133 ms, p90 856 ms, max 1.34 s, no timeouts.
    - With 1-2 s network stalls, a page doing three polls in a row easily misses the 4 s `:XU#` freshness, and the
      12 s silence kick becomes reachable. The flicker most likely comes from these stalls; the bar design then
      amplifies them.
    - The camera is ruled out: the stalls stay the same with it fully off (`cam off`, design.md §1).
  - **Cause found 2026-12-05: the home network, not the Link** (bench test 2, docs/bench-test.md "Network stalls").
    Each run lasted 150 s, one ping a second, on Link 0.19.0-beta.1 (custom build), mount idle, camera on:

    | Network | Lost | Median | Over 200 ms | Max |
    |---|---|---|---|---|
    | `home-wifi` (WPA3-Personal only, 802.11ax router, channel 11, RSSI -48 dBm) | 5 | 153 ms | ~70 | 1.8 s |
    | iPhone hotspot (channel 6, RSSI -57 dBm) | 0 | 49 ms | 9 | 1.6 s |
    | the hotspot itself (control) | 0 | 4 ms | 0 | 48 ms |

    - On the home network the router (median 2 ms) and another LAN device (median 4 ms) stayed clean at the same moments.
      On 12-05 the Link stalled all the time; on 12-04 it was clean between 60 s bursts.
    - Replies arrive 0.5-2 s late with almost no loss: the packets are held, not resent. On the home network the
      router holds them for this client.
    - The hotspot clears most of it. Its 49 ms median is normal: an iPhone hotspot passes client-to-client traffic
      through the phone. The 9 slow replies all came in the last 80 s, about 13 s apart, after 72 clean seconds.
      This is probably the hotspot's own power saving; not followed up.
    - Ruled out on the Link (code reading and bench): `JoinCycle` does nothing while joined. No 60 s timer touches
      the radio. Every core-0 task runs at priority 1-2, far below the WiFi driver (~23). The PC's ARP entry stayed
      Reachable through the slow pings, so bench test 3 (static ARP) is not needed. No Link code change is needed.
    - Slice A2 (the bar's grace period, the mount state pushed instead of polled) keeps the page steady through
      such stalls. The user finds the bar fine now (2026-12-05).
    - To try (the user's call, not done yet): change one router setting at a time on `home-wifi`, with a
      150 s ping after each:
      - WPA2/WPA3 mixed mode, or WPA2 only;
      - 802.11ax extras off: target wake time, OFDMA, airtime fairness, band steering or Smart Connect,
        multicast-to-unicast;
      - DTIM 1.
      Then write a wiki note for users with WPA3/802.11ax routers.
- **Drive update download from GitHub fails on some networks (field 2026-12-03, v0.18.0-beta.1).** The signature
  download (redirect host) failed with `net` on `home-wifi`; v0.19 logs every hop and retries once after 2 s;
  the Link's own install goes through the same `open()`. Field check and log format in bench-test.md. Decide from the
  `log`: (a) `status 200` on the second try: the retry fixed it; (b) both tries fail on
  the redirect host at ~15000 ms: raise `kGhTimeoutMs` for the redirect hop, or the network blocks the host (then only
  the phone upload works: say so in the error text); (c) errno 0 / esp 0x8001-class at once: DNS for that host fails
  there. Workaround: upload the `.bin` + `.sig` from the phone. Delete once (a) or the text of (b)/(c) is settled.
- **Camera page leftovers (the redesign shipped in round v0.21).**
  - **Camera shutter** for the user's own camera while the finder guides: phone Bluetooth remote button, camera
    Bluetooth by each maker's remote protocol (Canon, Sony, Nikon, Fujifilm; Bulb only where the maker allows it), or a
    wire on a 3.5 mm jack (bulb: the Link holds the shutter, optocoupler). Shots / exposure / gap, dither in the gap and
    wait for settling, test shot; shots pause while guiding is lost and stop on STOP; a `shutter.txt` per run under the
    night's `SHUTTER/` folder (not made yet). Settings > Camera UI only with a backend. First a bench spike: BLE RAM and
    WiFi coexistence on the Link (no Bluetooth code yet); the jack's GPIO from the board pinout and `docs/wiring.md`
    (porting rule).
  - **Live video plus Keep centred**: needs a frame source beside the MJPEG stream (Keep centred guides from Frame loop
    frames only).
  - **Option C offset**: drag the target off-centre after Centre on target and keep that offset for the session.
  - **Camera-page autofocus** (Adjust's and Align's exist).
  - The Moon preset: see Later.
  - Audit 2026-12-07 (mock3 and design.md vs the build), agreed but not built:
    - Guide view at the finder: the guide star boxed and its SNR on the frame (`cam.js` renderView; the star position
      and SNR in `/api/guide` or the frame status).
    - Star chart "− wider / + closer" buttons (mock3 `#chart`; today the radius is fixed at min(5°, camera field)):
      build them or record that they were dropped.
    - session.txt: local start/end time (the page sends its UTC offset) and the target's common name beside its id.
    - The target's distance from centre on every frame (today only while a Centre on target runs).
- **Finder camera follow-ups (finder presets shipped in round v0.21).** The finder is an optics preset with its own
  focal length, its own guide calibration and the finder layout on the Camera page. Left:
  - Finder-to-main offset: the finder never points exactly where the main tube does. A one-time calibration (centre a
    star in the main eyepiece, solve through the finder, store the offset in tube coordinates) applied to every sync
    and to "set true home"; recheck it if the finder is moved in its bracket. Until then solves and syncs through the
    finder carry that offset.
  - Hardware: a 3D-printed finder camera mount (afocal behind the finder's fixed eyepiece, fixes its focus), next to
    `hardware/camera-cap/`. Waiting for the finder's specs from the user (aperture, magnification, field).
  - Catalog builds at the finder: a build waits while automatic guiding runs, because the Link counts guiding as the
    mount moving (`netview::mountMoving`); turn guiding off to build, or decide what "moving" means for builds.
- **session.txt: the fields v0.21 could not fill yet.** The design (`plans/archive/camera-page/design.md`, SD layout)
  lists more than `core/Session` `sessionLogHead` writes today: the site (latitude, longitude), the camera position
  (eyepiece / finder) on its own line, the Drive version, the guiding RMS or the Keep centred corrections over the run,
  and a saturation summary. Mode, exposure (Auto's probe and lock), gain, count, target, start/end UTC, mount RA/DEC,
  optics, the dark used, frames kept/dropped, the stack result, end reason and the Link version are there.
- **User requests 2026-12-07 (after the link-perf bench).**
  - Session names: an Auto session shows it (`_auto`, e.g. `031233_UMA_auto50s_x1_n20` or similar; today it reads like
    the 50 s preset); no target writes `NT` instead of leaving the part out. Names stay UTC.
  - Nights switch at local noon (from the site's longitude, or the phone's UTC offset), not noon UTC: east of ~UTC+6 a
    night splits in the evening today (Japan 21:00, East Australia 22:00). Names and FITS keep UTC.
  - Activity banner: one permanent strip above STOP listing what runs (imaging session n/N and stacking, dark run,
    download %, Link/Drive update step, catalog build), each with its own stop where stopping is safe (a flash write
    and the Drive's loader install are not).
  - Settings subpages: long explanations move into "?" help tooltips.
  - Network selector on the LCD (saved networks, join one, Own WiFi) and on the USB console (list, scan, add, remove,
    join, Own WiFi; today only `wifi join <saved>`). Drive <-> Link parity: the LCD reads and sets it over `:XN`.
  - Faster downloads over WiFi: 89 KB/s on the Link's own access point (24 KB/s on home WiFi) while the radio can do
    far more; profile the file worker (SD read size, send chunks, lwIP send buffer, camera off during a download).
  - Card dump (`OAFE_CARDDUMP`) hung once after ~200 MB (no reply until a hard reset); the bench script resets and
    resumes. Find the stall (USB Serial/JTAG write or the SD job).
- **Phone connections.** Run the page-entry loads one after another, or close idle HTTP keep-alive sessions on the Link.
- **Images page.** Self-test coverage of `/api/images` and `/api/files`; refuse a re-stack while its
  session is being deleted.
- **Round v0.21 follow-ups (parked from the reviews).**
  - SdCheck's old-card move lists each old folder in one go (`listOld`, strings and vectors on the SD task's 10 KB
    stack): batch it if the bench shows the stack short (bench-test.md, Camera and imaging).
  - Star names: the machine-readable WGSN list (IAU-CSN.txt) is from 2022; names adopted later exist only as an HTML
    table: rerun `firmware/link/tools/make_star_names.py --src` when a newer copy appears. Barnard's Star is not named on the chart (369″ of
    proper motion by 2027 against the 120″ match; a proper-motion column for the few fast movers).
  - A GoTo shorter than one `:XU#` poll is missed by the automatic Centre (no Slewing seen; the page's Arrived card takes
    it as arrived after 4 s).
  - An arrival while a Centre runs gives no automatic Centre and no skip event (so the Link's own GoTos never trigger
    one); the Arrived card then waits for its timeout.
  - The bench checks of the round are in bench-test.md (Camera and imaging; Solving, polar and guiding), not here.
- **Release pipeline (round 10).** (3) GitHub Pages is not enabled (Settings > Pages > Source: GitHub Actions). (4) The
  leak scan's path and e-mail patterns could hit by chance in compressed data (the gzipped app): an exact `ALLOW` entry,
  never a broad one.
- **Round 9 review follow-ups.** (3) SKR Mini E3 V2 over ST-Link connects under reset (NRST wired): untested. (4) A
  pre-0xA7 block (0xA1-0xA5) is migrated at the first boot with the marker cleared first: a power cut in that window
  loses the LCD settings (only users who skip versions); optionally migrate after a few seconds of uptime.
- **Round 10 follow-ups.** (1) The polar RA turn reads the Drive's `raphys` (`:XCL42#`), but the plane track still uses
  the compile-time `OAFE_RA_LIMIT_LEFT_H`/`RIGHT_H` mirrors: read `raliml`/`ralimr` before re-enabling planes. (2) The
  installer could back up and restore the Drive's settings over USB (`:XCL`/`:XCS` on USART1). (3) The Drive LCD has no
  Update channel row (phone only).
- **Link updates follow-ups.** Hardware anti-rollback (IDF secure-version eFuse) only if ever wanted: irreversible,
  decide with the user first. A refusal of a big upload after the 64 KB drain can still reset the socket (the page
  checks `quiet` and the version first; `/update` and other clients do not).

## Later

- **Moon preset for imaging sessions (user decision 2026-12-05: later round).** Meter once, then lock: the Link
  measures the lunar disc at the start (brightness changes with phase, altitude and haze), locks that exposure for the
  run, gain x1, many short frames (50+, turbulence averages out), no dark (the dark-frame box is skipped). Limits to
  solve first: the Drive tracks at the sidereal rate only (no lunar rate; the Moon drifts ~0.5 deg/h, so a long run
  loses it), and a RAW frame takes ~3 s to save (fast "lucky imaging" needs a smaller frame or the JPEG mode). Builds
  on the session presets and Auto exposure of round v0.21.
- **v0.19 follow-ups.**
  - Drive: a STOP counter field in `:XU#` so the Link sees every LCD STOP (today only a tracking mount shows it: the plain
    polar RA turn from idle misses it, and the automatic alignment's `:XU#` gate before each move leaves a tens-of-ms
    window before the move itself). Drive <-> Link parity: both sides in one change.
  - Update downloads: if the log shows read-phase `net` failures, restart a Drive download whose read broke mid-way from
    the start (reset its `BufSink`); Link image and catalog downloads would need their own restart (`Writer` / `Update`
    slot). Worst case per failed step is now about a minute (two passes + 2 s).
  - Own WiFi Auto: hysteresis for a marginal hotspot if the bench shows bouncing; abort a running scan or try when a
    download/session starts (`idle` gates only the start; a cut is bounded by the ~10 s try); a STOP from a phone on the
    fallback AP can wait up to `kScanChanMs` in a scan.
  - Update all: `allJob`'s failure rules (order of calls on TLS, `Update`, the SD task, the loader session) have no host
    test (no seam). After a failed install that leaves the Drive in its loader, Update all refuses `norobin` (retry: the
    Drive box's "Install from the card"). A custom or loader-less Drive older than the Link keeps the banner although
    Update all refuses it (reason shown). The `older` text reads "not newer than this Link" also when the Drive is
    ahead. A refused banner check (`busy`) leaves `#allMsg` empty. A corrupt-but-signed Link image would surface only as
    `end` after the Drive was updated.
  - Set home from solve: the RA home estimate carries cone error and polar misalignment / sin(pole distance), about 3x
    the polar error at 20 deg: a two-point fit if the sky test shows scatter. Southern sites are refused (upstream's
    `currentRA` +12 h rule and its GoTo flip disagree there). Widening it to anywhere in the sky (today `homefar` beyond 30° from home,
    `homebig` over 5°, `homesouth`) needs the pier side from the step counts and a cone-error check. Retired rows stay listed in `:XCL` (ids reserved) so a
    v0.18 Link's diff stays quiet: drop them from the list in a later release.
  - Mount bar: `:XU#` has no guiding-pulse state; parking, parked and fault (4/6/7) do not occur on the Robin E3 (Unpark
    sends `:hU#`, a no-op there).
  - Polar loop and drift: "per night" is per Link boot (a reboot resets the 20' budget); the divergence check looks only
    at the first window after a significant nudge; the drift fit is one window along one direction (minimum norm), not
    a two-axis fit across hour angles; session frames offset by the re-centring pulses may smear.
  - Select sheet: Back / the Android back gesture does not close it (no history entry); no typeahead; a disabled trigger
    (language load) loses keyboard focus; no JS test runner in the repo.
  - Optics (S8, only if it comes up again): unticking the preset in use falls to another eyepiece-alone preset (three
    such presets = three confirms); prefer an eyepiece + Barlow fallback or hint at it. `tools/wiki_shots/serve.py` does
    not model POST /api/optics.
  - Align page: the autofocus curve's "?" sits on its own line; **Use measured** lives only in the closed Align >
    Advanced card (add a one-line hint on the Solve card).
  - Dark frames: a run leaves ~1.2 GB of RAW (`OAFE/NIGHTS/<night>/DARKRUNS/...`, 120 x 9.8 MB): offer deleting a pair's RAW folder
    once its master exists (never for a stopped or failed pair); no "Stack again" button (only `POST /api/cam/stack`), so a light session made before its dark stays without it ("Later" says so);
    the Later prompt fires only while the Camera page is open and is dropped when another session ends first; `chk` is
    one global slot (two clients can read each other's answer; a check in flight starts the light session without the
    box); darks carry no DATE-OBS; `session::active()` (not `busy()`) is false between pairs, so camera settings can
    change there.
- **Bright-star test follow-ups (was Easy start).** Meridian side: the cost only avoids bodies within 30 min of the
  meridian; read the firmware's side rule and prefer the side the next target uses.
- **Phone Adjust leftovers (the redesign shipped in v0.20).** Focus mm: 4096 half steps per motor turn, gear 4 and 20 mm
  per knob turn are assumptions until measured (Focus card settings). Set home from a solve anywhere in the sky: see
  the Set home from solve bullet of the v0.19 follow-ups.
- **Pointing model.** A real two/three-star model (cone, polar error) instead of OAT's single sync offset; the second
  star only checks and re-syncs today. Plate solving makes it cheaper (many solved points).
- **Guiding follow-ups.** Measure backlash past 5 s (a longer first South in the calibration, or a dedicated probe); RA
  rate changes with cos(dec) between calibration and target (calibrate near the target until the Link rescales from the
  mount's DEC); a centre crop or smaller window for faster guide frames; dithering between session frames; a
  "recalibrate" hint when the camera is rotated (from plate solving); `/api/guide` in the on-device self-test.
- Runtime config left out of the Motors rows: microstepping (compile-time throughout the step maths), AZ/ALT steps/deg
  (past the 4-digit `:XCS`), driver slots.
- Telescope: National Geographic (Bresser) 76/700 EQ Newtonian, f/9.2, 1.25" focuser; eyepieces 25, 12.5, 8 mm; 3x
  Barlow. OV5640 afocal behind the 12.5 mm (exit pupil 1.4 mm < ~1.5 mm lens opening: ~f/2.6, ~1 deg field in a
  ~0.9 deg circle, 1.4"/px) or 8 mm (f/4.1, 0.57 deg circle); 25 mm wastes ~70 %; 12.5 mm + 3x for Moon/planets.
  Focus presets "Eyepiece"/"Camera" on the focus motor.
- Imaging and catalog: a deeper catalog (Gaia DR3 to G ~13, same `stars.bin` layout) if Tycho-2 is too thin; a 16-bit
  RGB FITS of the stack (NAXIS3 = 3; the CFA FITS is written today, Siril debayers it); full 2592x1944 and 10-bit are
  not possible with the prebuilt camera driver (packed 10-bit untested); refraction in the polar error. A catalog build
  resumes per source file (a lost link costs at most one 8 MB file; HTTP Range could resume inside one); stacks and
  JPEGs are written in place (temp names plus a rename would let the folder check spot a cut file).
- Sockets: lwIP has 16, all spoken for (httpd 5 + 3, :4030 4, live view 3, one outbound HTTPS): no headroom for another
  listener or client class (`firmware/link/CLAUDE.md` "Sockets").
- LCD STOP and `:MS` race: an LCD STOP in the few ms between the Link's `:XU#` check and its `:MS#` (plane track, Solve +
  GoTo) is overridden by that one GoTo; a GoTo from another client between the LCD STOP and the next `:XU#` is not seen.
- Planes (off, `OAFE_PLANES 0`; bench in bench-test.md First night): ask the Drive for the RA solution it would pick
  instead of modelling the flip with home RA = LST + 6 h and a 1 h guard (that guard also ends east-to-west meridian
  crossings); a firmware "follow" mode instead of repeated GoTos (the arrival catch-up after a chain of GoTos is a
  blocking TRK move, ~4 s deaf at the 3 min limit); airplanes.live needs registration (403): register or drop it;
  adsb.lol plans API keys for feeders; camera on the plane (short-exposure live view while tracking, a Moon/Sun transit
  predictor).

## Plans

## Bugs

- Parked from the round v0.20 reviews (one line each, none blocks the beta):
  - B2: the `(home)` tag does not fit "Track here" in fr/es/tr; SET SITE confirms the default 45N/100E on a never-stored
    board in two clicks; a screen saver ended by motion (not input) returns to the covered screen.
  - B3: a Drive reset between `:SC` and `:SL` leaves the date unset; a same-tick click with the first `:XNM` acts as a
    Status click.
  - B5: `:Q#` does not suppress the tracking resume after a step or fine move (pre-existing since v0.19).
  - C2: a tens-of-ms window between the run's `:XU#` gate and its move misses an LCD STOP (needs the Drive STOP counter,
    Later); no `LINGER_MS` on the readiness Start tracking button after a STOP; the DEC turn sign and the Auto thresholds
    are first guesses to confirm under the sky.
  - Z: a late `:XSQ<id>#` from one phone can stop another phone's newer hold run on the same axis (the Drive keys
    `holdStop` on `_holdRun`, not on the owner; it only ever stops); after a Link reboot the Drive still counts the Focus
    home as set (its flag is per Drive boot, the Link's focus position is lost).
- User report 2026-12-01 (5), TLS out of internal RAM (`mbedtls_ssl_setup returned -0x7F00`, every GitHub update
  failed): fixed in code for v0.17.0-beta.1 (`net/TlsMem`: mbedTLS's big blocks from PSRAM; `tlsmem` error code; heap
  logging), **not yet verified on the board**: steps and the fallbacks in bench-test.md, Link and Drive updates.
- Step move during a GoTo started from idle makes the GoTo end idle (accepted in point-adjust); a pad jog from idle
  during such a GoTo ends idle too (F1), same family.
- One unexplained USB log stall seen in a Link self-test run (v0.11.0).
- Bench 2026-12-07 (link-perf): ping from a PC on the same home WiFi to the Link is 10 ms - 1.3 s (average 100-350 ms;
  2 ms to the router), worse with uptime and around sessions; not caused by scans (none while joined) and only partly by
  the camera. Suspects: esp32-camera's `cam_task` at the WiFi task's priority on core 0, flash/PSRAM bus contention
  (`ESP_WIFI_IRAM_OPT` off in the prebuilt core), the router/repeater path. On the Link's own access point (same build,
  a session running) ping averaged 13 ms (max 69) and a stacked JPEG came at 89 KB/s against 24 KB/s on the home WiFi:
  mostly the home WiFi path (channel 11, crowded). Left: why the station side is that slow; try the hotspot channel,
  `WiFi.setSleep`/power save already off.
- Bench 2026-12-07: with Own WiFi On the Link reports its access point up (`OAFE-Link`, 192.168.4.1) and a phone sees
  it, but a Windows laptop (Intel WiFi) did not list it in its scans for minutes. Later the same day it listed it and
  joined with a saved profile once a scan showed it (`netsh wlan connect` before that fails: "network not available").
  Probably Windows' scan cache; a wiki note for PC users may be enough.
- link-perf review leftovers (small windows, not seen on the bench):
  - `hw/Frame.cpp` `close()` still waits 750 x 20 ms for the send, sized for the old 1 s stall timeout; `txRun` now
    allows 10 s. A send still running at the next `open()` gets its buffer pointers overwritten (~400 KB PSRAM leak).
  - The page limiter frees a slot at the headers, and `sesImg`'s `src` and `images.js`' raw fetches bypass it: a stack
    JPEG body plus an `img=1` body plus 3 limited requests can still fill the 5 sockets and purge the WebSocket.
  - The live view setup and a re-stack set no owner bit when the reserve is not held, so the loop's `reserveRetry` can
    take the block they are about to allocate; a re-stack's 202 counts a reserve an HTTPS session may borrow first.
  - Page asset sends count in `files::busy()`: a delete answers 503 busy while a page loads.

## Debate

- Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s) not checked (bench-test.md, Drive motion).
- USB transmit dead on our board (2026-11-10): USART1 configured and receiving (PC -> board works), but nothing reaches
  COM6, even bytes written straight to USART1 DR over SWD; PA9 idles high as AF push-pull. Suspect the PA9 -> CH340C
  RXD (pin 3) trace/resistor. Bench LX200 runs over USART2 meanwhile. Continuity check later (PSU and USB off).
- Other boards (ramps, esp32, rp2040) are not compiled locally after the STM32 changes to shared files (`f_serial.hpp`,
  `MeadeParserSet.cpp`, `SiderealClock.cpp`, `Configuration_adv.hpp`); only native tests and `robin_e3` run in the
  gate. Run them once those toolchains are installed, or rely on upstream CI.
