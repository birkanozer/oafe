# Iris and Phone Guide

OAC Iris (the camera module), the ESP32-S3 firmware on the telescope, serves the phone page over WiFi. There is nothing to install: open a web page in
Safari, Chrome or Firefox. The page is phone-first: a tab bar at the bottom reaches every page, the mount bar (**STOP** while
anything moves) is docked above it on all of them, and the night theme (black and dim red) keeps your dark adaptation. Every field has a small
**?** button that explains it; this page collects those explanations with pictures, and
[Field Reference](Field-Reference) lists every field in one table.

Camera features (the Frame and Live views, Centre on target, sessions, guiding, plate solving, polar alignment,
autofocus, optics presets) have their own page: [Camera and Imaging](Camera-and-Imaging); the Images page has
[Images and Sessions](Images-and-Sessions).

## Contents

- [Connect](#connect)
- [Page layout](#page-layout)
- [Status](#status)
- [Point](#point)
- [Adjust](#adjust)
  - [Align](#align)
  - [Mount check](#mount-check)
- [Camera](#camera)
- [Images](#images)
- [Settings > Setup](#settings--setup)
- [Settings > Mount](#settings--mount)
- [Settings > Optics](#settings--optics)
- [Settings > Camera](#settings--camera)
- [Settings > Network](#settings--network)
- [Settings > SD card](#settings--sd-card)
- [Settings > Update](#settings--update)
- [Stellarium](#stellarium)
- [Several clients at once](#several-clients-at-once)
- [One controlling phone](#one-controlling-phone)
- [Screen stays on](#screen-stays-on)
- [Phone icon](#phone-icon)

## Connect

1. Power OAC Motus (the mount controller) and Iris (the link cable powers the camera module).
2. Join the WiFi **`OAC-Iris`**, password **`oac12345`** (the fixed default, the same on every unit). Own WiFi is
   Auto by default: with a saved hotspot the access point comes up only after about 20 s without it (and not at all
   while Iris is on that hotspot: join the hotspot instead).
3. Open **`https://oac.local`** or **`https://192.168.4.1`** (some Android phones do not find `.local` names). The
   browser warns about the certificate once: [what to tap](Onboarding#the-certificate-warning). Typing `http://`
   works too: port 80 only forwards to `https://`.
4. Until you change the WiFi password the page shows a banner:

   ![Default password banner](images/web-90-common-02-banner-password.png)

   Change it on Settings > Network (anyone on the WiFi can drive the mount). The access point restarts with the new
   password; rejoin with it. **Ignore** on the banner hides it on every phone (the choice is kept on Iris); it
   comes back if the password is set again to a default. Settings > Network keeps a note while the default is in use.

### WiFi modes

**Own WiFi** is set on the LCD (Settings > Network) or on the phone (Settings > Network > Own WiFi):

| Own WiFi | Behaviour |
| --- | --- |
| **On** | Iris's own access point is always up. While no phone is on it and no hotspot is joined, it looks for your saved hotspots about 10 s after the access point empties, then once a minute, and joins the strongest it sees (-80 dBm or stronger; the list order only breaks ties). |
| **Auto** (default since v0.20) | Hotspot first (at power-up Iris waits up to 5 s for Motus's choice before it decides about the access point, so it is not raised at all when you chose Auto or Off): tries the saved hotspots for about 20 s at start, and starts its own access point only if none links. It keeps looking (once a minute, even with a phone on the access point) and when a hotspot has stayed linked for about 20 s, with the mount at rest and no imaging session, download or update running, the access point goes down, so Iris is on the hotspot only. Lose the hotspot and the access point is back after about 20 s. |
| **Off** | Hotspot only, tried in list order every 10 s while nothing is joined: put the one you use most at the top. |

With **On** Iris **never searches or joins while a phone is on its own access point** (joining moves the access
point to the hotspot's channel and would drop that phone). With **Auto** it does, because a join replaces the access
point: the phone drops `OAC-Iris` and rejoins through the hotspot (a scan briefly interrupts a phone on the access
point, so it runs at most once a minute). In every mode it never searches or joins while the mount moves, and never
roams once joined. A hotspot that fails 3 times in a row is skipped for 10 minutes. With **On**, after adding a hotspot
from a phone on `OAC-Iris`, switch that phone off `OAC-Iris` (or forget it) and Iris joins about 10 s later.

A joined hotspot with mobile data gives Iris internet: for updates and the clock; the phone needs its own for the star catalog build. With
**On** your phone can stay on `OAC-Iris` meanwhile; with **Auto** the access point is down while a hotspot is
joined, so put the phone on the same hotspot. With Auto linked, open the page at `https://oac.local` or at the IP
on the LCD Network page (not `192.168.4.1`); an IP address is a different origin from `oac.local`, so the page
starts with empty stored settings there.

## Page layout

| Element | What it does |
| --- | --- |
| Page title | The page you are on. |
| Dot | Link to Iris: filled when connected, an empty ring while it reconnects. |
| Language menu (top right) | English, Türkçe, Français, Deutsch, Español. The first visit follows the phone's language. A language is fetched from Iris when you pick it (tried three times); if it does not arrive the page stays as it was and a banner says so. |
| Banners | Default password (with **Ignore**), board clock off ("Board clock off by 11 s" with **Update**), a newer release or a Motus older than Iris or the latest release ("Motus firmware update available"; both with **Update all**, until both match), a missing star catalog, a language that did not load (with **Try again**), "Settings not saved yet: written once the mount stops." (a settings change Motus keeps until the mount is quiet). |
| Alert boxes (top) | The answer to what you just did, on whatever page you are then: refused, failed, a wrong number, saved, applied, or how a long job ended (autofocus, a session, dark frames, a build, an update). The name in front says what it is about ("GO: ..."). **!** = it failed: the box stays until you tap **✕** or do the same thing again; a STOP does not clear it. **✓** = done: it leaves after 5 seconds on the screen. At most three failures and the newest success show at once, none while a question is open: they come back with your answer. They never cover the mount bar, and you can keep using the page around them. Progress and states ("Measuring 2 of 5") stay in their place on the page, and your own STOP or Cancel raises no failure. |
| Mount bar (docked) | The only mount button, on every page (above the iOS keyboard too). It shows the mount's state and the one action it offers, in one line: `MOVING · STOP` while anything moves (a GoTo, a jog or step move, a polar turn, the Iris focuser's Go to or step; `HOMING` and `PARKING` the same), `TRACKING · Stop tracking` (asks first, so a stray tap does not end a night's tracking; while the box is open the bar reads `TRACKING · STOP` and a tap on it is a STOP, which ends tracking (nothing else moves): a quick double tap on the bar is therefore a STOP, kept on purpose so the bar always stops the mount), `IDLE · Start tracking` (tracking from where it points; needs the date and time, the site and home since power-up: until then the bar offers STOP and the banner says what is missing), `PARKED · Unpark`. Red is a stop, dark is a start. **STOP** stops the mount, a GoTo, hand moves, Iris's focuser and guiding (and a polar turn) at once. Tracking: a STOP while the mount only tracks, or while only the Iris focuser moves, ends tracking; a STOP during a GoTo or a hold move that started while tracking ramps the axes down and then tracking comes back after a short catch-up (Motus's own rule; the LCD's STOP, a STOP during a step move and a STOP during a move begun from idle, such as a GoTo from idle, leave tracking off). Check the bar after such a STOP and tap Stop tracking if you want it off. It shows plain STOP with a fault, with no fresh reply from the mount (`NO REPLY · STOP`) and with the link down (`NOT CONNECTED · STOP`): then it is queued and goes out first when the link is back, use the LCD knob meanwhile. A short WiFi stall first keeps the last state words for 3 s with STOP as the action (e.g. `TRACKING · STOP`), so the bar does not flicker and a tap in that time is still a STOP; after 3 s it shows `NO REPLY` or `NOT CONNECTED`. Start tracking and Unpark appear only 2.5 s after the last motion or tap (a quick second tap after STOP never starts anything), and a tap on them first reads the mount's state again: if it moves meanwhile, the tap is a STOP. Camera jobs (session, dark frames, guiding, solve, autofocus) never change it; each has its own **Cancel** on its card. |
| Activity banner (docked above the mount bar) | Shown only while something runs: an imaging session, dark frames, a stack, an Iris or Motus update (or Update all), a catalog upload. One chip per job with its progress (`Session 7/12`, `Iris update 41%`); tap a chip to open its line. **Stop** asks first (**Stop** or **Keep going**; Esc also keeps it going) and is offered only while stopping is safe: an Iris update before it starts writing its image, a Motus update until Motus enters its loader; a catalog upload stops only on the phone that sends it. Otherwise the line says so (`Cannot be stopped now`), and a Stop that arrives too late is refused with an alert box. A session or dark run keeps its frames. |
| Tab bar | Status, Point, Adjust (with its Step, Hold and Align tabs), Camera, Images, Settings. While a confirm box is open the tab bar is greyed out and does nothing (answer the box first); the mount bar still works and is then a plain STOP (it also closes the box). |
| **?** buttons | Open a short explanation at the bottom of the screen. Next to a button the **?** sits in the button's right end. |

![Activity banner](images/web-90-common-03-activity-banner.png)
![Stop confirm](images/web-90-common-04-activity-stop.png)

![Help sheet](images/web-90-common-01-help.png)

### Clock

On connect the page sets the board's date, time and UTC offset from the phone when the board has none, and silently
when it is more than 2 s off while idle and not synced; otherwise it offers the update (a banner, because it clears a
Sync). With no phone, an Iris joined to a hotspot with internet takes UTC from the internet (SNTP) and sets the
mount's clock whenever the mount has none: after Iris boots, and again after the mount alone is reset or
power-cycled with Iris up. It never overwrites a clock the phone or the LCD set, never under a Sync and not while
tracking.

## Status

![Status](images/web-01-status-00.png)

| Field | What it is |
| --- | --- |
| State (big line) | What the mount is doing: Idle, Tracking, Slewing (a GoTo), Moving (by hand), Parking, Homing, Parked, Fault (with the axis). |
| **Optics** | The eyepiece and Barlow preset in the light path now (or the finder), with its pixel scale. Plate solving, guiding and the FITS headers use it; switching asks first (below). |
| Local time, UTC, LST | Local time at the site, universal time, local sidereal time (the RA on the meridian). |
| RA, Dec | Where the mount points, of date (JNow). |
| HA | Hour angle: time since the point crossed the meridian (negative: not yet). |
| Alt, Az | Altitude above the horizon and compass direction (0 north, 90 east). |
| Site | Latitude and longitude stored in the mount (east positive). |
| Synced / Target line | Synced: the position was corrected with SYNC. Target: where the last GoTo heads. |

Switching the optics preset asks first, because plate solving and guiding use its pixel scale:

![Switch optics](images/web-01-status-01-ask-optics.png)

## Point

| Coordinates and catalog | Search from the card | Target card |
| --- | --- | --- |
| ![Point, first screen: Camera view, Coordinates, Check target](images/web-02-point-00.png) | ![Search from the card](images/web-02-point-01-card-search.png) | ![Target card](images/web-02-point-02-confirm.png) |

The same page scrolled, one screen at a time: the **Catalog** search, then the list (stars, planets, deep-sky objects) to its end.
With a target card open it stays above STOP while the page scrolls behind it:

| Point, the catalog list | Further down | Further down | The end of the list | Target card open, scrolled |
| --- | --- | --- | --- | --- |
| ![Point scrolled: Catalog search and the start of the list](images/web-02-point-00-2.png) | ![Point scrolled: the list, Capella to Bellatrix](images/web-02-point-00-3.png) | ![Point scrolled: the list, Algol to Scheat](images/web-02-point-00-4.png) | ![Point scrolled: the end of the list](images/web-02-point-00-5.png) | ![Point with the target card open, scrolled: Check target, Catalog, the card with GO and SYNC](images/web-02-point-02-confirm-2.png) |

| Field | What it is |
| --- | --- |
| **RA**, **Dec** | Type a position, of date (JNow) as on the LCD (`12:34:56`, `+45:30:00`); a decimal comma works too (`12,5`). |
| **Check target** | Checks it (altitude, Sun distance, minimum altitude) and opens the target card. Nothing moves yet. |
| **Catalog** search | Stars, planets, the Moon and deep-sky objects by name or number (M31, Vega, Jupiter). Catalog positions are converted to JNow for you. With the object catalog on the card (Settings > SD card) it also finds NGC and IC objects by name or number, listed after the built-in ones and marked "from the card". |
| **Above the horizon only** | Hides objects below the horizon now. |
| **Only what this optics can show** | Hides the catalog objects the active optics preset cannot show from your sky (an estimate: signal to noise 10 within 999 frames; the Sun, Moon, planets, stars and objects not in the object catalog stay). Needs the object catalog built or uploaded once with the current firmware (Settings > SD card); an older one searches as before and the page says "Rebuild the object catalog". Not for the finder preset. The line under the lists reads "estimate, ±1.5 mag". |
| **Tonight** / **Next 5 nights** | What the active optics preset can reach above 30° in full darkness, each with a **ready-made session**: Frame preset, frames, shooting time, total time and whether its dark is ready (`25 s x2 · 64 fr`, `✓ dark` or `no dark yet`). Those that fit come first, by shooting time. **⚠ meridian flip may be needed, check RA limits** marks a run that crosses the meridian; **⚠ longer than its time in the dark** a run longer than the object's night. A plan over 3 h is capped, with the SNR it reaches and "longer than one session". Next 5 nights lists each object once with its best night. Needs the site, date, time and home (the words say which is missing); the switch still works without them. The model never draws on measured data yet: every figure is an estimate. |
| **Sky (SQM)** | The site's sky brightness in mag/arcsec² (16.0 to 22.5, default 20.5), kept on this phone. When a recent light session measured the sky (the sky meter), its newest value is offered as "Measured 20.8 (night 2026-12-18)" with **Use**, and a note when the Moon or twilight made it brighter than your dark sky; nothing changes until you tap Use. |
| List | Each object by its common name first ("Orion Nebula", with "M42 · Nebula" beside it), its magnitude and altitude. Tap one for its card. |
| Target card | The name with its id and type, RA, Dec, Alt, Az, **Sun distance**, a warning line (no site, too close to the Sun, below the minimum altitude), then **GO** (GoTo, then track), **SYNC** (the mount points there now: corrects its position, no move), **Star chart** and **Cancel**. It stays above STOP while the list scrolls; with the phone sideways it sits beside the list. Never point a telescope at the Sun. |
| **Star chart** | Not for the Sun, Moon and planets. The stars around the target from the star catalog on the card (to magnitude 11, at most 300), north up, the camera field framed, with the catalog objects your optics can reach marked. **Wide** shows up to 10° around the target. A filled mark is an object in tonight's list that fits, a hollow one any other reachable object; tap a mark to pick that object. Tap a star (or pick one with the arrow keys) for its name (Vega, Alnilam), its Tycho number (`TYC 4766-2450-1`, with the Tycho IDs on the card) and magnitude, or "Star, mag 8.5"; **Point here** puts it in the target card. |
| **Camera view** (top) | With the camera behind an eyepiece: opens the Arrived card (below) with one fresh frame, without a GoTo. |
| Ready-made line (target card) | With a plan for the object: `Ready-made: 25 s x2 · 64 frames · shooting 27 min · total 33 min · 0.2 GB`. GO then offers it again on the Arrived card. The card must have room: a plan larger than the free space is shortened to what fits, after a question, and with no room at all nothing starts ("no room on the card"). |

The mount refuses targets below the minimum altitude or within 15° of the Sun, and any GoTo before the date and time
are set.

**Arrived card.** After GO with the camera behind an eyepiece, a card at the top of Point follows the GoTo ("Slewing to
Orion Nebula…"), then Iris's automatic centring (round, offset, "Centred: 0.6′ from the target.", or why it was
skipped: the Sun, Moon or a planet, a typed position, no star catalog, Centre after every GoTo off), then shows one
frame with the target and its distance from the centre. With a ready-made plan for the object it also shows **Start M81 ready-made (25 s x2 · 64)**, which starts that session at once (it waits while the slew and the centring run; the dark box of the Camera page appears first when a pair has no master dark, and a plan of more than 200 frames first shows its times and card space and asks). The same session is the first option of the Camera page's Frame preset picker. **Centre on target** runs it again, **Open in Camera** goes to
the Camera page, **Close** ends it (so do STOP, leaving or hiding the page). With the camera on the finder or no camera
there is no card ([Camera and Imaging](Camera-and-Imaging#framing)).

| Star chart, a star tapped | Arrived card |
| --- | --- |
| ![Star chart](images/web-02-point-03-chart.png) | ![Arrived card](images/web-02-point-04-arrived.png) |

| Tonight list | Site sky | Wide star chart |
| --- | --- | --- |
| ![Tonight: what the active optics can reach, each with its ready-made session](images/web-02-point-05-tonight.png) | ![The Sky (SQM) panel with a measured value offered](images/web-02-point-06-sky.png) | ![The star chart on Wide, with reachable objects marked](images/web-02-point-07-chart-wide.png) |

| Tonight list, further down |
| --- |
| ![The Tonight list continued](images/web-02-point-05-tonight-2.png) |

| Arrived card with its ready-made Start |
| --- |
| ![The Arrived card: Start M43 ready-made (25 s x2 · 108) above the frame](images/web-02-point-08-arrived-ready.png) |

The Arrived card (its centring result and the **Centre on target**, **Open in Camera** and **Close** buttons) sits above
the Coordinates and Catalog boxes; the page goes on below it, scrolled one screen down:

![Point scrolled with the Arrived card: Centre on target, Open in Camera, Close, then Coordinates, Check target and Catalog](images/web-02-point-04-arrived-2.png)

## Adjust

Adjust sets the mount up: tabs **Step** (exact moves), **Hold** (press to move), **Align** (the automatic
alignment, below) and, where the board can measure its motor load, **Check** ([Mount check](#mount-check), below). Step
and Hold share one **Speed** bar; the **Home** buttons (Go home, Set home for all) sit right under the tabs, so they are
on the first screen of each.
Home is the position every axis counts from: set it at the OAE marks (counterweight straight down, the telescope
along the polar axis, ALT at the polar altitude) with **Set home for all**, after every power-up.

| Step | Hold | Step with Focus |
| --- | --- | --- |
| ![Adjust Step: axis, step size, RA - and RA +, Speed](images/web-03-adjust-00-step.png) | ![Adjust Hold: the pad, readout, Speed](images/web-03-adjust-02-hold.png) | ![Focus](images/web-03-adjust-01-focus.png) |

On Hold the pad, its readout, the focuser (**In −**, **Out +**) and **Speed** all fit the first screen. On Step the page
goes on (scrolled to the end) with **Set home for RA** and the **Speed** bar:

| Step, scrolled: Set home, Speed |
| --- |
| ![Adjust Step scrolled: Home, Set home for RA, Speed](images/web-03-adjust-00-step-2.png) |

| Field | What it is |
| --- | --- |
| **Step**: **Axis** tabs | RA, DEC (main axes), AZ, ALT (polar alignment adjusters), Focus. Only fitted axes show. |
| **Step size** | The same angle sizes as the LCD's Adjust page: RA, DEC 5″ 30″ 2′ 10′ 1° 10°; AZ, ALT 1″ 10″ 1′ 10′ 1° 2°; Focus 0.1 0.5 1 2 5 mm. RA and DEC moves of 2′ or less run at the fine microstepping. Its **?** says which way each button turns the selected axis. |
| **Position from home** | Where the axis is, counted from its home (the LCD's Pos, as an angle). |
| **RA −** / **RA +** (the selected axis) | Move the axis by the chosen size at the bar's speed. A move past a limit (the RA ring ends, the AZ/ALT limits) is refused. |
| **Set home for RA** (the selected axis) | That axis's position now becomes its home (asks first; the mount at rest). Focus uses **Set zero** instead. |
| **Hold**: the pad | Nine squares: ALT + / DEC + / AZ + on top, RA − / centre / RA + in the middle, ALT − / DEC − / AZ − at the bottom. Hold a square to move; it stops when you let go, on STOP, on leaving the page or when the link drops. One square at a time: the held one fills, the centre shows the move and the speed ("RA + / Center"). Grey squares: the axis is not fitted, its driver failed or something else moves. AZ and ALT stop at their limits by themselves. |
| Pad signs | RA + (east): the RA axis turns anticlockwise, looking at it head on at the RA ring; RA − (west, like tracking) clockwise. DEC + (toward the pole): the DEC axis turns anticlockwise, looking at it head on at its home marker; DEC − clockwise. ALT +: the telescope looks higher (the rear of the mount comes down). AZ +: the telescope looks further right (from the telescope's perspective), the mount turns clockwise seen from above. At southern sites RA turns the other way. A button that turns the wrong way: set that motor's Invert row (Settings > Mount). |
| Readout under the pad | RA, DEC, ALT and AZ from home. |
| **In −** / mm / **Out +** | The focuser while held; Out + lengthens the drawtube. The position in mm. |
| **Speed** | Guide (slowest), Center, Find, Max: one speed for the steps, the pad and the focuser. |
| **Go home** | Every axis back home (the marks). Locked until home is set on every axis since power-up (the reason shows under it). |
| **Set home for all** | Every axis's position now becomes its home (asks first; the mount at rest). |
| Focus: **Position** | Focuser position / its maximum, in half steps from its zero. |
| Focus: **Target position**, **Go to** | Run to a position. **Set zero**: call the position now zero (asks first). |
| **Autofocus**: Start, Cancel | Sweeps the range (the Align tab's Camera and focus settings; empty = Auto, from the telescope's focal ratio) while the camera measures a star's sharpness, then goes to the best position. The same card is on the Camera page (the view goes to Live for the run). Set the camera to manual exposure and gain first (Camera > Live, the cog); point at a bright star near the centre. The curve shows sharpness per position, the dashed line the best. |
| Focus **Advanced**: **Backlash (half steps)** | Gearbox slack taken up first on each reversal, uncounted. 0 = off, up to 2000. |
| Focus **Advanced**: **Half steps per motor turn**, **Gear ratio**, **Drawtube mm per knob turn** | The focuser in mm: half steps for one motor shaft turn (28BYJ-48: 4096), motor turns per focuser knob turn (4), how far the drawtube moves per knob turn (20 mm). Assumed values until you measure yours. They give the half steps per mm (819.2 by default) the Focus sizes in mm use, on the phone and on the LCD. Stored on Iris. |

With a Motus older than Iris (a v0.19 Motus after a failed update), Step falls back to that Motus's step lists in
motor steps, the AZ/ALT squares stay grey and Set home for one axis is refused; a line at the top says so. Update
Motus (Settings > Update).

### Align

![Align, first screen](images/web-03-adjust-03-align.png)

![Align scrolled: the stage list, the Pointing model card](images/web-03-adjust-03-align-2.png)

![Align scrolled to the end: the Pointing model card, Camera and focus settings](images/web-03-adjust-03-align-3.png)

The automatic side of setting up, one card: the readiness row (clock, site, home, stars, camera, tracking), the optics
advice, **Start automatic alignment** with **Solve and sync here** right under it, its stages, **Test on a bright star**, the
**Pointing model** card ([Pointing Model](Pointing-Model)) and the closed
**Camera and focus settings** row (exposure, gain, search radius, autofocus range and step; empty = Auto):
[Camera and Imaging](Camera-and-Imaging#polar-alignment-by-solving). While one of its jobs runs the mount bar shows
STOP (it ends the job); locking the phone, switching apps or closing the page ends it too. Tapping another page, Step
or Hold included, leaves the run going (STOP stays docked on every page; a hand move then ends it: Iris sees a client
move).

### Mount check

**Experimental.** A belt that is too loose skips teeth; one that is too tight, or a binding gear, makes a motor skip
steps. Both otherwise show up only as bad pointing or guiding. The check measures the load on the RA and DEC motors
(the drivers' StallGuard reading): it moves RA, then DEC, a little over 2° and back, in about 20 seconds. Keep a hand on
**STOP**, which ends it at once. The limits are provisional. The tab is there only with a board whose drivers can report
their load.

| A normal run | Scrolled: the graphs |
| --- | --- |
| ![Adjust Check: Run the check, the RA verdict](images/web-03-adjust-10-check.png) | ![The RA and DEC load graphs](images/web-03-adjust-10-check-2.png) |

1. Set the mount up well, set home at the OAE marks and **Run the check** (it needs control of the mount, like every
   move).
2. **Save as baseline**: from now on each run says how the load compares with it (the run you saved reads **this is
   the baseline**). It is saved once the mount stands still. The baseline holds for one supply voltage, and changing a
   motor's Current, Steps or Invert row clears it. A baseline saved on the LCD has no dotted line on the graph.
3. Run it again whenever you like, or tick **Check after every automatic alignment** (off by default: it moves the mount
   after Align).

| Shown | Meaning |
| --- | --- |
| **normal**, **high load**, **low load** | Each axis against the baseline, with the percent per direction (+ = more load). More than 20 % is high or low. |
| **near stall** | The motor is close to stopping, baseline or not. Something may bind. |
| **no baseline**, **profile only** | Nothing to compare with yet, or the run was not at home: the numbers and graphs only. |
| Tension advice | Only at home with home set. It says what it may be: too tight or binding, too loose, lighter than the baseline, DEC gear slack grown. |
| Balance | Only in the balance pose: RA turned 60° to 120° from home (for DEC also the tube within 30° of horizontal). Outside it the card says how to get there. It names the heavier side and needs no baseline. |
| Graph | Both directions along the move (+ solid, − dashed), the baseline dotted, up = more load; binding spots are marked and listed in degrees from the start. |

**One run is not proof**, and the limits are not yet tried against a real belt. Before changing anything, run the check
once more; if the result stays, check the belt by hand.

![A tight RA belt with a binding spot](images/web-03-adjust-11-check-tight.png)

![A run in the balance pose with no baseline yet: profile only, and the heavier side](images/web-03-adjust-12-check-no-baseline.png)

![The end of the tab: the baseline, the setting, Last checks](images/web-03-adjust-10-check-3.png)

Under **Last checks** the page lists the last runs (from the phone, after an alignment or from the LCD). Iris also writes
each run to `OAC/NIGHTS/<night>/MOUNT.txt` on the card. While guiding, an RA error that repeats with a period puts a line
on the Camera page's Guiding card with a link to this tab:

![Guiding card with the mount check hint](images/web-04-camera-09-guiding-mount-hint.png)

## Camera

| Camera, first screen | Scrolled: Start, Advanced, Framing, Autofocus | Scrolled: Last stack | Scrolled: Sky test, Measure sky, Guiding | Scrolled: the end of Guiding |
| --- | --- | --- | --- | --- |
| ![Camera, first screen: Optics, target, picture, Frame and Live, Start session and the start of the Imaging session card](images/web-04-camera-00.png) | ![Camera scrolled: the Start button saying what it starts, Advanced, Framing, Autofocus with its one-line hint](images/web-04-camera-00-2.png) | ![Camera scrolled: the end of Autofocus and Last stack](images/web-04-camera-00-3.png) | ![Camera scrolled: Sky test, Measure sky and the start of Guiding](images/web-04-camera-00-4.png) | ![Camera scrolled: the end of the Guiding card](images/web-04-camera-00-5.png) |

From the top: the **Optics** dropdown, the target line, the picture (**Frame** or **Live** under it, and at the eyepiece a **Start session** shortcut: the same as the button on the Imaging session card; at the finder **Guide
view** or Live) with its overlays, the cog for the view settings and the camera button (**Single shot**: a session of one frame), then the
**Imaging session** card (Frame preset or Auto, Shots, Start, which says what it starts, e.g. "Start: 10 s, x2, 10 frames", and Advanced),
the **Framing** card (Centre on target, RA/DEC nudges, Keep centred), **Autofocus**, **Last stack**, **Sky test** (a standard test of the rig, opens with a tap), **Measure sky** (the sky value at the zenith, one tap) and **Guiding** (automatic, no Start; the opt-in polar correction from
the guide drift). With no camera one card says what still works, with Retry. Plate solving and polar alignment are on
[Align](#align). Every box: [Camera and Imaging](Camera-and-Imaging).

## Images

![Images, first screen: the newest night and its sessions](images/web-05-images-00.png)

Every saved image: sessions by night (stack, frames, session.txt; single shots too), the master darks and the dark runs
beside them, paged, with downloads, Stack again and Delete: [Images and Sessions](Images-and-Sessions).

## Settings > Setup

![Setup](images/web-06-settings-00-setup.png)

| Field | What it is |
| --- | --- |
| **Clock** | Whether the mount knows the date and time ("Set from the phone", "not set", or how far off it is). GoTo needs it. |
| Local time, **UTC offset** | The mount's local time and time zone (whole hours). |
| **Latitude**, **Polar alt**, **Longitude** | The site stored in the mount; Polar alt = the latitude without its sign, the elevation the polar axis must have. |
| **Elevation (phone only)** | Height from the phone's GPS; it stays on the phone. When the new site comes with no elevation, the confirm window says so and Apply clears the stored one (the row shows a dash). |
| **Set clock from phone** | Sends the phone's date, time and time zone. |
| **Use phone location** | The browser asks once for the phone's location (allow it for this page). A window then shows the position to confirm; the page sends it to Iris, nowhere else, and needs no internet. If it says location is blocked, allow it in the browser's site settings; if it finds no position, try outdoors, or type the site. |
| **Latitude**, **Longitude** (typed), **Use typed site** | Without internet type the site: decimal degrees (a decimal comma works too: `41,0082`), north and east positive, or add N/S, E/W. The board keeps the last one, but after every power-up GoTo and tracking wait until the site is sent again (this button or **Use phone location**). A window asks before it is applied. |

## Settings > Mount

| LCD settings | Motors |
| --- | --- |
| ![Mount](images/web-06-settings-01-mount.png) | ![Motors](images/web-06-settings-02-motors.png) |

The same settings table as the LCD (one table in the firmware generates both): Language (of the LCD), Min alt, Beep,
Supply, Start tracking, Knob invert, and per motor Steps, Current, Hold, Mode, Invert, Speed, Accel, Backlash
and the software limits (RA limit L / R, track limit, ring end; DEC limit up / down; AZ and ALT limits in whole degrees each way from home, `azlim` / `altlim`: widen them if the automatic alignment ends with the ALT/AZ correction past the limit). Changes apply at once and are
stored on the board, and firmware updates keep them; motor rows are refused while the mount tracks or moves (backlash
and limits only while it slews). Every row, range and default:
[Field Reference](Field-Reference#lcd-and-board-settings).

Opened without a link to the mount, the tab has no rows yet and says "Connect to the mount to see its settings."; they
appear once the page reaches the mount.

![Drivers](images/web-06-settings-03-drivers.png)

**Drivers** (below the Motors rows) shows the result of the last driver check, per axis (RA, DEC, AZ, ALT; AZ and ALT
only when fitted): the verdict in words, the share of samples that flagged coil A and coil B as open, the number of
valid samples and GSTAT, the driver's status bits (1 reset, 2 driver error, 4 charge pump undervoltage). **Read results**
reads them from Motus; the check itself is started on the LCD (Settings > Drivers) with the mount idle. A Motus on
older firmware answers nothing and the card says so. While the check runs the motors turn in spreadCycle at 50 full
steps per second, so AZ and ALT are much louder than in normal (stealthChop) use: expected, not a fault.

## Settings > Optics

The telescope, eyepieces, Barlows and presets, in three steps, plus the camera; a preset can be marked as the finder
with its own focal length: see [Camera and Imaging](Camera-and-Imaging#telescope-and-optics).

## Settings > Camera

| Frame presets and dark frames | Guiding | Temperature sensor |
| --- | --- | --- |
| ![Settings, Camera](images/web-06-settings-09-camera.png) | ![Guide settings](images/web-06-settings-10-camera-guiding.png) | ![Camera temperature sensor](images/web-06-settings-10-camera-temperature.png) |

| Field | What it is |
| --- | --- |
| **Frame presets** | The exposure x gain pairs used everywhere: the session card's Frame preset list and Create dark frames. **Exposure x gain (s x gain)**, **Frames per master dark** (default 30; take them the same night as the lights, at the same temperature), the summary ("6 presets, 4 with a master dark; no dark yet: 25x2, 25x4") and **Create dark frames** (lens cap on), with its progress and Cancel. |
| Guiding: Eyepiece, Finder | Each camera position's guide calibration with its own **Calibrate**, enabled only while the camera sits there. |
| Guide settings | **Guide automatically**, **Centre after every GoTo**, guide exposure and gain, RA and DEC aggressiveness, min move, max pulse, DEC corrections, **Settle after a move**, **Use as DEC backlash**. |
| Camera temperature sensor | **Use the camera temperature sensor** (On by default; with no NTC fitted it shows no reading and darks stay `notemp`, switch it Off to silence it, [Hardware](Hardware#camera-temperature-sensor-optional-not-bench-tested)), **NTC B value** (2000 to 6000, default 3950), **NTC resistance at 25 °C** (1000 to 200000 ohm, default 10000) and **Divider resistor** (1000 to 200000 ohm, default 10000: enter the measured value). Not changeable while a session runs. |

Every field: [Dark frames](Camera-and-Imaging#dark-frames) and [Autoguiding](Camera-and-Imaging#autoguiding).

![Temperatures card: chip and camera lines, now, min and max, the CSV link](images/web-06-settings-10-camera-temperature-chart.png)

**Temperatures.** At the bottom of the tab, under the camera temperature sensor: a chart of Iris's chip temperature (solid line) and the camera sensor's (dashed
line), the last 6 hours by date and time as one-minute means, with now, min and max under it. The chart keeps going across a
restart of Iris (it reads the earlier hours back from the card), and the time Iris was off is a gap; the time labels
carry the date when the 6 hours cross midnight. While Iris has no clock the card says it is waiting for it (samples taken
before the clock arrives get their time then). The camera line appears only with the camera
temperature sensor fitted and trusted; it has a gap where there was no reading. The card refreshes every
minute while the tab is open. Every sample (one every 10 s, not the minute means) is also written to the SD card, in `/OAC/LOGS`, one CSV per UTC day
(`TEMP_<yyyymmdd>.csv`, or `TEMP_NODATE.csv` while Iris has no clock; there the `uptime_s` column going back down marks a reboot) with the columns `utc,uptime_s,chip_c,camera_c`;
**Download today's log (CSV)** saves today's file, and Settings > SD card lists the folder for the older days. Without a card
the chart still works (RAM only) but nothing is kept past a reboot.

## Settings > Network

![Network](images/web-06-settings-11-network.png)

| Field | What it is |
| --- | --- |
| **OAC Iris** | Iris's version. |
| **Connection** | How this page reaches Iris: Own WiFi or Hotspot. |
| **Address** | Iris's IP address. |
| **WiFi name** | The network Iris is on. |
| **Hotspot connection** | The joined hotspot (name, signal, address), or "searching" / "joining" / none. |
| **Own WiFi** | On, Auto, Off (see [WiFi modes](#wifi-modes)). |
| **Phone hotspots** | Up to 5 saved hotspots, kept across reboots. **↑** moves one up (the priority with Own WiFi Off, the tie-break otherwise), **Remove** deletes it. The joined one shows "(connected)". |
| **Phone hotspot name**, **Hotspot password**, **Add or update hotspot** | Add a hotspot exactly as the phone names it; empty password for an open one. Hidden hotspots (an Android option) cannot be joined. |
| **Own WiFi password**, **Save own WiFi password** | 8 to 63 characters. Change it from the default; a note shows above it while the default is in use. |

## Settings > SD card

| Card | Format confirm |
| --- | --- |
| ![SD card](images/web-06-settings-12-sd.png) | ![Format](images/web-06-settings-13-sd-format.png) |

| Catalogs | Before a catalog build |
| --- | --- |
| ![Catalogs](images/web-06-settings-14-sd-catalogs.png) | ![Build](images/web-06-settings-15-sd-build.png) |

| Field | What it is |
| --- | --- |
| Card size and free space | Or "No card". A new card over 32 GB comes as exFAT, which Iris cannot read until it is formatted. |
| **Format card…** | Erases the whole card (FAT32) after a confirm (**Erase and format**). This may take a while on a big card. Iris never formats a card by itself. |
| Folder check | What Iris found and repaired in the card's folders when it mounted the card (below). |
| **Star catalog (plate solving)** | How many stars, to which magnitude, and the size; or "No star catalog on the card". |
| Tycho IDs line | Whether `stars.ids` is on the card (the star chart's Tycho numbers); if not, build the star catalog again or upload `stars.ids`. |
| **Build from Tycho-2** | This page downloads Tycho-2 from VizieR (about 150 MB, with this phone's internet), builds `stars.bin` and `stars.ids` and sends them to the card. Keep the page open; a second tap goes on from the parts already downloaded. |
| **Object catalog (search)** | How many objects and when it was built, or "No object catalog on the card". Point's search uses it. |
| **Build from OpenNGC** | This page downloads OpenNGC (about 4 MB), builds `objects.bin` and sends it to the card. |
| **Cancel the build** | Stops the running build. What was downloaded stays on this phone for the next one. |
| **Catalog file (stars.bin, stars.ids or objects.bin)**, **Upload to the card** | Upload one made on a PC, in 64 KB pieces (the page tells the three apart by their first bytes). STOP keeps working; the old file stays until the new one is complete. |
| Credits | "Objects: OpenNGC (Mattia Verga and contributors), CC BY-SA 4.0, built on this phone. Star names: IAU WGSN list, CC BY." |
| Folders | `OAC/BACKUP` (Motus's settings backups), `OAC/FIRMWARE` (Motus firmware Iris downloaded) and `OAC/LOGS` (the temperature log, one CSV a day): name, size, date, download. Images are on the Images page. |

More: [Star Catalog](Star-Catalog).

**Folder check.** Every time Iris mounts the card (boot, card inserted, after a format) it first checks that
everything under `/OAC` is Iris's own. A card with files from an older layout or another tool gets nothing
written until you choose Format or Use anyway on the Images page
([A card from an older layout or another tool](Images-and-Sessions#a-card-from-an-older-layout-or-another-tool));
Iris still reads it meanwhile (the catalogs for plate solving, images, downloads). On its own card it makes the
missing folders (`/OAC`, `/OAC/NIGHTS`, `/OAC/DARKS`, `/OAC/CATALOG`, `/OAC/FIRMWARE`, `/OAC/BACKUP`, `/OAC/LOGS`), removes
its own leftover `*.part` files (one that is a stack's only copy is put back in place instead) and lists sessions whose stack never finished. It never moves or renames your files,
never deletes photos, frames, stacks or darks, and never formats on its own. The last result is in
`OAC/boot-check.txt`.

## Settings > Update

| Up to date | Newer release found |
| --- | --- |
| ![Update](images/web-06-settings-16-update.png) | ![Newer](images/web-06-settings-17-update-newer.png) |

| Field | What it is |
| --- | --- |
| **This Iris / latest release** | The version running and the newest found on GitHub. |
| **Check for update** | Asks GitHub (Iris needs internet through a hotspot). |
| **Update all to X.Y.Z** | Both parts to that release in one go: both files downloaded and checked first, then Motus, then Iris restarts; a part already on it is skipped, a failed step leaves Iris as it was ([Updates](Updates#update-all-both-parts-motus-first)). Shown when at least one part is behind the latest release. |
| **Install X.Y.Z** | Downloads the release, checks its signature and installs it; Iris restarts when the mount stands still. |
| **Update channel** | Stable (tested releases) or Beta (pre-releases too); Motus's update follows it. Back to Stable on a newer beta: nothing is offered until a newer stable is out; **Install X.Y.Z (older)** asks first. |
| **Update from files (offline)**: **OAC Iris firmware**, **Its signature**, **Upload** | Pick `iris-firmware.bin` and `iris-firmware.bin.sig` from the release, then Upload. |
| **OAC Motus** | Motus's version and build (official / custom), Iris's build and channel, its updates ([Updates](Updates#motus-from-the-phone-through-iris)). |
| **Restore Motus settings**: **Backup**, **Restore** | Writes a settings backup from the card back to Motus after a confirm; skipped rows are listed. |
| Custom build | On a custom build the update boxes are disabled ("Custom build: update with the installer"): update it over USB. |
| Phone icon | How to add the page to the phone as an icon (below). |
| OAC | About the project. |

Details, signatures and downgrades: [Updates](Updates).

## Stellarium

Stellarium (Mobile or desktop) connects as a **Meade LX200** telescope: host Iris's IP (`192.168.4.1` on its own
WiFi), port **4030**. It sends only the target (`:Sr`, `:Sd`, `:MS`); Motus does the GoTo and the tracking, with
the same checks as the LCD (minimum altitude, Sun distance, clock set). Stellarium desktop can also use Motus's own
USB port (CH340, 19200 baud).

Stellarium acts as the controlling phone (see below). Each move or Sync it sends shows on the controlling phone's page
as a line such as "Stellarium: GoTo" with **STOP**. A Sync is already done, so its line only has **OK**. The command
runs either way, also when no page is open.

## Several clients at once

The web page and Stellarium share the mount: Iris sends one command at a time to the board, STOP always goes
first, and a GoTo target (`:Sr`, `:Sd`, then `:MS`) is held for its sender for 2 s. Up to 2 browser pages (at most one
of them a watching phone, so the controlling phone always gets in) and 2 Stellarium connections. A client that
disconnects stops only a jog or focus run it was holding.

## One controlling phone

One phone controls the mount at a time. The first phone that opens the page becomes the controlling phone, and
Iris remembers it, also after a restart. Every other phone **watches**: it sees the status, the camera's images and the
card. It can press **STOP**, which always works, also from a phone that has no live link to Iris (a third phone).
The banner says "Another phone controls the mount". Anything else it tries (GoTo, a jog, settings, a session) is
refused with that reason.

- **Take control** on the banner asks the controlling phone. That phone gets a question (**Keep control** /
  **Hand over**). With no answer within 30 s, control moves.
- If the controlling phone has no page open (screen locked, page closed, phone gone), control moves at once.
- A run the old phone started and watches (an automatic alignment, a Frame loop, an autofocus) stops when control moves.
  Sessions, guiding and downloads go on; the new phone can stop them.
- Iris knows a phone by the address you open: `https://oac.local` and `https://192.168.4.1` count as two phones,
  and so does a private tab. Use the same address each time, or tap Take control.
- Motus's LCD and knob are never blocked, and its click stops any move. Stellarium and other LX200 programs on
  port 4030 always control. So does the USB console, where `prime` shows the state and `prime clear` forgets the
  controlling phone ([Advanced Usage](Advanced-Usage)).
- The live view is only for the controlling phone: it takes the camera.

**The Motus LCD has priority.** While a move started on Motus's LCD runs (a GoTo, Go home, an Adjust step move or
the driver check), Motus refuses every move from the phone, Stellarium and Iris's own runs, and the page shows a
banner:

![The mount's LCD is in use](images/web-90-common-05-banner-lcd.png)

STOP always works, from the phone's bar, Stellarium and the LCD: a phone STOP stops the mount and ends the LCD's
priority. The direction pad does nothing while the banner shows. An Iris run that needs the mount (the automatic alignment,
Centre on target, the Frame nudges, a guide calibration) ends with "stopped: the mount's LCD is in use" and does not send
a STOP, so the LCD's move goes on; guiding only pauses and resumes after the settle time. The banner goes when the move
ends. A Centre after an LCD GoTo (camera behind an eyepiece) is not refused.

## Screen stays on

While a long job runs (an imaging session, a dark run, an update, a catalog upload or a file upload) the page asks the
browser to keep the screen on, and lets go when the job ends. If you leave the page or lock the phone the browser drops
it; it is asked again when the page shows. This needs HTTPS and a browser that has it (current Safari, Chrome and
Firefox do); where it is missing nothing breaks, the screen just sleeps as usual.

## Phone icon

The page is a bookmark with an icon, not an installed app. iPhone: open it in
Safari, Share, **Add to Home Screen** (Safari's own menu item). Android: in Chrome, ⋮, **Add to home screen** (Chrome's).
The page calls it **Phone icon** (Settings > Update).
