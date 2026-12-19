# m17 pages measure: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** the compare page measures each image (stars, FWHM, background, noise, limit at SNR 5) and benchmarks it
against matching images (the user's own and the repository's) in three views, with storage the user controls.

**Architecture:** three new pure ES modules (`measure.js`, `record.js`, `bench.js` graphs as SVG strings) that run in a
page, the Worker and node; `store.js` wraps IndexedDB; the Worker gets a `measure` call; `compare.html`/`compare.js` get
the Measures and Benchmark views, the rig form, the keep switch, the stored-data dialog and panel. No build step, no
dependency.

**Tech Stack:** plain ES modules, the m16 Worker, IndexedDB, inline SVG; tests in Python `unittest` driving node, as
`tools/tests/test_pages_imgcore.py`.

**Spec:** `plans/archive/m17-pages-measure/design.md` (approved by the user 2026-12-19, rulings 1-10).

Branch `feature/m17-pages-measure` off `dev` **after m18 lands** (both touch `pages/lang/*`, `labels.js`, `exif.js`), in a
worktree `.claude/worktrees/m17-pages-measure`. One commit per task. One final review after t05 (user policy
2026-12-19), then one fix round.

- Sizes: S ≈ 1-2 h, M ≈ half a day, L ≈ a day of agent work. Estimate: about 2-2.5 days of work, ~1.5 days elapsed.
- Order: t01 ∥ t02 → t03 → t04 → t05.
- Single owners: `pages/lang/en.js` gets new keys in t02, t03 and t04 (English only, each its own block); t05 alone
  writes the other four languages, `sw.js`, the wiki, CHANGELOG and the CLAUDE.md decision line.

## Global Constraints

- Plain ES modules, no build step, no dependency, no framework; GPL-3.0-or-later, no third-party code.
- Nothing is sent anywhere: the only network reads are the page's own files and `pages/bench/index.json`.
- IndexedDB is written only while the keep switch is on; files are stored unchanged (FITS and JPEG); database
  `oafe-cmp`, stores `files` and `records`. View settings may go to `localStorage` (`oafe-cmp-` prefix).
- No site value is ever shown, copied or put in a record: `labels.js HIDDEN_KEYS` and its regex apply to every new view.
  A record keeps the altitude only as a 10° band, the date without the time, no pointing.
- m16's caps, Worker and unit rules hold (frames ADU = 16-bit/256, stacks = float×255).
- Measures only on FITS (linear); a JPEG gets a record with header values and `meas: null`.
- A magnitude is shown only where the file has `SKYZP` and `SKYMETH = oafe-sky 1`; else ADU/s.
- Text keys in all five `pages/lang/*.js` (checked by the gate).
- Browsers as m16 (iOS 16.4+). IndexedDB refused (private mode): the switch says it cannot keep data and stays off.

## Review Focus

1. A Link stack with saturated bright stars and few faint ones (8-bit): `measure` skips saturated stars and still
   returns a limit, or `null` with a reason, never NaN in the UI. Test in t01.
2. A record built from a FITS that has `SITELAT`/`SITELONG`, GPS or foreign site keys: the record JSON contains none of
   them, nor any value equal to them. Test in t03.
3. Keep switch on, then the page reloaded with IndexedDB holding data: the dialog appears once, Delete empties both
   stores, Keep closes it; switch off writes nothing. Test in t02 (fake IndexedDB in node).
4. `index.json` missing, empty or malformed: the views work with the user's own images and say "no matching images
   yet". Test in t04.
5. Two images with equal rigs but one missing `SKYMAG`/`notemp`: they match with "?" shown; a `floor` sky matches only
   darker-or-equal skies. Test in t03.

---

### Task 1: `pages/measure.js` (L, opus/high)

**Files:** Create `pages/measure.js`, `tools/tests/test_pages_measure.py`. Modify `pages/compare.worker.js` (a
`measure` message).

**Interfaces:**
- Consumes: the Worker's prepared image (`imgcore.js` data, ADU float, CFA or mono) and the FITS cards.
- Produces: `measure(img, { bayer, scale, satLevel, zp }) -> { stars, fwhmPx, fwhmArcsec, undersampled, bg, noise,
  snr, limit: { adus, mag } | null, reason }`; Worker message `{ op: "measure", id }` -> `{ id, meas }`.

