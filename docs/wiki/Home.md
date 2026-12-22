# OAC Wiki

> **Unofficial and highly opinionated personal project.** OAC (OpenAstroCam) is not affiliated with or
> endorsed by OpenAstroTech.

OAC is firmware and a phone page that run an **OpenAstroExplorer (OAE)** mount from an **MKS Robin E3** board, with an
**ESP32-S3 camera** on the telescope that links the board to your phone over WiFi. Point, GoTo, align, plate-solve,
guide and take stacked images from a phone, or from the board's own small screen, with no internet in the field.

![Phone page, Status](images/web-01-status-00.png) ![LCD, Status](images/lcd-02-status-00-tracking.png)

## Start here

1. [Hardware](Hardware): parts, wiring and the safety rules (the link cable carries 15 V and is **not USB**).
2. Install: the [Installer](Installer) (one command on Windows and native Linux; macOS not tested) or the
   [Manual Installation](Manual-Installation).
3. [Onboarding](Onboarding): first power-up to the first GoTo and the first photo, and the first-night checklist.

## Using it

- [Motus LCD Guide](Motus-LCD-Guide): every screen of the onboard LCD.
- [Iris and Phone Guide](Iris-and-Phone-Guide): WiFi, every page and box of the phone page, Stellarium.
- [Images and Sessions](Images-and-Sessions): the Images page and the SD card on OAC Iris (the camera module) by night: view, download, delete.
- [Compare Images](Compare-Images): the compare page on GitHub Pages: FITS and JPEG side by side, one zoom and stretch, blink, header table.
- [Camera and Imaging](Camera-and-Imaging): the Frame and Live views, Centre on target, optics presets, sessions,
  darks, plate solving, polar alignment, automatic guiding, autofocus.
- [Pointing Model](Pointing-Model): how GoTos are corrected for the mount's own errors, learned from your plate solves.
- [Star Catalog](Star-Catalog): the plate-solving catalog, the Tycho IDs and the object catalog on the SD card.
- [Field Reference](Field-Reference): every field and setting, its meaning, unit, range and default.
- [Updates](Updates): signed Iris updates from the phone, OAC Motus (the mount controller) updates, channels, releases.
- [Advanced Usage](Advanced-Usage): Iris's USB console with the link cable connected (read its power warning first).
- [Troubleshooting](Troubleshooting) and [FAQ](FAQ).
- [Glossary](Glossary): dark frame, backlash, plate solving, guiding, polar alignment, gain, FITS, LX200...

## Building and extending

- [Configuration](Configuration): every compile-time option of both boards.
- [Supported Boards](Supported-Boards) and [Porting a Board](Porting-a-Board).
- [Supply Sense](Supply-Sense): the optional plug that lets the board read its supply voltage.
- [Adding a Language](Adding-a-Language): the phone page and the LCD.
- [Contributing](Contributing): the rules, the gate, the project layout and how these pages and pictures are made.

The project's code, releases and README: [birkanozer/openastrocam](https://github.com/birkanozer/openastrocam).
