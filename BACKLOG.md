# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Incoming
<!-- The maintainer adds anything here, in any form. Claude empties it at every triage. -->

## Milestones
### m12-prime-phone — one controlling phone, the others watch and STOP · status: active · est. 2 d
- [x] t01 core/Prime, net/Prime (NVS), console `prime`
- [x] t02 Arbiter watcher gate, HTTP STOP pseudo-client
- [x] t03 WebSocket ids and roles, Stellarium notices, handover
- [x] t04 HTTP gate, /api/prime, /api/stop, push `prm`, control GETs
- [x] t05 page: prime.js, five languages, mock
- [x] t07 self-test cases, docs, wiki
- [ ] t08 bench (two phones, Stellarium, a watcher's /update)
### m03-drive-stop-rules — the Link sees every LCD STOP; Drive motion and LCD leftovers closed · status: built, waits for bench · est. 14 h
- [x] t01 Drive `core/meade`, Mount: STOP counter, `:XU#` field 18 `stops` (LCD STOP, `:Q#`, RA tracking limit)
- [x] t02 Link `XnPoller`, `core/Solve`, `core/Frame`: run gates compare the STOP count with their start
- [x] t03 Drive motion: `:Q#` ends idle after a move begun from idle or a step/fine move; hold release by its owner
- [x] t04 parity: `:XNZ0#` after a Link restart, `ClockSync` `:SC`/`:SL` again after a Drive reset, same-tick click
- [x] t05 Drive LCD: lock tags fit fr/es/tr, SET SITE on a never-stored board, screen saver ended by motion
- [ ] t06 bench (Drive on its 12/24 V supply + Link; one m08 build tests m03 and m08)
- Notes: branch `feature/m03-drive-stop-rules`, local only. Closes the v0.20 parked Fixes B2, B3, B5, C2 (window), Z
  (both), "Step move during a GoTo started from idle" (+F1) and the v0.19 "STOP counter in `:XU#`" (fixes-triage
  2026-12-19 confirmed each on the branch). Left open from C2: the DEC turn sign and the Auto thresholds, first guesses
  to confirm under the sky.
  - t06 checks: +1 on field 18 per LCD STOP; step during a GoTo from idle ends idle; GoTo from tracking keeps tracking;
    Go home + STOP from idle and from tracking; two phones holding one axis; alignment ends on an LCD STOP; the Turkish
    "Burayi takip et" row.
### m08-lcd-network — networks and the update channel from the LCD and the USB console · status: built, waits for bench · est. 16 h
- [x] t01 `:XNS` saved-network list, join, Own WiFi (Drive parser, Link `XnPoller`/`net/Wifi`, `ReplyShape`)
- [x] t02 Drive LCD Network page: Saved networks bar, join, five LCD languages
- [x] t03 Drive LCD Settings > System > Updates: channel row over `:XNC`
- [x] t04 USB console `wifi scan|own|list|remove` (`core/Console`, `tools/oafe_console.py`)
- [x] t05 `lcd_render`, wiki, `docs/lx200-extensions.md`, review fixes
- [ ] t06 bench (with m03's build)
- Notes: branch `feature/m08-lcd-network` (on m03), local only. `:XU#` field 19 `nets`.
  - t06 checks: the saved list matches `wifi list` (`*` on the joined one, long names cut); Own WiFi Auto -> On -> Off
    -> Auto followed by the access point within ~20 s; join the network the Link is already on; the Updates row matches
    `channel` (end on Beta); `wifi scan` with the access point up; an old Drive with the new Link.
### m15-lcd-priority — the Drive LCD has priority over LX200 moves · status: built, waits for m08 bench · est. 1.5 d
- [x] t01 Drive: LCD-move flag, pre-dispatch gate, `:XU#` field 20
- [x] t02 Link: field 20, runs end "lcd", guiding pauses
- [x] t03 page: banner, `MS_REPLY`, five languages, shot
- [x] t04 docs
- [ ] t05 bench (needs m08): the Fixes item "Bench: Drive LCD priority (m15)"
- Notes: branch `feature/m15-lcd-priority` (on m08), local only; `plans/m15-lcd-priority/` on the branch. `:XU#` fields
  20 `lcd`, 21 `lcdn`. User 2026-12-11: "the Drive LCD always has priority".
### m16-pages-compare — compare stacks and frames in the browser on the Pages site, nothing uploaded · status: active · est. 1.5 d
- [ ] t01 `pages/fits.js`, `pages/exif.js`: FITS and JPEG EXIF readers, node tests
- [ ] t02 `pages/imgcore.js`: units (Link files in 8-bit ADU), orientation, debayer, statistics, stretch, probe
- [ ] t03 `pages/compare.worker.js` + page: load, caps, grid, shared view, per-image controls, linked stretch
- [ ] t04 blink, header table, probe UI, labels and grouping (`pages/labels.js`)
- [ ] t05 five languages, links, `sw.js`, wiki page, CHANGELOG
- Notes: user 2026-12-10, redesigned 2026-12-19 as the first of three (m16 viewer, m18 device values, m26 image
  database). Spec `plans/m16-pages-compare/design.md` (rulings 1-11), plan `plan.md`. Pages-only (approach A).
### m17-pages-measure — the compare page gives normalised numbers and graphs across rigs and versions · status: planned · est. 1.5 d
- [ ] t01 `pages/` optics from the FITS cards or typed: effective focal length, arcsec/px, field, pupils, area
- [ ] t02 Worker star measures: star finder, FWHM in arcsec, background and noise, SNR, faintest star where solved
- [ ] t03 conditions and normalisation: altitude, airmass, Moon note; SNR per sqrt(exposure), per area, at an airmass
- [ ] t04 graphs: SNR vs total exposure, faintest mag vs time, FWHM vs altitude, noise vs gain
- [ ] t05 `pages/lang` five languages, wiki
- Notes: hardware-free; depends on m16 (faintest magnitude also on m18's zero point).
  - Optics reuse `pages/rig.js`/`reach.js`: telescope (aperture, focal length), eyepiece, Barlow / reducer, camera lens;
    exit pupil against the lens' entrance pupil = light lost.
  - Site latitude from the image or typed, never required; date/time and target give altitude and airmass; the Moon's
    position and phase give a rough sky-brightness note.
  - Graphs: the square-root line drawn for reference; one series per rig / preset / firmware version.
### m18-sky-meter — the Link measures the sky brightness (SQM) at each session's end and writes it with the optics as separate values · status: active · est. 2 d (1-1.5 elapsed)
- [ ] t01 two-block FITS headers (one reader helper) and optics cards (TELFOCAL, EYEPFL, EYEPAFOV, BARLOW, CAMLENS,
  CAMPOS; FOCALLEN kept) in FITS and EXIF; camera-lens prompt on the phone
- [ ] t02 `core/Photometry`: forced aperture photometry at catalog positions, zero point, sky per star, Sun/Moon flags
- [ ] t03 session end: last light frame measured before the stack, SKY cards, `sky:` line, re-stack copy
- [ ] t04 phone value, `pages/calc?sky=`, five languages, wiki, CHANGELOG
- [ ] t06 sky night (bench, user's go): values vs a typical SQM, zero point across the frame, star counts per eyepiece
- Notes: design `plans/m18-sky-meter/design.md`, plan `plan.md` (approved 2026-12-19). Numbers are a model until t06:
  25 mm gives 13-18 usable stars, 12.5 mm often `fewstars`; dark sites get a lower bound (`floor`); no master dark ->
  no SQM. Measure sky (C, zenith) moved to m27.

### m19-usb-drive — the Link's native USB shows the SD card to a PC as a thumb drive · status: planned · est. 1.5 d
- [ ] t01 Link native port to TinyUSB composite: CDC console (same gates), 1200-baud touch into the ROM loader
- [ ] t02 `hw/Sd` MSC: media present / not ready, unmount while the PC has it, remount at eject; host tests
- [ ] t03 Settings toggle "USB drive" (refused while a session, stack, download or update runs), API, page, five languages
- [ ] t04 `tools/oafe_console.py`, self-test runner, card dump on the new CDC; installer flashing path if it uses the port
- [ ] t05 docs: Manual-Installation, `docs/installer.md` + wiki copy, wiki Advanced Usage, `firmware/link/CLAUDE.md`, Decision
- [ ] t06 bench: Windows, macOS, Linux mount and eject, copy speed, flash by touch, console beside the drive
- Notes: user 2026-12-07 (plan: the native port moves from USB Serial/JTAG to TinyUSB for good, one composite device,
  the MSC drive always enumerated; the toggle only presents or hides the media). USB full speed: ~1 MB/s at best.
  - Ask at start (open since 2026-12-10): JTAG is lost and flashing goes by the 1200-baud touch or the BOOT button (a
    crash before USB starts needs the button): accepted?
### m20-mount-check — RA and DEC tightness, balance and belt tension measured from the drivers' load · status: planned · est. 1.5 d
- [ ] t01 Drive Mount: read `SG_RESULT`/`CS_ACTUAL` along a fixed-speed test slew, LX200 extension, Link `ReplyShape`
- [ ] t02 Link `core/`+`hw/`: the run (both axes and directions), baseline store, comparison; host tests
- [ ] t03 Link: the three verdicts (tightness profile, balance, tension with the measured backlash)
- [ ] t04 `app/` page: profile graph and verdicts against the baseline, five languages, wiki, `docs/lx200-extensions.md`
- [ ] t05 bench on the rig: baseline, a deliberately unbalanced run, a re-run after adjusting
- Notes: user 2026-12-11; Drive bench for every check; the run stops on any STOP and yields to the LCD (m15).
  - TMC2209 on single-wire UART (`docs/wiring.md`): StallGuard `SG_RESULT` (back-EMF; lower = more load; StealthChop
    only, medium-to-high speed, so a fixed-speed slew, never sidereal tracking) and `CS_ACTUAL` (with CoolStep).
    Upstream already reads `cs_actual` and sets `SGTHRS` (`Mount.cpp` ~562).
  - Relative values only (speed, current, motor, temperature): each rig stores a baseline. RA and DEC only (AZ, ALT and
    focus less prone to backlash; the ALT's modded 28BYJ-48 may not give a usable reading).
  - Tightness: binding points and eccentric gears show as peaks. Balance: RA east vs west, DEC north vs south. Tension:
    load with the backlash already measured (guide calibration DEC up to ~10 s, solves around a direction change): high
    load + low backlash = too tight, low load + high backlash = too loose.
### m21-sky-benchmark — one short and one long sky test, the same on every rig · status: planned · est. 2 d
- [ ] t01 `core/` field pick from the site latitude (north and south fields), Tycho magnitudes from the card; tests
- [ ] t02 `hw/Session` short test: GoTo, plate solve, a fixed sequence
- [ ] t03 `hw/Session` long test: every default Frame preset at the default frame count, with its dark
- [ ] t04 `core/` metrics and report beside the session and in the FITS
- [ ] t05 `app/` page: start, location prompt before each run, results; five languages, wiki
- [ ] t06 sky nights (several)
- Notes: user 2026-12-09. Depends on m18 (zero point) and sky nights. Compares telescopes, cameras and firmware
  versions; sky conditions move the numbers as much as hardware does, so compare relative to the background and repeat
  on several nights. Feeds the zero point and e-/ADU to m22.
  - Fields: one that never sets, not a single bright star (Polaris mag 2 and Vega mag 0 clip in long 8-bit frames).
    North: the North Polar Sequence (mag ~2 to 12+, near-constant altitude). South: the field around σ Octantis (mag
    5.4) or a Cousins E-region at Dec -45° (circumpolar south of 45° S).
  - Short test e.g. 10 x 10 s at x2; long test today `10x2,10x4,20x2,20x4`.
  - Numbers: zero point (ADU/s for a star of a given magnitude), faintest star, FWHM in arcsec, background level and
    noise, conditions (altitude, Moon phase and distance, sky background, sensor and die temperature).
  - The page asks before each run whether to include the location in its files, whatever the setting says.
  - Ask at start (open since 2026-12-10): ship the short test alone first? Which fixed sequence and report form?
### m22-reach-filter — the catalog shows what the selected optics can reach from the site, with session presets · status: planned · est. 2 d
- [ ] t01 Link `core/` reach matrix from `objects.bin` per optics preset, `/OAFE/CATALOG/reach.bin`; test vs `reach_estimate.py`
- [ ] t02 Link view-time site filter: "Tonight" / "Next 5 nights", dark hours, low and short-night hints
- [ ] t03 `app/` catalog, object search and star chart layer: "Only what this optics can show"
- [ ] t04 `app/` per-object session presets with total time, one tap starts the session
- [ ] t05 five languages, wiki
- [ ] t06 measured constants (m18, m21) in place of the assumptions; sky check of a few predictions
- Notes: user 2026-12-07. "Calibrate before building": after m18 and m21. The Pages calculator (`pages/reach.js`,
  m10/m13) already runs the same model for any rig and site.
  - Matrix: one row per object, one column per eyepiece x Barlow preset: frames for faint / clear / good, "core only"
    when wider than that field; rebuilt on an optics change or a new catalog, keyed by an optics hash; nothing heavy
    while browsing. A site change needs no rebuild.
  - Site: an object counts when its clear preset's time fits its minutes above 30° with the Sun below -18° (Moon
    included). No full-year view on the Link (user 2026-12-12: CPU; the year view stays on the Pages calculator).
  - Presets e.g. "50 s x2 x60 (50 min)", "50 s x2 x250 (3 h 28 min)"; the session starts with its dark pair named, "no
    dark yet" as in the Frame presets. Switching the optics preset switches the column, no rebuild.
  - Inputs per object: OpenNGC `SurfBr` (from Mag and the axes where empty), axes against the field, type (clusters by
    their stars' brightness), RA/Dec. Per preset: aperture, effective focal length, arcsec/px, field (the eyepiece's
    field circle and the sensor rectangle, the smaller), light lost when the exit pupil is wider than the camera lens'
    entrance pupil (afocal).
  - Estimate 2026-12-07 (`firmware/link/tools/reach_estimate.py`, model in its docstring; ±1-1.5 mag until calibrated:
    42 cm² clear aperture, 25 % throughput incl. Bayer, 13 e- noise per pixel per frame, suburban sky 20.5 mag/arcsec²,
    50 deg eyepiece field, 1.4 mm lens entrance pupil). Frames are read-noise limited (sky ~0.015 e-/s per pixel at
    0.48″/px), so frames needed fall with the square of the frame length: use the longest frame (26 s,
    `kSessionExpMax`: 26.8 s at the 10 MHz sensor clock). Gain x2 for faint objects (one-frame noise 0.83 / 1.5 / 3.0
    ADU at x1 / x2 / x4: x4 adds no SNR, clips stars 4x sooner, lights more hot pixels). Stars brighter than ~mag 9 (x1)
    / ~10.5 (x4) clip in a 50 s frame; faintest stars ~mag 15-16 in 20 x 50 s.
  - Counts for the 76/700 kit (OpenNGC v20260501; 25 / 12.5 / 8 mm, none / 2x / 3x / 0.5x, 3.6 mm lens, 1.4 um) at 40 N,
    night of 2026-12-07 (11.3 h of darkness) / at least one night of the year, 26 s frames (re-run 2026-12-11; the Pages
    calculator gives the same numbers for any rig and site):

    | Eyepiece x Barlow | Field | Light | Galaxies | Nebulae | Globulars | Open cl. | Total | Messier |
    |---|---|---|---|---|---|---|---|---|
    | 25 mm (also 12.5 mm x 0.5x, 8 mm x 0.5x) | 107′ x 92′ | 27 % (65 % at 8 mm) | 392 / 595 | 69 / 94 | 3 / 13 | 149 / 173 | 613 / 875 | 47 / 71 |
    | 12.5 mm, 25 mm x 2x | 54′ x 46′ | 100 % | 370 / 571 | 66 / 93 | 3 / 13 | 149 / 173 | 588 / 850 | 44 / 69 |
    | 25 mm x 3x | 36′ x 31′ | 100 % | 83 / 175 | 52 / 74 | 1 / 7 | 149 / 173 | 285 / 429 | 25 / 42 |
    | 8 mm | 34′ x 29′ | 100 % | 72 / 146 | 52 / 74 | 1 / 5 | 149 / 173 | 274 / 398 | 25 / 38 |
    | 12.5 mm x 2x | 27′ x 23′ | 100 % | 24 / 39 | 41 / 61 | 0 / 4 | 149 / 173 | 214 / 277 | 19 / 30 |
    | 12.5 mm x 3x (the test sessions) | 18′ x 15′ | 100 % | 6 / 8 | 35 / 52 | 0 / 1 | 149 / 173 | 190 / 234 | 16 / 24 |
    | 8 mm x 2x | 17′ x 15′ | 100 % | 5 / 7 | 34 / 51 | 0 / 0 | 149 / 173 | 188 / 231 | 16 / 23 |
    | 8 mm x 3x | 11′ x 10′ | 100 % | 0 / 1 | 27 / 39 | 0 / 0 | 149 / 173 | 176 / 213 | 16 / 22 |

    Galaxies count whole (OpenNGC `SurfBr` is the mean over the whole disc) or, when that is out of reach, by their core
    (mean SB - 2.5, a guess) if mag 12 or brighter; open clusters by mag <= 11. 12.5 mm alone is the deep-sky choice
    (full light, 1.43″/px, 54′ field); the 25 mm and the reducer gain field, not light (the 2.7 mm exit pupil overfills
    the camera lens). Example presets at 12.5 mm alone, faint / clear / good: M57 x1 / x4 / x16 (7 min); M27 x48
    (21 min) / x190 (1 h 22 min) / x758 (5 h 28 min); M13 x91 (39 min) / x363 (2 h 37 min) / over 999; M1 x150
    (1 h 05 min) / x600 (4 h 20 min) / over 999; M82 core x22 (10 min) / x86 (37 min) / x343 (2 h 29 min); M51 core x74
    (32 min) / x294 (2 h 07 min) / over 999. With the 3x Barlow: M57 x64 (28 min) / x256 (1 h 51 min) / over 999,
    little else.
  - Frame counts in the hundreds also need dithering (shipped v0.22; hot pixels then reject in the sigma-clipped stack)
    and SD space (2.4 MB per binned RAW frame: 500 frames ~1.2 GB).
### m23-moon-sessions — a Moon preset: meter once, lock, many short frames · status: planned · est. 1.5 d
- [ ] t01 Link `hw/Session` Moon kind: meter the disc once, lock the exposure, gain x1, 50+ frames, no dark
- [ ] t02 Link `hw/Frame`/`hw/Solve`: re-centre the Moon by Centre on target every N frames (no Drive change)
- [ ] t03 `app/` Camera session picker: Moon preset (dark-frame box skipped), five languages, wiki
- [ ] t04 sky night
- Notes: user decision 2026-12-05 (a later round). Builds on the session presets and Auto exposure of round v0.21.
  Brightness changes with phase, altitude and haze, so meter at the start; turbulence averages out over many frames.
  - Default chosen here: no lunar rate (the Moon drifts ~0.5 deg/h at the sidereal rate: re-centre) and binned RAW
    (~1.3 s saves). Ask at start (open since 2026-12-10): a lunar tracking rate on the Drive instead (Drive + Link +
    LCD tracking row, parity) and/or a smaller frame or JPEG mode for lucky imaging? Either adds a task.
### m24-southern-sky — automatic alignment and Set home from a solve work at southern sites · status: planned · est. 1.5 d
- [ ] t01 Drive Mount: upstream's `currentRA` +12 h rule and GoTo flip south (`CalculateStepperPositions`), guarded; tests
- [ ] t02 Link `hw/Solve` true-home stage `:XHS` for southern sites (south celestial pole)
- [ ] t03 Link `hw/Solve`: Set home from a solve at southern sites (the `homesouth` refusal goes)
- [ ] t04 Link polar loop: plate solving against the south pole (refracted pole); tests with a typed southern site
- [ ] t05 docs, wiki; bench with a typed southern site
- Notes: roadmap, user 2026-12-07. Today a southern site only goes home in the true-home stage. A southern-sky check
  needs a southern tester.
  - Ask at start (open since 2026-12-10): build with host tests and a typed site, marked unverified, or wait?
### m25-pointing-model — GoTos corrected by a model fitted from solved points · status: planned · est. 2 d
- [ ] t01 `plans/m25-pointing-model/design.md`: place, terms, storage, reset by STOP / Sync / Set home
- [ ] t02 Link `core/Pointing`: least-squares fit; synthetic-data tests
- [ ] t03 Link `hw/Solve`: every solve after a GoTo adds a (target, solved) point
- [ ] t04 GoTos corrected (phone, Stellarium through the arbiter, Centre); Drive side with Link parity if chosen
- [ ] t05 `app/` page: model status, points, clear; five languages, wiki
- [ ] t06 sky night: GoTo error before and after across the sky
- Notes: today OAT keeps one sync offset; the second star only checks and re-syncs. Plate solving makes many points
  cheap. Terms: index offsets, cone, polar error.
  - Ask at start: the Link corrects targets before `:Sr`/`:Sd`/`:MS` (LCD GoTos stay uncorrected) or the Drive does (every
    GoTo, a Drive + Link change)?

### m26-image-db — a shared image database in its own public repo, browsed on the Pages site · status: planned · est. 2 d
- [ ] t01 the image repo: layout, licence, contribution guidelines with the required values (user decides the list)
- [ ] t02 intake validator (CI in the image repo): rejects a file missing a required value, out of range, or carrying
  exact coordinates; checks presence, range and consistency only (it cannot prove the device wrote them)
- [ ] t03 `pages/compare`: contribution export (latitude rounded, no longitude, GPS stripped before the file leaves the browser)
- [ ] t04 Pages gallery: index from the image repo, match by rig (latitude band, camera, telescope, eyepiece, Barlow,
  temperature, sky brightness), opens images in the m16 viewer (`addImage`)
- [ ] t05 five languages, wiki, CONTRIBUTING in the image repo
- Notes: user 2026-12-19. Benchmark across similar rigs, show users what to expect, derive better settings later.
  - Export rule (m18 design): `SKYALT`/`SKYALTB` re-binned or stripped, compare sky values only with the same `SKYMETH`.
  Contributions by e-mail or GitHub PR for now. Images in a separate public repo from the start (never in this repo's
  history). Depends on m16 and m18 (sky brightness computed on the device, written to FITS and EXIF). Latitude rounded,
  no longitude (the Link's location setting already has off / fuzzy / lat / exact: `core/Optics opticsSite`).
  - Ask at start: the required values, the repo name and licence (CC BY 4.0 proposed), permission to create the repo,
    FITS or JPEG plus metadata only (GitHub size limits).

### m27-sky-zenith — Measure sky button: the mount goes to the zenith, measures the sky, goes back · status: planned · est. 1 d
- [ ] t01 Link run: zenith GoTo (HA -0.3 h, Dec = latitude) from `:XGL#`/`:Gt#`, own move gate from idle, lease, STOP,
  RA-ring limit check on the Link (the Drive never refuses for limits), return to the tracked target or home
- [ ] t02 one session-mode frame (longer exposure allowed), m18 photometry, sky log `NIGHTS/<night>/SKY.txt`, card scan
- [ ] t03 Camera page button and progress, five languages, wiki
- Notes: rulings in `plans/m18-sky-meter/design.md` "m27-sky-zenith" (user 2026-12-19: zenith, SQM only). After the
  m03 -> m08 -> m15 chain lands it also gets m03's STOP count and m15's LCD-move gate. Depends on m18.

## Fixes
<!-- Bugs and small changes that are not worth a milestone; each ships as a fix. -->
- [ ] **A hold run outlives a handover (found 2026-12-19, m12 + m03's Z).** A phone demoted while it holds an AZ/ALT
  pad keeps its run: its release (`:XSQ`) is refused as a watcher's, and with m03's Z the new prime's release of that
  axis is dropped too (the run is another client's), so only a STOP ends it. Fix: at a handover the Link ends the
  demoted phone's hold runs (`dropMotionOf` plus its `:XSQ`), as at its disconnect; after m03 merges. (patch)
- [ ] **Bench test: supply-sense calibration with the cheap resistors (user 2026-12-16).** Checks that the divider
  (R_top 100 k, R_bot 10 k, the board's R20 4.7 k pull-up) plus `SUPPLY_SENSE_CAL` lands in the right window with
  parts that may not be 1 %. Model (node = (Vs/R_top + 3.3/R20) / (1/R_top + 1/R_bot + 1/R20), firmware decodes with
  nominal values): uncalibrated, R_bot +-5 % reads +-1.2 to 1.5 V off, R_top +-5 % +-0.5 to 1.1 V, R20 +-5 % +-0.4 to
  0.8 V, all three worst case +-2.6 to 3.0 V (enough to read a 15 V supply as 12 V); a 3 % error in the 3.3 V rail is 3 %
  of the reading (the firmware assumes exactly 3.3 V). After a one-point gain calibration at 20 V the residual is about
  +-0.6 V at 12 V, +-0.4 V at 15 V and +-0.3 V at 24 V with R_top and R_bot at 1 % and R20 at 5 % (+-1.0 / 0.65 / 0.5 V
  with all three at 5 %).
  - Steps: measure R_top, R_bot (and R20 on the board if reachable) with a meter and write them down; fit the plug;
    with `SUPPLY_SENSE_CAL 1.0` and a ~20 V supply read the shown voltage and the meter voltage; set
    `SUPPLY_SENSE_CAL` = meter / shown; then check 12 V, 15 V (the PD trigger) and 24 V if available: the shown value
    against the meter, and that the applied choice (`Auto 15 15.x`) is the right one at each.
  - Pass: shown within about 0.6 V of the meter at every supply used, and no supply lands in the wrong window. Record the
    readings; if the 12 V or 15 V error is larger than the model, fix the model or the docs.
  - Docs follow-up: check the docs' "1 % on R_bot is about 0.25-0.3 V" against the bench numbers, then say in
    `docs/wiring.md` and the wiki Supply-Sense page that the 20 V calibration is required with 5 % parts. (bench,
    trivial)
- [ ] **Live view vs WiFi (camera bench step 6, skipped 2026-12-09).** Without the stream the Link answered fine (ping 6 ms
  average, no loss, file downloads ~390 KB/s, lab image `spike/camera-lab` bf25385's parent d5593bc). After `cam on`
  with a phone page open (live view on :81), the Link stopped answering on WiFi while it still reported the network
  joined (rssi -37): no ping, no HTTP, `ws: kick slot 0 silent` repeating. Closing the phone page brought ping back
  after ~80 s but at 300-870 ms, and HTTP still timed out minutes later (die ~60-70 C). Measure properly: ping, API
  time and download speed with the stream on and off, the stream's frame rate and size, then find what blocks lwIP or
  httpd (stream task priority, socket send buffer, the :81 server holding a socket). Check the release build too. (patch)
- [ ] **Self-test of `/api/files` (written in fix/link-net-batch) not run yet:** run it on the bench on a card marked
  `SCRATCH.TXT` (its card tests format the card). (trivial)
- [ ] **The 40 s x4 dark master on the bench card is bad** (median 132 against 94/104 for 30 s/50 s x4): redo it. (trivial)
- [ ] link-perf WiFi path (bench 2026-12-07): mostly the home WiFi (13 ms ping on the Link's own access point against
  100-350 ms at home); Link-side suspects (`cam_task` at the WiFi task's priority, flash/PSRAM bus contention) not ruled
  out. Router test: see the Phone STOP bar item. (patch)
- [ ] A 20-frame session lost one exposure slot (bench t10, cause unproven: the driver's early handover missing once is the lead); the loop now logs "frame N: M exposure slot(s) lost before it", read the next night's log (patch)
- [ ] The silent chip reset right after a stack started (bench t10; the stack task now has 12 KB, the cause is unproven: a brownout or glitch fits better than overflow); the boot log now names the reset reason: after any unexplained reboot read it, a reason other than 11 (ESP_RST_USB, the flasher's own reset) is the lead (patch)
- [ ] Bench re-checks owed by m01: calibration and frame times with a download running (the camera task drops to
  priority 1 during `calibFrame`), the lost exposure slot (t04, needs a dark cap) and a 2-pair Create dark frames run
  (confirms that binned RAW ended the 2-pair `lowmem` of 2026-12-07). (patch)
- [ ] **Bench test: camera temperature sensor (m14, built 2026-12-19, not bench-tested).** Fit the NTC (docs/wiring.md,
  "Camera temperature sensor"; the sensor is On by default since beta.7), then:
  - the pull-down probe (patch beta.7, `hw/CamTemp`): with NO NTC fitted (GPIO2 floating) it must read no reading
    ("--", darks `notemp`, a probe under 200 mV); with the NTC fitted the reading must equal the one without the probe
    (the pull-down is off for the real read) and trusted 30 s after boot; and on a board with the IO2 LED and no NTC
    it must also show none. Check that `gpio_pulldown_en` takes effect on a pad in ADC use. The probe must be verified before a stable
    release with the sensor On by default (a floating pin that the pull-down does not reach would key random
    `_t<C>` darks). (trivial)
  - measure the open-NTC ADC reading (NTC unplugged, divider alone) and validate the 3050 mV cut-off: it must read "no
    reading", never a cold temperature; compare the fitted reading with a thermometer (room, ice water) and look for the
    IO2 LED's pull on a cold node. (trivial)
  - the stack task's headroom: it grew about +250 B on the last bench headroom of 3384 B; read `stack end (stack task
    left ...)` and `ST HEALTH` after a light session with the sensor On. (trivial)
  - the files task: `masterOf` grew about +250 B (nested under `fillGroup`); read its stack headroom in `ST HEALTH`
    while the Images page lists dark runs with the sensor On. (trivial)
  - a dark run with the sensor On at two temperatures (for example a fan on and off): two `_t<C>` masters on the card,
    and a light at each temperature subtracts the right one (session.txt `temp_key=`, `dark_gap_c=`). (patch)
- [ ] **Bench: Drive LCD priority (m15).** (1) An LCD GoTo, then a phone GoTo while it slews: refused, the banner shows.
  (2) A phone STOP during an LCD move: it stops. (3) The Link's Centre on target after an LCD GoTo (camera behind an
  eyepiece): not refused. (4) Guiding pauses during an LCD Adjust step and resumes after the settle time. (5) A phone jog
  during an LCD GoTo: jog refused (or not started), the LCD GoTo continues, the banner stays. (patch)
- [ ] **Bench: image metadata (m04 t07).** The stacked JPEG opens in Safari, Chrome, Firefox and the phone galleries and
  its EXIF reads right in exiftool (`-validate -warning`); the FITS cards (`OBJCTRA`/`OBJCTDEC`, `SITELAT`/`SITELONG`)
  read in astropy, Siril and ASTAP. (bench, trivial)
- [ ] **Bench: Focus mm.** 4096 half steps per motor turn, gear 4 and 20 mm per knob turn are assumptions (Focus card
  settings): measure them and set the defaults. (bench, trivial)
- [ ] **Images downloads under 50 MB streamed to a Blob with progress and cancel** (m05 t05, skipped: it changes every
  download on iOS/Android; needs a phone and the bench Link). (patch)
- [ ] **Camera page Option C offset:** drag the target off-centre after Centre on target and keep that offset for the
  session (Link + page, five languages). (patch)
- [ ] **Automatic Centre misses an LCD GoTo shorter than one `:XU#` poll** (a client's is seen since m09). m15's field 21
  `lcdn` counts every LCD-move start (steps too) and an LCD SYNC is not a move: use it with a move-kind or a GoTo-only
  count. Drive + Link, on top of m15. (patch)
- [ ] **bridge-webui review minors:** about 25 "minor (deferred)" notes live only in
  `plans/archive/bridge-webui/progress.md`; sort them (most may be gone) and keep the live ones here. (trivial)
- [ ] **Pre-0xA7 settings block migration (round 9 (4)):** a block 0xA1-0xA5 is migrated at the first boot with the
  marker cleared first, so a power cut in that window loses the LCD settings (only users who skip versions); migrate
  after a few seconds of uptime. (patch)
- [ ] **Retired settings rows:** drop them from the `:XCL` list (ids stay reserved; kept so a v0.18 Link's diff stayed
  quiet). (trivial)
- [ ] **Per-frame calibration slower than designed (m01, bench 2026-12-10).** After m01: 3.0 s per frame with a master
  (was 6.6), a frame every 4.7 s at short exposures, master prep 11.8 s (target <= 1.5 s and <= 8 s; design.md §5.8
  0.1-0.2 s, 3-6 s). Next idea: the k fit's 11 dependent passes cut to ~7 with predicted fine histograms in the coarse
  pass and a fallback (needs the gate and a bench flash); dropping a clip iteration changes results (not done). (patch)

## Later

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
  - [Camera and imaging](docs/bench-test.md#camera-and-imaging): calibration, fit, focus, darks (S6), Images, the v0.21
    checks, SD, and B6 (the Link's stack of the 2026-12-08 frames against the PC prototype: noise, hot-pixel repair,
    rejected fraction; needs the frames written to the card).
  - [Solving, polar and guiding](docs/bench-test.md#solving-polar-and-guiding): solve, polar (S4a), guiding (automatic
    since v0.21), Centre on target, S2, S8; the guiding follow-ups (m11, v0.22: cos(DEC), dithering, the guide window,
    the recalibrate hint). Dither cadence (every 3rd frame) and size (+-12 sensor px) are first guesses: tune them on
    sky stacks.
  - Pages calculator (`pages/calc.html`, `pages/explain.html`, m10, m13; checked in desktop Chromium only): iPhone
    Safari, Android Chrome and Firefox; the eyepiece rows and the Barlow list on the phone keypads (space, `;`, `/`);
    offline from the second visit; the five languages, `?lang=` and the browser's language (also `loc.html`, the GPS
    hop: both return paths from the Link page on a real phone); the numbers against
    `firmware/link/tools/reach_estimate.py` for the user's own rig and site; the session planner's Moon against a real
    night (an SQM reading with and without the Moon); the Settings > Optics link opens it.
  - Boards: SKR Mini E3 V2 over ST-Link connecting under reset (NRST wired) is untested (round 9 (3)).
  - [First night](docs/bench-test.md#first-night) and the [v0.19 open points](docs/bench-test.md#open-points-of-the-v019-final-review).
- **Stack JPEG leftovers (the full-image stretch, hot-pixel repair and background model shipped in v0.22.0-beta.3).**
  From the prototype (`firmware/link/tools/stack_jpeg_proto.py`): a few hot-pixel clusters still get through (green
  dots) and the background sits darker than it needs to; judge on the next sky stacks. GIMP shows a `TOP-DOWN` FITS
  upside down (Siril and ASTAP read `ROWORDER`).
- **Camera sensor.** Hardware 2x2 binning with ISP RAW set B shipped in the camera round (`plans/archive/camera/`,
  `04-binned-raw.md`, `research/noise-repair.md` §5). Bench 2026-12-08: per-pixel SNR at 9 s x4 full 7.6, software 2x2
  15.1, hardware 2x2 14.7 (the sensor averages, no read-noise gain); 2x2 skipping: black 121, ~2.5x digital gain, no use;
  gain stops at x8 (x16 = x8). A better sensor: ROADMAP.md "Camera Link 2". Not worth it
  (2026-12-07, not tested): the ISP's YUV422 / RGB565 outputs for sessions (gamma-encoded, denoised and sharpened, not
  linear: breaks darks, stacking and photometry; a full YUV frame needs 9.8 MB, no single PSRAM block; RGB565 keeps 5-6
  bits per colour; AWB/AE must be pinned). Software 2x2 of the stack JPEG: Debate.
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
- **Temperature dark library leftovers (the sensor shipped in m14, v0.22.0-beta.6/7).** Dark signal ~+9 %/C (doubles
  every ~8 C).
  - Interpolate between the two masters around the light's temperature per pixel after taking the bias out (geometric:
    dark^(1-w) x dark^w, as the signal grows exponentially), then the per-frame scale fit on top; the hot list is the
    union of both masters' lists (the ISP cleanup hides hot pixels only above a threshold). Bench first: darks at 3
    temperatures (fan on / half / off), predict the middle one from the outer two, compare with the real one; keep the
    step size that holds the residual near the 3-5 C single-scale residual (0.13-0.42 ADU/px on 2026-12-08).
  - Check the presets again in the cold (weaker dark: more frames may pay, x1 gets worse).
  - `hardware/camera-cap/README.md` if the box gets a heatsink (it has none today).
- **Reachable objects later:** several nights stacked into one run (after m22).
- **Finder camera follow-ups (finder presets shipped in round v0.21; waits for the finder's specs from the user:
  aperture, magnification, field).**
  - Hardware: a 3D-printed finder camera mount, afocal behind the finder's fixed eyepiece (fixes its focus), next to
    `hardware/camera-cap/`.
  - Then a milestone, finder-to-main offset (~1 d, sky night): the finder never points exactly where the main tube does.
    A one-time calibration (centre a star in the main eyepiece, solve through the finder, store the offset in tube
    coordinates per finder preset) applied to every finder sync, Centre on target and "set true home"; recheck it if
    the finder is moved in its bracket. Until then solves and syncs through the finder carry that offset.
- **Downloads and card dump.** The posted SD read (`sd::post`) runs only when no `sd::job` waits, so back-to-back jobs
  (stack task, catalog build) can stall a download: a `lastWasJob` flag in `hw/Sd` `run()` if the bench ever shows it.
  Card dump (`OAFE_CARDDUMP`): over 4.5 GB it hung 6 times, dropped bytes and got WiFi log lines inside the file data
  (the CRC caught every one); since fix/link-net-batch the log is off the port during a get, one-block jobs and a 20 s
  silent port ends the get with `ERR`; the stall itself is not found: re-check on the next big dump.
- **Star names:** the machine-readable WGSN list (IAU-CSN.txt) is from 2022; rerun
  `firmware/link/tools/make_star_names.py --src` when a newer copy appears (its `FAST` table stops it if Barnard's Star's
  epoch-1991.25 row was corrected).
- **LCD networks follow-ups (m08, bench t06 pending).** The LCD's join shows "Join asked" only: whether the Link joined
  shows on the Mode line later, a refusal (a tag that changed, a phone on Own WiFi On) shows nothing. The Saved
  networks bar is found by turning the knob on the Network page (no arrow hint). `wifi scan` turns the station on for the
  scan when it is off (Own WiFi On with no network): check on the bench that the access point stays up through it.
- **Release pipeline (round 10).** The leak scan's path and e-mail patterns could hit by chance in compressed data (the
  gzipped app): an exact `ALLOW` entry, never a broad one.
- **v0.19 follow-ups (accepted limits; act only if the bench or sky shows them).**
  - Update downloads: if the log shows read-phase `net` failures, restart a Drive download whose read broke mid-way from
    the start (reset its `BufSink`); Link image and catalog downloads would need their own restart (`Writer` / `Update`
    slot). Worst case per failed step is now about a minute (two passes + 2 s).
  - Own WiFi Auto: hysteresis for a marginal hotspot if the bench shows bouncing; a GoTo started on the Drive's LCD is
    seen at the next `:XU#` (up to 1 s), so a phone's STOP in that window can still meet a scan (a Drive push of its
    motion state would close it).
  - Update all: `allJob`'s failure rules (order of calls on TLS, `Update`, the SD task, the loader session) have no host
    test (no seam). After a failed install that leaves the Drive in its loader, Update all refuses `norobin` (retry: the
    Drive box's "Install from the card"). A custom or loader-less Drive older than the Link keeps the banner although
    Update all refuses it (reason shown). A corrupt-but-signed Link image would surface only as `end` after the Drive was
    updated.
  - Set home from solve: the RA home estimate carries cone error and polar misalignment / sin(pole distance), about 3x
    the polar error at 20 deg: a two-point fit if the sky test shows scatter. Widening it to anywhere in the sky (today
    `homefar` beyond 30° from home, `homebig` over 5°) needs the pier side from the step counts and a cone-error check.
    Southern sites: m24.
  - Mount bar: `:XU#` has no guiding-pulse state; parking, parked and fault (4/6/7) do not occur on the Robin E3 (Unpark
    sends `:hU#`, a no-op there).
  - Polar loop and drift: "per night" is per Link boot (a reboot resets the 20' budget); the divergence check looks only
    at the first window after a significant nudge; the drift fit is one window along one direction (minimum norm), not
    a two-axis fit across hour angles; session frames offset by the re-centring pulses may smear.
  - Optics (S8, only if it comes up again): unticking the preset in use falls to another eyepiece-alone preset (three
    such presets = three confirms); prefer an eyepiece + Barlow fallback or hint at it.
  - Dark frames: the Later offer (a light session's dark, asked after it ends) fires only while the Camera page is
    open: a phone that is not on that page when the session ends is asked only once it opens the Camera page again.
    An offer whose own session's end the page never saw (another session ended after it) stays stored, unasked, until
    the next Later replaces it.
- Telescope: National Geographic (Bresser) 76/700 EQ Newtonian, f/9.2, 1.25" focuser; eyepieces 25, 12.5, 8 mm; 3x
  Barlow. OV5640 afocal behind the 12.5 mm (exit pupil 1.4 mm < ~1.5 mm lens opening: ~f/2.6, ~1 deg field in a
  ~0.9 deg circle, 1.4"/px) or 8 mm (f/4.1, 0.57 deg circle); 25 mm wastes ~70 %; 12.5 mm + 3x for Moon/planets.
  Focus presets "Eyepiece"/"Camera" on the focus motor.
- Imaging and catalog: a deeper catalog (Gaia DR3 to G ~13, same `stars.bin` layout) if Tycho-2 is too thin; full
  2592x1944 and 10-bit are not possible with the prebuilt camera driver (packed 10-bit untested). A catalog build file
  cut mid-way starts over (the build resumes per source file; HTTP Range could resume inside one).
- Sockets: lwIP has 16, all spoken for (httpd 5 + 3, :4030 4, live view 3, one outbound HTTPS): no headroom for another
  listener or client class (`firmware/link/CLAUDE.md` "Sockets").
- LCD STOP and `:MS` race: a GoTo from another client between an LCD STOP and the next `:XU#` is not seen (the Link's
  own `:MS#` after an LCD STOP is closed by m03's STOP count).
- **Flat frames (user, 2026-12-12).** Frames of an evenly lit field through the same optics, focus and camera position,
  to divide out vignetting and dust shadows (darks cannot). Capture on the Link as a run kind of its own (auto exposure
  to about half the 8-bit range, binned like the lights, ~20-30 frames), a master flat (bias/dark-flat subtracted,
  median, normalised to 1) kept per optics preset and camera position, and the stack divides each calibrated light by
  it. Light source: dusk sky, a tablet or LED panel, or a translucent white 3D-printed flat cap with a diffuser (thin,
  100 % infill, lit from outside or with LEDs inside; a cap with LEDs the Link switches would allow automatic flats).
  A flat is valid only until focus or the camera position changes: the page warns when the flat is older than those.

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
- **Shared benchmark gallery (after m16/m17; user 2026-12-10).** Users submit benchmark images (ideally m21 runs) with
  their metadata; the compare page lists the gallery and the user drops their own images next to any entry, same
  normalisation and graphs (their files stay local unless they submit). Questions: a separate public repo? Licence for
  submissions (CC BY 4.0?)? Submission path (a GitHub issue form or PR template that checks the metadata)? Size rule
  (GitHub repos are not for gigabytes of FITS: JPEG plus a cropped FITS, or links to an external store)? EXIF/GPS
  stripped on submit unless the submitter opts in; who moderates?
- **Live video plus Keep centred:** which frame source beside the MJPEG stream (centroids on reduced MJPEG frames, or
  RAW frames interleaved with the stream; Keep centred guides from Frame loop frames only today), or drop it? Sockets
  are all spoken for (Later).
- **Star chart "− wider / + closer" buttons** (mock3 `#chart`, audit 2026-12-07; today the radius is fixed at min(5°,
  camera field)): build them, or record that they were dropped?
- **Software 2x2 binning of the stack JPEG for faint extended targets:** an option, or drop it? Prototype
  `firmware/link/tools/bin_proto.py` on the 2026-12-07 night (22 sessions + 28 synthetic 6-sigma stars per stack):
  binning after the readout gives no gain in a star's total SNR (flux SNR 0.83-1.0x of full res: the read noise is in
  every pixel already); it gives a quieter picture per output pixel (luminance noise 0.54x at 2x2, 0.45x at 3x3) and
  fewer coloured hot-pixel dots (681 -> 112 / 31 per megapixel), at ~+0.5″ star width. Hot pixels must be repaired at
  full resolution first (after binning they smear and the repair eats star cores: real-dipper peak SNR 0.96x against
  1.31x). Best by eye: 2x2 binned planes then bilinear (`bin2_pre`) and 2x2 then superpixel (`super2+bin2_pre`); 3x3 is
  blocky; noise not white (1.14-1.20x the 1/k ideal). With the 3x Barlow (0.48″/px) 2x2/3x3 lose no detail; at 12.5 mm
  alone (1.43″/px) 2x2 makes stars blockier.
- **Catalog builds at the finder:** a build waits while automatic guiding runs, because the Link counts guiding as the
  mount moving (`netview::mountMoving`). May a build run while only guiding moves the mount, or stay "turn guiding off
  to build"?
- **16-bit RGB FITS of the stack** (NAXIS3 = 3; the CFA FITS is written today and Siril debayers it): wanted?
- **Bright-star test meridian side:** the cost only avoids bodies within 30 min of the meridian. Prefer the side the next
  target uses? The side depends on the home position, the RA limit rows and the hemisphere in
  `Mount::CalculateStepperPositions`, and the page does not know the next target: which rule?
- **Installer settings backup and restore over USB** (`:XCL`/`:XCS` on USART1, round 10 (1)): park it until a board
  with a working USART1 TX (see the USB transmit item below), or build it untested?
- **BAYERPAT walk limits (m01, accepted):** one NVS slot, so two cards swapped back and forth walk again once per swap; a
  file that stays unreadable keeps its card unmarked; a card written by a pre-v0.22 Link after its walk is not walked
  again. Won't fix (a one-off repair of beta.1 cards), or an NVS ring of ~4 card ids (trivial)?
- **Confirm "never" and delete:** hardware anti-rollback (IDF secure-version eFuse; irreversible, Decisions 2026-11-30
  say no) and the runtime config left out of the Motors rows (microstepping is compile-time throughout the step maths,
  AZ/ALT steps/deg are past the 4-digit `:XCS`, driver slots).
