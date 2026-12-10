# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Incoming
<!-- The maintainer adds anything here, in any form. Claude empties it at every triage. -->

## Milestones
<!-- None active. The camera milestone shipped (CHANGELOG [Unreleased]). -->

## Fixes
<!-- Bugs and small changes that are not worth a milestone; each ships as a fix. -->
- [ ] **Live view vs WiFi (camera bench step 6, skipped 2026-12-09).** Without the stream the Link answered fine (ping 6 ms
  average, no loss, file downloads ~390 KB/s, lab image `spike/camera-lab` bf25385's parent d5593bc). After `cam on`
  with a phone page open (live view on :81), the Link stopped answering on WiFi while it still reported the network
  joined (rssi -37): no ping, no HTTP, `ws: kick slot 0 silent` repeating. Closing the phone page brought ping back
  after ~80 s but at 300-870 ms, and HTTP still timed out minutes later (die ~60-70 C). Measure properly: ping, API
  time and download speed with the stream on and off, the stream's frame rate and size, then find what blocks lwIP or
  httpd (stream task priority, socket send buffer, the :81 server holding a socket). Check the release build too. (patch)
- [ ] **Images page.** Self-test coverage of `/api/files`. (trivial)
- [ ] night-tools final review leftovers (2026-12-08, none blocks a beta): (1) the page fallback in `net/Http.cpp`
  getStatic sends on the httpd task while a download holds the file worker; `kAssetSendTimeoutS` 4 bounds each stall,
  not the transfer, so a phone on weak WiFi reloading the page can delay another phone's STOP; (2) a repeated base name
  (two phones with skewed clocks, a clock stepping back) reuses the folder and overwrites frames (`dirsJob`
  `hw/Session.cpp:221-232` takes an existing folder as success): add the `-2` clash suffix; (3) `hw/Frame.cpp` close()
  waits up to 15 s on an old "httpd's 1 s timeout" assumption (now 10 s per stall): a slow preview download delays a
  session start. (patch)
- [ ] Master swap leftovers (camera round task 6 review, Minor): (1) after a failed swap the kept `.part` can be overwritten
  by a same-pair dark run before the next mount restores it; (2) a transient `stat` failure reads a good master as
  absent (it then counts as "no dark yet" and a dark run may replace it). (patch)
- [ ] **The 40 s x4 dark master on the bench card is bad** (median 132 against 94/104 for 30 s/50 s x4): redo it. (trivial)
- [ ] Night rule's site read (night-tools task 3, low): the 5-minute `:Gg#` recheck for an LCD longitude edit never fires
  while guiding runs (the guide loop keeps the Link from idle); an LCD site set between two `:XU#` polls right after a
  Drive reboot shows no flag change to the Link and waits for that recheck. (patch)
- [ ] Parked from the round v0.20 reviews (one line each, none blocks the beta):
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
    home as set (its flag is per Drive boot, the Link's focus position is lost). (patch)
- [ ] Step move during a GoTo started from idle makes the GoTo end idle (accepted in point-adjust); a pad jog from idle
  during such a GoTo ends idle too (F1), same family. (patch)
- [ ] One unexplained USB log stall seen in a Link self-test run (v0.11.0). (patch)
- [ ] Create dark frames fails `lowmem` after its first pair (bench 2026-12-07, 0.21.0-beta.3): pair 2's RAW init needs one
  4.9 MB PSRAM block, and after pair 1's stack the largest was 4.1 MB of 8.2 MB free (fragmented by the stack and JPEG
  buffers). A 15-pair run cannot finish without a reboot between pairs. Fix the order (the stack's long-lived buffers
  freed before the next RAW init, or the RAW block held across the run), and check sessions back to back too. Bench
  2026-12-07: a new single-pair run started right after a finished one on the same boot works (50 s x1 then x2), so
  only a second pair inside one run fails (pairs then ran one per run, a reboot before every other one). The camera round's binned RAW needs ~0.9 MB, not 4.9 MB, so this probably ended: confirm on a multi-pair run, then drop it. (patch)
- [ ] link-perf WiFi path (bench 2026-12-07): mostly the home WiFi (13 ms ping on the Link's own access point against
  100-350 ms at home); Link-side suspects (`cam_task` at the WiFi task's priority, flash/PSRAM bus contention) not ruled
  out. Router test: see the Phone STOP bar item. (patch)
- [ ] Windows laptops (Intel WiFi) may not list `OAFE-Link` for minutes (probably Windows' scan cache; it joined with a
  saved profile once listed): add a wiki note for PC users. (trivial)
- [ ] link-perf review leftovers (small windows, not seen on the bench):
  - `hw/Frame.cpp` `close()` still waits 750 x 20 ms for the send, sized for the old 1 s stall timeout; `txRun` now
    allows 10 s. A send still running at the next `open()` gets its buffer pointers overwritten (~400 KB PSRAM leak).
  - The page limiter frees a slot at the headers, and `sesImg`'s `src` and `images.js`' raw fetches bypass it: a stack
    JPEG body plus an `img=1` body plus 3 limited requests can still fill the 5 sockets and purge the WebSocket.
  - The live view setup and a re-stack set no owner bit when the reserve is not held, so the loop's `reserveRetry` can
    take the block they are about to allocate; a re-stack's 202 counts a reserve an HTTPS session may borrow first.
  - Page asset sends count in `files::busy()`: a delete answers 503 busy while a page loads. (patch)
- [ ] The mount check deletes a run's `.part` that is the only copy after a failed rename (a re-stack recovers it); restore a whole part like `restoreMasters` does (camera round t08 review) (patch)
- [ ] `rejected_pct=` counts the invalid window (~9 % of the frame), so it reads high; count only valid pixels (camera round t08) (patch)
- [ ] A check that starts while the live view restarts can still land the live view's DMA buffer in the freed reserve hole (camera round t11 review) (patch)
- [ ] `cam off` queued during the boot camera probe's retries (3 x 2 s) is ignored, the camera comes on anyway (t12 review) (trivial)
- [ ] `writingTo` does not guard the master dark during the stack: a phone delete of the master mid-stack ends the stack with a "dark" failure (final review) (patch)
- [ ] `kWbClip` never matches a bias-subtracted preview, so its clip rule does nothing there; re-derive it on bias-subtracted levels (final review) (patch)
- [ ] A 20-frame session lost one exposure slot (bench t10, cause unproven: the driver's early handover missing once is the lead); the loop now logs "frame N: M exposure slot(s) lost before it", read the next night's log (patch)
- [ ] The silent chip reset right after a stack started (bench t10; the stack task now has 12 KB, the cause is unproven: a brownout or glitch fits better than overflow); the boot log now names the reset reason: after any unexplained reboot read it, a reason other than 11 (ESP_RST_USB, the flasher's own reset) is the lead (patch)

- [ ] Python packages in the installer, `ci.yml` and `release.yml` are pinned by version but not by hash: a
  requirements file with hashes, installed with `--require-hashes` in all three (security review 2026-12-10, L4) (patch)

## Later
- **Sky benchmark: one short and one long test, the same on every rig (user 2026-12-09).** A built-in way to compare
  telescopes, cameras and firmware versions on the sky, so every camera round can be measured the same way.
  - Target: a standard field that never sets at the site, not a single bright star (Polaris at mag 2 and Vega at mag 0
    clip in long 8-bit frames). North: the North Polar Sequence around the celestial pole (stars from mag ~2 to 12+,
    near-constant altitude, so the airmass barely changes through the night). South: there is no polar sequence of the
    same standing (σ Octantis is mag 5.4); use the field around σ Octantis, or a Cousins E-region at Dec -45° (circumpolar
    south of 45° S; one of them is always well placed). The Link picks the field from the site's latitude; magnitudes
    come from the Tycho data it already has, so any well-placed field works the same way.
  - **Short test**: GoTo, plate solve, a fixed sequence (e.g. 10 x 10 s at x2), then the numbers below.
  - **Long test**: every default Frame preset (today `10x2,10x4,20x2,20x4`) at the default frame count, with its dark,
    then the same numbers per preset.
  - Numbers: zero point (ADU/s for a star of a given magnitude, the real sensitivity), the faintest star found, star
    width (FWHM in arcsec: focus and optics), background level and noise, plus the conditions (altitude, Moon phase and
    distance, sky background, sensor and die temperature). A report on the card (beside the session) and in the FITS,
    so results compare across rigs and versions; sky conditions move the numbers as much as hardware does, so compare
    runs relative to the background and repeat on several nights.
  - Before a run the page asks whether to include the location in its files (see the image metadata item), whatever the
    setting says.
  - Feeds the zero point and e-/ADU that "Reachable objects" below needs ("Calibrate before building").
- **Stacking comparison page on GitHub Pages, then a shared benchmark gallery (user 2026-12-10).**
  - **Page:** the camera round's PC viewer (a combination picker over the bench stacks: dark method, clip, repair)
    becomes a page on the Pages site next to the location hop. The user drops in their own stack JPEGs and FITS;
    everything stays in the browser (nothing uploaded). The page groups and labels them from their metadata (exposure,
    gain, frames, optics, firmware version, stack settings): side by side or blink-compared, zoom, the same crop on
    every image.
  - **FITS in the browser:** a small JavaScript reader, no library needed: the 2880-byte header blocks, BITPIX 8/16/-32
    data (BZERO/BSCALE), `BAYERPAT` debayer (GRBG for binned frames, BGGR before v0.22.0-beta.1 but really GRBG), an
    auto stretch (black, midtone, white from the image's own statistics, adjustable) drawn on a canvas, a header table,
    and pixel statistics under the cursor (value, local background and noise). It can also show the Link's frames and
    master darks, not only stacks. Big files (a 4.9 MB float stack) load fine in a phone browser; a Worker keeps the
    page responsive.
  - **Objective comparison:** from the telescope (aperture, focal length), eyepiece, Barlow / reducer and camera lens
    (all in the OAFE FITS cards; typed in for other images) the page derives the effective focal length, arcsec per
    pixel, field, exit pupil against the camera lens' entrance pupil (light lost), and the light-collecting area. From
    the site latitude (when the image carries it, or typed in: never required), the date/time and the target it derives
    the target's altitude and airmass, and from the Moon's position and phase a rough sky-brightness note. The numbers
    are then normalised: signal-to-noise per square root of total exposure, per unit aperture area, at a given airmass;
    star width (FWHM) in arcsec; the faintest star found (magnitudes from the plate solve's catalog stars where the
    image is solved, as the "Sky benchmark" item's zero point).
  - **Graphs:** SNR against total exposure (the square-root line drawn for reference), faintest magnitude against total
    time, FWHM against altitude, background noise against gain, one series per rig / preset / firmware version.
  - Needs the "Image metadata" item first (the JPEGs carry no EXIF today) and its location rule: GPS tags are never shown
    or kept unless the image carries them by the user's choice.
  - **Shared gallery (later, a separate public repo):** users submit benchmark images (ideally runs of the "Sky
    benchmark" above) with their metadata; the page lists the gallery, and the user can drop their own images next to
    any gallery entry to compare them with the same normalisation and graphs (their files stay local unless they choose
    to submit). Needs a licence for submissions (e.g. CC BY 4.0), a submission path (a GitHub issue form or PR template
    that checks the metadata), a size limit or an external store (GitHub repos are not for gigabytes of FITS: JPEG plus a
    cropped FITS, or links), EXIF/GPS stripping on submit unless the submitter opts in, and moderation.
- **Image metadata: every FITS field in the JPEG too, location as an opt-in setting (user 2026-12-09).**
  - The FITS already carries telescope (`TELESCOP`, `APTDIA`), effective focal length, the optics note (eyepiece and
    Barlow), pixel size and scale, target (`OBJECT`), date, exposure and gain. Add the pointing (`OBJCTRA`/`OBJCTDEC` from
    the mount) and, when allowed, the site (`SITELAT`/`SITELONG`).
  - JPEGs carry no metadata today: write an EXIF block (APP1) with the same fields: date/time, exposure, gain (ISO-like),
    focal length, the telescope and optics in the model/description fields, target and pointing in the description,
    software and version; GPS tags only when location is allowed.
  - Location: a setting, **off by default** (shared images otherwise give away where the user observes, often home).
    Modes: Off; Fuzzy (decimals dropped: whole degrees, about 100 km); Latitude
    only; Exact. The benchmark asks per run (above).
  - Stock browsers and common viewers read EXIF; check the JPEG still opens in Safari, Chrome, Firefox and the phone
    galleries, and that the FITS cards follow the usual conventions (Siril, ASTAP).
- **Bench test: [`docs/bench-test.md`](docs/bench-test.md)** (nothing since ~v0.4 has run on hardware). First: the
  `:MAZ` sign and unit and the LCD STOP gap during polar moves from idle (Solving, polar and guiding); Own WiFi Auto
  teardown (WiFi). (Update all, the Drive's GitHub download and the TLS memory ran on hardware 2026-12-07.) Then by area:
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
- **Dark runs under `OAFE/DARKS/RUNS` (night-tools task 6, deferred 2026-12-08 for the camera round).** Spec:
  `plans/archive/night-tools/plan.md` task 6 and design goal 4. Folder `DARK_<exp>_x<gain>_n<count>_<yyyymmddhhmmss>` (no
  clock `_S<nnnn>`) next to the masters; frames inside keep their names; `core/Files`/`net/Files` list it, the Images
  page gets a "Dark runs" group whose delete keeps the masters. No migration (2026-12-07 rule: a card with old
  `NIGHTS/*/DARKRUNS` is a stranger to the layout check, Format or Use anyway). Check against the camera round first:
  binned darks and new exposures change the dark files anyway.
- **Activity banner with confirmed cancel (night-tools task 7, deferred 2026-12-08).** Spec: `plans/archive/night-tools/plan.md`
  task 7 and design goal 5: one `jobs` list in the push and `GET /api/jobs` (session, re-stack, dark run, Link/Drive
  update, catalog), cancel endpoints that refuse `409 notnow` once unsafe (flash writes), a shared confirm modal and a
  banner docked above STOP in `app/ui.js`, Images downloads under 50 MB streamed to a Blob with progress and cancel.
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
- **Stack JPEG quality (user 2026-12-07: GIMP's plain export of stack.fits looks better than the Link's JPEG).** The
  FITS is fine; the JPEG step is not. Cause, measured on `051755_UMA_50s_x4_n20`: `stackStretchFor` (hw/Session) takes
  black, white and midtone from the 4x4-binned preview (~4x less noise) and applies them to the full-size bilinear image
  (black 95, white 151 ADU, background at 25 %: ~7x GIMP's noise, star cores clipped flat); the ~200k hot pixels per
  frame survive the mean (frames barely move, no dark) and turn into red / green / blue dots after the demosaic; the
  vignetting and glow are stretched with the rest. Fix, prototyped in `firmware/link/tools/stack_jpeg_proto.py` (its
  "old" output matches the Link's logged stretch to within 1-2 ADU; old against new for all 22 stacks of the test night
  was compared by the user): hot pixels brighter than all 8 same-colour neighbours by 4 sigma replaced by their median
  (a 5-row window, fits `colourJpeg`'s strips), a per-channel background model (48 px grid medians) subtracted, full-size
  luminance with smoothed colour, and the stretch measured on the full image (black -2.8 sigma, background ~12 %, white
  at 99.99 %). The FITS stays unchanged. Left after the prototype: a few hot-pixel clusters still get through (green
  dots), and the background sits darker than it needs to. Also: a sigma-clipped mean (frames 11-12 of that session were
  brighter), dithering between frames, and the FITS rows (GIMP shows a TOP-DOWN FITS upside down; Siril and ASTAP read
  `ROWORDER`).
  - Dark method chosen (2026-12-08, `dark_sub_proto.py` on all 22 sessions with the 16 masters): **scaled +
    cosmetic** (master scaled by k fitted on the hot pixels' excess, median k 0.84 because the masters ran warmer, then
    the master's hot-pixel map repaired) wins in every session: background noise 4.6x lower than no dark, hot+cold
    33k -> 7k, star flux kept; plain subtraction leaves 15-22k holes. Apply it before the star search too (Bugs).
  - ISP RAW (`0x501F=03`, 5000=06, AWB/scaler off in 5001) removes 97.5 % of the hot pixels in the sensor (18 649 ->
    461 at 9 s x4), same level, noise and star flux (0.99x): make it the session RAW mode (bench a dark series first).
- **Camera: binning, then a better sensor (user 2026-12-07, test order agreed).** Step 1 (hardware 2x2 binning, ISP RAW
  set B for sessions, single shots and dark runs) is shipped in the camera round (`plans/archive/camera/`); the sensor
  alternatives stay open. Order (the sensor alternatives: Plans, "Camera Link 2"):
  1. **Benched 2026-12-08** (lab build `spike/camera-lab`, report `<desktop>\OAFE-test-2026-12-07\camera-report.md`):
     full-field 2x2 binning at 1280x960 works with a small esp32-camera patch (frame size override, short frames kept)
     and **averages**: per-pixel SNR at 9 s x4 full 7.6, software 2x2 15.1, hardware 2x2 14.7. Same quality as
     software binning, 4x less RAW buffer / FITS / save time. 2x2 skipping: black 121, ~2.5x digital gain, no use.
     Gain stops at x8 (x16 = x8). Ship binning only as a memory/speed option. Original plan:
     OV5640 hardware 2x2 binning (bench spike, a bench-only build flag, never in a release). Per the datasheet the
     sensor bins 2x2, 1x2 or 2x1 only (no 3x3: a 3x mode would only skip), and averages the four voltages before the ADC,
     so a binned pixel reads the same level as one pixel: no read-noise gain over software binning (the product brief's
     "doubles the sensitivity" contradicts it; the bench decides). Gains if it works: RAW buffer 4.9 MB -> 0.9 MB (also ends the dark-run `lowmem`), FITS 9.8 ->
     1.8 MB, faster saves. Catch: esp32-camera bins only at `FRAMESIZE_HD` (1280x720, a 16:9 crop); the full 1280x960
     needs a patched driver. Spike: `hw/Session` `initRaw` with `FRAMESIZE_HD`, `setupRaw` window 2560x1440 (3800..3807 =
     00 20 01 00 0A 1F 06 9F, output 1280x720), `kFbW`/`kW` 1280, `kH` 720, `kMemRawFrame`; log 3814/3815/3820/3821/4514/
     4520/5001 and `fb->len`. Measure, binned against full res: an LED flat (level ratio 1 = average, 2-4 = sum), the
     hot-pixel map (binning or skipping per axis), read noise from dark pairs, e-/ADU from a photon-transfer curve, black
     and glow at 50 s, the Bayer phase (red LED), star SNR against a software-binned full frame, save ms. Linux's binned
     analog registers (3708=64 3709=52 370C=03 3618=00 3612=29 4004=02) are a second pass if banding shows. Props: a
     diffused LED, a red LED, a pinhole star. Same spike, cheap to add: ISP RAW (`0x501F=03`, Linux's choice) against
     today's SNR RAW (`=04`): still Bayer, but through the ISP front end with its black/white pixel correction (hot
     pixels removed before the 8-bit cut, for free?) and lens correction (a gain map); check it stays linear.
     - Camera driver patch (only if binning ships): esp32-camera accepts a binned frame only at `FRAMESIZE_HD`; its
       `resolution[]` table is `const` (flash) with no 1280x960 entry, and `cam_hal.c` drops any non-JPEG frame whose
       byte count differs from the framesize (`FB-SIZE` mismatch, "incomplete frame (PSRAM)"). The full field binned
       needs a 1280x960 entry and `set_framesize` treating it as binned without scaling: a patched copy of the
       component in the repo (a local component overriding the registry one, its licence notice in
       `THIRD_PARTY_NOTICES.md`, the patch kept small and listed so a component update can re-apply it). Until then
       binned frames are the 16:9 crop (75 % of the field).
     - Shipping binning also needs a ruling on the "Photos at the sensor's best" rule (`firmware/link/CLAUDE.md`):
       kept photos use the full frame today; a binned session mode is a reported, user-chosen exception or a rule change.
     - Not worth it (2026-12-07, not tested): the ISP's YUV422 / RGB565 outputs for sessions. They are gamma-encoded
       and denoised/sharpened by the ISP (not linear: breaks darks, stacking and photometry), 2 bytes per pixel (a full
       2560x1920 frame needs 9.8 MB: no single PSRAM block), RGB565 keeps only 5-6 bits per colour, and AWB/AE must be
       pinned. The only appeal (the ISP demosaics, scales and removes defects at its internal 10 bits) is better tested
       through ISP RAW above.
  2. Software 2x2 and 3x3 binning of the stack (superpixel, no interpolation; also cleans the colour of hot pixels):
     prototype `firmware/link/tools/bin_proto.py` on the test night. With the 3x Barlow (0.48″/px, stars
     ~6 px) 2x2/3x3 lose no detail; at 12.5 mm alone (1.43″/px) 2x2 makes stars blockier. Results 2026-12-07 (22
     sessions; the artificial dipper visible only in 051755 and 044014, so also 28 synthetic 6-sigma stars injected into
     each real stack): binning after the readout gives **no gain in a star's total signal-to-noise** (flux SNR 0.83-1.0x
     of full res: the read noise is already in every pixel, regrouping pixels cannot remove it); what it gives is a
     quieter, smoother picture per output pixel (luminance noise 0.54x at 2x2, 0.45x at 3x3, the gain for faint
     extended light such as nebulae on the JPEG) and fewer coloured hot-pixel dots (681 -> 112 / 31 per megapixel), at
     ~+0.5″ star width. Hot pixels must be repaired at full resolution before binning (`_pre`; after binning they smear
     and the repair eats star cores: real-dipper peak SNR 0.96x against 1.31x). Best looks by eye: 2x2 binned planes then
     bilinear (`bin2_pre`, smoothest) and 2x2 then superpixel (`super2+bin2_pre`, crisp stars, quiet background); 3x3 is
     blocky (6 px output pixels); plain superpixel looks like full res. Noise is not white (binned noise 1.14-1.20x the
     1/k ideal). So: an optional 2x2 for the JPEG of faint extended targets, not a sensitivity fix; a real gain needs
     binning before the readout (step 1, if the sensor sums) or a lower-noise sensor (Plans, "Camera Link 2").
- **Exposures beyond 26.8 s need a slower sensor clock, untested (2026-12-09).** The lab's `div`
  (`spike/camera-lab` `firmware/link/src/hw/Lab.cpp:434,504`) stretches every period (`exp <= 53.6 x div` accepted) but
  such frames are untested; a slower SCLK shifted black 67 -> 140-190 (2026-12-08). Bench: level, noise and dark at
  div 2 before any preset over 26 s.
- **Binned ISP RAW for the guide loop, Frame loop and solve (ruling 2026-12-09: they stay full-resolution SNR RAW until
  checked).** Gate: a sky night (or a bench rig with faint stars) comparing, on the same field, the guide star's SNR and
  the solve's star count between full-res SNR RAW and binned set B (the ISP's defect-pixel correction was never tested
  on small stars). If binned is as good: one geometry for every RAW run, half the PSRAM, the 4.9 MB block rule goes.
- **Level match before the sigma clip (design section 5.5), only if a sky night shows frames rejected wholesale
  (`rejected_pct=` per run in the session text).**
- **Camera temperature sensor and a temperature dark library (user 2026-12-09, next camera round).** Every temperature
  so far is the ESP32 die's, not the sensor's; once the camera moves off the shield onto an extended cable with its own
  heatsink, the die says little about the sensor. Dark signal measured ~+9 %/C (doubles every ~8 C).
  - Hardware: a 10 k NTC (B 3950, thin-film or 1.5 mm bead) between the camera module's back and the heatsink, right
    behind the sensor, in thermal paste or thermal epoxy under Kapton (heatsink base next to the module if it can't go
    under it; never on the fins). Divider 3.3 V -> 10 k -> ADC1 pin -> NTC -> GND, 100 nF at the pin (ADC2 is unusable
    with WiFi). Pick a free ADC1 pin from the board file first; wiring goes into `docs/wiring.md`.
  - Firmware: read it per frame, write it into the FITS header (sensor temperature next to the die's) and session.txt;
    match master darks by it. The master name and the FITS already carry the field (`notemp` -> `t<C>`, 5 C steps).
  - Library: masters in 5 C steps of sensor temperature over the nights' range; use the nearest master, or interpolate
    the two around the light's temperature per pixel after taking the bias out (geometric: dark^(1-w) x dark^w, as the
    signal grows exponentially), then the per-frame scale fit on top. The ISP cleanup hides hot pixels only above a
    threshold, so the hot list is the union of both masters' lists. Bench test first: darks at 3 temperatures (fan
    on / half / off), predict the middle one from the outer two, compare with the real one; keep the step size that
    holds the residual near the 3-5 C single-scale residual (0.13-0.42 ADU/px on 2026-12-08).
  - Check the presets again in the cold (weaker dark: more frames may pay, x1 gets worse).
- **Reachable objects filter and stacking presets per object (user 2026-12-07).** Which OpenNGC objects each optics
  preset can show from the user's site, and how to stack them:
  - The matrix: when the telescope is set or changed (Settings > Optics: telescope, eyepieces, Barlows, camera lens), the
    Link computes one row per object and one column per eyepiece x Barlow preset: the frames the faint / clear / good
    presets need, and "core only" when the object is wider than that preset's field. It writes the matrix to the SD card
    (e.g. `/OAFE/CATALOG/reach.bin`, rebuilt from `objects.bin` on any optics change or a new catalog, keyed by an optics
    hash so a stale file is spotted); nothing heavy is computed while browsing.
  - The site: the filter combines the matrix with the Link's site (latitude and longitude from the Drive, as GoTo uses)
    and a date, cheaply at view time: an object counts on a night when its clear preset's time fits the minutes it spends
    above 30 deg while the Sun is below -18 deg ("Tonight", default), or on at least one night of the year ("This year").
    Each object shows its dark hours tonight, the best month, and a hint when it is low or the night is too short. A site
    change needs no matrix rebuild. Later: several nights stacked into one run.
  - The filter: one checkbox "Only what this optics can show" on the catalog / object search (and the star chart's object
    layer) applies the selected optics preset's column and the site; off shows everything as today. Switching the preset
    switches the column, no rebuild.
  - Per object: the suggested session presets, each with its total time in parentheses, e.g. "50 s x2 x60 (50 min)",
    "50 s x2 x250 (3 h 28 min)"; one tap starts the session with it (its dark pair named, "no dark yet" as in the Frame
    presets).
  - Inputs per object: OpenNGC `SurfBr` (from Mag and the axes where empty), the axes against the field, the type
    (clusters by their stars' brightness, not surface brightness), RA/Dec for the site part. Per preset: aperture,
    effective focal length, arcsec/px, field (the eyepiece's field circle and the sensor rectangle, the smaller), and the
    light lost when the exit pupil is wider than the camera lens' entrance pupil (afocal).
  - Estimate 2026-12-07, `firmware/link/tools/reach_estimate.py` (the model in its docstring; assumptions, ±1-1.5 mag
    until calibrated: 42 cm² clear aperture, 25 % throughput incl. Bayer, 13 e- noise per pixel per frame from the
    session logs, suburban sky 20.5 mag/arcsec², 50 deg eyepiece field, 1.4 mm lens entrance pupil). Frames are read-noise
    limited (sky ~0.015 e-/s per pixel at 0.48″/px), so frames needed fall with the square of the frame length: use the
    longest frame (50 s, `kSessionExpMax`: 65500 lines at the longest line; longer needs another sensor timing). Gain x2
    for faint objects: the logs' one-frame noise grows with the gain (0.83 / 1.5 / 3.0 ADU at x1 / x2 / x4), so x4 adds no
    signal-to-noise, clips stars 4x sooner and lights more hot pixels. Stars brighter than ~mag 9 (x1) / ~10.5 (x4) clip
    in a 50 s frame; faintest stars ~mag 15-16 in 20 x 50 s.
  - Counts for the 76/700 kit (OpenNGC v20260501; 25 / 12.5 / 8 mm, none / 2x / 3x / 0.5x, 3.6 mm lens, 1.4 um) at 40 N,
    night of 2026-12-07 (11.3 h of darkness) / at least one night of the year:

    | Eyepiece x Barlow | Field | Light | Galaxies | Nebulae | Globulars | Open cl. | Total | Messier |
    |---|---|---|---|---|---|---|---|---|
    | 25 mm (also 12.5 mm x 0.5x, 8 mm x 0.5x) | 107′ x 92′ | 27 % (65 % at 8 mm) | 511 / 717 | 75 / 101 | 3 / 18 | 149 / 173 | 738 / 1009 | 56 / 76 |
    | 12.5 mm, 25 mm x 2x | 54′ x 46′ | 100 % | 490 / 695 | 72 / 99 | 3 / 17 | 149 / 173 | 714 / 984 | 55 / 77 |
    | 25 mm x 3x | 36′ x 31′ | 100 % | 178 / 367 | 56 / 82 | 2 / 8 | 149 / 173 | 385 / 630 | 28 / 52 |
    | 8 mm | 34′ x 29′ | 100 % | 155 / 332 | 56 / 79 | 2 / 8 | 149 / 173 | 362 / 592 | 28 / 52 |
    | 12.5 mm x 2x | 27′ x 23′ | 100 % | 51 / 119 | 48 / 68 | 0 / 4 | 149 / 173 | 248 / 364 | 23 / 34 |
    | 12.5 mm x 3x (the test sessions) | 18′ x 15′ | 100 % | 10 / 18 | 38 / 56 | 0 / 2 | 149 / 173 | 197 / 249 | 17 / 27 |
    | 8 mm x 2x | 17′ x 15′ | 100 % | 10 / 14 | 37 / 55 | 0 / 1 | 149 / 173 | 196 / 243 | 17 / 25 |
    | 8 mm x 3x | 11′ x 10′ | 100 % | 1 / 2 | 30 / 44 | 0 / 0 | 149 / 173 | 180 / 219 | 16 / 23 |

    Galaxies count whole (OpenNGC `SurfBr` is the mean over the whole disc) or, when that is out of reach, by their core
    (mean SB - 2.5, a guess) if mag 12 or brighter; open clusters by mag <= 11. 12.5 mm alone is the deep-sky choice
    (full light, 1.43″/px, 54′ field); the 25 mm and the reducer gain field, not light (the 2.7 mm exit pupil overfills
    the camera lens). Example presets at 12.5 mm alone, faint / clear / good: M57 x1 / x2 / x5; M27 x14 (12 min) / x54
    (45 min) / x214 (2 h 58 min); M13 x26 (22 min) / x102 (1 h 25 min) / x407 (5 h 39 min); M1 x42 (35 min) / x168
    (2 h 20 min) / x671 (9 h 19 min); M82 core x7 / x25 (21 min) / x98 (1 h 22 min); M51 core x21 / x83 (1 h 09 min) /
    x330 (4 h 35 min). With the 3x Barlow: M57 x18 (15 min) / x71 (59 min) / x283 (3 h 56 min), little else.
  - Calibrate before building: a plate-solved sky session gives the real zero point (Tycho magnitudes against the
    measured star fluxes) and the real e-/ADU per gain; the filter and presets then use measured numbers. Frame counts in
    the hundreds also need: dithering between frames (hot pixels then reject in a sigma-clipped stack), the stack JPEG
    fixes above, and the SD space per session (9.8 MB per RAW frame: 500 frames = 4.9 GB).
- **GitHub Pages: imaging explainer and a setup calculator (user 2026-12-07).** A page on the Pages site (next to the
  location hop in `pages/`, linked from the wiki and the Link's Optics settings) that explains, in plain words with
  pictures: surface brightness against star magnitude, why a nebula needs hours when a star needs seconds, arcsec per
  pixel, field of view, exit pupil against the camera lens, why the frames are read-noise limited (longer frames beat
  more frames; the 50 s frame limit), gain on the 8-bit sensor, darks and dithering, what "faint / clear / good" mean,
  and how the site and season decide what is up in the dark. Then a calculator: the user enters the telescope
  (aperture, focal length), eyepieces, Barlows / reducers, camera (lens focal length, pixel size, sensor size; OV5640
  defaults) and the site (typed, or the browser's location: the Pages site is HTTPS, so GPS works there), and a date,
  and sees per eyepiece x Barlow: field, arcsec/px, light kept, the reachable counts by type tonight and over the year,
  and a searchable object list with the presets (total time in parentheses), dark hours tonight and the best month.
  - The same model as the Link's matrix: one JS module the page and the Link's app both import, or a test that runs both
    on the same inputs, so the two never disagree; `reach_estimate.py` stays the reference.
  - Data: Pages hosts a reduced OpenNGC table (CC BY-SA 4.0 allows it with attribution and the same licence for the
    derived table): only the fields the model needs (id, type, RA, Dec, axes, mag, surface brightness, Messier number,
    common name), ~14k rows, about 0.6 MB as JSON / ~150 KB gzipped (Pages serves gzip), generated by a tool from the
    pinned release, with the credit and licence on the page and in `THIRD_PARTY_NOTICES.md`. Browsers handle it easily:
    the counts are 14k objects x a few presets, and the site part ~14k x 150 time steps per night (milliseconds; the
    year view ~52 nights, well under a second, or in a Worker). This changes the 2026-11-30 decision's "never shipped"
    for OpenNGC on Pages only (the Link still builds `objects.bin` itself): record it in CLAUDE.md Decisions when built.
  - Stock Safari / Chrome / Firefox, phone-first, the five languages like the app; wiki page updated in the same change.
    After the calibration session, show measured numbers and say which inputs are assumptions.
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
  - Downloads: the posted SD read (`sd::post`) runs only when no `sd::job` waits, so back-to-back jobs (stack task,
    catalog build) can stall a download; a `lastWasJob` flag in `hw/Sd` `run()` if the bench ever shows it.
  - Pre-existing: `hw/Sd` `run()` skips jobs while `card == nullptr`, so a card pulled mid-download leaks the `FILE*`
    (`fileCloseJob` never runs).
  - USB drive mode (asked 2026-12-07): the native USB port shows the SD card to a PC as a thumb drive (TinyUSB MSC,
    with a CDC console beside it). The Link unmounts the card while the PC has it (no session, stack or download
    then) and remounts it at eject. USB full speed: ~1 MB/s at best. Plan (user 2026-12-07): the native port moves
    from USB Serial/JTAG to TinyUSB (OTG) for good, as one composite device: the CDC console always, the MSC drive
    always enumerated; a Settings toggle "USB drive" only presents the card (media present) or hides it (not ready),
    refused while a session, stack, download or update runs. Flashing over that port: the 1200-baud touch into the
    ROM loader (Arduino's TinyUSB CDC), else the BOOT button; a crash before USB starts needs the button; JTAG is lost.
  - Card dump (`OAFE_CARDDUMP`): over 4.5 GB it hung 6 times (no reply until an esptool hard reset), dropped bytes
    (the 1 s TX timeout) and got WiFi log lines inside the file data; the CRC caught every one and the bench script
    resets and retries. Keep the log off the port during a get, and find the stall (USB Serial/JTAG write or the SD job).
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
- **bridge-webui review minors (archived 2026-12-08).** About 25 "minor (deferred)" review notes from the first Link
  web UI round live only in `plans/archive/bridge-webui/progress.md`; sort them (most may be gone with later rounds)
  and keep the live ones here.
- **Release pipeline (round 10).** The leak scan's path and e-mail patterns could hit by chance in compressed data (the
  gzipped app): an exact `ALLOW` entry, never a broad one.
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
- **Per-frame calibration is slow on the device (camera re-bench 2026-12-10).** `calib frame` takes ~4.4 s with no
  master and ~6.9-7.1 s with one (design.md §5.8 expected 0.1-0.2 s), master prep 19.3 s (design 3-6 s); with the save
  it sets the pace of any exposure under ~8.6 s (`core/Darks`, `app/ses.js` estimates). Profile `calibFrame` on the
  board (PSRAM access pattern, the high-pass and k-fit loops, `calibYield` ticks) and speed it up; then lower the
  estimate constants.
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
- **Southern Hemisphere (roadmap, user 2026-12-07).** The automatic alignment's true-home stage (`:XHS`, today
  northern only: a southern site only goes home) and Set home from a solve (refused `homesouth`) for southern sites:
  the south celestial pole, upstream's `currentRA` +12 h rule and its GoTo flip there; then a bench check of polar
  alignment by plate solving against the south pole.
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
- **Camera "Link 2" (user 2026-12-07: kept as a plan, nothing ordered; after the software binning results).**
  - ESP32-P4 with a Sony IMX462 / IMX290 (2.9 µm, ~1-2.7 e- read noise against the OV5640's ~13 e-, 12-bit,
    4.3x the pixel area). Boards: Waveshare ESP32-P4-NANO / P4-WIFI6 (32 MB PSRAM, ESP32-C6 WiFi over SDIO via
    esp_hosted with softAP examples, ~30 Mbps, 2-lane CSI, 15-pin FPC, TF slot). No IMX290/462 driver exists for
    `esp_cam_sensor`: we write one from Sony datasheet facts (Linux `imx290.c` is GPL-2.0-only: never copy it; the
    Apache-2.0 `esp_cam_sensor_imx` (IMX219/708) is a template). Long exposure is the main risk: stock ~7.8 s, HMAX and
    VMAX at their limits ~116 s in principle, Sony guarantees ~1 s; at ~1 e- read noise short frames cost little, so a
    stack of 8 s frames may do. Also: chip revision v1.x vs v3.x binaries (v3 needs IDF 5.5.3+), host and C6
    esp_hosted versions must match (a second signed firmware to ship), board size, power and heat in the camera cap, a
    new afocal lens (M12 ≤5.7 mm fills the width behind a 12.5 mm eyepiece). Estimate ~6-9 weeks to parity. Spike
    purchase (~$70-90): a P4-NANO or P4-WIFI6 kit (check the chip revision; bring up the bundled OV5647 first) and an
    Arducam B0647 (IMX290, 15-pin) or B0423 (IMX462, 22-pin + 22->15 cable), no Pivariety SKUs (bridge chip). Optional:
    a Pi Zero 2 W to measure the IMX462's real long-exposure limit under Linux before writing the P4 driver.
  - Alternative to weigh (not chosen): the Link on a Raspberry Pi Zero 2 W. `src/core` (~19.5k of 38.8k lines, C++17,
    host-tested) ports as is; `hw/` and `net/` are rewritten (libcamera, files, NetworkManager, `/dev/serial0`, a small
    HTTP server); mainline Linux drives the IMX462. Costs: ~30 s boot, SD corruption on power cuts (read-only root),
    a different install and signed-update story, 0.6-2.5 W. Arduino-class boards are too small or carry worse sensors;
    other Linux boards (Luckfox Pico, Milk-V Duo, Radxa Zero 3) have thinner IMX462 support.
- **B6: the Link's stack against the PC prototype (camera round, open).** Needs the 2026-12-08 frames written to the card (a card reader, or the Link on a network the bench PC can reach; the lab build's USB drive is read-only by design), then stack them on the Link and compare with the PC prototype's stack (noise, hot-pixel repair, rejected fraction).
- **A dark re-stack cannot replace a master.** It writes no `OAFEBIAS` (no bias is saved with a dark run's frames) and never replaces a master, so a dark run whose stack failed cannot be repaired by Stack again; read `bias=` back from the run's text and let the re-stack write the master (camera round t08).

## Debate
- **Phone STOP bar flickers: router test and wiki note left (bench 2026-12-04, cause found 2026-12-05).** Page side
  fixed in v0.20 (A1 kick log and IP in status, A2 mount-state push, `:XNF` slow poll, bar grace). What is left: change
  one setting at a time on the home WiFi (list under "To try") with a 150 s ping after each, then write a wiki
  note for users with WPA3 / 802.11ax routers. Record of the measurements:
  - Measured from the PC 2026-12-04 (Link 0.19.0-beta.1 on the home WiFi, RSSI -52 dBm, mount idle, no live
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
    | the home WiFi (WPA3-Personal only, 802.11ax router, channel 11, RSSI -48 dBm) | 5 | 153 ms | ~70 | 1.8 s |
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
    - To try (the user's call, not done yet): change one router setting at a time on the home WiFi, with a
      150 s ping after each:
      - WPA2/WPA3 mixed mode, or WPA2 only;
      - 802.11ax extras off: target wake time, OFDMA, airtime fairness, band steering or Smart Connect,
        multicast-to-unicast;
      - DTIM 1.
      Then write a wiki note for users with WPA3/802.11ax routers.
- Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s) not checked (bench-test.md, Drive motion).
- USB transmit dead on our board (2026-11-10): USART1 configured and receiving (PC -> board works), but nothing reaches
  COM6, even bytes written straight to USART1 DR over SWD; PA9 idles high as AF push-pull. Suspect the PA9 -> CH340C
  RXD (pin 3) trace/resistor. Bench LX200 runs over USART2 meanwhile. Continuity check later (PSU and USB off).
- Other boards (ramps, esp32, rp2040) are not compiled locally after the STM32 changes to shared files (`f_serial.hpp`,
  `MeadeParserSet.cpp`, `SiderealClock.cpp`, `Configuration_adv.hpp`); only native tests and `robin_e3` run in the
  gate. Run them once those toolchains are installed, or rely on upstream CI.
