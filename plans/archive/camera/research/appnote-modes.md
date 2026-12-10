# OV5640 Software Application Notes v1.3 (OmniVision, 2011-05-25): modes/features for long-exposure RAW

Source: `ov5640_camera_module_software_application_notes_1.3_sonix.pdf` (97 pages, mostly phone-camera
recipes). Local copy and text: `.../scratchpad/appnote/an.pdf`, `an.txt` (pdftotext; the watermark garbles
some tables, the clean one is page 64 via `pdftotext -raw`).

Conventions
- "NOTE" = stated in the PDF. "MEM" = from my memory of the OV5640 datasheet, NOT in the note: verify on the bench.
- Relevance: HELPS / HARMFUL / NEUTRAL for long (tens of seconds) RAW exposures, AEC/AGC off.
- All bench tests: `POST /api/lab/reg?set=AAAA:VV,...`, then a shot with keep=1. Always measure against a
  baseline shot taken the same minute (same exposure, same gain): hot-pixel count, mean dark level (bias), dark
  stddev / read-noise on a bias-length frame, and for timing tests the VSYNC period (frame time).

What the note does NOT contain: any temperature sensor, any ADC/analog "low noise" mode, any documented
exposure longer than the VTS limit by name, any dark-current/hot-pixel control other than DPC. Page 33-style
lens advice and AF/MIPI/JPEG/strobe chapters are irrelevant to us.

---------------------------------------------------------------------------------------------------------

## 0. The things that change what we believe

1. **Exposure register is 20 bit, VTS is NOT the only frame-length term.** NOTE 14.1: shutter =
   `3500<<12 + 3501<<4 + 3502>>4` (in lines; 3500 low nibble = bits 19..16 in the datasheet reading), i.e.
   up to 65535 lines in the usual 16-bit-line reading. NOTE 14.1/14.7.6: "max lines" = `350C:350D`, and the
   capture total frame length is `380E:380F + 350C:350D`. So `350C:350D` is an **extra-lines (dummy line)
   register added on top of 380E/F** (NOTE 14.2 says dummy lines are the recommended way to change fps; NOTE 14.6:
   night mode makes the sensor adjust the extra lines itself). If our VTS ceiling of 0x7FFF is only the 380E/F
   field, then 350C/350D might extend the frame past 0x7FFF lines, and the exposure register (16-bit lines)
   could reach 65535 lines = **~53.7 s at SCLK 10 MHz / HTS 0x1FFF** (2x our 26.8 s). Not documented as a way
   past 26.8 s, but it is the only mechanism the note gives for frames longer than 380E/F. Test T1.
2. **FREX (frame exposure) mode, chapter 17, is a second, independent long-exposure timer.** In I2C mode, writing
   `3B08=1` sends a request pulse; exposure = `{3B04,3B05}` lines x Tline (Tline = HTS / system clock; note's
   formula `(1/sysclk) * {380C,380D} * {3B04,3B05}`), default 0x0400, 16 bit => up to 65535 lines, same
   53.7 s class at our slow SCLK, and it **bypasses the normal AEC exposure/VTS path altogether**. Caveats from
   the note: the shutter signal appears on the FREX pad as an *output* meant to drive an external (mechanical)
   shutter; with no mechanical shutter the rows keep integrating until read, so readout skew = one readout time
   (small vs a 30-50 s exposure, but dark current accrues that long). The note says `3817[3]` can turn normal
   rolling output off so that every request gives exactly one frame. Test T2.
3. **Night mode is not a RAW-quality feature**, it is an AEC frame-rate stretcher: only matters if AEC is on
   (we run it off). It does show the vendor's own pattern for exposures above one frame: raise `3A02:3A03`
   (60 Hz max exposure) and `3A14:3A15` (50 Hz max exposure) to a multiple of VTS (0x0B88 = 3 x 0x03D8) with
   `3A00` bit 2 set (0x78 -> 0x7C) and let the sensor add extra lines. Test T6 (cheap, low odds).
