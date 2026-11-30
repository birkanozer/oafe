# OAE Robin E3

> **Unofficial.** A personal project, not affiliated with or supported by OpenAstroTech. The
> firmware in `firmware/` is a fork of
> [OpenAstroTracker-Firmware](https://github.com/OpenAstroTech/OpenAstroTracker-Firmware) v1.14.0
> (MIT, © OpenAstroTech contributors). For the official firmware and support, go there.

Firmware and a phone app that run an **OpenAstroExplorer (OAE)** mount from an **MKS Robin E3
v1.1** board (STM32F103RC, onboard TMC2209). An **ESP32-S3 CAM** on the telescope bridges the board
to the phone over WiFi: it runs its own access point (the default) and also joins the strongest saved phone
hotspot while nobody is on that access point. The app, a phone-first page with a bottom tab bar and STOP always in reach, works with no internet: GoTo from an offline catalog, planets computed on the
phone, manual jog, a guided startup (an MPU-6050 on the RA axis homes RA and sets the polar axis to the latitude; then
Easy start aligns on a bright star and checks on a second one), and
every motor and gear setting editable and saved on
the board. The camera on the bridge also plate-solves, helps with polar alignment and autoguides. When the bridge has internet (it joined a hotspot with mobile data) it can also list and track planes from
free ADS-B data (experimental).

Design and roadmap: [docs/architecture.md](docs/architecture.md). Wiring:
[docs/wiring.md](docs/wiring.md). First night under the sky: [docs/first-night.md](docs/first-night.md).

## Layout

| Folder | What |
|---|---|
| `firmware/` | OAT firmware fork, STM32 port (PlatformIO, Arduino/STM32duino) |
| `bridge/` | ESP32-S3 CAM WiFi bridge: phone hotspot or own access point (PlatformIO, Arduino) |
| `app/` | Phone web app (English / Turkish), served by the bridge over plain HTTP |
| `hardware/` | Printed parts: camera module with eyepiece rings, camera arm, focus motor mount |
| `backup/` | Factory flash image of the board (git-ignored) |

## Setup (Windows)

Everything installs inside this folder.

```powershell
uv venv .venv --python 3.13
uv pip install --python .venv\Scripts\python.exe platformio
```

PlatformIO keeps its toolchains in `.pio-core/` (set in `firmware/platformio.ini`). `.tools/` holds
the portable MinGW GCC used by the native tests.

## Build and flash

```powershell
cd firmware
..\.venv\Scripts\pio.exe run -e robin_e3            # build
..\.venv\Scripts\pio.exe run -e robin_e3 -t upload  # flash over ST-Link (board on 12/24 V)
..\.venv\Scripts\pio.exe test -e native             # host unit tests
```

Full gate (firmware and bridge native tests, `robin_e3` and `esp32s3cam` builds), from the repo root:
`bash tools/gate.sh`.

## Bridge: first run, Stellarium, updates

The ESP32 bridge serves the app over plain HTTP: no HTTPS, no certificates, nothing to install on the phone.
Own WiFi is **On** by default, so a fresh bridge starts its own access point.

1. Power the bridge and join the WiFi **`OAE-Bridge`**, password **`oae12345`** (the fixed default, the same on
   every unit).
2. Open **`http://192.168.4.1`** (or `http://oae.local`) in Safari, Chrome or Firefox. The app shows a banner
   "WiFi password is the default" until you change it.
3. **Change the WiFi password** on the Network page (anyone on the WiFi can drive the mount). The access point
   restarts with the new password a moment later, so your phone drops off and must rejoin with it. To use a
   phone's hotspot as well, add its name and password on the same page: up to 5 hotspots are saved (kept across
   reboots). With Own WiFi **On** (the default) the access point always stays up, and while no phone is on it and
   no hotspot is joined the bridge looks for the saved hotspots about 10 s after the access point empties and then
   once a minute, and joins the strongest one it sees (-80 dBm or stronger; the list order only breaks ties). It never
   searches or joins while a phone is on its own access point (joining moves the access point to the hotspot's
   channel, which would drop that phone: so after adding a hotspot from a phone on `OAE-Bridge`, switch that phone
   off `OAE-Bridge` or forget it, and the bridge joins about 10 s later), never while the mount is moving, and never roams once joined; a hotspot
   that fails to join 3 times in a row is skipped for 10 minutes. The Network page shows the hotspot link (name,
   signal, address) or whether the bridge is searching. **Auto** tries the hotspot first and starts the access point
   after about 20 s without it (then as On); **Off** is hotspot only, tried in list order, every 10 s while nothing
   is joined, so move the one you use most to the top. Own WiFi is set on the LCD under Settings > Network.

