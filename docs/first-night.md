# First night (v0.13.0)

Nothing of v0.13.0 has run under a sky yet. Work through this in order; stop and note what failed rather than
pushing on. Details of each feature: the wiki ([docs/wiki/](wiki/Home.md), the same checklist in Onboarding); open items:
`BACKLOG.md`.

## Before leaving

- [ ] Put a stars.bin you built on the card as `OAFE/CATALOG/stars.bin` (card reader, Settings > SD card > Star
      catalog upload, or the bridge's own Tycho-2 build over a hotspot). Put the card in the bridge.
- [ ] Charge the power bank (15 V PD) and the phone.
- [ ] Phone hotspot with **mobile data** saved in the bridge (Settings > Network): needed for the catalog build and the
      GitHub update check. Everything else works on `OAFE-Bridge` alone.
- [ ] Bridge is on v0.13.0 (Settings > Update shows `0.13.0`).

## Set-up

- [ ] Power the Robin and the bridge (cable: 15 V, not USB; power the Robin off before plugging it).
- [ ] Phone on `OAFE-Bridge`, open `http://oafe.local` (or `http://192.168.4.1`).
- [ ] Settings > Setup: time (automatic from the phone) and site (GPS hop or typed).
- [ ] MPU-6050 fitted: Home + level (RA, then DEC if the second sensor is fitted, then ALT). Else align the mount to
      the OAE marks by eye and set home on the LCD.

## Easy start (align)

- [ ] Main menu > Easy start. Take one of the 3 offered bodies, GoTo, centre it on the cross (pad, or **Solve & Sync**
      once the solver is trusted), SYNC.
- [ ] Take the second body when offered; note the offset it shows (arc-minutes).

## Focus

- [ ] Camera page: live view on a bright star (1 s exposure shows it). Focus by hand, then autofocus on the same star.
      Note whether it ends sharper than by hand.

## Plate solve test

- [ ] Point at a star-rich field. Exposure 2-4 s, gain 8, **Solve**. Note the time, the scale (the Optics chip on Status / Camera shows the expected one: ~1.43"/px with the 12.5 mm; if it is off by a few %, **Use measured**),
      the rotation and the fit error. "Too few stars": try a brighter field or a longer exposure.
- [ ] **Sync**, then slew a little away and use **Solve + GoTo again**: it should land on the target.

## Polar alignment

- [ ] Point near the pole region. Turn 60 deg, Start. Read the ALT/AZ error and its hints.
- [ ] Turn the knobs, **Correct ALT** once, then **Solve again**; repeat until both are a few arcmin. Do not move DEC.

## Imaging

- [ ] Session: gain x1, exposure 5 s, 10 s, 20 s, 10 frames each. Check the background in session.txt is about
      130-170 of 255 (raise the exposure or gain if lower, lower if it clips).
- [ ] The first frame arrives 60 s after Start (the sensor settles): do not stop it early.
- [ ] Look at the stack JPEG on the phone; download the FITS and session.txt.

## Guiding

- [ ] Point near the target (and near the meridian and the equator). Camera page > Guide: **Calibrate** (exposure 2 s).
      Expect a minute or so, then "Calibrated" with the angle, the optics scale and the scale the calibration measured (close to it).
- [ ] **Start** from short exposures, watch the graph and the RMS; then start an imaging session and Start guiding with
      the session as the source.
- [ ] Check that STOP, a GoTo or tracking off ends it.

## Planes (disabled for now: skip this section)

- [ ] Hotspot with mobile data joined. Point page > Planes > Show planes. Pick a **high, slow plane in the east**.
- [ ] Track it with **a hand on STOP**. It stops itself after 3 minutes or on the strict rules (stale data, low, too
      fast, flip limit).

## Darks last

- [ ] Cap on the camera. Session with **Dark** ticked, the same exposure and gain as the lights, 10+ frames.
- [ ] Next light session with that exposure and gain should say it subtracted the master dark.

## Save and report

- [ ] `session.txt` of each session (SD card, `OAFE/RAW/<id>/`), the stacks if they look wrong.
- [ ] Solve results (time, scale, rotation, fit error, stars used) and the polar error before and after.
- [ ] The guiding RMS and the calibration numbers (angle, px/s, scale).
- [ ] What failed, with the time and what you did just before. The serial log is not needed.

## Safety

- STOP is on every page of the phone and on every screen of the LCD: use it first, then think.
- The LCD's own STOP is seen by the bridge within about 1 s: guiding, a plane track and a solve end then.
- Keep a hand on STOP for planes and for the first guiding run; the mount slews fast.
- Never plug the Robin cable into a computer, phone or charger (15 V on VBUS).
