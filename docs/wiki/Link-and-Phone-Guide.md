# Link and Phone Guide

OAFE Link, the firmware of the ESP32-S3 camera module on the telescope, serves the phone page over WiFi. There is nothing to install: open a web page in
Safari, Chrome or Firefox. The page is phone-first: a tab bar at the bottom reaches every page, the mount bar (**STOP** while
anything moves) is docked above it on all of them, and the night theme (black and dim red) keeps your dark adaptation. Every field has a small
**?** button that explains it; this page collects those explanations with pictures, and
[Field Reference](Field-Reference) lists every field in one table.

Camera features (live view, sessions, guiding, plate solving, polar alignment, autofocus, optics presets) have their
own page: [Camera and Imaging](Camera-and-Imaging).

## Contents

- [Connect](#connect)
- [Page layout](#page-layout)
- [Status](#status)
- [Align](#align)
  - [Home](#home)
  - [Easy start](#easy-start)
- [Point](#point)
- [Adjust](#adjust)
- [Camera](#camera)
- [Settings > Setup](#settings--setup)
- [Settings > Mount](#settings--mount)
- [Settings > Optics](#settings--optics)
- [Settings > Network](#settings--network)
- [Settings > SD card](#settings--sd-card)
- [Settings > Update](#settings--update)
- [Stellarium](#stellarium)
- [Several clients at once](#several-clients-at-once)
- [Home-screen icon](#home-screen-icon)
- [Planes (disabled for now)](#planes-disabled-for-now)

## Connect

1. Power the Drive and the Link (the link cable powers the camera module).
2. Join the WiFi **`OAFE-Link`**, password **`oafe12345`** (the fixed default, the same on every unit).
3. Open **`http://oafe.local`** or **`http://192.168.4.1`**. Plain `http://`: the Link has no HTTPS and needs no
   certificate.
4. Until you change the WiFi password the page shows a banner:

   ![Default password banner](images/web-banner-password.png)

   Change it on Settings > Network (anyone on the WiFi can drive the mount). The access point restarts with the new
   password; rejoin with it. **Ignore** on the banner hides it on every phone (the choice is kept on the Link); it
   comes back if the password is set again to a default. Settings > Network keeps a note while the default is in use.

### WiFi modes

**Own WiFi** is set on the LCD (Settings > Network) or on the phone (Settings > Network > Own WiFi):

| Own WiFi | Behaviour |
| --- | --- |
| **On** (default) | The Link's own access point is always up. While no phone is on it and no hotspot is joined, it looks for your saved hotspots about 10 s after the access point empties, then once a minute, and joins the strongest it sees (-80 dBm or stronger; the list order only breaks ties). |
| **Auto** | Hotspot first: tries the saved hotspots for about 20 s at start, and starts its own access point only if none links. It keeps looking (once a minute, even with a phone on the access point) and when a hotspot has stayed linked for about 20 s, with the mount at rest and no imaging session, download or update running, the access point goes down, so the Link is on the hotspot only. Lose the hotspot and the access point is back after about 20 s. |
| **Off** | Hotspot only, tried in list order every 10 s while nothing is joined: put the one you use most at the top. |

With **On** the Link **never searches or joins while a phone is on its own access point** (joining moves the access
point to the hotspot's channel and would drop that phone). With **Auto** it does, because a join replaces the access
point: the phone drops `OAFE-Link` and rejoins through the hotspot (a scan briefly interrupts a phone on the access
point, so it runs at most once a minute). In every mode it never searches or joins while the mount moves, and never
roams once joined. A hotspot that fails 3 times in a row is skipped for 10 minutes. With **On**, after adding a hotspot
from a phone on `OAFE-Link`, switch that phone off `OAFE-Link` (or forget it) and the Link joins about 10 s later.

A joined hotspot with mobile data gives the Link internet: for updates, the star catalog build and the clock. With
**On** your phone can stay on `OAFE-Link` meanwhile; with **Auto** the access point is down while a hotspot is
joined, so put the phone on the same hotspot. With Auto linked, open the page at `http://oafe.local` or at the IP
on the LCD Network page (not `192.168.4.1`); an IP address is a different origin from `oafe.local`, so the page
starts with empty stored settings there.

## Page layout

| Element | What it does |
| --- | --- |
| Page title | The page you are on. |
| Dot | Link to the Link: filled when connected, an empty ring while it reconnects. |
| Language menu (top right) | English, Türkçe, Français, Deutsch, Español. The first visit follows the phone's language. A language is fetched from the Link when you pick it (tried three times); if it does not arrive the page stays as it was and a banner says so. |
| Banners | Default password (with **Ignore**), board clock off ("Board clock off by 11 s" with **Update**), a newer release or a Drive older than the Link or the latest release ("Drive firmware update available"; both with **Update all**, until both match), a missing star catalog, a language that did not load (with **Try again**), "Settings not saved yet: written once the mount stops." (a settings change the Drive keeps until the mount is quiet). |
| Mount bar (docked) | The only mount button, on every page (above the iOS keyboard too). It shows the mount's state and the one action it offers, in one line: `MOVING · STOP` while anything moves (a GoTo, a jog or step move, a polar turn, the Link focuser's Go to or step; `HOMING` and `PARKING` the same), `TRACKING · Stop tracking` (asks first, so a stray tap does not end a night's tracking; while the box is open the bar reads `TRACKING · STOP` and a tap on it is a STOP, which ends tracking (nothing else moves): a quick double tap on the bar is therefore a STOP, kept on purpose so the bar always stops the mount), `IDLE · Start tracking` (tracking from where it points; needs the clock), `PARKED · Unpark`. Red is a stop, dark is a start. **STOP** stops the mount, a GoTo, hand moves, the Link's focuser and guiding (and a polar turn) at once. Tracking: a STOP while the mount only tracks, or while only the Link focuser moves, ends tracking; a STOP during a move that started while tracking ramps the axes down and then tracking comes back after a short catch-up (the Drive's own rule; the LCD's STOP leaves tracking off). Check the bar after such a STOP and tap Stop tracking if you want it off. It shows plain STOP with a fault, with no fresh reply from the mount (`NO REPLY · STOP`) and with the link down (`NOT CONNECTED · STOP`): then it is queued and goes out first when the link is back, use the LCD knob meanwhile. Start tracking and Unpark appear only 2.5 s after the last motion or tap (a quick second tap after STOP never starts anything), and a tap on them first reads the mount's state again: if it moves meanwhile, the tap is a STOP. Camera jobs (session, dark frames, guiding, solve, autofocus) never change it; each has its own **Cancel** on its card. |
| Tab bar | Status, Align, Point, Adjust, Camera, Settings. **Files** has no tab: open it from Camera (All sessions and files on the card, under the session) or Settings > SD card. While a confirm box is open the tab bar is greyed out and does nothing (answer the box first); the mount bar still works and is then a plain STOP (it also closes the box). |
| **?** buttons | Open a short explanation at the bottom of the screen. Next to a button the **?** sits in the button's right end. |

![Help sheet](images/web-help-sheet.png)

### Clock

On connect the page sets the board's date, time and UTC offset from the phone when the board has none, and silently
when it is more than 2 s off while idle and not synced; otherwise it offers the update (a banner, because it clears a
Sync). With no phone, a Link joined to a hotspot with internet takes UTC from the internet (SNTP) once per boot when
nobody has set the clock, never under a Sync and not while tracking.

## Status

![Status](images/web-status.png)

| Field | What it is |
| --- | --- |
| State (big line) | What the mount is doing: Idle, Tracking, Slewing (a GoTo), Moving (by hand), Parking, Homing, Parked, Fault (with the axis). |
| **Optics** | The eyepiece and Barlow preset in the light path now, with its pixel scale. Plate solving, guiding and the FITS headers use it; switching asks first (below). |
| Local time, UTC, LST | Local time at the site, universal time, local sidereal time (the RA on the meridian). |
| RA, Dec | Where the mount points, of date (JNow). |
| HA | Hour angle: time since the point crossed the meridian (negative: not yet). |
| Alt, Az | Altitude above the horizon and compass direction (0 north, 90 east). |
| Site | Latitude and longitude stored in the mount (east positive). |
| Synced / Target line | Synced: the position was corrected with SYNC. Target: where the last GoTo heads. |

Switching the optics preset asks first, because plate solving and guiding use its pixel scale:

![Switch optics](images/web-ask-optics.png)

## Align

![Align](images/web-align.png)

Align is the automatic side of setting up (Adjust is the manual one): five cards, collapsed, one open at a time (opening
one closes the other). Tap a card's title to open it.

| Card | What it holds |
| --- | --- |
| **Home** | Set home at the OAE marks, then refine it by solving (below). |
| **Easy start** | The guided star alignment (below). Its live view runs only while this card is open. |
| **Solve & sync** | Plate solve, **Sync**, **Set home from solve**, **Solve + GoTo again**: [Camera and Imaging](Camera-and-Imaging#plate-solving). |
| **Polar alignment** | **Start**, **Automatic**, **Solve again**, **Correct ALT**, **Correct AZ**: [Camera and Imaging](Camera-and-Imaging#polar-alignment-by-solving). |
| **Advanced** | The solve's **Exposure**, **Gain** and **Search radius**, the polar run's **RA turn**, and **Use measured** after a solve whose scale differs from the optics. |

The solves and the polar runs take their own exposures; opening their cards stops Easy start's live view.

### Home

![Home](images/web-align-home.png)

| Field | What it is |
| --- | --- |
| **Set RA/DEC home**, **Set AZ/ALT home**, **Set home all** | The position now becomes home (each asks first). At the OAE marks (counterweight straight down, the telescope along the polar axis, ALT at the polar altitude), with tracking off. Set AZ/ALT home needs the AZ or ALT motor. |
| **Refine by solving** | Opens Solve & sync. After fine polar alignment: Go home (Adjust), start tracking, turn DEC 15-30° off home with **N** on the pad, **Solve**, then **Set home from solve**. The RA limits and the meridian flip then count from the true home. |

### Easy start

The guided alignment, after the clock and the site are set and home is set at the OAE marks (the Home card,
[Onboarding](Onboarding)).

| Pick a star | Centre it |
| --- | --- |
| ![Pick](images/web-start-pick.png) | ![Centre](images/web-start-centre.png) |

1. **Pick a first star**: the 3 best now (or the Moon or a bright planet): well up, away from the Sun and the Moon,
   bright, a short slew. Each shows magnitude, Alt, Az and a hint ("low in the SE"). While the sky is still bright it
   offers only the Moon, planets and the brightest stars. Tap one: the mount slews there.
2. **Centre it**: put it on the cross in the live view with the **N / S / E / W pad** (hold to move; **Speed**: Guide,
   Center, Find, Max) or centre it in the eyepiece, then **SYNC**. The line under the picture shows how far it is from
   the GoTo position. **Solve & Sync** does the centring by plate solving (needs the star catalog). **Pick another**
   if you cannot see it.
3. **Second star**: more than 60° away. GoTo, centre, and before its SYNC the page shows how far you had to move it
   (arc-minutes): that is how good the alignment is. **Finish** skips it.
4. **Done**: **Point** to go on, **Start over** to repeat.

## Point

| Coordinates and catalog | Target card |
| --- | --- |
| ![Point](images/web-point.png) | ![Target card](images/web-point-confirm.png) |

| Field | What it is |
| --- | --- |
| **RA**, **Dec** | Type a position, of date (JNow) as on the LCD (`12:34:56`, `+45:30:00`); a decimal comma works too (`12,5`). |
| **Check target** | Checks it (altitude, Sun distance, minimum altitude) and opens the target card. Nothing moves yet. |
| **Catalog** search | Stars, planets, the Moon and deep-sky objects by name or number (M31, Vega, Jupiter). Catalog positions are converted to JNow for you. |
| **Above the horizon only** | Hides objects below the horizon now. |
| List | Each object with its type, magnitude and altitude. Tap one for its card. |
| Target card | RA, Dec, Alt, Az, **Sun distance**, a warning line (no site, too close to the Sun, below the minimum altitude), then **GO** (GoTo, then track), **SYNC** (the mount points there now: corrects its position, no move) and **Cancel**. It stays above STOP while the list scrolls; with the phone sideways it sits beside the list. Never point a telescope at the Sun. |

The mount refuses targets below the minimum altitude or within 15° of the Sun, and any GoTo before the date and time
are set.

## Adjust

Adjust is the manual side (Align is the automatic one): move each axis by hand.

| Axis | Focus tab | Options |
| --- | --- | --- |
| ![Adjust](images/web-adjust.png) | ![Focus](images/web-adjust-focus.png) | ![Options](images/web-adjust-options.png) |

| Field | What it is |
| --- | --- |
| **Axis** tabs | RA, DEC (main axes), AZ, ALT (polar alignment adjusters), Focus. Only fitted axes show. |
| **Step size** | The LCD's step list for that axis, with what a step is in angle (`1000 (1.1°)`). |
| **−** / **+** | Move the axis by the chosen step. |
| **Hold to move** pad | N / S / E / W: moves while held, stops on release. **Speed**: Guide (slowest), Center, Find, Max. |
| Focus: **Position** | Focuser position / its maximum, in half steps from its zero. |
| Focus: **In (hold)** / **Out (hold)** | Run the focuser while held. |
| Focus: **Target position**, **Go to** | Run to a position. **Set zero**: call the position now zero (asks first). |
| **Autofocus**: Start, Cancel | Sweeps the range while the camera measures a star's sharpness, then goes to the best position. Set the camera to manual exposure and gain first (Camera > Advanced); point at a bright star near the centre. The curve shows sharpness per position, the dashed line the best. |
| Focus **Advanced**: **Backlash (half steps)** | Gearbox slack taken up first on each reversal, uncounted. 0 = off, up to 2000. |
| Focus **Advanced**: **Range**, **Step** | The autofocus sweep: default 2000 steps in 200-step steps, 5 to 41 positions. |
| **Sync on target** | The mount points exactly at the last target (SYNC). |
| **Go home** | Every axis back home (the marks). Set home is on Align > Home. |

## Camera

![Camera](images/web-camera.png)

The Camera page, kept short: the live view and **Capture to SD**, then the imaging **session** with **Guide during the
session** (and the opt-in polar correction from the guide drift) under it. **Advanced** (collapsed) holds the live view
controls, the optics in use, the guide calibration and the guide tuning. Plate solving and polar alignment moved to
[Align](#align). Every box: [Camera and Imaging](Camera-and-Imaging).

## Settings > Setup

![Setup](images/web-settings-setup.png)

| Field | What it is |
| --- | --- |
| **Clock** | Whether the mount knows the date and time ("Set from the phone", "not set", or how far off it is). GoTo needs it. |
| Local time, **UTC offset** | The mount's local time and time zone (whole hours). |
| **Latitude**, **Polar alt**, **Longitude** | The site stored in the mount; Polar alt = the latitude without its sign, the elevation the polar axis must have. |
| **Elevation (phone only)** | Height from the phone's GPS; it stays on the phone. |
| **Set clock from phone** | Sends the phone's date, time and time zone. |
| **Use phone location** | A plain-HTTP page gets no GPS from the browser, so this opens one small GitHub Pages page (needs internet) that asks for GPS and hands the fix back. |
| **Latitude**, **Longitude** (typed), **Use typed site** | Without internet type the site: decimal degrees (a decimal comma works too: `41,0082`), north and east positive, or add N/S, E/W. The board remembers the last one. A confirm card shows before it is applied. |

## Settings > Mount

| LCD settings | Motors |
| --- | --- |
| ![Mount](images/web-settings-mount.png) | ![Motors](images/web-settings-motors.png) |

The same settings table as the LCD (one table in the firmware generates both): Language (of the LCD), Min alt, Beep,
Supply, Start tracking, Knob invert, and per motor Steps, Current, Hold, Mode, Invert, Speed, Accel, Backlash
and the software limits (RA limit L / R, track limit, ring end; DEC limit up / down). Changes apply at once and are
stored on the board, and firmware updates keep them; motor rows are refused while the mount tracks or moves (backlash
and limits only while it slews). Every row, range and default:
[Field Reference](Field-Reference#lcd-and-board-settings).

Opened without a link to the mount, the tab has no rows yet and says "Connect to the mount to see its settings."; they
appear once the page reaches the mount.

## Settings > Optics

The telescope, eyepieces, Barlows and presets, in three steps, plus the camera: see
[Camera and Imaging](Camera-and-Imaging#telescope-and-optics).

## Settings > Network

![Network](images/web-settings-network.png)

| Field | What it is |
| --- | --- |
| **OAFE Link** | The Link's version. |
| **Connection** | How this page reaches the Link: Own WiFi or Hotspot. |
| **Address** | The Link's IP address. |
| **WiFi name** | The network the Link is on. |
| **Hotspot connection** | The joined hotspot (name, signal, address), or "searching" / "joining" / none. |
| **Own WiFi** | On, Auto, Off (see [WiFi modes](#wifi-modes)). |
| **Phone hotspots** | Up to 5 saved hotspots, kept across reboots. **↑** moves one up (the priority with Own WiFi Off, the tie-break otherwise), **Remove** deletes it. The joined one shows "(connected)". |
| **Phone hotspot name**, **Hotspot password**, **Add or update hotspot** | Add a hotspot exactly as the phone names it; empty password for an open one. Hidden hotspots (an Android option) cannot be joined. |
| **Own WiFi password**, **Save own WiFi password** | 8 to 63 characters. Change it from the default; a note shows above it while the default is in use. |

## Settings > SD card

| Card and catalog | Format confirm | Catalog build running |
| --- | --- | --- |
| ![SD card](images/web-settings-sd.png) | ![Format](images/web-settings-sd-format.png) | ![Build](images/web-settings-sd-build.png) |

| Field | What it is |
| --- | --- |
| Card size and free space | Or "No card". A new card over 32 GB comes as exFAT, which the Link cannot read until it is formatted. |
| **Format card…** | Erases the whole card (FAT32) after a confirm (**Erase and format**). This may take a while on a big card. The Link never formats a card by itself. |
| Folder check | What the Link found and repaired in the card's folders when it mounted the card (below). |
| **All sessions and files on the card** | Opens the Files page ([Files and Sessions](Files-and-Sessions)). |
| **Star catalog** | How many stars, to which magnitude, and the size; or "No star catalog on the card". |
| **Catalog file (stars.bin)**, **Upload to the card** | Upload a `stars.bin` made on a PC, in 64 KB pieces. STOP keeps working; the old catalog stays until the new one is complete. |
| **Build from Tycho-2** | The Link downloads Tycho-2 from CDS over the joined hotspot (about 160 MB) and writes `stars.bin` itself. Shows progress and the time left. |
| **Cancel the build** | Stops it and deletes what it downloaded. |

More: [Star Catalog](Star-Catalog).

**Folder check.** Every time the Link mounts the card (boot, card inserted, after a format) it checks the folders
(`/OAFE`, `/OAFE/RAW`, `/OAFE/STACK`, `/OAFE/DARK`, `/OAFE/CATALOG`, `/DCIM`), makes missing ones, moves a file that
sits where a folder belongs to `<name>.bad-<n>`, removes leftover `*.part` files and lists sessions whose stack never
finished (re-stack them on the Camera page). It never deletes photos, frames, stacks or darks, and never formats on its
own. The last result is in `OAFE/boot-check.txt`.

## Settings > Update

| Up to date | Newer release found |
| --- | --- |
| ![Update](images/web-settings-update.png) | ![Newer](images/web-settings-update-newer.png) |

| Field | What it is |
| --- | --- |
| **This Link / latest release** | The version running and the newest found on GitHub. |
| **Check for update** | Asks GitHub (the Link needs internet through a hotspot). |
| **Update all to X.Y.Z** | Both parts to that release in one go: both files downloaded and checked first, then the Drive, then the Link restarts; a part already on it is skipped, a failed step leaves the Link as it was ([Updates](Updates#update-all-both-parts-the-drive-first)). Shown when at least one part is behind the latest release. |
| **Install X.Y.Z** | Downloads the release, checks its signature and installs it; the Link restarts when the mount stands still. |
| **Update channel** | Stable (tested releases) or Beta (pre-releases too); the Drive's update follows it. Back to Stable on a newer beta: nothing is offered until a newer stable is out; **Install X.Y.Z (older)** asks first. |
| **Update from files (offline)**: **OAFE Link firmware**, **Its signature**, **Upload** | Pick `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the release, then Upload. |
| **OAFE Drive** | The Drive's version and build (official / custom), the Link's build and channel, its updates ([Updates](Updates#drive-from-the-phone-through-the-link)). |
| **Restore Drive settings**: **Backup**, **Restore** | Writes a settings backup from the card back to the Drive after a confirm; skipped rows are listed. |
| Custom build | On a custom build the update boxes are disabled ("Custom build: update with the installer"): update it over USB. |
| Home screen icon | How to put the page on the home screen (below). |
| OAFE | About the project. |

Details, signatures and downgrades: [Updates](Updates).

## Stellarium

Stellarium (Mobile or desktop) connects as a **Meade LX200** telescope: host the Link's IP (`192.168.4.1` on its own
WiFi), port **4030**. It sends only the target (`:Sr`, `:Sd`, `:MS`); the Drive does the GoTo and the tracking, with
the same checks as the LCD (minimum altitude, Sun distance, clock set). Stellarium desktop can also use the Drive's own
USB port (CH340, 19200 baud).

## Several clients at once

The web page and Stellarium share the mount: the Link sends one command at a time to the board, STOP always goes
first, and a GoTo target (`:Sr`, `:Sd`, then `:MS`) is held for its sender for 2 s. Up to 2 browser pages and 2
Stellarium connections. A client that disconnects stops only a jog or focus run it was holding.

## Home-screen icon

The page is a bookmark with an icon, not an installed app (plain HTTP cannot be installed). iPhone: open it in
Safari, Share, **Add to Home Screen**. Android: in Chrome, ⋮, **Add to home screen**.

## Planes (disabled for now)

The Link can list and track planes from free ADS-B data (adsb.lol), but the feature is switched off in this build:
no ADS-B requests and no Planes section on the Point page (`OAFE_PLANES 0` in
`firmware/link/include/Configuration_bridge.hpp`; build with `-DOAFE_PLANES=1` to try it). As it worked:

- Point page > Planes > **Show planes** (the Link needs a hotspot with mobile data; set the site from the phone's GPS
  first). The list (every 15 s) shows each plane's altitude and azimuth from your site, distance and height, highest
  first. adsb.lol allows about 500 requests a day per address without a key; the Link stops at 450 ("used up", back
  at 00:00 UTC). A free adsb.lol API key raises it to 950; it is stored on the Link and sent only to adsb.lol.
- **Track** (after a confirm) sends the mount a new GoTo every second, aimed 1.5 s ahead of the plane. **The mount
  slews fast: keep a hand on STOP.** It stops by itself after 3 minutes, when the data is over 5 s old, the plane is
  below the minimum altitude + 2°, faster than 2°/s in RA or Dec, within 1 h of the RA limit, on any STOP and when you
  leave the page.
