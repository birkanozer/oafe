# m23-moon-sessions: design

Status: draft for the user's check (2026-12-20). Scope A of the recon draft and the user's rulings of 2026-12-20 are
settled. Marks: (user) the user's rulings of 2026-12-20, (lead) the coordinator's rulings of 2026-12-20, (ruling)
this design's own calls, open to the user's check. `plan.md` is the build plan; task numbers below are its.

## Intent

A **Moon** entry in the Camera page's session picker. The Link meters the lunar disc once, locks a millisecond
exposure at gain x1, shoots 50 or 100 binned RAW frames (or 1 with the camera button), aligns them on the disc's
centroid, stacks them and writes a JPEG made for the Moon. No dark frames, no sky meter, no guiding, no dither. The user
centres the Moon by hand (Adjust, Frame loop) (user). A Moon that is missing, cut by the frame edge or too big for the
field is refused with a reason on the page before anything is written (user). Each frame's sharpness goes into the
session text, so a later best-N % re-stack needs no new capture (user).

## Goals

1. Picker entry "Moon (x1)" with 50 / 100 shots. No dark box, no dark advice, no dither box (user).
2. A disc meter: millisecond probes at x1, a whole-line exposure ladder, locked once as Auto does (user).
3. Disc-centroid alignment in the live stack and in a re-stack, in place of the star alignment (user).
4. A Moon look for the stack JPEG: no background model, no hot fix, no stack-rule repairs, a stretch for a bright disc
   on a black sky (user).
5. Refusals `nomoon`, `moonedge`, `moonbig` from the Link and a field check on the page (user).
6. Per-frame `disc=` and `sharp=` in session.txt (user).
7. The 60 s settle stays before the first probe until the bench shows it can be shorter (lead).

## Non-goals

- No Centre-on-Moon button, no lunar tracking rate, no lucky selection now (user). BACKLOG t02 (re-centre by Centre on
  target) is dropped: a plate solve needs stars and the Moon is skipped as `solar` (`core/Frame`) (user).
- No sky meter (m18) on a Moon run: no `SKY*` cards, no `SKYERR`, no `sky:` line (lead). What the text gets instead is
  below.
- No Drive, LCD or Link-parity change: the Link never moves the mount in a Moon run.
- No phase-correlation alignment for a Moon that overfills the field: it is refused (`moonbig`).
- No master darks for the Moon: at milliseconds the dark current is ~0; only the 67 ADU pedestal remains, and the JPEG
  subtracts the median.

## Constraints from the code

- **Auto is the template** (`core/Session` `sessionAutoLock`, `hw/Session` `capture()`): a settle (`settle()` lambda,
  `cfg::kSessionSettleMs` 60 s), one probe frame measured and handed back, then the exposure is locked in the job copy,
  the run is named and its folder made only after the lock. A stop while metering leaves nothing on the card. The
  Moon follows this, with several probes.
- **The Auto meter cannot meter the Moon:** a 5 s probe saturates, and the frame median is the sky. `kSessionExpMin`
  is 10 ms and the page's Advanced form refuses below 0.01 s. `sessionTiming()` already takes 1 line (HTS / 1e7 = 284.4 us at
  HTS 2844, VTS stays at 1968: a frame every 0.56 s).
- **`sessionExpText` rounds to 1 ms** (`lround(exp * 1000)`), so a 1-line exposure prints "0". It names the run
  (`nights::runLeaf`), the master keys (`darkName`), the text head and the dark list. The phone's run-name regex
  (`app/ui.js` `NEW_RUN`, `[\d.]+s_x`) and the Link's `parseLeafInto` (digits and one dot, then `s`, `exp[16]`) take
  any decimal in seconds, so no "ms" unit in names. FITS `EXPTIME` is `%.6G`, fine at milliseconds; a re-stack reads
  it back and `sessionRestackOk` takes (0, 26] s. Today's 10 ms master is really 35 lines, 9.954 ms
  (`sessionTiming(0.01)`), printed "0.01": a branch on `exp >= 0.01` would rename it.
- **Star alignment cannot align a disc** (`stackFindStars`, `stackOffset`, `stackAlign`): it finds craters or nothing
  and falls back to zero offset, which smears a disc. The live path (`capture()`: `calibFrame` or `binnedStars`, then
  `stackOffset`/`alignFrom`) and the re-stack (`restackScan()`: `calibFrame`, `align()`) both need the disc instead.
  The stacker cannot leave a saved frame out; the capture loop can drop a frame before it is saved (the nudge and
  dither drops do).
