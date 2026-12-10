# Artificial UMA rig: how bright are its stars, in real-sky terms? (2026-12-08)

Data: the lab FITS in `<bench folder>/OAFE-test-2026-12-07/lab/` (OV5640 camera with its own ~3.6 mm lens looking
straight at the rig). Scripts are in this scratchpad folder: `phot.py`, `final.py` (photometry), `ptc.py`, `checks.py`
(conversion gain), `model.py` (conversions and tables). The repo was only read, never changed.

## 0. Headline

| Rig star (x4, ADU/s, whole star) | e-/s | Same flux as a real star of mag, 12.5 mm (and 3x Barlow) | Same peak pixel at 12.5 mm alone | "Naked-eye" mag as the bare camera sees it |
|---|---|---|---|---|
| brightest (star 2): 1062 | 5 500 | **8.2** | 10.4 | -0.1 |
| median of the 14: 830 | 4 300 | **8.5** | 10.7 | 0.2 |
| faintest (star 14): 394 | 2 050 | **9.3** | 11.5 | 1.0 |

- **Systematic uncertainty: about ±0.8 mag** on every absolute number above. There is no real-sky zero point in the
  data yet (see 2.4).
- **The rig-to-telescope step is firm: real magnitude through the 12.5 mm = the rig star's magnitude seen from the camera
  position + 8.25 (±0.2).** It rests on geometry alone (42 cm² telescope against the lens' 1.4 mm pupil, less mirror and
  eyepiece losses). It needs no QE or e-/ADU, because the same camera and lens record both cases.
- **3x Barlow:** the same total flux per star (its 0.45 mm exit pupil is well inside the lens' pupil), so the same
  magnitudes. The rig's stars are ~7 px FWHM. That is what the 3x Barlow should give on real stars **if** they are
  3-3.5" FWHM (seeing plus optics at 0.48"/px). No real-star FWHM has been measured for either setup yet: the ~6 px in
  BACKLOG comes from the 12-06 sessions, which were the rig (2.4). **Today's rig matches mag 8.2-9.3 stars through the
  12.5 mm + 3x Barlow. The flux match is firm; the size and peak match hold only if the real stars are 3-3.5".**
- **12.5 mm alone (the deep-sky choice in BACKLOG):** real stars would be ~2.5 px FWHM (assumed), about 8x more peak
  per unit of flux. So the rig stars match the 12.5 mm setup's mag 8.2-9.3 stars in total flux. For clipping they behave
  like mag 10.4-11.5 stars (peak), and for detection signal-to-noise like mag 9.3-10.4.
- **x1-equivalent (nominal x4 / 4; x1 itself is not calibrated, see 2.2):** 265 / 208 / 99 ADU/s (brightest / median /
  faintest). x8: about 2x the x4 numbers.
- **Recommendation for tonight: dim the rig 10x (2.5 mag; ND 1.0 or LED current).** The stars then act like mag
  ~10.7-11.8 field stars, a typical plate-solve and stacking field. Nothing clips at x4 up to ~45 s, and a single 25 s x4
  frame gives SNR ~27 on the median star. Those magnitudes are flux-equal: they hold for the 3x Barlow. For the 12.5 mm
  alone the 10x rig acts like ~mag 12-13 for detection and ~13-14 for clipping. Then 100x (ND 2.0, mag ~13.2-14.3, SNR ~3 per frame) to test the faint end of
  a stack. Eye check at the camera position: today's rig stars should look like Vega or Capella (mag ~0). After 10x they
  should look like the Dipper's middle stars (Merak/Phecda, mag ~2.4). After 100x they should look like a faint star at
  the naked-eye limit (mag ~5).

## 1. Optics used (from the repo)

- Telescope: Bresser/National Geographic 76/700 Newtonian, f/9.2, 42 cm² clear aperture (`reach_estimate.py`,
  `BACKLOG.md`); eyepieces 25/12.5/8 mm, 3x Barlow.
- Camera: OV5640, 1.4 µm pixels, lens focal length 3.6 mm (`CAM_FL` in `reach_estimate.py`; the research report says
  "~3.4 mm f/2.8"), entrance pupil 1.4 mm (f/2.57).