- **Several clients at once.** The web app and Stellarium share the mount: the bridge sends one command at a time
  to the board, STOP always goes first, and a GoTo target (`:Sr`, `:Sd`, then `:MS`) is held for its sender for 2 s.
  Up to 2 browser pages and 2 Stellarium connections.
- **Stellarium** (Mobile or desktop): telescope type Meade LX200, host the bridge's IP, port **4030**.
- **Location.** A plain-HTTP page gets no GPS from the browser. Settings > Setup > Use phone location opens one
  GitHub Pages page (`pages/loc.html`) when the phone has internet; it asks for GPS and hands the position back.
  `.github/workflows/pages.yml` publishes `pages/` on every push to `main` (or run it by hand). Once, the repo owner
  sets Settings > Pages > Source: GitHub Actions, and allows `main` under Settings > Environments > github-pages
  (only the default branch, `dev`, may deploy there at first).
  Otherwise type the site (the board remembers the last one). See `docs/architecture.md` §6.
- **Clock.** On connect the app sets the board's date, time and UTC offset from the phone when the board has none, and
  silently when it is more than 2 s off while idle and not synced; otherwise it offers the update (it clears a Sync).
  With no phone, a bridge joined to a hotspot with internet takes UTC from SNTP and sets the board's date and time
  once per boot, only when nobody has set them since the board booted, never under a Sync and not while the mount tracks; it keeps the board's stored UTC offset (a
  fresh board shows UTC on the LCD until a phone connects while the mount is idle and not synced: the page then sends its zone). See `docs/architecture.md` §6 "Time sources".
- **Easy start** (Main menu > Easy start), after the clock and the site are set:
  1. If the level sensor is fitted and the mount is not homed and levelled, it offers **Home + level** first (or Skip).
  2. It shows the 3 best alignment stars (or the Moon or a bright planet) now: well up, away from the Sun and the
     Moon, bright, a short slew, with Alt/Az and a hint such as "low in the SE". Tap one: the mount slews there.
  3. Centre it on the cross in the live view with the pad (or in the eyepiece), then **SYNC**. With plate solving in
     the bridge, **Solve & Sync** does that by itself.
  4. It offers a second star more than 60° away: GoTo, centre, and before its SYNC the page shows how far you had to
     move it (arc-minutes): that is how good the alignment is. **Finish** skips it.
- **Home-screen icon.** The app is a bookmark with an icon, not an installed app (plain HTTP cannot be installed).
  iPhone: open it in Safari, Share, Add to Home Screen. Android: in Chrome, ⋮, Add to home screen. The page is a night
  theme (black and dim red) so it does not spoil dark adaptation. Icons: `bridge/tools/make_icon.py` writes
  `app/icon-180.png`.
- **Updates from the phone, no PC.** The phone page is built into the bridge firmware, so one image updates
  everything, and the bridge takes only images signed with the project's release key (anyone on its WiFi could flash
  it otherwise). Settings > Update shows this bridge's version and the latest GitHub release:
  - *Online:* join the bridge to a phone hotspot with mobile data (Network page), tap **Check for update**, then
    **Install vX.Y.Z**. The bridge downloads the release itself, checks the signature and restarts.
  - *Offline:* download `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the release page onto the phone,
    pick both in the Update form (or `http://oae.local/update`, a bare uploader that works even if the page is broken)
    and upload.
  Either way an unsigned or wrongly signed file is refused and the old version keeps running. A file not newer than
  the bridge (going back to an older release, or reinstalling the same one) is installed only after you confirm the
  versions the page shows. The update is refused
  while the mount moves (GoTo, home, level run, manual slew), autofocus or an imaging session runs, and the restart
  waits until it stands still. Releases v0.12.0 and older are not signed and cannot be installed this way; a board
  still on v0.12.0 takes the first signed release from the Update form as before (only the `.bin`). A locally built
  `firmware.bin` is unsigned: flash it over USB.