- **`calibStarImage` subtracts a 16-cell background**, which would eat the disc: the disc is found on a plain binned
  luminance (`stackBinRow`, the 640 x 474 star image the session already holds, `kMemSessionBinned`).
- **The stack JPEG** (`colourJpeg()`, `core/Stack` `StackLook`): the `dark` switch already skips the model and hot-fix
  pass. The stretch puts the background at 12 % grey with black at -2.8 sigma, tuned for deep sky.
- **The stack rule** (`core/Calib` `calibStackRule`) spares only pixels near stars (`calibFreeMask`): on the Moon it
  would "repair" crater highlights as hot pixels.
- **The sigma clip needs the temporal sigma** that `calibFrame` measures on frames 1-2 (`run.temporalSigma`; the
  re-stack copies it). Without it `stack()` already takes `StackComb::NoSigma`: a plain mean, logged. N > 50 is two
  passes either way.
- **Guiding:** `hw/Guide` feeds `GuideAutoIn::session` from `session::lightImaging()`, which the jobs banner also reads
  (`net/Http` `jobsInputs`: not light = a dark run). So a Moon run must stay "light" there, and its skip must be a
  separate input. m21 t02 adds a skip for test runs on the same `GuideAutoIn`/`hw/Guide`.
- **Memory:** `kMemStackPsram` is the peak over every count 1..999 (`memStackPeak`), so 100 frames (two passes) need
  no new budget. The disc and sharpness work on the existing star image; the meter on `frameStats`' 256-bin histogram (exposed
  or rebuilt in `hw/Session`).
- **The Frame loop's shortest exposure is 50 ms** (`cfg::kFrameExpMin`): while centring, the Moon shows as a
  saturated disc. That is enough to centre it.
- **Field:** Moon 29.4-33.5'. Kit fields (BACKLOG reach numbers): 25 mm 107' x 92', 12.5 mm 54' x 46' (fits with
  ~7' to spare top and bottom), 12.5 mm x 2 27' x 23' (overfills). Drift at the sidereal rate ~0.55"/s: ~1.2' in a
  100-frame run at ~1.3 s a frame.

## Design

### Body and mode (ruling)

- `SessionMode::Moon`, name `"moon"` (appended after Auto). POST `/api/cam/session`
  `{"moon":true,"count":1|50|100[,"time","tz","name"]}`. The Link sets gain 1 and target `MOON`. A body with `exp`,
  `gain`, `target`, `dark`, `dither`, `stack`, `preset` or `auto` beside `"moon"` is refused (400), as Auto refuses
  its mix. `kSessionExpMin` stays 10 ms for every other path. A Moon exposure only comes from the meter.
- Count 1 is the camera button's single shot with the Moon chosen: metered, disc-checked, one frame, no alignment.

### Meter (ruling)

- After the 60 s settle (lead), up to `kMoonProbes` = 4 probes. Each probe sets the exposure, drops the two frames the
  sensor needs to take it (the `gone >= 2` rule, no second 60 s), and measures one frame.
- **Statistic:** the `kMoonMeterPx`-th brightest pixel of the 8-bit RAW frame (2000 pixels, from `frameStats`' 256-bin
  histogram). A frame percentile would miss a crescent: a 2-day crescent in the 25 mm field lights ~0.3 % of the
  pixels (~3600 stored, ~900 binned), so p99 lands on the sky. `kMoonMinPx` = 500 binned pixels = `kMoonMeterPx` / 4
  stored ones, so the statistic always lies inside an accepted disc. A crescent thinner than ~1.5 days at 25 mm gets
  `nomoon`.
- **Ladder:** whole lines, powers of two, 1..256 lines at HTS 2844 (0.28 ms to 72.8 ms), rounded down as Auto does.
  First probe 16 lines (4.6 ms). Target `kMoonTargetAdu` 200 (black 67, clip 250).
- **Step** (`moonProbeNext`): a clipped probe (statistic >= 250) goes to lines / 4 (at least 1); else lines x
  (200 - 67) / (stat - 67), rounded down to the ladder, capped at 256. The meter locks when the next value equals the
  probe's lines, after 4 probes, or at 1 line still clipped. It locks only an exposure it measured unclipped: the probe's
  own lines, else the last unclipped probe's; none (every probe clipped) refuses `nomoon` (fix round).
- The disc check (below) runs on the last unclipped probe. Nothing is named or written before it passes.

### Disc and refusals (ruling)

