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
- [7. Align on a star](#7-align-on-a-star)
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

Switch the supply on. After the splash the LCD shows **Connecting to Iris** for up to 15 s (any input skips it), then the
Status screen. OAC Motus (the mount controller) has no clock battery, so the date and time are set at every power-up: with OAC Iris (the camera module) on a hotspot
with internet it sets the clock by itself a few seconds in, and the bar reads **SET SITE** or **SET HOME** instead; with no
Iris (or no internet) the bar reads **SET DATE & TIME**, and the phone or the LCD sets it. The picture below is that case.

![Status with no clock](images/lcd-02-status-03-no-clock.png)

Point and Track here stay locked until they are set; the `SET SITE` and `SET HOME` bars follow, in that order (steps 4
and 5).

## 3. Connect the phone

1. Join the WiFi **`OAC-Iris`**, password **`oac12345`**. With a phone hotspot saved on Iris it can take about
   20 s to appear (Own WiFi Auto, the default), and not at all while Iris is on your hotspot.
2. Open **`https://oac.local`** (or `https://192.168.4.1`) in Safari, Chrome or Firefox. The first time the browser
   warns about the certificate: [what to tap](#the-certificate-warning).
3. **Change the WiFi password** on Settings > Network (8 or more characters). The access point restarts; rejoin with
   the new password.
4. Optional: add your phone's hotspot (with mobile data) on the same page: Iris gets internet for updates, and a phone on the
   same hotspot can build the star catalog.
5. Optional: add the page to the phone as an icon ([Iris and Phone Guide](Iris-and-Phone-Guide#phone-icon)).

### The certificate warning

The page is served over HTTPS, so the browser needs a certificate. Iris makes its own, once, on first power-up. No
company vouches for it, so the browser warns on the first visit: it cannot tell that the page really comes from Iris.
Accept it only on your own hotspot or on `OAC-Iris`; the connection is encrypted from then on. Tap through it once:

- **iPhone, Safari** (tried): **Show Details**, then **visit this website**, then **Visit Website**.
- **Android, Chrome** (not tried yet; expected): **Advanced**, then **Proceed to oac.local (unsafe)**.

It normally comes once per phone and per address: `https://oac.local` and `https://192.168.4.1` are two addresses, so
each can ask once. It comes back only if the browser forgets its choice (cleared site data) or Iris's stored data is erased (a full
flash erase); an update or a new IP address does not change the certificate. Port 80
(`http://`) serves nothing: it only forwards to `https://`, so an old bookmark still arrives.

## 4. Clock and site

- **Clock:** the page sets the board's date, time and time zone from the phone by itself when it connects. Check on
  Settings > Setup that Clock says "Set from the phone"; **Set clock from phone** does it by hand.
- **Site:** **Use phone location** (the browser asks once for the phone's location; it goes only to Iris), or type
  the latitude and longitude (decimal degrees, north and east positive) and **Use typed site**. The board keeps it, but
  after every power-up it counts only once sent again: repeat **Use phone location** or **Use typed site** each time
  (or on the LCD open Settings > Setup > Latitude, then Longitude, and click through each). GoTo and tracking wait for it.

![Setup](images/web-06-settings-00-setup.png)

**Polar alt** on that page (and on the LCD under Settings > Setup) is your latitude without its sign: the elevation the
polar axis must have.

## 5. Set home at the OAE marks

There are no switches and no level sensor: home is set by eye, and plate solving refines it later.

1. Turn RA (by hand with the clutch, or with Adjust) until the mount sits at the **RA home mark** of the OAE
   (counterweight straight down).
2. Turn DEC until the telescope points along the polar axis (the DEC home mark).
3. Set ALT by eye to the polar altitude (Polar alt above), with the ALT knob or the ALT motor on Adjust.
4. LCD: Adjust (or the menu's **Set home** row, or the **SET HOME** bar) > the `≡` cell > **Set home all**, or on the phone Adjust > **Set home for all**. The mount must be
   idle (not tracking). Home is not kept across power-up: do this after every power-up. GoTo, tracking and Sync wait
   for it (and for the date and time and the site), Go home waits for it.

Solve and sync corrects RA and DEC later; the automatic alignment (step 10) corrects ALT and AZ and then home itself.

## 6. Rough polar alignment

Point the polar axis at the celestial pole: north (Polaris) in the northern hemisphere, south in the southern. ALT is
already near the polar altitude after step 5; turn the AZ adjuster (or the AZ motor on Adjust) until the polar axis
points at the pole. A compass app is close enough for a start; step 10 refines it.

## 7. Align on a star

With the star catalog on the card the automatic alignment (step 10) does this from the sky; afterwards Adjust > Align >
**Test on a bright star** goes to a bright star that is up and shows how far off the GoTo landed, and **Solve and sync
here** takes the rest out.

Without the catalog: Point page, pick a bright star that is up (Vega, Altair, Capella...), **GO**, centre it in the
eyepiece with Adjust > **Hold** (the pad), then **SYNC** on the Point card. A second star far away shows how good it is.

## 8. First GoTo

Point page: search "M42" (or anything above the horizon), tap it, read the card (altitude, Sun distance, warnings), then
**GO**. The mount slews and starts tracking on arrival. **Never point a telescope at the Sun**: the mount refuses
targets within 15° of it, but check anyway.

![Target card](images/web-02-point-02-confirm.png)

## 9. First photo

1. Camera page: **Live** on a bright star. In its settings (the cog), switch **Auto exposure** and **Auto gain** off;
   about 1 s exposure shows stars. **Frame** (the default) shows fainter stars by itself.
2. Check that the **Optics** dropdown shows the eyepiece and Barlow you use ([Camera and Imaging](Camera-and-Imaging#telescope-and-optics)).
3. Focus: by hand first, then Adjust > Focus > **Autofocus** on the same star.
4. **Imaging session**: Frame preset **Auto x2**, **Shots** 10, **Start session** (or a preset such as 10 s x2). The
   first frame comes about two minutes after Start (Auto first takes one probe frame to pick the exposure). When it ends,
   the Last stack card shows the stack; download the JPEG, the FITS and session.txt.
5. Later: dark frames with the cap on (Settings > Camera > **Create dark frames**, about 45 to 50 minutes for the 4 default pairs of 30 frames), longer exposures, and a guide
   calibration (Settings > Camera > Calibrate): guiding then runs by itself during every session.

## 10. Fine polar alignment by solving

With the star catalog on the card ([Star Catalog](Star-Catalog)), the ALT and AZ motors and home set at the marks:
Adjust > **Align**. When the readiness row is all ticked (tracking on too), put in the eyepiece it suggests and press **Start
automatic alignment**. It focuses, solves at home, turns RA and solves again, corrects ALT and AZ with the motors until
both are under 3′, then goes home, turns DEC 20° off the pole, solves and moves home to the solved position (at southern
sites too: untested on a real mount), and goes home again ([Camera and Imaging](Camera-and-Imaging#polar-alignment-by-solving)). The RA limits and the
meridian flip then count from the corrected home. Any STOP ends it; keep the page open while it runs.

## Without a phone (LCD only)

1. Status > click the **SET DATE & TIME** bar: enter the date, then the time.
2. Settings > Setup: UTC offset, latitude, longitude (once). After every power-up click the **SET SITE** bar: the stored
   latitude, one click, then the longitude, one click (GoTo and tracking wait for both; a board that never stored a site
   opens them field by field).
3. At the OAE marks: click the **SET HOME** bar (it opens Adjust), then the `≡` cell > **Set home all**. The menu's
   fourth row then reads **Go home**.
4. Menu > **Point**: type the RA and Dec of a bright star (of date), GO, centre it with Adjust, then Point again with
   the same coordinates > **SYNC**.
5. Menu > Point for each target. [Motus LCD Guide](Motus-LCD-Guide).

## First night checklist

Under the sky for the first time? Work through this in order; stop and note what failed rather than pushing on.

**Before leaving**

- [ ] `stars.bin` on the card as `OAC/CATALOG/stars.bin` ([Star Catalog](Star-Catalog)).
- [ ] Power bank (15 V PD) and phone charged.
- [ ] A phone hotspot with mobile data saved in Iris (for updates, and for the catalog build with the phone on it too;
      everything else works on `OAC-Iris` alone).
- [ ] Iris on the latest release (Settings > Update).

**Set-up**: power Motus and Iris (power off before plugging the cable), phone on `OAC-Iris`, clock and
site, the OAE marks and Set home.

**Align**: Point page, a bright star, GO, centre it with Adjust > Hold, SYNC; a second star far away (note the offset).

**Focus**: live view on a bright star (1 s), focus by hand, then autofocus; note whether it ends sharper.

**Plate solve**: a star-rich field, **Solve and sync here** (exposure Auto). Note the time, the exposure it chose, the
scale (about 1.43″/px with the 12.5 mm; if a few % off, **Use measured**), the rotation and the fit error.

**Automatic alignment** (Adjust > Align): from home, **Start automatic alignment**; note each stage's value, the rounds, whether
the AZ error shrank after the first correction (if it grew, the AZ motor turns the wrong way) and the home shift. Then
**Test on a bright star** and note the offset.

**Imaging**: Advanced, gain x1, 5 s, 10 s, 20 s, 10 frames each. The background in session.txt should be about 130
to 170 of 255 (more exposure or gain if lower, less if it clips). Then an **Auto x2** session: note the exposure it
locked (it aims at about 170). Look at the stack JPEG; download the FITS and session.txt.

**Guiding**: near the target (and near the meridian and the equator): Settings > Camera, Eyepiece row, **Calibrate**
(guide exposure 2 s), expect a minute or two, then the calibration with its date and scale. Start an imaging session:
guiding starts by itself; watch the graph and the RMS. Check that a GoTo or a nudge pauses it and it resumes after the
settle time (5 s), and that STOP or tracking off stops it until tracking is on again.

**Darks last**: cap on, Settings > Camera > **Create dark frames** (30 frames for each of the 4 default pairs, about 45 to 50 minutes; take them the same night as the lights). The next
light session with one of those exposures and gains should say it subtracted the master dark.

**Save and report**: each session's `session.txt`, the solve results, the polar error before and after, the guiding
RMS and calibration numbers, and what failed with the time.

**Safety**: the docked mount bar on every phone page is STOP whenever the mount moves, and a click on the LCD always stops: use it first, then think (a phone STOP during a move that began while tracking is followed by tracking again; the LCD's click leaves it off). The LCD's STOP reaches Iris
within about 1 s (guiding stops and a solve or Centre on target ends then). Never plug the link cable into a computer, phone or charger.
