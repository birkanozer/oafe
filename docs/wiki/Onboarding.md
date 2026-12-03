# Onboarding

From the first power-up to the first GoTo and the first photo. The firmware is on both boards
([Installer](Installer) or [Manual Installation](Manual-Installation)) and the hardware is built ([Hardware](Hardware)).
Do the first run **indoors, with the mount unloaded**, and keep a hand on STOP.

## Contents

- [1. Before you power up](#1-before-you-power-up)
- [2. Power up](#2-power-up)
- [3. Connect the phone](#3-connect-the-phone)
- [4. Clock and site](#4-clock-and-site)
- [5. Set home at the OAE marks](#5-set-home-at-the-oae-marks)
- [6. Rough polar alignment](#6-rough-polar-alignment)
- [7. Align on a star (Easy start)](#7-align-on-a-star-easy-start)
- [8. First GoTo](#8-first-goto)
- [9. First photo](#9-first-photo)
- [10. Fine polar alignment by solving](#10-fine-polar-alignment-by-solving)
- [Without a phone (LCD only)](#without-a-phone-lcd-only)
- [First night checklist](#first-night-checklist)

## 1. Before you power up

- Both ends of the link cable are labelled **"15 V – NOT USB"**, and it is plugged only into the controller end and the
  camera module, never into the ESP32's own USB-C port.
- The camera module's Mini-360 is set to 5.1 V.
- The microSD card is in the ESP32 board (FAT32).
- The supply is 12 to 24 V, behind a 3 A fuse. With the supply-sense plug fitted, Settings > Supply **Auto** follows a
  15 V power bank or a 20 V adapter ([Supply Sense](Supply-Sense)).

## 2. Power up

Switch the supply on. The LCD shows the Status screen with **SET DATE & TIME** at the bottom: the Drive has no clock
battery, so the date and time are set at every power-up (by the phone, or on the LCD).

![Status with no clock](images/lcd-status-no-clock.png)

Point and Track here stay locked until they are set.

## 3. Connect the phone

1. Join the WiFi **`OAFE-Link`**, password **`oafe12345`**.
2. Open **`http://oafe.local`** (or `http://192.168.4.1`) in Safari, Chrome or Firefox.
3. **Change the WiFi password** on Settings > Network (8 or more characters). The access point restarts; rejoin with
   the new password.
4. Optional: add your phone's hotspot (with mobile data) on the same page, for updates and the star catalog build.
5. Optional: put the page on the home screen ([Link and Phone Guide](Link-and-Phone-Guide#home-screen-icon)).

## 4. Clock and site

- **Clock:** the page sets the board's date, time and time zone from the phone by itself when it connects. Check on
  Settings > Setup that Clock says "Set from the phone"; **Set clock from phone** does it by hand.
- **Site:** **Use phone location** (needs internet on the phone: it opens a small GitHub page for the GPS fix), or type
  the latitude and longitude (decimal degrees, north and east positive) and **Use typed site**. The board remembers it.

![Setup](images/web-settings-setup.png)

**Polar alt** on that page (and on the LCD under Settings > Setup) is your latitude without its sign: the elevation the
polar axis must have.

## 5. Set home at the OAE marks

There are no switches and no level sensor: home is set by eye, and plate solving refines it later.

1. Turn RA (by hand with the clutch, or with Adjust) until the mount sits at the **RA home mark** of the OAE
   (counterweight straight down).
2. Turn DEC until the telescope points along the polar axis (the DEC home mark).
3. Set ALT by eye to the polar altitude (Polar alt above), with the ALT knob or the ALT motor on Adjust.
4. LCD: Adjust > Options > **Set home all**, or on the phone Align > **Home** > **Set home all**. The mount must be
   idle (not tracking).

Solve & Sync corrects RA and DEC later, polar alignment (step 10) corrects ALT and AZ, and after it Set home from solve
corrects home itself (step 10).

## 6. Rough polar alignment

Point the polar axis at the celestial pole: north (Polaris) in the northern hemisphere, south in the southern. ALT is
already near the polar altitude after step 5; turn the AZ adjuster (or the AZ motor on Adjust) until the polar axis
points at the pole. A compass app is close enough for a start; step 10 refines it.

## 7. Align on a star (Easy start)

Align > **Easy start** ([Link and Phone Guide](Link-and-Phone-Guide#easy-start)):

| Pick a star | Centre it |
| --- | --- |
| ![Pick](images/web-start-pick.png) | ![Centre](images/web-start-centre.png) |

1. Tap one of the 3 offered stars: the mount slews there.
2. Centre it on the cross in the live view with the pad (or in the eyepiece), then **SYNC**. With the star catalog on
   the card, **Solve & Sync** does it by itself.
3. Take the second star when offered; the offset it shows (arc-minutes) is how good the alignment is. **Finish** skips
   it.

## 8. First GoTo

Point page: search "M42" (or anything above the horizon), tap it, read the card (altitude, Sun distance, warnings), then
**GO**. The mount slews and starts tracking on arrival. **Never point a telescope at the Sun**: the mount refuses
targets within 15° of it, but check anyway.

![Target card](images/web-point-confirm.png)

## 9. First photo

1. Camera page: live view on a bright star. Under **Advanced**, switch **Auto exposure** and **Auto gain** off; about
   1 s exposure shows stars.
2. Check that the **Optics** chip shows the eyepiece and Barlow you use ([Camera and Imaging](Camera-and-Imaging#telescope-and-optics)).
3. Focus: by hand first, then Adjust > Focus > **Autofocus** on the same star.
4. **Imaging session**: exposure 5 s, 10 frames, gain 1, a target name, **Start session**. The first frame comes 60 s
   after Start. When it ends, the stack shows on the page; download the JPEG, the FITS and session.txt.
5. Later: dark frames with the cap on (**Create dark frames**), longer exposures, guiding.

## 10. Fine polar alignment by solving

With the star catalog on the card ([Star Catalog](Star-Catalog)): Align > **Polar alignment**. Point near the pole
region, **Start** (RA turn 60°, under Align > Advanced). Follow "Raise/Lower ALT by x′" and "Turn AZ left/right by y′"
(or **Correct ALT** and **Correct AZ** with the motors), then **Solve again**, until both are a few arc-minutes. With
both motors and tracking on, **Automatic** repeats this by itself until both are under 3′. Do not move DEC in between.

Then correct home itself (only now: before fine polar alignment the polar error would land in the RA home): Adjust >
Go home, start tracking, turn DEC 15-30° off home with **N** on the pad (RA stays at home), then Align > Home > **Refine
by solving** (it opens Solve & sync): **Solve**, then **Set home from solve**
([Camera and Imaging](Camera-and-Imaging#plate-solving)). The RA limits and the meridian
flip then count from the corrected home.

## Without a phone (LCD only)

1. Status > click the **SET DATE & TIME** bar: enter the date, then the time.
2. Settings > Setup: UTC offset, latitude, longitude.
3. At the OAE marks: Adjust > Options > **Set home all**.
4. Menu > **Point**: type the RA and Dec of a bright star (of date), GO, centre it with Adjust, then Adjust > Options >
   **Sync on target**.
5. Menu > Point for each target. [Drive LCD Guide](Drive-LCD-Guide).

## First night checklist

Under the sky for the first time? Work through this in order; stop and note what failed rather than pushing on.

**Before leaving**

- [ ] `stars.bin` on the card as `OAFE/CATALOG/stars.bin` ([Star Catalog](Star-Catalog)).
- [ ] Power bank (15 V PD) and phone charged.
- [ ] A phone hotspot with mobile data saved in the Link (for the catalog build and updates; everything else works on
      `OAFE-Link` alone).
- [ ] Link on the latest release (Settings > Update).

**Set-up**: power the Drive and the Link (power off before plugging the cable), phone on `OAFE-Link`, clock and
site, the OAE marks and Set home.

**Align**: Easy start, first star (SYNC), second star (note the offset).

**Focus**: live view on a bright star (1 s), focus by hand, then autofocus; note whether it ends sharper.

**Plate solve**: a star-rich field, exposure 2 to 4 s, gain 8, **Solve**. Note the time, the scale (about 1.43″/px with
the 12.5 mm; if a few % off, **Use measured**), the rotation and the fit error. **Sync**, slew a little away, **Solve +
GoTo again**: it should land on the target.

**Polar alignment** (Align): near the pole, turn 60°, Start, follow the hints, **Correct ALT** and **Correct AZ** once,
**Solve again** (note whether the AZ error shrank: if it grew, the AZ motor turns the wrong way). Then **Automatic** with
tracking on; note the rounds and the end.

**Imaging**: gain x1, 5 s, 10 s, 20 s, 10 frames each. The background in session.txt should be about 130 to 170 of
255 (more exposure or gain if lower, less if it clips). Look at the stack JPEG; download the FITS and session.txt.

**Guiding**: near the target (and near the meridian and the equator): **Calibrate** (2 s), expect about a minute,
then "Calibrated" with the angle and scale. **Start** from short exposures, watch the graph and the RMS; then guide on
an imaging session's frames. Check that STOP, a GoTo or tracking off ends it.

**Darks last**: cap on, Camera page > **Create dark frames** (about an hour and a half for the default 12 pairs). The next
light session with one of those exposures and gains should say it subtracted the master dark.

**Save and report**: each session's `session.txt`, the solve results, the polar error before and after, the guiding
RMS and calibration numbers, and what failed with the time.

**Safety**: the docked mount bar on every phone page is STOP whenever the mount moves, and a click on the LCD always stops: use it first, then think (a phone STOP during a move that began while tracking is followed by tracking again; the LCD's click leaves it off). The LCD's STOP reaches the Link
within about 1 s (guiding and a solve end then). Never plug the link cable into a computer, phone or charger.
