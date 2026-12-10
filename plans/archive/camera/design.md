# Camera round: design

Branch `feature/camera`. Inputs: the ledger (`plans/archive/camera/progress.md` in git history up to 2026-12-10, then `.progress/`) (rulings 2026-12-08 and 2026-12-09), `research/stacking-2026-12-08.md`
(the "stacking report"), `research/noise-repair.md`, `research/appnote-modes.md`, `test-night-2026-12-08.md`, the PC
reference scripts in `reference/` (§5), the lab branch `spike/camera-lab` (bench only, never merged; commits named
where they matter), BACKLOG camera entries. Written so the round can be planned and built from this file alone; file:line
anchors are on `dev` at v0.21.2-beta.1 unless they say `spike/camera-lab:`. Revised 2026-12-09 with the user's rulings
and the seven review fixes (the ledger (`plans/archive/camera/progress.md` in git history up to 2026-12-10, then `.progress/`), "Design status" and "User rulings (2026-12-09)").

## 1. Goal and scope

Bring the bench results into the release Link: every **imaging session, single shot and dark run** shoots **hardware 2x2
binned ISP RAW set B** frames (1280x948, 8-bit), and the Link stacks them the way the PC analysis did: bias out, master
dark scaled per frame, hot pixels repaired, stars found on the calibrated frame, frames aligned and combined with a sigma
clip, the stack repaired once more. Presets, dark counts and exposure limits follow the rulings. The ~9 s exposure cut
that every release has (BACKLOG Bugs, §4) is fixed first and can ship alone.

**Not changed (ruling 2026-12-09):** the guide loop, the Frame loop and the plate solve exposure (`snapStars`) stay
exactly as today: full-resolution 2556x1920 SNR RAW, today's setup, one frame buffer, today's timing code. Switching
them to binned ISP RAW is a BACKLOG item, gated on a sky or bench check of the guide star's SNR and the solve's star count
(task 10 writes it). Two things still follow the sessions, because they use a session's own frames:
- **Guiding during a light session** at the eyepiece reads the session's frames (`hw/Session.cpp:1785`), so it gets the
  binned, calibrated star positions. Units stay the same (a star-image pixel is 4 sensor pixels in both geometries).
- **A `"source":"session"` solve** reads the session's last stars (`session::lastStars`, `hw/Solve.cpp:391-446`), so
  it must use the binned geometry for them (§3.3).

