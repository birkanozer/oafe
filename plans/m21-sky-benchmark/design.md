# m21-sky-benchmark: design

Status: approved by the user 2026-12-20, with the rulings of that day (section "User rulings of 2026-12-20"). Plan:
`plans/m21-sky-benchmark/plan.md`.

## Intent

A **standard sky test** (user 2026-12-20): one fixed field and one fixed sequence, the same on every rig. It shows a user
what to expect from their rig, lets them compare cameras and optics, and shows how one rig changes over time. The
results feed the image database (m26). More sky fields may join later.

## Goals

1. **Short test (the standard):** a GoTo to the field, a plate solve and Centre, then 10 x 10 s at gain x2 (the `10x2`
   preset), stacked. Shooting and stacking take about 4.5 min (the picker's time model, `app/ses.js:18`, :59); the whole
   test takes about 6 min with the GoTo, the download and the measuring.
2. **Long test (optional, marked as such):** the six default Frame presets as m22 sets them (`10x2,10x4,20x2,20x4,
   25x2,25x4`, `core/Darks.cpp` `kDefaultText`; user 2026-12-20), 10 frames each (the picker's default), each with its
   master dark. About 35 min of shooting and stacking (`app/ses.js` model), ~38 min in all.
3. **Field:** north only for now, in the North Polar Sequence area: it never sets, has no single bright star and stays
   at a near-constant altitude. The southern field (the σ Octantis area) comes with m24.
4. **The Link shoots on its own:** from the first exposure, the test survives a phone that disconnects, locks or closes
   the page, as sessions already do.
5. **The phone measures** with m17's `measure.js`, the one implementation for Pages, the phone and m26. It downloads
   each stack FITS, measures it, shows the result and sends it back. The Link writes it beside the session on the card.
6. **Location:** asked before each test, default "Latitude only". The choice holds for that test only; the global
   setting is unchanged.
7. Results beside the user's earlier tests from the card (and m26's expectation later); an `oafe-bench 1` version card
   added as the last task (user).

## Non-goals

- No southern field (m24) and no other targets yet. No measuring on the Link.
- **No measures in the FITS or EXIF.** BACKLOG t04 said "in the FITS", but the stack is written before the phone
  measures, and its header could only change in a second pass (m18 design). The result goes into the session text.
  m26 and the compare page get the same numbers by running the same `measure.js` on the FITS.
- No guiding test (guiding is off for the test), no mount check (m20), no Screen Wake Lock (Rulings).

## Approaches

- **A. The phone measures (chosen, user 2026-12-20).** The Link shoots, stacks and runs m18's sky meter as for any light
  session. The phone runs `measure.js` on the stack. One implementation, no new Link memory, an instant result.
- B. The Link measures in C++: rejected. It is a second implementation to keep equal, and needs RAM that sessions
  already contend for (`core/MemBudget`).
- C. Pages only (the user uploads the stack): rejected. No instant result, and nothing written back to the card.

## Constraints and facts (from the code)

- **Sessions:** `start()` (`hw/Session.cpp:3538`) needs no lease. `SessionStart` (`core/Session.hpp:35`) holds exposure,
  count, gain, target, time, mode, `tz`, `name` and `dither`. Create dark frames (`hw/Darks`) runs a batch of sessions
  that keeps the camera between them with `holdBegin`/`holdEnd` (`hw/Session.cpp:3619`, :3649); Cancel ends the batch.
  A mount STOP does not end a session.
- **Sky meter (m18):** `SKYMAG` needs a matching master dark (else `nodark`) and 8 matched stars (else `fewstars`).
- **Moves:** after any GoTo ends, the automatic Centre runs unless `autoCentreSkip` (`core/Frame.cpp:368`) says `off`,
  `finder`, `nocam`, `session` or `busy`. A Centre aims by adding the RA/Dec error to the mount position (`centreAim`,
  `core/Frame.cpp:190`): 1' tolerance, 3 rounds, 3 deg cap (`include/BridgeConfig.hpp:212-214`). It never syncs, so
  afterwards `:GR#/:GD#` read the aim, not the field (`centreTargetOf`, `core/Frame.cpp:197`).
- **Drive:** `:MS#` refuses a GoTo without clock, site or home, near the Sun, or below `minalt` (-10..30 deg, default 0;
  `docs/lx200-extensions.md:434-457`). `calculateRAandDECSteppers` (`firmware/drive/src/Mount.cpp:5139`) flips when the
  target lies outside -5 h..+7 h of home (north; `RA_LIMIT_LEFT/RIGHT`, `boards/OAFE_COMMON/oae_mechanics.hpp`), so
  every hour angle is reachable. Tracking stops at `RA_TRACKING_LIMIT` 6.75 h. A GoTo that lands near +7 h unflipped
  can leave only minutes of tracking.
- **Guiding near the pole:** RA rates follow cos(DEC), capped at 60 deg (`core/Guide.cpp:845`). A calibration there
  fails `nora` (`core/Guide.hpp:64`).
- **Location** is read in four places: the run's site cards, its text and the EXIF GPS through `s.job.site`
  (`hw/Session.cpp:2903`); the sky meter's `SKYALT` vs `SKYALTB` choice (:1488, `core/Sky.hpp:35`); a re-stack's site
  (:1119); and a re-stack's sky copy (:1830). A re-stack filters again with the global mode, which can only narrow
  (`core/Optics.hpp:80-81`).
- **Stack FITS:** 1280x948 float32 GRBG with a two-block header, ~4.86 MB (`hw/Session.cpp:131`). At ~390 KB/s
  (decision 2026-12-07) `GET /api/cam/file` (`app/images.js:14`) takes about 13 s.
- **Phone page:** one bundled script, inline in `index.html`. `app_bundle.py` refuses imports from outside `app/`
  (`firmware/link/tools/app_bundle.py:201-206`) and any `.js` the page does not import (:450-452), so there is no
  separate Worker file. The bundle is a module registry that ends with `__oafe_req(<entry>)` (:350), so the same text
  can start another module when it runs as a Worker. A dry run bundled m17's `measure.js`, `fits.js` and `imgcore.js`
  cleanly: 25.9 KB raw, 9.8 KB gzip. `measure.js` imports nothing.
- **m17's measure options** (unit, bias, `satLevel`, `zp` only for `SKYMETH = oafe-sky 1`, `PIXSCALE`, `EXPTIME`) are
  worked out in `pages/compare.worker.js:124-139` (the `measure` case), outside `measure.js`.
- **Darks API:** `hw/Darks` checks and runs the user's Frame presets list, or one pair (`{"exp","gain"}`); the card is
  read by its own task, never the httpd task. Each check waits its turn (four at most).
- **Card writes:** every POST except `/api/prime`, `/api/stop` and the signed upload needs the controlling phone
  (`core/Prime.cpp:118`). Text lines go through `appendText` (`hw/Session.cpp:309`). The layout scan reads run folder
  names only (`core/SdCheck.cpp:140-162`). FITS keys are at most 8 characters.
- **Field stars:** Tycho stars from a `stars.bin` were counted inside the circle inscribed in each kit eyepiece field.
  m18's feasibility model at 10 s x2 gives the saturation / SNR 10 / detection limits: 25 mm VT 9.0 / 10.2 / 10.8,
  12.5 mm 9.9 / 10.9 / 12.0. A grid of centres with Polaris at least 95' away was searched. Not measured on the sky.

  | Centre (J2000) | Polaris | 25 mm sat / usable / detected | 12.5 mm sat / usable / detected | 8 mm, VT <= 12 |
  |---|---|---|---|---|
  | the pole | 44' (inside the 25 mm field) | 3 / 10 / 22 | 2 / 1 / 6 | 2 |
  | **RA 12h40m, Dec +89.0** | **101'** | **2 / 10 / 21** | **3 / 8 / 18** | **7** |
  | RA 8h40m, Dec +88.5 (best smaller count) | 102' | 1 / 11 / 25 | 3 / 9 / 18 | - |

  The whole field rectangle holds about 1.5 times these counts. `SKYZP` is borderline at 12.5 mm and at risk at 8 mm.
  `measure.js` finds its own stars, so the star count, FWHM, background, noise and the limit in ADU/s work at every
  eyepiece. Only the limit as a magnitude needs `SKYZP`.

## Design

### Field and sequence

- **Field `NPS1`: RA 12h40m, Dec +89°00' (J2000).** Polaris is 101' away, outside the 25 mm kit field
  (half-diagonal 70') with 31' to spare. Within 53' the brightest star is VT 8.8, with VT 6.5 and 7.1 only in the far
  corners. It has the most usable stars of the grid within one star of the best (8h40m +88.5, which holds a VT 7.1 star
  nearer the middle). The field is fixed in J2000, and the phone precesses it for the GoTo (`app/astro.js` `precess`).
  Its altitude is the latitude ±1°.
- **Target name `BENCH-NPS1`** (`nights::targetOk`): it becomes the run's folder name and FITS `OBJECT`, so test runs are
  found without an index.
- **Short:** Preset 10 s x2, count 10. **Long:** 10x2, 10x4, 20x2, 20x4, 25x2, 25x4, count 10 each (user 2026-12-20).
  These are fixed in the test (a table of its own, equal to m22's new default), never the user's edited presets list.
- **Too few stars for a zero point (user 2026-12-20):** when the short test's stack ends with `SKYERR fewstars`, the
  Link repeats the 10 x 10 s x2 session once, at once and on its own (+4.5 min). The second run is the result. If it
  also has too few stars, the result is recorded without magnitudes: the limit in ADU/s, flagged "no magnitude this
  time" (`limmag` null). The first run's `bench:` line ends `end=retried`, so it is never offered as an unmeasured
  test. The long test does not repeat (it is already ~35 min); a preset without `SKYZP` gets the same
  flag.
- **Guiding and dither are off** for test sessions: a `bench` flag on the session start makes `GuideAuto` skip them. At
  Dec +89 an RA error drifts the field 0.26"/s at most.

### Run

1. **Checks on the phone, before anything moves:** the controlling phone; home, date and time, site (`:XU#` fields
   15-17); a northern site (south: "comes with m24"); latitude 20° or more (a warning below 35°: haze and extinction);
   `stars.bin`; the optics set (`noscale`); the masters (Darks); no session, dark run, solve or autofocus running.
2. **The location prompt:** Off / Approximate / Latitude only (default) / Exact, for this test only.
3. **GoTo and Centre, with the phone there:** an ordinary GoTo (no new move path on the Link), then the automatic
   Centre's result, or a Centre with a lease when it is off. The page says "Keep the page open until the shots start
   (about 1 min)".
4. **`POST /api/cam/bench {"test":"short"|"long","loc":"off"|"fuzzy"|"lat"|"exact","time","tz"}`.**
   The Link checks the pointing itself: its last solve (a Centre round or a solve) is under 2 min old, no client move
   or GoTo came since (`movedSince`, `hw/Solve.cpp:747`), and the frame centre (J2000) is within 5' of `NPS1`.
   A Centre that ended `rounds`/`diverging` close by passes (near the pole `centreAim`'s linear step may converge
   slowly); otherwise `notpointed`. It starts the sessions as a held batch (the `hw/Darks` pattern: `holdBegin`, one
   `start(q, chain=true)` per preset, `holdEnd`). Refusals: `busy`, `notpointed`, `nodark` and every session refusal.
   The master check reads the card in the batch's task (`hw/Darks` rule), so `nodark` arrives in the batch state
   (`GET /api/cam/bench`), before the first exposure. Cancel is the session's (`{"stop":true}`) and ends the batch.
5. **From the first exposure the Link runs alone,** with no lease; each session ends with m18's sky meter and its stack,
   unchanged. **Tracking lost mid-batch** (`:XU#`: an LCD or client STOP, the tracking limit) ends the batch: its
   text gets `bench: ... end=tracking` and the phone marks the result "not a standard result".
6. **Measuring:** when the batch ends, an open phone (or one opened later) downloads each stack, measures it in a
   Worker and shows the result; the controlling phone saves it. Meanwhile the page says "Keep the phone on and this
   page open: about 20 s per stack".
7. **`GET /api/cam/bench`:** the batch state for a page that opens late: `{state:
   "idle|checking|shooting|done|failed", test, try, sessions: [ids], end, err}`.

### Darks

- The test needs each preset's master at the current temperature step (`pickMaster`). Without one, `SKYMAG` is
  `nodark` and the test is not comparable.
- **The page refuses the start and offers Create dark frames for the missing presets (user 2026-12-20).** `hw/Darks`
  gains `"bench":"short"|"long"` on its check and its start: the test's fixed pairs instead of the user's list, which
  stays unchanged. The cap must go on, so the darks cannot run unattended inside the test. The Link's own `nodark`
  refusal stays as the guard.

### Location for one test

- `SessionStart` gets `loc` ("unset" = the global setting), used at all four read sites above in place of
  `optics::location()`. The session text records it in its `bench:` line.
- At this field the altitude is the latitude, so a test with `off` writes neither `SKYALT` nor `SKYALTB`, and its `sky:`
  line carries no `alt=`/`altb=`. A re-stack filters with the narrower of the run's `loc` (from the `bench:` line) and
  the global mode, so a test made with `off` or `lat` never gains a site value.
- The prompt says that Latitude only and Approximate carry the latitude in any case.

### Measuring on the phone (one implementation)

- **t01:** the option code (`compare.worker.js:124-139`) moves into `measure.js` as the pure
  `measureFile(cards, image, { bayer, max })` (the compare page's override and prepared maximum; defaults for the
  phone). The compare Worker, the phone and m26 all call it.
- **Copies in the page:** `app/measure.js`, `app/fits.js` and `app/imgcore.js` are byte copies of the `pages/` files; a
  gated test in `tools/tests` fails when they differ. Simpler than `app_bundle.py` importing from `pages/` (bundler,
  fingerprint, plain-module serving of `app/`) or a shared folder (`pages.yml` too). ~9.8 KB gzip on every page load.
- **Measuring runs in a Worker (user 2026-12-20; ruling 11 overruled),** so the docked STOP never freezes. No new
  served file: the page starts the Worker from a Blob URL of its own inline bundle text, and the bundler's last line
  requires the worker module (`app/measwork.js`: parse the FITS, `measureFile`, post the result) instead of the entry
  when it runs in a `WorkerGlobalScope`. The FITS bytes go to the Worker as a transferred buffer. m17's target is
  under 2 s per stack on a desktop; the phone UI task times it on a mid-range phone.

### Results

- **On the card:** one line appended to the run's text, `bench result: stars= fwhm= fwhmpx= bg= noise= snr= lim=
  limmag= meas=oafe-measure 1`: the keys of m17's record `meas` part (`pages/record.js`), so `recordOf` rebuilds the
  whole record from the FITS cards plus this line. No JSON file (a new file kind for `runFile`, the lists and
  deletes). Stack again keeps the line; a new measure appends a newer one, and the last wins, as with `sky:`.
- **`POST /api/cam/bench {"result":{"night","id","meas":{...}}}`** (the start's route, so two handlers, not three:
  `max_uri_handlers` 56 with 48 used), controlling phone only (the default POST rule). The
  night is sent (a leaf does not give it). The Link builds the path by `nights` rules, needs a `BENCH-` run with a
  `bench:` line, accepts only the fixed keys as finite numbers in range (or null), formats the line itself and caps the
  body at 512 B.
- **`GET /api/images?group=bench[&offset=&limit=]`:** test runs across all nights, newest first, paged like the other
  groups (`core/Files.hpp:112`), each with its `bench:` and `bench result:` lines and optics label (the tree is the
  index, decision 2026-12-11). Rows with no result are the **unmeasured tests**, offered the next time the page opens.
- **On the phone:** the result beside the user's earlier tests, with the same optics preset and camera position marked.
  Once m26 exists, also the database's median and spread (m17 view 1).

### Phone page

- A **Sky test** card on the Camera page: Short (standard, ~6 min) or Long (optional, ~38 min), the checks with their
  reasons, the location prompt, Start, progress (the sessions' own lines), Cancel, then the results and earlier tests.
  Five languages; the Turkish word for magnitude is "mag" (user 2026-12-20; m22 renames the existing "kadir"
  strings). A wiki section in `Camera-and-Imaging.md`.

### Versioning (last task, user)

- `BENCHVER = 'oafe-bench 1'` in the test runs' frames, stacks and EXIF UserComment; `meth=oafe-bench 1` in the
  `bench:` line. Version 1 = field `NPS1`, these sequences, guiding off, the 5' rule; any change bumps it.
  `pages/record.js` carries it, and m17's matching (and m26) compare tests within one version only.

## Safety

- **No new move path.** The GoTo is the phone's ordinary one (every `:MS#` check, the arbiter, prime). The Centre is the
  existing one. The Link's test run never moves the mount.
- A STOP during the GoTo or Centre ends the start. A STOP during the shots ends the batch (`tracking`).
- **Measuring never blocks the page:** it runs in a Worker, so the docked STOP answers at once throughout. A Worker
  that fails to start (or throws) gives "could not measure" and the stack stays an unmeasured test; the page never falls
  back to measuring on the main thread.
- **A field the mount cannot reach** (a user-shortened `raphys`): the slew stops at the ring end, then the Centre fails or
  the Link refuses `notpointed`. Nothing is shot at the wrong place.
- **The result POST** is untrusted input: fixed keys, numbers only, the Link's own path and format, a size cap.

## Rulings (approved by the user 2026-12-20)

1. The phone does the GoTo and Centre (~1 min); the Link runs alone from the first exposure (a Link GoTo from idle
   waits for m27's move gate and limit check).
2. Field `NPS1`, RA 12h40m Dec +89° (J2000), 101' from Polaris; not the pole (Polaris inside the 25 mm field).
3. The test's own fixed pairs (equal to m22's new default), never the user's list; guiding and dither off; tracking
   lost mid-batch ends the test (`tracking`).
4. Refused below 20° N, warned below 35° N; south refused until m24.
5. Pointing: the Link's last solve within 5' of the field, under 2 min old, no move since. No solve, no test.
6. Finder position allowed, recorded as `CAMPOS`, compared only with finder tests; a solve showing a star brighter than
   VT 3 (Polaris in a wide field) marks the result "bright star in field".
7. The result is a session text line in m17's `meas` keys: no JSON file, no FITS card for the measures.
8. Byte copies of `measure.js`, `fits.js`, `imgcore.js` in `app/`, gated; the options move into `measureFile`.
9. Unmeasured tests (closed page, lost link) are offered again at the next page open (`group=bench`).
10. No Screen Wake Lock: it needs a secure context and the page is plain HTTP (D1); the page asks in text.
11. ~~Measuring on the main thread~~ Overruled by the user 2026-12-20: measuring runs in a Worker from the page's own
    bundle (Blob URL), so STOP never freezes.
12. Results beside the user's earlier tests; m26's expectation once m26 exists.
13. Only the controlling phone saves a result; a watching phone measures and shows it.
14. A test with location `off` carries no altitude (here it would give the latitude).
15. Versioning last (user): `BENCHVER`, `meth=oafe-bench 1`.
16. Branch off `dev` now (m17 merged in v0.22.0-beta.10), in its own worktree; m21 may run in parallel with m22 and
    m27, and whichever lands second merges `dev` in (conflicts listed in the plan).

## Order and estimate

About 6 h of agent work, **~4.5 h elapsed** with the parallel tasks, plus ~1 h gate and release (m16-m18 took ~2-3 h
each). Tasks and their order are in `plan.md`: `measureFile` and the `app/` copies; the Link batch; the result route and
`group=bench`; the Worker; the Sky test card; versioning last (user). Bench and sky-night steps are listed separately
there and need the user's go to flash.

## User rulings of 2026-12-20

1. **Missing master dark:** the start is refused and the page offers Create dark frames for the missing presets only.
2. **Too few stars for a zero point:** the short batch repeats once on its own; if it still has too few, the result is
   recorded without magnitudes (ADU/s, "no magnitude this time").
3. **Measuring in a Worker** (ruling 11 overruled): a Blob URL from the bundled code, no new served file; the docked
   STOP never freezes.
4. **Long test = the six new default Frame presets** m22 sets (`10x2,10x4,20x2,20x4,25x2,25x4`), replacing the old four;
   no field users, no migration. The short test stays 10 x 10 s at x2.
5. **Turkish "mag"** for magnitude (not "kadir"); m22 renames the existing strings; m21's `tr.js` text uses "mag".
6. **Versioning** (`BENCHVER 'oafe-bench 1'`) stays the last task.

## Left to the builder

- The card layout, progress texts, page size of `group=bench`, the ranges of each result key.
- How `GuideAuto` reads the `bench` flag, and how the phone waits for the automatic Centre.
- The "bright star in field" check at the finder.
