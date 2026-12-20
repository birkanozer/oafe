# m21 sky benchmark: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a standard sky test: the phone points the mount at the fixed field `NPS1` (RA 12h40m, Dec +89°, J2000), the
Link shoots a fixed sequence on its own, the phone measures each stack with m17's `measure.js` in a Worker and the
controlling phone writes the result beside the run on the card.

**Architecture:** a pure `core/Bench` (body parse, fixed pairs, pointing verdict, the `bench:` line, the result line);
`hw/Bench` runs the test as a held session batch (the `hw/Darks` pattern) with one route `/api/cam/bench`; `SessionStart`
gains `bench` and `loc`; `GET /api/images?group=bench` lists test runs; the page gets byte copies of `pages/measure.js`,
`fits.js`, `imgcore.js`, a Worker started from its own bundle text, and a Sky test card on the Camera page.

**Tech Stack:** ESP32-S3 Link firmware (C++17, GoogleTest host tests in `firmware/link/test/test_core`), phone page
`app/` (plain ES modules bundled by `firmware/link/tools/app_bundle.py`, five languages), Pages modules in `pages/`
(Python `unittest` driving node in `tools/tests`).

**Spec:** `plans/m21-sky-benchmark/design.md` (approved by the user 2026-12-20 with that day's rulings 1-6).

Branch `feature/m21-sky-benchmark` off `dev`, worktree `.claude/worktrees/m21-sky-benchmark`. One commit per task. One
final review after t07, then one fix round.

- Sizes: S ≈ 0.5 h, M ≈ 1 h, L ≈ 1.5 h of agent time (measured: m16-m18 took ~2-3 h elapsed each).
- Order: t01 ∥ t02 → t03 ∥ t04 ∥ t05 (t05 needs only t01: it copies the new `measure.js`) → t06 → t07 (last, user
  ruling 6).
- Single owners: `app/lang/*.js` and the wiki only in t06 (t07 adds its few keys after); `firmware/link/CLAUDE.md`
  layout lines in t03 (the bundler rule line in t05); `CHANGELOG.md` in t06 and t07.

**Estimate:** about 6 h of agent work, **~4.5 h elapsed** (wave 1 t01 ∥ t02 ~1 h, wave 2 t03 ∥ t04 ∥ t05 ~1 h, t06
~1.5 h, t07 ~0.5 h, review and fix ~0.5 h), plus **~1 h gate and release** (beta tag per milestone). Bench and sky-night
steps are listed at the end, apart from this.

### Running beside m22 and m27

m21 may run in parallel with m22 and m27, each in its own worktree off `dev`; whichever lands second merges `dev` in
before its gate. Conflicts to expect:

- **m22:** `app/lang/*.js` (m22 renames "kadir" to "mag" in `tr.js`; m21 appends keys: take both), `tools/tests/
  test_app_copies.py` (whoever lands first creates it; the second adds its pairs), `app/index.html` (m22's preset help
  texts, m21's card), `app/ses.js` if t06 touches it, `net/Files` (m22's `?raw=1`, m21's `group=bench` route side),
  wiki `Camera-and-Imaging.md`, `firmware/link/CLAUDE.md`, `CHANGELOG.md`. **`core/Darks.cpp` `kDefaultText`:** m21 does
  not read or test it. Its six pairs are its own table in `core/Bench`, so m21 can land before or after m22's change.
- **m27:** `net/Http.cpp` route table (m21 adds 2, m27 adds 2: 52 of `max_uri_handlers` 56 today with 48 used; the
  second lander checks the count), `hw/Solve.hpp` (m21's last-fix accessor beside m27's job kind), the Camera page
  (`app/cam.js` or wherever the session card lives, `index.html`), `app/lang/*`, wiki, `firmware/link/CLAUDE.md`,
  `CHANGELOG.md`.

## Global Constraints

- Read `CLAUDE.md` and `firmware/link/CLAUDE.md` first (Bundler, Imaging sessions, Sky meter, Prime gate, One `:XU#`
  sender, card-ownership rules). No Drive change. No personal details in tracked files (public repo).
- **No new move path.** The GoTo is the phone's ordinary one (`:MS#` checks, the arbiter, prime); the Centre is the
  existing one. `hw/Bench` never moves the mount.
- The card is read and written only off the httpd task (`hw/Darks` and `sd::job` pattern).
- The result body is untrusted: fixed keys, finite numbers in range or null, the Link's own path and line format,
  512 B cap.
- Location for one test (`loc`) only narrows: a re-stack takes the narrower of the run's `loc` and the global mode.
  A test with `off` writes neither `SKYALT` nor `SKYALTB` nor `alt=`/`altb=`.
- Text keys in all five `app/lang/*.js` (`tools/check_app_text.py`); Turkish says "mag" for magnitude (user ruling 5).
- `app/measure.js`, `app/fits.js`, `app/imgcore.js` are byte copies of `pages/`; change `pages/` and copy.
- Never flash without the user's go; never modify `.venv`; never sign a local build.

## Review Focus

1. A STOP (phone, LCD, Stellarium) during the shots: the batch ends with `end=tracking`, no further session starts,
   the camera hold is released (`holdEnd`) on every exit path. Test in t03 (pure end verdict in `core/Bench`; the hw
   path by reading).
2. A re-stack of a test run made with `loc=off` or `lat` under a global `exact`: no site value and no altitude appear.
   Test in t02.
3. The result POST with extra keys, NaN, strings, an out-of-range value, a path-like `id`, a non-`BENCH-` run, a body
   over 512 B, from a watcher: each refused, nothing written. Test in t03.
4. The repeat: a short test whose first stack ends `fewstars` runs exactly one more session; the first run is marked
   `end=retried` and never offered as an unmeasured test. Test in t03 (verdict) and t04 (listing).
5. The Worker: a failed Worker start or a throw gives "could not measure", never a main-thread fallback; the docked
   STOP answers during a measure. Test in t05 (bundle test) and t06 (browser check).

---

### t01 `measureFile` (S, sonnet/high)

**Files:** Modify `pages/measure.js`, `pages/compare.worker.js`, `tools/tests/test_pages_measure.py`.

**Interfaces:**
- Produces: `measureFile(cards, image, { bayer = "auto", max = null } = {}) -> meas` in `pages/measure.js`: the option
  code of `compare.worker.js` (the `measure` case, :124-139: unit and bias, the CFA test via `imgcore.weight`,
  `PIXSCALE`, `EXPTIME`, `satLevel`, `zp` only for `SKYMETH = oafe-sky 1` on a mosaic) moved verbatim. `bayer` is the
  user's override (the compare page passes `im.bayer`); `max` is the prepared image's maximum for the non-ADU
  `satLevel` (the compare page passes `im.stats.max`; `null` = the image's own maximum, one scan).
  `measure.js` imports `unitOf`, `weight` from `./imgcore.js` (bundler form: one line, double quotes).
- [ ] Step 1: failing test: `measureFile` on the existing test FITS fixtures gives exactly what the old inline worker
  code gives (the compare page unchanged), with `bayer` forced off and on, and with `max` given and not.
- [ ] Step 2: move the code; the worker's `measure` case calls `measureFile(im.cards, im.image, { bayer: im.bayer,
  max: im.stats.max })`.
- [ ] Step 3: `test_pages_*` pass; commit `feat(pages): measureFile, one measure entry for every caller`.

### t02 test sessions on the Link: `core/Bench` and the session fields (M, opus/high; parallel with t01)

**Files:** Create `firmware/link/src/core/Bench.hpp/.cpp`, `firmware/link/test/test_core/test_bench.cpp`. Modify
`core/Session.hpp` (`SessionStart`), `hw/Session.cpp` (the four location sites :1119, :1488, :1830, :2903; the
`bench:` line at the run's start), `core/Guide` `GuideAuto` input (skip guiding and dither for a bench session),
`hw/Guide.cpp` (feeds it).

**Interfaces (produces, consumed by t03/t04/t06):**
- `SessionStart` gains `bool bench = false;` and `uint8_t loc = kLocUnset;` (`kLocUnset` = the global setting).
  Never set from a session POST body: only `hw/Bench` sets them.
- `uint8_t benchLoc(uint8_t runLoc, uint8_t global)`: the narrower of the two (`kLocUnset` -> global).
- The four read sites use `benchLoc(job loc, optics::location())`; a re-stack reads the run's `loc` from its last
  `bench:` line.
- `struct BenchPair { double exp; int gain; }`; `benchPairs(BenchTest t, const BenchPair *&p) -> n`: short = `{10,2}`;
  long = `10x2,10x4,20x2,20x4,25x2,25x4` (user ruling 4; a table here, not `kDefaultText`). Count 10 each.
- `bench:` line, written by the batch at each session's start and again at its end (the last `bench:` line wins; a
  parser matches `"bench: "` exactly so `bench result:` never matches):
  `bench: test=short|long try=1|2 pair=<i>/<n> loc=off|fuzzy|lat|exact field=NPS1 campos=eyepiece|finder
  end=run|ok|tracking|cancel|error|retried` (`nodark` is a batch state only: no run exists yet). `benchLine(...)`
  formats, `parseBenchLine(text, BenchInfo&)` reads the last one.
- Location names as the page sends them: `off`, `fuzzy`, `lat`, `exact`, mapped to `core/Optics` location codes.

- [ ] Step 1: failing tests: `benchLoc` for every pair of modes (never widens); `benchLine` / `parseBenchLine` round trip;
  the last `bench:` line wins; `bench result:` lines ignored; the pairs tables; a `loc=off` run's sky line has no
  `alt=`/`altb=`; `GuideAuto` with `bench` neither guides nor dithers.
- [ ] Step 2: implement; the session code writes `bench:` only for `bench` runs; everything else unchanged.
- [ ] Step 3: native `test_core` and an `esp32s3cam` build pass; commit `feat(link): test sessions keep their own
  location mode and skip guiding`.

### t03 `hw/Bench`: the batch, the repeat and the result (L, opus/high; after t02)

**Files:** Create `firmware/link/src/hw/Bench.hpp/.cpp`. Modify `core/Bench.hpp/.cpp` (body parse, pointing verdict,
end and repeat verdicts, result line), `test_bench.cpp`, `hw/Solve.hpp/.cpp` (a read-only last-fix accessor),
`hw/Session.hpp/.cpp` (a read-only "last stack's `SKYERR`" accessor if none exists), `hw/Darks.cpp` (`"bench"` on check
and start), `net/Http.cpp` (2 routes), `src/selftest/` (route checks), `firmware/link/CLAUDE.md` (layout lines),
`docs/lx200-extensions.md` or the API doc the other `/api/cam` routes live in. The "Imaging sessions" rule in
`firmware/link/CLAUDE.md` gains: a test session also ends when tracking is lost (`hw/Bench` stops it).

**Interfaces (produces, consumed by t06):**
- `POST /api/cam/bench {"test":"short"|"long","loc":"off"|"fuzzy"|"lat"|"exact","time":"YYYYMMDDTHHMMSSZ","tz":<min>}`
  -> 202 `{"ok":true}` | 409 `{"error":"busy|notpointed"}` | 503 `nocam|nocard` | 400. Controlling phone only
  (`readPost`).
- `POST /api/cam/bench {"result":{"night","id","meas":{stars,fwhm,fwhmpx,bg,noise,snr,lim,limmag}}}` -> 200 | 400 |
  404 (no such `BENCH-` run with a `bench:` line) | 409 (`end=retried` or the batch still running). The same route, so
  m21 adds two handlers, not three (`max_uri_handlers` 56, 48 used today). Appends `bench result: stars= fwhm= fwhmpx=
  bg= noise= snr= lim= limmag= meas=oafe-measure 1` (`null` written as `-`), formatted by the Link.
- `GET /api/cam/bench` -> `{"state":"idle|checking|shooting|done|failed","test","try","pair","n","sessions":[ids],
  "end","err"}`; `err` on `nodark` carries the missing pairs (`"missing":"25x2,25x4"`).
- Darks: `{"check":true,"bench":"short|long"}` and `{"start":true,"bench":"short|long"}`: the test's pairs instead of
  the user's list, which stays unchanged.
- `solve::lastFix(LastFix&)`: the last solve's or Centre round's frame centre (J2000, compared with `NPS1` in J2000:
  no precession on the Link), its `millis()`, its move counter (`movedSince`) and the Centre's end reason. Unverified:
  which solve state already holds these; the builder reads `hw/Solve` first.

- [ ] Step 1: failing tests (`core/Bench`): body parse (every field, bad values 400); pointing verdict: fix under
  2 min, no move since, within 5' of `NPS1` precessed to the date passes; older, moved, 6' off, no fix give
  `notpointed`; a Centre ended `rounds`/`diverging` within 5' passes; end verdict: tracking lost -> `tracking`,
  Cancel -> `cancel`; repeat verdict: short, try 1, `SKYERR fewstars` -> repeat once; try 2 or long -> no repeat; result
  validation: the Review Focus 3 cases; result line format; a darks check or run with `bench` leaves the user list's
  `have` marks untouched.
- [ ] Step 2: `hw/Bench`: the batch task (PSRAM stack, as `hw/Darks`): masters checked on the card for the test's
  pairs (`pickMaster`; missing -> `failed`, `nodark` with the list, before any exposure), `holdBegin`, one
  `session::start(q, chain = true)` per pair with `bench`, `loc`, target `BENCH-NPS1`, then `holdEnd` on every exit.
  Tracking lost, read from the poller's last `:XU#` state (one `:XU#` sender rule), ends the batch: `hw/Bench` stops
  the running session through the session's own stop path with the frames so far stacked (`session::stop`, as the
  polar-nudge halt does), writes `end=tracking` and starts no further pair. The repeat writes `end=retried` on try 1.
  Cancel is the session's `{"stop":true}`.