What is new firmware and what is a port: the lab's **sessions stayed full resolution** (`spike/camera-lab:
firmware/link/src/core/RegSet.hpp`, "Sessions stay full resolution (no binning here)"). The night ran through
`/api/lab/shot` (bench runner `plans/archive/camera/bench/run_night.py`) and **all stacking and calibration ran on the PC**
(`reference/`). So the driver patches, the binning register table, the double-buffer timing and the memory recovery are
ports; binned capture in `hw/Session`, the calibration and the new combiner are new code.

Out of scope (stay in BACKLOG): camera temperature sensor (the master name and FITS keep a field for it, §6), live view
vs WiFi, Camera "Link 2", the stack JPEG stretch rework ("Stack JPEG quality": only its hot-pixel part is covered here),
dark runs under `OAFE/DARKS/RUNS`, USB drive mode as a release feature, the rig meter and the register-set UI, a full
resolution Moon/planet mode, binned guide loop / Frame loop / solve.

Terms used below:
- **ISP RAW set B**: the sensor's RAW output taken after its image processor's defect-pixel correction, nothing else
  non-linear (registers in §3.2). "SNR RAW" (today, `501F=04`) skips the processor.
- **Binned frame**: the sensor averages 2x2 same-colour pixels before the ADC; the output is still a Bayer (GRBG) mosaic,
  1280 columns, 948 rows as delivered with set B.
- **Plane pixel**: one pixel of one colour plane (a 640x474 plane per colour in a binned frame).
- **Star image**: the luminance the star finder runs on: one value per 2x2 Bayer cell of the binned frame (640x474),
  which is 4x4 sensor pixels, the same scale as today's 639x480 (`core/Stack.hpp:11` `kStackBin`).
- **Master dark D**: the combined dark frames. **Bias b**: the black level with no exposure. **Excess X = D - b**.
  **k**: the per-frame factor in `L - b - k*X`.
- **Valid pixels**: all but rows 0-11, columns 0-63 and columns 1244+ of the binned frame (ruling); they stay in the
  files and the stack, but never enter a fit or a statistic.
- **Free pixels**: valid pixels whose X is below its 99.9th percentile over the valid pixels (the reference's
  `fit_free`, `reference/calib.py`), minus a star mask where one is known.
- **High-pass hp(A)**: A minus its masked box mean, per Bayer plane, 15 plane pixels wide, the mask being the free pixels
  (`reference/calib.py` `highpass`).
- **The reference**: `reference/common.py`, `calib.py`, `phot.py`, `main.py`, `export_stacks.py` (the stacking
  report's scripts, scrubbed; set `OAFE_TEST_DIR` to run them on a copy of the test night).

## 2. Requirements (the rulings)

Quoted from the ledger (`plans/archive/camera/progress.md` in git history up to 2026-12-10, then `.progress/`); the design's reading in the right column.

| Ruling (date) | Requirement |
|---|---|
| "ISP RAW is the RAW mode for sessions and darks." (12-08); step 1 picked set B | Set B after the binned RAW setup for every session, single shot and dark run (§3.2). |
| "(b) Binned 2x2 (1280x948) for RAW now; full res later as its own Moon/planet mode. Rewrite the 'Photos at the sensor's best' rule." (12-09) | Binned is the only session RAW mode this round; the stacker takes the geometry from the frame header, so full res can come back as its own mode key. Photo rule rewritten (§9.1). |
| "Binning scope: sessions and darks only. Guide loop, Frame loop and solve stay as today; their switch goes to BACKLOG (gated on a sky or bench check of guide-star SNR and solve star count)." (12-09) | Two geometries in one build (§3.3); the full-res path is untouched; BACKLOG item (task 10). |
| "subtract the master dark scaled by its own factor k, fitted on every frame on star-free pixels ... Bias out before scaling." (12-09) | §5.2: bias out, k per frame on free pixels, the reference's fit. |
| "then hot/cold repair (master hot list per frame, the star-safe rule and the cold rule on the stack)" (12-09) | §5.3: the reference's `repair_frame` per frame, `prot_rule` (hot 6 sigma, cold 4 sigma) on the stack. |
| Open decision 3 (12-08): "Per-frame calibration on the Link before the star search, then align, then a sigma-clipped mean." | Star search on the calibrated star image (§5.4), then align, then combine. |
| "Combine: sigma-clip kappa 3 (per-pixel floor at the pair's temporal sigma); not median." (12-09) | §5.5, the reference's `sigma_clip_mean`; plain mean only below 5 frames. |
| "Leave rows 0-11, columns 0-63 and 1244+ out of every fit and statistic." (12-09) | One `validPixel` rule in `core/Calib` used by the k fit, sigmas, stats, star search, stretch. |
| "Darks: 30-40 per exposure x gain, taken at the lights' temperature" (12-09) | Create dark frames defaults to 30 frames. No sensor: the user takes darks the same night (help text); no automatic offer (ruling (d)). |
| "(d) Masters keyed by exposure x gain x sensor temperature in 5 C steps; no sensor yet, so the temperature field is `notemp` ... Frame count ... recorded with the master, not a key" (12-09) | §6: `<exp>s_x<gain>_b2ispB_notemp.fits`, `OAFETEMP='notemp'`, `STACKCNT` records the count; a run with at least as many frames replaces the master (§6, the "same or more" reading, for the user). |
| "Frame presets: 10 (default) and 20; 50 only once the darks are better." (12-09) | Shots select 10 (default) / 20; no 50. |
| "Gain x2 or x4 ...; avoid x1 at 10-20 s ... Gain beyond x8 dropped" (12-09) | Default presets x2/x4 only; Auto x2/x4; Advanced keeps x1..x8. |
| "(a) Presets as recommended by the last test: 10 and 20 s subs, 30/40/50 s dropped, cap 26 s." (12-09) | Default presets 10 and 20 s; every exposure capped at 26 s (§4): 26.8 s is the maximum at the current 10 MHz sensor clock. |
| "Sensor tuning registers (BLC, analog, PCLK divider): keep the defaults" (12-09) | Set B only; no register UI. |
| Lab rule: the register set key follows every master | "Actual image settings always match the dark frames": the mode key `b2ispB` in every master's name and FITS (§6). |

## 3. What comes from the lab, what stays there

### 3.1 Pieces

| Lab piece (`spike/camera-lab`) | Release | Why |
|---|---|---|
| esp32-camera patch 1: frame size override (+ keep short frames) (`eb73db3`) | **Port** | No 1280x948 entry in the driver; without it binned frames are dropped (`FB-SIZE`). Use the exact size (§3.3), keep_short off. |
| patch 2: `esp_jpeg` in the copy's REQUIRES | **Port** | Build fix of the vendored copy. |
| patch 3: one app-owned internal DMA block as the camera's DMA buffer (`fec460c`) | **Port, RAW inits only** | Ends the "~30 KB hole" RAW init failures. The lab used it for live view too and switched the reserve lending off; the release keeps lending to TLS (§3.4). Every RAW init (full res too) takes the block: same buffer size, only its source changes. |
| patch 4: complete frame handed over at its last DMA EOF (`fec460c`) | **Port, gated** | In the lab it applies to every non-JPEG frame. The release applies it only to an init that used the size override (a flag latched in `cam_config`), so the full-res guide loop, Frame loop and solve keep today's hand-over at the next VSYNC. |
| Two frame buffers for 1280-wide frames | **Port** | Frame time = exposure (lab round 2, `d5593bc`: a 25 s frame in 25.0 s). Binned runs only; full res keeps one 4.9 MB buffer. |
| Settle and exposure start by `fb->timestamp` (`bf25385`) | **Port, binned runs** | With two buffers a frame can wait in the queue; `millis()` at hand-over no longer says when it was exposed. Full-res runs keep today's code. |
| Free-and-retake recovery (`mem::recover`, one retry of a failed RAW init or buffer set) | **Port** | Cheap insurance against a fragmented heap (`spike/camera-lab:firmware/link/src/hw/Mem.cpp:144`, `hw/Session.cpp:1738-1764`). |
| bin2 register table | **Port** (the binned RAW setup) | §3.2. |
| ISP set B pokes | **Port** (fixed, in the binned RAW setup) | §3.2. |
| Register sets (`core/RegSet`, `/api/lab/regset`, Custom lists) | **Lab only** | One fixed set; its key survives as the mode key (§6). |
| Rig brightness meter (`/lab`, `/api/lab/meter`) | **Lab only** | Floors at ratio ~0.03 (hot pixels own its median); the gate replaced it. |
| USB drive (TinyUSB composite CDC + read-only MSC) (`d914c10`, `b2d0900`) | **Lab only** | Adopted default (c), §7. |
| Lab FITS frame folder `OAFE/LAB`, `/api/lab/*` | **Lab only** | Bench instrument. |

### 3.2 The binned RAW setup (sessions, single shots, dark runs)

Today `setupRaw` (`hw/Session.cpp:568-596`) writes manual exposure/gain, `4300=00`, `501F=04` (SNR RAW), the 2560x1920
window at (32,16), timing and gain, then clears BLC (`4000` bit 0) and flip/mirror (`3820/3821` bits 2:1). That stays
for the full-res runs. The lab ran it, then the bin2 table, then set B (`spike/camera-lab:firmware/link/src/hw/Lab.cpp:501-525`).
The release writes the binned sequence as one table:

| Registers | Value | Meaning (source) |
|---|---|---|
| `3503` | `03` | manual exposure and gain (today) |
| `3800-3807` | `00 20 00 10 0A 1F 07 8F` | window (32,16)-(2591,1935), as today (`spike/camera-lab:firmware/link/src/core/Lab.cpp:43`) |
| `3808-380B` | `05 00 03 C0` | DVP output 1280x960 (lab); 948 rows arrive with set B, see §3.3 |
| `3814`, `3815` | `31`, `31` | x/y subsample increments for 2x2 (`Lab.cpp:21`) |
| `3820` | `(old & B8) \| 01` | vertical binning on; bit 6 and flip cleared (esp32-camera's binning value) |
| `3821` | `(old & F8) \| 01` | horizontal binning on; mirror cleared |
| `4514`, `4520` | `AA`, `0B` | binning timing (driver's own binned modes) |
| `380C-380F`, `3500-3502`, `350A/B` | from `sessionTiming` / `sessionGainReg` | timing, exposure, gain (today) |
| `4000` | bit 0 cleared | BLC off: raw black ~67 at every gain (today, `hw/Session.cpp:65-68`) |
| `4300` `501F` `5000` `5001` `4001` `4004` | `F8` `03` `06` `00` `02` `06` | ISP RAW set B (`spike/camera-lab:firmware/link/src/core/RegSet.cpp:12`, `run_night.py:21-22`): ISP RAW, DPC only (LENC, gamma, CIP off), AWB and scaler off, the application note's formatter and BLC line values |

Init at `FRAMESIZE_HD` with the size override (the lab's `bin2` mode: `hd=true, resize=true`), two frame buffers,
`CAMERA_GRAB_WHEN_EMPTY`. The HD init keeps SYSCLK at 10 MHz (bench: frame periods matched `sessionTiming` at 10 MHz).

### 3.3 Frame geometry: two in one build

With set B on bin2 the lab got **1280x948** frames, accepted only because keep_short handed short frames over. By the
patch's own rule a short frame goes at the next VSYNC, so (inferred, not logged) patch 4's early hand-over never ran
with set B. Why 12 rows are missing is not known (the ISP likely takes border lines for the DPC window); rows 0-11 of
what arrives are excluded by the ruling anyway. Design:

- Override the DMA size to exactly 1280x948 (keep_short off): a complete frame then has `len == fb_size`, patch 4 hands
  it over at its last EOF, and a short frame is an error again (dropped, as upstream). Bench check B1 (task 1); if the
  exact override drops frames, B1 tries the DVP output height 948 (`380A:380B = 03 B4`) as well.
- Store all 1280x948 in files (FITS NAXIS 1280x948). Columns 1244+ read +5 ADU after calibration: keep them, exclude
  them from statistics.
- Bayer phase: BGGR was proven for SNR RAW with the colour bar pattern; set B changes the formatter (`4300=F8`
  vs `00`). Bench check B2 (colour bar `503D=80` on bin2 + set B, 2026-12-10) measured **GRBG** (2x2 positions 00 and
  11 green, 01 R, 10 B): `kBayer`, BAYERPAT, the preview, the demosaic and the white balance of binned runs read GRBG;
  the full-resolution paths keep BGGR (they write no colour).

`hw/Session` gets one geometry per run instead of constants: **full** (frame buffer 2560 wide, files 2556x1920, star
image 639x480, one buffer, SNR RAW setup) for the guide loop, Frame loop and `snapStars`; **binned** (1280x948, star
image 640x474, two buffers, binned setup) for sessions, single shots and dark runs. Every place that has 2556x1920 or
639x480 today:

| Consumer | Today | Binned runs | Effect |
|---|---|---|---|
| `hw/Session.cpp:56-63` (`kFbW`, `kW`, `kH`, `kBinW`, `kBinH`), asserts `:85-89` | 2560/2556 x 1920, 639x480 | 1280 x 948, star image 640x474 | Constants become the run's geometry (from the header for a re-stack, §5.7); the full-res values stay for the full runs. |
| `core/MemBudget.hpp:26-47` | sizes from 2560x1920 | §5.8 tables | Binned sizes added beside the full-res ones; the 4.9 MB one-block rule stays for the full runs. |
| `core/Frame.hpp:18-19`, `core/Optics.hpp:18-19`, the solver's scale window | full res | unchanged | The Frame loop and solve stay full res. |
| `hw/Solve.cpp:38` `kW/kH`, `core/Solve.cpp:1238` `solveStarsFromBinned` | 2556x1920 | `snapStars`: unchanged; `"source":"session"`: the session's geometry in sensor px, 2560x1896 | `session::lastStars` also returns the geometry its stars came from. The 948-row centre is uncertain by up to 12 binned rows (which rows the ISP drops); B1 tells. |
| Guide offsets from a session (`hw/Session.cpp:1785` `fx * kStackBin`) and the calibration `GDE2` | full-res px | same units (star image = 4 sensor px) | Guide calibrations stay valid. |
| `stackEvenShift` (`core/Stack.cpp:166`) and `FrameInfo` `dx/dy` | even full-res shift | even shift in binned-frame px (keeps the Bayer phase) | Alignment resolution 2 binned px = 4 sensor px = 1 star-image px. |
| FITS `XPIXSZ`/`YPIXSZ`/`PIXSCALE` (`core/Fits.cpp:110-111`, `core/Optics.cpp:584`) | sensor pitch | 2x pitch, 2x scale | Plus `XBINNING`/`YBINNING` 2 (§6). |
| Card room per frame (`hw/Session.cpp:82-83`), page's `gbOf` (`app/ses.js:16`) | 9.8 MB | 2.4 MB | "GB" estimates shrink 4x. |
| Card transfer buffer `kMemCardIo` (`core/MemBudget.hpp:36`) | 4 rows x 2556 x 2 = 20 KB internal | 4 rows x 1280 x 2 = 10 KB | Only binned runs write frames now (the full runs keep none; old runs are refused, §5.7): 10 KB internal back. |

### 3.4 Memory: lab vs release, internal RAM

Measured: lab `b2d0900` (TinyUSB in, FITS headers moved to PSRAM) `cam ready` 21.4 KB internal free; lab `fec460c`
(camera DMA block held for life) 36.8 KB; the lab's `.dram0` heap start 0x3fcbca88 vs release 0x3fcb70b8 (~22.5 KB more
static in the lab, TinyUSB's ~33 KB minus the 11.5 KB moved out). Before the lab, the 2026-12-07 bench logs (night-tools
build) show `heap cam ready: internal free 49-51 KB, largest 31732, PSRAM free 6.23 MB, largest 6.16 MB`. **Task 1 takes
a fresh boot log of today's release build.** The RAW DMA reserve (~30 KB, `hw/Mem.cpp:48`) is taken at boot and lent
to RAW inits, outbound TLS, the live view setup and a re-stack's card buffer (`firmware/link/CLAUDE.md`, "Internal RAM
and TLS").

Patch 3 as the lab used it (the block owned by the driver for life, live view included) would end the lending: TLS
would see roughly the live view's own 16 KB more but lose the 30 KB loan, about 14 KB less than today (estimate). The
release also keeps the background update check that the lab removed (`3a9c436`: its TLS session broke the reserve).
So the design passes the reserve block **to the driver for RAW inits only** (`esp_camera_oafe_dma_buffer(block)` before
`initRaw`, cleared after `deinitRaw`), instead of freeing it and hoping the driver's `malloc` lands in the hole. The
live view keeps its own buffer and the TLS lending is unchanged. A RAW init that finds the block lent to TLS waits for
it or refuses `lowmem`, as today. TinyUSB stays out, so none of the lab's 22.5 KB comes along.

Block size: the release reserve is 30720 bytes (`core/MemBudget.hpp:29` `kMemRawDma`, 2 x 6 lines of 2560); the lab
block was 32768 (`CONFIG_CAMERA_DMA_BUFFER_SIZE_MAX`). Patch 3 uses the app's block only when the init's DMA buffer fits
it and silently falls back to `malloc` otherwise, so task 1 logs the DMA buffer size of the 1280-wide HD init (expected
2 x 12 lines of 1280 = 30720) and the reserve is sized to the larger of the two inits, with a log line when the
fallback happens.

## 4. Exposure limits, presets, counts

**What today's code does (verified 2026-12-09 against `core/Session.cpp:235-248` and the BACKLOG measurements).**
`sessionTiming` plans up to `kOvLinesMax` 65500 lines with the smallest HTS (2844 minimum), and writes VTS = lines + 8
(`hw/Session.cpp:578`). The sensor's VTS saturates at 0x7FFF, so every exposure whose planned VTS passes 32767 (asked
over 9.317 s) is cut to about 32767 x HTS / 10 MHz:

| Asked | HTS planned | VTS planned | Real exposure (computed) | Measured (BACKLOG Bugs) |
|---|---|---|---|---|
| up to 9.3 s | 2844 | up to 32767 | as asked | - |
| 10 s | 2844 | 35170 | 9.32 s | 9.3 s |
| 15 s | 2844 | 52751 | 9.32 s | - |
| 20 s | 3054 | 65496 | 10.0 s | 10 s |
| 25 s | 3817 | 65504 | 12.5 s | - |
| 30 / 40 / 50 s | 4581 / 6107 / 7634 | ~65500 | 15.0 / 20.0 / 25.0 s | 15 / 20 / 25 s |

Every release so far does this, in every RAW run that asks for more than 9.317 s: sessions, dark runs, and the guide
loop, Frame loop, autofocus and solve between 9.32 and 10 s (`cfg::kGuideExpMax`, `kFrameExpMax`, `kAutoExpMax` are
10 s; the solve accepts up to 50 s, `core/Solve.cpp:1542`, `app/index.html:181`). What it means:
- **Old FITS over 9.317 s** carry the asked EXPTIME, not the real one. session.txt's exposure line holds lines and HTS
  (`hw/Session.cpp:1712`): lines over 32759 mean the real exposure was about 32767 x HTS / 10 MHz. Nothing rewrites them.
- **Old masters over 9.317 s** were exposed as short as their lights, so old pairs matched each other. After the fix a
  true 20 s light would pair, by name (`darkName` of the planned exposure: `20s_x4.fits` before and after) and by
  EXPTIME (`darkMatches`, `core/Session.cpp:342-358`), with a master that holds half its dark signal. Task 2 therefore
  writes a new card `OAFEVTS` (the VTS written, lines) into every FITS a RAW run writes, and `darkMatches` refuses a
  master over 9.317 s without it (logged "made before the exposure fix"). The same check makes such a master count as
  missing for the presets' "no dark yet" marks and Create dark frames (`haveMaster`, `hw/Darks.cpp:95`, today a `stat`
  only) and for the dark advice after a session (`hw/Session.cpp:967-975`), so the user is offered the dark again and
  the new master overwrites the old file. Task 6's keyed names later make every old master unused anyway.
- **Sessions over 9 s from before the fix** stay as they are; their re-stack pairs with an old master only when that
  master is under 9.317 s (the guard), and after task 8 every old full-resolution run is refused anyway (`oldrun`, §5.7).

**The fix** (task 2): `kOvLinesMax` 65500 -> 32759 (`core/Session.hpp:140`; VTS = lines + 8 <= 0x7FFF), a test that
`vts <= 32767` for every exposure, `kSessionExpMax` 50 -> 26 (`core/Session.hpp:13`). 26.8 s (32759 lines x HTS 8191)
is the **maximum at the current 10 MHz sensor clock**. Beyond it: extra lines, night mode and FREX gave no longer frame
(bench 2026-12-09); a slower sensor clock (the lab's `div`, `spike/camera-lab:firmware/link/src/hw/Lab.cpp:434` and the
`set_pll` sys_div at `:504`) stretches every period and the lab accepts `exp <= 53.6 x div` (`:1036`), but those frames are
untested beyond the black shift already on file (black 67 -> 140-190 with a slower SCLK, BACKLOG Bugs): a BACKLOG bench
check (task 2 writes it).

- The bench set every exposure with HTS fixed at 0x1FFF (`run_night.py:23,101-106`); `sessionTiming` picks the smallest
  HTS that fits (3053 at 10 s, 6106 at 20 s). Darks and lights always share it, so the calibration holds either way; one
  cheap dark pair in task 1 compares the two (open question 3).
- **Frame presets list** (`core/Darks.cpp:20` `kDefaultText`, today 15 pairs 10-50 s x1/x2/x4): new default
  `10x2,10x4,20x2,20x4`. A stored or typed pair over 26 s is dropped like a gain over 8 today (`darkPairsParse`
  `dropOver`); a list left empty restores the defaults.
- **Frames per master** (`core/Darks.hpp:14`): 20 -> 30 (ruling 30-40; 30 keeps a 4-pair run near 35 min, §5.8).
- **Stored settings rule**: every old master is full resolution and unusable (§6), so the dark list starts fresh: new NVS
  keys `darkpairs2`/`darkfrm2` (`hw/Darks.cpp:27-28`); the old keys are left as they are. The page's `oae-ses-shots`
  (`app/ses.js:33`, today `stored === "10" ? "10" : "20"`) becomes `stored === "20" ? "20" : "10"`: the value is stored
  only on a change, so a stored 20 was the user's pick and stays.
- **Shots**: 10 (default) / 20, as `sessionPostVerdict` already allows (`core/Session.cpp:44`).
- **Auto** (`core/Session.hpp:90-94`): gains x2/x4 (x1 goes from the picker, `app/ses.js:27`); ladder
  `{1, 2, 5, 10, 20}` (30/40/50 go); probe 5 s and target 170 unchanged (not re-benched).
- **Advanced** form (`app/index.html:604`): exposure 0.01-26 s; gains x1..x8 stay (the ruling drops only beyond x8).
  The solve exposure (`app/index.html:181`, `core/Solve.cpp:1542`) also caps at 26 s.
- **Time estimates**: with two buffers a frame costs its exposure (the save overlaps the next one). `darkPairSeconds`
  (`core/Darks.cpp:176`: today `frames * (frame + 3 s)`) and the page's `count * (exp + 2)` (`app/ses.js:50`) become
  `frames * max(frame, save)` plus init, settle, 10 bias frames and the stack; save 1.3 s and frame reads 0.9 s per frame
  measured (§5.8), the rest from B7.

### 4.1 Phone page, text keys, wiki

The page changes little; the Link's numbers drive most of it.

| Where | Change |
|---|---|
| Session picker (`app/ses.js:20-35`, `app/index.html:246-247`) | presets from the new list; Auto x2/x4 only; shots default 10 (stored-value rule above) |
| Line under the picker (`app/ses.js:48-57`) | minutes at one exposure per frame; GB at 2.4 MB per frame (`gbOf`, `:16`) |
| Advanced form (`app/index.html:604`), solve exposure (`:181`) | exposure max 26 |
| Settings > Camera, Frame presets (`app/camset.js:16-60`, `app/index.html:417-418`) | placeholder `10x2, 10x4, 20x4`; frames default 30 (`makeDarks` fallback `camset.js:52`) |
| After a light session (`app/ses.js:208-216`, the `darkLater` flow) | unchanged (the dark offer after Auto/Advanced stays; no fresh-darks offer) |
| Images page | an old master labelled "old (full resolution)" |
| Last stack card, re-stack | the `oldrun` refusal (§5.7) |

Changed English text (`app/lang/en.js`): `sesInvalid` (:160) and `help_sesExp` (:437) 0.01-26 s; `slvInvalid` (:169)
26 s; `help_sesTitle` (:240) 1280x948 2x2 binned ISP RAW instead of 2556x1920 SNR RAW; `help_sesPreset` (:732) Auto
x2/x4; `help_sesShots` (:733) 10 default, 20 a little better; `darkBadPairs`, `help_darkPairs`, `help_darkFrames`
(:760-762) 26 s, x2/x4 examples, default 30 and "take them the same night as the lights, at the same temperature". New
keys: `imgDarkOld`, the `oldrun` error text. Each changed or new key goes into all 5 `app/lang/*.js`
(`tools/check_app_text.py` in the gate). Task 2 changes only the exposure keys (`sesInvalid`, `help_sesExp`,
`slvInvalid`, `darkBadPairs`, `help_darkPairs`); the rest come with task 9.

Wiki (same change, `CLAUDE.md` rule): Camera-and-Imaging (sessions, presets, darks, binning), Images-and-Sessions (file
sizes, master names, old masters, FITS cards), Glossary (binning, ISP RAW, bias, master dark, k), Onboarding (first dark
run), Link-and-Phone-Guide (Settings > Camera); screenshots again with `tools/wiki_shots/run.sh`. No LCD or settings-table
change (no Drive change), so `tools/lcd_render/render.sh` is not needed.

## 5. Calibration and stacking on the Link

Every formula follows the reference (`reference/calib.py`, `export_stacks.py`; `main.py` variant `d`). Where the Link
cannot do exactly what the PC did (memory, one frame at a time, no 50-frame star mask) it says so in §5.6, and each
deviation has a native test against the reference's own formula on synthetic frames.

### 5.1 Where each step runs

Raw frames go to the card untouched (as today). The camera task calibrates each frame **in memory, only for the star
search** (alignment and in-session guiding need it before the next frame); the stack task calibrates again from the card
while it combines. One pure module, **`core/Calib`** (new, host-tested), holds every formula; `hw/Session` only moves
rows.

| Step | Camera task, per light frame | Stack task, per frame and strip | Stack task, once |
|---|---|---|---|
| Master prep (§5.2) | at session start, inside the 60 s settle (`BridgeConfig.hpp:259`) | - (gets the hot list from the session; a re-stack builds it) | - |
| k fit, frame sigma, temporal sigma (§5.2) | fitted, stored in `FrameInfo`, frame FITS `OAFEK` | read from `FrameInfo` | - |
| Calibrate `L - b - k*X` | star image only (2x2 cells) | full strip | - |
| Master hot list repair (§5.3) | - | yes | - |
| Star search, align (§5.4) | yes (feeds in-session guiding as today, `hw/Session.cpp:1761-1787`) | - | - |
| Combine (§5.5) | - | into the N-frame strip buffer | per strip |
| Star-safe hot rule, cold rule on the stack (§5.3) | - | - | per combined strip (16-row halo) |

No matching master (none made yet, another mode or key): the camera task skips the dark terms (samples over the valid
pixels, k not fitted, X = 0), the star search runs on the ISP-cleaned frame minus its local background (ISP B already
removes ~90 % of the hot pixels: step 1, 7 500 -> 650 at 25 s x4); the stack skips bias/dark/list and still clips and
repairs. Dark sessions take the same path (they are combined, never calibrated).

### 5.2 Bias, master prep, the k fit, the sigmas

**Bias.** The release has no bias today. Each dark pair first takes 10 frames at 0.01 s at its gain (after the
two-frame drop, before the exposure is set and the settle starts; ~6 s plus saves), and stores their median over valid
pixels as `OAFEBIAS` in the master (and `bias=` in its `.txt`). The reference used a per-pixel mean of 20 bias frames
per gain (`calib.py` `master_bias`); the bench found them "flat at 67, temporal noise below 1 LSB". A light uses its
master's `OAFEBIAS`. Why a scalar is enough: the k fit works on high-passed data, so a bias error d only adds a constant
`k*d` to a calibrated frame, which the stack's statistics (MAD, high-pass) ignore; a per-pixel bias master is a later
option if B6 shows structure.

**Master prep** (camera task, during the settle; the float master streamed in rows):
1. X = D - b per pixel.
2. The 99.9th percentile of X over the valid pixels (a 4096-bin histogram); free = valid and X below it (`fit_free`
   without the star mask, which comes per frame).
3. hp(X) with the free mask (`highpass(X, free)`: per Bayer plane, X minus the mean of the free pixels in the
   15x15-plane-pixel box around it; a rolling window of 15 plane rows = 30 frame rows).
4. Samples: every 7th free pixel in raster order (the reference's `frame_sigma` stride, ~160 k): hp(X) as int16
   (ADU x 16) and room for one residual per sample; the free mask as one bit per pixel (152 KB). ~0.8 MB.
5. Hot list (`master_hot_top`): excess = X - median of the 8 same-colour neighbours (offsets +-2, edges reflected); the
   top 1 % over the whole frame (~12 k pixel indexes, uint32, 49 KB). Handed to the stack with the frame list.
6. Binned X for the star search: X summed per 2x2 cell (640x474, int16 x 16), 0.61 MB.

**k fit** (`fit_k`), every light frame (camera task):
- One pass over the frame builds hp(L) at the samples with the same free mask (the bias cancels in the high-pass).
- k = sum(x y) / sum(x x), the slope through the origin, x = hp(X), y = hp(L), over the kept samples. Three fits: after
  the first and the second, r = y - k x, s = 1.4826 x MAD of r over the kept samples, and the kept set becomes every
  sample with |r| < 4 x max(s, 0.3) (chosen again from all samples each time).
- After the star search (§5.4) the samples within 4 star-image px of a found star are dropped and k is fitted again the
  same way (the reference's star mask, dilated by 4 binned-quad px). The box mean is not recomputed (§5.6).
- **Frame sigma** s_f = max(1.4826 x MAD of r over all remaining samples, 0.3) (`frame_sigma`: MAD of hp(C) over every
  7th free pixel; hp(C) = hp(L) - k hp(X) = r). Used by the list repair (§5.3).
- **Fit guard** (§5.6): fewer than 2 000 samples left, k outside 0.2-5, or a standard error over 0.05 -> the previous
  frame's k (1.0 for frame 1), logged `k=fallback`. Everything so far was measured at a 57-61 C die; in the cold the
  dark signal and the fit's leverage are small.

**Temporal sigma** sigma_t, the clip's floor (`export_stacks.py`): the reference takes the std of (C2 - C1) over the free
pixels, clipped to +-20 ADU, divided by sqrt 2, at least 0.3. The Link takes frames 1 and 2 of the run: std of
(r2 - r1) over the samples, clipped to +-20 ADU, / sqrt 2, at least 0.3 (r1 kept in the samples' residual slot). Stored
as `temporal_sigma=` in session.txt and passed to the stack; a re-stack measures it from frames 1-2 in its pass 1.

The noise-repair study's firmware recipe (k on the hot-pixel band, `noise-repair.md` "Recommendation" step 2) is **not**
used: it predates ISP RAW and failed on ISP frames (k 0.50, its hot pixels removed by the DPC).

### 5.3 Repair rules

- **Per frame, master hot list** (`repair_frame`, stack task): a list pixel is repaired when its calibrated value is
  more than 3 s_f above the median of its 8 same-colour neighbours, or its raw value is **255** (saturated). Value:
  the median of its same-colour neighbours that are not repaired in this frame (`repair_at`).
- **On the stack, once** (`prot_rule`): sigma = max(1.4826 x MAD of hp(S) over every 5th free pixel, 0.05), free = valid
  and not within 4 star-image px of a star of the reference frame; bg = S - hp(S).
  - hot: S - max(8 same-colour neighbours) > 6 sigma, unless star-like: the neighbours' median - bg > 1.5 sigma, or the
    mean of the 8 adjacent photosites (other colours) - bg > max(1.2 sigma, 0.08 x (S - bg));
  - cold: min(8 same-colour neighbours) - S > 4 sigma;
  - both masks from the unrepaired stack, then one repair of hot and cold together (`repair_at`).
  The stack is combined strip by strip, so sigma is measured per strip (§5.6), with a 16-row halo (the 15-plane-px box
  needs 14 rows each side, the neighbours 2), so it runs one strip behind the combine.
- The JPEG/viewer path's plain 8-neighbour repair is never used on binned runs (it eats binned stars).

### 5.4 Star search and alignment

The camera task builds the star image as today's `stackBinRow` but from 2x2 cells of the binned frame, minus `k` x the
binned X (when a master matches), minus a local background (median grid of 16 star-image px), valid pixels only, then
`stackFindStars` and `stackOffset`/`stackConfident` as today. This ends the BACKLOG bug "Frame alignment locks onto hot
pixels" (study: 0 hot picks, 19/19 aligned).

**Master check** (stacking report recommendation 8, adopted default (l)): a candidate is dropped where k x the binned X
at its position exceeds 30 % of its flux. It catches the exposure-dependent dark blobs (false stars of flux 80-120 at
25 s x4) without a FWHM threshold, which would depend on the optics. The 30 % is this design's; B6 checks it on the
bench frames (the report's 7 blobs outside the lit disc must go, the 10 rig stars stay).

Timing, binned runs only: guide timing (`hw/Session.cpp:1769,1785`, today `lastReturn - frameMs`) becomes the frame's
own start: `fb->timestamp` (the VSYNC that began its readout) minus one frame period. The settle (`:1634-1649`) counts a
frame only when that start is after the setup plus `kSessionSettleMs` and two frames have gone (the lab's rule,
`spike/camera-lab:firmware/link/src/hw/Lab.cpp:553`, `bf25385`). After a polar nudge (`guide::nudgeHold`, `:1742`) every
frame whose exposure overlaps the nudge is dropped by timestamp (with two buffers there can be two, not one).

### 5.5 Combine

- **N >= 5: sigma clip, kappa 3** (`sigma_clip_mean`). Per pixel, up to 3 rounds: centre = median of the kept values,
  s = max(1.4826 x MAD of the kept values, sigma_t), and the kept set becomes every value with |x - centre| <= 3 s
  (chosen again from all N each round, so a value can come back). Result: the mean of the kept values; none kept: the
  median of all. The MAD scale with the sigma_t floor is what clears a single 40 sigma hit at N = 10 (a plain std
  would stay near it) without over-clipping 8-bit integers (MAD 0 on identical values).
- **N <= 4** (a single shot, a run cancelled after 2-4 frames): plain mean, then the stack repair. N = 1: calibrate and
  repair only. (The reference never stacked under 5.)
- **No level match**: the reference combines the calibrated frames as they are (`export_stacks.py`, `q4.py`); the rig's
  levels did not drift. A real sky that brightens between frames could make the clip reject whole frames: B8 checks it
  (`rejected_pct=` per run), a level match is added only if it shows.
- **N-frame strip buffer** for 5 <= N <= 50: int16 (ADU x 16, calibrated values can be negative), R rows with
  R = clamp(2 MB / (N x 1280 x 2), 8, 64): N = 20 gives R = 40 (2.0 MB), N = 50 gives R = 16.
- **N > 50** (Advanced up to 999): two passes per strip: mean and M2 per pixel (Welford), then a second read keeping
  |x - mean| <= 3 max(std, sigma_t). With N > 50 one outlier barely moves the std (a 40 sigma hit at N = 100 lifts it to
  ~4 sigma, so it is still dropped). It reads the frames twice.
- **Dark sessions** go through the same combiner on the raw frames (no alignment, no calibration, sigma_t from frames
  1-2): cosmic rays and hits no longer enter a master.

### 5.6 Deviations from the reference

| Step | Reference | Link | Why | Native test |
|---|---|---|---|---|
| Bias | per-pixel mean of 20 frames per gain | scalar median of 10 frames per dark pair (`OAFEBIAS`) | memory, a third row stream; bias flat at 67 | calibrated output differs only by a constant from the per-pixel version on a synthetic flat bias |
| Master | plain mean of 10 darks | sigma-clipped (§5.5), 30 darks | hits out of the master; the combiner exists | clip of 30 synthetic darks with 3 hits equals the mean without them |
| k samples | every free pixel | every 7th free pixel | memory (hp(X) for every pixel is 2.4 MB) | k within 1 % of the all-pixel fit at k = 0.8, 1.0, 1.4 |
| Star mask | union of stars over all 9 pairs' 50-frame stacks, dilated 4 | this frame's found stars, dilated 4; box mean not recomputed | one frame at a time | k with stars present within 1 % of the fit on the star-free frame |
| Fit guard | none | previous k on few samples, k outside 0.2-5, SE > 0.05 | cold nights, bad frames | guard triggers on few samples and a flat X |
| sigma_t | std of clipped (C2 - C1) over free pixels | std of clipped (r2 - r1) over the samples (high-passed) | the full C1 is not kept | within 5 % of the reference on synthetic pairs |
| Stack rule sigma | MAD over the whole stack | MAD per combined strip | the stack is never whole in memory | per-strip result equals the whole-image result on a uniform synthetic stack |
| N <= 4, N > 50 | not tested | plain mean; two-pass clip | single shots; Advanced up to 999 | two-pass removes a 40 sigma hit at N = 100 |
| Master check | none (the 50-frame star mask) | k x binned X at the star's cell minus the median of the 5x5 border, against 30 % of the flux | the dark level alone would drop faint real stars | a blob of 100 with 80 in X goes, a star of 1000 stays |
| Stack rule adjacent test | other colours' photosites against this plane's bg | each adjacent photosite against its own plane's bg (the reference script changed with it, 2026-12-09) | a sky with colour kept every hot pixel of its darkest plane | planes at B +0, G +3, R +6 ADU: hot pixels go, 1-px stars stay on every plane |

### 5.7 Re-stack and old runs

`POST /api/cam/stack` (`hw/Session.cpp:2223`, `prepareFromFiles` `:701`) reads W, H and the mode from frame 1's header
(`NAXIS1/2`, `OAFEMODE`). A binned run: pass 1 refits k per frame from the files (the frame header's `OAFEK` is only a
record), rebuilds the hot list and measures sigma_t from frames 1-2; pass 2 is the same pipeline as a session's stack.
A run with no `OAFEMODE` (an old full-resolution SNR RAW run) is refused with the new error `oldrun` (its stack JPEG and
FITS stay as they are). The stacker still takes W, H and the star-image factor as run parameters, so a later
full-resolution mode adds bench data and tests, not a second stacker.

### 5.8 Memory and timing

PSRAM 8 MB; about 6.2 MB is free at a session start (session.txt heap lines, 2026-12-07). Sizes from 1 213 440 pixels
per binned frame.

Capture (camera task, binned run):

| Buffer | Today (full res) | Binned |
|---|---|---|
| RAW frame buffers | 1 x 4.92 MB (one block) | 2 x 1.21 MB = 2.43 MB |
| Star image 640x474 uint16 | 0.61 MB | 0.61 MB |
| Binned X for the star search | - | 0.61 MB |
| Samples (hp(X), residual, free bit mask) | - | 0.8 MB |
| Hot list (top 1 %) | - | 0.05 MB |
| Master prep rows (32 float rows of 1280) | - | 0.16 MB |
| session.txt head, FrameInfo (+ k, s_f: 8 B/frame) | 3 KB + 8 B/frame | 3 KB + 16 B/frame |
| **Total** | **~5.5 MB** | **~4.7 MB** |

Stack (stack task, RAW released; binned, N = 20):

| Buffer | Size |
|---|---|
| N-frame strip buffer (R = 40) | 2.0 MB |
| Master D rows for a strip plus the drift halo (uint16 ADU x 256, as `darkBuf` today, `hw/Session.cpp:995`) | (40 + 64) x 1280 x 2 = 0.27 MB |
| One calibrated frame strip (float, 16-row halo) | 0.37 MB |
| Combined strips (float: the stack rule runs one strip behind, two strips + 16 rows) | 0.49 MB |
| Colour preview 640x474x3 uint16 | 1.82 MB |
| Noise crops (2 x 256^2 float + 2 x 256^2 byte) | 0.66 MB |
| Hot list | 0.05 MB |
| **Total** | **~5.6 MB of ~6.2 MB** (drop R to 16 if B4 shows less) |

Frames 1 and 2 need two residual slots, not one (frame 1's r1 is kept while frame 2's hp(L) is fitted, for the
temporal sigma): one more int16 per sample, ~0.3 MB during those two frames (`core/Calib`, task 5).
A re-stack's pass 1 also holds the samples (0.8 MB) before the strip buffer is taken. The whole master (2.4 MB as
uint16) would fit beside the session but not beside the stack; it stays streamed per strip as today.

Internal RAM: camera DMA ~30 KB (the reserve block, §3.4); card transfer buffer 10 KB at 4 binned rows (was 20 KB).

Timing. **Measured**: binned frame save ~1.3 s (lab); frame cadence = exposure with two buffers; card reads 2.6 MB/s on
the release (2026-12-07 dark runs: "frame reads 187 MB in 71 s", 20 KB transfers), so about 0.9 s per binned frame
(an estimate with task 4's 10 KB buffer; B7 measures it). **Estimates** (PSRAM
~40-80 MB/s, one core; B7 reads the real step times from session.txt):

| Step | Work per binned frame | Estimate |
|---|---|---|
| Frame stats (exists) | one 1.2 MB pass | 15-30 ms |
| Masked box mean + hp(L) at the samples | one 1.2 MB pass with 15-row rolling sums | 30-60 ms |
| k fit (+ refit) | 160 k samples, 3 fits, twice | 10-20 ms |
| Calibrated star image + local background + star search | 1.2 MB pass + 300 k px | 50-100 ms |
| Camera-side total | | **0.1-0.2 s**, beside a 1.3 s save, both inside the next 10-20 s exposure |
| Master prep at session start | 2 reads of the 4.9 MB float master + median of 8 per pixel + box mean | 3-6 s, inside the 60 s settle |
| Stack: frame reads | 2.4 MB per frame at 2.6 MB/s (measured with 20 KB transfers; the 10 KB buffer may be slower) | ~0.9 s per frame |
| Stack: calibrate + list repair | 1.2 M px x ~5 ops + 12 k candidates | 30-60 ms per frame |
| Stack: sigma clip, N = 20 | 1.2 M px x up to 3 rounds of a 20-value median | 2-5 s per stack |
| Stack: hot/cold rules (box mean, 16 compares) | 1.2 M px | 0.3-0.6 s per stack |
| Stack: colour JPEG 1280x948 | a quarter of today's pixels | about a quarter of today's time |
| **Stack of 20 frames** | | **~30-50 s**, against 200-400 s of exposure |

## 6. Card, names and FITS

**Mode key**: `b2ispB` (hardware 2x2, ISP RAW set B). **Temperature key**: the sensor temperature in 5 C steps, `notemp`
while there is no sensor (the ESP32 die temperature is never the key; it is recorded as `OAFEDIE` for information).
A later sensor fills the same field as `t<C>`, C = 5 x round(T / 5) (`t-5`, `t0`, `t5`, `t10`): no name or FITS format
change. Both are in every master's name and FITS, and `darkMatches` (`core/Session.cpp:342`) compares them besides size,
exposure, gain and type, so a light only ever subtracts a master made with the same registers, binning and temperature
step (the lab's `OAFEREGS` rule).

**Masters**: `OAFE/DARKS/<exp>s_x<gain>_b2ispB_notemp.fits` and `.txt` (`core/Session.cpp:333` `darkName`,
`core/Darks` `darkNameFor`). `core/Files.cpp:295` `darkKey` parses the two suffixes (tail first, as the lab did under
`OAFE_REGSET`); `core/SdCheck` already accepts any `DARKS/*.fits|*.txt` and removes `*.part` there at mount
(`core/SdCheck.cpp:190-198`), so no layout change. No sidecar file: master prep runs at session start (§5.2).

**Frame count is recorded, not keyed**: the master's `STACKCNT` (darks combined) and `frames=` in its `.txt`. A completed
dark run for a key replaces the master when it has **at least as many frames** as the old one (`STACKCNT`); with fewer
it keeps the old master, saves its run in `DARKRUNS` as usual and logs `master kept: OAFE/DARKS/<name> has <n> frames`.
The ruling's words are "a run with more frames ... replaces"; "at least as many" is this design's reading, so a fresh
same-count run (tonight's temperature, the default 30) is not thrown away (for the user to confirm). The new master is
written as `<name>.fits.part`, then the old one removed and the part renamed: a cut leaves the old master or a `.part`
that the mount check removes, never a half-written master.

**Old masters** (full resolution, SNR RAW, 10-20 frames, names without a key): kept, never deleted or renamed. They no
longer count for the Frame presets' "no dark yet" marks (another name) and the Images page lists them labelled "old
(full resolution)"; the user deletes them when ready. The bench card's lab darks are lab files under `OAFE/LAB`, not
masters.

**FITS cards** (8-character keys; `core/Fits.hpp:26-42` gains fields for them):

| Card | Frame (16-bit) | Master dark (-32) | Stack (-32) |
|---|---|---|---|
| `XBINNING`, `YBINNING` = 2 | yes | yes | yes |
| `XPIXSZ`/`YPIXSZ`, `PIXSCALE` | 2x pitch, 2x scale | - | 2x |
| `OAFEMODE` = `'b2ispB'` | yes | yes (matched) | yes |
| `OAFETEMP` = `'notemp'` (later `'t5'` etc., plus `CCD-TEMP`) | yes | yes (matched) | yes |
| `OAFEVTS` (VTS written, lines; task 2) | yes | yes | yes |
| `EXPTIME` | true | true | one frame's |
| `OAFEDIE` (ESP32 die C, `temperatureRead()`, information only) | at readout | mean of the darks | mean of the lights |
| `OAFEK` (k fitted live) | when a master matched | - | - |
| `OAFEBIAS` | - | median of the bias frames | the one used |
| `STACKCNT` | - | darks combined | frames combined |
| `HISTORY` | - | "sigma-clip kappa 3, x % rejected" | bias, dark name and k range/median, list repairs per frame (median), combiner and % rejected, stack repairs hot/cold |

**session.txt**: the head's text (`hw/Session.cpp:1708-1719`) says ISP RAW set B, 2x2 binned, 1280x948, the valid-pixel
rule; each frame line adds `k=`, `sigma=`, `die=` (and `k=fallback`); the end block adds `temporal_sigma=`,
`rejected_pct=`, `repair_hot=`, `repair_cold=`, `bias=`. A dark master's `.txt` adds `bias=`, `die=`, `mode=`, `temp=`,
`frames=`.

## 7. Decisions

### 7.1 Ruled by the user (2026-12-09)

- **(a) 30/40/50 s presets: dropped.** Presets 10 and 20 s, cap 26 s (the study finds no SNR reason to go long;
  dark-residual blobs grow with exposure and 25 s x4 starts to clip).
- **(b) Binned 2x2 (1280x948) ISP RAW set B** for sessions, single shots and dark runs; full resolution later as its own
  Moon/planet mode with its own mode key. Photo rule rewritten (§9.1).
- **Scope: guide loop, Frame loop and solve stay as today.** Their switch is a BACKLOG item gated on a sky or bench
  check of the guide star's SNR and the solve's star count (task 10).
- **(d) Masters keyed by exposure x gain x sensor temperature in 5 C steps**, `notemp` for now; frame count recorded
  with the master; a run with more frames replaces it (§6, read as "at least as many"). No fresh-darks offer after a
  session (the old proposal and its text key `darkFreshAsk` are dropped).

### 7.2 Adopted defaults (the user may veto any)

| | Decision | Default adopted | Alternatives |
|---|---|---|---|
| (c) | USB drive | lab only this round; its own round later if wanted (it moves the native port to TinyUSB for good: flashing by 1200-baud touch or BOOT, JTAG lost, the console and the serial-read trap change, ~22-33 KB static internal RAM) | release console command; Settings toggle |
| (e) | Bias source | scalar from 10 bias frames per dark pair (§5.2) | a bias master per gain; a constant 67 |
| (f) | Auto | kept with x2/x4 and the ladder up to 20 s | drop Auto |
| (g) | Default preset list | `10x2,10x4,20x2,20x4` at 30 frames (~35 min of darks) | add 15 s pairs |
| (h) | Dark runs under `OAFE/DARKS/RUNS` | deferred; `DARKRUNS` takes binned runs unchanged | move now |
| (i) | Sigma clip above 50 frames | two-pass (§5.5) | cap Advanced at 50 frames |
| (j) | Camera DMA block | the reserve block handed to the driver for RAW inits only, lending kept (§3.4) | the lab's block-for-life, if B4 shows the TLS margin holds without the loan |
| (k) | Stored dark list | new NVS keys `darkpairs2`/`darkfrm2`, fresh defaults | keep the old list minus pairs over 26 s |
| (l) | Re-stack of old full-res runs; star finder | refused with `oldrun` (§5.7); the star finder's master check (§5.4, open question 1) | run them through the new pipeline; keep today's stack code beside the new one; no master check |

## 8. Risks and test plan

**Risks**
1. **Calibration on device vs the PC, and in the cold** (largest): every number comes from a warm (57-61 C die) indoor
   rig with no sky gradient and no faint stars; in the cold the dark signal is several times weaker, the k fit's
   leverage drops and the fit guard decides more. Mitigation: native tests against the reference's formulas, a Link-vs-PC
   re-stack of the bench frames (B6), the fit guard, `k=`/`sigma=` per frame in session.txt for the first sky nights.
2. **The sensor's DPC on small stars**: never captured (rig stars ~7 px wide). On a sharp night it may eat 1-2 px star
   cores in sessions and in in-session guiding. Mitigation: B8. The guide loop, Frame loop and solve are not exposed.
3. **Driver patch in the release build**: the vendored esp32-camera overrides the managed one in every env (the lab's
   mechanism, `spike/camera-lab:firmware/link/CMakeLists.txt:7-10`, made unconditional; registry entry and
   `dependencies.lock` unchanged, the copy is in git so CI's clean worktree has it); a component update must re-apply 4
   patches. Patches 1 and 4 act only on a size-override init, patch 3 only when the app passes its block.
4. **Two geometries in hw/Session**: a constant left at the full-res value in a binned path (or the reverse) is a silent
   wrong size. Mitigation: the geometry is one struct passed to every helper; the asserts check both sets; the
   `OAFE_SESSIONTEST` runs both (a session and a solve exposure).
5. **Internal RAM / TLS margin** after patch 3 (§3.4): measured, not estimated, before the round ships (B4).
6. **948-row frames**: an exact-size override that the sensor does not meet would drop every frame (B1).
7. **Bayer phase under set B** (B2): a wrong phase swaps colours in every JPEG.
8. **Settle and nudge timing with two buffers**: a frame exposed during a move or the settle reaching the stack.
9. **Sky level drift** with no level match (§5.5): whole frames clipped. B8.

**Native tests** (`test/test_core/`, synthetic frames: a Bayer background + per-pixel dark map x k + Gaussian stars +
hot/cold pixels + read noise, 8-bit quantised; GoogleTest, `-Werror`):
- `core/Calib`: `validPixel` edges; the masked box high-pass equals a direct masked mean; free pixels at the 99.9th
  percentile; k fit recovers k to 1 % at 0.8/1.0/1.4 with stars and saturated pixels present, refit after the star mask,
  fit guard triggers (few samples, flat X); frame sigma = MAD of the residual; hot list = the injected hot pixels (top
  1 %); list repair touches only outliers now and pixels at 255; star-safe rule keeps 1- and 1.5-px stars (peak >= 0.9)
  and removes isolated hot pixels; cold rule; sigma_t from frame pairs; every §5.6 deviation test.
- Combiner: N-buffer clip removes injected 40 sigma hits at N = 5, 10 and 20 and a trail in one frame, rejects ~0.27 % of
  Gaussian samples, the floor stops over-clipping on quantised values, a value can come back between rounds; N <= 4
  mean; N = 1; N > 50 two-pass.
- Star image: 2x2 cells of a binned frame; the master check drops a dark blob, keeps a star.
- `core/Session`: `sessionTiming` never gives VTS > 0x7FFF, 26 s max, the Auto ladder, `darkName`/`darkMatches` with the
  mode and temperature keys, NAXIS and `OAFEVTS`, counts 1/10/20.
- `core/Darks`: new defaults, pairs over 26 s dropped, 30 frames, time estimate with two buffers and bias frames.
- `core/Files` `darkKey` with and without the suffixes; `core/SdCheck` accepts the new names and the `.part`; `core/Fits`
  new cards fit 2880; `core/MemBudget` binned sizes and refusal beside the full-res ones.

**Bench checks** (`docs/bench-test.md`, Camera and imaging, new items; B1-B3 and the HTS pair in task 1):
- B1 frames arrive as 1280x948 with the exact override, no drops over 50 frames, `fb->len` logged; which 12 rows are
  missing (compare a binned and a full-res frame of the same scene).
- B2 colour bar test pattern on bin2 + set B: measured GRBG, not BGGR (2026-12-10); `kBayer` fixed.
- B3 cadence: 20 x 10 s and 20 x 20 s frames at the exposure, settle and nudge drops by timestamp.
- B4 heap: boot `tasks up`/`cam ready`, `session RAW and buffers`, `stack buffers taken`; the self-test's `tls.github`
  margin with a session just ended; a GitHub update check during a dark run (refused or waits, never breaks the RAW init).
- B6 Link vs PC: the 2026-12-08 frames of one pair (20 s x4, 50 lights, 10 darks) arranged as a run folder and master
  (a throwaway bench script in `plans/archive/camera/bench/`, headers rewritten with the true EXPTIME and the new cards),
  re-stacked on the Link; bg sigma, hot/cold counts and star-4 SNR within 10 % of the stacking report's (d) column, and
  `reference/export_stacks.py` run on the same frames for a pixel-level comparison of k per frame.
- B7 a full rig night in the release build: Create dark frames (4 pairs x 30), sessions 10 and 20 frames per pair, the
  `oldrun` refusal on an old full-res run, the master replacement rule, step times from session.txt.
- B8 first sky night: in-session guide star SNR and stack star peaks against a full-res SNR RAW session on the same field
  (the DPC question); `k=`/`sigma=`/`rejected_pct=` per frame in the cold.
- `OAFE_SESSIONTEST` (`src/selftest/SessionRun.cpp`) updated for binned frames and the 26 s cap (its ladder runs to 50 s
  today); the whole self-test.

**Gate**: `bash tools/gate.sh` (native tests, the build, `tools/check_app_text.py` for every new key in all 5
languages, the leak scan, board builds).

### 8.1 Bench results (2026-12-10, release build on the bench Link, no rig)

- B1: 50/50 binned set B frames 1280x948 (len 1213440), 0 FB-SIZE drops with keep_short off. HD bin2 init DMA 30720 B.
- B2: the Bayer phase under binned set B is GRBG (sensor colour-bar test pattern), not BGGR; fixed in t12.
- B3: frame period 10002.5 ms at 10 s, 20005 ms at 20 s; settle drops as designed.
- B4: boot internal free/largest at `cam ready` 39044/27636 B (t12 build); PSRAM free ~8.28 MB. Task stack
  high-water: stack task 5728-5840 B left of 12 KB (864 B of 8 KB before t12), camera 2512 B, SD 4836 B.
- B6: open (needs the 2026-12-08 frames written to the card; the lab USB drive is read-only). PC reference
  reproduced: k 1.392-1.415 per frame, sigma 0.805, star-4 SNR 49.8.
- B7: replacement rule (a 10-frame run keeps a 30-frame master) and the `oldrun` refusal work; update checks refused
  during runs; no watchdog reset; live view returns after the stack. Timing: per frame max(exposure, ~8.7 s) with a
  master (calibration 6.9-7.1 s, save ~1.5 s), master prep ~18 s, stack 50 s + ~5.5 s per frame (N=20: 159-162 s).
  One exposure slot lost per ~20-frame run at random (camera-driver stall suspected; logged, BACKLOG).

## 9. Contradictions with the rulings and the written rules

1. **Photo rule (resolved by ruling (b)).** `firmware/link/CLAUDE.md` "Photos at the sensor's best" and
   `docs/architecture.md:523` require the sensor's largest frame by default. Task 4 rewrites both (the ruling is made,
   and tasks 4-9 read these files) to: "Every photo the
   Link keeps (session frames and stacks, single shots included; dark runs and masters) uses the session RAW mode by
   default in the code, never a setting: hardware 2x2 binned ISP RAW set B, 1280x948, 8-bit (ruling 2026-12-09). A
   full-resolution mode, when added, is its own mode key. The guide loop, Frame loop and plate solve keep the full
   2560x1920 SNR RAW frame (they keep no photo). A limit that keeps a photo below the sensor's 2592x1944 / 10 bits is
   reported, never silent." Plus a Decisions line in the root `CLAUDE.md`.
2. **Masters keyed by exposure x gain x temperature vs no sensor.** With `notemp` one master per pair still cannot be
   at every night's temperature; k scaling covers the mismatch at the cost of master noise x k. The help text asks for
   darks the same night; the temperature sensor (BACKLOG) fills the key later.
3. **948 vs 960 rows.** The bin2 table asks for 960; set B delivers 948, and the ruling's edge rows are counted on the
   948. Unexplained (§3.3, B1).
4. **Mean vs sigma clip.** `noise-repair.md` recommends a plain mean when no frame shifted; the 12-09 ruling says sigma
   clip. The ruling wins (no plain mean except N <= 4).
5. **Bench conditions vs release defaults.** The bench used HTS fixed at 0x1FFF and `settle=0` with a separate warm-up;
   the release uses `sessionTiming`'s smallest HTS and a 60 s settle. Not a conflict for calibration (darks and lights
   match); task 1 compares one dark pair at both HTS.

## 10. Task outline (for plan.md)

| # | Task | Size | Bench |
|---|---|---|---|
| 1 | Bench spike on the bench Link (needs a flash: the user's go): release boot heap log, the HD init's DMA buffer size, B1 (exact 1280x948, which rows), B2 (Bayer under set B), B3 (cadence, timestamp settle), the HTS pair. Decides §3.3 and the reserve size. | M | yes |
| 2 | Exposure fix: `kOvLinesMax`, `kSessionExpMax` 26, VTS test, `OAFEVTS` and the old-master guard, Auto ladder, Advanced and solve max 26, `dropOver` for exposure, exposure text keys in 5 languages, BACKLOG (bug closed, slower-clock check), CHANGELOG. Ships alone. | S | no |
| 3 | Vendor the patched esp32-camera for every env (patches 1-4, patch 4 gated on the size override), `PATCHES.md`, `THIRD_PARTY_NOTICES.md`, `firmware/link/CLAUDE.md` Layout; nothing calls the new API yet. | M | no |
| 4 | Binned RAW for sessions, single shots and dark runs: the run geometry (full and binned), the binned setup table, two buffers, timestamp settle/guide/nudge, recovery, the reserve block to the driver, FITS binning cards, session.txt text, `lastStars` geometry, `OAFE_SESSIONTEST`; the Photo rule rewrite and the root `CLAUDE.md` Decisions line. | L | B1/B2 first |
| 5 | `core/Calib`: valid and free pixels, masked box high-pass, k fit and guard, frame sigma, sigma_t, hot list, list repair, stack rule, combiners (N-buffer, two-pass, small N), star image and master check; native tests against the reference. | L | no |
| 6 | Masters: bias frames in dark pairs, names and cards with mode and temperature keys (`darkName`, `darkNameFor`, `darkKey`, `darkMatches`), the replacement rule and `.part` swap, new presets and 30 frames under new NVS keys, time estimates. | M | no |
| 7 | Live calibration in `capture()`: master prep in the settle, k, s_f and sigma_t per frame, calibrated star search with the master check feeding alignment and in-session guiding, `OAFEK`, per-frame log. | M | no |
| 8 | Stack rewrite: geometry from the header, per-strip calibrate + list repair + combine, stack rule, dark masters through the combiner, re-stack (pass 1 refit, `oldrun`), HISTORY cards, memory constants, JPEG at the new size. | L | B2 for the colour JPEG |
| 9 | Phone page and wiki: shots default 10, Auto x2/x4, `gbOf` 2.4 MB, estimates, placeholders, old-master label, `oldrun` text, help keys (task 2's exposure keys already done); every key in all 5 languages; wiki pages and screenshots. | M | no |
| 10 | Rules and records: BACKLOG (close the alignment bug, trim "Camera: binning", add "binned guide loop, Frame loop and solve" gated on a sky or bench check), CHANGELOG; B4, B6, B7 (B8 on the first sky night); the gate. | M | yes |

No Drive change: the Drive has no camera and its LCD never shows one, so the Drive-Link parity rule asks nothing here.

## Open questions

Resolved 2026-12-09: 1 (master check adopted, (l)), 4 (card reads 2.6 MB/s measured on the release, §5.8), 5 (Photo
rule ruled, §9.1), 6 (no fresh-darks offer, ruling (d)). Left as bench checks in task 1:

2. Why set B delivers 948 rows (which rows), and whether setting the DVP output height to 948 (`380A:380B`) is cleaner
   than the driver override alone (B1).
3. Match the bench's fixed HTS 0x1FFF for every exposure, or keep `sessionTiming`'s smallest HTS (one dark pair at 10 s
   x4, 10 frames at each HTS: hot count, master sigma, mean level)?

For the user (none blocks a task):
- The replacement rule's reading, "at least as many frames" vs the ruling's literal "more" (§6).
- In-session guiding and `"source":"session"` solves move to binned ISP frames with the sessions (§1); the guide loop,
  Frame loop and `snapStars` do not.