- 12.5 mm: magnification 56x, exit pupil 1.36 mm (just inside the 1.4 mm lens pupil: light kept 100 %),
  206.265 x 1.4 / (56 x 3.6) = **1.43"/px**.
- 12.5 mm + 3x: 168x, exit pupil 0.45 mm, **0.48"/px**, light kept 100 %.
- Bare camera (the rig): 206.265 x 1.4 / 3.6 = **80.2"/px**, field ~57° x 43°. The rig's two 7-star dippers span ~6° in
  the frame, against ~25° for the real Big Dipper.
- Model constants (`reach_estimate.py`): F0 = 1e6 photons/cm²/s at mag 0, 25 % total throughput incl. Bayer for the
  telescope path, which gives **1.05e7 e-/s per star at mag 0 through the 12.5 mm**. For the camera alone I take
  0.25 / 0.736 = 0.34 (telescope + eyepiece taken as 0.736: two Al mirrors at ~0.88, eyepiece ~0.95), which gives
  **5.2e3 e-/s at mag 0 for the bare camera**.

## 2. Measurements on the rig

### 2.1 Which frames

- Most star-field frames clip. At x4, peaks reach 255 after ~4-5 s; at x8 every star clips at 9 s. Clipped frames give
  flux rates that fall with exposure, so they cannot be used. Median of the 14 at x4, first-pass method (24 px aperture,
  median annulus; reads ~7 % high from hot pixels): 883 ADU/s at 2 s, 848 at 9 s, 532 at "50 s" = 25 s.
- Unclipped: `lin_full_2s_g4_001` (full res, 2.00 s) and `p_bin2_5s_g4_001/002` (hardware 2x2 binning, 5.00 s, peak 218).
  Binned pixels average 2x2, so the flux sum is x4 to get full-res units. The three agree to ±3 % per star.
- True exposures from LABPERMS: 10 s → 9.33, 12 s → 9.33, 20 s → 10.01, 30/40/50 s → 15.0/20.0/25.0 s; show27 = 26.0 s.
- Columns 2552-2559 (beyond the 2556 session width) carry a bright artefact and are cropped.
- Photometry: on the 2x2 superpixel sum (the B+G+G+R of each quad, so the Bayer pattern is summed, not interpolated).
  Aperture radius 12 raw px, about 1.7 FWHM; a growth curve on the isolated star 1 adds 3 % out to 24 px, which is
  applied. Background is the mean of an annulus at 16-24 px with the neighbouring stars masked.
  - A median background is biased by hot pixels: blank apertures with the first-pass 24 px aperture gave +150 ADU/s,
    about 17 % of a star.
  - An unmasked annulus catches the neighbours.
  - With the final method (`final.py`), 14 blank apertures on the 2 s frame give +6 ± 36 ADU/s: unbiased, and well
    below the per-star scatter.

### 2.2 The 14 rig stars at x4 (raw ADU summed over the star, per second)

| Star | Position (y, x) | Flux x4, ADU/s | Peak, ADU/s per px (2x2 mean) | FWHM, px |
|---|---|---|---|---|
| 2 | 1044, 1442 | 1062 ± 10 | 18.1 | 7.7 |
| 1 | 1006, 1402 | 1046 ± 23 | 18.2 | 6.8 |
| 5 | 896, 1398 | 991 ± 10 | 16.9 | 6.8 |
| 4 | 1118, 1406 | 910 ± 14 | 16.7 | 8.3 |
| 3 | 1100, 1350 | 896 ± 24 | 17.3 | 8.1 |
| 8 | 1026, 1046 | 875 ± 17 | 17.9 | 5.3 |
| 11 | 916, 1116 | 836 ± 19 | 27.4 | 6.9 |
| 12 | 886, 1108 | 824 ± 7 | 15.7 | 6.8 |
| 9 | 982, 1052 | 817 ± 4 | 16.8 | 6.8 |
| 6 | 946, 1400 | 801 ± 6 | 14.3 | 7.6 |
| 10 | 940, 1072 | 740 ± 10 | 15.4 | 5.4 |
| 7 | 836, 1436 | 692 ± 29 | 12.7 | 7.5 |
| 13 | 878, 1166 | 644 ± 28 | 15.9 | 7.2 |
| 14 | 910, 1166 | 394 ± 19 | 9.3 | 8.1 |

