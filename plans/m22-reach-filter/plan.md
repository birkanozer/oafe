# m22 reach filter: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** the Point page shows what the active optics preset can reach from the site (Tonight / Next 5 nights, the
"Only what this optics can show" switch, Wide chart markers), each object with a ready-made session that the Camera
page starts with one tap after the ordinary GO.

**Architecture:** `objects.bin` v2 adds the minor axis and SurfBr (`core/Objects`, `make_objects.py`); the Link serves
the whole file at `GET /api/objects?raw=1` with an ETag; the phone parses it, runs a byte copy of `pages/reach.js` and a
new `app/reachplan.js` (loader, optics adapter, matrix, night scan, preset pick, plan, card fit); the Point page and
the session picker show the results. No model on the Link.

**Tech Stack:** ESP32-S3 Link firmware (C++17, GoogleTest host tests in `firmware/link/test/test_core`), Python tools
(`make_objects.py`, `tools/tests` unittest driving node), phone page `app/` (plain ES modules, five languages).

**Spec:** `plans/m22-reach-filter/design.md` (Rulings 1-14 and the User rulings of 2026-12-20, approved).

Branch `feature/m22-reach-filter` off `dev`, worktree `.claude/worktrees/m22-reach-filter`. One commit per task.

- Sizes: S ≈ 1 h, M ≈ 1.5-2 h, L ≈ 2-3 h of agent work. Elapsed: t01 ~0.2 h; t02 ∥ t03 ∥ t04 ~1.5 h; t05 ~1.5 h;
  t06 ~0.3 h; review and one fix round ~0.5 h. **About 4 h elapsed, plus ~1 h gate and release.** Bench (t07) about
  1 h with the user, plus one 3 h run before the stable release; t08 on the sky night.
- Order: t01 → (t02 ∥ t03 ∥ t04) → t05 → t06 → review → gate, squash to `dev`, beta tag and release.
  - t03 step 4 (`"ver"`) and t04 step 4 (the loader test) wait for t02's commit (merge it into their branch first).
- Single owners: `app/lang/tr.js` and `pages/lang/tr.js`: t01, then t05 only. `app/lang/*.js`: t05 only.
  `CHANGELOG.md`, `firmware/link/CLAUDE.md`, `docs/wiki/*`, BACKLOG: t06 only. `hw/Catalog.cpp`: t03 only.
- **Against m21/m27:** both touch `app/ses.js`, `app/lang/*`, the Camera page and Camera-and-Imaging; whichever lands
  second merges `dev` before its gate. `tools/tests/test_app_copies.py` is shared with m21: whoever lands first creates
  it, the other adds its line. m21's long test names "the four default presets" (`m21 design` goal 2): with the six
  presets it must name its own fixed four or take the six (m21's call).

## Global Constraints

- Read `CLAUDE.md` and `firmware/link/CLAUDE.md` first. No Drive change. No personal details in tracked files.
- New logic goes to `core/` first with a host test; `hw/`/`net/` only wire it.
- The phone treats `?raw=1` bytes as untrusted: every length, offset and count bounds-checked, version checked; a bad
  file gives "catalog unreadable", never a throw or a hang.
- No new move path: GO and its automatic Centre stay as they are; the plan only starts a session. STOP is untouched and
  the night scan yields (`await`) between nights.
- `app/reach.js` is a byte copy of `pages/reach.js` (gated). The model's constants stay in `reach.js` `K`/`CAMERAS`;
  the app's own in `PLAN` at the top of `app/reachplan.js`. Every result is labelled "estimate, ±1.5 mag".
- No Link session change: ready-made sessions are Custom bodies through `ses.js`'s dark box and `startSession`.
- Text keys in all five `app/lang/*.js` (`tools/check_app_text.py`); Turkish says "mag", never "kadir".
- The site never leaves the phone; the sky setting is per phone and origin (`oae-reach-sky`).
- Never flash; never modify `.venv`.

## Review Focus

1. A truncated, oversized or lying `objects.bin` (record byte < fixed part, count past the file end, version 3, a
   names field without NUL): the JS loader rejects it or the record, never reads past the buffer. Test in t04.
2. A v1 card: search works as today, the filter, the lists and the chart markers are off with the "Rebuild the object
   catalog" line; `checkHead` accepts v1 and v2, refuses others. Test in t02 (native) and t05 (page check).
3. No site, clock or home: Tonight / Next 5 nights disabled with the setupLock words; the switch still works. Test in t05.
4. Preset pick: equal noise picks the longest x2 pair; a lower `PLAN.noise[4]` makes x4 win; a list with no x2 pair
   uses its longest pair; an open cluster gets the shortest x2 pair x 10. Test in t04.
5. A plan larger than the card's free space is shortened to what fits, with the note; a plan over 3 h is capped with
   the SNR it reaches. Test in t04.
6. Wide chart at Dec +89: the Link shrinks the radius until the cone fits `kMaxTiles` and the reply's `"r"` says so;
   no `tiles` error reaches the page. Test in t03.
7. `?raw=1` with a matching If-None-Match gets 304 with no body; a catalog swap changes the ETag. Test in t03.

---

### t01 Turkish "mag" (S, sonnet/medium; first, minutes)

**Files:** `app/lang/tr.js`, `pages/lang/tr.js`. `docs/wiki` is English only (no "kadir"; checked 2026-12-20).

Hand edits, not a blind replace (Turkish suffixes go after an apostrophe; "mag" ends in a voiced consonant, so
`mag'a`, `mag'da`, `mag'daki`):

- `app/lang/tr.js`: `catInfo` "{1} kadirine kadar" -> "{1} mag'a kadar"; `help_catInfo` "hangi kadire kadar" -> "hangi
  mag'a kadar"; `help_ptChart` "(kadir 11'e kadar, en çok 300)" -> "(11 mag'a kadar, en çok 300)"; `chStar` "Yıldız,
  kadir {0}" -> "Yıldız, {0} mag"; `chMag` "kadir {0}" -> "{0} mag".
- `pages/lang/tr.js` (15 lines): "kadir/yay saniyesi²" -> "mag/yay saniyesi²" (`sky`, `thSky`, `exNoise`, `exFig3`,
  `cmpTolSqm`); "yay saniyesi kare başına kadir" -> "... mag" (`exSb`, `exSky`); "Aynı kadirdeki" -> "Aynı mag'daki";
  "kadir ile yüzey parlaklığı" -> "mag ile ..." (`exSbH`); "1,5 kadir" -> "1,5 mag" (`assume`, `exAssume`); "12 kadir
  ya da daha parlaksa", "2,5 kadir daha parlak" (`assumed`); "kadir olarak" -> "mag olarak" (`cmpMeasNote`,
  `cmpBenchNote2`, `cmpBenchNote3`); "(kadir)" -> "(mag)" (`cmpMLimitMag`).

