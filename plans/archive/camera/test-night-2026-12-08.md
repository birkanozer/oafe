# Camera bench night, 2026-12-08 (dark room, artificial UMA rig)

Fresh data on a freshly formatted card, so the camera round's questions can be settled without the sky (the weather
rules out real-sky tests for a while). Everything runs on the bench Link with the **lab build** (`spike/camera-lab`,
env `esp32s3cam_lab`, `/api/lab/*`), driven from the PC by `bench/run_night.py`. Frame counts and per-frame
calibration are tested afterwards on the PC, from the frames, not on the Link.

Inputs: `research/appnote-modes.md` (OV5640 application note survey), `research/rig-brightness.md` (rig vs real
stars), `research/noise-repair.md` (repair and stacking study on the 2026-12-07 data).

## Decided going in (user, 2026-12-08)

- **ISP RAW** is the RAW mode: `501F=03` (ISP RAW with defect-pixel correction), `5000=06` (DPC only), `5001=00`
  (AWB, scaler off). 2026-12-07: hot pixels 18 649 -> 461 at 9 s x4, level, noise and star flux unchanged. Step 1 only
  picks between our set and the application note's recipe.
- **Everything tonight is hardware 2x2 binned** (1280x960) with ISP RAW: lab `mode=bin2` plus the ISP pokes, called
  **isp2** here. Full resolution is not shot tonight.
- **No Auto exposure** runs, no on-device stacks. The Link only captures; counts (5/10/20/50) and calibration are
  compared on the PC.
- **No sensor temperature**: no thermocouple. The ESP32 die temperature (`LABTEMP`) is logged with every frame.
- skip2 is dropped; ISP RAW does not replace darks (it leaves the dark-current pattern, `noise-repair.md`).

## The grid

Exposures 10, 20, 25 s (the Frame presets up to the 26.8 s ceiling) x gains x1, x2, x4 = 9 pairs (x8 dropped for now,
user 2026-12-08).

| Set | Per pair | Frames | Time |
|---|---|---|---|
| Lights (rig, cap off) | 50 frames | 450 | ~4 h 45 min |
| Darks (cap on) | 10 frames | 90 | ~1 h |
| Bias (cap on, 0.01 s) | 20 frames at x1, x2, x4 | 60 | ~3 min |

A frame costs two frame periods plus the save (~1.3 s binned): ~21 s at 10 s, ~41 s at 20 s, ~51 s at 25 s.
Data: ~600 frames x 2.5 MB = ~1.5 GB.

**Exposure plan.** The lab's own timing cuts requests over 9.3 s, so every exposure goes through pokes: HTS `1FFF`
(line 819.1 us at SCLK 10 MHz), lines = round(E / 819.1 us), VTS = lines + 8 (`380E:380F`), exposure register =
lines << 4 (`3500-3502`). 10 s = 12 209 lines, 20 s = 24 417, 25 s = 30 522 (VTS <= 0x7FFF holds). `perMs` checks
every shot; FITS `EXPTIME`/`LABEXP` are wrong for these, the run log has the true values.

## What the rig can and cannot answer

It can: noise, hot pixels, darks and their scaling, black level, exposure linearity, the true frame period, register
modes, frame counts and the calibration pipeline (on the PC), faint-end detection.

It cannot: sharpness (the ~7 px rig stars come from the LED size or focus, not seeing), the Barlow question, sky
background, tracking drift, vignetting through the telescope, a solvable field. Full res vs binned is judged on the
sky later; tonight is binned only.

## Before the run (user at the rig, ~30 min)

1. Done: the Link is on the bench modem network (`oafe.local`), the card is formatted (30.5 GB free).
2. **Step 1 first, cap on** (below), then cap off.
3. **Set the rig brightness with the meter** (`bench/run_night.py meter`): one 2 s x4 isp2 frame, downloaded, star
   fluxes measured, printed as a ratio to the reference. First run = the reference (today's brightness, which matches
   2026-12-07: ~830 ADU/s per star at x4). Then dim (a neutral filter or grey film, sheets of paper or tissue over the
   LEDs, more distance) and rerun until the ratio reads **0.10 (10x dimmer)**: rig stars then act like real mag
   10.7-11.8 through the 12.5 mm + 3x Barlow. ~15 s per reading. Eye check: as bright as Merak or Phecda.
