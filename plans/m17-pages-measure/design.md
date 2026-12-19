# m17-pages-measure: design

Status: approved by the user 2026-12-19. Phase 1 of `feature-workflow`; `plan.md` follows.

## Intent

A benchmark (user 2026-12-19). The compare page (m16) shows images; m17 turns each image into a small set of measured
numbers and compares them with images of similar rigs and conditions, so a user can see (1) whether their rig gives
what it should, (2) which settings work best for their rig, and (3) what another rig would give. The same numbers,
computed by the same code, will describe every image in the shared image repository (m26); m17 reads that
repository's index, which stays empty until m26 fills it.

## Goals

1. **Measures** per image, in the browser (the m16 Worker): star count, FWHM (px and arcsec), background and noise,
   SNR of the stars, the faintest detected star's magnitude where the file has the Link's zero point (`SKYZP`).
2. **Measurement record:** one small JSON object per image (rig, conditions, settings, measures, a method version).
   The same format is what m26 stores beside each repository image.
3. **Three benchmark views** (user: all three):
   1. *Does my rig give what it should?* My value beside the median and spread of matching images.
   2. *Best settings for my rig:* the same rig across exposure x gain: SNR per sqrt(total exposure), faintest magnitude
      against total time.
   3. *What would another rig give?* Rigs compared with normalised numbers (per aperture area, per sqrt(exposure)).
4. **Model estimate: later.** The calculator's model (`pages/reach.js`) covers extended objects per binned pixel, not
   stars, so it cannot predict these measures. Until a point-source model exists (with its Python twin and parity
   test), a view with no matching images says so and links to the calculator.
5. **Storage the user controls** (user 2026-12-19): images and records live in memory by default and are gone when the
   page closes. A "Keep on this device" switch writes them to the browser's IndexedDB, with the place, count and size
   shown. On the next open with stored data a dialog asks Keep or Delete; a Stored data panel lists and deletes them.
   Nothing is sent anywhere; only the user's own GitHub or e-mail submission (m26) shares an image.
6. Five languages, a wiki page.

## Non-goals

- No upload, account, server, analytics or cookie. No sharing from the page itself (m26 handles submissions).
- No plate solving or catalog on Pages (Tycho-2 is CC BY-NC): the faintest magnitude only from the Link's `SKYZP`.
- No measures on stretched JPEGs (not linear): JPEGs keep the m16 view and get a record with their header values only.
- The repository, its contribution rules and the check tool are m26.

## Matching rules (user 2026-12-19: "fine for now, we revisit as images build up")

- **Must be equal:** telescope aperture and focal length (`APTDIA`, `TELFOCAL`), eyepiece (`EYEPFL`), Barlow
  (`BARLOW`), camera (`INSTRUME`) and camera lens (`CAMLENS`), camera position (`CAMPOS`).
