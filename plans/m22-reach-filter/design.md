# m22-reach-filter: design

Status: approved by the user 2026-12-20 (Rulings 1-14, and the three User rulings at the end). `plan.md` is the
build plan. User rulings of 2026-12-20 are marked (user); this design's own calls are marked (ruling). Task numbers
below are `plan.md`'s (t01 is the Turkish "mag" change).

## Intent

The phone's Point page shows what the active optics preset can reach from the user's site: a **Tonight / Next 5 nights**
list, a switch **Only what this optics can show** on the search, and reachable objects marked in a wider star chart.
Each listed object gets a **ready-made session** (Frame preset, frames, total time, its dark), started with one tap. It
runs the Pages calculator's model (`pages/reach.js`, twin of `firmware/link/tools/reach_estimate.py`) on the phone.
Results are an estimate until the first sky night measures the constants.

## Goals

1. `objects.bin` v2 carries OpenNGC's `SurfBr` and minor axis. The Link and `make_objects.py` write it, and v1 still
   searches.
2. The phone loads the catalog once per page load and computes the reach matrix (object x active preset) and the site
   filter (tonight and the next 5 nights, the Moon included), with the same JS model as Pages.
3. A phone setting holds the site's sky in SQM (default 20.5), with a measured value offered but never applied unasked.
4. Per object: the Frame preset picked from the list, frames for SNR 10, total time, its dark status, capped at ~3 h of
   shooting, with a hint when the run is longer than the night or may need a meridian flip.
5. Every result is labelled "estimate, ±1.5 mag". The constants sit in one place, so the sky night (m18 t06, m21) only
   swaps values.

## Non-goals

- No model on the Link: no C++ twin, no `reach.bin`, no Link Moon. The BACKLOG t01/t02 are replaced (user ruling 1).
- No Bortle input (user ruling 3). No year view: it stays on Pages (user 2026-12-12).
- No multi-night sessions ("continue another night"); that is later work. No moving the mount: GO stays the ordinary
  GoTo.
- No finder presets in the filter (ruling): their aperture is unknown and the model is afocal.
- No migration of stored Frame preset lists (user ruling 5; there are no field users). No IndexedDB cache (ruling): HTTP caching with an ETag
  covers it.

## Constraints and facts (from the code)

- **The catalog cannot feed the model today.** A v1 record (`core/Objects.hpp:11-18`) holds RA, Dec, mag, the major
  axis, type and the Messier number. `make_objects.py` reads `SurfBr` and `MinAx` but drops them. `reach_estimate.load()`
  derives a missing SB from the mag and both axes (`load`, line 68). The file is ~330 KB with 14,023 objects
  (`docs/wiki/Star-Catalog.md`).
- **The phone cannot read `OAFE/CATALOG`** (`core/Files.hpp:20`, by design). `/api/objects` returns 20-50 search hits
  only (`kLimitMax` 50). `core/HttpCache` already does If-None-Match.
- **The bundler** refuses imports from outside `app/` and `export const GAL = 0, NEB = 1, ...` (`pages/reach.js:42`;
  `app_bundle.py` "several names"). `reach.js` is 7.9 KB gzip, and the whole file goes into the bundle (no tree
  shaking).
- **Preset sessions take 1, 10 or 20 frames only** (`core/Session.cpp:54`). A body with plain `exp` (Custom) takes
  1..999, and its master dark is picked by exposure x gain in every mode (`hw/Session.cpp:2982`, `pickMaster`). Custom
  only adds the after-run dark advice when no master exists (`sessionDarkAdvice`).
- **The Frame preset default** is `10x2,10x4,20x2,20x4` (`core/Darks.cpp:25`). A stored list is in NVS `darkpairs2`.
  An empty text falls back to the default.
- **Session time model** (`app/ses.js:18`): a frame takes max(exp, 4.7 s), the stack 50 s + 5 s a frame, plus 70 s of
  setup. 2.4 MB per binned RAW frame. More than 50 frames stack in two passes (`core/MemBudget.hpp:55`). The 3 h runs
  are counted in memory but not benched (recon fact 8).
- **The model** (`reach.js`) is afocal: `optics(p, e, bl, afov)` gives `{light, scale, fw, fh}`, and
  `frames/neededFrames/fits` read `p.exp`, `p.noise`, `p.sky`. There is no gain term and no star clipping. Open
  clusters are judged by mag <= 11 (one frame). `darkMinutes` uses its own Sun and Moon (10 min steps, alt >= 30 deg,
  Sun < -18 deg).
