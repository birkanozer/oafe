# m16-pages-compare: design

Status: draft for the user's approval (2026-12-19). Phase 1 of `feature-workflow`; the plan follows in `plan.md`.

## Intent

The maintainer wants a shared image database: stacks and frames from many rigs, each with its setup (latitude, camera,
telescope, eyepiece, Barlow, temperature, sky brightness), so users can benchmark their rig against similar ones, know
what to expect before a night, and so better default settings can be derived later. Contributions come by e-mail or
GitHub PR for now, into a **separate public image repo** (decided 2026-12-19).

That is three milestones (user, 2026-12-19: split approved, run in parallel with several subagents):

- **m16 (this design): the viewer.** A GitHub Pages page where anyone drops their own FITS and stack JPEG files and
  compares them in the browser. Nothing is uploaded or kept: the files live only in that browser session. It is also
  the viewer the database gallery will use later.
- **m18 (planned, extended):** the Link measures sky brightness on the device (zero point from plate-solved Tycho stars,
  background to mag/arcsec²) and writes it to FITS **and EXIF**; also new (user 2026-12-19): the telescope's own focal
  length, the eyepiece and the Barlow as separate FITS and EXIF values, not only the effective focal length.
- **m26-image-db (new, after m16 and m18):** the image repo, its contribution guidelines (the required values, decided
  by the user later), the intake validator (rejects a file missing a required value or carrying exact coordinates), the
  page's contribution export (location rounded or stripped before anything leaves the browser), and the gallery with
  matching by rig.

## Goals (m16)

1. Open several local files at once (file picker, drag and drop; a folder picker where the browser has one): Link FITS
   frames (BITPIX 16 + BZERO), stacks and master darks (BITPIX -32), any FITS with BITPIX 8/16/32/-32/-64 and
   BZERO/BSCALE, and the Link's stack JPEGs.
2. Show each image debayered (Bayer order from `BAYERPAT`, a per-image switch to override it or show the raw mosaic)
   with an automatic stretch from the image's own statistics (black, midtone, white), adjustable.
3. Compare: side by side (grid), blink (a chosen pair or all), one shared zoom and pan (the same crop on every image),
   a header table with one column per image (differing values marked), pixel stats under the cursor or finger.
4. Group and label the images from their FITS cards and the JPEG's EXIF: target, exposure, gain, frame count, optics,
   Link version, stack settings.
5. Works on a phone (Safari, Chrome, Firefox): a 4.9 MB float stack loads and stays responsive.
6. Five languages, a wiki page, links from the Pages site and the wiki.

## Non-goals

- No upload, no server, no storage of images (no IndexedDB, no cache of user files). Only view settings may go to
  `localStorage`.
- No database, gallery, contribution export or validator (m26). No measurements across rigs, star finder, FWHM, graphs
  (m17). No sky brightness (m18).