4. **The note's own "Sensor Raw setting" (13.2) is almost exactly our ISP-RAW config**: `4300=F8, 5001=00,
   501F=03, 5000=06` (note: pixel correction on, "bit[2:1] = 11"), 4001=02, 4004=06, 3820=40, 3821=00. So the
   vendor's recommended processed-RAW has DPC *on* and everything else in 5000/5001 off, which agrees with the
   97 % hot-pixel reduction we measured. NOTE 7: DPC is usable only in processed (CIP) RAW, not in sensor Bayer
   RAW, which matches our SNR-RAW vs ISP-RAW finding.
5. Nothing in the note supports gain above x8 via the 8-bit `350B` alone; it mentions `350A` exists ("we don't
   discuss it") and says 350B alone reaches 32x (NOTE 14.4), a figure that disagrees with our x8 stop. Worth one
   look at `350A` (T7).

---------------------------------------------------------------------------------------------------------

## 1. Exposure, gain, frame length

| Feature | Registers / values (NOTE unless MEM) | What it does | Relevance and bench test |
|---|---|---|---|
| Manual AEC/AGC | `3503=07` stops AEC and AGC (14.7.2); `3503=00` restarts (14.7.13); 5M MIPI example uses `3503=01`, then writes `3500/3501/3502` = 00/00/3F and `350A/350B` = 00/FF (13.4.3) | MEM: bit0 AEC manual, bit1 AGC manual, bit2 = latch/gain-delay control | NEUTRAL (we already do it). Cheap check: `3503=03` vs `07` vs `01` and compare actual exposure/gain applied (bit 2 may change when new values latch). |
| Shutter (exposure) | `3500,3501,3502`: shutter lines = `3500<<12 + 3501<<4 + 3502>>4` (14.1); 3502 low nibble = fractional (MEM: 1/16 line) | 20-bit value; line period = HTS/SCLK | HELPS for fine control; max 65535 lines. |
| Max lines / extra lines | `350C:350D` "maxlines" (14.1); total capture lines = `380E:380F + 350C:350D` (14.7.6); dummy lines recommended for fps changes (14.2); with night mode the extra lines are automatic (14.6) | Frame length = 380E/F + extra lines | **HELPS, maybe**: T1 below. |
| Dummy pixels | "use dummy lines instead; dummy pixels only with OV FAE" (14.3), no registers given | HTS stretch | NEUTRAL (HTS is already at 13-bit max). |
| Gain | `350B` = gain; "only 350B => max 32x" (14.4); `350A` exists, undiscussed; 5M MIPI example: `350A=00,350B=FF` and gain ceiling `3A18:3A19 = 0700` (13.4.3) vs preview ceiling `3A18:3A19 = 00F8` (13.1.1) | 10-bit gain across 350A[1:0],350B (MEM) | We stop at x8: T7. Higher gain on RAW with 8-bit DVP mostly raises quantisation-limited noise relief only if read noise dominates; try only for short exposures. |
| AEC ceiling / night mode | `3A00`: 0x78 = fixed-rate night profile, 0x7C = auto frame rate (bit 2 = night mode) (4.1/4.2); max exposure `3A02:3A03` (60 Hz) and `3A14:3A15` (50 Hz): 0x03D8 (=VTS) fixed, 0x0B88 auto (=3 x VTS); `3A08:3A09`=0x0127 (50 Hz band step), `3A0A:3A0B`=0x00F6 (60 Hz); `3A0D/3A0E` max band steps; `3A13=43` pre-gain; `3A0F,3A10,3A1B,3A1E,3A11,3A1F` AEC stable/hysteresis thresholds | AEC-only limits | NEUTRAL with AEC off. Single exception T6 (is the manual-exposure clamp tied to 3A02/3A14?). |
| EV / brightness targets | `3A0F,3A10,3A1B,3A1E,3A11,3A1F` per EV (11.7), 0x10..0x60 range | AEC target | NEUTRAL. |

**T1 (extra lines past VTS max)**: baseline: `380E:380F=7FFF` (our max), exposure at the limit (about 26.8 s). Then
`350C:350D = 7FFF` (and try `FFFF`), exposure register set to a value > 0x7FFF lines, e.g. 0xC000 lines = `3500=0C,3501=00,3502=00`
(note's formula: lines = 3500<<12 + 3501<<4 + 3502>>4; so `3502=0x10` adds one line). Measure: (a) read back 350C/D, (b) VSYNC period to a
logic analyser / ESP timer, (c) mean signal in a lit scene vs exposure (does it double?). Failure modes:
350C/D reset by the AEC block even with 3503=07, or exposure silently clamped to VTS-4/VTS.

**T7 (gain)**: `350A=01,350B=00..FF` at short exposure on a flat; check signal scaling and whether the x8 stop moves.

---------------------------------------------------------------------------------------------------------

## 2. Clocks, timing tables and frame rates

| Mode | Registers (NOTE) | Frame rate / notes | Relevance |
|---|---|---|---|
| PLL/clock tree | `3034=1A` (MEM: [3:0] bit mode, [6:4] charge pump), `3035` sysclk div (MEM [7:4]), `3036` multiplier, `3037=13` (MEM root div2 + pre-div 3), `3108=01` (MEM sclk/pclk root dividers), `3824` PCLK/ DVP divider (values 01, 02, 04 across the note's modes) | 24 MHz in. Night VGA: `3035=61,3036=46` => 6 MHz PCLK, 3.75 fps; `3035=21` => 15..3.75 fps; VGA 15 fps `3035=11,3036=46`; 5M capture `3035=71,3036=69` (7.5 fps) | Known. NEW: `3824` is in every capture recipe and **absent from the RAW recipe (13.2)**; test T8. |
| VGA preview 640x480 | HTS `380C:380D=0768`, VTS `380E:380F=03D8`, `3814=31,3815=31` (subsample), `3820=41,3821=07`, `3618=00,3612=29,3708=64,3709=52,370C=03` | 15 fps | NEUTRAL (subsampled readout, worse than binning for noise). |
| VGA 90 fps | HTS `0758`, VTS `01F0`, `3814=71,3815=35`, `3708=66`, `3612=49` | 90 fps, 3A02/3A14 = 01F0 | NEUTRAL. Shows quarter-scale skip modes exist (3814/3815 71/35). |
| QSXGA 2592x1944 full | HTS `0B1C` (2844), VTS `07B0` (1968), `3800..3807` = 0,0,0,0,0A3F,079F, `3808:3809=0A20`, `380A:380B=0798`, `3813=04`, `3618=04,3612=4B,3708=64 (or 21 in YUV capture),3709=12,370C=00`, `3820=40,3821=00`, `3A02:3A03=07B0` | 7.5 fps, `4004=06` | Our baseline mode. |
| 1080p / 720p | HTS/VTS and PLL in 13.3 (`3034=03`?? garbled in text, `3036=ff?` garbled), 1080p uses cropped window, `3820=41,3821=26`, `3814/5=11` | 30 fps class | NEUTRAL; windowing idea only: smaller window = shorter readout, not longer exposure. |
| DCW / scaling | QSXGA -> other sizes: `3808..380B` output size + `5001=A3` (scaler bit) (13.1.5) | ISP scaler | HARMFUL for RAW (scaling is a YUV-domain ISP step; keep 5001 bit 5 = 0, as we do). |
| Digital zoom | 10; only below XGA | | NEUTRAL. |

**T8 (3824)**: `3824` is the DVP output PCLK divider in every capture/preview recipe (01, 02, 04) and is not in the
RAW recipe. With our slowed SCLK, the PCLK/SCLK ratio may be what sets the pixel clock at the ESP32. Try
`3824=01,02,04` to see whether it changes frame time or PCLK noise coupling into the sensor (a quieter PCLK
might lower the bias/column noise). Measure: read-noise stddev on a bias-length frame, and PCLK frequency.

---------------------------------------------------------------------------------------------------------

## 3. Black level, defect pixels, ISP stages that touch RAW

| Feature | Registers / values | What it does (per note) | Relevance and test |
|---|---|---|---|
| BLC (black level calibration) | note says an automatic BLC exists and "should always be turned on" (8). Values: `4001=02` (preview and RAW), `4004=02` (preview/subsampled) or `06` (full-res/RAW and 5M), `4005=1A` in the 5M capture recipes (13.1.4: MEM bit1 = update every frame), 5M YUV also `4004=02` when returning to VGA (13.1.6) | BLC measures optical-black rows and subtracts a level | Known territory. NEW knobs from the note: `4004` count (02 vs 06: bias noise averaging; try `08`, MEM max 0x0F?) and `4005=1A` vs unset (always-update can make the bias wander between frames; with a long exposure, a *frozen* BLC might give a stabler bias). T4. |
| DPC (defect pixel correction) | `5000=06` (bits 2:1 = black and white pixel cancellation on); YUV recipes use `5000=A7`; DPC works only in CIP/processed RAW (7) | Replaces dead and "wounded" pixels | HELPS (already benched, -97 % hot pixels). Variants to try: `5000=02` (white only) vs `04` (black only) to see which half does the work; hot pixels are white. |
| ISP RAW switch | `501F=03` (RAW recipe 13.2); `501F=00` in all YUV recipes; `4300=F8` raw format (YUV: 30, 31 etc.) | Selects which processed-RAW path | Known (we use 03, SNR variant tested). |
| LENC (lens correction) | `5000` bit 7 (`5000=FF` enables, 12.1); gain table `5800-583D` (VGA example values given, a second table "OV5640 LENC setting" after `3A19=7C`), 62 bytes | Multiplies corners to flatten shading | HARMFUL for astro RAW: corner gain amplifies corner noise and breaks the linearity/flat model; keep off. If wanted as a flat helper, `5000=86`. Not worth a night. |
| Raw gamma | `5000` bit 5 (`A7` in YUV recipes, `5480..5490` curve = 16 points: 01 08 14 28 51 65 71 7D 87 91 9A AA B8 CD DD EA, `5490=1D`) | Gamma on RAW | HARMFUL (non-linear). Make sure bit 5 of 5000 stays 0 (06 does). |
| CIP / interpolation | `5000` bit 0 | demosaic (YUV path) | Must be 0 for RAW (06 has it 0). |
| De-noise | `5308=25` auto, `5304=08,5305=30,5306=10,5307=20` ("De-Noise Auto", 11.? block); VGA recipe `5304..5307=08,30,08,16` | CIP de-noise thresholds (MEM: [4] of 5308 selects manual) | Probably acts on the demosaiced path only, *not* in RAW out. Quick test: `5308=15` + `5304..5307=00` should change nothing in RAW; if it does, thresholds matter. |
| Sharpness | `5308=65` + `5302` (00 off, 02,04,08,0C,10,14,18,20); auto `5308=25,5300=08,5301=30,5302=10,5303=00,5309=08,530A=30,530B=04,530C=06` | Edge enhancement (YUV) | NEUTRAL in RAW. |
| Colour matrix / AWB / UV / SDE | `5001=FF` enables all; `5380..538B` colour matrix; `5180..519E` AWB; `5583/5584/5580/5588` sat, brightness (`5587`), hue/effects (`5580=18` B&W/sepia..., `=40` negative, `=02/04` saturation/brightness enables) | Colour pipeline | HARMFUL if any bit stays on in RAW; `5001=00` as in the note's RAW recipe. Special effects (11.6) are irrelevant. |
| AWB gains (manual) | `3406` bit 0 = manual AWB; `3400:3401` R, `3402:3403` G, `3404:3405` B gain (examples: day `0600/0400/0400`-ish garbled; A `0410?`...) | Manual WB | Verify that RAW is unaffected: set `3406=01`, `3400:3405 = 04 00 04 00 04 00` (1.0x) as a linearity guard; compare against a shot with a gain of 0x0800 on G to see whether RAW moves (if it moves, WB gains leak into RAW and we must pin them at unity). T9. |
| Simple/advanced AWB switch | `5183=80` simple, `5191/5192` limits | AWB algo | NEUTRAL. |

**T3 (DPC split)**: dark frame (lens capped, 20 s): `5000=06` baseline vs `5000=02` vs `5000=04` vs `5000=00`; count pixels
> mean + 6 sigma. Tells us whether the white-pixel half is what kills hot pixels and whether anything is left to
gain by thresholds (no threshold register given in the note, so none of these is tunable beyond on/off).

**T4 (BLC)**: dark frame 0.5 s, 5 shots each: `4004=02,06,08,0F`; and `4005=1A` vs `00`; metric: shot-to-shot
variation of the mean level (bias stability) and row/column banding amplitude. Also try freezing BLC at the start
of a night: `4000` bit 0 (MEM) off after one shot, then compare drift over 30 min with temperature.

**T9 (AWB/colour guard)**: unity gains + `3406=01`, shoot a gray card at 1 s, compare R/G/B means for RAW vs the
normal config.

---------------------------------------------------------------------------------------------------------

## 4. Binning, subsampling, windowing, orientation

| Feature | Registers | What it does | Relevance and test |
|---|---|---|---|
| Subsampling (skip) | `3814/3815`: `31` = x2 skip (VGA 15 fps), `71/35` = x4 skip (90 fps), `11` = none; `3820=41/3821=07` accompany VGA | Skips rows/cols | HARMFUL for SNR (aliasing, less signal). Already benched. |
| Binning | note never uses the word; MEM: `3820` bit 0/bit 6 and `3821` bit 0/bit 6 select vertical/horizontal binning, with `3814/3815=31` | 2x2 binned = 4x signal per output pixel | HELPS (benched). Note's table only shows 3820/3821 = 40/00 (full) and 41/07 or 41/27, 41/26 (subsampled). |
| Window / crop | `3800:3807` (x_start 3800/01, y_start 3802/03, x_end 3804/05, y_end 3806/07), output `3808:380B`, offsets `3810:3813`; full: 0,0 to 0A3F,079F; VGA uses y 4..79B | Readout window | NEUTRAL; a smaller window shortens readout per frame (less heating per frame) but at 26 s exposure the frame is dominated by exposure. Optional: crop to the used FOV for the ESP32 frame buffer. |
| Mirror / flip | `3820 |= 06` flip, `3821 |= 06` mirror (11.9; bits 2:1 = ISP + sensor) | Orientation | NEUTRAL; on RAW, sensor flip (bit 1) swaps which Bayer phase is first, i.e. changes the CFA order -> record in the metadata. |
| Pixel scaling (DCW, scaler) | `5001` bit 5, `3808:380B`, 13.1.5 table with `5001=A3` | Down-scale from QSXGA | HARMFUL for RAW. |
| JPEG, YUV order, clock polarity, compress quality | `4300[1:0]`, `4740` (VSYNC [0], HREF [1], PCLK [5]), `4407` | Interface | `4740[5]` PCLK edge: HELPS if sampling is marginal at our slowed PCLK (T8). |

---------------------------------------------------------------------------------------------------------

## 5. Analog / readout tuning registers that differ between the note's modes

The note has no analog chapter but its recipes load different analog values per mode. These are the only
ADC/column/bias candidates the document offers. Values side by side (NOTE, RAW = 13.2 page 64; VGA = 13.1.1; 5M
= 13.1.4; M5 = MIPI 5M 13.4.3 garbled in places):

| Reg | VGA preview | RAW 5M (13.2) | 5M capture | Other |
|---|---|---|---|---|
| 3630 | 36 | 2E | (kept) | 1080p: garbled |
| 3631 | 0E | (not written) | | 1080p 1A |
| 3632 | E2 | E2 | | |
| 3633 | 12 | 23 | | 1080p 11 |
| 3634 | 40 | 44 | | |
| 3621 | E0 | E0 | | |
| 3600/3601 | 08 / 33 | 08 / 33 | | MIPI VGA: 04 / 22 |
| 3612 | 29 | 4B | 4B | 90 fps 49 |
| 3618 | 00 | 04 | 04 | |
| 3708 | 64 | 64 | 21 (YUV capture) or 64 (JPG) | 90 fps 66 |
| 3709 | 52 | 12 | 12 | |
| 370C | 03 | 00 | 00 | |
| 3703/3704/3715/3717/370B/3705 | 5A/A0/78/01/60/1A | same | | |
| 3905/3906/3901/3731 | 02/10/0A/12 | same | | |
| 471C | 50 | 50 | | |
| 3A13 | 43 | | | |

Use: these are the registers that vendors change between "fast, small" and "slow, big" readouts, i.e. column
amp bias, ADC ramp and pixel reset timing. Analog meaning is MEM-only and not stated in the note. Sweeping is
the only way. Relevance: possibly HELPS (read noise, bias level, fixed-pattern), possibly harmful (clipping).

**T5 (analog sweep, one register per run)**: with SCLK and exposure fixed, dark frame at 1 s, 5 shots each:
`3708` in {21, 64, 66}, `3709` in {12, 52}, `3612` in {29, 4B}, `3618` in {00, 04}, `3633` in {12, 23}, `3630` in {2E, 36},
`3634` in {40, 44}. Metric: mean bias, stddev (read noise), column FPN (std of column means), hot-pixel
count. Revert after each (these can also move white balance of the hard-wired black and cost frame sync).

**T10 (pad drive and block clocks)**: MEM-only, flagged for the heat/hot-pixel story: `302C` bits 7:6 pad drive
strength (the note only shows `302C=00` in the FREX pad recipe and `302D=60`, 1080p `302D=12`), `3000/3002/3004/3006`
reset and clock-enable registers (RAW recipe: `3000=00,3002=1C,3004=FF,3006=C3`; JPEG recipes: `3002=00,3006=FF`),
`3017/3018=FF/FF` pad outputs (MEM: bits are D9..D0, PCLK, HREF, VSYNC; unused D1/D0 can be off) and `300E`
(MIPI/DVP: `58` VGA DVP, `45/4B` MIPI). Rationale: less on-die activity = less self-heating = fewer hot pixels in
a 30 s dark. Test: gate 3004 bits (JPEG, scaler, SCCB are needed!) one by one, 60 s dark, count hot pixels
and check the mean; a 20-minute continuous-run drift is a better metric than any single frame. Risk: a wrong
bit stops the pipe; revert by power cycle.

---------------------------------------------------------------------------------------------------------

## 6. Other chapters, one line each

| Chapter | Content | Relevance |
|---|---|---|
| Banding filter / light frequency (5, 14.5) | `3C00=04/00` bit 2 selects 50/60 Hz, `3C01=B4/34/80` bit 7 manual vs auto detect, `3C04..3C0B` detection thresholds (28,98,00,08,00,1C,9C,40), `300C=22` in one recipe; exposure = n x banding filter, filter = fps x maxlines /100 (/120) | NEUTRAL: pure AEC. Long exposures are not integer multiples of mains cycles anyway, but at tens of seconds flicker averages out. One-off T11: `3C01=80,3C00=00` guarantee the detector is off so it cannot touch exposure. |
| White balance (6, 11.1) | simple `5183=80`, advanced needs FAE | NEUTRAL (T9 guard). |
| Test pattern (11.13) | `503D=80` colour bar, `503D=82` colour square, with `4741=00` | NEUTRAL/diagnostic: use `503D=80` with the ESP32 capture at slowed PCLK to prove the data path is bit-exact (no lost bits at 8-bit D9..D2), independent of sensor noise. |
| Special effects (11.6), saturation, brightness, hue, contrast | `5580/5583/5584/5587/5588`, `5001=FF` | HARMFUL if left enabled, otherwise irrelevant. |
| Capture sequence (14.7) | preview -> stop AEC (`3503=07`) -> read exposure/gain -> switch to QSXGA -> recompute -> write back -> wait for **2 VSYNC, take the 3rd frame** | HELPS: after any register poke that changes timing (350C/D, SCLK, 3824, binning) take the 3rd frame, not the 1st. |
| Strobe / Xenon (15) | `3B00` bit 7 0->1 turns the strobe pin on; pulse 1H..4H in Xenon mode; strobe pad programmable (LED mode) | NEUTRAL (could trigger an external shutter or light pulse via a pad; module may not route STROBE). |
| Autofocus (16) | embedded 4 KB MCU, firmware download | NEUTRAL; MCU idle = fine. |
| Frame exposure FREX (17) | see section 0 item 2 | see T2 |
| MIPI (13.4) | `3034=18,3035=31 or 12,3036=54,4837=2A or 15` | NEUTRAL (we are DVP). |

**FREX registers (NOTE 17)**:
- I2C mode setup (17.3.2): `3B07=09`, `3016=02`, `3017=FF`, `3709=10`, `3B04=04`, `3B05=00`.
- Pad mode (17.3.1): `3016=02`, `3017=7F`, `3079=10`, `471D=02`, `302C=00`.
- Trigger: write `3B08=1` (one request pulse per write).
- Exposure: `3B04:3B05` (default 0x0400) lines.
- Frame delay: `3B06[7:4]` (0 = start immediately; 1 = after the current frame; 2 = one more frame).
- Strobe width: `3B06[3:0]` (default 4 => (n-1) lines).
- `3B07[2]` shutter signal reverse; `3B07[1:0]` mode: `1x` frex disabled / rolling strobe, `01` mode 2 (I2C), `00` mode 1 (pad).
- Precharge: `3817[2:0]` (0..7: Tline/16 .. 8 Tline, default 4 = 1 Tline).
- `3817[3]` off => normal rolling output stops, one frame per request.
- `470A` (VSYNC width adjust, lines, default 04), `370B` (pixel units).

**T2 (FREX exposure)**: `3B07=09,3016=02,3017=FF,3709=10,3B04=04,3B05=00` then `3B04:3B05=FFFF`, write `3B08=1`,
time the frame (VSYNC period or gap before the frame), compare the signal level with a normal 26.8 s shot of the
same scene (should scale 2x if it works). Try with `3817[3]` set so that only the request yields a frame. Watch
that `3709=10` is the *FREX* value (it differs from the RAW recipe's 12); restore afterwards. Expected pitfalls:
the module does not route FREX/STROBE (no matter in I2C mode); precharge+readout skew; rows read later accumulate
dark current for the readout duration; frame-dropout from the ESP32 side, because the frame arrives only after
the exposure ends (VSYNC may hold high during the exposure per 17.2: "VSYNC goes high ... keeps high"): make
sure our capture does not time out.

**T6 (night mode / AEC ceilings)**: AEC off: `3A00=7C` (bit 2) vs `78`, plus `3A02:3A03=3A14:3A15=0B88`; check
whether the manual exposure clamp (T1 baseline) moves; AEC on, in a dark scene: whether the sensor writes
`350C:350D` itself (read back), giving the true dummy-line range, and the final frame time.

---------------------------------------------------------------------------------------------------------

## 7. Ranked test list for tonight

| # | Test | Registers | Measure | Odds / payoff |
|---|---|---|---|---|
| 1 | Extra lines past VTS | `380E:380F=7FFF`, `350C:350D=7FFF/FFFF`, exposure > 0x8000 lines | VSYNC period, signal scaling vs exposure | Medium odds, big payoff (26.8 s -> ~53 s, or more with slower SCLK) |
| 2 | FREX I2C exposure | `3B07=09,3016=02,3017=FF,3709=10,3B04:3B05=FFFF`, trigger `3B08=1` | frame time, signal vs normal shot | Medium odds, same payoff, independent path |
| 3 | DPC split | `5000=06/02/04/00` | hot-pixel count in 20 s dark | High odds of insight, small payoff |
| 4 | BLC averaging/always-update | `4004=02/06/08/0F`, `4005=1A/00` | bias stability, banding | Medium |
| 5 | Analog sweep from the note's mode differences | `3708,3709,3612,3618,3633,3630,3634` | bias, read noise, column FPN, hot pixels | Medium, one reg at a time |
| 6 | `3824` PCLK divider and `4740[5]` edge | `3824=01/02/04`, `4740` bit 5 | bias noise, frame time | Medium |
| 7 | Gain beyond x8 | `350A=01,350B=00..FF` | signal vs code | Low-medium |
| 8 | Night mode + AEC ceilings | `3A00=7C`, `3A02:3A03,3A14:3A15=0B88` | clamp moves? | Low |
| 9 | AWB guard (unity gains) | `3406=01,3400:3405=0400 each` | RAW R/G/B means vs default | Cheap sanity |
| 10 | Clock/pad gating for self-heating | `3004`, `302C`, `3017/3018` | hot pixels after a 60 s dark, drift over 20 min | Low-medium (risky) |

Not worth time: LENC, gamma, sharpness, de-noise (on RAW path), banding filter, saturation/brightness/hue,
special effects, JPEG quality, MIPI, strobe, AF.