- [ ] Step 3: routes, darks `bench`, self-test entries (start refused `notpointed` without a fix; result refused 404 for
  a missing run), CLAUDE.md layout lines (`core/Bench`, `hw/Bench`), API doc.
- [ ] Step 4: native `test_core`, the self-test build and an `esp32s3cam` build pass; commit `feat(link): the sky test
  batch and its result line`.

### t04 `GET /api/images?group=bench` (S, sonnet/high; after t02, parallel with t03)

**Files:** Modify `core/Files.hpp/.cpp` (a `bench` group, the query parse), `core/Nights.hpp` (`Group::Bench` if the
group enum is the natural place), `net/Files.cpp` (`getImages`), `test_files.cpp`.

**Interfaces:**
- `group=bench[&offset=][&limit=]` (5, 1..20): run folders whose target is `BENCH-` across all nights, newest first
  (`orderKey`), each `{"night","id","bench":{...parseBenchLine},"result":{...}|null,"optics":"<label>"}`. Runs with
  `end=retried` are left out. **Unmeasured** = no result, a stack present and `end=ok|tracking`; runs that ended
  `cancel`, `error` or still say `run` (power lost) are listed as such and never offered for measuring (t06).
- The texts are read by the card task, as the other groups read theirs; the tree is the index (decision 2026-12-11).