- No viewer on the Link's phone page (approach B, rejected: it would put the work into the Link's bundle and flash).
- No re-stacking, calibration or editing of images; no saving of the shown image (a screenshot is the user's).

## Anti-goals

- A location shown or kept that the user did not choose to share: `SITELAT`, `SITELONG` and EXIF GPS are never shown in
  the header table or labels, and nothing is sent anywhere.
- A page that freezes or crashes a phone: heavy work goes to a Worker, and input is capped.
- A comparison that misleads by stretching each image differently without saying so (see "linked stretch").

## Constraints

- Pages is static HTTPS on GitHub Pages; the Link is plain HTTP, so the page cannot fetch from the Link (mixed content).
  Users download files from the Link first.
- Pages conventions: `pages/<name>.html` + `<name>.js`, `pages.css`, `text.js` (language from `?lang=`, then
  `localStorage` `oafe-pages-lang`, then the browser), `pages/lang/{en,tr,de,fr,es}.js` checked by
  `tools/check_app_text.py` (en is the reference, every key in all five), `sw.js` (network first; add the new files to
  `FILES`, not to `HOP`), deployed by `.github/workflows/pages.yml` on a push to `dev` that changes `pages/**`.
- Plain ES modules, no build step, no dependency, no framework (as `calc.js`, `reach.js`).
- Browsers: current Safari (iOS 16.4 or later: Worker `OffscreenCanvas`), Chrome, Firefox. Older ones get a "not
  supported" message, no fallback path.
- Licence GPL-3.0-or-later; no third-party code unless GPL-compatible and recorded in `THIRD_PARTY_NOTICES.md`.
- No personal details in tracked files (`leak_scan`); test fixtures are synthetic.
- The repo's FITS writer is `firmware/link/src/core/Fits.cpp`, its EXIF writer `core/Exif.cpp`: the page reads what
  they write. Keys today: `EXPTIME`, `GAIN`, `IMAGETYP`, `STACKCNT`, `DATE-OBS`, `OBJECT`, `OBJCTRA`/`OBJCTDEC`,
  `BAYERPAT` + `ROWORDER`, `XBINNING`/`YBINNING`, `OAFEMODE`, `OAFETEMP` (`notemp` or a 5 C step), `OAFEBIAS`,
  `OAFEVTS`, `OAFEDIE`, `OAFEK`, `CCD-TEMP` (frames), `TELESCOP`, `APTDIA`, `FOCALLEN` (effective), `XPIXSZ`/`YPIXSZ`,
  `PIXSCALE`, `INSTRUME`, `SWCREATE` (`OAFE Link <version>`), `HISTORY` (stack steps), `SITELAT`/`SITELONG`. The EXIF
  UserComment carries `KEY=value` pairs of the same names. m18's new keys must show without a page change (the table
  shows every card).
- Bayer: binned session frames, stacks and masters are GRBG; full-resolution RAW is BGGR. Old binned files said BGGR;
  the Link rewrites them to GRBG at every card mount (`hw/BayerFix`), so only copies taken off the card before that
  still say BGGR: the per-image switch covers them.

## Approaches (chosen: A)

- **A. A Pages-only page** (chosen by the user 2026-12-19): `pages/compare.html` + `compare.js`, a dependency-free
  `pages/fits.js` (reader, based on `app/images.js drawFits`, extended) and a Worker for debayer, statistics and
  stretch. Smallest; touches nothing the Link builds; does not collide with m18. The Link page keeps its own preview.
- B. One shared module for the Pages page and the Link's phone page: no download in the field, but every module goes
  into the Link's flash bundle and the work runs into m18's files; about a day more. Rejected.
- C. Port the lab viewer (`lab/OAFE-test-2026-12-0{7,8}/viewer`): it needs a Python build step on a PC, the opposite of
  "drop files in the browser". Rejected; its blink/flip/swap ideas carry over.

## Design

### Files

- `pages/fits.js` (pure, no DOM; runs in a page, a Worker and node): `parseFits(arrayBuffer)` -> `{ cards, image }`;
  `cards` is an ordered list of `{ key, value, comment }` (strings, numbers, booleans; `HISTORY`/`COMMENT` kept as text);
  `image` is `{ w, h, data: Float32Array }` with BZERO/BSCALE applied, NaN kept as NaN. Primary HDU only, 2-D only
  (NAXIS 2; NAXIS 3 with NAXIS3 = 3 read as an RGB cube is left to the builder). Errors are thrown with a reason the
  page can translate (`notfits`, `bitpix`, `naxis`, `short`, `toobig`).
- `pages/exif.js` (pure): `parseJpegExif(arrayBuffer)` -> the IFD0 / Exif fields the Link writes (Make, Model,
  ImageDescription, Software, DateTimeOriginal, ExposureTime, ISO, FocalLength, UserComment split into `KEY=value`);
  GPS IFD skipped, never returned.
- `pages/imgcore.js` (pure, shared by the Worker and the tests): debayer (bilinear, the four orders), statistics
  (median and MAD on a sample of at least 100 000 pixels, per channel), the auto stretch, the pixel probe.
- `pages/compare.worker.js`: holds each image's data, answers render requests (an RGBA `ImageData` at the requested
  view scale and crop, transferred) and probe requests.
- `pages/compare.html`, `pages/compare.js`: the page; `pages.css` gets its styles; `sw.js` lists the new files.

### Loading