- **The phone's optics** (`/api/optics`, `core/Optics.hpp`): `telAp`, `telFl`, eyepieces (focal length, apparent
  field), Barlows, `pitch`, `camFl`, `primeMode`, presets (`eyeIdx` -1 = prime, `pos` finder + `ffl`). Site and clock
  come from `S.site` and the Drive.
- **Star chart:** `GET /api/stars`, at most 300 stars to mag 11, radius capped at 5 deg (`core/Stars.hpp:14-16`,
  `kMaxTiles` 512, "a 5 deg cone needs under 100"). The phone asks for the camera field's diagonal. `queryStars`
  (`hw/Catalog.cpp:1545`) also caps the radius at the active preset's field diagonal (`stars::coneCap`, about 1.3 deg
  for an eyepiece), so a bigger `kMaxRadius` alone does not widen the chart. The reply already carries the radius used
  (`"r"`, `core/Stars.cpp:178`).
- **Card space:** the phone knows the card's free space from `GET /api/sd` (`sd.freeMB`, `app/net.js:61`). There is no
  phone-side "does this session fit" helper yet.
- **Dither:** the session picker's dither is a stored checkbox (`oae-ses-dither`, `app/ses.js:39`, sent at :270).
- **Measured sky:** m18 writes `sky: sqm=... flags=moon,twilight,floor ... meth=oafe-sky 1` in each light session's text.
  The phone parses it with `skyOfText` (`app/images.js:39`). m27 will add a zenith log `NIGHTS/<night>/SKY.txt`.

## Design

### Data: `objects.bin` v2 (ruling)

- Header unchanged ("OAFEOBJ1", 40 bytes), **version 2**. The record's fixed part grows from 15 to **19 bytes**: after the
  major axis come **u16 minor axis** (0.1', 0 = none) and **i16 SurfBr** (0.01 mag/arcsec², `kNoMag` = none). The raw
  OpenNGC values are stored; nothing is derived on the Link. The phone derives a missing SB as `load()` does, so no
  `log10` has to match between C++ and Python. +56 KB: ~390 KB.
- `checkHead` accepts versions 1 and 2 and returns the version. `Scan` and the record walk take the fixed size from it.
  Search works on both. `packRec`, `buildInMemory` and `make_objects.py` write v2 only. `--fixture` regenerates
  `objects_fixture.inc` with MinAx/SurfBr values, including an empty SurfBr. The pinned source (`kSource`) is unchanged.
- **Who builds it:** the Link's Build from OpenNGC (`hw/Catalog`, same task) or a PC's `make_objects.py` + upload. The
  user rebuilds once (user ruling 2). `/api/catalog` `objects` gains `"ver":2`.
- **v1 on the card:** search as today; the filter switch, the Tonight list and the chart markers are disabled with
  "Rebuild the object catalog (Settings › SD card) to see what your optics can reach".

### Transport (ruling)

- **`GET /api/objects?raw=1`**: the whole `objects.bin`, sent by the `net/Files` worker like a download, with
  `ETag` = the catalog's SHA-256 (`objSha`) and `Cache-Control: no-cache`. A phone that has it gets 304 from
  `core/HttpCache`. This adds a query, not a handler (no `max_uri_handlers` change), and does not open `OAFE/CATALOG`
  to the file routes. About 1 s at ~390 KB/s, once per page load at most.
- **The phone parses the binary** (`DataView`) with every bound checked: a card file is untrusted. It keeps only the
  four model groups (`reach_estimate.GROUPS` by type code; the JS needs a copy of `kTypes`, checked by a test), Dup rows
  dropped as `load()` drops them. That gives ~10k objects in memory.

### Model on the phone (user ruling 1)

- **`app/reach.js` is a byte copy of `pages/reach.js`**, checked by a gated test (the m21 pattern). `pages/reach.js:42`
  splits into one export per line (a no-op for Pages and the Python test).
- **`app/reachplan.js`** (new, app-only) holds the loader, the optics adapter, the matrix, the night scan, the preset
  pick and the plan. The constants are in one `PLAN` table at its top.
- **Constants (user ruling 7):** the model's values stay in `reach.js` `K` + `CAMERAS.ov5640`, shared with Pages and
  Python, so a change there changes all three and `test_pages_reach.py` keeps them equal. The app's own values are in
  `PLAN`: read noise per gain `{2: 13, 4: 13}` e- (assumed equal until m21), frame floor 4.7 s, stack 50 + 5 s/frame,
  setup 70 s, cap 3 h, minimum 10 frames, label ±1.5. The sky night swaps values in these two places only.
- **Optics adapter (ruling):** `p = {...CAMERAS.ov5640, d: telAp, fl: telFl, pixUm: pitch, camFl, sky}`. An afocal preset
  gets `optics(p, eye.f, barlow, eye.afov || 50)`. A prime preset gets `{light: 1, scale: 206.265·pitch/(telFl·b), fw,
  fh}` from the sensor (a few lines, no model change). A finder preset gets "not for the finder".
- **Matrix:** `neededFrames(p, o, ob)` for each object on the active preset. A preset change recomputes it (ms).
  "Reachable" = needed <= `K.maxFrames` (999), the model's own rule.
- **Night scan:** `darkMinutes` over the reachable objects for tonight, and for the next 5 nights on demand. It is
  computed in chunks (one night each, an `await` between them) so STOP and the page stay responsive (no Worker in the
  one-file page). t07 times it on a mid-range phone, with a budget under 300 ms a night. Night math stays in
  `reach.js` (its Sun and Moon, so the twin test holds); `astro.js` keeps the display (altitude now, the confirm card).

### Lists and the preset pick (user rulings 5, 6)

- **Listed (Tonight):** reachable, and `mins[k] > 0` (above 30 deg in full dark) on that night. Objects whose plan is
  longer than their dark minutes **stay listed** with the hint (user ruling 6). Next 5 nights: listed when listed on any
  of them, with the best night named.
- **Only what this optics can show:** the matrix only, no site needed. It filters the search (built-in Messier mapped by
  M number to their card records, and the card hits). Objects not in the v2 table (stars, Dup) are shown unmarked.
- **Preset pick (ruling):** for each pair in the Frame presets list, `n = frames(p{exp, noise: PLAN.noise[gain]}, o, sb,
  10, moon)`, using tonight's mean Moon factor on the object. The pick is the shortest shooting time, ties within 5 %
  to the lower gain. Today's model has no gain term (equal noise), so this is **the longest x2 pair** (25x2 on the new
  default) until m21's measured noise per gain makes x4 win somewhere. A list with no x2 pair uses its longest pair.
  **Open clusters** (judged by their stars) get the shortest x2 pair x 10 frames, so bright stars clip less.
