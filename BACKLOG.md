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
  - [Camera and imaging](docs/bench-test.md#camera-and-imaging): calibration, fit, focus, darks (S6), Files, SD.
  - [Solving, polar and guiding](docs/bench-test.md#solving-polar-and-guiding): solve, polar (S4a), guiding, S2, S8.
  - [First night](docs/bench-test.md#first-night) and the [v0.19 open points](docs/bench-test.md#open-points-of-the-v019-final-review).
- **Drive update download from GitHub fails on some networks (field 2026-12-03, v0.18.0-beta.1).** The signature
  download (redirect host) failed with `net` on `home-wifi`; v0.19 logs every hop and retries once after 2 s;
  the Link's own install goes through the same `open()`. Field check and log format in bench-test.md. Decide from the
  `log`: (a) `status 200` on the second try: the retry fixed it; (b) both tries fail on
  the redirect host at ~15000 ms: raise `kGhTimeoutMs` for the redirect hop, or the network blocks the host (then only
  the phone upload works: say so in the error text); (c) errno 0 / esp 0x8001-class at once: DNS for that host fails
  there. Workaround: upload the `.bin` + `.sig` from the phone. Delete once (a) or the text of (b)/(c) is settled.
- **Phone connections.** Run the page-entry loads one after another, or close idle HTTP keep-alive sessions on the Link.
- **Files page.** Self-test coverage of `/api/files` and `/api/sessions`; refuse a re-stack while its session is being
  deleted.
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

- **v0.19 follow-ups.**
  - Drive: a STOP counter field in `:XU#` so the Link sees every LCD STOP (today only a tracking mount shows it: Correct
    ALT/AZ and the plain polar RA turn from idle miss it). Drive <-> Link parity: both sides in one change.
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
    `currentRA` +12 h rule and its GoTo flip disagree there). Retired rows stay listed in `:XCL` (ids reserved) so a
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
  - Tooling: reinstall the `.venv/Scripts/pio.exe` shim ("uv trampoline failed to canonicalize script path";
    `python.exe -m platformio` works).
  - Align/Camera page: Easy start's Solve & Sync uses a fixed 2 s at gain 8, not Align > Advanced's exposure and gain;
    `gdExpBad` and `gdNoCal` do not say the fields are under Advanced; the autofocus curve's "?" sits on its own line;
    **Use measured** lives only in the closed Align > Advanced card (add a one-line hint on the Solve card); `cam.js`
    starts the live view when Camera opens while an Automatic loop exposes.
  - Dark frames: a run leaves ~1.2 GB of RAW (`OAFE/RAW/S...DARK...`, 120 x 9.8 MB): offer deleting a pair's RAW folder
    once its master exists (never for a stopped or failed pair); no "Stack again" button (only `POST /api/cam/stack`), so a light session made before its dark stays without it ("Later" says so);
    the Later prompt fires only while the Camera page is open and is dropped when another session ends first; `chk` is
    one global slot (two clients can read each other's answer; a check in flight starts the light session without the
    box); darks carry no DATE-OBS; `session::active()` (not `busy()`) is false between pairs, so camera settings can
    change there.
- **Easy start follow-ups.** Meridian side: the cost only avoids bodies within 30 min of the meridian; read the
  firmware's side rule and prefer the side the next target uses. No alignment-star offer on the LCD. No exposure or gain
  controls in Easy start's live view (set them on the Camera page; 1 s shows bright stars). SNTP clock: a fresh board
  keeps UTC offset 0 until a phone connects while idle and not synced (a zone setting if that matters); it sets the
  clock once per Link boot, so a Drive reset with the Link up waits for a phone.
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

- User report 2026-12-01 (5), TLS out of internal RAM (`mbedtls_ssl_setup returned -0x7F00`, every GitHub update
  failed): fixed in code for v0.17.0-beta.1 (`net/TlsMem`: mbedTLS's big blocks from PSRAM; `tlsmem` error code; heap
  logging), **not yet verified on the board**: steps and the fallbacks in bench-test.md, Link and Drive updates.
- Step move during a GoTo started from idle makes the GoTo end idle (accepted in point-adjust); a pad jog from idle
  during such a GoTo ends idle too (F1), same family.
- DEC and ALT motors buzz from the first step and barely turn (bench 2026-11-28); most likely too little current
  (fitted-motor currents since v0.11.0). Findings so far and next steps: bench-test.md, Drive motion.
- One unexplained USB log stall seen in a Link self-test run (v0.11.0).

## Debate

- Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s) not checked (bench-test.md, Drive motion).
- USB transmit dead on our board (2026-11-10): USART1 configured and receiving (PC -> board works), but nothing reaches
  COM6, even bytes written straight to USART1 DR over SWD; PA9 idles high as AF push-pull. Suspect the PA9 -> CH340C
  RXD (pin 3) trace/resistor. Bench LX200 runs over USART2 meanwhile. Continuity check later (PSU and USB off).
- Other boards (ramps, esp32, rp2040) are not compiled locally after the STM32 changes to shared files (`f_serial.hpp`,
  `MeadeParserSet.cpp`, `SiderealClock.cpp`, `Configuration_adv.hpp`); only native tests and `robin_e3` run in the
  gate. Run them once those toolchains are installed, or rely on upstream CI.
