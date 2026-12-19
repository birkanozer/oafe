# m18-sky-meter: design

Status: draft for the user's approval (2026-12-19). Phase 1 of `feature-workflow`; `plan.md` follows.

## Intent

The image database (m26) compares images across rigs and sites, and light pollution moves the numbers as much as the
hardware does. The Link measures the sky brightness itself, from the stars it already solves against, and writes it into
every light stack it keeps, together with the optics as separate values, so an image carries the conditions it was taken
in (user 2026-12-19: computed on the device, never typed; no SQM meter or light-pollution map, user 2026-12-12).

## Goals

1. **Per session (A, automatic):** before a light session's stack, the Link solves the session's last light frame, fits
   the camera's zero point against the Tycho stars it matched, and turns the sky around those stars into a sky
   brightness in mag/arcsec² (SQM). It goes into the stack FITS, the stack JPEG's EXIF and the session text.
2. **Optics as separate values** (user 2026-12-19) in FITS and EXIF: the telescope's (or finder's) own focal length, the
   eyepiece, the Barlow, the camera lens, the camera position; the effective focal length (`FOCALLEN`) and the camera
   (`INSTRUME`) stay.
3. The phone shows the value as **SQM only** (mag/arcsec², user 2026-12-19; no Bortle class), with its flags.
4. The Pages calculator takes a measured SQM from the Link page and marks it measured.
5. Tests on synthetic frames now; the numbers are checked on the first clear sky night (t06, bench).

## Non-goals

- **Measure sky (C) is not in m18** (user 2026-12-19, to shorten the milestone): it moves to its own milestone,
  m27-sky-zenith, with the rulings already made (below). m18 fixes the key names and the photometry it will reuse.
- No extinction fit (stars and sky go through the same air, so the SQM "as seen" needs none); the zero point is given at
  the measurement's airmass.
- No per-frame measurement (user chose A + C, not B), no sky map over the night, no Bortle class.
- No change to the Drive.

## Constraints and facts (from the code; research: `.progress/20261219_1149_backlog-round/agent-m18-research.md`)

- The star finder (`core/Stack stackFindStars`) works on the binned luminance (a 4x4 frame block summed over all four
  CFA colours) with a **global** median background and a 5x5 centroid, keeps the 30 brightest (`kMaxStars`);
  `Star {x, y, flux}`. Photometry therefore measures its own fluxes (below) and uses the finder only for positions.
- `stars.bin` records carry VT (else BT) in mmag and `col` = BT-VT (`core/Tycho Rec`), Tycho to VT 12. The solver
  result (`core/Solve SolveResult`) keeps only the match count: a bounded list of matched pairs (image x/y, catalog
  index) must be added (internal RAM is short during a session solve: `core/MemBudget`).
- A `"source":"session"` solve reads the session's last stars (`session::lastStars`) and refuses stars older than
  10 min (`kSolveSessionAgeMs`); it is allowed beside a running session or stack.