4. Gate: one 25 s x4 isp2 frame: brightest star peak under 230 ADU (nothing clips at the grid's top). If it clips, dim
   further.
5. Warm-up: 15 min of 10 s x4 frames thrown away, until `LABTEMP` moves less than 1 deg C in 5 min.

## The run, in order

### Step 1: ISP RAW register set (cap on, ~15 min)

25 s x4, bin2, 2 frames each after two thrown away, `clear=1` between:
- A: bin2 + `501F=03, 5000=06, 5001=00`.
- B: bin2 + the note's recipe `4300=F8, 501F=03, 5000=06, 5001=00, 4001=02, 4004=06`.
- C: bin2 + A with `5000=02`, D: with `5000=04` (which half of the DPC works).
- Plain bin2 as the reference.
Winner: fewest hot pixels at black 67 +- 1. It is "isp2" for the rest of the night. Also proves the 1280x960 size and
no frame errors with the ISP pokes on bin2; if that fails, isp2 needs its own lab mode (rebuild) and the run uses
plain bin2.

### Step 2: lights (cap off, ~6 h 20 min, unattended)

The 9 pairs, 50 frames each, in shots of 20 + 20 + 10 (the lab's `n` limit; a distinct tag per shot). Order:
pairs interleaved across exposures and gains (x1 10 s, x2 20 s, x4 25 s, x1 20 s ...) so the die temperature drift is
spread over the grid, not tied to one gain.

### Step 3: exposure beyond 26.8 s (cap off, ~15 min, star field)

`clear=1` between; each 1 frame after one thrown away; x4:
1. HTS/VTS `1FFF`/`7FFF`, exposure `FFFF0` (`3500=0F, 3501=FF, 3502=F0`), then the same with `3A00=7C` (night mode).
2. Extra lines: `350C:350D=7FFF` (then `FFFF`), exposure above 0x8000 lines (`3500=0C, 3501=00, 3502=00`).
Counts only if `perMs` passes 26.9 s, signal grows linearly (within 5 %) and a 0.01 s bias with the same pokes stays at
67 +- 2.

### Step 4: darks and bias (cap on, ~1 h; run first: the user capped the lens before the lights, 2026-12-08)

The 9 pairs, 10 frames each, interleaved the same way; then the bias set. Every capped frame is checked for stars
(a leaky cap spoiled the 2026-12-07 binned darks).

### Step 5: register experiments (cap on, time-boxed ~40 min)

9 s dark + 0.01 s bias per value, `clear=1` between:
1. Gain beyond x8: `350A=01` with `350B` swept (the note: `350B` alone reaches x32); then one star-field frame for the
   signal ratio.
2. BLC: `4004` = 02, 06, 08, 0F; `4005` = 1A vs 00.
3. Analog values that differ between the note's modes, one at a time: `3708` (21, 64, 66), `3709` (12, 52), `3612`
   (29, 4B), `3618` (00, 04), `3633` (12, 23), `3630` (2E, 36), `3634` (40, 44).
4. PCLK divider `3824` = 01, 02, 04.
5. Last, as it may hang the sensor: FREX (`3B07=09, 3016=02, 3017=FF, 3709=10`, `3B04:3B05=FFFF`, `3B08=1`).

### Step 6: live view vs WiFi (~10 min)

Download one FITS and `ping -n 20` the Link with the camera off, with the live view streaming, and with the stream at
the smallest size and quality. 2026-12-07: 460 KB/s and 8 ms off, 11-130 KB/s and 200 ms streaming.

## After the run

1. The Link is flashed with the **USB drive image** (lab build + the card as a USB thumb drive, BACKLOG "USB drive
   mode"; flash approved by the user 2026-12-08) and the card is copied over USB (~1 MB/s at best, full speed USB:
   ~35 min for 2 GB).
2. PC analysis: frame counts 5/10/20/50 per pair, the `noise-repair.md` pipeline (per-frame scaled dark, star-tested
   hot repair, sigma-clipped mean) against a plain mean, SNR per pair, the darks' scaling (k) over the night.
3. The rulings go into `plans/archive/camera/design.md`: the presets (30/40/50 s dropped or kept as sub-frames), the
   calibration pipeline, the exposure plan, ISP RAW's register set.
