# Task 4: binned ISP RAW for sessions, single shots and dark runs

Depends on task 1 (B1 exact size or DVP 948, B2 Bayer, the HD init's DMA size), task 2 (cap 26 s) and task 3 (the
vendored driver). Bench: a smoke run at the end, **only with the user's flash go**.

## Goal

Sessions, single shots (a session of one frame) and dark runs capture hardware 2x2 binned ISP RAW set B frames,
1280x948, two frame buffers, frame cadence = exposure. The guide loop, Frame loop and `snapStars` stay exactly as today
(full-res SNR RAW, one buffer, today's timing). The existing stacker keeps working on binned runs (geometry from the
run); task 8 rewrites it. Design §3, §5.4 (timing paragraph), §6 (binning cards).

## Exact changes (`firmware/link/`)

1. **Run geometry** in `src/hw/Session.cpp` (`:50-89` today: `kFbW`, `kW`, `kH`, `kBinW`, `kBinH` and the asserts):
   one struct, e.g. `struct Geo { int fbW, w, h, binW, binH, bin; bool binned; }`:
   - full: `{2560, 2556, 1920, 639, 480, 1, false}`: `startLoop` (guide loop, Frame loop) and `snapStars` (`:1897`);
   - binned: `{1280, 1280, 948, 640, 474, 2, true}`: `capture()` for sessions and dark runs, the stack and re-stack.
   Every helper that uses the constants takes the run's `Geo` (frame write `:253-262`, row reads `:289-316`, stats
   `:452-458`, star search `:491-510`, master rows `:615-645`, stack `:731-1104`, card room `:82-83`). Keep static
   asserts for both sets against `core/MemBudget`.
2. **Binned RAW init** (`initRaw`, `:526`): for binned, `esp_camera_oafe_frame_size(1280, 948, false)` before
   `esp_camera_init` at `FRAMESIZE_HD`, `fb_count = 2`, `CAMERA_GRAB_WHEN_EMPTY`, then
   `esp_camera_oafe_frame_size(0, 0, false)` (the size is taken at init). Full: today's init unchanged. If task 1 found
   the exact override drops frames, also write `380A=03`, `380B=B4` (DVP height 948) in the setup.
3. **Binned setup** (`setupRaw`, `:568-596`): for binned write, in order (design §3.2): `3503=03`;
   `3800..3807 = 00 20 00 10 0A 1F 07 8F`; `3808..380B = 05 00 03 C0`; `3814=31`, `3815=31`;
   `3820 = (old & 0xB8) | 0x01`; `3821 = (old & 0xF8) | 0x01`; `4514=AA`, `4520=0B`; timing `380C-380F`, exposure
   `3500-3502`, gain `350A/B` from `sessionTiming`/`sessionGainReg` as today; `4000` bit 0 cleared; then set B:
   `4300=F8`, `501F=03`, `5000=06`, `5001=00`, `4001=02`, `4004=06`. The `regs` text that session.txt logs lists them.
   Full: today's table unchanged.
4. **RAW DMA reserve to the driver** (design §3.4): `src/hw/Mem.cpp` (`reserveBegin` `:48`) gains a lend/return pair
   for the camera: before every RAW init (full and binned) `esp_camera_oafe_dma_buffer(block, size)` with the reserve
   block instead of freeing it; after `deinitRaw` (`:560`) `esp_camera_oafe_dma_buffer(nullptr, 0)` and the block is
   the reserve's again. TLS, live view and re-stack lending stay as they are (`mem::reserveIfShort`). `kMemRawDma`
   (`core/MemBudget.hpp:29`) becomes the larger of 30720 and the HD init's DMA size from task 1. Log
   `heap reserve camera <bytes>` on lend; the driver's fallback to malloc (block too small) logs too (task 3's copy:
   add the log line there if missing).
5. **Timing by timestamp, binned runs only** (design §5.4; port `spike/camera-lab:firmware/link/src/hw/Lab.cpp:553`
   onward, commit `bf25385`): a frame's start = `fb->timestamp` minus one frame period; the settle (`:1634-1649`) counts
   a frame only when its start is after the setup + `cfg::kSessionSettleMs` and two frames have gone; guide timing
   (`:1769`, `:1785`, today `lastReturn - frameMs`) uses that start; after a polar nudge (`guide::nudgeHold`, `:1742`)
   every frame whose exposure overlaps the nudge is dropped (with two buffers there can be two). Full runs keep
   today's code.
6. **Recovery** (port `spike/camera-lab:firmware/link/src/hw/Mem.cpp:144` `mem::recover` and the one retry at
   `spike/camera-lab:firmware/link/src/hw/Session.cpp:1738-1764`): a failed RAW init or buffer set releases the camera
   and the run's buffers, waits for short-lived blocks, then retries once; still failing: `lowmem` as today.
7. **Shifts and guide units**: `FrameInfo` `dx/dy` (`:1402-1403`) in stored-frame px = star-image shift x
   (`kStackBin / bin`) (binned: x2, kept even for BGGR, `stackEvenShift` `core/Stack.cpp:166`); the guide frame
   (`:1785`) stays `fx * kStackBin` (sensor px) in both geometries, so `GDE2` calibrations stay valid.
8. **`session::lastStars`** (`:1985`, `hw/Session.hpp:127`) also returns the sensor-px width and height of the frame its
   stars came from (binned 2560x1896, full 2556x1920); `hw/Solve.cpp:446` passes them to `solveStarsFromBinned` instead
   of the file's `kW/kH` (`:38`), which stay for `snapStars`.