- **Releases (maintainer).** The release key lives outside the repo in `~/.oae-keys/bridge-release-ed25519.pem`
  (back it up offline; losing it means every bridge needs a USB flash with a new public key). For each release:
  set `OAE_BRIDGE_VERSION` in `bridge/src/core/Version.hpp` to the tag (without `v`), build,
  `cp bridge/.pio/build/esp32s3cam/firmware.bin bridge-firmware.bin`, then
  `.venv/Scripts/python.exe tools/sign_release.py sign bridge-firmware.bin` (writes `bridge-firmware.bin.sig`,
  `<version>:<hex>`, after checking the key matches `kReleasePubKey` in `bridge/include/BridgeConfig.hpp` and the
  image's version matches `Version.hpp`), `... verify bridge-firmware.bin`, and attach both files (with
  `robin-firmware.bin`) to the GitHub release. Do not rebuild after signing.
- **microSD card.** The app's SD section shows the card's size and free space and formats it (FAT32, after a confirm
  step; this may take a while on a big card). A new card over 32 GB comes as exFAT, which the bridge cannot read until
  it is formatted. The bridge never formats a card by itself. Not yet tried with a card on the bench board.
- **Build and flash** (once over USB, the board's own USB-C port with the Robin link cable unplugged; first read the
  safety note below):

  ```powershell
  cd bridge
  ..\.venv\Scripts\pio.exe run -e esp32s3cam -t upload   # build and flash
  ..\.venv\Scripts\pio.exe test -e native                # host unit tests (.tools\mingw64\bin on PATH)
  ```

  Pins, ports, the default WiFi name and password and other tunables are constants in
  `bridge/include/BridgeConfig.hpp` (rebuild and flash to change). Wiring: `docs/wiring.md` "ESP32-S3 CAM bridge"
  (the ESP32 end of the Robin link is GPIO41 RX, GPIO42 TX).

### Planes (experimental)

Point page > Planes > Show planes. The bridge needs internet: save a phone hotspot that has mobile data (Settings >
Network); the bridge joins it while nobody is on its own WiFi, and the phone can stay on `OAE-Bridge`. The list (from
adsb.lol, every 2 s) shows each plane's altitude and azimuth from your site, distance and height, highest first. Set
the site from the phone's GPS once (Settings > Setup): the look angles use that full-precision fix and its altitude.

Track (after a confirm) makes the bridge send the mount a new GoTo every second, aimed 1.5 s ahead of the plane. **The
mount slews fast: keep a hand on STOP.** It stops on its own after 3 minutes, when the data is over 5 s old, the plane is
below the minimum altitude + 2 deg, faster than 2 deg/s in RA or Dec, or within 1 h of the RA limit where the mount
would flip (north: around 1 h east of the meridian), on any STOP (app, Stellarium, LCD) and when you leave the page. It
keeps going if the phone locks.

### Camera: imaging sessions

Camera page > Imaging session: exposure (0.01-50 s), frame count, gain (x1-x16), a target name and Dark, then Start. The
bridge takes long RAW exposures with the OV5640 (full driver frame, 8-bit RAW, Bayer BGGR), saves each to the SD card
as FITS and stacks them when the last one is in; the page shows progress and then the stretched stack in colour (full size, scaled to the screen). Live
view, captures and autofocus wait while it runs; Stop keeps (and stacks) the frames so far. On the card:

```
OAE/RAW/<id>/<id>_0001.fits ...   RAW frames (16-bit FITS, BAYERPAT BGGR), Siril / DeepSkyStacker ready
OAE/RAW/<id>/session.txt          settings, sensor registers, per-frame light level and stats, alignment, noise check
OAE/STACK/<id>_stack.fits         the mean (32-bit float, 0..1), still Bayer: debayer BGGR in Siril
OAE/STACK/<id>_stack.jpg          the stack in colour, full 2556x1920 (bilinear demosaic, stretched)
OAE/DARK/<exp>s_g<gain>_dark.fits master dark (32-bit float), the stack of a Dark session
```

The Session panel links every file of the last session (stack JPEG and FITS, session.txt, each RAW frame) for download
to the phone at full size.

Darks: tick Dark, put the cap on and run a session with the exposure and gain of your lights (10+ frames). Its stack
becomes the master dark for that exposure and gain (a newer one replaces it); every later light session with the same
exposure and gain subtracts it before stacking (hot pixels and the ~67 ADU black level go), session.txt and the stack
FITS (`HISTORY`) say so. No matching master dark: the stack is made as before.

