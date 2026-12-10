# Task 1: bench spike (needs the user's flash go)

**Needs hardware and two flashes of the bench Link. Do not start without the user's explicit go for each flash.**
Ask again before downloading frames from the bench Link. Board on its supply; unplug the link cable before a USB flash
(it carries 15 V). Serial-read trap: open the port with `dtr`/`rts` False (`firmware/link/CLAUDE.md`).

## Goal

Measure what tasks 4 and 10 need and nobody has measured yet (design §3.3, §3.4, open questions 2 and 3):
1. A boot heap log of **today's release build** (the `feature/camera` tree's `esp32s3cam`, no flags).
2. The camera DMA buffer size of the 1280-wide `FRAMESIZE_HD` init with the size override.
3. **B1**: binned set B frames arrive as exactly 1280x948 with keep_short off (no `FB-SIZE` drops over 50 frames,
   `fb->len == 1280*948` each), and which 12 rows of the 960 are missing.
4. **B2**: Bayer phase under set B: colour bar test pattern `503D=80` on bin2 + set B; BGGR or not.
5. **B3**: cadence with two buffers: 20 x 10 s and 20 x 20 s frames, frame start by `fb->timestamp` equals the exposure
   (+- 50 ms); the settle drops frames whose start predates setup + settle.
6. **HTS pair**: 10 dark frames 10 s x4 set B binned at HTS 0x1FFF (the bench's) and 10 at `sessionTiming`'s HTS 3053:
   hot count (> median + 20), master sigma (MAD of the high-pass, `reference/calib.py` `highpass`), mean level.

## Where

- Lab build: branch `spike/camera-lab` at `bf25385` (built, not flashed; review fixes of round 2), env
  `esp32s3cam_lab`. Bench-only branch: small edits there are fine, commit them on that branch (`lab: ...`), never merge
  it. Use a git worktree of that branch; do not switch `feature/camera`'s checkout.
- Runner: `plans/archive/camera/bench/run_night.py` (settings in the git-ignored `plans/archive/camera/bench/local.env`: `LINK`, `OUT`).
  Lab API: `GET /api/lab/shot?mode=bin2&exp=<s>&n=<n>&gain=<g>&tag=<A-Za-z0-9->&settle=<s>&w=<w>&h=<h>&keep=1` and
  `POST /api/lab/reg` pokes (see `cmd_step1`/`cmd_regs` in the runner for the call forms).

## Steps

1. **Release heap** (flash 1, user's go): from `firmware/link/`, `pio run -e esp32s3cam -t upload`; read the USB log for
   60 s after boot: copy the `heap tasks up`, `heap cam ready`, `heap reserve` lines into the ledger (`.progress/<STAMP>_camera/main.md`).
2. **Lab edits** on `spike/camera-lab` (then flash 2, user's go):
   - In the vendored `firmware/link/lab/esp32-camera/driver/cam_hal.c` `cam_dma_config`: one `ESP_LOGI`/`ets_printf` of
     `dma_buffer_size`, `dma_half_buffer_size`, `fb_size` and whether the app block was used.
   - In `firmware/link/src/hw/Lab.cpp` `run()` (`:434-470`): a shot parameter `short=0` that passes
     `keep_short=false` to `esp_camera_oafe_frame_size` (today it always passes `true`, `:465,467`); log `fb->len` and
     `fb->timestamp` of every frame (if not logged already).
   - Build `esp32s3cam_lab`, native tests green, flash.
3. **B1**: `mode=bin2&w=1280&h=948&short=0`, ISP set B pokes (`run_night.py` `ISP["B"]`), 10 s x4, n=50, cap off with
   the rig lit: count `FB-SIZE` lines (must be 0) and frames kept (50). If frames drop, repeat with the DVP output height
   948 (`380A=03`, `380B=B4` in the pokes). Which rows: one 10 s x4 `bin2` frame **without** set B (1280x960) and one
   **with** it (948 rows), same rig: cross-correlate the rig stars' row positions; the offset (0-12) says how many rows
   are missing at the top.
4. **B2**: set B pokes plus `503D=80` (colour bar), 0.1 s x1, n=3: the bar order in the 2x2 cells says the Bayer phase.
   Expected BGGR (`hw/Session.cpp` `kBayer`).
5. **B3**: set B, `short=0`, 10 s x4 n=20 and 20 s x4 n=20, `settle=60`: frame starts from `fb->timestamp` spaced at the
   exposure +- 50 ms; frames before setup + 60 s dropped, two frames dropped at least.
6. **HTS pair** (cap ON): `run_night.py`'s `exp_pokes(10)` (`:101-105`: `380C=1F,380D=FF` plus the matching VTS and exposure)
   for 10 frames, and the same 10 frames without them (`sessionTiming` HTS). Compute the three numbers with a throwaway
   script in the scratchpad (numpy, `reference/common.py` helpers).
7. Flash back what the user wants on the bench Link (ask).

## Output

- the ledger (`.progress/<STAMP>_camera/main.md`): a "Task 1 results" section with every number above and the lab commit you flashed.
- `design.md`: §3.3 (exact override or DVP 948; which rows; Bayer), §3.4 (release heap figures, the HD DMA size and the
  reserve size: the larger of the full-res 30720 and the HD init's), open questions 2 and 3 answered.

## Done

All six measurements in the ledger (`.progress/<STAMP>_camera/main.md`); design updated; the user told which build is on the bench Link now.

## Do not

Touch `feature/camera` code; merge anything from `spike/camera-lab`; download frames or flash without the user's go.