- `moonDisc(lum, w, h, window)` on the plain binned luminance: background = the window's 10 % point (not the median:
  at the 85 % limit the disc covers ~45 % of the window), peak = its 99.9 % point, threshold halfway between. Disc = the pixels over it: count, centroid, bounding box, and `sharp` (below).
- **Refusals**, as the run's error token (state failed, no folder, no text, as a stop while metering):
  - `nomoon`: fewer than `kMoonMinPx` lit binned pixels, or peak - background under a floor. Also with the cap on.
  - `moonbig`: the bounding box spans more than 85 % of the window's width or height. It cannot be centred to fit:
    use a longer eyepiece or no Barlow.
  - `moonedge`: a lit pixel within 2 px of the window edge. Centre it with Adjust and start again.
  - `moonbig` wins over `moonedge`.
- **The page** checks first: when the active preset's field (the page's own field size, as the chart uses) has a short
  side under 40' (34' plus the margins), the Moon entry is disabled with the reason and the field. The Link's
  `moonbig` stays the backstop (no optics set, prime mode).

### Frames and alignment (ruling)

- Each frame: `stackBinRow` into the star image, `moonDisc`, the offset = frame centroid - the reference's, as an even
  shift (`stackEvenShift`, `kCell`). The reference is the first frame that passes the disc check (frame 1 on the card). No `calibFrame`, no star search, no master, no `guide::onFrame`, no dither.