- **Near enough** (defaults; a slider widens each): sky ±0.5 mag/arcsec² (`SKYMAG`), sensor temperature ±5 °C
  (`OAFETEMP`), latitude ±5° (repository records carry a rounded latitude; a local file's own site is never read for
  this: the user types a rounded latitude once, kept only in the page's memory unless they keep data), altitude band
  ±10° (`SKYALT`/`SKYALTB`).
- **Per view:** (1) also the same target class (the select below) and the same exposure x gain; (2) exposure x gain free; (3) the rig free, sky and
  temperature near.
- **Missing or bounded values:** a missing condition (no `SKYMAG`, `notemp`, no latitude) matches anything and the image
  is listed with "?" for it; a `floor` sky (a lower bound) matches only skies at least as dark; temperatures match
  within ±5 °C, i.e. the same or the adjacent 5 °C step.
- View 1 also needs the same kind (frame or stack) and a frame count within a factor 2.
- The user's own images count as matches too, so the views work before the repository has any image; a median and
  spread are drawn from 3 matches up, single points below that.
- A file without the m18 cards (older Links, other software): the user fills the missing rig values in a small form
  (its own small form, prefilled from `APTDIA`, `FOCALLEN`, `PIXSCALE` and the calculator's stored rig `rig.js
  stored()`); typed values are marked "typed" in the record.
- Target class: star field, deep sky, planet or Moon: a select per image, defaulted by a small name rule (no target ->
  star field; planet and Moon names; else deep sky); no object table is loaded.

## Approaches

- **A. Inside the compare page (chosen, user 2026-12-19):** two new views, Measures and Benchmark, beside m16's grid.
  Images open once and every view uses them; images that live only in memory would be lost by moving to another page.
- B. A separate `bench.html`: rejected (a page change drops in-memory images, forcing the keep switch or a second load).

## Design

### Files

- `pages/measure.js` (new, pure, node-tested), on the **same luminance and aperture as m18's `core/Photometry`**
  (2x2 CFA cells summed, aperture 3 x FWHM with its curve-of-growth rule), so `SKYZP` applies: m17 owns the JS port and
  a parity test against fixed numbers taken from m18's native tests. Measures: star count, FWHM (a Gaussian fit on the
  brightest unsaturated stars, in arcsec; under 2 px marked "undersampled"), background and noise (clipped mean and MAD
  on a grid), and the **limit at SNR 5** extrapolated from the stars' flux-SNR relation (a rig property, unlike the
  faintest star found): in ADU/s, and as a magnitude when `SKYZP` is present. Saturated stars (8-bit) are skipped.
  Tests are synthetic until m18's sky night.
- `pages/record.js` (new, pure, node-tested): builds a record from the cards and the measures; `match(a, b, view,
  tolerances)`; normalisation; the record's `meth` (`oafe-measure 1`).
- `pages/store.js` (new): IndexedDB (one database `oafe-cmp`, stores `files` and `records`), size estimate
  (`navigator.storage.estimate`), `persist()` asked when the switch goes on (Safari otherwise clears script storage after
  7 days unused), delete one / all; nothing written unless the keep switch is on. With the switch on, every opened file (FITS and JPEG) is copied
  before it goes to the Worker and stored **as it is**, unchanged (user 2026-12-19: it stays on the user's own device);
  the page still never shows a site value. Switching it on after loading keeps the records and says the files must be
  opened again to keep the pictures. m16's "nothing stored" text and wiki change to say this.
- `pages/bench.js` (new): the three views and their SVG graphs (plain SVG, no library), the tolerance sliders.
- `pages/compare.worker.js`: a `measure` call; `compare.html`/`compare.js`: the view switch, the rig form, the keep
  switch, the stored-data dialog and panel.
- Repository index: `pages/bench/index.json` (an empty list, the record format), fetched by the page; m26 fills it and
  adds the images' URLs.

### Record (version `oafe-measure 1`)

`{ meth, label (the target and the date, not the file name), kind ("frame" | "stack" | "jpeg"), rig: { aperture, telFocal, eyepFl, barlow, camLens, camPos, camera,
efl, scale }, cond: { sqm, sqmFlags, temp, latBand, altBand, moon, date }, set: { exp, gain, frames, total }, meas: {
stars, fwhmPx, fwhmArcsec, bg, noise, snr, faintMag }, typed: [ keys typed by the user ] }`. No site coordinates, no
pointing, no exact time (date only).

### Views

- Measures: one row per image, the numbers with units; a differing value marked as in m16's table.
- Benchmark: a view switch 1 / 2 / 3, the tolerance sliders, the count of matching images ("12 images match, 3 from
  this device"), the graph, or "no matching images yet" with a link
  to the calculator.
- View 3 normalises the limit by the light that reaches the sensor, not by aperture area alone: an afocal rig loses
  light where the exit pupil overfills the camera lens, so the factor is `reach.js optics().light` x aperture area,
  and the limit is compared at the same pixel scale band (±25 %) or in magnitudes where `SKYZP` exists.

### Privacy

- Reading a site value for matching is never done; the latitude band comes from the user's typed value or the
  repository record. `record.js` reads the raw `SKYALT`/`SKYALTB` itself and keeps only the 10° band. m16's hidden keys stay hidden in every new view and in the record.
- IndexedDB only with the switch on; the dialog and the panel say where the data is (this browser, this site, this
  device) and how much.

## Constraints

- m16's caps, Worker and unit rules apply. Measures on a 1.2 MP Link stack take under 2 s on a phone (target).
- Browsers: as m16 (iOS 16.4+). IndexedDB in private browsing may refuse: the switch then says it cannot keep data.
- Text keys in all five `pages/lang/*.js`.

## Rulings (for the user to check)

1. The limit at SNR 5 (extrapolated), as a magnitude only with `SKYZP` (Link files from m18 on), else in ADU/s; same
   luminance and aperture rules as m18, ported to JS with a parity test.
7. No model estimate until a point-source model exists; the views work with the user's own images meanwhile.
8. Keep stores the files unchanged (user), FITS and JPEG, plus the records; `persist()` asked.
9. Target class from a select with a name-rule default; no object table loaded.
10. Missing conditions match anything ("?"), `floor` matches as a bound, 3 matches for a median.
2. JPEGs get no measures (stretched).
3. Latitude for matching comes from the repository record or a value the user types, never from the file's site.
4. Records carry the date, not the time; no pointing.
5. The repository index is `pages/bench/index.json`, empty until m26.
6. Graphs in plain SVG.

## Order and estimate

About 2-2.5 days of work, ~1.5 days elapsed: t01 `measure.js` ∥ t02 `store.js` and the dialog/panel; t03 `record.js`
and matching; t04 `bench.js` views and graphs; t05 five languages, wiki, CHANGELOG. One final review (user policy).

## Sequencing

- m17 branches off `dev` after m18 lands (both edit `pages/lang/*`, `labels.js` and `exif.js`; m18's t04 fixes the
  `exif.js` space split). A magnitude is shown only for `SKYMETH = oafe-sky 1`, with the luminance convention m18's
  design pins.
- If anything is kept, the 2026-12-19 "never uploaded or stored" decision line in `CLAUDE.md` changes with it.

## Left to the builder

- The star finder's threshold and grid size, the graph layout, the slider ranges' upper ends.
