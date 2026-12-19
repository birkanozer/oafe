# m16 pages compare: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a GitHub Pages page that opens local FITS and stack JPEG files and compares them in the browser, nothing uploaded.

**Architecture:** three pure ES modules (`fits.js`, `exif.js`, `imgcore.js`) that run in a page, a Worker and node; one
Worker (`compare.worker.js`) that holds the image data and renders crops; the page (`compare.html` + `compare.js`) for
input, grid, shared view, blink, header table and probe. No build step, no dependency.

**Tech Stack:** plain ES modules, Web Worker + OffscreenCanvas, canvas 2D; tests in Python `unittest` driving node, as
`tools/tests/test_pages_reach.py`.

**Spec:** `plans/m16-pages-compare/design.md` (approved by the user 2026-12-19, rulings 1-11).

Branch `feature/m16-pages-compare` off `dev`, in the worktree `.claude/worktrees/m16-pages-compare` (m18 runs beside it in
its own worktree; m16 touches only `pages/`, `tools/tests/`, `docs/wiki/`, `CHANGELOG.md`, `BACKLOG.md`). One commit per
task.

- Sizes: S ≈ 1-2 h, M ≈ half a day, L ≈ a day of agent work. Estimate: about 1.5 days.
- Order: t01 ∥ t02 → t03 → t04 → t05. t01 and t02 are independent pure modules and run in parallel.
- Single owners: `pages/lang/en.js` gets new keys in t03 and t04 (English only); t05 alone writes the other four
  languages, `sw.js`, the other pages' headers and the wiki.

## Global Constraints

- Plain ES modules, no build step, no dependency, no framework; GPL-3.0-or-later, no third-party code.
- Nothing leaves the browser: no fetch of user data, no storage of images (no IndexedDB, no Cache API for user files);
  only view settings may go to `localStorage` (keys prefixed `oafe-cmp-`).
- `SITELAT`, `SITELONG` and every EXIF GPS field are never shown, never returned by `exif.js`, never in Copy as text.
- Browsers: iOS 16.4+ Safari, current Chrome and Firefox; older: one "not supported" message (no fallback path).
- Caps: 8 images; on `matchMedia("(pointer: coarse)")` 24 MP total (prepared bytes, colour x2) and 6 MP per image, else 48 MP / 24 MP.
- Link files (`SWCREATE` starting `OAFE Link`) in 8-bit ADU: BITPIX 16 value / 256; BITPIX -32 value x 255.
- Text: every visible string is a key in `pages/lang/en.js` (and, by t05, all five files); `tools/check_app_text.py` passes.
- Test fixtures are synthetic (made by the tests); no real images, no personal data (`leak_scan`).
- Code style: as `pages/calc.js` / `pages/reach.js` (2-space indent, double quotes, `// why` comments only).

## Review Focus

1. A FITS whose header spans several 2880-byte blocks, or a truncated file: parse fails with `short`, the page names the
   file and opens the rest (t01 test `test_multi_block_header`, `test_truncated`; t03 test `test_bad_file_named`).
2. NaN or Inf pixels in a float stack (the Link writes none, other software does): statistics and stretch skip them, the
   probe shows "-" (t02 test `test_nan_pixels`).
3. A constant image (a bias-like frame, MAD = 0): the stretch must not divide by zero; it shows mid-grey (t02 test
   `test_flat_image`).
4. A ninth file, or one over the per-image cap, dropped onto a full grid: refused with the reason, nothing else changes
   (t03 test `test_caps`).
5. A JPEG with a GPS IFD and a FITS with `SITELAT`/`SITELONG`: nothing location-like in the table, labels or Copy as
   text (t01 test `test_gps_not_returned`; t04 test `test_table_hides_site`).

---

### t01 `pages/fits.js` and `pages/exif.js`: readers (S-M)

**Files:**
- Create: `pages/fits.js`, `pages/exif.js`
- Test: `tools/tests/test_pages_fits.py` (creates synthetic files in a temp dir, runs node on a small `.mjs` driver it
  writes there, compares JSON)

**Interfaces:**
- Produces:
  - `parseFits(buf: ArrayBuffer) -> { cards: Array<{key: string, value: string|number|boolean|null, comment: string}>,
    image: { w: number, h: number, data: Float32Array } }` (BZERO/BSCALE applied; NaN kept; primary HDU; NAXIS 2, or
    NAXIS 3 with NAXIS3 = 3 read as `{ w, h, data, planes: 3 }` with the planes one after another, else `naxis`).
    `HISTORY`/`COMMENT`/blank-key cards keep their text in `value`.
  - `card(cards, key) -> value | undefined` (first match).
  - Errors: `throw new FitsError(code)` with `code` in `notfits | bitpix | naxis | short | toobig`; `FitsError` exported.
    `toobig` when w x h > a `maxPixels` option (`parseFits(buf, { maxPixels })`).
  - `parseJpegExif(buf: ArrayBuffer) -> { fields: Array<{key: string, value: string|number}> }`: IFD0 Make, Model,
    ImageDescription, Software, DateTime; Exif IFD ExposureTime, ISOSpeedRatings, DateTimeOriginal, FocalLength,
    PixelXDimension, PixelYDimension; UserComment (ASCII prefix) split on spaces into `KEY=value` pairs, each its own
    field. GPS IFD pointer ignored; any `SITELAT`/`SITELONG` pair in UserComment dropped. No APP1: `{ fields: [] }`.
    Both byte orders (`II`, `MM`).

