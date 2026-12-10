# Task 10: rules, records, bench checks, final gate

Depends on every other task. **Needs hardware: a flash of the release build and a rig night, only with the user's go**
(ask before each flash and before downloading frames from the bench Link).

## Goal

The written rules match the shipped behaviour, the BACKLOG and CHANGELOG are current, and the device run checks the
round against the PC reference (B4, B6, B7). Design §8, §9.

## Rules and records

- **Photo rule and root `CLAUDE.md` Decisions line**: task 4 wrote them; check they still match what shipped (B1's
  geometry, the cap) and fix the wording if a later task changed a number.
- **BACKLOG.md**:
  - Bugs: close "Frame alignment locks onto hot pixels" (the calibrated star search, task 7).
  - "Camera: binning, then a better sensor": mark step 1 shipped in this round (a short line pointing to
    `plans/archive/camera/`); remove "Exposure stays capped at ~53 s" (it is 26.8 s); keep the sensor alternatives.
  - New item: "**Binned ISP RAW for the guide loop, Frame loop and solve** (ruling 2026-12-09: they stay full-resolution
    SNR RAW until checked). Gate: a sky night (or a bench rig with faint stars) comparing, on the same field, the guide
    star's SNR and the solve's star count between full-res SNR RAW and binned set B (the ISP's defect-pixel correction
    was never tested on small stars). If binned is as good: one geometry for every RAW run, half the PSRAM, the 4.9 MB
    block rule goes."
  - Keep the temperature sensor item; add that the master name and FITS already carry its field (`notemp` ->
    `t<C>`, 5 C steps).
  - The sky-level check for the combiner (design §5.5): "Level match before the sigma clip, only if a sky night shows
    frames rejected wholesale (`rejected_pct=` per run)".
- **CHANGELOG.md** `[Unreleased]`: Changed (binned ISP RAW sessions and darks, 4x smaller files, faster saves, frame time
  = exposure; calibration on the Link; presets 10/20 s x2/x4, 30 darks, shots 10 default; master names with keys, old
  masters unused; old runs cannot be stacked again), Fixed (alignment no longer locks onto hot pixels).
- `docs/bench-test.md` "Camera and imaging" (`:516`): add B1-B8 (design §8) as checklist items.
- `firmware/link/CLAUDE.md` Layout: `core/Calib` (task 5 added it), `vendor/esp32-camera` (task 3); check both are there.

## Bench (user's go)

- **B4 heap**: flash `esp32s3cam`; boot `heap tasks up`/`cam ready`; a session's `session RAW and buffers` and
  `stack buffers taken` lines; the self-test's `tls.github` margin right after a session (`-DOAFE_SELFTEST`, its own
  flash); a GitHub update check during a dark run (refused or waits; the RAW init never breaks).
- **B6 Link vs PC**: a throwaway script in `plans/archive/camera/bench/` arranges the 2026-12-08 frames of 20 s x4 (50 lights, 10
  darks, from the user's copy of the test night; ask) as a run folder and a master with the new names and cards (true
  EXPTIME, `OAFEMODE`, `OAFETEMP`, `OAFEVTS`, `OAFEBIAS` 67), copies them to the card (USB console or a card reader: ask),
  then `POST /api/cam/stack`. Compare bg sigma, hot/cold counts and star-4 SNR with the stacking report's (d) column
  (within 10 %) and k per frame with `plans/archive/camera/reference/export_stacks.py` run on the same frames (within 2 %). Check
  the master check: the 7 dark blobs outside the lit disc are not stars, the 10 rig stars are.
- **B7 rig night**: Create dark frames (4 pairs x 30), sessions of 10 and 20 frames per pair, the `oldrun` refusal on an
  old run, the replacement rule (a 10-frame run does not replace a 30-frame master), step times from session.txt against
  design §5.8; update `core/Darks` `kStackS` and the page estimates if they are off by more than 25 %.
- B8 waits for the first sky night (BACKLOG item above and the guide/solve one).
- Record every number in the ledger (`.progress/<STAMP>_camera/main.md`); update `design.md` where a value changed.

## Done

`bash tools/gate.sh` green on the last commit, its tail in the ledger (`.progress/<STAMP>_camera/main.md`); B4, B6, B7 recorded; rules, BACKLOG and
CHANGELOG as above.

## Do not

Change behaviour here beyond constants B7 corrects; push or tag (the user decides the release).
