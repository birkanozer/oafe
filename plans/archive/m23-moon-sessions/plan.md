# m23 Moon sessions: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a Moon entry in the Camera page's session picker. The Link meters the disc at x1 in milliseconds, shoots
50/100 binned RAW frames, drops the frames whose disc it cannot see whole, aligns on the disc centroid, stacks with a
Moon look and logs each frame's sharpness. Missing, edge-cut or oversized Moons are refused with a reason.

**Architecture:** a pure `core/Moon` (meter step, disc, sharpness) and `SessionMode::Moon` in `core/Session` (body,
exposure text, names, text keys); a `StackLook::moon` stretch in `core/Stack`; `hw/Session` wires the probes, the
refusals, the frame drops, the disc alignment (live and re-stack) and the skips (sky meter, master, stack rule,
guider, dither); `hw/Guide` gets one skip input; `app/ses.js` gets the picker entry.

**Tech Stack:** ESP32-S3 Link firmware (C++17, GoogleTest host tests in `firmware/link/test/test_core`), phone page
`app/` (plain ES modules, five languages).

**Spec:** `plans/archive/m23-moon-sessions/design.md` (draft of 2026-12-20; user scope A and rulings settled, the design's own
rulings open to the user's check).

Branch `feature/m23-moon-sessions` off `dev` **after m21 has landed**, worktree `.claude/worktrees/m23-moon-sessions`.
One commit per task. If it starts sooner: t01-t03 are pure `core/` and may start at once, but merge `dev` before t04
and again before the gate.

- Sizes: S ≈ 0.5 h, M ≈ 1 h, L ≈ 1.5 h of agent time (m16-m18 took ~2-3 h elapsed each).
- Order: (t01 ∥ t02 ∥ t03) → (t04 ∥ t05) → t06 → review → gate, squash to `dev`, beta tag and release (release per
  milestone; the beta ships before the Moon night). t07 bench and t08 Moon night after.
- **Estimate: about 3.5 h elapsed** (wave 1 ~1 h, wave 2 ~1.5 h, t06 ~0.3 h, review and one fix round ~0.5 h), plus
  ~1 h gate and release.
- Single owners: `core/Session.*` t02 only; `core/Stack.*` t03 only; `hw/Session.*`, `hw/Guide.cpp`, `core/Guide.*`
  t04 only; `app/*` and `tools/wiki_shots/serve.py` t05 only; `docs/wiki/*`, `firmware/link/CLAUDE.md`, `CHANGELOG.md`
  and BACKLOG t06 only.
- **Against m21/m22/m27:** m21 changes `SessionStart`, `capture()`'s start, `stack()`'s sky and location sites,
  `GuideAutoIn`/`hw/Guide` (its test-run skip) and the Camera page. m22 t05 adds its ready-made option to the same
  picker in `app/ses.js`. m27 adds its Measure sky button to the Camera page and keys to `app/lang/*`. The second to
  land merges `dev` before its gate. If m21's skip input exists, t04 reuses it.

## Global Constraints

- Read `CLAUDE.md` and `firmware/link/CLAUDE.md` (Rules and traps in full) first. No Drive change. No personal
  details in tracked files. Never flash; never modify `.venv`.
- New logic goes to `core/` first with a host test; `hw/` only wires it.
- `sessionExpText` keeps its bytes for every exposure with `lround(exp * 1000) >= 10` (today's 10 ms master is
  9.954 ms, "0.01"). `kSessionExpMin` stays 10 ms for every non-Moon path. A
  Moon exposure only comes from the meter (1..256 lines).
- A Moon run never moves the mount: no GoTo, Centre, guide pulse or dither. It still counts as a light session for
  the jobs banner, the finder's busy rule and Keep centred (`session::lightImaging()` unchanged).
- Nothing reaches the card before the disc check passes (no folder, no text): a refusal is as a stop while metering.
- Every saved live Moon frame is aligned: a frame whose disc fails is dropped before its save.
- The default (non-Moon) paths are unchanged: star alignment, the stack rule, the sky meter, `StackLook`'s output (the
  existing fixture test).
- Text keys in all five `app/lang/*.js` (`tools/check_app_text.py`). Turkish says "mag", never "kadir".

## Review Focus

1. Refusals: cap on → `nomoon`, disc at the edge → `moonedge`, disc over 85 % → `moonbig` (wins over `moonedge`); none
   leaves a folder, a text or a status `dir`. Test in t01 (disc verdicts), t04 (self-test case).
2. Frame drops: a frame without the whole disc, with lit pixels outside ±25 % of frame 1's or a shift over a tenth
   of the frame is not saved; 10 in a row end the run `moonlost` with the frames so far stacked; `frames_saved`
   counts only saved frames. Test in t04 (the drop verdict is a pure function in t01).
