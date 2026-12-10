# Task 5: `core/Calib`, the calibration and combine formulas

No bench, no hardware. Pure C++17 in `firmware/link/src/core/Calib.hpp/.cpp` (no Arduino includes), tested in
`firmware/link/test/test_core/test_calib.cpp`. Nothing calls it yet (tasks 7 and 8 do).

## Goal

One module holds every formula of design §5, following the PC reference exactly where it can and the listed deviations
(design §5.6) where it cannot. The reference is `plans/archive/camera/reference/calib.py` (functions named below) and
`export_stacks.py`; read them first.

## Geometry and masks

- Binned frame 1280x948, BGGR; same-colour neighbours at offsets +-2, adjacent photosites at +-1; edges reflected
  (`common.py` `same_colour_nb`, `adjacent_nb`, `calib.py` `nb_values`).
- `validPixel(x, y)`: false for rows 0-11, columns 0-63 and columns 1244 and up (`calib.py` `VALID`). Take W, H as
  arguments where a function walks a frame (a later full-res mode reuses it); the valid rule's numbers are for 1280x948.
- Free pixels: valid and X below its 99.9th percentile over the valid pixels (`fit_free` without the star mask; a
  4096-bin histogram of the float X is enough).
- High-pass `hp(A)` (`highpass`): per Bayer plane, A minus the mean of the free pixels in the 15x15-plane-pixel box
  centred on it (box mean = sum(A f) / max(sum(f), 1e-3) with `f` the free mask, reflected at the edges); streamable
  with rolling column sums over 15 plane rows (30 frame rows).

## Functions (names are suggestions; keep one function per reference step)

1. **Master prep** from X rows: free mask (1 bit per pixel), hp(X) at the samples = **every 7th free pixel in raster
   order** (int16, ADU x 16), the hot list, the binned X.
2. **Hot list** (`master_hot_top`): excess = X - median of the 8 same-colour neighbours; the pixels above the 99th
   percentile of the excess over the **whole** frame (not only valid). Pixel indexes (uint32).
3. **k fit** (`fit_k`): k = sum(x y) / sum(x x) over the kept samples, x = hp(X), y = hp(L). Three fits; after fits 1
   and 2: r = y - k x, s = 1.4826 x MAD(r over kept), kept = every sample with |r| < 4 x max(s, 0.3), chosen again
   from all samples. A second call after the star search drops the samples within 4 star-image px (8 frame px) of a
   found star and fits again the same way.
4. **Fit guard** (deviation): fewer than **2000** samples kept, k outside **0.2-5**, or the standard error of k over
   **0.05** -> return the caller's previous k (1.0 for frame 1) and a `fallback` flag.
5. **Frame sigma** (`frame_sigma`): max(1.4826 x MAD of r over all remaining samples, **0.3**).
6. **Temporal sigma** (deviation of `export_stacks.py`'s floor): std of (r2 - r1) over samples present in both frames,
   each difference clipped to **+-20** ADU, divided by sqrt 2, at least **0.3**.
7. **List repair** (`repair_frame` + `repair_at`) on a calibrated strip with its raw rows: a hot-list pixel is bad when
   C - median(8 same-colour neighbours of C) > **3** s_f, or raw L >= **255**. Bad pixels take the median of their
   same-colour neighbours that are not bad (none left: unchanged). Returns the count.
8. **Stack rule** (`prot_rule`, T = **6**, Tc = **4**) on a combined strip with a 16-row halo: sigma = max(1.4826 x MAD
   of hp(S) over every **5th** free pixel of the strip, **0.05**) (per strip: deviation), free = valid and not within 4
   star-image px of a given star; bg = S - hp(S); hot = S - max(nb) > T sigma, unless star-like: median(nb) - bg > **1.5**
   sigma, or mean(8 adjacent) - bg > max(**1.2** sigma, **0.08** x (S - bg)); cold = min(nb) - S > Tc sigma. Both masks
   from the unrepaired strip, then one `repair_at` of hot or cold. Returns (hot, cold).
9. **Combine** (`sigma_clip_mean`, kappa **3**, **3** rounds) on N values per pixel: centre = median of the kept,
   s = max(1.4826 x MAD of the kept, floor), kept = |x - centre| <= 3 s over all N (a value can come back); result the
   mean of the kept, the median of all when none is kept. N <= 4: plain mean. N > 50: two passes (Welford mean and M2,
   then mean of |x - mean| <= 3 max(std, floor)). Values int16 ADU x 16 in an N x R x W strip buffer.
10. **Star image** of a binned frame: per 2x2 cell (640x474) the sum of (L - b) minus k x the binned X (when given),
    minus a local background (median grid of 16 star-image px), invalid cells 0. Then today's `stackFindStars`
    (`core/Stack`).
11. **Master check** (adopted default): drop a found star where k x binned X at its cell exceeds **30 %** of its flux.

## Tests (`test_calib.cpp`, suite `CalibTest`)

Synthetic frames: a smooth Bayer background + a per-pixel dark map (gamma-like tail) x k + Gaussian stars (FWHM 1, 1.5,
2.5 star-image px) + injected hot (+50..+200) and cold pixels + read noise, quantised to 8 bits, clipped at 255. In the
test, write the reference's formula the plain way (full frame, every pixel, `std::nth_element` medians) and compare:
- `validPixel` at the edges (11/12, 63/64, 1243/1244); free pixel count at the 99.9th percentile.
- hp: the rolling masked box equals the direct masked mean to 1e-4.
- k recovered within **1 %** at k = 0.8, 1.0, 1.4 with stars and saturated pixels present; the every-7th fit within 1 % of
  the all-pixel fit; the refit after the star mask; the guard on 1000 samples and on a flat X.
- frame sigma equals the MAD of the full high-passed calibrated frame over every 7th free pixel to 5 %; temporal sigma
  within 5 % of the reference (std of clipped C2 - C1) on synthetic pairs.
- hot list = the injected hot pixels' set within the top 1 %; list repair fixes outliers and 255s, leaves quiet list
  pixels and stars alone.
- stack rule keeps 1- and 1.5-px stars (peak kept >= 0.9), removes isolated hot pixels, the cold rule removes cold ones;
  per-strip sigma equals the whole-image sigma on a uniform synthetic stack.
- combine: injected 40 sigma hits removed at N = 5, 10, 20; a 10 sigma trail in one frame removed; ~0.27 % of Gaussian
  samples rejected (0.15-0.45 %); the floor stops over-clipping on identical integers; a value that comes back; N <= 4
  mean; N = 1; N = 100 two-pass removes a 40 sigma hit.
- master check drops a dark blob of flux 100 where binned X carries 80 of it, keeps a star of flux 1000.
- Scalar bias (deviation): calibrating with a scalar 67 vs a per-pixel bias of 67 +- 0.5 changes hp(C) by less than 0.05.
- Focused: `pio test -e native -a "--gtest_filter=CalibTest.*"`; then `bash tools/gate.sh`.

## Done

Every function above with its test, `-Wall -Wextra -Werror -Wshadow -Wpedantic` clean, gate green, the module named in
`firmware/link/CLAUDE.md` Layout `src/core/` list (one clause: "`Calib` (the binned frames' calibration: valid and free
pixels, high-pass, k fit, repairs, the sigma-clip combiner, design `plans/archive/camera/design.md` §5)").

## Do not

Touch `hw/`, `core/Stack` (beyond calling `stackFindStars`), `core/Session` or the page. No memory allocation inside
the per-pixel functions (callers own the buffers; tasks 7 and 8 size them, design §5.8).