- [ ] **Step 1: tests** in `test_pages_fits.py` (skip the class when `node` is missing, as `test_pages_reach.py`):
  - `test_bitpix_values`: 4x3 images for BITPIX 8, 16 (BZERO 32768), 32, -32, -64 with BSCALE 2 on one; values equal.
  - `test_link_frame_cards`: a header as `core/Fits.cpp` writes a frame (`SWCREATE = 'OAFE Link 0.22.0-beta.7'`,
    `BAYERPAT = 'GRBG'`, `ROWORDER = 'TOP-DOWN'`, `DATAMAX = 65280`, `HISTORY` lines): cards in order, strings unquoted
    and right-trimmed, `card(c, "EXPTIME") === 10`.
  - `test_multi_block_header`: 40 cards (two blocks) parse; `test_truncated`: data cut by one byte -> `short`.
  - `test_not_fits` (`notfits`), `test_bad_bitpix` (`bitpix`), `test_naxis1` (`naxis`), `test_toobig` (`maxPixels` 10).
  - `test_nan_kept`: a -32 image with NaN stays NaN.
  - `test_exif_link_shape`: a JPEG made by the test with an APP1 shaped as `core/Exif.cpp` writes it, little and big
    endian; UserComment `IMAGETYP=LIGHT EXPTIME=10 GAIN=4 STACKCNT=20 BAYERPAT=GRBG` -> those five fields.
  - `test_gps_not_returned`: the same JPEG with a GPS IFD and `SITELAT=41.0` in UserComment: no field key starts with
    `GPS`, no `SITELAT`/`SITELONG`.
- [ ] **Step 2:** run `python -m unittest tools.tests.test_pages_fits -v` from the repo root: fails (no module).
- [ ] **Step 3:** implement both modules (start from `app/images.js drawFits`' card loop; values: quoted -> string,
  `T`/`F` -> boolean, else number, else raw text).
- [ ] **Step 4:** run the test: PASS.
- [ ] **Step 5:** commit `feat(pages): FITS and JPEG EXIF readers for the compare page`.

### t02 `pages/imgcore.js`: units, orientation, debayer, statistics, stretch, probe (M)

**Files:**
- Create: `pages/imgcore.js`
- Test: `tools/tests/test_pages_imgcore.py` (node, as t01)

**Interfaces:**
- Consumes: the `{ cards, image }` shape of t01 (only as plain data; no import of `fits.js` needed).
- Produces:
  - `unitOf(cards) -> { unit: "adu" | "data", scale: number, cls: string }`: `OAFE Link` + BITPIX 16 -> `adu`, 1/256;
    `OAFE Link` + BITPIX -32 -> `adu`, 255; else `data`, 1, `cls` = `"bitpix" + BITPIX`. (`cls` is `"adu"` for Link files;
    linked stretch links equal `cls` only.)
  - `bottomUp(cards) -> boolean`: true unless `ROWORDER` is `TOP-DOWN`.
  - `prepare(image, cards, { bayer: "auto"|"RGGB"|"BGGR"|"GRBG"|"GBRG"|"mono", flip: boolean|undefined })
    -> { w, h, ch: 1|3, data: Float32Array (planar: ch planes of w*h, unit-scaled, row 0 = top) }`: applies the unit
    scale, reads the Bayer pattern in the file's own row order, debayers bilinear, then flips for display when
    `flip ?? bottomUp(cards)`. No `BAYERPAT` and `bayer: "auto"` -> mono. NAXIS 3 planes -> `ch: 3` as is.
  - `stats(prep) -> { median: number[], mad: number[], min, max, p9999: number[] }` per channel and for luminance
    (`ch` entries + 1, luminance last; luminance = mean of the channels), on a strided sample of at least 100 000
    finite pixels (all pixels when fewer).
  - `autoStretch(st, { linked: true }) -> { black, mid, white }` in data units: black = max(min, median - 2.8 x 1.4826 x
    MAD), white = p9999, mid = the midtone balance that maps the median to 0.25 (MTF); from luminance when linked.
    MAD = 0 or white <= black -> `{ black: median - 0.5, mid: 0.5, white: median + 0.5 }` (mid-grey).
  - `mtf(m, x) -> number` (the midtone transfer function), `toRGBA(prep, s, crop: {x, y, w, h}, scale: number)
    -> Uint8ClampedArray` (nearest neighbour at `scale` >= 1, box average below 1).
  - `probe(prep, x, y) -> { value: number[], bg: number, noise: number }`: value per channel (NaN -> null), bg = median
    and noise = 1.4826 x MAD of luminance on the ring 8 <= r <= 16 px (in-image pixels only).

