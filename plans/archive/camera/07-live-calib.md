# Task 7: live calibration in the camera task

Depends on tasks 4, 5, 6. No bench (B6/B7 in task 10 check it on the device).

## Goal

During a light session the camera task fits k per frame, finds stars on the calibrated star image with the master
check, and passes k, the frame sigma and the temporal sigma to the stack. In-session guiding and alignment use these
stars. Design §5.1, §5.2, §5.4, §5.8 (capture table).

## Exact changes (`firmware/link/src/hw/Session.cpp` `capture()`, `:1549-1825`)

1. **Master prep** at the session start, inside the settle (`cfg::kSessionSettleMs`, 60 s): if `darkMatches` finds the
   master (task 6 name), stream its float rows (as `:615-645` does for the stack) through `core/Calib`'s master prep:
   X = D - `OAFEBIAS` (67 when the card is missing: an old master never matches anyway), the free mask, hp(X) at every
   7th free pixel, the hot list (kept for the stack: hand it over with the frame list, as `info` is today `:1866-1869`),
   the binned X (640x474 int16 x16). Buffers from the run's `BufSet` in PSRAM (sizes design §5.8: samples ~0.8 MB, binned
   X 0.61 MB, hot list 49 KB, 32 float rows 160 KB); not enough: log `calib: no memory, frames not calibrated` and go on
   as with no master. No master: samples over the valid pixels, X = 0, no hot list.
   If the settle ends first (short exposures), the first frames wait for the prep (frames still saved; the prep must end
   before frame 1's star search).
2. **Per light frame**, after the frame is in memory and before the save is queued (the save overlaps the next
   exposure): hp(L) at the samples, k fit (3 fits), the star image minus k x binned X minus the local background,
   `stackFindStars`, the master check (k x binned X > 30 % of a star's flux drops it), drop the samples near the found
   stars and refit k, frame sigma; frames 1 and 2: temporal sigma (the residual of frame 1 kept in the samples' slot).
   The fit guard falls back to the previous k and logs `k=fallback`.
3. **`FrameInfo`** (`:92` onward) gains `float k, sigma` (16 B per frame total); the stack reads them (task 8). The run
   keeps `temporalSigma` for the stack job.
4. **Alignment and guiding** use the calibrated stars: `stackOffset`/`stackConfident` (`:491-500`) and the guide frame
   (`:1785`) unchanged otherwise (units: task 4).
5. **Frame FITS**: `OAFEK` (k, when a master matched) and `OAFEDIE` (die C at readout, `temperatureRead()`), through
   `FitsHeader` fields (`double k`, written when a master matched).
6. **session.txt**: each frame line adds `k=<k|fallback>`, `sigma=<s_f>`, `die=<C>`; the end block `temporal_sigma=`.
   A line after the prep: `calib: master OAFE/DARKS/<name>, bias <b>, <n> samples, <h> hot list pixels, prep <ms> ms`.
7. Dark sessions: no calibration, no star search change (they are combined raw, task 8); they still measure the
   temporal sigma (no-master path) for the master's combine.

## Tests

The formulas are task 5's. Here: a host test for any pure glue you add (e.g. the prep-wait rule or the per-frame log
line builder in `core/Session`), and the existing session tests green. Focused:
`pio test -e native -a "--gtest_filter=SessionTest.*:CalibTest.*"`; then `bash tools/gate.sh`.

## Done

Gate green; the camera task's per-frame work logs its time (`calib frame <n>: <ms> ms`) so B7 can read it; with no
master a session behaves as task 4 left it plus the cleaner star search.

## Do not

Touch the guide loop, Frame loop or `snapStars` (no calibration there); change the stack (task 8); keep any per-frame
buffer beyond those listed (PSRAM budget, design §5.8).