- Median 830 ADU/s, brightest-10 median 886, spread 1.08 mag; the real Dipper spans 1.5 mag (Alioth 1.77 to Megrez 3.31).
- Star 1-7 form one dipper (x ≈ 1350-1440), star 8-14 the other (x ≈ 1045-1170).
- The peak column is the mean of the 2x2 quad at the star centre. The brightest colour pixel is ~2x that (raw peaks
  ~38 ADU/s at 2 s), so with ~175 ADU of headroom above the background **the brightest stars clip after ~4-5 s at x4 and
  ~2 s at x8**. The peak holds about 2 % of the star's flux per pixel, which fits a Gaussian of ~6.6 px FWHM.
- FWHM (from the half-maximum area, raw px) is 5-8 px, median ~7 px = ~9' at 80"/px. That is either the LED or hole size
  or defocus: a lens focused at infinity blurs a point at distance d into ~3600/d(mm) px, so 3.6 px at 1 m and 7 px at
  0.5 m.
- **Gain:**
  - x8 ≈ 2.0x x4. Measured from the dark signal at 9 s (bg − 67: x4 18-23 ADU, x8 39-45) and from the conversion gain
    (5.2 → 2.45 e-/ADU). Star fluxes cannot give this ratio: all x8 frames clip.
  - x16 = x8 (same background, same stars, as the camera report found).
  - x1 is not usable for calibration. The only x1 star frame (`C_full_26s_g1`, a poke-set frame) clips, with a
    background of 136. It still implies the real x1 gain is at least 0.37 of x4, not 0.25: the "x1 brighter than
    expected" anomaly in the camera report. "x1-equivalent" numbers (x4 / 4) are therefore nominal only.
- **Background:** at x4 it rises from 67 to ~90 ADU in 9 s and to ~118 in 25 s (~2-2.5 ADU/s per px at room temperature).
  That is the same level as the 10 s x4 dark master (86.8), so it is dark current and glow, not room light: **the dark
  room adds essentially nothing, like a dark sky would.**

### 2.3 Conversion gain (photon transfer, temporal variance between repeated frames)

| Frames | n | e-/ADU (8-bit) |
|---|---|---|
| show9_full 9 s x8 | 10 | 2.45 (variance ≈ 0.41 x signal + 7.2 ADU²) |
| show27_full 26 s x8 | 4 | 2.61 |
| g_full 9 s x8 pair | 2 | 2.40 |
| g_full 9 s x4 pair (clipped mean variance) | 2 | **5.17** |
| isp 9 s x4 pair | 2 | 3.6 (few star pixels; ISP may alter noise) |

- Background pixels (dark signal) and star wings lie on the same line, and no quadratic term shows, so LED flicker and
  vibration are small.
- Used: **K = 5.2 e-/ADU at x4 (range 4.5-6) and 2.45 at x8.** Nominal x1 would be ~20 e-/ADU. That fits the research
  report's proxy (17 e-/ADU at x1, ~4 ke- full well, 36 dB max S/N) and gives a full scale of ~470 e- at x8.
- Read-noise intercept: ~7 ADU² at x8 (≈ 6.5 e-); the x4 pair gives ~2.5 ADU² (≈ 8 e-).

### 2.4 No sky zero point in this data

