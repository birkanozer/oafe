# Task 6: masters (bias, keys, replacement rule, presets)

Depends on task 4 (binned dark runs) and task 5 (`core/Calib`). No bench.

## Goal

Master darks carry the mode key and the temperature key in their name and FITS, record their frame count and bias, and
replace each other by the frame-count rule; the Frame presets start fresh with 30 frames. Design §4 (presets, counts,
stored settings), §5.2 (bias), §6.

## Exact values

- Keys (`core/Session.hpp`): `constexpr const char *kModeKey = "b2ispB";` and `constexpr const char *kTempKeyNone =
  "notemp";` (one-line why each: ISP RAW set B binned 2x2; no camera temperature sensor yet, a later one writes
  `t<C>`, C = 5 x round(T / 5), e.g. `t-5`, `t0`, `t10`; the ESP32 die temperature is never the key).
- **Master name** (`darkName`, `core/Session.cpp:333`; `darkNameFor`, `core/Darks`): `<exp>s_x<gain>_b2ispB_notemp.fits`
  (exp from `sessionExpText` as today), its text file the same with `.txt`. Every caller gets the new name through these
  two functions (`hw/Session.cpp:949`, `:2281`, `core/Darks.cpp:161`).
- **`darkMatches`** (`core/Session.cpp:342`): also requires `OAFEMODE == kModeKey` and `OAFETEMP == kTempKeyNone`
  (string cards, exact), besides today's BITPIX -32, NAXIS, EXPTIME (tolerance as today), GAIN, IMAGETYP DARK and task 2's
  `OAFEVTS` rule. W, H are the binned 1280x948.
- **FITS** (`core/Fits.hpp/.cpp`): `FitsHeader` gains `const char *temp` (`OAFETEMP`, written when set), `double bias`
  (`OAFEBIAS`, written when >= 0; default -1), `double die` (`OAFEDIE`, ESP32 die C from `temperatureRead()`, written when
  set; information only). Masters: mode, temp, bias, die (mean over the darks), `STACKCNT` (frames combined). Light
  frames and stacks: mode, temp, die; stacks the bias used.
- **Bias frames** (`hw/Session.cpp` `capture()`, dark jobs only): after the RAW setup at 0.01 s and the two-frame drop,
  **10 frames at 0.01 s** at the pair's gain (not saved); each frame's median over the valid pixels (`core/Calib`
  `validPixel`, a 256-bin histogram), then the median of the 10 = the run's bias. Then the real exposure's setup and the
  settle as today. `bias=<v>` in session.txt, `OAFEBIAS` in the master.
- **Replacement rule** (stack end for a dark run, `hw/Session.cpp:944-962` and the master write): read the existing
  master's `STACKCNT`; write the new master when there is none or the new run has **at least as many** frames; else keep
  the old one and log `master kept: OAFE/DARKS/<name> has <n> frames` in session.txt (the run's stack still lands in
  `DARKRUNS`). Write it as `OAFE/DARKS/<name>.fits.part`, then remove the old `<name>.fits`, then rename the part (the
  mount check removes a stray `.part` in `DARKS`, `core/SdCheck.cpp:190-198`). Its `.txt` after the rename. The ruling
  said "more frames"; "at least as many" is the design's reading, flagged to the user: keep it in one comparison so a
  veto is a one-character change.
- **Frame presets** (`core/Darks.hpp:14`): `kDarkFramesDefault` 20 -> **30**. `kDefaultText` stays
  `"10x2,10x4,20x2,20x4"` (task 2). NVS keys (`hw/Darks.cpp:27-28`): `darkpairs` -> **`darkpairs2`**, `darkfrm` ->
  **`darkfrm2`** (old keys left in NVS, never read or erased).
- **Time estimate** (`core/Darks.cpp:176` `darkPairSeconds`, constants `:15-18`): with two buffers
  `kInitS + kBiasS + settle * frame + frames * max(frame, kSaveS) + kStackS`, with `kSaveS` **1.3** (binned save,
  measured), `kBiasS` **8** (2 dropped + 10 bias frames at the 0.56 s minimum frame period, VTS 1968 x HTS 2844, plus
  their stats), `kStackS` **60** until B7 measures it. `frame` from `sessionTiming(exp).frame` and `settle` as today.
- **`core/Files.cpp:295` `darkKey`**: parses `<exp>s_x<gain>[_<mode>_<temp>].fits` (the suffixes optional, so old names
  still list), same ordering.

## Tests

- `test_session.cpp`: `darkName(20, 4)` = `20s_x4_b2ispB_notemp.fits`; `darkMatches` refuses a header without
  `OAFEMODE`, with `OAFEMODE='b2ispA'`, with `OAFETEMP='t5'`; accepts the full set.
- `test_darks.cpp`: frames default 30; the estimate for 4 pairs x 30 at the defaults within 30-40 min; `darkNameFor`
  gives the keyed name.
- `test_fits.cpp`: the new cards, absent when unset, header fits.
- `test_files.cpp` (`FilesTest`): `darkKey` orders keyed and old names; `test_sd_check.cpp` (`SdCheckTest`): a keyed
  master and a `.part` in `DARKS` are the Link's own.
- A pure helper for the replacement decision (`core/Darks`: `bool masterReplaces(int oldCount, int newCount)`) with
  its test (0 old -> true; 30 vs 30 -> true; 10 vs 30 -> true; 30 vs 10 -> false).
- Focused: `pio test -e native -a "--gtest_filter=SessionTest.*:DarksTest.*:FitsTest.*:FilesTest.*:SdCheckTest.*"`;
  then `bash tools/gate.sh`.

## Done

Gate green; a dark run's master (in the native helpers' terms) carries mode, temp, bias, die, count; old masters no
longer match and no longer count for the presets' marks.

## Do not

Change the stack's combiner (task 8: the master is then sigma-clipped); add a fresh-darks offer or a `darkFreshAsk` key
(dropped by the user); delete or rename old masters; touch the page beyond what the API already returns (task 9).
