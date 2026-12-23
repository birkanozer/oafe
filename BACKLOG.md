# Backlog

Ideas, plans, discussion topics and bugs. The maintainer adds items at any time; each development
cycle picks a set of them. Done items move to the cycle's `CHANGELOG.md` entry and leave this
file. Slices and their order: `docs/architecture.md` §8.

## Incoming
- [ ] (user 2026-12-23) Stack in batches while a long session shoots: today the stack starts after the last frame (50 s + 5 s a
  frame, 999 frames about 84 min). A session holds about 6 MB of the 8 MB PSRAM, so the present stack (up to 5.8 MB) cannot
  run beside it; a small-strip batch stack (about 25 frames, sigma-clipped, batches merged at the end) might. Measure first on
  the board: free PSRAM and internal RAM during a guided session, card time per frame, lost frames at 10 s and 26 s.

- [ ] **A slanted strip at the top of every binned frame has its colours one row off** (user's phone test, 2026-12-23): above a line
  from about row 75 at the left to row 0 at the right the bright Bayer channel sits in the other row (GRBG below, one row shifted
  above), seen in RAW frames since 2026-12-08, 1 s to 20 s, both flips. The single frame has it, so stacking is not the cause. The
  valid-pixel rule leaves out rows 0-11 only. Find the cause (the 12 missing rows of 960? the DMA copy?), else mask the strip.
- (2026-12-22) The update check can name a version that is not published yet: GitHub's `releases.atom` lists a pushed tag
  before its release is out. Skip an entry without release files, or check the release first.
- (bench 2026-12-22, twice) After a USB flash in two esptool calls (`--after no-reset`, then `--before no-reset`) Iris stayed
  silent until the serial port was opened; in one call (0xe000 and 0x10000 together) it came up in 6 s. Probably esptool's
  helper still running, not the firmware: use one call in the docs and tools.
- (2026-12-22, beta.3 review) The elevation on Status and Setup can belong to another site: it is this phone's own, and
  another phone may have set a new site since. Store the site with it and hide it when they differ.
- (2026-12-22, beta.3 review) `sdkconfig.defaults`: the comment on the WiFi buffers does not say that cache TX buffers go
  from the core's 4 to 0, and `=16` for them has no effect.
- (2026-12-23, m20 review) A STOP waits for the tracking catch-up after a GoTo or load check (computed 0.8 s after 19 s);
  splitting it needs `:XU#`/`:D#`/LCD states that show the catch-up, see the m20 review.
- (2026-12-23, m34 review) When Iris restarts during a session, dark run or autofocus, the phone page says nothing about how it ended.
- (2026-12-23, m34 review) A second Calibrate within 2 s of the first's end can say "Done" for a failed second run.
<!-- The maintainer adds anything here, in any form. Claude empties it at every triage. -->

## Milestones
### m12-prime-phone — one controlling phone, the others watch and STOP · status: benched 2026-12-21 (v0.22.0-beta.19) · est. 2 d
- [x] t01 core/Prime, net/Prime (NVS), console `prime`
- [x] t02 Arbiter watcher gate, HTTP STOP pseudo-client
- [x] t03 WebSocket ids and roles, Stellarium notices, handover
- [x] t04 HTTP gate, /api/prime, /api/stop, push `prm`, control GETs
- [x] t05 page: prime.js, five languages, mock
- [x] t07 self-test cases, docs, wiki
- [x] t08 bench 2026-12-21: 3.1-3.6, 3.8, 3.10 pass; 3.7 Stellarium Mobile (`Ka`) fixed in v0.23.0-beta.1, retest with
  m03 t10; 3.9 was the script reading `pmEpoch` (field 18), retest with m03 t10
### m03-drive-stop-rules — Iris sees every LCD STOP; Motus motion and LCD leftovers closed · status: shipped v0.23.0-beta.1, to bench (t10) · est. 14 h + 1 d
- [x] t01 Motus `core/meade`, Mount: STOP counter, `:XU#` field 19 `stops` (after pmEpoch, t07) (LCD STOP, `:Q#`, RA tracking limit)
- [x] t02 Iris `XnPoller`, `core/Solve`, `core/Frame`: run gates compare the STOP count with their start
- [x] t03 Motus motion: `:Q#` ends idle after a move begun from idle or a step/fine move; hold release by its owner
- [x] t04 parity: `:XNZ0#` after an Iris restart, `ClockSync` `:SC`/`:SL` again after a Motus reset, same-tick click
- [x] t05 Motus LCD: lock tags fit fr/es/tr, SET SITE on a never-stored board, screen saver ended by motion
- [x] t06 bench 2026-12-21 (m08 build): 1B.2-1B.5 and 1B.7 pass; 1B.1 fails (below); 1B.6 needs the sky
- [x] t07 merge dev (v0.22.0) and move `stops` to `:XU#` field 19: dev's field 18 is m25's `pmEpoch` (clash found
  2026-12-21); an 18-field reply reads as "no STOP info"; `bench_prime.py` reads the new index
- [x] t08 every STOP (LCD and `:Q#`, user 2026-12-21: global) halts AZ and ALT at once, not by the stepper's ~2 s
  ramp (bench 1B.1: ALT ran its whole short step); the hold release `:XSQ` keeps its ramp
- [x] t09 (no uncounted path found in code; the 250 ms bench poll decides) the counter missed one effective LCD STOP (bench 1B.1: a 1 deg RA step stopped, field stayed 20): find the
  path, host test; doc: the counter counts STOP actions (each click while moving, each `:Q#`), not presses
- [ ] t10 bench on v0.23.0-beta.1 (both boards): AZ/ALT at 1' and 10' with an LCD STOP mid-move halt within ~0.1 s
  and the readout stays consistent (lost steps?), the same from the phone and Stellarium; a DEC 10' step with tracking
  and automatic guiding on, click mid-step = one STOP; one client polling `:XU#` every 250 ms across single LCD STOPs
  (the bench +0 is still unexplained); 3.9 with `bench_prime.py`; Stellarium Mobile Plus (3.7); hold AZ on the phone
  and toggle its WiFi: the release after the reconnect stops the run; `:Q#` during automatic guiding: tracking resumes;
  1B.6 at the next sky night
- Notes: shipped in v0.23.0-beta.1 (squash of the m03 -> m08 -> m15 chain). Closes the v0.20 parked Fixes B2, B3, B5, C2 (window), Z
  (both), "Step move during a GoTo started from idle" (+F1) and the v0.19 "STOP counter in `:XU#`" (fixes-triage
  2026-12-19 confirmed each on the branch). Left open from C2: the DEC turn sign and the Auto thresholds, first guesses
  to confirm under the sky.
  - t06 checks: +1 on field 19 per LCD STOP; step during a GoTo from idle ends idle; GoTo from tracking keeps tracking;
    Go home + STOP from idle and from tracking; two phones holding one axis; alignment ends on an LCD STOP; the Turkish
    "Burayi takip et" row.
### m08-lcd-network — networks and the update channel from the LCD and the USB console · status: shipped v0.23.0-beta.1, quick recheck on the next bench · est. 16 h
- [x] t01 `:XNS` saved-network list, join, Own WiFi (Motus parser, Iris `XnPoller`/`net/Wifi`, `ReplyShape`)
- [x] t02 Motus LCD Network page: Saved networks bar, join, five LCD languages
- [x] t03 Motus LCD Settings > System > Updates: channel row over `:XNC`
- [x] t04 USB console `wifi scan|own|list|remove` (`core/Console`, `tools/oac_console.py`)
- [x] t05 `lcd_render`, wiki, `docs/lx200-extensions.md`, review fixes
- [x] t06 bench 2026-12-21 (with m03's build): 1C.1-1C.4 pass; notes: no LCD confirmation when joining the network
  already joined, 3 join log lines per try
- [x] t07 merge m03 (after its t07-t09: 0b7c287), `nets` moves to `:XU#` field 20
- Notes: shipped in v0.23.0-beta.1. `:XU#` field 20 `nets` (19 until the 2026-12-21 renumbering).
  - t06 checks: the saved list matches `wifi list` (`*` on the joined one, long names cut); Own WiFi Auto -> On -> Off
    -> Auto followed by the access point within ~20 s; join the network Iris is already on; the Updates row matches
    `channel` (end on Beta); `wifi scan` with the access point up; an old Motus with the new Iris.
### m15-lcd-priority — the Motus LCD has priority over LX200 moves · status: shipped v0.23.0-beta.1, to bench (t05) · est. 1.5 d
- [x] t01 Motus: LCD-move flag, pre-dispatch gate, `:XU#` field 20 (21 since t06)
- [x] t02 Iris: field 20 (21 since t06), runs end "lcd", guiding pauses
- [x] t03 page: banner, `MS_REPLY`, five languages, shot
- [x] t04 docs
- [ ] t05 bench on v0.23.0-beta.1: the Fixes item "Bench: Motus LCD priority (m15)", against a Motus sending 22 fields
- [x] t06 merge m08 (after its t07: 2eed2b5), `lcd` and `lcdn` move to `:XU#` fields 21 and 22; in the next release (user 2026-12-21)
- Notes: shipped in v0.23.0-beta.1; plan in `plans/archive/m15-lcd-priority/`. `:XU#` fields
  21 `lcd`, 22 `lcdn` (after 18 pmEpoch, 19 stops, 20 nets; t06). User 2026-12-11: "the Motus LCD always has priority".
### m18-sky-meter — sky brightness (SQM) at each session's end, optics as separate values · status: shipped v0.22.0-beta.9, waits for the sky night
- [ ] t06 sky night (bench, user's go to flash): values vs a typical SQM, zero point across the frame, star counts per
  eyepiece, the matched-pair rms in the session text, the 30 s budget, PSRAM use (sky buffers ~1.8 MB, catalog stars
  16 B) and the solve task's free stack
- Notes: design `plans/archive/m18-sky-meter/design.md`. Numbers are a model until t06: 25 mm gives 13-18 usable stars,
  12.5 mm often `fewstars`; dark sites get a lower bound (`floor`); no master dark -> no SQM. Left from the review: no
  retry when another solve is busy; each stack strip re-reads the two-block header; the phone downloads the whole
  session text for one line; photometry inherits the solver's catalog density cap.
### m20-mount-check — RA and DEC load (TMC2209 StallGuard) against a baseline: belt tension, binding, balance · status: shipped v0.24.0 (experimental), hand test open ([design](plans/m20-mount-check/design.md), [plan](plans/m20-mount-check/plan.md))
- [x] t01-t06 spike, Motus, LCD, Iris, guiding watch, page. Bench without hands 2026-12-23: seven full runs (RA 1201-1248, DEC 705-721 x0.1
  counts, about 4 % spread), STOP in every leg, from tracking, Iris restarted mid-run, baseline saved from the page.
- [ ] **Hand test (about 40 min), decides whether m20 stays:** finger drag, belt one notch tighter, looser and back, balance pose with a
  weight. A notch must move the mean by more than 2.5 % (RA) or 5 % (DEC) and the first setting must read the same again. If not: take
  the check out or keep only the load graph.
- [ ] LCD pages by hand (Load check, Save as baseline); the check with the live view open (free RAM); new Motus with an older Iris.

### m21-sky-benchmark — the standard sky test (short), an optional long test, measured on the phone · status: shipped v0.22.0-beta.12, to bench (plans/archive/m21-sky-benchmark)
- [x] t01-t07 built: measureFile, Iris test runs and batch, group=bench listing, measuring Worker, Sky test card, oac-bench 1
- [ ] t08 Bench with the user: the six test pairs' darks (~1.5 h), one short and one long test on the bench Iris, the
  batch task's stack high-water mark (logged at its end), the Sky test card on a real iPhone (Worker, STOP)
- [ ] t09 Sky nights (at least 2): short tests on several nights, the extinction constant k (0.25 assumed) and the
  zero point fed to m22's constants
- [ ] t10 "Bright star in field" mark for a finder test (Polaris in a wide field; design "left to the builder", not built)
- Notes: user rulings 2026-12-20: short test = the standard, long optional; north field only (NPS1), south with m24
  (bench version bump); location asked before each test, default Latitude only; no dark -> refuse and offer darks; too few
  stars -> one automatic repeat; raw and zenith values (airmass). The m17 Pages views use zenith values once m26's CI
  writes them (zenith correction from the altitude band middle).

### m22-reach-filter — the catalog shows what the selected optics can reach from the site, with session presets · status: shipped v0.22.0-beta.11, to bench (plans/archive/m22-reach-filter)
- [x] t01 Turkish "mag" for magnitude
- [x] t02 `objects.bin` v2 (minor axis, SurfBr), core and PC builder
- [x] t03 Iris serving: `?raw=1`, `"ver"`, wide stars, six Frame presets
- [x] t04 Phone model: `app/reach.js` (copy of the Pages model) and `app/reachplan.js`
- [x] t05 Point UI (switch, Tonight / Next 5 nights, Sky, Wide chart) and the ready-made session
- [x] t06 Docs, screenshots
- [ ] t07 Bench with the user (v2 catalog rebuild, `?raw=1` time and 304, night scan time, wide chart, one ready-made run, one 3 h run before stable)
- [ ] t08 Measured constants (m18, m21) in place of the assumptions; sky check of a few predictions
- Notes: user 2026-12-07. "Calibrate before building": after m18 and m21. The Pages calculator (`pages/reach.js`,
  m10/m13) already runs the same model for any rig and site.
  - Matrix: one row per object, one column per eyepiece x Barlow preset: frames for faint / clear / good, "core only"
    when wider than that field; rebuilt on an optics change or a new catalog, keyed by an optics hash; nothing heavy
    while browsing. A site change needs no rebuild.
  - Site: an object counts when its clear preset's time fits its minutes above 30° with the Sun below -18° (Moon
    included). No full-year view on Iris (user 2026-12-12: CPU; the year view stays on the Pages calculator).
  - Presets e.g. "50 s x2 x60 (50 min)", "50 s x2 x250 (3 h 28 min)"; the session starts with its dark pair named, "no
    dark yet" as in the Frame presets. Switching the optics preset switches the column, no rebuild.
  - Inputs per object: OpenNGC `SurfBr` (from Mag and the axes where empty), axes against the field, type (clusters by
    their stars' brightness), RA/Dec. Per preset: aperture, effective focal length, arcsec/px, field (the eyepiece's
    field circle and the sensor rectangle, the smaller), light lost when the exit pupil is wider than the camera lens'
    entrance pupil (afocal).
  - Estimate 2026-12-07 (`firmware/iris/tools/reach_estimate.py`, model in its docstring; ±1-1.5 mag until calibrated:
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
### m24-southern-sky — automatic alignment and Set home from a solve work at southern sites · status: shipped v0.22.0-beta.18, to bench (plans/archive/m24-southern-sky)
- [x] t01 host simulation of the mount in both hemispheres (`test_south_sim.cpp`)
- [x] t02 Motus: southern home reference, RA limit window, `checkRALimit`, `ends()`, `homeFix` (core helpers)
- [x] t03 Iris `hw/Solve` true-home stage and Set home from a solve at southern sites; `agSouth` and `homesouth` go
- [x] t04 Iris polar loop at a southern site (test)
- [x] t05 docs, wiki, CHANGELOG, this BACKLOG
- [ ] t06 bench with a typed southern site on the northern rig (needs the user's go to flash)
- [x] t07 Iris mirrors: `raAxisHours`, `polarTurnFits`, the equator rule
- Notes: roadmap, user 2026-12-07. Ships marked "southern sites untested on a real mount". Follow-ups and the southern
  tester's checklist: Fixes below.
### m25-pointing-model — GoTos corrected by a model fitted from solved points · status: shipped v0.22.0-beta.19, to bench (plans/archive/m25-pointing-model)
- [x] t01 shared formula `firmware/common/oac_pointing`
- [x] t02 Iris `core/Pointing`: points and fit
- [x] t03 Motus: `:XP`, state, hooks, readings, `:XU#` field
- [x] t04 Iris wiring: capture, push, clears, `pm`
- [x] t05 Phone card (Adjust > Align)
- [x] t06 Drawings and the wiki page
- [x] t07 Docs
- [ ] t08 Bench (both parts flashed): the plan's t08 list, plus the Iris wiring (never host-tested): boot `:XPC#`, the
  first push at 3 points, a Sync after a push is not "moved", an LCD Sync drops the points, a position change, Off/On/Clear,
  STOP mid-push, an older Motus (no card); a GoTo started in the gap before the next `:XU#` lands uncorrected (Centre fixes it)
- [ ] t09 Sky night
- Notes: today OAT keeps one sync offset; the second star only checks and re-syncs. Plate solving makes many points
  cheap. Terms: index offsets, cone, polar error.
  - Ask at start: Iris corrects targets before `:Sr`/`:Sd`/`:MS` (LCD GoTos stay uncorrected) or Motus does (every
    GoTo, a Motus + Iris change)?

### m30-camera-temp — camera off WiFi's core, Frame-mode starts fixed, temperature log · status: shipped v0.22.0-beta.20, to bench (plans/archive/m30-camera-temp)
- [x] t00 camera driver task on core 1; ribbon length in wiring
- [x] t01 Frame loop vs session / dark / autofocus / Measure sky start ("camera not ready"), Later path, tool GET header
- [x] t03 Iris temperature log: ring, card writer, `/api/temps`, `/OAC/LOGS`
- [x] t04 Temperatures card (Settings > Camera)
- [x] t05 stack `CCD-TEMP` median, JPEG EXIF Temperature
- [x] t06 Camera page: Start label, session card under the view, short autofocus hint
- [x] t08 live view captures nothing with no viewer
- [ ] t09 bench: flash beta.20 (user OK), boot run camera on vs off, live view fps and first frame, 20-frame session,
  Motus link with live view on, autofocus, Frame mode -> Start session / Prepare dark / Later, Measure sky, the
  Temperatures card and `/OAC/LOGS` CSV (a card pull mid-append), then bench 2026-12-14 5.4/5.5
  Bench 2026-12-21 (beta.20 + test images): darkness and the not-ready fix passed; the card failed after the first
  camera job (internal DMA RAM), fixed in m31. Left for a phone bench: live view fps and first frame on the phone (PC
  pulls varied 3.7-21 fps with Iris's access point up), autofocus, Measure sky, Motus link, Frame mode Later.
### m31-temp-history — temperature chart across reboots, DMA RAM for card and WiFi with the camera on · status: shipped v0.22.0-beta.21
- [x] t01 `/api/temps` as 360 UTC one-minute slots, backfill from the card CSVs after a boot, date labels, gaps
- [x] t02 live view uses the RAW DMA reserve in place; HTTPS lends it (live view paused); fixed 2 KB SD bounce buffer;
  download cuts logged; review fixes (re-stack wait, catalog gates, crypto warm-up, settings during a pause, autofocus
  stops a catalog build). Bench: cards, shots, 5 forced update checks, 10/10 downloads idle and in a session.
### m26-image-db — a shared image database in its own repo, browsed on the Pages site · status: shipped v0.24.0-beta.4, closed until the image repo goes public ([design](plans/m26-image-db/design.md), [plan](plans/m26-image-db/plan.md)) · est. 4.5 h elapsed + gate
- Notes: repo `birkanozer/openastrocam-images`, private until the user says it goes public (user). CC BY-NC 4.0 and a CLA;
  pull requests only; no lawyer step (user 2026-12-22, texts settled in the design). Gallery and Share stay closed
  (`SHARE_OPEN` false) until then.
- [x] t00 Iris writes the cards the database needs (`APTDIA`, `EYEPFL`/`CAMLENS` = 0, `OBJECT` = FIELD)
- [x] t01 `pages/contrib.js`: the export check and the three files
- [x] t02-t03 the image repo: layout, validator, workflows (pinned `OAC_REF`)
- [x] t04 Share sheet; t05 Gallery, index reader, benchmark matches
- [x] t06 docs
- [ ] review, full gate, squash to `dev`, beta tag; re-pin `OAC_REF` in the image repo to the `dev` commit
- [ ] t07 when the repo is public: turn on Pages and the `main` ruleset (PRs only, `validate` required), the seed
  contribution, a PR from a non-collaborator account, then `SHARE_OPEN` true and README "open for contributions"
- [ ] Not tested yet: Safari and Firefox (three downloads in a row), a real Iris stack through Share, the live index

### m28-project-name — rename the project to OpenAstroCam (OAC), Link to Iris, Drive to Motus · status: shipped v0.24.0-beta.1, trademark registers not queried · est. 2-4 h + bench
- [x] t01 folders, shared libraries, `OAC_*` macros
- [x] t02 Motus and the loader: identifiers, magics, signature domain, LCD text
- [x] t03 Iris: identifiers, API, NVS, card folder, FITS keys, catalog magics, defaults
- [x] t04 phone page and Pages, five languages
- [x] t05 tools, installer, signing, CI, `check_names.py` in the gate
- [x] t06 README, docs, wiki, screens, CLAUDE.md files
- [x] t07 review, full gate, squash
- [ ] t08 switch-over. Done 2026-12-22: repo renamed, signing key moved, v0.24.0-beta.1 published, Iris switched over USB
  (settings kept), card backed up and formatted, page, session, stack and object catalog checked over the network. Open, in
  the last bench batch: Motus over ST-Link, LCD texts, GPS hop from a phone, the first update over WiFi with the next beta.
- [x] t09 CLAUDE.md files shortened, decision log in `docs/DECISIONS.md`, module descriptions in `docs/iris-code-map.md`
- Notes: user 2026-12-22, `plans/m28-project-name/`. No old name is kept, wire and disk formats included; no migration,
  except the Iris settings (NVS `oae` copied to `oac` by a custom build before the switch, user 2026-12-22).
  Trademark registers not checked. m26's image repo waits for this.

### m32-https — the phone page over HTTPS with a self-signed certificate · status: shipped v0.24.0-beta.3; iPhone ok 2026-12-23 over a relay, `oac.local` and Android open ([design](plans/m32-https/design.md), [plan](plans/m32-https/plan.md))
- [x] t01 phone spike, t02 to t09 code and docs, t10 bench on the board with Chrome on a PC (2026-12-22): internal RAM stays
  above 20 KB, no STOP lost in the hostile tests.
- [ ] a real iPhone and an Android phone: certificate warning, **Use phone location**, screen stays on, **Share**.
- [ ] STOP latency limits (1.0 s, with hostile clients 1.5 s) on a quiet WiFi: the bench radio was too bad to judge them.

### m29-phone-catalogs — the phone page builds stars.bin, stars.ids and objects.bin and sends them to Iris · status: shipped v0.24.0-beta.3, to bench on a phone ([design](plans/m29-phone-catalogs/design.md), [plan](plans/m29-phone-catalogs/plan.md))
- [x] phone spike (2026-12-22): 149 MB, 2.0 million stars, about 1 to 2.5 min on an iPhone, files equal to the PC script's.
- [x] on the board with Chrome on a PC (2026-12-22): star catalog built and uploaded, a reload and a cut upload in the middle.
- [ ] the build from an iPhone, an upload with the guide loop on, a plate solve with the new catalog (clear night).
- Notes: user 2026-12-21 (during the bench): building the catalogs on the ESP32 is too laborious. The phone page (Iris's
  web UI, not the Pages site: either way it needs internet) fetches both sources live, converts them to our
  `.bin` files in the browser and uploads only the finished files to Iris. Iris's own builders
  (`core/Tycho.cpp`, `core/Objects.cpp` and their endpoints) are removed, so the build lives in one place. The page
  keeps its current place (Settings > SD card); the buttons start the phone build instead of Iris's.
  - Before a build: a modal says it needs internet (phone on a hotspot Iris has joined, or mobile data), the
    download size and time, and to keep the page open and the screen on until it ends; during the build a visible
    warning stays up and leaving the page asks first (`beforeunload`). The keep-awake trick is the BACKLOG item
    "Keep the phone screen on during long jobs": do it here.
  - Nothing is hosted: the data goes from the source to the phone and then Iris's card (Tycho-2 CC BY-NC and
    OpenNGC CC BY-SA stay out of the repo and releases; credits shown in the modal).
  - Checked 2026-12-21: OpenNGC on raw.githubusercontent.com sends `Access-Control-Allow-Origin: *`; the CfA VizieR
    mirror's FTP files (`/ftp/cats/I/259/*.gz`) send no CORS header, but its query interface
    (`vizier.cfa.harvard.edu/viz-bin/asu-tsv?-source=I/259/tyc2`) sends `*`: Tycho-2 can come as chunked queries
    (e.g. by Dec band, only the needed columns, plus `I/259/suppl_1`); the CDS primary paths answered 404. This does
    not need m32: a plain-HTTP page may fetch an HTTPS source that sends CORS (only the reverse is blocked).
  - Settled 2026-12-22 in the design; a Gaia DR3 option stays on the Later list.

### m33-lcd-adjust — the LCD's Adjust page: pick the axis, then the step size, then move · status: shipped v0.24.0-beta.2, bench (t04) by hand pending ([design](plans/m33-lcd-adjust/design.md), [plan](plans/m33-lcd-adjust/plan.md)) · est. 1-2 h + bench
- [x] t01 `UiController` states Axes, Step, Move; options without the Step row; native tests for every cell of the table
- [x] t02 drawing (inverted line, strip cell) and three footers in five languages
- [x] t03 docs: Motus LCD Guide, bench-test, architecture, LCD images
- [ ] t04 bench (Motus flash, in the user's last batch)
- Notes: bench 2026-12-21 (leaving the options lands on FOCUS and the next click enters them again); user 2026-12-22:
  select first, then the step size, then the move.

### m35-pages-calc — the Pages calculator answers "what can I shoot tonight?", the explainer without a rig form · status: shipped v0.25.0-beta.2, phone check open ([design](plans/m35-pages-calc/design.md))
- [ ] Look at the calculator and the explainer on an iPhone (Safari) and in Firefox: location button, list, a tapped object, offline.
- [ ] On Iris: the question before a session over 200 frames; a real long session has never been run.

### m34-page-alerts — results of a tap drop from the top as alert boxes · status: shipped v0.25.0-beta.1, iPhone check open
- [x] t01 phone page (`notify` in `app/ui.js`), t02 web pages (`pages/alert.js`). Rules: at most 3 failures and 1 success; a failure
  stays until closed or retried, a success leaves after 5 s in view; hidden while a question is open; the end of a long job is said
  once, and only for a run this page saw; the user's own STOP is no failure. On the board 2026-12-23: mount check end and own STOP.
- [ ] an iPhone: place with the keyboard open and at the notch, VoiceOver. On Iris: Update all, Align, Measure sky ends.

## Fixes
- [ ] **Live view drops now and then (2026-12-22, older than v0.24):** 3 to 4 drops in 4 minutes on a strong signal, each at
  the 2 s limit for one frame. Seen again after the memory work; look at it with the live view on the page's port (m32 t07).
- [ ] **AZ and ALT show IDLE a moment before their last position (2026-12-22):** the Adjust page shows the old value for up
  to about a second. (trivial)
- [ ] **Card folder message keeps the old language:** Settings > SD card, "This folder is empty" stays in the previous
  language after a language change. (trivial)
- [x] (m29 spike, 2026-12-22) Unknown star colour is stored as -32767, but the reader takes only -32768 as unknown:
  `make_catalog.py` and `core/Tycho.cpp` clamp the marker, `core/Solve.cpp` then reads a colour of -32.767 mag (2 182 of
  2 008 703 stars). It reaches the sky meter's colour term. Fix: write -32768, and let the reader take both.
- [ ] (review 2026-12-22, deferred) The sky test ends "tracking" when an LCD move takes the mount; "lcd" needs a new
  card word, page text and a card-format change (patch)
- [ ] (review 2026-12-22) `Arbiter::drop()` leaves the slot's phone id (`ident_`) until the next adopt: harmless today
  (drop also runs on a live slot's overflow, so clearing it needs care) (trivial)
- [ ] (review 2026-12-22) `tools/lcd_render/render.sh` rewrites phone-page rows of `docs/wiki/Field-Reference.md`
  that dev's copy lacks: regenerate and commit them once (trivial)
- [ ] (review 2026-12-22) One `:XU#` read in `hw/Solve.cpp` (~574) uses a 64-byte buffer and cuts the 78-byte reply;
  it reads only field 1 today: size it as the others (96) before a new field is read there (trivial)
- [ ] (user 2026-12-21) Site elevation in the image metadata by the location mode, like SKYALT/SKYALTB: whole metres
  only in `exact`, else a 100 m band (e.g. 800-900 m); none without an elevation. Today the phone keeps it (`oac-alt`)
  and no file carries it. Bench at the next manual day: the GPS hop's card shows "Elevation N m" or "not given" (patch)
- [ ] (bench 2026-12-21) A watcher's refused Hold gives no feedback (Step and Align show a thin line) (trivial)
- (bench 2026-12-21) DEC motor current: lower the standstill hold from 30 % to 15 % (`DEC_HOLD_PERCENT`). The
  maintainer wants DEC to slew faster with more run current, but 800 mA ran the motor too hot before: find a run
  current and DEC max speed/acceleration that slews faster without overheating (the worm is self-locking, so a low
  hold is safe; check the position after hold drops, and DEC guide pulses).
- (m30 rulings, 2026-12-21) Small Camera/Settings page follow-ups: the dark check refused 409 because a dark run is
  running shows the "check failed" box (say "a dark run is running" instead); the Temperatures card's CSV link shows
  even with no card or no file for the day, a failed refresh keeps the old chart with no stale cue, a ring of one
  sample overlaps its three time labels; the Camera row's quick Start button still reads "Start session". (patch)
- (m30 final review) Three start gates still use `cam::ready()` (`hw/Solve.cpp` ~2199, ~2646; `hw/Guide.cpp` ~774):
  Centre on target right after Frame -> Live can get a retryable "camera not ready". Moving them to `readySoon()`
  needs a refusal path for queued solve exposures (else a long timeout). (patch)
- Southern sites (m24) left: E1, `:Me`, the RA + pad and `core::raCounterSign` move west at southern sites (the counter
  rises while Motus's own RA falls; confirmed by reading, no hardware), and `startSlewing` EAST/WEST jog ends shift
  by 2x the tracked hours (`:Me`'s past the ring end), against the 2026-12-05 "RA + = east = `:Me`" decision; the sign
  tests only pin the table. Also the other `Declination::FromSeconds` users, the stock 16x2 POI menu
  (`c722_menuPOI.hpp:86`) and the target-info query (`Mount::calculateStepperPositions`, `MeadeCommandProcessor.cpp:599`),
  which read the wrong DEC sign in the south.
- Southern tester's checklist (m24; none of it can be checked on a northern rig): the home reference LST - 6 h against
  the real sky (Set home at the marks, a GoTo lands on the star); the meridian flip side and the tracking room before
  the ring end after a southern GoTo; the RA tracking limit stopping at the ring; the polar loop's ALT/AZ motor sense
  (the ALT motor sits in the body turned 180 deg, the AZ motor in the base); a solve near the south celestial pole; the
  true-home stage and Set home from a solve end to end; E1 above; the hemisphere change shifting the home reference
  (`configureHemisphere`, no host test: `Mount.cpp` is not host-built).
- Moon sessions (m23) left: t07 bench (cap-on margin, camera task stack "camera task left" on a 100-frame run, forced
  `moonlost` by covering the scope); t08 Moon night; a run where all probes clip at 1 line is refused with the `nomoon`
  text (needs its own "Moon too bright" token); the LCD has no Moon preset.
- Measure sky (m27) left: bench run on hardware (zenith GoTo, return, Centre, SKY.txt line); solve-task stack margin
  with runSky and the nested Centre unmeasured; the return can go to a stale target after a jog; `nosite` also covers
  a Motus that did not reply (`nomount`); SKY.txt is deletable from the files API; the sky buffer may be stale; an LCD
  STOP during an idle-arrival return ends the run as done (should read stopped); wiki shot of the Measure sky card;
  after the m03 -> m08 -> m15 chain lands: m03's STOP count and m15's LCD-move gate.
- Compare page (m17) left: view 2's SNR per sqrt(total exposure) plot; tolerance sliders not remembered; a missing
  `GAIN` counts as x1; Keep and the benchmark untested in Safari and Firefox; measures unverified on real Iris stacks (sky night).
- Linux gcc -O2 `-Wformat-truncation`: `firmware/iris/src/core/Session.cpp:520` copies a key into `MasterPick::key[12]`
  (pre-existing; CI builds at -O0 and passes). Size the buffer to the longest key or use the key's own length.
<!-- Bugs and small changes that are not worth a milestone; each ships as a fix. -->
- [ ] **A hold run outlives a handover (found 2026-12-19, m12 + m03's Z).** A phone demoted while it holds an AZ/ALT
  pad keeps its run: its release (`:XSQ`) is refused as a watcher's, and with m03's Z the new prime's release of that
  axis is dropped too (the run is another client's), so only a STOP ends it. Fix: at a handover Iris ends the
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
- [ ] **Live view vs WiFi (camera bench step 6, skipped 2026-12-09).** Without the stream Iris answered fine (ping 6 ms
  average, no loss, file downloads ~390 KB/s, lab image `spike/camera-lab` bf25385's parent d5593bc). After `cam on`
  with a phone page open (live view on :81), Iris stopped answering on WiFi while it still reported the network
  joined (rssi -37): no ping, no HTTP, `ws: kick slot 0 silent` repeating. Closing the phone page brought ping back
  after ~80 s but at 300-870 ms, and HTTP still timed out minutes later (die ~60-70 C). Measure properly: ping, API
  time and download speed with the stream on and off, the stream's frame rate and size, then find what blocks lwIP or
  httpd (stream task priority, socket send buffer, the :81 server holding a socket). Check the release build too. (patch)
  Update 2026-12-21 (m30): cause found and fixed in two parts: the camera driver's task (priority 23) shared core 0
  with WiFi and lwIP (now core 1), and live view captured into PSRAM with no viewer (now `CAMERA_GRAB_WHEN_EMPTY`).
  Core 1 alone: live view 10-20 fps, 0 % loss once settled, but 60-560 ms pings in the first minutes after boot with
  the camera on. Left: bench soak of the m30 beta (boot run camera on vs off, an hour with the stream on); close
  this item then.
- [ ] **Self-test of `/api/files` (written in fix/link-net-batch) not run yet:** run it on the bench on a card marked
  `SCRATCH.TXT` (its card tests format the card). (trivial)
- [ ] **The 40 s x4 dark master on the bench card is bad** (median 132 against 94/104 for 30 s/50 s x4): redo it. (trivial)
- [ ] link-perf WiFi path (bench 2026-12-07): mostly the home WiFi (13 ms ping on Iris's own access point against
  100-350 ms at home); Iris-side suspects (`cam_task` at the WiFi task's priority, flash/PSRAM bus contention) not ruled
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
- [ ] **Bench: Motus LCD priority (m15).** (1) An LCD GoTo, then a phone GoTo while it slews: refused, the banner shows.
  (2) A phone STOP during an LCD move: it stops. (3) Iris's Centre on target after an LCD GoTo (camera behind an
  eyepiece): not refused. (4) Guiding pauses during an LCD Adjust step and resumes after the settle time. (5) A phone jog
  during an LCD GoTo: jog refused (or not started), the LCD GoTo continues, the banner stays. (patch)
- [ ] **Bench: image metadata (m04 t07).** The stacked JPEG opens in Safari, Chrome, Firefox and the phone galleries and
  its EXIF reads right in exiftool (`-validate -warning`); the FITS cards (`OBJCTRA`/`OBJCTDEC`, `SITELAT`/`SITELONG`)
  read in astropy, Siril and ASTAP. (bench, trivial)
- [ ] **Bench: Focus mm.** 4096 half steps per motor turn, gear 4 and 20 mm per knob turn are assumptions (Focus card
  settings): measure them and set the defaults. (bench, trivial)
- [ ] **Images downloads under 50 MB streamed to a Blob with progress and cancel** (m05 t05, skipped: it changes every
  download on iOS/Android; needs a phone and the bench Iris). (patch)
- [ ] **Camera page Option C offset:** drag the target off-centre after Centre on target and keep that offset for the
  session (Iris + page, five languages). (patch)
- [ ] **Automatic Centre misses an LCD GoTo shorter than one `:XU#` poll** (a client's is seen since m09). m15's field 22
  `lcdn` counts every LCD-move start (steps too) and an LCD SYNC is not a move: use it with a move-kind or a GoTo-only
  count. Motus + Iris, on top of m15. (patch)
- [ ] **bridge-webui review minors:** about 25 "minor (deferred)" notes live only in
  `plans/archive/bridge-webui/progress.md`; sort them (most may be gone) and keep the live ones here. (trivial)
- [ ] **Pre-0xA7 settings block migration (round 9 (4)):** a block 0xA1-0xA5 is migrated at the first boot with the
  marker cleared first, so a power cut in that window loses the LCD settings (only users who skip versions); migrate
  after a few seconds of uptime. (patch)
- [ ] **Retired settings rows:** drop them from the `:XCL` list (ids stay reserved; kept so a v0.18 Iris's diff stayed
  quiet). (trivial)
- [ ] **Per-frame calibration slower than designed (m01, bench 2026-12-10).** After m01: 3.0 s per frame with a master
  (was 6.6), a frame every 4.7 s at short exposures, master prep 11.8 s (target <= 1.5 s and <= 8 s; design.md §5.8
  0.1-0.2 s, 3-6 s). Next idea: the k fit's 11 dependent passes cut to ~7 with predicted fine histograms in the coarse
  pass and a fallback (needs the gate and a bench flash); dropping a clip iteration changes results (not done). (patch)

## Later
- **Nebulae whose catalog magnitude is still their stars'** (m35 t05): IC 4703 has the cluster's magnitude; NGC 2247, NGC 1973 and
  IC 2145 look star-lit. The reach model takes them as they are, so their times read too short. (trivial)
- **Card jobs on Iris's server task** (m32 review): `GET /api/motus/backups` and `POST /api/catalog/upload` wait for the SD
  task there, so a WebSocket STOP waits behind a long card job (a wide star query, a slow card). Move the list to
  `net/Files`' worker and the upload's writes to a posted job.
- **Two endless slow downloads hold both `net/Files` workers** (m32 review): only a 10 s stall ends one, so lists and other
  downloads get `busy` meanwhile. STOP is not touched. A limit needs a rate that no honest weak phone falls under.

- (bench 2026-12-21) One place for page warnings (user): every warning except the status bar comes as an on-screen
  alert (a modal the user dismisses), so it is clear what warned and where; today notes appear in thin lines under
  the control that caused them. Needs its own design (which messages, stacking, night palette). (milestone)
- (bench 2026-12-21) Why does Auto exposure drift during a scan (user question, Camera page)? Not yet understood:
  reproduce at the bench with the Iris log. (to look at)
- (m30, 2026-12-21) Sensor heat with the live view armed: the sensor stays powered and clocked with no viewer (m30
  stops only the capture). Once the camera NTC is fitted, compare the dark-frame temperature with the live view armed
  vs the camera off; power the sensor down with no viewer only if it matters. (to measure)
- **Bench test: [`docs/bench-test.md`](docs/bench-test.md)** (nothing since ~v0.4 has run on hardware). First: the
  `:MAZ` sign and unit and the LCD STOP gap during polar moves from idle (Solving, polar and guiding); Own WiFi Auto
  teardown (WiFi). (Update all, Motus's GitHub download and the TLS memory ran on hardware 2026-12-07.) Then by area:
  - [Before you start](docs/bench-test.md#before-you-start): supply, SWD, first flash, debug build, USB console.
  - [Motus board and LCD](docs/bench-test.md#motus-board-and-lcd): driver enables, serial, LCD, supply sense, LTO.
  - [Motus motion](docs/bench-test.md#motus-motion): manual slews, idle (F1), limits, Motors rows, buzz, backlash.
  - [Settings store and upgrades](docs/bench-test.md#settings-store-and-upgrades): old blocks, 0xA7, flash emulation.
  - [Loader and Motus updates](docs/bench-test.md#loader-and-motus-updates): first install, power cuts, BadSig.
  - [Iris core and phones](docs/bench-test.md#iris-core-and-phones): routes, guards, STOP latency, F3, S3, S7, S5.
  - [WiFi](docs/bench-test.md#wifi): saved hotspots, Own WiFi On, Own WiFi Auto (F4).
  - [Iris and Motus updates](docs/bench-test.md#iris-and-motus-updates): signed, channels, Update all (S1), TLS memory.
  - [Camera and imaging](docs/bench-test.md#camera-and-imaging): calibration, fit, focus, darks (S6), Images, the v0.21
    checks, SD, and B6 (Iris's stack of the 2026-12-08 frames against the PC prototype: noise, hot-pixel repair,
    rejected fraction; needs the frames written to the card).
  - [Solving, polar and guiding](docs/bench-test.md#solving-polar-and-guiding): solve, polar (S4a), guiding (automatic
    since v0.21), Centre on target, S2, S8; the guiding follow-ups (m11, v0.22: cos(DEC), dithering, the guide window,
    the recalibrate hint). Dither cadence (every 3rd frame) and size (+-12 sensor px) are first guesses: tune them on
    sky stacks.
  - Pages calculator (`pages/calc.html`, `pages/explain.html`, m10, m13; checked in desktop Chromium only): iPhone
    Safari, Android Chrome and Firefox; the eyepiece rows and the Barlow list on the phone keypads (space, `;`, `/`);
    offline from the second visit; the five languages, `?lang=` and the browser's language (also `loc.html`, the GPS
    hop: both return paths from the Iris page on a real phone); the numbers against
    `firmware/iris/tools/reach_estimate.py` for the user's own rig and site; the session planner's Moon against a real
    night (an SQM reading with and without the Moon); the Settings > Optics link opens it.
  - Boards: SKR Mini E3 V2 over ST-Link connecting under reset (NRST wired) is untested (round 9 (3)).
  - [First night](docs/bench-test.md#first-night) and the [v0.19 open points](docs/bench-test.md#open-points-of-the-v019-final-review).
- **Stack JPEG leftovers (the full-image stretch, hot-pixel repair and background model shipped in v0.22.0-beta.3).**
  From the prototype (`firmware/iris/tools/stack_jpeg_proto.py`): a few hot-pixel clusters still get through (green
  dots) and the background sits darker than it needs to; judge on the next sky stacks. GIMP shows a `TOP-DOWN` FITS
  upside down (Siril and ASTAP read `ROWORDER`).
- **Camera sensor.** Hardware 2x2 binning with ISP RAW set B shipped in the camera round (`plans/archive/camera/`,
  `04-binned-raw.md`, `research/noise-repair.md` §5). Bench 2026-12-08: per-pixel SNR at 9 s x4 full 7.6, software 2x2
  15.1, hardware 2x2 14.7 (the sensor averages, no read-noise gain); 2x2 skipping: black 121, ~2.5x digital gain, no use;
  gain stops at x8 (x16 = x8). A better sensor: ROADMAP.md "Camera Iris 2". Not worth it
  (2026-12-07, not tested): the ISP's YUV422 / RGB565 outputs for sessions (gamma-encoded, denoised and sharpened, not
  linear: breaks darks, stacking and photometry; a full YUV frame needs 9.8 MB, no single PSRAM block; RGB565 keeps 5-6
  bits per colour; AWB/AE must be pinned). Software 2x2 of the stack JPEG: Debate.
- **Exposures beyond 26.8 s need a slower sensor clock, untested (2026-12-09).** The lab's `div`
  (`spike/camera-lab` `firmware/iris/src/hw/Lab.cpp:434,504`) stretches every period (`exp <= 53.6 x div` accepted) but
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
  Card dump (`OAC_CARDDUMP`): over 4.5 GB it hung 6 times, dropped bytes and got WiFi log lines inside the file data
  (the CRC caught every one); since fix/link-net-batch the log is off the port during a get, one-block jobs and a 20 s
  silent port ends the get with `ERR`; the stall itself is not found: re-check on the next big dump.
- **Star names:** the machine-readable WGSN list (IAU-CSN.txt) is from 2022; rerun
  `firmware/iris/tools/make_star_names.py --src` when a newer copy appears (its `FAST` table stops it if Barnard's Star's
  epoch-1991.25 row was corrected).
- **LCD networks follow-ups (m08, bench t06 pending).** The LCD's join shows "Join asked" only: whether Iris joined
  shows on the Mode line later, a refusal (a tag that changed, a phone on Own WiFi On) shows nothing. The Saved
  networks bar is found by turning the knob on the Network page (no arrow hint). `wifi scan` turns the station on for the
  scan when it is off (Own WiFi On with no network): check on the bench that the access point stays up through it.
- **Release pipeline (round 10).** The leak scan's path and e-mail patterns could hit by chance in compressed data (the
  gzipped app): an exact `ALLOW` entry, never a broad one.
- **v0.19 follow-ups (accepted limits; act only if the bench or sky shows them).**
  - Update downloads: if the log shows read-phase `net` failures, restart a Motus download whose read broke mid-way from
    the start (reset its `BufSink`); Iris image and catalog downloads would need their own restart (`Writer` / `Update`
    slot). Worst case per failed step is now about a minute (two passes + 2 s).
  - Own WiFi Auto: hysteresis for a marginal hotspot if the bench shows bouncing; a GoTo started on Motus's LCD is
    seen at the next `:XU#` (up to 1 s), so a phone's STOP in that window can still meet a scan (a Motus push of its
    motion state would close it).
  - Update all: `allJob`'s failure rules (order of calls on TLS, `Update`, the SD task, the loader session) have no host
    test (no seam). After a failed install that leaves Motus in its loader, Update all refuses `nomotus` (retry: the
    Motus box's "Install from the card"). A custom or loader-less Motus older than Iris keeps the banner although
    Update all refuses it (reason shown). A corrupt-but-signed Iris image would surface only as `end` after Motus was
    updated.
  - Set home from solve: the RA home estimate carries cone error and polar misalignment / sin(pole distance), about 3x
    the polar error at 20 deg: a two-point fit if the sky test shows scatter. Widening it to anywhere in the sky (today
    `homefar` beyond 30° from home, `homebig` over 5°) needs the pier side from the step counts and a cone-error check.
    Southern sites: m24.
  - Mount bar: `:XU#` has no guiding-pulse state; parking, parked and fault (4/6/7) do not occur on the Robin E3 (Unpark
    sends `:hU#`, a no-op there).
  - Polar loop and drift: "per night" is per Iris boot (a reboot resets the 20' budget); the divergence check looks only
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
  listener or client class (`firmware/iris/CLAUDE.md` "Sockets").
- LCD STOP and `:MS` race: a GoTo from another client between an LCD STOP and the next `:XU#` is not seen (Iris's
  own `:MS#` after an LCD STOP is closed by m03's STOP count).
- **Flat frames (user, 2026-12-12).** Frames of an evenly lit field through the same optics, focus and camera position,
  to divide out vignetting and dust shadows (darks cannot). Capture on Iris as a run kind of its own (auto exposure
  to about half the 8-bit range, binned like the lights, ~20-30 frames), a master flat (bias/dark-flat subtracted,
  median, normalised to 1) kept per optics preset and camera position, and the stack divides each calibrated light by
  it. Light source: dusk sky, a tablet or LED panel, or a translucent white 3D-printed flat cap with a diffuser (thin,
  100 % infill, lit from outside or with LEDs inside; a cap with LEDs Iris switches would allow automatic flats).
  A flat is valid only until focus or the camera position changes: the page warns when the flat is older than those.

## Debate
- **Phone STOP bar flickers: router test and wiki note left (bench 2026-12-04, cause found 2026-12-05).** Page side
  fixed in v0.20 (A1 kick log and IP in status, A2 mount-state push, `:XNF` slow poll, bar grace). What is left: change
  one setting at a time on the home WiFi (list under "To try") with a 150 s ping after each, then write a wiki
  note for users with WPA3 / 802.11ax routers. Record of the measurements:
  - Measured from the PC 2026-12-04 (Iris 0.19.0-beta.1 on the home WiFi, RSSI -52 dBm, mount idle, no live
    view viewer):
    - Ping to Iris averages ~245 ms, with spikes to 1.1-2.3 s and no loss. Another ESP device on the same network
      (another LAN device) answered in 2-17 ms (average 4 ms) at the same time. Correction 2026-12-05: that was a weak
      control, not proof that the router is fine. another LAN device is an Espressif device (probably a smart plug or
      sensor) that uses WiFi power saving, so the router delivers to it when it wakes up. Iris never sleeps
      (`WiFi.setSleep(false)`), and the router treats it differently.
    - `:XU#` over TCP :4030, 45 polls 1 s apart: median 133 ms, p90 856 ms, max 1.34 s, no timeouts.
    - With 1-2 s network stalls, a page doing three polls in a row easily misses the 4 s `:XU#` freshness, and the
      12 s silence kick becomes reachable. The flicker most likely comes from these stalls; the bar design then
      amplifies them.
    - The camera is ruled out: the stalls stay the same with it fully off (`cam off`, design.md §1).
  - **Cause found 2026-12-05: the home network, not Iris** (bench test 2, docs/bench-test.md "Network stalls").
    Each run lasted 150 s, one ping a second, on Iris 0.19.0-beta.1 (custom build), mount idle, camera on:

    | Network | Lost | Median | Over 200 ms | Max |
    |---|---|---|---|---|
    | the home WiFi (WPA3-Personal only, 802.11ax router, channel 11, RSSI -48 dBm) | 5 | 153 ms | ~70 | 1.8 s |
    | iPhone hotspot (channel 6, RSSI -57 dBm) | 0 | 49 ms | 9 | 1.6 s |
    | the hotspot itself (control) | 0 | 4 ms | 0 | 48 ms |

    - On the home network the router (median 2 ms) and another LAN device (median 4 ms) stayed clean at the same moments.
      On 12-05 Iris stalled all the time; on 12-04 it was clean between 60 s bursts.
    - Replies arrive 0.5-2 s late with almost no loss: the packets are held, not resent. On the home network the
      router holds them for this client.
    - The hotspot clears most of it. Its 49 ms median is normal: an iPhone hotspot passes client-to-client traffic
      through the phone. The 9 slow replies all came in the last 80 s, about 13 s apart, after 72 clean seconds.
      This is probably the hotspot's own power saving; not followed up.
    - Ruled out on Iris (code reading and bench): `JoinCycle` does nothing while joined. No 60 s timer touches
      the radio. Every core-0 task runs at priority 1-2, far below the WiFi driver (~23). The PC's ARP entry stayed
      Reachable through the slow pings, so bench test 3 (static ARP) is not needed. No Iris code change is needed.
    - Slice A2 (the bar's grace period, the mount state pushed instead of polled) keeps the page steady through
      such stalls. The user finds the bar fine now (2026-12-05).
    - To try (the user's call, not done yet): change one router setting at a time on the home WiFi, with a
      150 s ping after each:
      - WPA2/WPA3 mixed mode, or WPA2 only;
      - 802.11ax extras off: target wake time, OFDMA, airtime fairness, band steering or Smart Connect,
        multicast-to-unicast;
      - DTIM 1.
      Then write a wiki note for users with WPA3/802.11ax routers.
- Slew torque with `TMC_TPWMTHRS` 1500 (spreadCycle above ~31 full steps/s) not checked (bench-test.md, Motus motion).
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
  `firmware/iris/tools/bin_proto.py` on the 2026-12-07 night (22 sessions + 28 synthetic 6-sigma stars per stack):
  binning after the readout gives no gain in a star's total SNR (flux SNR 0.83-1.0x of full res: the read noise is in
  every pixel already); it gives a quieter picture per output pixel (luminance noise 0.54x at 2x2, 0.45x at 3x3) and
  fewer coloured hot-pixel dots (681 -> 112 / 31 per megapixel), at ~+0.5″ star width. Hot pixels must be repaired at
  full resolution first (after binning they smear and the repair eats star cores: real-dipper peak SNR 0.96x against
  1.31x). Best by eye: 2x2 binned planes then bilinear (`bin2_pre`) and 2x2 then superpixel (`super2+bin2_pre`); 3x3 is
  blocky; noise not white (1.14-1.20x the 1/k ideal). With the 3x Barlow (0.48″/px) 2x2/3x3 lose no detail; at 12.5 mm
  alone (1.43″/px) 2x2 makes stars blockier.
- **Catalog builds at the finder:** a build waits while automatic guiding runs, because Iris counts guiding as the
  mount moving (`netview::mountMoving`). May a build run while only guiding moves the mount, or stay "turn guiding off
  to build"?
- **16-bit RGB FITS of the stack** (NAXIS3 = 3; the CFA FITS is written today and Siril debayers it): wanted?
- **Bright-star test meridian side:** the cost only avoids bodies within 30 min of the meridian. Prefer the side the next
  target uses? The side depends on the home position, the RA limit rows and the hemisphere in
  `Mount::CalculateStepperPositions`, and the page does not know the next target: which rule?
- **Installer settings backup and restore over USB** (`:XCL`/`:XCS` on USART1, round 10 (1)): park it until a board
  with a working USART1 TX (see the USB transmit item below), or build it untested?
- **BAYERPAT walk limits (m01, accepted):** one NVS slot, so two cards swapped back and forth walk again once per swap; a
  file that stays unreadable keeps its card unmarked; a card written by a pre-v0.22 Iris after its walk is not walked
  again. Won't fix (a one-off repair of beta.1 cards), or an NVS ring of ~4 card ids (trivial)?
- **Confirm "never" and delete:** hardware anti-rollback (IDF secure-version eFuse; irreversible, Decisions 2026-11-30
  say no) and the runtime config left out of the Motors rows (microstepping is compile-time throughout the step maths,
  AZ/ALT steps/deg are past the 4-digit `:XCS`, driver slots).

