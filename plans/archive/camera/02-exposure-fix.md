# Task 2: exposure fix (ships alone)

No bench. Can be released before the rest of the round (a beta), so it must be safe on its own.

## Goal

Every RAW exposure is what was asked, up to 26 s. Today any exposure over 9.317 s is cut to about 32767 x HTS / 10 MHz
(10 s -> 9.3 s, 20 s -> 10 s, 30/40/50 s -> 15/20/25 s; design §4) because `sessionTiming` plans up to 65500 lines and
the sensor's VTS saturates at 0x7FFF. Old masters over 9.317 s were cut the same way, so after the fix they must not be
subtracted from true-exposure lights.

## Exact values

- `src/core/Session.hpp:140` `kOvLinesMax` 65500 -> **32759** (VTS = lines + 8 <= 0x7FFF = 32767).
- `src/core/Session.hpp:13` `kSessionExpMax` 50 -> **26**; comment: "s: 26.8 s (32759 lines x HTS 8191) is the maximum at
  the current 10 MHz sensor clock".
- `src/core/Session.hpp:94` `kAutoLadder` -> **`{1, 2, 5, 10, 20}`**; fix the comments at `:80` and `:86-87` (no 50 s
  ceiling: the top rung is 20 s; recompute the probe example for 20 s: 103 ADU in 20 s = 26 ADU in the 5 s probe).
- `src/core/Darks.cpp:20` `kDefaultText` -> **`"10x2,10x4,20x2,20x4"`** (30/40/50 s are over the cap; the frame count
  stays 20 here, task 6 makes it 30 under new NVS keys). Fix the comment at `src/core/Darks.hpp:32`.
- `darkPairsParse` (`src/core/Darks.cpp:101`): with `dropOver`, a stored pair whose exposure is over `kSessionExpMax`
  is dropped like a gain over 8 today (`pairFrom` sets `over` for it too); without `dropOver` it is refused. Update the
  comment at `src/core/Darks.hpp:35-39`.
- `src/core/Solve.cpp:1542` literal `50` -> `kSessionExpMax` (the solve exposure; include `core/Session.hpp` if needed).
- New FITS card **`OAFEVTS`** (integer, the VTS written, lines): `FitsHeader` (`src/core/Fits.hpp:26-42`) gains
  `int vts; // OAFEVTS, written when > 0`; `fitsHeader` writes it (comment "frame length, lines"). Fill it:
  frames, `src/hw/Session.cpp:1795` (`t.vts`); the stack and master, `:1022`: only when the frames carry it (the
  session's own stack passes `t.vts` from the capture in its job; a re-stack copies frame 1's card, absent in old runs).
- **Old-master guard**, one pure helper in `core/Session` (e.g. `bool darkCurrent(const char *hdr, size_t n)`): false
  for a master with EXPTIME over `kExpCutBeforeFix = 32759.0 * kOvHtsMin / 1e7` (9.3167 s; in `core/Session.hpp` with a
  one-line why) and no `OAFEVTS` card. Used in three places, so a cut master counts as **missing** everywhere:
  - `darkMatches` (`src/core/Session.cpp:342-358`) refuses it; the log at `src/hw/Session.cpp:980-982` becomes "... does
    not match this session (size, exposure, gain, type, or made before the exposure fix), not subtracted";
  - `haveMaster` (`src/hw/Darks.cpp:95-100`, today a `stat` only): also reads the first 2880 bytes (`sd::job`, as
    `statJob` does) and says false when `darkCurrent` is false, so the presets show "no dark yet" and Create dark frames
    (`darkTodo`, `:120`, `:159`) makes the pair again (the new master overwrites the old file, as today);
  - the dark advice's `there` (`src/hw/Session.cpp:967-975`, `curMasterThere`) is false for such a master, so the page
    offers the dark after the session.

