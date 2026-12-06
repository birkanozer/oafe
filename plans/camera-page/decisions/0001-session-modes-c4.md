# 0001 — Imaging session modes (from the unshipped round v0.20 slice C4)

Status: accepted by the user 2026-12-05 for slice C4 of round v0.20. C4 was planned but never built (v0.20.0 shipped
without it: no session modes in `app/cam.js` or `core/Session`). This round builds it, reshaped by decision 0002
(Frame presets). Copied here from the C4 brief, which lived in another session's temporary folder.

## User decisions (binding, do not re-ask)

- The imaging session gets three ways to set it up. In this round's page they are: a **Frame preset** (the C4 "Preset"
  mode), **Auto x1 / x2 / x4** entries in the same picker (the C4 "Auto" mode), and **Advanced** (the C4 "Free" mode).
- **Preset**: exposure and gain from the preset list, shots 10 or 20. Pickers, not free fields. The existing "no master
  dark for this exposure/gain" box before the start (Make now / Later / Skip) stays as it is for presets.
- **Free (Advanced)**: today's free fields (0.01-50 s, gain 1-16, frames 1-999, target name). No box before the start;
  **after the session ends complete**, the page advises putting the lens cap on and offers to make the master dark for
  that exposure and gain (reuse the `darkLaterAsk` flow; skip the advice when the master already exists).
- **Auto**: the user picks the gain (x1/x2/x4) and shots (10/20); the Link chooses the exposure **once** at the start and
  **locks** it for the whole session (it never changes between frames: darks must match exactly). Afterwards the same
  dark advice as Free, for the locked exposure and gain.
- The Moon preset is not in this round (BACKLOG Later).

## Controller rulings (binding unless unsafe; say so if you deviate)

- Auto metering on the Link, after the existing settle (`cfg::kSessionSettleMs`): one probe frame at a known exposure
  (e.g. 5 s), measure the sky background (median of the frame: hot pixels and stars do not move a median), scale
  linearly to a target background, then round **down** to the ladder 1, 2, 5, 10, 20, 30, 40, 50 s (common exposures
  reuse the default darks; above 50 s is impossible, the sensor ceiling). Pick the target background level and document
  it; the wiki Onboarding page names 130-170 (of 255) for imaging, check what the stack code expects. A saturated probe
  picks the shortest rung, a black probe 50 s. The probe frame is not kept in the stack, never reaches the guider
  (`guide::onFrame`, `hw/Session.cpp`) and never becomes the stack's alignment reference.
- The locked exposure shows in the session status on the page as soon as it is chosen and goes into `session.txt` and
  the FITS headers like a typed exposure.
- Link API: extend the session start request with the mode (e.g. `"auto":true` without `exp`). Page and Link are the
  same version, but a malformed request is still refused (validation at the trust boundary). Old stored page settings
  must not break the form (fall back to the first preset when the stored values are not a preset).
- Remember the last choice and values per phone like the form does today (`oae-*` storage keys).
- A mount STOP behaves as it does for a session today; Cancel keeps the frames taken.
- Host tests: scaling, rounding down to the ladder, saturated and black probes, the lock never changes mid-run,
  malformed requests refused.