- [ ] Step 1: failing tests: the query parse (limits, offset); folder filter (`BENCH-` only, darks and other targets
  out); a `retried` run left out; the unmeasured rule (no stack, `cancel`, `run` never unmeasured); ordering across
  two nights; result present/absent.
- [ ] Step 2: implement; native `test_core` passes; commit `feat(link): list sky test runs across nights`.

### t05 the measuring Worker (S, sonnet/high; after t01, parallel with t03/t04)

**Files:** Create `app/measwork.js`, `app/measure.js`, `app/fits.js`, `app/imgcore.js` (byte copies of `pages/`, here
because the bundler refuses an `app/*.js` the page does not import), `tools/tests/test_app_copies.py` (if m22 has not
created it yet; else add the three pairs: each `app/X == pages/X` byte for byte, the message names the copy).
Modify `firmware/link/tools/app_bundle.py` (the worker entry), `tools/tests/test_app_bundle.py`,
`firmware/link/CLAUDE.md` (Bundler rule: the worker entry). The page fingerprint is recomputed by the bundler as usual.

**Interfaces (produces, consumed by t06):**
- `app/measwork.js` imports `parseFits` (`./fits.js`) and `measureFile` (`./measure.js`); in a `WorkerGlobalScope` it
  sets `onmessage`: `{ id, buf }` (an `ArrayBuffer`, transferred) -> `{ id, ok: true, meas }` or `{ id, ok: false,
  error }`. On the main thread it does nothing but export `startMeasureWorker() -> Worker | null`, which builds a Blob
  of the inline bundle's text (the page's `script[type=module]` element) and starts it.