- Inputs: `<input type=file multiple accept=".fits,.fit,.fts,.jpg,.jpeg">`, drag and drop on the page, and a folder
  button only where `webkitdirectory` is supported (hidden on iOS). A folder adds its FITS and JPEG files, skipping the
  rest.
- At most **8 images** open at once, at most **24 megapixel-equivalents in total** and **6 megapixels per image** on a touch
  device (`pointer: coarse`), 48 / 24 on others. The caps count prepared bytes in units of 8 B per pixel: a mono FITS
  counts 1 per pixel, a colour (Bayer or RGB) FITS 2, so 8 binned 1280x948 Link mosaics (1.2 MP each, 19 equivalents)
  fit on a phone (~192 MB of Float32 data plus RGBA crops). Beyond that the
  page says why and opens nothing more. Each file is read with `file.arrayBuffer()`, parsed in the Worker (so a big
  file never blocks the page), and the original buffer is dropped once parsed.
- JPEG: decoded with `createImageBitmap`, drawn to an OffscreenCanvas in the Worker, kept as 8-bit RGB; its EXIF gives
  the labels. A stack JPEG is already stretched, not linear data: it is shown **as stored** (no stretch sliders, never
  in the linked stretch, never the reference; its panel says "as stored"); in blink and the grid it sits beside the
  FITS as it is. Its probe gives the 0-255 display values and the ring's background and noise labelled "display
  values", not ADU.
- `addImage(name, arrayBuffer)` is the one entry point the file inputs call, so m26's gallery can feed fetched files
  the same way.

### Units and orientation