- **A bad frame is dropped before its save:** disc not found, at the edge, lit pixels outside ±25 % of the reference's, or a
  shift over a tenth of the frame (`stackConfident`'s limit). It is logged (`frame skipped: <why>`), not counted, and
  the run takes another. After 10 skips in a row the run ends `moonlost` and stacks the frames it has, as a stop with
  stack does (with no frame saved: no stack, the folder keeps its text, as any run that fails before frame 1). So
  every saved Moon frame is aligned; zero offset never smears a live Moon stack.
- **Re-stack:** reads `mode=moon` from the session text head (a key=value reader, the last value wins). It then aligns
  by `moonDisc` on a plain bin of each card frame and uses the Moon look and the stack-rule skip. A card frame that
  fails the disc check (a hand-edited card) takes the existing zero-offset rule, logged.
- **Guiding:** a Moon run is never guided or dithered. It still counts as a light session everywhere else (the jobs
  banner, the finder's busy rule, Keep centred). One skip input on `GuideAutoIn`, fed by a `session::` accessor that
  is true for a Moon run. m21's test-run skip is the same input: whoever lands second reuses it, with one accessor
  that ORs both.

### Stack and look (ruling)

- Combine: the plain mean, through the existing `StackComb::NoSigma` path (the Moon run skips `calibFrame`, so no
  temporal sigma; a clip on a background sigma would also over-reject a bright, jittering disc). No master, no bias
  subtraction, no stack-rule repairs.
- JPEG: `colourJpeg()` takes the `dark` path's skip (no model, no hot fix) and a `StackLook::moon` flag for the
  stretch. Black at the sky level (a low percentile, not the median) + 3 sigma (a black sky), white at the 99.99 % point, no midtone lift (m = 0.5,
  linear). The white balance stays grey-world. The exact curve is the bench's call (t07). It is a standalone synthetic
  test in `test_core`; `tools/stack_jpeg_proto.py` and `stack_look_fixture.py` stay the deep-sky reference and do not
  change, and the default path is byte-identical.
- **Sharpness** (per frame): over the disc's lit pixels on the binned luminance, the mean squared 4-neighbour Laplacian
  divided by the squared disc mean. It is scale-free, so the exposure and haze barely move it, and a blurred frame
  scores lower. 4 significant digits. Only the order matters: a later best-N % re-stack ranks by it. Limit: the binned
  luminance is ~5" a pixel at 12.5 mm, coarser than the seeing it ranks; the frames are kept, so a later re-stack can
  recompute it on stored pixels.

### Names and formats

- **Exposure text (ruling):** `sessionExpText` writes up to 5 decimals below 10 ms (`lround(exp * 1e5)`, trailing zeros
  dropped) only when `lround(exp * 1000) < 10`, so every value that printed "0.01" or more today (9.954 ms included)
  keeps its bytes. 1 line "0.00028", 16 lines "0.00455", 32 lines (9.1008 ms) "0.0091", 64 lines "0.018".
- **Run name:** `MOON_<exp>s_x1_n<count>_<yyyymmddhhmmss>` (no "auto" prefix: the target says it), e.g.
  `MOON_0.00455s_x1_n100_20261229213000`, in `NIGHTS/<night>/RAWS/` with `STACKED/<base>.jpg` as every light run.
  Within `kLeafMax`; both name parsers take it unchanged.
- **session.txt head:** `mode=moon`, `type=light`, `target=MOON`, `exposure`/`exposure_set`/`exposure_locked` as Auto;
  new `exposure_lines=<n>`, `moon_probes=<lines>:<stat>/<lines>:<stat>/...` (each probe's lines and its 2000th-pixel
  ADU), `disc=<cx>,<cy>,<n>` (the check's centroid in stored-frame px 1280 x 948, lit binned pixels). No probe_median.
- **Frame lines:** the usual `NNNN t=... sat=...` line, with `stars=0` and the offset, plus ` disc=<cx>,<cy>,<n>
  sharp=<s>`. A skip: `frame skipped: nodisc|edge|size|shift`.
- **Tail, in place of the sky meter (lead):** one line `moon: frames=<saved> skipped=<n> sharp=<min>/<median>/<max>
  disc_n=<median>`. No `sky:` line: the phone's `skyOfText` and m22's measured-sky offer pass over Moon runs.
- **FITS:** frames as any light frame (`OBJECT 'MOON'`, `IMAGETYP 'LIGHT'`, `EXPTIME` %.6G, `OAFEVTS`, pointing and
  site as the location setting allows). Stack: no `SKY*` cards, `STACKCNT`, the HISTORY lines "moon: disc centroid
  alignment, <n> frames, <k> skipped" and the combiner's "plain mean ...; repairs off (moon)". No new FITS key.
- **Status JSON:** `"mode":"moon"`, `exp` 0 while metering, then the locked seconds, `"skipped":<n>` (Moon only). Error tokens `nomoon`,
  `moonedge`, `moonbig`, `moonlost`. `sessionDarkAdvice` is false for Moon.

### UI

```
Imaging session
  Preset [ Moon (x1)          ▾ ]   ... 10 s x2, 20 s x4 · no dark yet, Auto x2, Auto x4, Moon (x1)
  Shots  [ 50 ▾ ]                   Moon: 50 / 100 (stored apart from the 10 / 20 choice)
  Exposure metered on the Moon at the start · no dark needed · about 8 min · 0.1 GB
  [Start]  [Advanced]
Running:  Moon · metering …   →   Moon 4.55 ms x1 · 37 / 50 · 1 skipped
Refused:  No Moon in the frame: point at it (Adjust) and start again.
Disabled: Moon (x1): the field is too small (27′ × 23′, needs 40′): use a longer eyepiece or no Barlow.
```

- Moon hides the dither box and never opens the dark box or asks `keepLater({advice})`. The exposure is shown in ms.
  The time line uses ~1.3 s a frame (save, no master) plus the stack model (`ses.js`: 5 s a frame, 120 s fixed).
- Text keys in all five `app/lang/*.js`, the four errors in each `errors` table. Turkish writes "mag" if magnitude
  ever appears (lead). `help_sesMoon`: centre first, the 60 s wait, no dark needed, best near the terminator.

## Safety

- Nothing moves: no GoTo, no Centre, no guide pulse, no dither. STOP is untouched; a mount STOP does not end the
  session, as for every session.
- The meter's exposure is bounded (1..256 lines); the body cannot set it. Every other path keeps the 10 ms floor.
- Card: `sessionFitsCard` as for every session (100 frames ≈ 240 MB + the stack). Refusals write nothing.
- The Link does not check that the bright disc is the Moon. Pointing near the Sun is the Drive's existing refusal and
  the user's filter; the wiki says so.

## Tests

- **`test_core` (native):** `core/Moon`: the ladder rounding; a clipped probe to lines / 4; the lock rule; 1 line
  still clipped refuses (nothing measured unclipped); the statistic from a histogram. `moonDisc` on synthetic discs: full disc (centroid within 0.5
  px), a 2-day crescent at the 25 mm scale (found, metered), a disc touching the edge (`edge`), a disc over 85 %
  (`big`), an empty frame and a cap-on frame (`nomoon`), and a blurred disc scoring lower sharpness than the sharp one.
- `core/Session`: the Moon body verdict (accepted forms, each forbidden key, counts 1/50/100 only); `sessionExpText`
  byte-identical on the existing table, 0.009954 (today's 10 ms master, "0.01") and 0.0105, plus the sub-10 ms values; `sessionId` for a Moon run; the text
  head's Moon keys; `sessionDarkAdvice` false; status `"mode":"moon"`; the `mode=moon` reader.
- `core/Stack`: the Moon look on a synthetic disc: the sky at most 5 grey, the brightest disc pixels at 240 or more,
  the stretch monotonic; the default path unchanged (the existing fixture test).
- **Self-test (`-DOAFE_SESSIONTEST`):** one Moon start with the cap on ends `nomoon` and leaves no folder.
- **Page:** `check_app_text.py`, `test_app_bundle.py`; a browser check on `tools/wiki_shots/serve.py` with a mock Moon
  status (picker, shots, the field-too-small state, a refusal).

## Docs

- Wiki: Camera-and-Imaging (a Moon section: centre first, the meter, 50/100, no dark, the refusals, best near the
  terminator), Field-Reference (picker row, shots; re-render with `tools/wiki_shots/run.sh`), Files-and-Sessions or
  Images-and-Sessions (the Moon text keys, the run name), FAQ (why no dark and no sky value for the Moon).
- `firmware/link/CLAUDE.md`: `core/Moon` in the layout, the `Session` line (Moon mode), the imaging-session trap (a
  Moon run is never guided, no sky meter, drops bad frames). `CHANGELOG.md`; BACKLOG m23 rewritten to this design.

## Order and estimate

- Tasks (`plan.md`): t01 `core/Moon` ∥ t02 `core/Session` Moon mode ∥ t03 `core/Stack` Moon look; then t04
  `hw/Session` and `hw/Guide` wiring ∥ t05 the page; t06 docs; t07 bench; t08 Moon night.
- **About 3.5 h elapsed** (wave 1 ~1 h, wave 2 ~1.5 h, docs ~0.3 h, review and one fix round ~0.5 h), plus ~1 h gate
  and release. Bench and Moon night separately. The beta ships before the Moon night (lead).
- **Against m21 (lands first):** m21 changes `SessionStart` (bench, loc), `capture()`'s run start (the `bench:` line),
  `stack()`'s location and sky sites, `GuideAutoIn` and `hw/Guide` (the test-run skip), a `hw/Session` SKYERR
  accessor, the Camera page (`app/cam.js`/`index.html`, its Sky test card), `app/lang/*`, wiki, CHANGELOG. m23 edits
  the same struct, the metering block and frame loop of `capture()`, the sky call in `stack()`, the same guide input
  and the session card. **Order: m23 branches off `dev` after m21 has landed** (rebase on lang files only). If it must
  start sooner, branch off `dev` and merge `dev` before t04 and again before the gate; t01-t03 are pure `core/` and do
  not conflict.
- **Against m22:** m22 t05 adds a ready-made first option and its Start path to the same picker in `app/ses.js`, and
  m22 owns `tr.js` first ("mag"). **Against m27:** the Camera page (its Measure sky button) and `app/lang/*`. Whoever
  lands second merges `dev` before its gate.

## Bench steps (t07, with the user's go to flash; no Moon needed)

1. Cap on, Moon kind: `nomoon` within ~65 s, no folder, no text.
2. A bright disc target (a backlit hole or a white disc in daylight across the room): 1, 16 and 256-line exposures
   accepted by the sensor (`exposure_lines`, EXPTIME), the meter converges in at most 4 probes, `moonedge` when moved
   to the edge.
3. A 100-frame run: frame period with the save, two-pass stack time and peak PSRAM against the page's time line.
4. Whether the black level is stable at ms exposures after a short settle (the case for shortening the 60 s later).

## Moon night (t08)

- Real exposures at 12.5 mm and 25 mm, 50 vs 100 frames, the Moon look on a real stack, the sharpness spread, and the
  drift over a 100-frame run.

## Left to the builder

- The peak floor, the sharpness normalisation details, the 99.9 % point's exact form (each with its test).
- The page's field source and the 40' figure's rounding; the ms format on the page; how the shots select swaps.
- Whether the stack-rule skip is a flag on the rule run or an all-free mask, whichever is smaller.

## Open for the user

1. 85 % of the field for `moonbig`, and the page's 40' field minimum: 12.5 mm alone passes, 12.5 mm x 2 does not.
2. Linear Moon look (no midtone lift) until the Moon night, or a mild gamma from the start.

## Rulings on the draft's open questions (main loop, 2026-12-20)

- `moonbig` at 85 % of the field and the page's 40' minimum field stay as drafted; the Moon night may move them.
- The Moon JPEG is a plain linear stretch until the Moon night shows whether a gamma helps (one constant).