- [ ] Step 1: failing tests on synthetic images: N Gaussian stars of known FWHM and flux on a known background and
  Gaussian noise. Assert star count within ±1 of N above SNR 10; FWHM within 10 %; bg within 1 %; noise within 5 %;
  limit at SNR 5 within 0.3 mag of the injected flux-SNR line; saturated stars (peak at `satLevel`) excluded; an empty
  frame gives `limit: null, reason: "nostars"`.
- [ ] Step 2: parity test: the luminance (2x2 CFA cells summed) and aperture (3 x FWHM, curve-of-growth rule) of
  `firmware/link/src/core/Photometry` reproduce the fixed numbers in its native test vectors (copy the inputs and
  expected fluxes into the Python test; name the source test in a comment).
- [ ] Step 3: implement. Background and noise: clipped mean and MAD on a grid (cell size left to the builder). Star
  finder: local maxima above bg + k·noise (k left to the builder). FWHM: Gaussian fit on up to the 20 brightest
  unsaturated stars, median. Limit: fit log(SNR) against log(flux), extrapolate to SNR 5; mag = `zp - 2.5 log10(adus)`
  when `zp` given. Under 2 px FWHM sets `undersampled`.
- [ ] Step 4: Worker `measure` call; a 1.2 MP Link stack measured in under 2 s in desktop Chrome (log the time).
- [ ] Step 5: tests pass; commit `feat(pages): star measures for the compare page`.

### Task 2: `pages/store.js`, dialog and panel (M, sonnet/high)

**Files:** Create `pages/store.js`, `tools/tests/test_pages_store.py`. Modify `pages/compare.html`, `pages/compare.js`,
`pages/lang/en.js`, `pages/pages.css`.

**Interfaces:**
- Produces: `open() -> db | null` (null when refused); `putFile(db, name, blob)`, `putRecord(db, rec)`, `list(db) ->
  [{ id, name, kind, bytes, label }]`, `remove(db, id)`, `clear(db)`, `usage() -> { bytes, quota }`,
  `askPersist() -> bool`. Keep-switch state in `localStorage` `oafe-cmp-keep`.

- [ ] Step 1: failing tests with an in-memory IndexedDB stand-in (a small fake in the test file, no dependency): switch
  off writes nothing; put/list/remove/clear round trip; `open()` refused gives null.
- [ ] Step 2: implement `store.js`.
- [ ] Step 3: page: "Keep on this device" switch (on: `askPersist()`, then each opened file stored unchanged before it
  goes to the Worker; switching on after loading keeps the records and says the files must be opened again);
  on open with stored data, a dialog "N images kept on this device (this browser, this site, X MB). Keep / Delete";
  a Stored data panel listing items with delete-one and delete-all, and the place and size. m16's "nothing stored"
  text changes to say files stay in memory unless kept.
- [ ] Step 4: browser check (Playwright): keep on, load 2 files, reload: dialog shows 2; Delete empties; private-mode
  refusal path shows its message (simulate by `open()` returning null).
- [ ] Step 5: commit `feat(pages): keep compare images on this device, by choice`.

### Task 3: `pages/record.js` and matching (M, sonnet/high)

**Files:** Create `pages/record.js`, `pages/bench/index.json` (`[]`), `tools/tests/test_pages_record.py`. Modify
`pages/compare.js` (rig form), `pages/lang/en.js`.

**Interfaces:**
- Consumes: `measure()` result (t01), the FITS cards / EXIF values, `labels.js HIDDEN_KEYS`.
- Produces: `recordOf(cards, meas, typed) -> record` (format in the design, `meth: "oafe-measure 1"`);
  `match(a, b, view, tol) -> { ok, unknown: [keys] }` with `view` 1|2|3 and `tol = { sqm: 0.5, temp: 5, lat: 5, alt: 10 }`;
  `normLimit(rec) -> number | null` (view 3: limit per (light × aperture area), `reach.js optics().light`);
  `targetClass(name) -> "stars" | "dso" | "planet" | "moon"`.