`<id>` is `YYYYMMDD-HHMMSS_<target>_<exp>s_x<count>` (phone UTC time), or `S0001_<target>_...` without a time. The
first frame comes 60 s after Start (the sensor settles); then each frame takes one exposure (from about 10 s up)
or 2 x the exposure plus ~5 s to write (9.8 MB at about 2 MB/s) for short ones. Limits of this board: 2556x1920 of the
sensor's 2592x1944 and 8 of its 10 bits (`docs/architecture.md` "Photo rule").

### Camera: plate solving and polar alignment

The bridge finds where the telescope really points by matching a short RAW exposure against a star catalog on the SD
card, near the mount's position (5 deg around it by default). Make the catalog once on a PC and copy it with a card
reader (about 16 MB, 2.0 million stars, Tycho-2 to VT 12; about 170 MB download):

```
.venv/Scripts/python.exe bridge/tools/make_catalog.py --cache <download folder> --out <folder>/stars.bin
```

Copy `stars.bin` to the card as `OAE/CATALOG/stars.bin`. Source: the Tycho-2 Catalogue (Høg et al. 2000, A&A 355,
L27), CDS catalogue I/259, read from the CfA VizieR mirror `https://vizier.cfa.harvard.edu/ftp/cats/I/259/` (the CDS
primary `https://cdsarc.cds.unistra.fr/ftp/I/259/` is tried too; it did not resolve on 2026-11-30). Licence
CC-BY-NC-3.0 IGO (non-commercial use with credit); the data is never committed here. Acknowledgement: this uses the
VizieR catalogue access tool, CDS, Strasbourg, France.

Camera page > Plate solve: exposure and gain, then **Solve** (about 3 x the exposure, then the search: a few seconds
once a first solve has stored the image scale, longer the first time). The result shows RA/Dec (of date), the offset
from the mount, rotation, scale and the fit error. **Sync** tells the Robin it points there; **Solve + GoTo again**
reads the Robin's target, solves, syncs and goes to the target again. A solve needs about 8 or more stars in the frame:
Tycho-2 has only 14-17 stars down to VT 12 in the ~1 deg field near the galactic poles, so pick a field with brighter
stars (or the Milky Way) and a longer exposure if it says "too few stars".

**Polar alignment** (same page): point roughly at the pole region (any field with stars works), set the RA turn
(default 60 deg) and Start: the bridge solves, turns RA, solves again and shows "Raise/Lower ALT by x'" and "Turn AZ
left/right by y'" (as seen from behind the mount, facing the pole). If the turn would pass the RA limit the bridge turns
the other way, or says so (then GoTo nearer home first). Turn the knobs (or **Correct ALT**, which moves the ALT motor
by the error, once per result), then **Solve again**; repeat until both are a few arcmin. Do not move DEC in between. The site
(latitude, longitude) and the phone's time are needed. Refraction is not counted (about 1' at 40 deg).

### Camera: autoguiding

Camera page > Guide. Point near the target with tracking on, set the exposure (default 2 s) and **Calibrate**: the bridge
sends guide pulses (`:Mg`) in RA and DEC and measures how the star field moves (about 6 pulses, a minute), giving the
camera angle, the px/s of each axis, a DEC backlash and the scale. **Start** then corrects what drifts, from short guide
exposures or from the frames of a running imaging session (one correction per frame); the panel graphs the error and the
RMS. Calibrate near the declination you will image (the RA rate changes with cos dec) and again after turning the
camera. **Any STOP, GoTo, park, home, jog or tracking off ends guiding**, from the app, Stellarium or the LCD.

## Onboard screen

The stock Ender 3 LCD (128×64, knob with click, buzzer) runs the mount with no phone. It plugs
into the board's "Ender-3 EXP1" header; pins in [docs/wiring.md](docs/wiring.md).

- **Turn** moves the cursor, or changes the field in an editor. **Click** selects. **Hold** goes
  back. In an editor, hold goes to the previous field (on the first field it cancels).
- **Any click or hold stops motion.** While the mount slews, jogs, parks or homes, a click or hold
  on any screen issues STOP, which halts every motor including tracking. The footer shows
  `click: STOP`. Turning the knob does nothing during motion, except on the Adjust screen.
