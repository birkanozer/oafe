# Task 8: stack rewrite

Depends on tasks 4, 5, 6, 7. Bench: the colour JPEG needs task 1's B2 result (Bayer phase); everything else is host
code plus the device run in task 10.

## Goal

The stack task calibrates every frame per strip (bias, k x X, master hot list), combines with the sigma clip, repairs
the stack once (star-safe hot rule, cold rule), and writes the FITS, JPEG and HISTORY. Dark runs make their master
through the same combiner. A re-stack refits from the files. Design §5.1, §5.3, §5.5, §5.7, §5.8 (stack table), §6.

## Exact changes (`firmware/link/src/hw/Session.cpp` stack, `:929-1260`, and `stackRun` `:1265`)

1. **Strip loop**: strips of R rows, R = clamp(2 MB / (N x 1280 x 2), 8, 64) for 5 <= N <= 50 (N = 20: R = 40).
   Per frame and strip: read its rows (+ the drift halo, as today), C = L - bias - k x X (X from the master rows,
   `darkBuf` as today `:995`), the list repair (`core/Calib`, s_f from `FrameInfo`), shift by `dx/dy` (even), into the
   N-frame strip buffer (int16 ADU x 16).
2. **Combine** per strip (`core/Calib`): N >= 5 sigma clip kappa 3, 3 rounds, floor = the run's temporal sigma; N <= 4
   plain mean; N > 50 two passes (reads each strip's frames twice). Count rejected samples for `rejected_pct=`.
3. **Stack rule** per combined strip with a 16-row halo on both sides: it runs one strip behind the combine (strip k is
   repaired once strip k+1 is combined; keep strip k-1's last 16 combined rows), the last strip after the loop. Sigma per
   strip, free = valid minus 4 star-image px around the reference frame's stars; counts for `repair_hot=`/`repair_cold=`.
4. **Output**: the float FITS (BITPIX -32, 1280x948, ADU above the bias), the colour preview and JPEG at 1280x948 (BGGR
   unless B2 said otherwise), the noise crops as today. `HISTORY`: bias, dark name, k min/median/max, list repairs per
   frame (median), "sigma-clip kappa 3, <x> % rejected" (or "mean, N <= 4"), stack repairs hot/cold.
   session.txt end block: `temporal_sigma=`, `rejected_pct=`, `repair_hot=`, `repair_cold=`, `bias=`.
5. **Dark runs**: raw frames (no calibration, no alignment, no list repair, no stack rule) through the same combiner,
   floor = the dark run's temporal sigma; the result minus nothing is the master D (task 6 writes it with its cards and
   the replacement rule). Master `HISTORY`: "sigma-clip kappa 3, <x> % rejected".
6. **No matching master**: no bias/dark/list; combine and stack rule only (design §5.1).
7. **Re-stack** (`POST /api/cam/stack`, `:2223`, `prepareFromFiles` `:701`): `oldrun` stays (task 4). For a binned run,
   pass 1 reads each frame once: k refit (the frame header's `OAFEK` is only a record), s_f, the hot list from the
   master, the temporal sigma from frames 1-2, the stars of frame 1 for alignment and the stack rule's mask; pass 2 is
   steps 1-4. Pass 1's samples are freed before the strip buffer is taken.
8. **Memory** (`core/MemBudget.hpp`): `kMemStackPsram` for binned N = 20 per design §5.8 (~5.5 MB), the refusal before a
   stack uses it; if B4 (task 10) shows less free PSRAM, R drops to 16.
9. Step timings logged (`stack: reads <s> s, calib <s> s, combine <s> s, rule <s> s, jpeg <s> s`) for B7.

## Tests

- `test_calib.cpp` covers the formulas (task 5). Add host tests for the strip arithmetic you factor out: the R rule
  (N = 5, 20, 50, 51), the halo bookkeeping (a strip boundary inside a star gives the same stack rule result as one big
  strip), `rejected_pct` counting.
- `test_mem.cpp`: the binned stack budget and its refusal.
- Focused: `pio test -e native -a "--gtest_filter=CalibTest.*:MemBudget*:SessionTest.*"`; then `bash tools/gate.sh`.

## Done

Gate green; a synthetic 20-frame run through the host-testable parts matches `CalibTest`'s reference within its
tolerances; HISTORY and session.txt keys as listed; old runs refused.

## Do not

Keep a second (full-res) stack path; add a level match (design §5.5: only if B8 shows sky drift); change the guide loop,
Frame loop or solve; touch the page (task 9).