- **One unit for the Link's files: 8-bit sensor ADU (0-255).** A Link FITS (`SWCREATE` starts `OAFE Link`): a BITPIX 16
  frame is `DATAMAX 65280` = 8-bit ADU << 8, so value / 256; a BITPIX -32 stack or master is mean ADU / 255 (0..1,
  Siril's convention), so value x 255. The probe and the stretch sliders show ADU. A foreign FITS keeps its own values
  (unit "data"); the linked stretch then links only images of the same unit class (Link ADU, or one foreign file's
  BITPIX class) and says which panels are stretched separately.
- **Orientation**: `ROWORDER TOP-DOWN` (the Link) is drawn as stored; no `ROWORDER` or `BOTTOM-UP` is the FITS standard
  (row 0 at the bottom), drawn flipped, and the Bayer pattern is read in the file's own row order before the flip. A
  per-image Flip control overrides it.

### Display

- Debayer: from `BAYERPAT` (`ROWORDER TOP-DOWN` as written; `BOTTOM-UP` flips the pattern rows), bilinear, to RGB.
  A per-image control: Auto (the card), RGGB, BGGR, GRBG, GBRG, Mono (the raw mosaic, for darks and hot pixels). An image
  without `BAYERPAT` defaults to Mono.
- Auto stretch (STF style): per channel, `c0 = median - 2.8 x 1.4826 x MAD` (clipped at the minimum), the midtone so
  that the median lands at 0.25 after the midtone transfer function, white at the maximum below the 99.99th percentile;
  channels linked by default (one set of values from the luminance) so the colour balance is the data's. Three sliders
  per image (black, midtone, white) adjust it; Reset returns to Auto.
- **Linked stretch** (a page switch, default on when two or more images are open): every image uses the same black,
  midtone and white in data units, taken from the image the user marks as reference (the first by default), so a
  brighter background or more noise looks brighter or noisier, as it is. Off: each image gets its own auto stretch, and
  the page says "stretched separately" over the grid.
- Rendering: the Worker renders only the visible crop at the screen's resolution (devicePixelRatio considered), so pan
  and zoom stay smooth on a phone; full-resolution pixels at zoom 1:1 and beyond (nearest neighbour, no smoothing).

### Compare

- **Grid**: 1 to 8 panels, as many columns as fit (one column on a narrow phone in portrait, two in landscape). Each
  panel: the image, its label line, a menu (Bayer, stretch sliders, Reference, Remove).
- **Shared view**: one zoom and one centre in image coordinates for all panels (pinch and wheel to zoom, drag to pan, a
  double tap to fit). Images of different sizes share the centre in relative coordinates (ruling: the same fraction of
  the width and height), and the label says the size.
- **Blink**: pick two or more panels (default: all), one large view cycles through them at 0.5 / 1 / 2 s, or steps by tap
  or the arrow keys; the label of the shown image stays on top.
- **Header table**: one row per key, one column per image (JPEG: its EXIF fields and UserComment keys), rows whose values
  differ marked; `SITELAT`, `SITELONG` and every GPS field left out, with one line saying the location is never shown.
  Copy as text (the table, TSV) for a bug report. Pointing (`OBJCTRA`/`OBJCTDEC`) and time (`DATE-OBS`) are shown: they
  say where the sky was, not where the user was.
- **Pixel probe**: a tap (phone) or hover (mouse) on any panel shows, for that position in every image: the value (per
  channel in colour, the raw value in Mono; data units: ADU, or 0-255 for a JPEG), the local background (median of a
  ring 8 to 16 px from the point, in the image's own pixels) and the local noise (1.4826 x MAD of the same ring).
  A crosshair marks the same spot on every panel.

### Labels and grouping

- Label line per image: target (`OBJECT`, or "no target"), exposure x gain, frames (`STACKCNT`, "1 frame", or "dark
  master" for `IMAGETYP DARK` with `STACKCNT`), effective focal length, temperature step (`OAFETEMP`), Link version from
  `SWCREATE`, and the file name. m18's new optics and sky keys join the line when present (builder: one place lists the
  label keys).
- Grouping: a sort control (target, then exposure x gain, then time; or by file order) and a group header when target
  or exposure x gain changes. No filtering in m16.

### Privacy

- Nothing leaves the browser: no fetch of user data, no analytics, `referrer no-referrer` as the other pages. The service
  worker never caches user files (they are never fetched).
- Location keys and GPS are read only to be skipped; they never appear on screen.

### Text, help and links

- `pages/lang/*.js`: every new key in all five languages (`check_app_text.py` checks them).
- Header links: compare <-> calc <-> explain (each page's header gets the third link).
- Wiki: a new page `docs/wiki/Compare-Images.md` (how to get the files off the Link, what each control does, the
  privacy line), linked from `Images-and-Sessions.md` and the wiki sidebar/home index where the Pages pages are listed.
- No change to the Link's phone page in m16.

### Tests

- `tools/tests/test_pages_fits.py` (node, like `test_pages_reach.py`): synthetic FITS made by the test itself (BITPIX 8,
  16 + BZERO, 32, -32, -64, BSCALE, a header longer than one block, HISTORY cards, a truncated file, NAXIS 3) parsed by
  `fits.js`; a synthetic JPEG with an APP1 block shaped as `core/Exif` writes it (GPS IFD included, must not be returned);
  `imgcore.js`: debayer of a known 4x4 mosaic in each order, median/MAD and the stretch on known arrays, the probe's ring.
- A browser check of the page with `tools/wiki_shots/` style screenshots for the wiki (the builder picks the files from
  synthetic data; no real sky images exist yet).

## Rulings (the main loop's calls, for the user to check)

1. 8 images; 24 MP-equivalent in total (mosaics count x2) and 6 MP per image on a phone, 48 / 24 elsewhere; Float32 kept.
2. Linked stretch on by default; reference = the first image.
3. Images of different sizes share the view by relative position.
4. No filtering, no saved sessions, no link from the Link's phone page in m16.
5. Mono view for images without `BAYERPAT`; Bayer switch per image.
6. Link files normalised to 8-bit ADU; foreign FITS linked only within their own class.
7. Stack JPEGs shown as stored, outside the linked stretch; their probe says "display values".
8. FITS-standard orientation for files without `ROWORDER`, plus a Flip control.
9. Browser floor iOS 16.4 / current Chrome and Firefox, no fallback path.
10. Pointing and time are shown (only the site location is hidden).
11. Release: m16 is Pages-only, so a push to `dev` deploys it publicly (as every Pages change); it is listed in the next
   beta's CHANGELOG and tagged with it (release-per-milestone).

## Left to the builder

- Layout details and CSS within `pages.css`'s look; control icons or words.
- NAXIS 3 RGB cubes (read or refuse with `naxis`).
- The exact sample size and percentile method of the statistics, within the tests' tolerances.
- How the Worker caches rendered crops.