- **Point:** RA, then Dec, then a confirm screen; turn to pick GO or SYNC, click to run it.
- **Adjust:** turn to move the selected axis (RA, DEC, and AZ, ALT or Focus when fitted) by one step
  size per detent; click picks the next axis, and after the last axis comes an **Options** stop; hold
  goes back to the main menu. A click while a move runs stops it and stays on Adjust. The screen
  shows the axis position and what a step is in degrees. Click on the Options stop opens the options:
  **Axis** (starts on the axis you last moved; click picks another), **Step size** for that axis (RA
  and DEC 10 to 50 000 steps, AZ and ALT 100 to 300 000, Focus 1 to 10 000), Sync on target,
  **Set <axis> home** (that axis only), **Set home all** (every axis; AZ and ALT are kept across power
  cycles, the Robin's own Focus until the next boot; the bridge's focus keeps its zero, set only by Set Focus home
  and kept across power cycles, since its 0 is the inner end of travel) and Go home. Hold or Back on the options, and either home
  confirm, return to Adjust on the chosen axis. Use it to line the mount up with the OAE markers, then
  set home (only while idle; it works before date and time are set). Sync on target uses the last
  Point coordinates.
- **Point and Track here stay locked** until both date and time are set since boot. The status
  screen names what is missing; click the warning to go straight to Date, then Time.
- **GoTo refuses** targets below the minimum altitude or within 15° of the Sun. The refused screen
  returns to the editor with the values kept. LX200 GoTos (Stellarium, the phone) get the same checks, plus
  date and time set: set the clock and site before the first GoTo.
- **Setup** (under Settings) shows a read-only **Polar alt**, the latitude without its sign, for setting the
  mount's polar axis elevation.
- **Settings > Motors** (also on the phone under Settings > Mount) sets, per motor, the run current, hold %, Stealth or
  Spread, invert, speed and acceleration, plus the RA and DEC steps per degree. Changes apply at once and are stored; the
  rows are locked while the mount tracks or moves. Currents can only go down from the configured (rated) values.
- **Settings** has language (EN/TR), minimum altitude, beep, and supply (Auto, 12, 15, 20 or 24 V,
  default Auto with the supply sense, else 24 V; 15 V suits USB-PD power banks). Supply sets the TMC2209 starting values and caps slew
  speed at 70 % on 12 V and 87.5 % on 15 V (full speed from 20 V). Language, minimum altitude, beep,
  supply and Own WiFi are kept across power cycles; date and time are not (no clock battery), they come
  from the phone or the LCD.
