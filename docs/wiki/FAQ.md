# FAQ

**Is this the official OpenAstroTech firmware?**
No. OAC is an unofficial, personal project, not affiliated with or endorsed by OpenAstroTech. It forks
OpenAstroTracker-Firmware v1.14.0 and runs their OpenAstroExplorer (OAE) mount. For the official firmware and support,
go to [OpenAstroTech](https://github.com/OpenAstroTech).

**Do I need internet in the field?**
No. OAC Iris (the camera module) makes its own WiFi and serves the page; the sky maths runs on the phone. Internet (through a phone
hotspot Iris joins) is only needed for updates, the clock without a phone and, on the phone, building the star catalog.
The phone's location needs none.

**Do I need to install an app?**
No. Safari, Chrome or Firefox on any phone. You can add the page to the phone as an icon.

**Why does the browser warn about a certificate?**
Iris serves the page over HTTPS (`https://oac.local`), because browsers give a plain page no GPS, no Share button and
no way to keep the screen on. Iris makes its own certificate, which no authority vouches for, so each phone warns once:
[what to tap](Onboarding#the-certificate-warning). Port 80 (`http://`) only forwards to `https://`. Stellarium (port
4030) and the USB console stay plain.

**Can I use it without a phone?**
Yes. The Ender-3 LCD and knob run the mount alone: clock and site, GoTo by coordinates, tracking, step moves, homing,
every setting ([Motus LCD Guide](Motus-LCD-Guide)). The camera features need the phone page.

**Can I use it without the camera, or without the LCD?**
Without the camera module there is no Iris, so no phone page: use the LCD, or the USB port on OAC Motus (the mount controller) with ASCOM or
Stellarium desktop. Without the LCD the phone does everything, but note that `USE_LCD_UI 0` also builds without the
settings table (it lives in the LCD code).
<!-- check: whether a build with USE_LCD_UI 1 and no screen plugged in runs fine (software SPI only writes). -->

**Can two phones use it at once?**
Yes, but one controls and the others watch: they see the status and images and can press STOP. Take control on the
banner moves control after the first phone agrees, or after 30 s without an answer
([One controlling phone](Iris-and-Phone-Guide#one-controlling-phone)).

**Why did my GoTos get closer after a few solves, then drift back after a Sync?**

Iris learns your mount's small errors from plate solves and corrects every GoTo ([Pointing Model](Pointing-Model)). A Sync, Set home, a new site or an ALT/AZ move changes the mount's geometry and clears it; it fills again from the next solves.

**Does it work with Stellarium?**
Yes: telescope type Meade LX200, Iris's IP, port 4030 (over WiFi), or Motus's USB port at 19200 baud.
[Iris and Phone Guide](Iris-and-Phone-Guide#stellarium).

**Why is an object I know not in Point's Tonight list?**
The list shows what your active optics preset can reach: signal to noise 10 within 999 frames, standing above 30° in
full darkness from your site, with the Moon counted. A faint nebula in a short eyepiece field, an object that never
rises high enough, or one that is only up in twilight is left out. It also needs the object catalog built again once
from v0.22.0-beta.11 and the site, date, time and home set. Search still finds everything. [Iris and Phone Guide](Iris-and-Phone-Guide#point).

**How accurate is "estimate, ±1.5 mag"?**
The reach model (the same as the [imaging calculator](Camera-and-Imaging#telescope-and-optics) on the project site) rests on assumed constants for
the camera and the sky, not yet measured on a clear night, so a limit can be off by about 1.5 magnitudes either way. Set
**Sky (SQM)** on Point to your site's sky (or use a measured value) and treat the lists as a guide to try, not a promise.

**Why does a Moon session have no dark frames and no sky value?**
The Moon is metered in milliseconds, where a sensor's dark current is nearly nothing, so a master dark has nothing to take
away (the stack JPEG removes the black level itself). The sky brightness (SQM) is measured on stars, and a stack of the
Moon has none to measure, so a Moon run has no `sky:` line. [Camera and Imaging](Camera-and-Imaging#the-moon).

**Which boards can I use?**
The MKS Robin E3 v1.1 and the ESP32-S3 WROOM CAM are fully supported; a few others are built but not tested on hardware.
[Supported Boards](Supported-Boards).

**Why is the star catalog not included?**
Tycho-2 is licensed CC BY-NC (non-commercial), which does not fit this GPL project or its releases. Your phone or
PC downloads it from CDS and builds `stars.bin` in a few minutes. [Star Catalog](Star-Catalog).

**Will flashing Motus brick it?**
Flashing at `0x08000000` overwrites the factory image (probably the MKS bootloader), so SD-card updates of the stock
firmware stop working. You can read the factory flash out first with the ST-Link and write it back later. Never flash
with the board on the ST-Link's power alone: switch its 12/24 V supply on.

**Can I plug the link cable into my laptop to talk to the board?**
**No.** It carries 15 V on VBUS and is not USB. Use Motus's own mini-USB port, or the ESP32's own USB-C port (with
the link cable unplugged). [Hardware](Hardware#the-motus-to-esp32-link-cable-not-usb).

**Why does my WiFi password warning not go away?**
Iris still uses the default `oac12345`. Change it on Settings > Network, or tap **Ignore** on the banner to hide
it (on every phone; it comes back if the password is set again to a default).

**Which languages are there?**
Phone page: English, Turkish, French, German, Spanish. LCD: one or two of the same five, chosen when the firmware is
built (English and Turkish by default). Documentation: English. Adding one: [Adding a Language](Adding-a-Language).

**What licence is it under?**
GPL-3.0-or-later. Files from OpenAstroTracker-Firmware keep their MIT notice. Details are in the README and
[THIRD_PARTY_NOTICES.md](https://github.com/birkanozer/openastrocam/blob/dev/THIRD_PARTY_NOTICES.md).