- [ ] Step 1: failing tests: equal rigs match; one differing `EYEPFL` does not; sky 20.4 vs 20.8 matches at 0.5, not
  at 0.3; missing `SKYMAG` matches with `unknown: ["sqm"]`; `floor` 20.0 matches 20.5 but not 19.6; temps 4 and 9 match,
  4 and 12 do not; view 1 needs same exposure×gain, kind and frames within ×2; view 3 ignores the rig; a FITS with
  `SITELAT`, `SITELONG`, `GPS*` and `LAT-OBS` gives a record whose JSON contains none of the keys nor their values;
  `SKYALT 37` becomes band `30-40`; date kept, time dropped.
- [ ] Step 2: implement `record.js`; the latitude band comes only from a typed value (page memory, kept only with the
  keep switch) or a repository record.
- [ ] Step 3: rig form for files without the m18 cards, prefilled from `APTDIA`, `FOCALLEN`, `PIXSCALE` and
  `rig.js stored()`; typed keys listed in `typed`. Target class select per image, defaulted by `targetClass`.
- [ ] Step 4: commit `feat(pages): measurement records and matching rules`.

### Task 4: `pages/bench.js` views and graphs (M, sonnet/high)

**Files:** Create `pages/bench.js`, `tools/tests/test_pages_bench.py`. Modify `pages/compare.html`, `pages/compare.js`,
`pages/pages.css`, `pages/lang/en.js`.

**Interfaces:**
- Consumes: `recordOf`, `match`, `normLimit` (t03); `measure` via the Worker (t01); `store.js` records (t02).
- Produces: `measuresTable(recs) -> rows`; `view1(mine, pool, tol)`, `view2(mine, pool, tol)`, `view3(mine, pool,
  tol)` -> `{ count, own, svg, empty }`; `loadIndex(url) -> records` (missing, empty or malformed -> `[]`).

- [ ] Step 1: failing tests: `loadIndex` on 404, `[]`, `{bad`, and one valid record; view 1 with 2 matches draws points,
  with 3 a median and spread; view 2 plots limit against total exposure with the sqrt reference line; view 3 groups by
  rig; empty pool gives `empty: true` and the calculator link; the count text "12 match, 3 from this device".
- [ ] Step 2: implement (plain SVG strings, no library; layout left to the builder).
- [ ] Step 3: page: a view switch Images / Measures / Benchmark; Benchmark has 1 / 2 / 3 and the tolerance sliders;
  differing values in Measures marked as in m16's table.
- [ ] Step 4: browser check (Playwright) with 3 synthetic FITS of one rig and an `index.json` stub: all three views
  render, no console errors, no site value in the DOM.
- [ ] Step 5: commit `feat(pages): benchmark views`.

### Task 5: languages, wiki, docs (S, sonnet/high)

**Files:** Modify `pages/lang/{tr,de,fr,es}.js`, `pages/sw.js` (precache the new modules and `bench/index.json`),
`docs/wiki/Compare-Images.md` (Measures, Benchmark, Keep on this device), `tools/wiki_shots/compare_shots.py` (new
shots), `CHANGELOG.md` `[Unreleased]`, `CLAUDE.md` (the 2026-12-19 compare decision line: files stay in memory unless
the user keeps them on the device; site values still never shown or copied).

- [ ] Step 1: every new `en.js` key in the other four files (`tools/check_app_text.py` passes).
- [ ] Step 2: wiki page and shots re-rendered.
- [ ] Step 3: commit `docs(pages): benchmark views in five languages, wiki`.

## Notes from m18 as shipped (v0.22.0-beta.9)

- `EXPTIME` is one frame's exposure in stacks too: total exposure = `EXPTIME` x frame count.
- `SKYALT` (whole degrees) appears only in location mode `exact`; otherwise `SKYALTB` (10° band). Both go to the record's band.
- `SKYERR` reasons include `noscale` and `busy` besides those in the m18 design (`plans/archive/m18-sky-meter/design.md`).
- `SKYZP` unit: the sum of a 2x2 CFA cell's four pixels in 8-bit ADU, per one frame's exposure.
- The m16 `exif.js` already parses `KEY=value` with spaces; no fix pending.