- **Plan:** frames = max(10, min(n, the 3 h cap at that exposure)), e.g. 25 s: 432 frames. Shown: preset, frames,
  shooting time, total time with the stack (`ses.js`'s model), SD space, dark ready / no dark yet. A capped plan shows the
  SNR it reaches (10·√(frames/n)) and "longer than one session".
- **Hint (user ruling 6):** "Meridian flip may be needed, check RA limits" when the plan's shooting time exceeds the
  object's dark minutes from now, or the object crosses the meridian inside the run (hour angle changes sign, start = now
  if it is up, else when it rises over 30 deg in the dark). The phone does not model the Drive's RA limits.
- **Sort:** objects that fit first, by shortest shooting time; hinted ones after. Messier ids are shown beside the names.

### Sky setting (user ruling 3)

- **"Site sky (SQM)"**: 16.0-22.5 mag/arcsec², default 20.5, in the filter panel. It is stored per phone and per origin
  (`oae-reach-sky`; `oafe.local` and the IP keep their own).
- **Measured offer:** when the panel opens, the phone reads `GET /api/images` (newest first, first page) and the texts of
  at most the 5 newest light runs with `skyOfText`, one at a time, cached as `images.js` does. It offers the newest
  `sqm` as "Measured 20.8 (night 2026-12-18), use". A `moon` or `twilight` flag adds "(moonlit/twilight: brighter than
  your dark sky)". A `floor` value is offered as "at least 20.8". Nothing is applied until the user taps. After m27, a
  zenith value from `SKY.txt` is preferred.

### UI (Point page)

```
Point ─ [search........] [x] Only what this optics can show
        [ Tonight | Next 5 nights ]        Sky 20.5 SQM ›   Preset: 12.5 mm
        estimate, ±1.5 mag
        M57 Ring Nebula · pn    25s x2 · 10 fr · 6 min       ✓ dark
        M27 Dumbbell · pn       25s x2 · 190 fr · 1 h 22 m   no dark yet
        M13 · gc                25s x2 · 363 fr · 2 h 37 m   ⚠ flip / RA limits
        NGC 7000 · neb          25s x2 · 432 fr (cap) · SNR 7 · longer than one session
Confirm card (after a tap): Alt, Az, Sun ... + "Ready-made: 25 s x2 · 190 frames · shooting 1 h 19 m · total 1 h 37 m
        · 0.5 GB · no dark yet"   [GO]  [Chart]
Camera page › Imaging session: picker's first option "M27 ready-made (25 s x2 · 190)" when the target matches; [Start]
```