- [ ] **Step 1: tests** in `test_pages_imgcore.py`:
  - `test_units`: Link frame 25600 -> 100 ADU; Link stack 0.4 -> 102 ADU; foreign BITPIX 16 unchanged, `cls bitpix16`.
  - `test_debayer_orders`: a 4x4 mosaic with R=10, G=20, B=30 laid out in each of the four orders -> every output pixel
    (10, 20, 30) after interior bilinear; edges within 1.
  - `test_rowsorder`: the same GRBG mosaic stored bottom-up without `ROWORDER` reads as GRBG from the file's row 0 and
    the output's top row is the file's last row.
  - `test_stats_and_stretch`: a 1000x1000 Gaussian (mean 100, sigma 5, seeded) -> median ≈ 100 ± 0.2, MAD x 1.4826 ≈ 5 ±
    0.2; `mtf(mid, (median - black)/(white - black)) ≈ 0.25 ± 0.01`.
  - `test_nan_pixels`: 10 % NaN -> stats equal the finite pixels' (± 0.5 %), `probe` on a NaN pixel -> `value [null]`.
  - `test_flat_image`: all 7 -> stretch is the mid-grey rule, `toRGBA` gives 127 or 128 everywhere.
  - `test_probe_ring`: background 50 with a bright 3x3 star at the probe point -> bg 50, noise 0, value = the star's.
- [ ] **Step 2:** run `python -m unittest tools.tests.test_pages_imgcore -v`: fails.
- [ ] **Step 3:** implement.
- [ ] **Step 4:** run: PASS.
- [ ] **Step 5:** commit `feat(pages): compare page image core (units, debayer, stretch, probe)`.

### t03 Worker and page: load, caps, grid, shared view, per-image controls, linked stretch (L)

**Files:**
- Create: `pages/compare.worker.js` (module worker), `pages/compare.html`, `pages/compare.js`
- Modify: `pages/pages.css` (compare styles), `pages/lang/en.js` (new keys, English only)
- Test: `tools/tests/test_pages_compare.py` (node: drives `compare.worker.js`'s message handler through an exported
  `handle(msg)` with a fake `postMessage`; the DOM part is checked in the browser in t05)

**Interfaces:**
- Consumes: t01 `parseFits`, `card`, `FitsError`, `parseJpegExif`; t02 everything.
- Produces (Worker protocol, messages are `{ id, op, ... }`, replies `{ id, ok, ... }` or `{ id, ok: false, error }`):
  - `add { name, buf, maxPixels }` -> `{ img: number, kind: "fits"|"jpeg", w, h, ch, cards|fields, unit, cls, stats,
    auto }` (buf transferred, dropped after parse; JPEG via `createImageBitmap` + OffscreenCanvas, `kind "jpeg"`, no
    stretch).
  - `set { img, bayer?, flip? }` -> new `{ w, h, ch, stats, auto }`.
  - `render { img, crop, outW, outH, stretch }` -> `{ rgba: ImageData }` (transferred); JPEG ignores `stretch`.
  - `probe { x, y }` (relative 0..1 position) -> `{ per: [{ img, value, bg, noise, unit }] }` for every image.
  - `drop { img }`.
  - `addImage(name, buf)` in `compare.js` is the only entry point the inputs call (m26 reuses it).
- Page behaviour (design "Loading", "Display", "Compare" grid and shared view): file input, drag and drop, folder
  button only when `"webkitdirectory" in HTMLInputElement.prototype` and not iOS; caps per Global Constraints, the refusal
  says the file and the reason; a per-file error names the file and opens the rest; grid 1-8 panels (CSS grid, one column
  under 600 px portrait); shared zoom/centre in relative coordinates (wheel, pinch, drag, double tap = fit); panel menu
  with Bayer (Auto/RGGB/BGGR/GRBG/GBRG/Mono), Flip, black/mid/white sliders + Reset (FITS only), Reference, Remove;
  linked stretch switch (default on with 2+ FITS; links equal `cls` only, a "stretched separately" note names the
  others); JPEG panels say "as stored"; renders only the visible crop at `devicePixelRatio`; the support check
  (`OffscreenCanvas` in Worker scope, module workers) shows the not-supported message.