- Self-test runs (`src/selftest/SessionRun.cpp:174-185`, `OAFE_SESSIONTEST_NIGHT_RUNS`): the `"exp":50` runs become
  `"exp":26` and the `"exp":30` runs `"exp":25` (they would be refused now); the ladder text in `firmware/link/CLAUDE.md`
  (Commands, `-DOAFE_SESSIONTEST_NOFORMAT`: "5-50 s") becomes "5-26 s". The self-test is built only with its flag; build
  it once (`PLATFORMIO_BUILD_FLAGS=-DOAFE_SESSIONTEST pio run -e esp32s3cam`, a clean build) or leave a note that it was
  not built.

## Page and text (5 languages each: `app/lang/en.js`, `de.js`, `es.js`, `fr.js`, `tr.js`)

- `app/index.html:604` (`sesExp`) and `:181` (`slvExp`): `max="26"`.
- `sesInvalid` (`en.js:160`): "Exposure 0.01–26 s, ...". `slvInvalid` (`:169`): "exposure 0.01–26 s". `help_sesExp`
  (`:437`): "0.01 to 26 s". `darkBadPairs` (`:760`): "0.01–26 s". `help_darkPairs` (`:761`): example "10x2, 10x4,
  20x4", "0.01 to 26 s". Translate the same numbers in the other four files; keep their wording otherwise.
- Not here: Auto gains on the page, shots default, other help texts (task 9).

## Records

- `BACKLOG.md` Bugs: remove "Session exposures over ~9 s are cut" (`:443-449`); under the camera items add a bench check:
  "Exposures beyond 26.8 s with a slower sensor clock: the lab's `div` (`spike/camera-lab`
  `firmware/link/src/hw/Lab.cpp:434,504`) stretches every period (`exp <= 53.6 x div` accepted) but such frames are
  untested; a slower SCLK shifted black 67 -> 140-190 (2026-12-08). Bench: level, noise and dark at div 2 before any
  preset over 26 s."
- `CHANGELOG.md` `[Unreleased]` `### Fixed`: exposures over 9.3 s were cut by the sensor (10 s gave 9.3 s, 20 s gave
  10 s, 50 s gave 25 s) in every RAW run; now real, up to 26 s; presets 30/40/50 s removed; master darks over 9.3 s made
  before this are not used and show as "no dark yet": Create dark frames makes them again.

## Tests (`test/test_core/`)

- `test_session.cpp`: `sessionTiming(e).vts <= 32767` for e from 0.01 to 26 s in 0.01 s steps, and
  `|exposure - e| < 0.001` for e in {10, 15, 20, 25, 26}; HTS for 10 s is 3053, 20 s 6106; the Auto ladder tests (`SessionModeTest`)
  (`:986-991`) for the new rungs (39.6 s -> 20); `darkCurrent` and `darkMatches` refuse a 20 s master without `OAFEVTS`,
  accept it with, and accept a 5 s master without; tests that use 50 s as a valid exposure use 20 s.
- `test_darks.cpp`: `DarksTest.DefaultsAreFifteenPairsOfTwentyFrames` -> four pairs of twenty frames (rename);
  `StoredPairsAboveTheCapAreDropped` also drops `30x2` with `dropOver` and refuses it without.
- `test_fits.cpp`: `OAFEVTS` written when > 0, absent at 0, header still fits.
- `test_solve.cpp` (`SolveApi`): a solve body with `"exp":27` is refused, `26` accepted.
- Focused: `pio test -e native -a "--gtest_filter=SessionTest.*:SessionModeTest.*:DarksTest.*:FitsTest.*:SolveApi.*"`; then the full
  gate `bash tools/gate.sh`.

## Done

Gate green; `grep -rn "\b50\b" src/core/Session.hpp` shows no exposure 50; the page refuses 27 s; CHANGELOG and BACKLOG
updated.

## Do not

Touch the binning, presets beyond the default text, NVS keys, the frame count default (20) or the guide/Frame/autofocus
exposure limits (`cfg::kGuideExpMax` etc. stay 10 s: they now give a true 10 s).