- **One tap (user, A):** GO stays the ordinary GoTo, and its automatic Centre runs as today; there is no GoTo + Centre +
  session chain. When the session target (`targetOf()`) is a listed object, the plan is the first option of the session
  picker on the Camera page, and Start is the one tap. It
  goes through `ses.js`'s existing path: the dark box (`darkCheck`, make it now / later / go without), then
  `startSession` with a **Custom body** `{exp, gain, count, target, name, dither: count > 20}` (ruling 6: the plan sets
  dither by its frame count, not by the picker's stored dither checkbox). That needs no Link
  session change: a preset body would refuse counts other than 1/10/20. The Arrived card may offer the same Start
  (left to the builder).
- **Chart (user ruling 4):** a **Wide** toggle draws a 10 deg radius (`kMaxRadius` 5 -> 10 deg on the Link). Stars are
  still the 300 brightest, so mag ~7.5 at that size: enough to find your way. Reachable objects are drawn from the
  phone's table (no Link cone query on objects): ellipses by major axis (at least 6 px), solid when they fit tonight and
  hollow when hinted. Tapping one picks it like a catalog entry. The Wide request adds `wide=1` to `/api/stars`, which
  skips the field-diagonal cap (`coneCap`) and keeps the 10 deg one. **Cost:** the Link reads about 4x the tiles of a
  5 deg cone (under 400 of `kMaxTiles` 512) in one SD job. t07 measures it on the bench, with a budget under 1 s. The
  32 KB body cap is unchanged (still 300 stars). The camera-field chart stays the default.

### Frame presets (user ruling 5)

- The default Frame presets are replaced by exactly `10x2,10x4,20x2,20x4,25x2,25x4` (user, 2026-12-20; 25 s <=
  `kSessionExpMax` 26): `kDefaultText` in `core/Darks.cpp:25`. No migration (there are no field users): a Link with a
  stored list keeps it, and clearing the list brings the new default. Create dark frames covers the six (its time
  estimate from `core/Darks`). The places that name the old default: `test/test_core/test_darks.cpp:41`,
  `tools/wiki_shots/serve.py` (the fake `/api/cam/darks`, twice), and the wiki Camera-and-Imaging line "10 and 20 s at
  x2 and x4" with its "4 presets" example. The `10x2, 10x4, 20x4` texts in `app/index.html`, `app/lang/*` and
  Field-Reference are format examples, not the default, and stay.
- **Bench:** the bench Link has a stored list, so it keeps the old four until its list is cleared once by hand
  (Settings › Camera › Frame presets, empty, Save). t07 does it first.

## Safety

- No new move path: GO and its Centre are the existing ones, and the plan only starts a session. STOP is untouched
  (the scan yields between nights).
- `?raw=1` is read-only and serves one fixed file. The phone treats its bytes as untrusted (bounds, record length,
  version).
- No personal data: the sky setting stays on the phone, and the site never leaves it.

## Tests

- **Native (`test/test_core`):** v2 pack/parse round trip, an empty SurfBr and MinAx, `checkHead` on v1 and v2, `Scan`
  on a v1 and a v2 stream (same hits), the `raw` query parse, the ETag match, and the stars radius cap at 10 deg.
- **`tools/tests`:** `make_objects.py` v2 against the C++ fixture (existing pattern). New `test_app_reach.py` (node) runs
  the JS loader on a v2 file built from the fixture CSV and compares it to `reach_estimate.load()` on the same rows
  (SB within 0.01, groups, Dup dropped). It also checks the preset pick (longest x2 with equal noise; x4 when
  `PLAN.noise[4]` is lower; open clusters; a list without x2), the cap and the minimum, and the hint (meridian crossing,
  over-long plan). The **copy check** `app/reach.js == pages/reach.js` goes in one shared test with m21's copies
  (`test_app_copies.py`, whoever lands first creates it). `test_pages_reach.py` stays green after the export split.
- **Bundle:** `test_app_bundle.py` passes with `reach.js` + `reachplan.js`; the bundle grows ~10 KB gzip.
- **Bench (t07):** the stored Frame preset list cleared first, download time of `?raw=1`, the night scan on a mid-range
  phone, the wide chart's SD read, one plan started through the dark box.

## Docs

- Wiki: Field-Reference (Point rows: the switch, the lists, the sky setting, Wide, the picker option; re-render with
  `tools/wiki_shots/run.sh`), Camera-and-Imaging (ready-made sessions, the new Frame preset default), Star-Catalog (v2,
  "rebuild once"), FAQ ("why is this object not listed", the estimate label). Five languages in `app/lang/*.js`
  (`check_app_text.py`); new Turkish keys say "mag", never "kadir".
- `firmware/link/CLAUDE.md` layout lines (`Objects` v2 and `?raw=1`, `Stars` radius), the `make_objects.py` and
  `reach_estimate.py` docstrings, `CHANGELOG.md`. BACKLOG m22 tasks rewritten to this design.

## Order and estimate

`plan.md` holds the tasks: t01 Turkish "mag"; t02 `objects.bin` v2 (core and `make_objects.py`), t03 the Link's
serving side (`?raw=1`, `"ver"`, Wide stars, the six presets) and t04 the phone model (`app/reach.js`,
`app/reachplan.js`) in parallel; t05 the Point UI; t06 docs; t07 bench; t08 sky night. About **3.5 h elapsed** of
agent work plus ~1 h gate and release; the bench separately.

**Against m21/m27:** they change `hw/Session`, `core/Session` and the Camera page. m22 changes `core/Objects`,
`net/Files`, `core/Stars`, the one line in `core/Darks`, `app/point.js` and a small part of `app/ses.js`. The overlaps
are `app/ses.js`, `app/lang/*`, Camera-and-Imaging and the copy test: rebase on lang files, merge in any order. m21's
long test names "the four default presets": it must name its own fixed four, or take the six.

## Rulings (approved by the user 2026-12-20)

1. v2 stores raw SurfBr and the minor axis; the phone derives a missing SB.
2. Transport: `GET /api/objects?raw=1` with a SHA ETag, parsed in JS. No dump format and no IndexedDB.
3. The model's constants stay in `reach.js` `K`/`CAMERAS` (shared with Pages and Python); the app's in `PLAN`.
4. Prime presets get a small adapter; finder presets are not filtered.
5. Preset pick = shortest shooting time (today: longest x2); open clusters 10 frames at the shortest x2.
6. Plan: 10 frames minimum, 3 h of shooting maximum, SNR shown when capped; dither on over 20 frames.
7. Ready-made sessions start as Custom bodies through the existing dark box: no Link session change.
8. Wide chart radius 10 deg; objects drawn from the phone's table.
9. Measured SQM: the newest of the last 5 light runs, offered only, with flags explained.

10. Reachable (builder check): an object is reachable when the model's SNR 10 needs at most 999 frames, as in
    `reach.js`. A plan over the 3 h cap stays listed with "longer than one session" and the SNR the 3 h session gives;
    "Only what this optics can show" keeps it. No extra SNR floor (the user's night-long ruling A).
11. Card space: before Start the phone checks the plan against the card's free space (`sd.freeMB`, 2.4 MB a frame;
    a new helper in `app/reachplan.js`, none exists today); a plan that does not fit is shortened to what fits, with a
    note. Long runs (200-430 frames, two-pass stack) ship with a bench-day item: one 3 h run on the bench before the stable release.
12. Wide chart near the pole: the Link clamps the radius so the cone stays within `kMaxTiles`; the reply says the
    radius used and the phone draws that. No "tiles" error reaches the user.
13. No site, clock or home: Tonight and Next 5 nights are disabled with a line saying what is missing (setupLock
    words); "Only what this optics can show" still works. "Tonight" is the Link's night (the evening's local date,
    switching at 10:00 local solar time).
14. Ruling 6 split (open question 2 of the draft): the flip hint for meridian crossings, "longer than one session" for
    plans over 3 h. Settled as drafted.

## User rulings (2026-12-20)

1. **One tap = A:** a Start on the Camera page after the ordinary GO. No GoTo + Centre + session chain.
2. **Turkish "mag":** the Turkish UI word for magnitude becomes "mag" wherever it says "kadir" today (`app/lang/tr.js`,
   `pages/lang/tr.js`), with Turkish suffixes after an apostrophe ("{1} mag'a kadar", "mag/yay saniyesi²"). `docs/wiki`
   is English only and has no "kadir". First task of the plan (t01).
3. **Frame presets:** the default list is replaced by exactly `10x2,10x4,20x2,20x4,25x2,25x4`, with no migration (no
   field users). The bench Link's stored list is reset once by hand (t07).

## Left to the builder

- Panel layout, sort ties, the Arrived card's Start, the marker colours.
- The ±5 % tie window, and when the 5-night scan starts (on tap or in the background).
- The `?raw=1` send chunking (as the other `net/Files` downloads).