9. **FITS** (`core/Fits.hpp:26-42`, `core/Fits.cpp`): `FitsHeader` gains `int binning` (cards `XBINNING`/`YBINNING`,
   written when > 1) and `const char *mode` (`OAFEMODE`, written when set). Binned frames (`:1795`) and stacks (`:1022`):
   binning 2, mode `"b2ispB"`, `XPIXSZ`/`YPIXSZ` and `PIXSCALE` doubled (the caller doubles `FitsOptics.pixelUm` and
   `scale`; `core/Optics` itself is unchanged: the solver and the Frame loop stay full res).
10. **session.txt head** (`:1708-1719`) for binned runs: "OV5640 RAW8 BGGR, ISP RAW set B (defect pixel correction only;
    no lens, colour or gamma), hardware 2x2 binned, files 1280x948; rows 0-11, columns 0-63 and 1244+ left out of every
    statistic". The `registers:` line lists the binned table.
11. **Memory** (`core/MemBudget.hpp:24-47`): binned sizes beside the full ones: two RAW buffers `2 * 1280 * 948`, the
    star image `640 * 474 * 2`, the card buffer `kMemCardIo` = 4 rows x 1280 x 2 = 10240 (was 20448; only binned runs
    write frames), the stack's sizes for 1280 wide; the loose `lowmem` check before a run uses the run's geometry. The
    4.9 MB one-block rule stays for the full runs. Update the `MemBudget` tests.
12. **Re-stack of old runs**: `prepareFromFiles` (`:701`) refuses a run whose frame 1 has no `OAFEMODE` or NAXIS1 other
    than 1280 with the error `oldrun` (`POST /api/cam/stack` answers it like its other refusals); its files stay
    untouched.
13. **Colour JPEG**: `kBayer` stays `"BGGR"` unless task 1's B2 found another phase; then change it for binned runs only.
14. **Self-test** (`src/selftest/SessionRun.cpp`): expected frame size 1280x948 for sessions; add one solve exposure
    check (2556x1920 path) if the file has a solve step; update the size numbers in `firmware/link/CLAUDE.md` Commands.
15. **`firmware/link/CLAUDE.md`** rules: "Imaging sessions own the camera" (two 1.2 MB buffers for binned runs; the 4.9 MB
    block for the guide loop, Frame loop and solve), "Internal RAM and TLS" (the reserve is lent to the driver as its
    DMA buffer for RAW inits).
16. **Photo rule and Decisions** (ruled 2026-12-09; tasks 4-9 read these files, so it lands here): rewrite "Photos at
    the sensor's best" (`firmware/link/CLAUDE.md:194-198`) and `docs/architecture.md:523` to: "Every photo the Link keeps
    (session frames and stacks, single shots included; dark runs and masters) uses the session RAW mode by default in
    the code, never a setting: hardware 2x2 binned ISP RAW set B, 1280x948, 8-bit (ruling 2026-12-09). A
    full-resolution mode, when added, is its own mode key. The guide loop, Frame loop and plate solve keep the full
    2560x1920 SNR RAW frame (they keep no photo). A limit that keeps a photo below the sensor's 2592x1944 / 10 bits is
    reported, never silent." Keep each file's style. Root `CLAUDE.md` Decisions, one line: "2026-12-09 Sessions, single
    shots and dark runs shoot hardware 2x2 binned ISP RAW set B (1280x948, 8-bit) and are calibrated on the Link (bias,
    master dark scaled per frame, hot/cold repair, sigma-clip kappa 3); masters keyed by exposure x gain x mode x sensor
    temperature step (`notemp` until a sensor); the guide loop, Frame loop and solve stay full-resolution SNR RAW;
    exposures capped at 26 s (26.8 s at the 10 MHz sensor clock)."

## Tests

- `test_mem.cpp` (`MemBudget`): binned sizes and the refusal with them; full sizes unchanged.
- `test_fits.cpp` (`FitsTest`): `XBINNING`, `YBINNING`, `OAFEMODE` written only when set; header fits 2880.
- `test_session.cpp`: card room per binned frame (2.4 MB); `test_solve.cpp` (`Solver`): `solveStarsFromBinned` with
  2560x1896 centres a star at cell (320, 237) near 0, 0.
- Focused: `pio test -e native -a "--gtest_filter=MemBudget*:FitsTest.*:SessionTest.*:Solver.*"`; then
  `bash tools/gate.sh`.
- **Bench smoke** (user's flash go; **no dark run**: until task 6 a binned dark run would write the old master name
  over an old full-res master): flash `esp32s3cam`; a 5-frame 10 s x4 session: FITS 1280x948, frame times 10 s
  apart in session.txt, `heap` lines; a guide loop and a solve exposure still 2556x1920 (`session: ... frame` logs);
  boot `cam ready` internal free within 2 KB of task 1's release figure. Record in the ledger (`.progress/<STAMP>_camera/main.md`).

## Done

Gate green; bench smoke recorded; no full-res run changed (diff review: `startLoop`, `snapStars` and their setup
untouched except the geometry argument and the reserve lending).

## Do not

Calibrate or change the combine (tasks 7, 8); change master names (task 6); touch the page (task 9); change the guide
loop, Frame loop or solve setup, frame size or timing.
