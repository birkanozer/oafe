# m14-cam-temp: camera temperature sensor and temperature-keyed master darks

Source: BACKLOG "Camera temperature sensor and a temperature dark library" (user 2026-12-09, hardware decided
2026-12-16). Dark signal grows ~9 %/C, so darks must match lights by the sensor's temperature, not the ESP32 die's.

## Outcome
With an NTC fitted and switched on, every frame records the camera's temperature, dark runs make masters keyed in
5 C steps (`..._t5.fits`), and a light session uses the master of its own step, else the nearest step, else the
`notemp` one. Without a sensor (the default) nothing changes.

## Design
1. **Reading (core + hw).** GPIO2 (ADC1 ch1), divider 3V3 -> R_fixed -> GPIO2 -> NTC -> GND. `analogReadMilliVolts`
   (factory calibration), 32 samples averaged, read by the loop task every 2 s and published atomically. The
   conversion is a pure core function (beta model: T = 1 / (1/T25 + ln(R/R25)/B)), unit-tested on the table in
   `plans/camera-temp-sensor/temp_sensor.svg`. The ESP32-S3 ADC at 12 dB saturates near 3.1 V, so an open NTC
   reads as saturation, not as a cold temperature: node at or above 3.05 V (open, or colder than about -23 C) or
   below 0.10 V (short) gives no reading. The usable range, about -23 C to +60 C, goes into the docs.
2. **Setting (Link NVS, phone Settings, five languages).** Camera temperature sensor Off (default) / On; NTC B
   (default 3950), NTC R25 (10000), divider resistor (10000, enter the measured value). Off by default because a
   board with the IO2 LED reads a plausible but wrong temperature with no NTC fitted.
3. **Key.** `t<C>`, C = 5 x round(T / 5) (t-5, t0, t10), as the existing `kTempKeyNone` comment already plans. No
   reading or sensor Off: `notemp`. Sub-zero is the normal case: -2.4 C keys `t0`, never `t-0`; -2.6 C keys `t-5`.
4. **Frames.** Every light and dark frame's FITS gets `CCD-TEMP` (the standard card, sensor C, one decimal) beside
   OAFEDIE whenever there is a reading, negative values included (not the `die >= 0` shortcut of `Fits.hpp`);
   session.txt gets the sensor's min / median / max.
5. **Dark runs.** The master is keyed by the median of its frames' readings and named at the end of the run
   (`<exp>s_x<gain>_b2ispB_t<C>.fits`, OAFETEMP `t<C>`). A run with no reading stays `notemp`. A master already
   there for that step is replaced through the existing `.part` swap under the existing `masterSwapOk` rule, per
   step file (a run with fewer frames keeps the master). Create dark frames
   skips a pair only when a master exists for the step read at the batch's start (`core/Darks.cpp` today checks the
   `notemp` name).
6. **Matching.** A light session keys itself by the reading at its start and takes, in order: the master of its
   own step; the nearest step that exists within 10 C (two steps, about x2.4 dark signal; tie: the colder one, less
   dark signal to over-subtract); the `notemp` master; none. **One core function** makes this pick, and every
   subtraction uses it: the stack and a re-stack, the frame calibration, the dark advice's `used` and `darkFile` of
   `/api/files`. Create dark frames (`core/Darks` `darkTodo`), `masterOf` (Delete RAW) and the self-test ask for their
   own step's exact `darkName` instead (a neighbour's master must not count as made). `darkMatches` takes the key it must match instead of `kTempKeyNone`. The per-frame dark scale fit already corrects the amplitude. session.txt and the page's dark advice
   say which master was used and the gap in C ("t10 used for a t5 session").
7. **Page.** The Camera page shows the sensor temperature beside the die's when On; Settings gets the four fields;
   the dark library list shows each master's step. Every new key goes into every `app/lang/*.js`, the mock serves
   the new fields, and `tools/wiki_shots/run.sh` re-renders the pages it touches.
8. **Docs.** `docs/wiring.md` + wiki Hardware: the 2026-12-16 parts and the drilled-heatsink mounting; the
   `wiring-temp-sensor` picture redrawn in `tools/wiring_diagrams/diagrams.py`; the wiki's darks text and the
   `help_imDarks` string name the temperature step; `firmware/link/CLAUDE.md` names the new module.

## Not in this milestone
- Interpolating between two masters (needs bench darks at three temperatures first; stays in BACKLOG).
- A planner that says which steps the library is missing.
- Any bench or sky validation: no hardware this round; the milestone ships "built, not bench-tested".

## Rulings (main loop, 2026-12-19)
- Sensor Off by default, enabled from the phone: the IO2 LED makes an unfitted board read a plausible temperature.
- Nearest-step fallback capped at 10 C; past that the `notemp` master, then none.
- A re-run dark replaces the master of the same step under the existing frame-count rule (`masterSwapOk`).
- The stack takes its readings buffer only when a frame has a reading; with no memory it keys `notemp` (accepted).
- Status `used`/`gap` only for another step's master or `notemp`; readings rounded once to 0.1 C at capture.
- Saturation (>= 3.05 V) means no reading; the cold limit (~-23 C) is documented, not worked around.
