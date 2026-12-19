# m14-cam-temp plan · est. 2 d · status: awaiting approval

Design: `design.md`. Branch `feature/m14-cam-temp` off `dev`. Built, not bench-tested (no hardware this round).
Rule for every task: read `firmware/link/CLAUDE.md` first; `src/core/` stays pure C++ and host-tested.

- **t01 core: conversion, key, master pick (opus).** New `core/CamTemp` (mV -> C with B, R25, R_fixed; saturation and
  short -> no reading; `tempKey` with sub-zero rounding). `core/Session`: `darkName` and `darkMatches` take the key;
  one `pickMaster(exists, exposure, gain, key)` returning own step, nearest within 10 C (tie colder), `notemp`, none,
  and the gap. Native tests: the SVG's table (40..-20 C), open/short, -2.4/-2.6 C keys, every pick branch. Callers
  keep compiling with `kTempKeyNone` until t03.
- **t02 hw reader and setting (sonnet).** `hw/CamTemp`: GPIO2 ADC1 at 12 dB, `analogReadMilliVolts`, 32 samples, loop
  task every 2 s, atomic publish (no NVS read outside an internal-stack task). NVS setting (on, B, R25, R_fixed) in
  its own key; `GET/POST` fields beside the camera settings; console `status` prints the reading.
- **t03 sessions and darks (opus).** Every call site of `darkName`/`darkMatches` uses the key and `pickMaster`:
  `hw/Session.cpp` (~1434 stack, ~1645, ~2004, ~2703 frame calibration, ~2912, ~3474 advice), `core/Darks.cpp`
  (~166 skip), `core/Files` `darkFile`, `selftest/SessionRun.cpp` (~324, ~454), `test_session.cpp` (~596, ~684).
  `CCD-TEMP` per frame (`core/Fits`), session.txt min/median/max and the master used with its gap; dark runs keyed by
  the median and named at the end, replacing a master of the same step.
- **t04 page (sonnet).** Settings fields, Camera page readout, dark library step, advice text; every
  `app/lang/*.js`; mock; `tools/check_app_text.py`; `tools/wiki_shots/run.sh` for the touched pages.
- **t05 docs (sonnet).** `docs/wiring.md` + wiki Hardware (parts, drilled heatsink, range), `wiring-temp-sensor`
  picture in `tools/wiring_diagrams/diagrams.py`, wiki darks text, `help_imDarks`, `docs/lx200-extensions.md` if an
  API shape changed, `firmware/link/CLAUDE.md`, CHANGELOG. Runs after the power hold-up docs fix lands (same files).

Out: master interpolation, a missing-steps planner, bench and sky checks (they stay in BACKLOG).