- **Supply Auto** picks 12, 15, 20 or 24 V by itself from the supply-sense plug on J8: see
  [Supply Auto: setup and calibration](#supply-auto-setup-and-calibration) below.
- **Settings > Drivers** checks the RA, DEC, AZ and ALT TMC2209s: click, and each axis makes a short
  out-and-back move while the board reads its driver; the page then names No UART, a reset, overtemperature, or an
  open or shorted coil (a crossed coil pair is not detected, see [wiring](docs/wiring.md)). Any click stops it.
- **Settings > Network** shows what the ESP32 bridge reports: mode (Hotspot, Own WiFi, Connecting,
  Off, or No bridge when it has been silent for 5 s), WiFi name, IP address, clients and, in Hotspot
  mode, the signal. Click to change **Own WiFi**: On (the default: always its own access point), Auto (own
  access point when no phone hotspot shows up within about 20 s) or Off (phone hotspot only).

## Supply Auto: setup and calibration

The Robin E3 cannot measure its input voltage on its own (its only dividers feed the 5 V regulator), so
a two-resistor plug on the unused bed-thermistor socket **J8 (TB, PA1)** lets the firmware read it
(`SUPPLY_SENSE 1`, on in the example config). With a USB-PD trigger such as the ZY12PDN, which gives
15 V from a power bank and 20 V from a wall adapter on the same setting, the firmware then follows the
source by itself.

**1. Make the plug** (power off while fitting it; pinout and on-board circuit in `docs/wiring.md`):

| Part | From | To |
|---|---|---|
| R_top 100 kΩ, 1 % | supply + (after the 3 A fuse) | J8 pin 1 |
| R_bot 10 kΩ, 1 % | J8 pin 1 | J8 pin 2 (GND) |

A plug in backwards or a missing, open or shorted divider never reads as a valid voltage.

**2. Turn Auto on:** Settings > Supply, click until the row shows `Auto`. A blank board starts in Auto;
a board upgraded from v0.5.0 or older keeps its manual voltage until Auto is picked once.

**3. Check it:**

- The row shows the applied voltage and the measurement: `Auto 15 15.1` (TR `Oto 15 15.1`), or
  `Auto 15 --` with no valid reading (no plug), which keeps the last voltage.
- Power bank: about 15. Wall adapter: about 20.
- It applies a value once the reading stays 2 s inside that value's window, and only while the mount is
  not moving (tracking is fine; it never switches in the same moment a GoTo, Home or Park starts):

  | Applies | Reading window |
  |---|---|
  | 12 V | 10.5 – 14.2 V |
  | 15 V | 14.2 – 16.5 V |
  | 20 V | 18.5 – 21.5 V |
  | 24 V | 22.5 – 25.5 V |

  Readings between the windows change nothing. Leaving 12 V for 15 V needs 14.5 V (0.3 V hysteresis),
  so a 12 V lead-acid or LiFePO4 battery on charge (13.2 – 14.4 V) stays on 12 V.
- A click leaves Auto for the applied voltage (nothing changes), then steps through the other values
  and back to Auto. Manual values ignore the sense input and show the measurement in brackets,
  e.g. `15 V (15.1)`.

**4. Calibrate once.** The divider is sensitive (1 % on a resistor is about 0.4 V) and the firmware
assumes the board's 3.3 V rail exactly, so an uncalibrated reading can be off by about a volt; 12 and
15 V are the pair most likely to be confused.

1. Run with `SUPPLY_SENSE_CAL 1.0` (the default, `Configuration_adv.hpp`; override it in the local config).
2. Measure the supply with a meter, ideally at about 20 V (the wall adapter), and note the voltage the
   Supply row shows at the same time.
3. Set `SUPPLY_SENSE_CAL` = meter ÷ shown (for example 20.1 ÷ 19.7 = 1.02). To refine a value later:
   new = old × meter ÷ shown.
4. Rebuild and flash, then check the shown value against the meter on both the power bank and the
   adapter.

If the shown value is still far off after calibrating, check the board's R20 pull-up (4.7 kΩ; its
tolerance enters the reading) and the resistor values in the plug.

## Robin to ESP32 cable: not USB

The Robin and the ESP32-S3 CAM module are linked by an ordinary USB-C cable, but it carries the board's
serial port and **15 V on VBUS** (the camera module makes its own 5.1 V from it), **not USB** (pins in
[docs/wiring.md](docs/wiring.md)).

- **Never plug it into a computer, phone, charger or power bank.** 15 V on a USB port's VBUS can destroy
  that device, and it puts USB signals on the board's serial pins.
- **Never plug the cable into the ESP32 board's own USB-C port**, and unplug the link cable before
  connecting that port to a computer to flash it: 15 V on the ESP32's USB-C port would destroy the board (and
  the computer behind it).
- **Label both ends "15 V – NOT USB"**, on the Robin side and on the module.
- A safer alternative is a **non-USB connector** for this link, for example a GX12 4-pin (aviation)
  connector or a JST-SM, which nothing else can be plugged into by mistake. Then the label is a second line
  of defence, not the only one.
- The 220 Ω resistors on the data lines are unchanged; they limit the damage on the data lines from a
  mistaken plug, they do not make 15 V on VBUS safe.
- **Power the Robin off** before connecting or disconnecting the cable.

## Motor noise (TMC2209)

RA, DEC, AZ and ALT run stealthChop at idle, tracking and guiding, and spreadCycle only when moving fast. If a motor still hisses,
set these as `#define`s in your local config: `TMC_PWM_FREQ` 3 (58 kHz) or 1 (35 kHz), `RA_HOLD_PERCENT` / `DEC_HOLD_PERCENT`
lower (30) if the hiss is at standstill, `TMC_TOFF` 4 or 5, or `TMC_TPWMTHRS` raised (3000) to stay in stealthChop for faster
moves. More hold means more torque and heat, less hold means quieter but a softer stop.

## License

MIT, see [firmware/LICENSE](firmware/LICENSE). OAE mechanical design is CC BY-NC by
OpenAstroTech; nothing of it is redistributed here.