3. `sessionExpText` gives the same bytes as before whenever `lround(exp * 1000) >= 10` (the existing table and
   0.009954, the real 10 ms master), 5 decimals only below; Moon run names parse in `parseLeafInto` and the page's
   `NEW_RUN`. Test in t02.
4. A Moon run is not guided or dithered while "Guide automatically" is on at the eyepiece and the mount tracks, and the
   jobs banner shows it as a light session, not a dark run. Test in t04 (`GuideAuto` host test with the skip input).
5. A re-stack of a Moon run reads `mode=moon` and aligns by the disc, with the Moon look and no stack rule; a re-stack
   of any other run is unchanged. Test in t02 (the reader) and t04.
6. The meter on a 2-day crescent at the 25 mm scale locks below clipping, and the statistic does not land on the sky.
   Test in t01.
7. The Moon body refuses every forbidden key and any count but 1/50/100. Test in t02.

---

### t01 `core/Moon`: meter, disc, sharpness (M, opus/high; parallel with t02, t03)

**Files:** create `firmware/link/src/core/Moon.hpp/.cpp`, `firmware/link/test/test_core/test_moon.cpp`.

**Produces (contract; t04 consumes):**
- `constexpr int kMoonProbes = 4, kMoonFirstLines = 16, kMoonLinesMax = 256, kMoonTargetAdu = 200, kMoonMeterPx =
  2000;` black `kAutoBlackAdu`, clip `kAutoSatAdu` (from `core/Session.hpp`).
- `int moonMeterStat(const uint32_t hist[256])`: the ADU of the `kMoonMeterPx`-th brightest pixel.
- `struct MoonStep { int lines; bool locked; };`
  `MoonStep moonProbeNext(int lines, int stat, int probesTaken)`: the ladder (powers of two, rounded down, 1..256),
  clipped → lines / 4 (>= 1), locked when the next equals `lines`, at `kMoonProbes`, or at 1 line clipped.