- `app_bundle.py`: the last line becomes `__oafe_req(typeof WorkerGlobalScope !== "undefined" ? "measwork.js" :
  <entry>)` when the graph holds `measwork.js` (no new served file).

- [ ] Step 1 (proof first, the gate that picks the mechanism): a throwaway page served over plain HTTP
  (`python -m http.server`) starts the Worker from the inline bundle text and measures a Link stack in **Playwright
  chromium, firefox and webkit**: module vs classic Worker (the bundle holds the `import("./lang/...")` form, never run
  in the Worker), Blob URL allowed. **Fallback** if any of the three refuses: the bundler emits `measwork.js` as one
  served file (a second graph, an allowance in the "never imported" rule, its own ETag), started by URL. Record which
  in the commit and the Bundler rule. Real iOS Safari and a mid-range phone's timing are bench steps.
- [ ] Step 2: failing `test_app_copies.py` and `test_app_bundle.py` cases: the copies equal `pages/`; the bundle's
  last line selects `measwork.js` in a worker; a page without `measwork.js` keeps today's line; node runs the bundle
  with a fake `WorkerGlobalScope` and a fixture FITS and gets `meas`. The page imports `startMeasureWorker` from one
  module already in t05 (the Camera page module), so the graph holds `measwork.js` before t06 uses it.