The 2026-12-06 "UMA" sessions carry the telescope preset in the header (76/700, 0.477"/px), but the 051755 stack shows
the same two 7-star dippers, spanning about the same ~350-450 px as in the lab frames. The real Dipper cannot fit an 18'
field. They are the rig, seen by the bare camera. A plate-solved real-sky session is still needed to pin the absolute scale; until then every
absolute magnitude here is ±0.8.

## 3. Conversion to real-sky magnitudes

### 3.1 Rig star → "naked-eye" magnitude for the bare camera (the camera lens as the eye)

m_bare = −2.5 log10(N / N0), where N is the rig star's e-/s and N0 is the e-/s of a mag 0 star for the bare camera.

- **Route A, the project model:** N0 = 1e6 x 0.0154 cm² x 0.34 = 5.2e3 e-/s. This gives m_bare = **−0.06 / 0.21 / 1.02**
  (brightest / median / faintest).
- **Route B, the OV5640 datasheet (0.6 V/lux·s):**
  - The mag 0 illuminance is 2.1-2.6 µlux, and the lens pupil is 1.54 mm².
  - Conversion gain is 100-200 µV/e-. That follows from the measured K (≈ 4.9 e- per 10-bit DN at nominal x1) if the
    ADC spans 0.5-1.0 V. So 3 000-6 000 e- per lux·s per pixel.
  - A factor 0.5-1.0 covers lens transmission and the spec possibly being the green channel.
  - So N0 = 2.5e3-1.2e4 e-/s, and **m_bare(median) = −0.6 to +1.1**.
- Combined: **the rig stars look like mag ≈ 0 (−0.1 to 1.0 across the stars, ±0.7 systematic) to the bare camera:**
  Vega, Capella or Arcturus class, about 1.5-2 mag brighter than Dubhe.
- The LED spectrum adds ±0.3 against a sun-like star. A blue-white LED puts more into the blue channel; a single-colour
  LED lights only one Bayer channel, and star 11's sharper peak hints at a colour difference.

### 3.2 Bare camera → telescope

m_tel = m_bare + 2.5 log10(A_tel x T_tel / A_pupil) = m_bare + 2.5 log10(42 x 0.736 / 0.0154) = **m_bare + 8.25**.

- Area alone gives 8.59.
- A 1.3 / 1.5 mm pupil gives 8.42 / 8.11. T_tel at 0.65-0.8 gives ±0.1.
- **So the rig's stars equal real stars of mag 8.2 (brightest), 8.5 (median), 9.3 (faintest) through the 12.5 mm, in
  flux per star at the same exposure and gain.** The same figures follow directly from the model (1.05e7 e-/s at mag 0
  through the 12.5 mm), so routes A and 3.2 agree by construction.
- With the 3x Barlow: +0.06 (Barlow glass), so the same within the errors.
- Star size, assuming real seeing 2.5-3" + 1.5" diffraction + afocal optics ≈ 3-3.5" FWHM:
  - 12.5 mm: ~2.5 px FWHM, so ~8x the rig's peak per unit flux (2.24 mag), and ~2.8x for detection SNR in this
    dark-noise-limited regime (SNR ∝ flux / FWHM, 1.12 mag).
  - 3x Barlow: ~7 px, which matches the rig.

Peak and detection columns assume real stars of ~2.5 px FWHM at 12.5 mm (not yet measured):

| Rig star | Flux-equal mag (12.5 mm and 3x) | Detection-equal mag, 12.5 mm | Clip-equal (peak) mag, 12.5 mm |
|---|---|---|---|
| brightest | 8.2 | 9.3 | 10.4 |
| median | 8.5 | 9.6 | 10.7 |
| faintest | 9.3 | 10.4 | 11.5 |

## 4. Real stars and targets through the 12.5 mm setup, at x4

ADU/s (whole star) = 1.05e7 / 5.2 x 10^(−0.4 m) = 2.0e6 x 10^(−0.4 m).

- Peak per pixel assumes a Gaussian: 2.5 px FWHM at 12.5 mm (14 % of the flux in the peak pixel) and 7 px with the
  3x Barlow (1.8 %).
- "Clips after" uses 175 ADU of headroom above the dark background.
- x8: double the ADU/s, half the times.

| Star | V | ADU/s x4 (whole star) | Peak ADU/s/px, 12.5 mm | Clips after | Peak ADU/s/px, 3x | Clips after |
|---|---|---|---|---|---|---|
| Alioth | 1.77 | 395,536 | 55,861 | 0.003 s | 7,125 | 0.025 s |
| Dubhe | 1.79 | 388,317 | 54,841 | 0.003 s | 6,995 | 0.025 s |
| Alkaid | 1.86 | 364,071 | 51,417 | 0.003 s | 6,558 | 0.027 s |
| Mizar A | 2.23 | 258,932 | 36,569 | 0.005 s | 4,664 | 0.04 s |
| Merak | 2.37 | 227,607 | 32,145 | 0.005 s | 4,100 | 0.04 s |
| Phecda | 2.44 | 213,396 | 30,138 | 0.006 s | 3,844 | 0.05 s |
| Megrez | 3.31 | 95,760 | 13,524 | 0.013 s | 1,725 | 0.10 s |
| Alcor | 3.99 | 51,190 | 7,229 | 0.024 s | 922 | 0.19 s |
| mag 6 | 6 | 8,039 | 1,135 | 0.15 s | 145 | 1.2 s |
| mag 7 | 7 | 3,200 | 452 | 0.39 s | 58 | 3.0 s |
| mag 8 | 8 | 1,274 | 180 | 1.0 s | 23 | 7.6 s |
| mag 9 | 9 | 507 | 72 | 2.4 s | 9.1 | 19 s |
| mag 10 | 10 | 202 | 29 | 6.1 s | 3.6 | 48 s |
| mag 11 | 11 | 80 | 11 | 15 s | 1.45 | 2 min |
| mag 12 | 12 | 32 | 4.5 | 39 s | 0.58 | 5 min |
| mag 13 | 13 | 13 | 1.8 | 97 s | 0.23 | 13 min |
| mag 14 | 14 | 5.1 | 0.72 | 4 min | 0.09 | 32 min |

- The real Dipper stars are 1 000-10 000x too bright for any session frame. They are only useful for very short frames
  (focus, alignment at 1/100-1/1000 s). The rig is ~400x fainter than Dubhe: it is a field-star simulator, not a
  Dipper simulator.
- A 25 s x4 frame at 12.5 mm clips stars brighter than about mag 11.5, and with the Barlow brighter than about mag 9.3.
  `reach_estimate.py` says ~10.5 at x4 for 50 s; the difference is the PSF it assumes.

Extended objects (ADU/s per pixel at x4; the dark signal is ~2-2.5 ADU/s per pixel at room temperature):

| Object | SB, mag/arcsec² | 12.5 mm (1.43"/px) | per 25 s | 3x (0.48"/px) | per 25 s |
|---|---|---|---|---|---|
| M81 mean disc (V 6.9, 26.9' x 14.1') | 22.0 | 0.0065 | 0.16 ADU | 0.0007 | 0.02 ADU |
| M81 inner bulge (~1') | ~19.5 | 0.065 | 1.6 ADU | 0.0073 | 0.18 ADU |
| M81 nucleus (a few ") | ~17.5 | 0.41 | 10 ADU | 0.046 | 1.1 ADU |
| Suburban sky | 20.5 | 0.026 | 0.65 ADU | 0.003 | 0.07 ADU |
| Dark sky | 21.7 | 0.009 | 0.22 ADU | 0.001 | 0.02 ADU |

- The sky is ~1 % of the dark signal at 12.5 mm, and the M81 disc ~0.3 %: galaxies live entirely below one ADU per
  frame, and only stacking plus a well-matched dark brings them out.
- The bare camera (f/2.57) and the 12.5 mm system (~f/2.6) have nearly the same surface-brightness throughput. A rig
  "galaxy" (a faint diffuse patch) needs about the real surface brightness: **rig SB = real SB + 0.5 (12.5 mm) or + 2.9
  (3x)**. That means ~22.5 mag/arcsec² for M81's disc, darker than a dark night sky and invisible to the eye.
- Size: M81 is 26.9' = 1 130 px at 12.5 mm, which is ~25° at the bare camera, ~45 cm wide at 1 m.

## 5. How to set the rig

Goal: make the rig stars match real targets at the exposures the Link uses (9-25 s, x4 or x2).

| Rig dimming | Stars act like (flux, 12.5 mm and 3x) | Clips at x4 after | SNR, median star, one 25 s x4 frame | Use |
|---|---|---|---|---|
| none (today) | mag 8.2-9.3 | ~5 s (x8: ~2 s) | ~210, but clipped | short frames only (≤ 4 s x4); bright-star alignment and guide tests |
| **10x (ND 1.0, 2.5 mag)** | **mag 10.7-11.8** (12.5 mm alone: ~12-13 detection, ~13-14 clipping) | ~48 s | ~27 | **main test: plate solving, guiding, stacking, dark calibration, full 25 s frames** |
| 30x (ND 1.5) | mag 11.9-13.0 | ~150 s | ~9 | realistic faint field |
| 100x (ND 2.0) | mag 13.2-14.3 | never | ~3 (stack of 20: ~13) | faint end: does the stack find stars the single frame misses? |

- Add 1.1-2.2 mag to the "acts like" column for the 12.5 mm setup if you care about peak or detection rather than flux:
  the rig's stars are Barlow-sized.
- How to dim:
  - Lower the LED current, or move the rig 3.2x farther away (10x dimmer per LED; it also shrinks the pattern and
    reduces defocus).
  - Or put a neutral photographic ND filter in front of the camera lens. Welding glass is coloured, and a diffuser would
    blur the points into patches: avoid both.
  - LED PWM is fine for frames ≥ 1 s if it runs at ≥ 1 kHz. Expect bands on short frames, because of the rolling shutter.
- Star size: to mimic the 12.5 mm setup's ~2.5 px stars, the rig needs holes or LEDs ≤ ~1.5 mm at ≥ 2.5-3 m, with the
  lens focused at infinity (defocus ~1.2-1.4 px there). Today's ~7 px stars are Barlow-like.
- Spread: give the rig 3-5 mag of star-to-star brightness range if possible, instead of the 1.1 mag it has. Real fields
  have far more faint stars than bright ones; one hole per magnitude step, or ND tape on single LEDs.
- **Eye check at the rig.** Dark-adapt 15-20 min and look from where the camera sits, through the same ND if the ND is on
  the camera. **Real star through the 12.5 mm = rig star by eye + 8.25 mag.**
  - Today the rig stars should look as bright as Vega or Capella (mag 0).
  - At 10x they should look like Merak/Phecda (mag 2.4), at 30x like Megrez (3.3), at 100x like the faintest stars you
    see from town (mag 5).
  - If they look much brighter or fainter than that, the camera numbers here are off by the same amount.
  - The eye judges to ±0.5 mag. Blue-white LEDs look brighter to the dark-adapted eye than to the camera (Purkinje), so
    lean the guess fainter for them.
  - Better still, compare with a real star through a window when one shows.

## 6. What the rig cannot simulate

- **Seeing:** real stars blur by 2-4" and dance from frame to frame, so the PSF, the centroids and the HFD change
  between frames. The rig's stars are rock steady, which flatters guiding and alignment.
- **The PSF through the telescope:** diffraction (1.5" Airy core at 76 mm), the Newtonian spider spikes, eyepiece and
  camera-lens aberrations toward the field edge, focus drift with temperature, and the star size at 12.5 mm (~2.5 px
  against the rig's ~7 px).
- **Sky background and gradients:** light pollution, the Moon and twilight. These are small against today's dark current
  at 12.5 mm (~1 %) but real with a bright Moon. Dew also matters.
- **Vignetting and the afocal coupling:** the eyepiece's exit pupil against the lens pupil, its position and tilt (dark
  corners, the ~0.9° eyepiece field circle). The rig uses the bare lens and has none of it, so flats cannot be tested.
- **Mount motion:** tracking error, periodic error, drift from polar misalignment, field rotation from polar error, wind,
  GoTo and settle behaviour. Unless the rig or camera is moved by hand, frames never need aligning.
- **Temperature:** the real night is colder, so dark current falls ~2x per 6-8 °C. The rig at room temperature shows
  more dark signal and hot pixels than a winter night will.
- **Star field statistics and colours:** 14 stars with a 1.1 mag spread against hundreds of field stars over 5+ mag,
  LED spectra against stellar colours (Bayer channel ratios, white balance), and no extended objects unless a faint
  diffuse patch is added (section 4).
- **Plate solving against a catalogue:** the rig's pattern is not in Tycho or Gaia, so a solve can only fail, unless the
  rig copies a real field at the right scale (at 12.5 mm: 1.43"/px; for the bare camera: 80"/px).

## 7. Open questions (rig details not in the files)

1. The rig's distance from the camera lens, and the lens focus (left at infinity?). This decides whether the ~7 px stars
   are LED size or defocus.
2. The LED type and colour (white, or single colour?), the hole or LED size, and the drive (resistor or PWM, and at what
   frequency).
3. Whether anything was in front of the lens (diffuser, ND, glass) and whether the rig had been changed between the
   12-06 sessions and the 12-07 lab shots. This matters for comparing them.
4. Is the second 7-star dipper deliberate (two brightness or size sets), and can single LEDs be dimmed?