- [ ] Edit; `grep -ci kadir app/lang/tr.js pages/lang/tr.js` gives 0 and 0; `python tools/check_app_text.py` passes.
- [ ] Commit `fix(app,pages): Turkish uses "mag" for magnitude`.

### t02 `objects.bin` v2, core and PC builder (S, sonnet/high; parallel with t03, t04)

**Files:** `firmware/link/src/core/Objects.hpp/.cpp`, `firmware/link/tools/make_objects.py`,
`firmware/link/test/test_core/objects_fixture.inc` (regenerated), `firmware/link/test/test_core/test_objects.cpp`.

**Produces (contract; t03 and t04 build on it):**
- Header unchanged ("OAFEOBJ1", 40 bytes), u32 version **2**. Record: u8 record bytes, u32 RA, i32 Dec, i16 mag, u16
  major axis, **u16 minor axis (0.1', 0 = none), i16 SurfBr (0.01 mag/arcsec², `kNoMag` = none)**, u8 type, u8 Messier,
  id NUL, names. Fixed part 15 -> **19** bytes (`kFixedBytes` v1 15, `kFixedBytesV2` 19, or one function of the version).
- `bool checkHead(const uint8_t *p, size_t n, uint64_t total, uint32_t &objects, uint32_t *version = nullptr)`:
  accepts 1 and 2, refuses others; existing callers unchanged.
- `kTypes` order unchanged (t04 copies it).

- [ ] Tests first: v2 pack/parse round trip with MinAx and SurfBr; empty SurfBr and MinAx (`kNoMag`, 0); `checkHead`
  on v1, v2 and 3 (refused); `Scan` on a v1 and a v2 stream of the same rows gives the same hits; the upload record
  walk accepts v2 records and refuses a record shorter than 19 bytes.
- [ ] Implement: `Scan` and the record walk take the fixed size from the version; `packRec`, `buildInMemory` write v2
  only; `make_objects.py` writes v2 (`MinAx`, `SurfBr` already read, now stored); `--fixture` gets MinAx/SurfBr
  values including an empty SurfBr; regenerate `objects_fixture.inc`. `kSource` unchanged. Header comment updated.
- [ ] Native `test_core` passes; commit `feat(link): objects.bin v2 with minor axis and surface brightness`.

### t03 Link serving: `?raw=1`, `"ver"`, Wide stars, six presets (M, sonnet/high; parallel with t02, t04)

**Files:** `firmware/link/src/net/Files.cpp/.hpp`, `firmware/link/src/hw/Catalog.cpp/.hpp`,
`firmware/link/src/core/Stars.hpp/.cpp`, `firmware/link/test/test_core/test_stars.cpp`,
`firmware/link/src/core/Catalog.hpp/.cpp` (status `ver`), `firmware/link/src/core/Darks.cpp`,
`firmware/link/test/test_core/test_darks.cpp`, `tools/wiki_shots/serve.py`, a `core/` helper + test for the `raw`
query parse if it is not a one-liner.

**Produces (contract; t04 and t05 consume):**
- `GET /api/objects?raw=1` -> 200 the whole `OAFE/CATALOG/objects.bin` (`application/octet-stream`), `ETag:
  "<objSha>"`, `Cache-Control: no-cache`; 304 on a matching If-None-Match (`core/HttpCache`); 404 `{"ok":false,
  "err":"nocatalog"}` with no file; the card refusals as the other routes. Sent by the `net/Files` worker as a
  download (same chunking). No new URI handler.
- `/api/catalog` `objects` gains `"ver":1|2` (0 when absent).
- `GET /api/stars?ra=&dec=&r=&wide=1`: `wide=1` skips the `coneCap` field cap; `kMaxRadius` 5 -> 10 deg. On a `tiles`
  result the radius shrinks (x0.7, at most 4 tries) until it fits; the reply's `"r"` is the radius used.
- `kDefaultText` = `"10x2,10x4,20x2,20x4,25x2,25x4"`.

- [ ] Step 1: `kDefaultText`, `test_darks.cpp:41`, `serve.py` (lines ~119 and ~757); Create dark frames' time estimate
  test still passes with six pairs.
- [ ] Step 2: Stars: `kMaxRadius` 10, `queryOk` caps at 10; `wide` parsed in `getStars` and passed to `queryStars`;
  the shrink loop in `queryStars`; host tests: radius cap at 10, the shrink at Dec +89 (a fixture cone over
  `kMaxTiles` shrinks and reports the smaller r). Update the `ponytail:` ceiling comment at `hw/Catalog.cpp:1491`.
- [ ] Step 3: `?raw=1` in `getObjects` -> a `net/Files` work kind that streams the file; ETag from `objSha`; host test
  for the query parse and the ETag match.
- [ ] Step 4 (after t02's commit): `hw/Catalog`'s status read passes `&ver` to `checkHead`; `core/Catalog` `Status`
  gets `objVer`; `statusJson` writes it; test the body.
- [ ] Native `test_core` and `pio run -e esp32s3cam` pass; commit `feat(link): catalog download, wide star chart, six
  frame presets`.

### t04 Phone model: `app/reach.js` + `app/reachplan.js` (M, opus/high; parallel with t02, t03)

**Files:** `pages/reach.js` (one export per line at :42, no other change), create `app/reach.js` (byte copy),
create `app/reachplan.js`, create `tools/tests/test_app_reach.py`, create or extend `tools/tests/test_app_copies.py`.

**Consumes:** t02's v2 layout and `kTypes` order; `/api/optics` fields (`core/Optics.hpp`); `S.site`; `sd.freeMB`.

**Produces (for t05):**
- `PLAN = { noise: {2: 13, 4: 13}, frameFloorS: 4.7, stackS: 50, stackFrameS: 5, setupS: 70, capS: 3 * 3600,
  minFrames: 10, mbPerFrame: 2.4, label: 1.5, tie: 0.05 }`.
- `parseObjects(arrayBuffer) -> { ver, objs: [{ id, names, m, ra, dec, mag, maj, min, sb, group }] } | { err }`
  (v2 only feeds the model; v1 gives `{ ver: 1, objs: [] }`; Dup dropped, the four model groups only, missing SB
  derived as `reach_estimate.load()`).
- `opticsOf(optics, presetIdx, sky) -> { p, o } | { finder: true }` (afocal through `optics()`, prime by the sensor
  adapter).
- `matrix(objs, p, o) -> Map(id -> needed)`; `reachable(needed) = needed <= K.maxFrames`.
- `async nightScan(objs, site, startDate, nights, onNight)` -> per object `{ mins: [..], best }` (one night per chunk,
  `await` between).
- `pickPreset(pairs, p, o, obj, moon) -> { exp, gain, n }`; `planOf(obj, pick, nowState) -> { exp, gain, frames,
  shootS, totalS, mb, capped, snr, hint: null | "flip" | "long" }`; `fitsCard(plan, freeMB) -> { frames, shortened }`.

- [ ] Step 1: split `pages/reach.js:42` into one export per line; `test_pages_reach.py` and `test_app_bundle.py` pass.
- [ ] Step 2: `app/reach.js` copy and the copy test (`app/reach.js == pages/reach.js`).
- [ ] Step 3: failing tests in `test_app_reach.py` (node): adapter (afocal equals `optics()`, prime scale, finder
  refused); preset pick (Review Focus 4); plan cap at 3 h and minimum 10; SNR when capped (10·√(frames/n)); hint
  (meridian crossing inside the run, plan longer than the dark minutes); `fitsCard` (Review Focus 5). Then implement.
- [ ] Step 4 (after t02's commit): loader test: build a v2 file from the fixture CSV with `make_objects.py`, parse it in
  node, compare with `reach_estimate.load()` on the same rows (SB within 0.01, groups, Dup dropped); the malformed
  files of Review Focus 1; a v1 file gives `ver: 1`.
- [ ] Bundle passes with both files; commit `feat(app): reach model and session plans on the phone`.

### t05 Point UI and the ready-made session (L, opus/high; after t01-t04)

**Files:** `app/point.js`, `app/ses.js` (the picker's first option and its Start), `app/index.html`, the page CSS,
`app/catalog.js` if the loader hooks there, `app/lang/*.js` (five; Turkish "mag").

- [ ] Loader: fetch `/api/objects?raw=1` once per page load (HTTP cache, ETag), parse with `parseObjects`; v1 or no
  catalog shows the rebuild line and disables the filter, lists and markers.
- [ ] Switch "Only what this optics can show" on the search (built-in Messier mapped by M number; non-v2 hits shown
  unmarked); Tonight / Next 5 nights (5 nights on tap), sorted as the design; disabled with the setupLock words without
  site, clock or home; "Tonight" is the Link's night.
- [ ] Sky setting "Site sky (SQM)" 16.0-22.5, default 20.5, `oae-reach-sky`; the measured offer from the 5 newest light
  runs (`skyOfText`), with the moon/twilight and floor wording, applied only on tap.
- [ ] Confirm card's plan line; Wide chart toggle (`wide=1`, draws the reply's `r`), markers from the phone's table
  (solid fits, hollow hinted, at least 6 px, tap picks).
- [ ] Camera page: when `targetOf()` is a listed object, the picker's first option is "<id> ready-made (25 s x2 ·
  190)"; Start runs `darkCheck` then `startSession` with a Custom body `{ exp, gain, count, target, name, dither:
  count > 20 }` (the plan's dither, not the stored checkbox), after `fitsCard`.
- [ ] Every result shows "estimate, ±1.5 mag". Five languages; `check_app_text.py`, `test_app_bundle.py` pass.
- [ ] Browser check (Playwright on `tools/wiki_shots/serve.py` with a v2 file served at `?raw=1`): a v1 card, no
  site, the list, Wide, the picker option through the dark box. Commit `feat(app): what this optics can reach, with
  ready-made sessions`.

### t06 Docs (S, sonnet/medium; after t05)

**Files:** `docs/wiki/Field-Reference.md`, `Camera-and-Imaging.md` ("10 and 20 s at x2 and x4" -> the six; the
"4 presets" example), `Star-Catalog.md` (v2, rebuild once), `FAQ.md` (why an object is not listed, the estimate label),
screenshots (`tools/wiki_shots/run.sh`), `firmware/link/CLAUDE.md` layout lines (`Objects` v2 and `?raw=1`, `Stars`
Wide), `make_objects.py` and `reach_estimate.py` docstrings, `CHANGELOG.md`, BACKLOG m22.

- [ ] Edit, re-render, commit `docs: reach filter and ready-made sessions`.

### After t06

One final review (opus/high) against the Review Focus, one fix round, `bash tools/gate.sh`, squash to `dev`, beta tag
and release (release per milestone).

### t07 Bench (with the user's go to flash)

- [ ] **First: clear the bench Link's stored Frame preset list once by hand** (Settings › Camera › Frame presets, empty,
  Save) so it takes the six; there is no migration.
- [ ] Rebuild the object catalog (v2) on the Link; `/api/catalog` shows `"ver":2`.
- [ ] `?raw=1` download time (expect ~1 s) and a 304 on reload.
- [ ] Night scan time per night on a mid-range phone (budget < 300 ms).
- [ ] Wide chart SD read (budget < 1 s), and near the pole.
- [ ] One ready-made plan started through the dark box.
- [ ] Before the stable release: one 3 h ready-made run (200-430 frames, two-pass stack).

### t08 Sky night (with m18 t06 / m21)

- [ ] Swap the measured constants in `reach.js` `K`/`CAMERAS` and `PLAN.noise`; check 3-4 predictions; the label stays
  until then.