- [ ] **Step 1: tests** in `test_pages_compare.py`: `test_add_fits` (a synthetic Link stack: `unit adu`, `auto` set),
  `test_add_two_link_linked_cls` (frame and stack both `cls adu`), `test_caps` (`maxPixels` refusal: `toobig`, the
  worker keeps no image), `test_bad_file_named` (a truncated file -> `ok: false, error "short"`, a good file after it
  still loads), `test_render_size` (`outW x outH x 4` bytes), `test_probe_all` (two images -> two entries).
- [ ] **Step 2:** run: fails.
- [ ] **Step 3:** implement the Worker, then the page.
- [ ] **Step 4:** run the test: PASS; `python tools/check_app_text.py` reports only the four other languages' missing
  keys (t05 fills them).
- [ ] **Step 5:** commit `feat(pages): compare page: load, grid, shared view, stretch controls`.

### t04 Blink, header table, probe UI, labels and grouping (M)

**Files:**
- Modify: `pages/compare.js`, `pages/compare.html`, `pages/pages.css`, `pages/lang/en.js`
- Create: `pages/labels.js` (pure: label and table rules, testable in node)
- Test: `tools/tests/test_pages_compare.py` (add cases)

**Interfaces:**
- Consumes: t03's Worker protocol and `addImage`.
- Produces: `labelOf(meta) -> { parts: Array<{key, text}>, group: string }` and `tableOf(metas) -> Array<{ key,
  values: string[], differs: boolean }>`, both in `pages/labels.js`; `LABEL_KEYS` (one list: `OBJECT`, `EXPTIME`,
  `GAIN`, `STACKCNT`, `IMAGETYP`, `FOCALLEN`, `OAFETEMP`, `SWCREATE`, then m18's keys when present); `HIDDEN_KEYS`
  (`SITELAT`, `SITELONG`, and any key starting `GPS`).
- Behaviour (design "Compare" blink, header table, probe; "Labels and grouping"): blink of the picked panels (default
  all) in one large view at 0.5/1/2 s or tap/arrow-key steps, label on top; header table one column per image, differing
  rows marked, one line saying the location is never shown, Copy as text (TSV); probe on tap/hover: crosshair on every
  panel, value per channel, bg, noise, unit (`ADU`, `data`, or "display values" for JPEG), "-" for null; sort control
  (target, exposure x gain, time | file order) with a group header when target or exposure x gain changes; labels
  `IMAGETYP DARK` + `STACKCNT` -> "dark master".

- [ ] **Step 1: tests**: `test_label_link_stack` (target, `10 s x4`, `20 frames`, focal length, temperature step,
  version from `SWCREATE`), `test_label_dark_master`, `test_table_differs`, `test_table_hides_site` (FITS
  `SITELAT`/`SITELONG` and a JPEG field `GPSLatitude` absent from `tableOf` and from the TSV), `test_group_order`.
- [ ] **Step 2:** run: fails. **Step 3:** implement. **Step 4:** run: PASS.
- [ ] **Step 5:** commit `feat(pages): compare page: blink, header table, probe, labels`.

### t05 Five languages, links, service worker, wiki, CHANGELOG (M)

**Files:**
- Modify: `pages/lang/{tr,de,fr,es}.js` (every new key), `pages/sw.js` (`FILES` += `compare.html`, `compare.js`,
  `compare.worker.js`, `fits.js`, `exif.js`, `imgcore.js`, `labels.js`; not `HOP`; `CACHE` unchanged),
  `pages/calc.html`, `pages/explain.html` (header link to compare; compare links to both), `CHANGELOG.md`
  (`[Unreleased]` Added), `docs/wiki/Images-and-Sessions.md` (link), the wiki index/sidebar where the Pages pages are
  listed
- Create: `docs/wiki/Compare-Images.md` (getting the files off the Link, each control, the privacy line, the browser
  floor), screenshots under `docs/wiki/images/` from synthetic files (a small script in `tools/wiki_shots/` beside the
  existing ones; it serves `pages/` locally)

- [ ] **Step 1:** translations (natural, as the existing `pages/lang/*.js` voice); `python tools/check_app_text.py`: pass.
- [ ] **Step 2:** browser check on a local server (`python -m http.server` in `pages/`): load two synthetic FITS and a
  synthetic JPEG, grid, blink, zoom, probe, table, a ninth file refused, a phone-size viewport (390x844) with
  `pointer: coarse`; console free of errors. Screenshots for the wiki from this run.
- [ ] **Step 3:** `python tools/check_images.py` and `python tools/leak_scan.py --repo --root .`: pass.
- [ ] **Step 4:** commit `docs(pages): compare page languages, links, wiki`.

## After t05

Final whole-branch review (opus/high), the gate, the docs pass, squash to `dev`, push (Pages deploys), BACKLOG and
CHANGELOG per the workflow; the beta tag goes with the next release (ruling 11).
