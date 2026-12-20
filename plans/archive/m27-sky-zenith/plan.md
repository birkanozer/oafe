# m27 sky zenith: plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development (house overrides in the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a Measure sky button: the mount goes near the zenith, one frame is measured with m18's photometry, the mount
goes back, the value is shown and logged.

**Architecture:** a pure `core/Zenith` (target, ring check), a `hw/Solve` job kind `Zenith` that reuses m18's
`solve::sky` path and the alignment's lease and gating, a `SKY.txt` writer, one route; the phone's Camera page button.

**Tech Stack:** ESP32-S3 Link firmware (C++17, GoogleTest host tests in `firmware/link/test/test_core`), phone page
`app/` (plain ES modules, five languages).

**Spec:** `plans/m27-sky-zenith/design.md` (rulings approved 2026-12-19; rulings 1-4 of 2026-12-20 for the user to check).

Branch `feature/m27-sky-zenith` off `dev`, worktree `.claude/worktrees/m27-sky-zenith`. m21 runs beside it and also
touches `hw/Session`/`hw/Solve`: m27 adds a job kind and does not change the session code; merge order is whichever
finishes first, the other merges `dev` before its gate.

## Global Constraints

- Read `firmware/link/CLAUDE.md` first. No Drive change. No personal details in tracked files.
- Every move behind the run's own gate; any STOP or foreign move ends the run; the controlling phone only.
- Altitude ~86 deg by the location mode as m18 (whole degrees with `exact`, else the 10° band); no pointing in
  `SKY.txt`, and no frame, stack, JPEG, text, pointing or DATE-OBS kept anywhere (ruling B, 2026-12-20: a no-file
  capture in `hw/Session`).
- Text keys in all five `app/lang/*.js` (`tools/check_app_text.py`).
- Never flash; never modify `.venv`.

## Review Focus

1. A STOP during the GoTo, the exposure or the return: the run ends at once, nothing more moves. Test in t03 (host test
   of the run's state machine where it is pure, else a scripted sequence).
2. A target past the RA ring (`raphys`): refused with `limit` before any move. Test in t01.
3. The phone page closed mid-run: the lease lapses and the run ends after its next step, the mount stops where it is
   (no return GoTo without the lease). Test in t03.
4. No tracked target before the run: the return is Go home. Test in t03.
5. Southern latitude (-35): the target fits the default ring in both axis positions (the Drive may arrive flipped by
   itself). Test in t01.

---

### t01 `core/Zenith` (S, sonnet/high)

**Files:** create `firmware/link/src/core/Zenith.hpp/.cpp`, `firmware/link/test/test_core/test_zenith.cpp`.

**Produces:** `ZenithTarget zenithTarget(double lstHours, double latDeg)` -> `{ raHours, decDeg }` (HA -0.3 h);
`bool zenithInRing(double raHours, double lstHours, double latDeg, const RaRing& ring)` using the same ring rule as
the alignment's `polarTurnFits` / `raphys` (read `hw/Solve.cpp` around the polar limit check and reuse its helper).

- [ ] Tests: 40 N and LST 3 h gives RA 3.3 h (HA = LST - RA = -0.3 h) and Dec 40; -35 gives Dec -35 and is in
  the default ring (both axis positions fit); a ring narrower than the target gives false; LST wrap at 23.9 h.
- [ ] Implement; commit `feat(link): zenith target and ring check`.

### t02 phone button (S, sonnet/high; parallel with t01)

**Files:** `app/` Camera page (button, progress, result line), `app/images.js` (the night's zenith values from
`SKY.txt` through the existing files API), `app/lang/*.js`, `docs/wiki/` (Camera and sky pages), CHANGELOG.

**Consumes (contract, t03 implements):** `POST /api/sky/zenith` -> `{ ok }` or `{ ok:false, err }` with err in
`busy|session|parked|nohome|nosite|noclock|nocat|limit|control`; `GET /api/sky/zenith` -> `{ state:
"idle|goto|expose|measure|return|done|failed", sky: <the sky line's fields> | null, err }`; progress polled once a
second while the button's run is active; the lease is renewed by the existing alignment lease mechanism (read how
`app/` renews the align lease and reuse it).

- [ ] Button disabled with the reason in words when refused; result in m18's words (`SQM 20.4 mag/arcsec²`, flags,
  "at least" for `floor`); five languages; wiki; commit.

### t03 `hw/` run (M, opus/high; after t01)

**Files:** `firmware/link/src/hw/Solve.cpp/.hpp` (job kind `Zenith`), the route in the API file that serves `/api/sky`
or the solve routes, `core/SdCheck` scan list (`SKY.txt`), `firmware/link/CLAUDE.md`.

- [ ] The run per the design: refusals, gate from idle, lease, `gotoAim` without auto Centre, one session-mode frame at
  the ruling-2 exposure, `solve::sky` with the 30 s budget, `SKY.txt` line, return (target + Centre, else `:hF#`).
- [ ] Host tests for the pure parts (refusal order, the `SKY.txt` line, the return choice); native `test_core` and an
  esp32s3cam build pass; commit `feat(link): Measure sky at the zenith`.

### After t03

One final review (opus/high), one fix round, gate, docs pass, squash to `dev`, beta tag and release. Bench: on the next
clear night, with the user's go to flash.