- The FITS header of a light stack and of a frame is **one 2880-byte block, full** (`core/Fits.cpp:65-70`: "END is
  card 36, none free"), and the Link's readers assume one block: `readJob` (`hw/Session.cpp:437-449`), `lookOpenJob`
  (:1226), the one-block buffers (:1463, :2766), the re-stack header parse (:986-1075), `wholeFits`
  (`core/SdCheck.cpp:251-254`), `masterOnCard` (:521), `Files.cpp:410`, `Darks.cpp:99`, the BayerFix readers,
  `kStackFileBytes`/`kFrameFileBytes`. The phone page (`app/images.js:88`) and m16's `pages/fits.js` read any number
  of blocks. The EXIF UserComment buffer (240 chars) grows to fit the new keys.
- The stack is written in strips (`stackEmit`); its header is rewritten in place only at the same size (:1967-1973);
  the EXIF is built from the header before the JPEG encoder starts (:1293, :1339). A value measured after the stack
  could not reach the files without a second pass.
- Frame values are 8-bit ADU, bias and dark subtracted when a master matched (`calibApply`), else with the pedestal in
  (`kAutoBlackAdu`); nothing normalises the background, so the absolute sky level is kept.
- A re-stack reruns `stack()` from the frames and never reads the old stack.
- `session::start` checks `solve::busy()` (:3351) but its recheck (:3390) covers only `working()`: not atomic.
- Expected catalog stars in the field (76/700, VT <= 12): 50-150 at a 25 mm eyepiece, 13-37 at 12.5 mm, 5-15 at 8 mm
  (estimate from the mean density; no real-sky solve is logged yet).
- Feasibility model (`.progress/20261219_1149_backlog-round/agent-m18-feasibility.md`, the reach constants plus a point
  source model; not measured): on the default presets (10x2, 10x4, 20x2, 20x4; gain stops at x8) stars brighter than
  VT ~9-10.5 saturate at 25 mm. Usable stars (unsaturated, aperture SNR >= 10) at mean density: 13-18 at 25 mm, 6-8 at
  12.5 mm, under 8 near the galactic poles. The finder's 30 brightest are mostly saturated ones, so photometry must
  measure at the solved catalog positions, not at the finder's stars.
- **The sky is faint in 8-bit frames:** 0.01-0.4 ADU above the bias at SQM 21, 0.04-2.2 ADU at SQM 19. Averaging many
  noisy pixels resolves fractions of an ADU, but the bias must be known to ~0.1 ADU: only a matching master dark gives
  that. So the value is good for suburban and city skies and becomes a lower bound ("at least this dark") at dark
  sites.
- Effective focal length: `core/Optics opticsDerivePreset`: `F = (finder ? ffl : telFl) x Barlow`, `efl = prime ? F :
  F / eyepiece x camFl`. The camera lens focal length cannot be read from the module: it comes from Settings > Optics;
  unset in an afocal preset -> the phone asks for it in the optics setup; after a plate solve the page already offers
  the measured value (`app/optics.js`).

## Approach

One sensible way: the measurement runs on the Link. The catalog is there (Tycho-2 is CC BY-NC and never leaves the
user's card, so the Pages site cannot do it), the solver is there, and the value must be in the file before it leaves
the device.

## Design

### Photometry (`core/Photometry`, new, host-tested)

- Input: the matched pairs (image x/y, VT, BT-VT), the frame's luminance (2x2 CFA cells: 640x474 for set B), exposure,
  gain, pixel scale (from the solve, arcsec/px), the bias level and whether a master dark was subtracted.
- Stars: forced photometry at every catalog star the solve maps into the frame (VT <= 12), not only the finder's 30;
  a bounded list.
- Flux: aperture radius 3 x the median FWHM, a local annulus for the background (sigma-clipped **mean**, not a median:
  8-bit pixels would step the sky by 0.2-0.35 mag at a few ADU), stars with a saturated or edge pixel dropped, a
  curve-of-growth correction from the brightest unsaturated stars.
- Zero point: robust fit of `VT = ZP - 2.5 log10(flux / t) + c x (BT - VT)` (sigma-clip 3, at least 8 stars; else
  `fewstars`). `c` is fixed at 0 (`shortcut:` until the sky night) unless at least 15 stars span BT-VT >= 0.5, then
  fitted. `ZP` in mag for 1 ADU/s at the frame's gain and bin.
- Sky: per matched star, its annulus mean minus the bias when no dark was subtracted, per second per arcsec²:
  `SQM = ZP - 2.5 log10(bg / t / scale²)`; `SKYMAG` is the median over the stars, `SKYRMS` their spread. Sampling the
  sky beside the stars follows vignetting the way the zero point does, and an extended target between them does not
  lift it.
- Flags: `moon` (Moon above the horizon), `twilight` (Sun above -18 deg), `floor` (the sky above the master dark is
  under 3 times its own uncertainty, from the annulus scatter and a 0.1 ADU dark allowance: `SKYMAG` is then the
  faintest value that is still certain, a lower bound). No master dark: the bias is only assumed (`kAutoBlackAdu`, off
  by more than the sky itself), so no `SKYMAG` is written (`SKYERR = nodark`); the zero point still is (the annulus
  takes the local level). Sun and Moon
  from a low-precision series in `core/`.
- Result: `{ ok, sqm, zp, colourTerm, nStars, rms, alt, flags, reason }`; reasons `nosolve`, `nocat`, `fewstars`
  (`SKYERR` also `nodark`, `noscale`: no optics set, `busy`: another solve was running).
  No site or clock: the SQM is still written, the altitude and the Moon and twilight flags are left out.

### Session end (A)

- Measured from the session's **last light frame** (calibrated as written; re-read from the card when no longer in
  RAM), before the stack starts, so the stack FITS, the JPEG's EXIF and the session text get it in the one pass they
  have today. A clouded or trailed last frame (`nosolve`, `fewstars`) falls back to the frame before it, at most three.
- Adds a few seconds before the stack, all tries together at most 30 s (`cfg::kSkyMaxMs`; past it the last reason);
  the recheck at :3390 also checks `solve::busy()`, fixing the race.
- It never fails the session: any failure writes `SKYERR = <reason>` and the stack runs as before.
- A re-stack copies the `sky:` line of the session text into the new stack's cards; no new solve. A session from before
  m18 (no `sky:` line) gets no sky cards and no `SKYERR`.
- Dark runs are never measured.

### Values written

- FITS headers of light stacks and frames grow to **two blocks** (72 cards); every Link reader above finds `END` and
  the data offset through one helper in `core/Fits`, and `wholeFits` takes any whole number of blocks. Masters and dark
  runs stay one block. One-block and two-block frames mix in a re-stack. A Link downgraded below m18 cannot re-stack a
  new session (its readers take one block): noted in the CHANGELOG.
- Key names, fixed now (m16, m26 and m27 read them):
  - Sky (stacks): `SKYMAG` (mag/arcsec²), `SKYZP` (mag at 1 ADU/s), `SKYNSTAR`, `SKYRMS` (mag), `SKYALT` (deg, a
    number), `SKYALTB` (the band's lower edge, deg), `SKYFLAG` (comma-separated, or empty), `SKYERR` (only when not
    measured), `SKYMETH` (`oafe-sky 1`: method and version, so m26 compares like with like).
  - Optics (frames and stacks): `TELFOCAL` (mm, the telescope's or finder's own), `EYEPFL` (mm, absent at prime
    focus), `EYEPAFOV` (deg, when known), `BARLOW` (factor, 1 = none), `CAMLENS` (mm, afocal only), `CAMPOS`
    (`eyepiece`, `finder` or `prime`); `FOCALLEN` (effective) and `INSTRUME` kept. The aperture stays the standard
    `APTDIA` (mm; absent for a finder preset), on frames and stacks; no separate `APERTURE` card.
  - `SKYZP` convention (as built, `core/Photometry` and `hw/Session skyMeasure`): the unit is one luminance cell, the
    SUM of a 2x2 CFA cell's four stored 8-bit pixels (ADU, bias and dark subtracted with a master, else the pedestal in);
    `t` in "mag for 1 ADU/s" is one frame's exposure (the measured frame is a single light frame, never the stack);
    a stack's `EXPTIME` is per frame too (`STACKCNT` frames: total = `EXPTIME` x `STACKCNT`). At the frame's `GAIN`
    and 2x2 binning (a cell = 4x4 sensor pixels, so its scale is 4 x the solve's per-pixel scale).
  - Session text: `sky: [sqm=] [zp=] [n=] [rms=] [alt=<whole deg>] [altb=<band edge>] flags=<list> [err=] meth=oafe-sky 1`
    (`alt=` only with location `exact`, `altb=` the band); the frames it came from in `sky meter:` lines.
- **Altitude and the site:** with the pointing and the time, a session's altitude narrows down where it was taken. With
  the optics location mode `exact` (the user chose to carry the site) `SKYALT` is written in whole degrees; with `off`,
  `fuzzy` or `lat` only `SKYALTB` is written, a 10-degree band (user 2026-12-19; `lat` moved to the band at the final
  review, 2026-12-20: a whole altitude with the latitude, the time and the pointing gives the longitude back). Across many files with exact
  times and pointings a band still leaks more than one file does (a target crossing a band edge pins it): acceptable
  on the user's own card; m26's export re-bins or strips it (an m26 rule). m16 hides `SKYALT` and `SKYALTB` with the
  site keys (added to m16's `HIDDEN_KEYS` in its t04).
- EXIF: the same keys in UserComment (`KEY=value`), `FocalLength` stays the effective one.
- Session text: one `sky:` line with the result or the reason.

### Phone and Pages

- Camera page: the session's value in the session list (`SQM 20.4 mag/arcsec²`, the flags in words); the optics setup
  asks for the camera lens when an afocal preset has none (five languages).
- `pages/calc`: the Link page links to the calculator with `?sky=<sqm>`; the calculator fills the sky field and marks
  it "measured" (the assumed inputs stay marked as assumed).

### Tests and bench

- Native tests: photometry on synthetic frames (stars of known magnitude and colour with Moffat wings, a known sky,
  noise, 8-bit quantisation): ZP and SQM within 0.05 mag; too few stars, saturation, edge stars, no dark, `floor`, the
  fall-back frames, Moon and twilight flags at known dates; the two-block header through every reader; the EXIF comment
  with every key; the re-stack copy.
- t06 (bench, the user's go to flash): a clear night: the session values against a typical SQM for the site, the zero
  point at the edges vs the centre, matched star counts per eyepiece and preset. Every number stays unverified until
  this night.

## Rulings (for the user to check)

1. Luminance instead of the green channel; colour term fixed at 0 unless the stars allow a fit; ~±0.3 mag until t06
   (my estimate, not measured).
2. No extinction fit; the ZP is given at its airmass.
3. Session value from the last light frame before the stack (one write pass), falling back up to three frames; a
   re-stack copies it from the text.
4. A failed measurement never fails a session; `SKYERR` says why.
5. Light stack and frame headers grow to two blocks, read through one helper; masters stay one block.
6. `SKYALT` with location mode `exact` only, `SKYALTB` (10-degree band) otherwise, `lat` too (user); m16 hides both.
7. At least 8 usable stars, measured at the catalog positions; the 25 mm eyepiece gets 13-18 on the default presets,
   12.5 mm and shorter will often give `fewstars` (model, not measured).
11. Dark sites get a lower bound (`floor`); no master dark, no sky value (`nodark`). The meter is exact for suburban and
    city skies, the database's most common case (model, not measured).
8. Sky beside the stars (clipped mean in the annuli), not a whole-frame median.
9. Branch off `dev`, not on the unmerged m03 -> m08 -> m15 chain; m18 touches no move code, so the chain merge only
   meets it in `hw/Solve` (matched pairs).
10. Release: a beta tag at the end (release-per-milestone); the sky night after it, with the user's go.

## Order and estimate

About 2 days of work, ~1-1.5 days elapsed:
- t01 two-block headers (the reader helper) and the optics cards in FITS and EXIF, with the phone's camera-lens prompt
  ∥ t02 `core/Photometry` with native tests (no shared files).
- t03 solver matched pairs, session end (A), re-stack copy, `sky:` line, session-start recheck (after t01 and t02).
- t04 Camera page value, `pages/calc` link, five languages, wiki, CHANGELOG (after t03).
- t06 the sky night (bench, after the release).

## m27-sky-zenith (deferred C, rulings kept)

- **Measure sky** button on the Camera page: refused while a session, dark run, solve, guide calibration or autofocus
  runs, while parked, without home, site or clock, or without `stars.bin`. A mount-moving run like the automatic
  alignment: controlling phone only (`controlAllowed`), a run lease, its own move gate (it may start from idle),
  guiding yields, any STOP or other client move ends it; after the chain merge also m03's STOP count and m15's
  LCD-move gate.
- Target at the zenith (user 2026-12-19): hour angle -0.3 h, declination = latitude (altitude ~86 deg, no flip during
  the exposure, works in both hemispheres). Reachable at the default limits (40 N: a flipped GoTo, ring 6.3 h of 7 h;
  35 S: unflipped, 5.7 h). The Drive never refuses a GoTo for RA/DEC limits (`:MS#` refuses only fault, setup, min
  altitude and the Sun), so the Link checks the target against the user's RA ring (`raphys`) itself and ends with
  `limit`. Sidereal time from `:XGL#`, latitude from `:Gt#`; the GoTo is the existing `gotoAim`; a new move gate
  allows the start from idle (`alignMoveGate` demands tracking).
- Its exposure can be longer than a session frame (26 s at x8) to lift the sky above the floor.
- One frame in the session mode (binned set B, a frame preset, the same master pick), so it uses m18's photometry
  and compares with A.
- Return: GoTo back to a tracked target, then the Link's Centre corrects it (also for a moving target); otherwise Go
  home (`:hF#`). The auto Centre is skipped for the zenith GoTo only.
- Sky log `/OAFE/NIGHTS/<night>/SKY.txt` (UTC time, SQM, ZP, stars, altitude, flags; no pointing), in the card check's
  scan list. Its ~86 deg altitude tells nothing and is always written.

## Left to the builder

- Annulus size, the cap on matched pairs and on photometry stars, the photometry buffer's place in PSRAM.
- The Sun/Moon series.