- [ ] Step 3: implement; commit `feat(app): measure stacks in a Worker started from the page's own bundle`.

### t06 the Sky test card (L, opus/high; after t01-t05)

**Files:** Modify the Camera page module (`app/cam.js` or the session card's module; builder finds it),
`app/index.html`, `app/style.css`, `app/images.js` (the `group=bench` list), `app/lang/{en,tr,de,fr,es}.js`,
`docs/wiki/Camera-and-Imaging.md` (Sky test section) and `tools/wiki_shots/run.sh` shots, `CHANGELOG.md`
`[Unreleased]`, `tools/tests/test_app_sky.py` or a new `test_app_bench.py` for the pure page helpers.

**Consumes:** t03's routes and darks `bench`, t04's list, t05's `startMeasureWorker`, `app/astro.js` `precess`, the
ordinary GoTo and the automatic Centre (or a Centre with a lease when it is off).

- [ ] Step 1: pure helpers with node tests: the checks list (controlling phone; home, clock, site from `:XU#` fields
  15-17; north only, "comes with m24" south; refused below 20° N, warned below 35° N; `stars.bin`; optics set;
  nothing else running) and their reasons; `NPS1` precessed for the GoTo; the time texts (~6 min short, ~38 min long,
  +4.5 min on a repeat); the result record from `meas` plus the `bench:` info; the "no magnitude this time" flag when
  `limmag` is null; "not a standard result" for `end=tracking`.
- [ ] Step 2: the card: Short (standard) / Long (optional), the checks, the location prompt (Off / Approximate /
  Latitude only (default) / Exact; "Latitude only and Approximate carry the latitude"), the darks check (`"bench"`)
  with Create dark frames for the missing pairs, GoTo + Centre with "Keep the page open until the shots start (about
  1 min)", Start, progress from the sessions and `GET /api/cam/bench`, Cancel (the session's stop).