- `struct MoonDisc { float cx, cy; int n; int x0, y0, x1, y1; bool found, edge, big; float sharp; };`
  `MoonDisc moonDisc(const uint16_t *lum, int w, int h, int wx0, int wy0, int wx1, int wy1)`: the window median as the
  background is the window's 10 % point (not the median), the 99.9 % point the peak, half between the threshold;
  `found` needs `kMoonMinPx` (500 = `kMoonMeterPx` / 4: the meter's pixels always lie in an accepted disc) lit binned
  pixels and a peak floor; `edge`: a lit pixel within 2 px of the window; `big`: the box over 85 % of the window either way;
  `sharp`: mean squared 4-neighbour Laplacian over the lit pixels / the squared lit mean.
- `const char *moonRefusal(const MoonDisc &d)`: nullptr, `"nomoon"`, `"moonbig"` (before edge), `"moonedge"`.
- `const char *moonFrameSkip(const MoonDisc &ref, const MoonDisc &d, int binW, int binH)`: nullptr, `"nodisc"`,
  `"edge"`, `"size"` (n outside ±25 % of ref), `"shift"` (over a tenth of binW/binH, as `stackConfident`).

- [ ] Step 1: failing tests: the ladder and the lock rule (16 lines at stat 250 → 4; 16 lines at stat 134: 16 x 133/67
  = 31.8, rounded down to 16, locked; 16 lines at stat 90: 92.5 → 64, not locked); 1 line clipped locks; `moonMeterStat` on a histogram with 2000
  bright pixels; synthetic discs on a 640 x 474 image: full disc (centroid within 0.5 px, `n` within 2 % of πr²),
  a 2-day crescent at the 25 mm scale (`found`, metered statistic inside it), edge, big, empty, flat cap-on noise,
  a box-blurred disc with lower `sharp`; `moonFrameSkip` for each reason.
- [ ] Step 2: implement; native `test_core` passes; commit `feat(link): Moon meter and disc finder`.

### t02 `core/Session`: Moon mode, names, text (M, sonnet/high; parallel with t01, t03)

**Files:** `firmware/link/src/core/Session.hpp/.cpp`, `firmware/link/test/test_core/test_session.cpp` (or the file
that tests the verdict and `sessionExpText` today), `core/Nights` only if its tests need a Moon leaf case.

**Produces (contract; t04 and t05 consume):**
- `SessionMode::Moon` (appended), `sessionModeName` → `"moon"`.
- `sessionPostVerdict`: `{"moon":true,"count":1|50|100[,"time","tz","name"]}` → mode Moon, gain 1, target `MOON`,
  exp 0. `"moon"` must be true; with `exp`, `gain`, `target`, `dark`, `dither`, `stack`, `preset` or `auto` →
  BadRequest.
- `sessionExpText`: the old path whenever `lround(exp * 1000) >= 10`; below, `lround(exp * 1e5)` with 5 decimals,
  trailing zeros dropped.
- `sessionId`/`sessionDir`: a Moon run is named as a light run with target `MOON` and no "auto" prefix; they fail
  while exp is 0 (as Auto).
- `SessionLog` gains Moon fields (`lines`, the probes as `{lines, stat}` x up to 4, the disc `cx, cy, n`);
  `sessionLogHead` writes `mode=moon`, `exposure_lines`, `moon_probes=16:251/4:180/...`, `disc=<cx>,<cy>,<n>` for a
  Moon run and nothing new for the others.
- `bool sessionMoonLine(char *out, size_t cap, int saved, int skipped, float sMin, float sMed, float sMax, int nMed)`
  → `moon: frames=.. skipped=.. sharp=min/median/max disc_n=..`.
- `bool sessionModeOfText(const char *head, size_t n, SessionMode &m)`: the last `mode=` line (for the re-stack).
- `sessionDarkAdvice` false for Moon; `sessionStatusJson` writes `"mode":"moon"` and, for Moon only, `"skipped":<n>`
  (`SessionStatus::skipped`).

- [ ] Step 1: failing tests: the verdict (accepted forms, each forbidden key, counts 0/2/10/49/101 refused);
  `sessionExpText` byte-identical on today's table and on 0.009954 ("0.01"), 0.01, 0.0105, 26; sub-10 ms values
  (1 line "0.00028", 16 "0.00455", 32 "0.0091");
  `sessionId` for a Moon run and its parse back by `nights::parseLeaf`; the head for Moon and Auto (Auto unchanged);
  `sessionMoonLine`; `sessionModeOfText` (last wins, garbage → false); dark advice; status JSON.
- [ ] Step 2: implement; native `test_core` passes; commit `feat(link): Moon session mode, names and text`.

### t03 `core/Stack`: the Moon look (S, sonnet/high; parallel with t01, t02)

**Files:** `firmware/link/src/core/Stack.hpp/.cpp`, `firmware/link/test/test_core/test_stack.cpp` (or the StackLook
test file).

**Produces (contract; t04 consumes):** `StackLook::moon` (default false). With it, `stackLookStats` sets black at the
sky level + 3 sigma (luminance after the medians; the sky level a low percentile, not the median), white at the 99.99 % point, midtone 0.5 (linear). The caller
skips `stackLookAdd`/`stackLookEnd` as for a dark (no model, no hot fix). Without it: no change.

- [ ] Step 1: failing test: a synthetic GRBG disc on a noisy sky, run through `stackLookBegin`/`Stats`/`Rows` with
  `moon`: the sky at most 5 grey, the brightest disc pixels at 240 or more, the output monotonic in the input
  brightness. The existing fixture test still passes untouched.
- [ ] Step 2: implement; native `test_core` passes; commit `feat(link): Moon look for the stack JPEG`.

### t04 `hw/Session` and `hw/Guide` wiring (L, opus/high; after t01-t03)

**Files:** `firmware/link/src/hw/Session.cpp/.hpp`, `firmware/link/src/hw/Guide.cpp`, `firmware/link/src/core/Guide.hpp/
.cpp` and its test (the skip input, unless m21's exists), `firmware/link/src/selftest/SessionRun.cpp` (one case).

**Consumes:** t01's `core/Moon`, t02's mode, verdict, names and text, t03's `StackLook::moon`.

- [ ] Step 1: `capture()` metering for Moon. After the 60 s `settle()`, the probe loop: `sessionTiming` of the
  probe's lines (`lines x HTS / 1e7`), `setupBin2`, drop two frames that began after the setup, `frameStats` →
  `moonMeterStat`, `moonProbeNext`, at most 4 probes. On the last unclipped probe: bin (`stackBinRow` into the star
  image), `moonDisc`, `moonRefusal`. A refusal is the run's error (state failed, no folder, no text), as a stop
  while metering. Then lock (`q.exp`), name, make the folder and write the head (t02's Moon fields).
- [ ] Step 2: the frame loop for Moon: no `calibFrame`, no star search, no master pick, no `guide::onFrame`, no
  dither. Bin, `moonDisc`, `moonFrameSkip` against the reference (the first frame that passes). A skip is not saved,
  is logged, and is not counted (`SessionStatus::skipped`); 10 in a row → error `moonlost` with the stack of the frames
  so far (none saved: no stack, the text stays). `FrameInfo` dx/dy from the centroid offset through
  `stackEvenShift(..., kCell)`, `aligned` true. The frame line gains ` disc=<cx>,<cy>,<n> sharp=<s>` (stored-frame
  px).
- [ ] Step 3: `stack()` for Moon: no `skyMeasure` and no `sky:` line, the `moon:` line (t02) in its place; the plain
  mean through the existing `StackComb::NoSigma` path (no temporal sigma: `calibFrame` is skipped); no master, no
  stack-rule repairs (a flag on the rule run or an all-free mask, whichever is smaller), the HISTORY lines of the
  design; `colourJpeg()` with the dark path's skip and `StackLook::moon`. No dark advice.
- [ ] Step 4: re-stack: `restackScan()` reads the text head's mode (`sessionModeOfText`); for Moon it bins each card
  frame plainly and aligns by `moonDisc` (a failing frame: the zero-offset rule, logged), then Step 3's stack path.
- [ ] Step 5: guiding: a `session::` accessor true for a Moon run feeds one `GuideAutoIn` skip input (m21's if it
  exists, ORed with its test-run case), so `decide` never guides or dithers it; `lightImaging()` unchanged. Host
  test in `core/Guide`: a light session with the skip at the eyepiece, tracking, "Guide automatically" on → no guiding.
- [ ] Step 6: self-test `SessionRun`: one Moon start with the cap on ends `nomoon`, no folder (`-DOAFE_SESSIONTEST`).
- [ ] Native `test_core` and `pio run -e esp32s3cam` pass (the build in the background: 14-18 min clean). Commit
  `feat(link): Moon sessions on the Link`.

### t05 Page (M, sonnet/high; parallel with t04)

**Files:** `app/ses.js`, `app/index.html` (only if the shots select needs it), `app/lang/*.js` (five),
`tools/wiki_shots/serve.py` (the mock: Moon in the picker, a Moon status, a refusal).

**Consumes (contract, t02/t04 implement):** the body `{moon:true, count, time, tz, name:"Moon"}`; status
`"mode":"moon"`, `exp` 0 while metering then seconds; errors `nomoon`, `moonedge`, `moonbig`, `moonlost`.

- [ ] Picker: the option `m:1` "Moon (x1)" after Auto. Shots 50/100 for Moon (stored as `oae-ses-moonshots`, default
  50), 10/20 otherwise (`oae-ses-shots` untouched). `choice()` gives `{kind:"moon", count}`; `bodyOf` sends the Moon
  body (no dither, no target); the camera button sends count 1.
- [ ] Moon hides the dither box, never runs `darkCheck` or `keepLater({advice:true})`. The summary line: metered on
  the Moon, no dark, minutes from `count x (1.3 + 5) + 120` s, GB from `gbOf`. The running line shows the exposure in
  ms and the status's `skipped` count.
- [ ] Field check: when the active preset's field short side is under 40', the Moon option is disabled with the reason
  and the field (the page's existing field size; the builder finds it). No optics set: enabled (the Link decides).
- [ ] Keys in all five languages: the option, the summary, the field reason, `help_sesMoon`, the four errors.
  `check_app_text.py` and `test_app_bundle.py` pass. Browser check on `serve.py`: the picker, the shots swap, a
  refusal, the disabled state. Commit `feat(app): Moon sessions in the picker`.

### t06 Docs (S, sonnet/medium; after t04, t05)

**Files:** `docs/wiki/Camera-and-Imaging.md` (a Moon section), `Field-Reference.md` (re-render with
`tools/wiki_shots/run.sh`), `Files-and-Sessions.md` or `Images-and-Sessions.md` (the Moon text keys and run name),
`FAQ.md` (no dark and no sky value for the Moon), `firmware/link/CLAUDE.md` (`core/Moon` in the layout, the `Session`
line, the imaging-session trap: a Moon run is never guided, has no sky meter and drops bad frames), `CHANGELOG.md`,
BACKLOG m23 (tasks rewritten to this plan, t02 dropped with its reason).

- [ ] Edit, re-render, commit `docs: Moon sessions`.

### After t06

One final review (opus/high) against the Review Focus, one fix round, `bash tools/gate.sh`, squash to `dev`, beta tag
and release.

### t07 Bench (with the user's go to flash; no Moon needed)

- [ ] Cap on, Moon kind: `nomoon` after ~65 s, no folder, no text.
- [ ] A bright disc target indoors (a backlit hole, or a white disc across the room): 1, 16 and 256-line exposures
  taken by the sensor (`exposure_lines`, EXPTIME, the frame's level); the meter locks in at most 4 probes;
  `moonedge` when the disc is moved to the edge; `moonbig` with the disc filling the field.
- [ ] A 100-frame run: the frame period with the save, the two-pass plain-mean stack time and the peak PSRAM against the page's
  time line; correct it in `ses.js` if it is off by more than 20 %.
- [ ] The black level after a short settle at ms exposures (the evidence for shortening the 60 s later; no change now).

### t08 Moon night

- [ ] 12.5 mm and 25 mm, 50 and 100 frames: the locked exposures, skips, the sharpness spread, the drift; the Moon
  look on a real stack (set the curve if linear is too flat); the `moonbig` and 40' limits against the real field.
