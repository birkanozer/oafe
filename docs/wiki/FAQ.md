# FAQ

**Is this the official OpenAstroTech firmware?**
No. OAFE is an unofficial, personal project, not affiliated with or endorsed by OpenAstroTech. It forks
OpenAstroTracker-Firmware v1.14.0 and runs their OpenAstroExplorer (OAE) mount. For the official firmware and support,
go to [OpenAstroTech](https://github.com/OpenAstroTech). (Earlier versions of this project were called "OAE Robin E3".)

**Do I need internet in the field?**
No. The bridge makes its own WiFi and serves the page; the sky maths runs on the phone. Internet (through a phone
hotspot the bridge joins) is only needed for updates, building the star catalog on the bridge, the phone-GPS hop and
the clock without a phone.

**Do I need to install an app?**
No. Safari, Chrome or Firefox on any phone. You can add the page to the home screen.

**Why plain `http://` and not `https://`?**
The bridge serves the page on your own WiFi with no certificate to install. The only cost: browsers give a plain-HTTP
page no GPS, so "Use phone location" hops through one small HTTPS page on GitHub Pages (or you type the site).

**Can I use it without a phone?**
Yes. The Ender-3 LCD and knob run the mount alone: clock and site, GoTo by coordinates, tracking, step moves, homing,
every setting ([Robin LCD Guide](Robin-LCD-Guide)). The camera features need the phone page.

**Can I use it without the camera, or without the LCD?**
Without the camera module there is no bridge, so no phone page: use the LCD, or the Robin's USB port with ASCOM or
Stellarium desktop. Without the LCD the phone does everything, but note that `USE_LCD_UI 0` also builds without the
settings table and the level sensor (they live in the LCD code; the installer turns the MPU-6050 off with the LCD).
<!-- check: whether a build with USE_LCD_UI 1 and no screen plugged in runs fine (software SPI only writes). -->

**Does it work with Stellarium?**
Yes: telescope type Meade LX200, the bridge's IP, port 4030 (over WiFi), or the Robin's USB port at 19200 baud.
[Bridge and Phone Guide](Bridge-and-Phone-Guide#stellarium).

**Which boards can I use?**
The MKS Robin E3 v1.1 and the ESP32-S3 WROOM CAM are fully supported; a few others are built but not tested on hardware.
[Supported Boards](Supported-Boards).

**Why is the star catalog not included?**
Tycho-2 is licensed CC BY-NC (non-commercial), which does not fit this GPL project or its releases. Your bridge or PC
downloads it from CDS and builds `stars.bin` in a few minutes. [Star Catalog](Star-Catalog).

**Will flashing the Robin brick it?**
Flashing at `0x08000000` overwrites the factory image (probably the MKS bootloader), so SD-card updates of the stock
firmware stop working. You can read the factory flash out first with the ST-Link and write it back later. Never flash
with the board on the ST-Link's power alone: switch its 12/24 V supply on.

**Can I plug the link cable into my laptop to talk to the board?**
**No.** It carries 15 V on VBUS and is not USB. Use the Robin's own mini-USB port, or the ESP32's own USB-C port (with
the link cable unplugged). [Hardware](Hardware#the-robin-to-esp32-link-cable-not-usb).

**Why does my WiFi password warning not go away?**
The bridge still uses the default `oae12345`. Change it on Settings > Network.

**Which languages are there?**
Phone page: English, Turkish, French, German, Spanish. LCD: one or two of the same five, chosen when the firmware is
built (English and Turkish by default). Documentation: English. Adding one: [Adding a Language](Adding-a-Language).

**What licence is it under?**
GPL-3.0-or-later. Files from OpenAstroTracker-Firmware keep their MIT notice. Details are in the README and
[THIRD_PARTY_NOTICES.md](https://github.com/birkanozer/oae-firmware/blob/dev/THIRD_PARTY_NOTICES.md).