- [ ] Step 3: after the batch: each stack downloaded (`/api/cam/file`), measured in the Worker ("Keep the phone on and
  this page open: about 20 s per stack"), shown; the controlling phone posts the result, a watcher only shows it.
  Unmeasured tests (t04's rule: no result, a stack, `end=ok|tracking`) offered at the next page open. Earlier tests
  beside the result, same optics preset and camera position marked.
- [ ] Step 4: five languages (Turkish "mag"), wiki section and shots, CHANGELOG; browser check (Playwright against the
  page with stubbed API): the card renders in all five languages, a measure runs in the Worker while a STOP tap
  reaches the stub at once, no console errors. Commit `feat(app): sky test card`.

### t07 versioning `oafe-bench 1` (S, sonnet/high; last, user ruling 6)

**Files:** `core/Bench` (`kBenchVer`), `hw/Session.cpp` (a `BENCHVER` card in the test runs' frames and stacks, the EXIF
UserComment), `core/Exif` or wherever UserComment is built, the `bench:` line (`meth=oafe-bench 1`), `pages/record.js`
(carries `benchver`; `match` compares test records within one version only), `pages/labels.js` if it lists keys,
`app/` copies untouched (record.js is not copied), `test_bench.cpp`, `test_pages_record.py`, CHANGELOG.

- [ ] Step 1: failing tests: `BENCHVER` present only on test runs (FITS key at most 8 characters); `meth=` in the
  `bench:` line and parsed; `match` of two test records with different `benchver` fails, equal passes, non-test
  records unaffected.
- [ ] Step 2: implement; the design's version 1 = field `NPS1`, these sequences, guiding off, the 5' rule (comment at
  `kBenchVer`: any change bumps it). Commit `feat: sky test version oafe-bench 1`.

### After t07

One final review (opus/high) on the Review Focus, one fix round, `bash tools/gate.sh` (run by a delegate, log file plus
summary), docs pass, squash to `dev`, beta tag and release (`docs/releasing.md`, the Linux gcc check before tagging).

## Bench and sky-night steps (with the user's go to flash; not in the estimate above)

- **Bench (indoors, one session, ~1.5 h with the darks):** flash the beta; Create dark frames for the six test pairs
  through the card (~37 min of darks); the start refused `notpointed` without a fix and `nodark` with a master
  removed; a result POST from the controlling phone and a refused one from a watcher; `group=bench` lists the run;
  the Worker on real iOS Safari, Android Chrome and Firefox (t05's mechanism), its measuring time on a mid-range phone
  with a real stack (target under 3 s) while STOP stays live.
- **Sky night 1:** the short test end to end at the 25 mm eyepiece, then 12.5 mm; the Centre at Dec +89 (rounds,
  convergence); star counts against the table in the design; `SKYZP` present or the repeat and "no magnitude this
  time"; the long test once (~38 min), with the tracking end tried by an LCD STOP.
- **Sky nights 2+:** the short test on other nights at the same eyepiece for repeatability; the finder position once
  (`CAMPOS`, "bright star in field").

## Amendment 2026-12-20 (user): altitude (airmass) correction

The user asked that the phone's measures take the field's altitude into account. Folded into t06 (before it starts):
- `pages/measure.js` (byte-copied to `app/`): `airmass(altDeg)` (Kasten-Young 1989) and `toZenith(mag, altDeg, k = 0.25)`
  = `mag + k * (airmass(altDeg) - 1)`; k is an estimate (0.25 mag per airmass, green), one constant to swap after the sky
  nights. Tests: airmass(90) = 1, airmass(30) ~ 1.995, toZenith(13, 90) = 13, toZenith(13, 30) ~ 13.249.
- The phone computes the field's altitude at the test's mid time from RA/Dec, the site and the clock (`app/astro.js`),
  and corrects the limit magnitude and the SQM. The result line keeps both: `lim=` / `sqm=` raw and `limz=` / `sqmz=`
  zenith values, plus `am=` (2 decimals); `am` follows the test's location mode like SKYALT (exact: as is; otherwise
  from the 10° band's middle). Comparisons (the card's "your earlier tests", m17's benchmark views when the record has
  `limz`) use the zenith values.
