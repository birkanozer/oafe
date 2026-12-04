# First night (v0.13.0)

Nothing of v0.13.0 has run under a sky yet. Work through this in order; stop and note what failed rather than
pushing on. Details of each feature: the wiki ([docs/wiki/](wiki/Home.md), the same checklist in Onboarding); per-feature
bench checks: [bench-test.md](bench-test.md).

## Before leaving

- [ ] Put a stars.bin you built on the card as `OAFE/CATALOG/stars.bin` (card reader, Settings > SD card > Star
      catalog upload, or the Link's own Tycho-2 build over a hotspot). Put the card in the Link.
- [ ] Charge the power bank (15 V PD) and the phone.
- [ ] Phone hotspot with **mobile data** saved in the Link (Settings > Network): needed for the catalog build and the
      GitHub update check. Everything else works on `OAFE-Link` alone.
- [ ] Link is on v0.13.0 (Settings > Update shows `0.13.0`).

## Set-up

- [ ] Power the Drive and the Link (cable: 15 V, not USB; power the Drive off before plugging it).
- [ ] Phone on `OAFE-Link`, open `http://oafe.local` (or `http://192.168.4.1`).
- [ ] Settings > Setup: time (automatic from the phone) and site (GPS hop or typed).
- [ ] Align the mount to the OAE marks by eye (RA counterweight down, DEC along the polar axis) and set home (LCD
      Adjust > Set home all, or the phone's Align > Home > Set home all). Plate solving refines it: Solve & Sync for RA/DEC, polar
      alignment for ALT/AZ, then Set home from solve for home itself (below, after polar alignment).

## Easy start (align)

- [ ] Align > Easy start. Take one of the 3 offered bodies, GoTo, centre it on the cross (pad, or **Solve & Sync**
      once the solver is trusted), SYNC.
- [ ] Take the second body when offered; note the offset it shows (arc-minutes).

## Focus

- [ ] Camera page: live view on a bright star (1 s exposure, under Advanced, shows it). Focus by hand, then autofocus on the same star.
      Note whether it ends sharper than by hand.

## Plate solve test

- [ ] Point at a star-rich field. Exposure 2-4 s, gain 8, **Solve**. Note the time, the scale (the Optics chip on Status / Camera shows the expected one: ~1.43"/px with the 12.5 mm; if it is off by a few %, **Use measured**),
      the rotation and the fit error. "Too few stars": try a brighter field or a longer exposure.
- [ ] **Sync**, then slew a little away and use **Solve + GoTo again**: it should land on the target.

## Polar alignment

- [ ] Align > Polar alignment. Point near the pole region. Turn 60 deg (Align > Advanced), Start. Read the ALT/AZ
      error and its hints.
- [ ] Turn the knobs, **Correct ALT** and **Correct AZ** once, then **Solve again**; repeat until both are a few arcmin.
      Do not move DEC. Note whether Correct AZ made the AZ error smaller (if it grew, the `:MAZ` sign is wrong).
- [ ] With tracking on, **Automatic**: note the rounds, the errors per round and how it ends (done / rounds /
      diverging).
- [ ] Then correct home itself (needs the fine polar alignment first: the polar error would land in the RA home):
      Go home, tracking on, turn DEC 15-30° off home with N on the pad (RA stays at home), **Solve**, then **Set home
      from solve** (Align > Solve & sync, or Home > Refine by solving). Note the shifts the confirm showed.

## Imaging

- [ ] Session: gain x1, exposure 5 s, 10 s, 20 s, 10 frames each. Check the background in session.txt is about
      130-170 of 255 (raise the exposure or gain if lower, lower if it clips).
- [ ] The first frame arrives 60 s after Start (the sensor settles): do not stop it early.
- [ ] Look at the stack JPEG on the phone; download the FITS and session.txt.

## Guiding

- [ ] Point near the target (and near the meridian and the equator). Camera > Advanced: **Calibrate** (exposure 2 s).
      Expect a minute or so, then "Calibrated" with the angle, the optics scale and the scale the calibration measured (close to it).
- [ ] **Start guiding** with no session running (short exposures), watch the graph and the RMS; then start an imaging
      session and press Start guiding again: it guides from the session's frames.
- [ ] Check that STOP, a GoTo or tracking off ends it.
- [ ] Polar correction from the guide drift: tick it, guide an imaging session for 20+ minutes, note the drift line,
      each correction in session.txt and whether the star stays found after it.

## Planes (disabled for now: skip this section)

- [ ] Hotspot with mobile data joined. Point page > Planes > Show planes. Pick a **high, slow plane in the east**.
- [ ] Track it with **a hand on STOP**. It stops itself after 3 minutes or on the strict rules (stale data, low, too
      fast, flip limit).

## Darks last

- [ ] Cap on the camera. Camera page > **Create dark frames**: confirm "Lens cap on?", let it run (about an hour and a
      half for the default 12 pairs; **Cancel** keeps the pairs finished so far).
- [ ] Next light session with one of those exposures and gains should say it subtracted the master dark. A light
      session started with a pair that has none offers the dark first (now, later or skip).

## Save and report

- [ ] `session.txt` of each session (SD card, `OAFE/RAW/<id>/`), the stacks if they look wrong.
- [ ] Solve results (time, scale, rotation, fit error, stars used) and the polar error before and after.
- [ ] The guiding RMS and the calibration numbers (angle, px/s, scale).
- [ ] What failed, with the time and what you did just before. The serial log is not needed.

## Safety

- STOP is on every page of the phone and on every screen of the LCD: use it first, then think.
- The LCD's own STOP is seen by the Link within about 1 s: guiding, a plane track and a solve end then.
- Keep a hand on STOP for planes and for the first guiding run; the mount slews fast.
- Never plug the link cable into a computer, phone or charger (15 V on VBUS).
