# Task 9: phone page, texts and wiki

Depends on tasks 2 (exposure keys done there), 6 (names, 30 frames) and 8 (`oldrun`, the stack). No bench.

## Goal

The page offers the new presets and estimates, labels old masters, explains binning and the darks, in all 5 languages;
the wiki pages it touches are updated in the same change. Design §4, §4.1.

## Exact changes (`app/`)

- `app/ses.js:27`: Auto gains `[2, 4]` (x1 goes).
- `app/ses.js:33`: shots default 10: `$("sesShots").value = stored("oae-ses-shots") === "20" ? "20" : "10";` (a stored 20
  was the user's pick and stays).
- `app/ses.js:16` `gbOf`: **2.4** MB per frame (comment "2.4 MB per binned RAW frame").
- `app/ses.js:50` minutes: `c.count * (c.exp + 2)` -> `c.count * Math.max(c.exp, 1.3) + 75` (one exposure per frame with
  two buffers, 1.3 s save, ~75 s for the RAW setup, the 60 s settle and the start; the stack time stays out as today).
  `:55` Auto line `minutes(c.count * 52)` -> `minutes(c.count * 20 + 80)` (the ladder now tops at 20 s; probe and settle).
- `app/index.html:417` (`darkPairs` placeholder): `10x2, 10x4, 20x4`.
- `app/camset.js:52` `makeDarks` fallback frames: 30.
- `app/images.js:287`: the master regex accepts `^([\d.]+)s_x(\d+)(_[a-zA-Z0-9]+_[a-z0-9-]+)?\.fits$`; a name without
  the suffix gets the label `t("imgDarkOld")` beside it.
- Error `oldrun` in `en.errors` (`app/lang/en.js:851` onward): "this run is from before binning (full resolution): its
  stack stays as it is, it cannot be stacked again".

## Text keys (`app/lang/en.js` reference, then `de.js`, `es.js`, `fr.js`, `tr.js`)

- `help_sesTitle` (`:240`): "... 1280×948 frames, the sensor's 2×2 hardware binning with its defect-pixel correction
  (ISP RAW), 8-bit (limits of this board) ..." instead of "2556×1920 of the sensor's 2592×1944, 8-bit RAW". Keep the
  rest of the sentence (folders, session.txt).
- `help_sesPreset` (`:732`): "Auto x2 / x4".
- `help_sesShots` (`:733`): "How many frames go into the stack: 10 is the default and nearly as good as more with
  today's darks; 20 is a little better."
- `help_darkFrames` (`:762`): "1 to 99, default 30. Take them the same night as the lights, at the same temperature: a
  master made in another temperature adds its own noise. A new run with at least as many frames replaces the master."
- New `imgDarkOld`: "old (full resolution, no longer used)".
- `tools/check_app_text.py` (in the gate) must pass: every key in all 5 files.

## Wiki (`docs/wiki/`, same change)

- `Camera-and-Imaging.md`: sessions are 2×2 binned ISP RAW 1280×948; presets 10/20 s at x2/x4; shots 10/20; darks 30 per
  pair, the same night; max exposure 26 s (26.8 s at the sensor's current clock).
- `Images-and-Sessions.md`: frame 2.4 MB; master names `<exp>s_x<gain>_b2ispB_notemp.fits` (what the two keys mean, that
  `notemp` becomes a temperature step when a sensor comes); old masters labelled and unused; the FITS cards of design §6.
- `Glossary.md`: binning, ISP RAW, bias, master dark, k (the dark scale per frame).
- `Onboarding.md`: the first dark run (30 frames x 4 pairs, about 35-40 min, cap on).
- `Link-and-Phone-Guide.md`: Settings > Camera (Frame presets placeholder, frames default 30).
- Screenshots: `bash tools/wiki_shots/run.sh` (re-shoots the phone page shots; commit the changed PNGs; the gate's
  `check_images.py` checks they decode).

## Tests

`bash tools/gate.sh` (app text check, images, native, build). Browser check of the page with the mock API:
`python tools/wiki_shots/serve.py firmware/link/.pio/build/esp32s3cam/generated/app_dist 8790 <xcl file>` (see
`firmware/link/CLAUDE.md` Commands), picker shows the four presets and Auto x2/x4, shots 10.

## Done

Gate green; all 5 languages carry every changed or new key; wiki and screenshots in the same commit.

## Do not

Add a fresh-darks offer or `darkFreshAsk`; change the `darkLater` flow (`app/ses.js:208-216`); change Drive LCD pages
(no `tools/lcd_render/render.sh` needed).
