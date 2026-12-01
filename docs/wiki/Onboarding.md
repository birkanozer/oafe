# Onboarding

From the first power-up to the first GoTo and the first photo. The firmware is on both boards
([Installer](Installer) or [Manual Installation](Manual-Installation)) and the hardware is built ([Hardware](Hardware)).
Do the first run **indoors, with the mount unloaded**, and keep a hand on STOP.

## Contents

- [1. Before you power up](#1-before-you-power-up)
- [2. Power up](#2-power-up)
- [3. Connect the phone](#3-connect-the-phone)
- [4. Clock and site](#4-clock-and-site)
- [5. Calibrate the level sensor (once)](#5-calibrate-the-level-sensor-once)
- [6. Home and level](#6-home-and-level)
- [7. Rough polar alignment](#7-rough-polar-alignment)
- [8. Align on a star (Easy start)](#8-align-on-a-star-easy-start)
- [9. First GoTo](#9-first-goto)
- [10. First photo](#10-first-photo)
- [11. Fine polar alignment by solving](#11-fine-polar-alignment-by-solving)
- [Without a phone (LCD only)](#without-a-phone-lcd-only)
- [First night checklist](#first-night-checklist)

## 1. Before you power up

- Both ends of the link cable are labelled **"15 V – NOT USB"**, and it is plugged only into the Robin end and the
  camera module, never into the ESP32's own USB-C port.
- The camera module's Mini-360 is set to 5.1 V.
- The microSD card is in the ESP32 board (FAT32).
- The supply is 12 to 24 V, behind a 3 A fuse. With the supply-sense plug fitted, Settings > Supply **Auto** follows a
  15 V power bank or a 20 V adapter ([Supply Sense](Supply-Sense)).

## 2. Power up

Switch the supply on. The LCD shows the Status screen with **SET DATE & TIME** at the bottom: the Robin has no clock
battery, so the date and time are set at every power-up (by the phone, or on the LCD).

![Status with no clock](images/lcd-status-no-clock.png)

Point and Track here stay locked until they are set.

## 3. Connect the phone

1. Join the WiFi **`OAFE-Bridge`**, password **`oae12345`**.
2. Open **`http://oafe.local`** (or `http://192.168.4.1`) in Safari, Chrome or Firefox.
3. **Change the WiFi password** on Settings > Network (8 or more characters). The access point restarts; rejoin with
   the new password.
4. Optional: add your phone's hotspot (with mobile data) on the same page, for updates and the star catalog build.
5. Optional: put the page on the home screen ([Bridge and Phone Guide](Bridge-and-Phone-Guide#home-screen-icon)).

## 4. Clock and site

- **Clock:** the page sets the board's date, time and time zone from the phone by itself when it connects. Check on
  Settings > Setup that Clock says "Set from the phone"; **Set clock from phone** does it by hand.
- **Site:** **Use phone location** (needs internet on the phone: it opens a small GitHub page for the GPS fix), or type
  the latitude and longitude (decimal degrees, north and east positive) and **Use typed site**. The board remembers it.

![Setup](images/web-settings-setup.png)

**Polar alt** on that page (and on the LCD under Settings > Setup) is your latitude without its sign: the elevation the
polar axis must have.

## 5. Calibrate the level sensor (once)

The MPU-6050 is an **optional add-on**. Without it, skip this step: set RA (and DEC) home by hand with Adjust >
Options > Set home, and level ALT by hand to the polar altitude; Easy start then offers no levelling and nothing
faults.

Needed once, so the MPU-6050 knows what "home" and "level" are. Until then Home RA and Level ALT are refused
("Calibrate 1st").

1. Turn RA by hand or with Adjust until the mount sits at the **RA home mark** of the OAE (counterweight straight down).
2. Measure the real elevation of the polar axis with an inclinometer or a phone level app laid along it.
3. Phone: Settings > Setup > Level > **Polar axis elevation now (°)**, type it, **Calibrate**. LCD: Settings > Level >
   **Calibrate**, enter it.

With the optional DEC sensor: after Home RA, point the telescope along the polar axis by hand and press **Calibrate
DEC** once.

## 6. Home and level

Phone: Settings > Setup > **Home + level** (or Easy start offers it). LCD: Settings > Level > **Home+level**. The mount
must be idle (not tracking).

1. **Home RA**: RA turns until the sensor reads home (counterweight down).
2. **Home DEC**: with the DEC sensor, DEC moves to the pole; without it, set DEC to the pole by hand.
3. **Level ALT**: the ALT motor moves until the polar axis stands at the polar altitude.

Any STOP (or a click on the LCD) stops it. Without the level sensor: line the mount up with the OAE marks by eye, then
LCD Adjust > Options > **Set home all** (or the phone's Adjust > **Set home all**).

## 7. Rough polar alignment

Point the polar axis at the celestial pole: north (Polaris) in the northern hemisphere, south in the southern. ALT is
already at the polar altitude after step 6; turn the AZ adjuster (or the AZ motor on Adjust) until the polar axis
points at the pole. A compass app is close enough for a start; step 11 refines it.

## 8. Align on a star (Easy start)

Menu > **Easy start** ([Bridge and Phone Guide](Bridge-and-Phone-Guide#easy-start)):

| Pick a star | Centre it |
| --- | --- |
| ![Pick](images/web-start-pick.png) | ![Centre](images/web-start-centre.png) |

1. Tap one of the 3 offered stars: the mount slews there.
2. Centre it on the cross in the live view with the pad (or in the eyepiece), then **SYNC**. With the star catalog on
   the card, **Solve & Sync** does it by itself.
3. Take the second star when offered; the offset it shows (arc-minutes) is how good the alignment is. **Finish** skips
   it.

## 9. First GoTo

Point page: search "M42" (or anything above the horizon), tap it, read the card (altitude, Sun distance, warnings), then
**GO**. The mount slews and starts tracking on arrival. **Never point a telescope at the Sun**: the mount refuses
targets within 15° of it, but check anyway.

![Target card](images/web-point-confirm.png)

## 10. First photo

1. Camera page: live view on a bright star. Switch **Auto exposure** and **Auto gain** off; about 1 s exposure shows
   stars.
2. Check that the **Optics** chip shows the eyepiece and Barlow you use ([Camera and Imaging](Camera-and-Imaging#telescope-and-optics)).
3. Focus: by hand first, then Adjust > Focus > **Autofocus** on the same star.
4. **Imaging session**: exposure 5 s, 10 frames, gain 1, a target name, **Start session**. The first frame comes 60 s
   after Start. When it ends, the stack shows on the page; download the JPEG, the FITS and session.txt.
5. Later: dark frames with the cap on (tick **Dark**), longer exposures, guiding.

## 11. Fine polar alignment by solving

With the star catalog on the card ([Star Catalog](Star-Catalog)): Camera page > **Polar alignment**. Point near the pole
region, RA turn 60°, **Start**. Follow "Raise/Lower ALT by x′" and "Turn AZ left/right by y′" (or **Correct ALT**),
then **Solve again**, until both are a few arc-minutes. Do not move DEC in between.

## Without a phone (LCD only)

1. Status > click the **SET DATE & TIME** bar: enter the date, then the time.
2. Settings > Setup: UTC offset, latitude, longitude.
3. Settings > Level > **Home+level** (or Adjust > Options > Set home all at the OAE marks).
4. Menu > **Point**: type the RA and Dec of a bright star (of date), GO, centre it with Adjust, then Adjust > Options >
   **Sync on target**.
5. Menu > Point for each target. [Robin LCD Guide](Robin-LCD-Guide).

## First night checklist

Under the sky for the first time? Work through this in order; stop and note what failed rather than pushing on.

**Before leaving**

- [ ] `stars.bin` on the card as `OAFE/CATALOG/stars.bin` ([Star Catalog](Star-Catalog)).
- [ ] Power bank (15 V PD) and phone charged.
- [ ] A phone hotspot with mobile data saved in the bridge (for the catalog build and updates; everything else works on
      `OAFE-Bridge` alone).
- [ ] Bridge on the latest release (Settings > Update).

**Set-up**: power the Robin and the bridge (power off before plugging the cable), phone on `OAFE-Bridge`, clock and
site, Home + level (or the OAE marks and Set home).

**Align**: Easy start, first star (SYNC), second star (note the offset).

**Focus**: live view on a bright star (1 s), focus by hand, then autofocus; note whether it ends sharper.

**Plate solve**: a star-rich field, exposure 2 to 4 s, gain 8, **Solve**. Note the time, the scale (about 1.43″/px with
the 12.5 mm; if a few % off, **Use measured**), the rotation and the fit error. **Sync**, slew a little away, **Solve +
GoTo again**: it should land on the target.

**Polar alignment**: near the pole, turn 60°, Start, follow the hints, **Correct ALT** once, **Solve again**.

**Imaging**: gain x1, 5 s, 10 s, 20 s, 10 frames each. The background in session.txt should be about 130 to 170 of
255 (more exposure or gain if lower, less if it clips). Look at the stack JPEG; download the FITS and session.txt.

**Guiding**: near the target (and near the meridian and the equator): **Calibrate** (2 s), expect about a minute,
then "Calibrated" with the angle and scale. **Start** from short exposures, watch the graph and the RMS; then guide on
an imaging session's frames. Check that STOP, a GoTo or tracking off ends it.

**Darks last**: cap on, a session with **Dark** ticked at the lights' exposure and gain, 10+ frames. The next light
session with that exposure and gain should say it subtracted the master dark.

**Save and report**: each session's `session.txt`, the solve results, the polar error before and after, the guiding
RMS and calibration numbers, and what failed with the time.

**Safety**: STOP is on every page and every LCD screen: use it first, then think. The LCD's STOP reaches the bridge
within about 1 s (guiding and a solve end then). Never plug the link cable into a computer, phone or charger.
