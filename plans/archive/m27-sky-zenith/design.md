# m27-sky-zenith: design

Status: rulings approved by the user 2026-12-19 (as the deferred part C of m18: zenith, SQM only; split off to shorten
m18), written up 2026-12-20. The full ruling text is `plans/archive/m18-sky-meter/design.md` "m27-sky-zenith"; this
file restates it with what m18 shipped.

## Intent

The session-end sky value (m18) is measured wherever the target was, so it depends on altitude. A **Measure sky**
button gives the standard value: the mount goes near the zenith, takes one frame, measures the sky with m18's
photometry and goes back. Zenith values compare across sites and nights (the SQM convention) and tell nothing about
where the user is (no pointing is written; the altitude, ~86 deg, follows the location mode as m18's: whole degrees
with `exact`, else the 10° band).

## Goals

1. A Measure sky button on the phone's Camera page, with progress and the result (`SQM 20.4 mag/arcsec²`, flags in
   words, or the reason it could not measure).
2. The run: zenith GoTo, one session-mode frame, m18 photometry, return to the tracked target (then Centre) or home.
3. A night's sky log `/OAFE/NIGHTS/<night>/SKY.txt` (UTC time, SQM, ZP, stars, altitude, flags, method; no pointing),
   in the card check's scan list; the Images page shows the night's zenith values.

## Non-goals

- No Drive change. No LCD button (the LCD gets Link features only when they move the rig and the Link has no LCD path
  for camera features; the run is phone-only like the automatic alignment). No Bortle class, no map, no per-frame run.

## Design (rulings, unchanged)

- **Refused** while a session, dark run, solve, guide calibration or autofocus runs, while parked, without home, site
  or clock, or without `stars.bin`. Controlling phone only (`controlAllowed`), a run lease renewed by that phone, its
  own move gate that allows the start from idle (`alignMoveGate` needs tracking), guiding yields, any STOP or other
  client move ends it. After the m03 -> m08 -> m15 chain lands: m03's STOP count and m15's LCD-move gate too.
- **Target:** hour angle -0.3 h, declination = latitude (altitude ~86 deg, no meridian flip during the exposure, both
  hemispheres). Sidereal time from `:XGL#`, latitude from `:Gt#`. The Drive never refuses a GoTo for RA/DEC limits, so
  the Link checks the target against the RA ring (`raphys`) first, both axis positions, and ends with `limit`. The GoTo is `gotoAim`; the
  auto Centre is skipped for this GoTo only.
- **Frame:** one frame in the session mode (binned set B, the master pick of a session) at a frame preset; the exposure
  may be longer than the session frames (up to the 26 s cap at x8) to lift the sky above the floor. Then m18's
  `solve::sky` path (solve, `core/Photometry`, `core/Sky`), the same 30 s budget, the same flags (`floor`, moon,
  twilight) and `SKYERR` reasons.
- **Return:** a GoTo back to the target that was tracked, then the Link's Centre; otherwise Go home (`:hF#`). A STOP
  during the run leaves the mount where it stopped.

## Rulings added 2026-12-20 (mine, for the user to check)

1. Phone-only (no LCD entry), like the automatic alignment.
2. Default exposure: the longest preset whose gain is at most x4, capped at 26 s; the user cannot pick one (a standard
   value). `SKYMETH = oafe-sky 1` as m18.
3. `SKY.txt` holds one line per run, `sky: ...` in m18's session-text form plus `utc=` and `kind=zenith`; the Images
   page reads it for the night.
4. Base branch `dev`. The chain's STOP count and LCD gate are added when the chain merges (a BACKLOG note).

## Rulings added at t03 (2026-12-20, the main loop)

5. **Ruling B: the frame is taken without files.** `hw/Session skyShot` (one new function) takes the binned frame in
   the camera task with the light session's master pick, prep and k fit and calibrates it in memory as the sky meter
   does; only the `SKY.txt` line reaches the card: no frame, stack, JPEG or text, no pointing and no DATE-OBS anywhere
   (a zenith frame's pointing and time give the site away). No master dark for the chosen preset: refused with `nodark`
   before any move (late ruling a, the main loop 2026-12-20; `skyShot`'s own `nodark` stays as a backstop). The photometry (`runSky`) runs inline in
   the Zenith job (the solve task), so `sky()` never answers busy to it; the 30 s budget ends its solve as `nomatch`.
6. The target fits the RA ring in both axis positions (the Drive may arrive flipped by itself), never promised
   unflipped (t01). The altitude follows the location mode as m18's (whole degrees with `exact`, else the band).
7. **Late ruling b (the main loop, 2026-12-20): idle on arrival.** After the zenith GoTo (its wait ends idle or
   tracking from either start) a mount that is idle is read back (`:GR#`/`:GD#`): within 1° of the zenith target the
   Drive just did not start tracking: no frame (`err=notrack`), the return still runs with the idle gate (`zenithGate`,
   wait `before=-1`) and no Centre while idle; farther (or unread) someone stopped or moved it: a STOP, the mount stays,
   `trackoff`. The zenith GoTo and the return wait up to 180 s (`kAlignHomeMs`, as Go home).

## Order and estimate

About 1 day of work: t01 `core/` zenith target and ring check (host tests) ∥ t02 phone button, texts, wiki (against
t01's route contract); t03 `hw/` run (gate, lease, GoTo, frame, photometry, return, `SKY.txt`, route); one final review.
