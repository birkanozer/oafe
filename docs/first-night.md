# First night

Nothing of the current beta has run under a sky yet. Work through this in order; stop and note what failed rather than
pushing on. Details of each feature: the wiki ([docs/wiki/](wiki/Home.md), the same checklist in Onboarding); per-feature
bench checks: [bench-test.md](bench-test.md).

## Before leaving

- [ ] Put a stars.bin you built on the card as `OAFE/CATALOG/stars.bin` (card reader, Settings > SD card > Star
      catalog upload, or the Link's own Tycho-2 build over a hotspot). Put the card in the Link.
- [ ] Charge the power bank (15 V PD) and the phone.
- [ ] Phone hotspot with **mobile data** saved in the Link (Settings > Network): needed for the catalog build and the
      GitHub update check. Everything else works on `OAFE-Link` alone.
- [ ] Link is on the beta you are testing (Settings > Update shows its version).

## Set-up

- [ ] Power the Drive and the Link (cable: 15 V, not USB; power the Drive off before plugging it).
- [ ] Phone on `OAFE-Link` (Own WiFi Auto: ~20 s after power-up with a hotspot saved, and none while the Link is on
      that hotspot: put the phone on the hotspot then), open `http://oafe.local` (or `http://192.168.4.1`).
- [ ] Settings > Setup: time (automatic from the phone) and site (GPS hop or typed).
- [ ] Align the mount to the OAE marks by eye (RA counterweight down, DEC along the polar axis) and set home (LCD
      Adjust > Set home all, or the phone's Adjust > Set home for all). The automatic alignment (below) refines it: ALT/AZ with the
      motors, then home itself from a plate solve.

## A first star

- [ ] Point page: a bright star that is up, **GO**, centre it with Adjust > Hold (the pad), **SYNC** on the Point card.
      Then a second star far away; note how far off it landed (arc-minutes).

## Focus

- [ ] Camera page: Live on a bright star (1 s exposure in the view settings sheet shows it). Focus by hand, then autofocus on the same star.
      Note whether it ends sharper than by hand.

## Plate solve test

- [ ] Point at a star-rich field, Adjust > Align > **Solve and sync here** (exposure and gain empty = Auto). Note the time, the
      exposure it chose, the scale (the Optics chip on Status / Camera shows the expected one: ~1.43"/px with the
      12.5 mm; if it is off by a few %, **Use measured** under Camera and focus settings), the rotation and the fit
      error. "Too few stars": try a brighter field.

## Automatic alignment

- [ ] Home set at the OAE marks, tracking on, Adjust > **Align**: every readiness item ticked, the
      suggested eyepiece in the focuser. **Start automatic alignment**.
- [ ] Note each stage's value: the autofocus result, the first polar error, the rounds and the errors per round (did
      the AZ error shrink after the first correction? If it grew, the `:MAZ` sign is wrong), how the loop ends (done /
      rounds / diverging), the home shift of Set the true home, and that it ends tracking at home.
- [ ] **Test on a bright star**: note the offset; **Solve and sync here** takes it out.

## Imaging

- [ ] Session: Advanced, gain x1, exposure 5 s, 10 s, 20 s, 10 frames each. Check the background in session.txt is
      about 130-170 of 255 (raise the exposure or gain if lower, lower if it clips).
- [ ] An **Auto x1** session of 10 shots: note the locked exposure in the session card and session.txt
      (`probe_median`, `exposure_locked`) and whether the stack background lands in the same band.
- [ ] After a GoTo with the camera behind the eyepiece: the automatic centring on Point's Arrived card (rounds, the
      offset at the end).
- [ ] The first frame arrives about 2 min after Start (RAW setup, then the sensor settles): do not stop it early.
- [ ] Look at the stack JPEG on the phone; download the FITS and session.txt.

## Guiding

- [ ] Point near the target (and near the meridian and the equator). Settings > Camera, eyepiece row: **Calibrate**
      (guide exposure 2 s). Expect a minute or so, then the calibration with the angle, the optics scale and the scale
      the calibration measured (close to it).
- [ ] Start an imaging session: guiding starts by itself (the Guiding card's State line); watch the graph and the RMS.
- [ ] Check that a GoTo or a nudge pauses it and it comes back after the settle time, and that STOP or tracking off
      stops it until tracking is on again.
- [ ] Polar correction from the guide drift: tick it, guide an imaging session for 20+ minutes, note the drift line,
      each correction in session.txt and whether the star stays found after it.

## Planes (disabled for now: skip this section)

- [ ] Hotspot with mobile data joined. Point page > Planes > Show planes. Pick a **high, slow plane in the east**.
- [ ] Track it with **a hand on STOP**. It stops itself after 3 minutes or on the strict rules (stale data, low, too
      fast, flip limit).

## Darks last

- [ ] Cap on the camera. Settings > Camera > **Create dark frames**: confirm "Lens cap on?", let it run (about 35-40 min
      for the default 4 pairs of 30 frames; **Cancel** keeps the pairs finished so far).
- [ ] Next light session with one of those exposures and gains should say it subtracted the master dark. A light
      session started with a pair that has none offers the dark first (now, later or skip).

## Save and report

- [ ] `session.txt` of each session (SD card, `OAFE/NIGHTS/<night>/RAWS/<run>/`, or Images), the stacks if they
      look wrong.
- [ ] Solve results (time, scale, rotation, fit error, stars used) and the polar error before and after.
- [ ] The guiding RMS and the calibration numbers (angle, px/s, scale).
- [ ] What failed, with the time and what you did just before. The serial log is not needed.

## Safety

- STOP is on every page of the phone and on every screen of the LCD: use it first, then think.
- The LCD's own STOP is seen by the Link within about 1 s: guiding, a plane track and a solve end then.
- Keep a hand on STOP for planes and for the first guiding run; the mount slews fast.
- Never plug the link cable into a computer, phone or charger (15 V on VBUS).
