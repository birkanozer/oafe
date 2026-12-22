# Motus LCD Guide

OAC Motus (the mount controller) draws its own screens on the stock Ender-3 LCD. The LCD (128x64 pixels, a knob with a click, a buzzer) runs the mount with no phone at all: tracking,
GoTo by coordinates, step moves on every axis, homing, the clock and site, and every setting stored on the board. The
pictures below are the real screens, drawn by the firmware's own UI code (`tools/lcd_render`), in English.

## Contents

- [The knob](#the-knob)
- [Safety rules on every screen](#safety-rules-on-every-screen)
- [Status screen](#status-screen)
- [Main menu](#main-menu)
- [Point (GoTo and Sync)](#point-goto-and-sync)
- [Adjust (step moves and home)](#adjust-step-moves-and-home)
- [Settings](#settings)
- [Setup: date, time, site](#setup-date-time-site)
- [Network](#network)
- [Drivers](#drivers)
- [Motors](#motors)
- [System](#system)
- [Warnings, faults and the screen saver](#warnings-faults-and-the-screen-saver)

## The knob

| Action | What it does |
| --- | --- |
| **Turn** | Moves the cursor, or changes the selected field in an editor. |
| **Click** | Selects. |
| **Hold** (long press) | Goes back one level. In an editor, goes to the previous field (on the first field it cancels). |

The bottom line of every screen says what a click and a hold do there (`click: menu`, `click:next hold:back`, ...).

## Safety rules on every screen

- **Any click or hold stops motion.** While the mount slews, jogs, parks or homes, a click or hold on any screen is
  STOP: every motor halts, tracking included (AZ and ALT at once, RA and DEC within a fraction of a second). The
  footer then shows `click: STOP`.
- Turning the knob does nothing during motion, except on the Adjust screen.
- **Point and Track here stay locked** until the date and time, the site and home are all set since the board booted
  (Motus has no clock battery and keeps no home). The menu tags them with the first one missing: `(time)`, `(site)`
  or `(home)`.
- **GoTo refuses** targets below the minimum altitude or within 15° of the Sun. GoTos from the phone and Stellarium get
  the same checks. A GoTo always takes the side of the meridian flip that keeps RA within the ring end (Settings >
  Motors > RA Ring end); with a ring end under 6 h a target neither side reaches does not start: error beep and
  "Past the limit" (the phone: "Invalid target").
- **The LCD has priority.** While a move you started here runs (a GoTo, Go home, an Adjust step move, the driver
  check or the load check), the phone, Stellarium and runs from OAC Iris (the camera module) cannot start or steer motion: the phone shows "The mount's LCD is
  in use" and a GoTo from it answers `1LCD in use`. A phone STOP and every other STOP still work: a phone STOP stops the mount and ends
  the priority. The phone's direction pad does nothing during an LCD move. The priority ends when the move ends or at a
  STOP (the LCD's or the phone's). Tracking and the Focus page are not moves here.
- A driver fault stops everything and shows the fault page.

## Status screen

![Status, tracking](images/lcd-02-status-00-tracking.png)

The screen the LCD starts on.

| Line | Meaning |
| --- | --- |
| Header left | What the mount does: `IDLE`, `TRACKING`, `GOTO`, `JOGGING`, `PARKING`, `HOMING`, `PARKED`, `FAULT`, or for a moment `SYNCED`, `HOME SET`, `ARRIVED`, `STOPPED`. |
| Header right | Local time (`--:--:--` until it is set). A `!` after it means a warning is active. |
| `RA 05:35:17 HA-00:37` | Where the mount points: right ascension (hours:minutes:seconds, of date) and hour angle (time from the meridian; minus = east of it, still rising). |
| `DE -05°23'28"` | Declination (degrees, arc-minutes, arc-seconds). |
| `Alt +43°  Az 167°` | Altitude above the horizon and azimuth (compass direction, 0 = north, 90 = east) of that point from your site. |
| `LST 04:58:02 UTC+3` | Local sidereal time (the RA on the meridian now) and the time zone. |
| Bottom | `click: menu`, or the active warning as a bar. |

During a GoTo the LST line shows the target instead (`> 18:36:56 +38°47'`); while parking or homing it shows
`> park position` or `> home position`.

| Idle | GoTo | No clock | Below minimum altitude |
| --- | --- | --- | --- |
| ![Idle](images/lcd-02-status-01-idle.png) | ![GoTo](images/lcd-02-status-02-goto.png) | ![No clock](images/lcd-02-status-03-no-clock.png) | ![Low](images/lcd-02-status-07-low.png) |

- **SET DATE & TIME** (or SET DATE, SET TIME): the board has no clock since it booted. Click the bar to go straight to
  the date editor, then the time editor. The phone sets the clock by itself when it connects, and so does Iris when
  it is on a hotspot with internet (a few seconds after **Connecting to Iris**).
- **SET SITE**: the site was not sent since power-up (the stored one loads but does not count). Click the bar: the
  latitude editor opens on the stored value with the cursor on N/S, click once, then the longitude the same way; both
  are applied together. On a board that never stored a site (it loads the firmware's 45N/100E default) both editors
  open on their first field instead: type the real site field by field. Hold goes back to change a field; on the latitude's first field it opens the menu without
  applying anything. The phone's Use phone location or Use typed site does it too.
- **SET HOME**: home is not set on every axis since power-up (with Iris connected Focus counts too). Click the bar to
  open Adjust: line the mount up with the OAE marks, then Set home in the options.
- The bars come in this order: a fault, `REBOOTED - SET TIME`, `SET DATE & TIME`, `SET SITE`, `SET HOME`, then
  `BELOW MIN ALT` and `NOT SAVED YET`.

| SET SITE | Its latitude editor | SET HOME |
| --- | --- | --- |
| ![SET SITE](images/lcd-02-status-04-set-site.png) | ![Site editor](images/lcd-02-status-05-edit-site.png) | ![SET HOME](images/lcd-02-status-06-set-home.png) |

- **BELOW MIN ALT**: the mount tracks something that has sunk below the minimum altitude (Settings > Min alt). Three
  beeps when it starts; it clears 1° above the limit.
- **NOT SAVED YET**: only on a board without an I2C EEPROM (settings in flash): a setting changed while the mount moves
  or tracks is written once it stands still. Cutting the power before that loses the change. The phone page shows the
  same note.

## Main menu

| Idle (home set) | Home not set | Scrolled to Status |
| --- | --- | --- |
| ![Menu](images/lcd-03-menu-00.png) | ![Menu, Set home](images/lcd-03-menu-04-sethome.png) | ![Menu, Status](images/lcd-03-menu-05-status.png) |

| Tracking | No clock | Moving |
| --- | --- | --- |
| ![Menu tracking](images/lcd-03-menu-01-tracking.png) | ![Menu locked](images/lcd-03-menu-02-locked.png) | ![Menu moving](images/lcd-03-menu-03-moving.png) |

| Row | What it does |
| --- | --- |
| **Track here** / **Stop tracking** / **STOP** | Starts sidereal tracking where the mount points, stops it, or (while anything moves) stops everything. |
| **Point** | Type RA and Dec, then GO (GoTo) or SYNC. |
| **Adjust** | Move one axis by fixed steps; set home; go home. |
| **Set home** / **Go home** | Reads Set home until home is set on every axis since power-up: it opens Adjust (jog to the OAE marks, then Set home in the options). Then it reads Go home: every axis moves back to home. No clock or site needed. |
| **Settings** | Clock and site, language, minimum altitude, beep, supply, network, drivers, motors, system. |
| **Status** | Back to the status screen (as a hold does). |

Six rows: five show at a time (four over the STOP or message bar), the list scrolls. A dotted underline means the row is
locked; clicking it shows why: `Set date+time first`, `Set the site first` or `Set home first`. Track here and Point
wait for all three after every power-up. While anything moves only STOP, Settings and Status are live (any click is STOP
anyway); a fault locks Point, Adjust and Set home / Go home. Hold goes back to Status.

## Point (GoTo and Sync)

Point opens with the last target (or where the mount points now) and walks through RA, then Dec, then a confirm screen.

| RA editor | Dec editor |
| --- | --- |
| ![Point RA](images/lcd-04-point-01-ra.png) | ![Point Dec](images/lcd-04-point-02-dec.png) |

The editors show the value in big digits with the selected group inverted, the group number (`1/3`) top right and the
group's name under it (`hours`, `sign +/-`, `degrees`, ...). Turn changes the group, click goes to the next group,
hold goes back. RA and Dec are **of date (JNow)**, as the phone shows them.

| Confirm, GO selected | Confirm, SYNC selected | Refused |
| --- | --- | --- |
| ![Confirm GO](images/lcd-04-point-03-confirm-go.png) | ![Confirm SYNC](images/lcd-04-point-04-confirm-sync.png) | ![Refused](images/lcd-04-point-05-refused.png) |

- **Confirm**: the target, then for GO its altitude, azimuth and distance from the Sun (`Sun149` = 149°), for SYNC the
  move it would make (`Move dRA+0:02 dDE+0°`; a frame `BIG JUMP - CHECK` above 5°). Turn picks **GO** or **SYNC**;
  the click is armed 0.6 s after the screen appears (`CLICK = GO`). Hold cancels.
- **GO** slews there and tracks on arrival (`ARRIVED`, two beeps). **SYNC** tells the mount it points there now; it
  does not move.
- **Refused**: `BELOW HORIZON` (with the altitude and the minimum), `TOO CLOSE TO SUN` (within 15°) or
  `INVALID INPUT`. Click goes back to the RA editor with the values kept.

## Adjust (step moves and home)

![Adjust](images/lcd-05-adjust-00.png)

| Line | Meaning |
| --- | --- |
| Header right | The selected axis. |
| `Pos 1234` | The axis position in motor steps from its home. RA counts + east (the direction RA increases, as the phone's RA +), so it rises while RA + turns. |
| `Step 2'` | One knob detent moves the axis this far: an angle (`5"`, `2'`, `1°`), Focus in mm of drawtube (`0.5 mm`). |
| `RA DEC AZ ALT FOCUS ≡` | The axes in use, then the options cell `≡`. AZ and ALT show only when configured, FOCUS only while Iris reports its focus motor (or Motus drives its own). |

The page works in three states, and the footer says which. The inverted part is what the knob acts on.

| State | Turn | Click | Hold | Footer |
| --- | --- | --- | --- | --- |
| **Axes** (the page opens here, on the axis you last selected): the strip's cell is inverted | Moves the cursor over the axes and the options cell, both ways, stopping at the ends. No motor moves. | On an axis: Step. On `≡`: the options. | Main menu | `click:pick hold:menu` |
| **Step**: the `Step` line is inverted | Changes that axis's step size, stopping at the ends of its list. | Move | Axes | `click:move hold:axes` |
| **Move**: the `Pos` line is inverted | Moves the axis, one step size per detent. | Step | Axes | `click:step hold:axes` |

So it takes two clicks before the first move, and a touched knob never moves the mount when the page opens. Each axis keeps its
own step size.

In Move, **turn** moves the selected axis by one step size per detent (the mount must not be busy with a GoTo, park or home). RA
and DEC moves of 2' or less run at the fine microstepping (the tracking / guide microsteps), so even 5" is a real move
(about 40 steps instead of 1). Focus sizes in mm use Iris's focus settings (phone: Adjust > Focus > Advanced; 819.2
half steps per mm until set). An RA step that would pass the RA ring end (Settings > Motors > RA Ring end) does not move (error beep); a step back inside
always does. An AZ or ALT step whose target would pass that axis's **Limit** (Settings > Motors > AZ / ALT, default 5° each
way from home) does not move either: error beep and "Past the limit" in the footer; a step back toward home always moves.
A click or a hold while a motor runs is STOP, in every state, and the page stays where it was. If Iris goes quiet while
FOCUS is selected (in any state), the page returns to Axes with the cursor on `≡`.

| Axes, ALT | Axes, options cell | Step | Move |
| --- | --- | --- | --- |
| ![Adjust ALT](images/lcd-05-adjust-01-alt.png) | ![Options cell](images/lcd-05-adjust-02-options-stop.png) | ![Step](images/lcd-05-adjust-06-step.png) | ![Move](images/lcd-05-adjust-07-move.png) |

### Adjust options

| Top | Bottom | Set home confirm |
| --- | --- | --- |
| ![Options](images/lcd-05-adjust-03-options.png) | ![Options 2](images/lcd-05-adjust-04-options-page2.png) | ![Set home](images/lcd-05-adjust-05-sethome.png) |

| Row | What it does |
| --- | --- |
| **Axis: RA** | The axis the rows below act on; starts on the axis you last selected. Click picks the next one. |
| **Set RA home** (the Axis row's axis) | That axis's position now becomes its home (zero). Only while idle; asks first. |
| **Set home all** | Every axis's position now becomes home. Home counts until the power goes off: set it again after every power-up (Track here, Point and Go home wait for it). AZ and ALT keep their counters meanwhile (their limits count from the last home); Iris's focus keeps its zero (set only by Set Focus home, or by the phone's Set zero). |
| **Go home** | Moves every axis back to home. Locked until home is set on every axis since power-up (no clock or site needed). |
| **Back** | Back to Adjust (Axes, the cursor on `≡`); so does a hold, and so does Set home. |

The step sizes (Step state): RA and DEC 5" 30" 2' 10' 1° 10°; AZ and ALT 1" 10" 1' 10' 1° 2°; Focus 0.1 0.5 1 2 5 mm. Default the third
one (RA/DEC 2', AZ/ALT 1', Focus 1 mm).

To sync on a star after centring it by hand, use Point > SYNC (or the phone's sync).

Use Adjust to line the mount up with the OAE marks, then set home. It works before the date and time are set.

## Settings

| Top | Bottom |
| --- | --- |
| ![Settings](images/lcd-06-settings-00.png) | ![Settings 2](images/lcd-06-settings-01-page2.png) |

| Row | Values | What it does |
| --- | --- | --- |
| **Setup** | | Date, time, UTC offset, latitude, polar altitude, longitude. |
| **Dil/Lang** | English, Türkçe | LCD language (the phone page has its own). A click switches. |
| **Min alt** | -10 to 30°, default 0° | GoTos below this altitude are refused; tracking below it shows BELOW MIN ALT. Click opens an editor. |
| **Beep** | On, Off | Click ticks. Safety beeps (fault, arrival, low) always sound. |
| **Supply** | Auto, 12, 15, 20, 24 V | The motor supply: sets the TMC2209 starting values and caps slew speed (70 % on 12 V, 87.5 % on 15 V). The row shows the applied and measured voltage (`Auto 15 15.1`). See [Supply Sense](Supply-Sense). |
| **Network** | | What Iris (ESP32) reports; Own WiFi; the saved networks (join one). |
| **Drivers** | | Checks the four TMC2209 drivers; the RA and DEC load check and its baseline. |
| **Motors** | | Currents, speeds, steps, backlash and the software limits per motor (RA: limit L / R, track limit, ring end in hours; DEC: limit up / down in degrees; AZ and ALT: one limit in degrees). |
| **System** | | Start track (once setup is ready), Knob invert, Iris's update channel, then the firmware: `Motus <version>`, the board, **Official build** or **Custom build**. |

Language, minimum altitude, beep, supply, Own WiFi and every Motors and System row are kept across power cycles and
firmware updates; the date and time are not (no clock battery). At power-on (and after the reset button or an update)
the LCD shows a boot splash for 3 s: OAC, the version, the board and Official build / Custom build, then
**Connecting to Iris** until Iris answers (15 s at most; any input skips it; with no Iris the status screen follows as
before); after an unplanned reset (watchdog) it goes straight to the REBOOTED page, with neither. Official images offer five LCD languages (English, Türkçe,
Français, Deutsch, Español).

![Min alt editor](images/lcd-06-settings-10-edit-minalt.png)

## Setup: date, time, site

| Top | Bottom |
| --- | --- |
| ![Setup](images/lcd-06-settings-02-setup.png) | ![Setup 2](images/lcd-06-settings-03-setup-page2.png) |

| Row | What it is |
| --- | --- |
| **Date** | Today's date, local (`----------` until set). |
| **Time** | Local time (`--:--:--` until set). |
| **UTC offset** | Hours between local time and UTC (`+3`), -12 to +14. |
| **Latitude** | Site latitude, degrees and arc-minutes, N or S. |
| **Polar alt** | Read-only: the latitude without its sign. Set the mount's polar axis to this elevation. |
| **Longitude** | Site longitude, degrees and arc-minutes, E or W. |

The stored site loads at every power-up, but GoTo, tracking and Sync wait until both Latitude and Longitude are set or confirmed again (the status screen's SET SITE bar does both in two clicks, field by field on a board that never stored one; or open each here and click through) or the phone sends the site.

Each row opens its editor:

| Date | Time | UTC offset |
| --- | --- | --- |
| ![Date](images/lcd-06-settings-04-edit-date.png) | ![Time](images/lcd-06-settings-05-edit-time.png) | ![UTC](images/lcd-06-settings-06-edit-utc.png) |

| Latitude | Longitude | After a Sync |
| --- | --- | --- |
| ![Latitude](images/lcd-06-settings-08-edit-lat.png) | ![Longitude](images/lcd-06-settings-09-edit-lon.png) | ![Clears Sync](images/lcd-06-settings-07-clears-sync.png) |

Changing the date, time, UTC offset or longitude after a Sync asks **Clears Sync. Sure?** first (click = yes, hold =
cancel): the Sync is no longer valid then. The phone sets all of this for you when it connects.

A Sync, Set home, the site or clock settings above, the motor steps and any ALT or AZ move also clear the [Pointing Model](Pointing-Model) (the phone's GoTo correction); a STOP does not. It fits itself again from the next plate solves.

## Network

| Own WiFi | On a phone hotspot | No Iris |
| --- | --- | --- |
| ![Network](images/lcd-06-settings-11-network.png) | ![Network hotspot](images/lcd-06-settings-12-network-hotspot.png) | ![No Iris](images/lcd-06-settings-13-network-none.png) |

| Line | Meaning |
| --- | --- |
| **Mode** | `Own WiFi` (its own access point), `Hotspot` (joined to a phone hotspot), `Connecting`, `Off`, or `No Iris` when Iris has been silent for 5 s. |
| Second line | The WiFi name. |
| **IP** | Iris's address (`192.168.4.1` on its own WiFi). |
| **Clients** | Phones on its own WiFi; in Hotspot mode also the signal (dBm, closer to 0 is stronger). |
| **Own WiFi** (bottom bar) | Click to change: **Auto** (default since v0.20: hotspot first, the own access point only when no saved hotspot links within about 20 s, and it goes down again when one does), **On** (Iris's own access point always up), **Off** (phone hotspot only). A choice you stored before v0.20 is kept. |
| **Saved networks** (bottom bar) | Turn the knob right for it (left goes back to Own WiFi): the number of hotspots saved on Iris. Click for the list. |

| Saved networks bar | The list |
| --- | --- |
| ![Saved networks](images/lcd-06-settings-14-network-saved.png) | ![Saved list](images/lcd-06-settings-15-network-saved-list.png) |

The list shows the hotspots saved on Iris, in its join order (`*` marks the one it is on). Click a name to join it:
**Join asked** shows, the network moves to the top of Iris's list, and Iris switches to it at its next round,
once the mount rests and no session, download or update runs (within a minute; with Own WiFi On not while a phone is
on its own WiFi), trying that network first. Your phone may have to rejoin Iris on the new network. Add, rename or remove hotspots on
the phone (Settings > Network) or the USB console ([Advanced Usage](Advanced-Usage)); passwords never reach the LCD. With no Iris
(or an Iris older than this Motus) the bar does not move to Saved networks; if Iris stops reporting while it shows
there, it reads `Saved networks: -` and a click only says **No Iris** (or **Iris too old**). Hold goes back.

## Drivers

| Drivers | Load check rows |
| --- | --- |
| ![Drivers](images/lcd-06-settings-16-drivers.png) | ![Drivers, end](images/lcd-06-settings-17-drivers-page2.png) |

A click on an axis row runs a check of the RA, DEC, AZ and ALT TMC2209 drivers: each axis makes a short out-and-back move (about 3 s a
leg) while the board reads its driver. Any click stops it. Turn moves between the rows. During the check the motors
run in spreadCycle at 50 full steps a second, so AZ and ALT are much louder than in normal (stealthChop) use: that is
expected, not a fault. The phone (Settings > Mount > Drivers) and a PC (`:XCD0#` to `:XCD4#` over TCP :4030) read the
same results.

| Result | Meaning |
| --- | --- |
| `--` | Not checked yet. |
| `none` | Axis not fitted. |
| `test` | Being checked now. |
| `OK` | Driver answers and both coils carry current. |
| `No UART` | The driver does not answer on its UART pin. |
| `No data` | No valid status samples. |
| `Hot` / `Overtemp` | Temperature pre-warning / shut down. |
| `Open A`, `Open B`, `Open A+B` | No current in that coil: broken wire, bad crimp, open winding, or a coil not on its two pins. |
| `Short A`, `Short B` | That coil's output is shorted to ground or the supply. |
| `Reset` | The driver lost its settings since boot (supply dip); the axis is not moved. Stays until reboot. |
| `Drv err` | The driver reported an error. Stays until reboot. |

The footer shows the selected axis's samples: `A 0% B 0% n60 G0` = share of samples with coil A / coil B open, the
number of valid samples, and the driver's GSTAT bits. A crossed coil pair can still read OK (the motor only shakes):
check the pairs by continuity ([Hardware](Hardware)).

### Load check (experimental)

| Before a run | Running | Result | Save as baseline |
| --- | --- | --- | --- |
| ![Load check](images/lcd-06-settings-18-load-check.png) | ![Running](images/lcd-06-settings-19-load-running.png) | ![Result](images/lcd-06-settings-20-load-result.png) | ![Save](images/lcd-06-settings-21-load-save.png) |

It measures how hard the RA and DEC motors work, to find a belt that is too tight or too loose, or something that binds.
**Load check** opens its page and a click there runs it: RA, then DEC, each turns about 2° out and back at one slow speed
(about 20 s), from idle or tracking; tracking is caught up afterwards. Any click stops it, and a STOP leaves tracking off.
Any other motion ends it too (a turn on Adjust > Move during a check the phone started, say). The limits are not
proven on a mount yet: do not change a belt on one run. Run it again, and check the belt by hand.

After a run, turn switches between RA and DEC. Each page shows the verdict, then for the + and - direction the load
against the saved baseline (`+26%` = 26 % more load) or, where the load is not compared, the driver's own count (higher is
lighter).

| Verdict | Meaning |
| --- | --- |
| `normal` | Within 20 % of the baseline. |
| `high load` | Over 20 % more: may be too tight, or something binds. |
| `low load` | Over 20 % less: may be too loose, or lighter after a rebalance. |
| `near stall` | Very high load, close to losing steps. |
| `no baseline` | None saved yet. |
| `other supply` | The baseline was saved at another supply voltage. |
| `profile only` | Home was not set since power-on, or the run did not start within 5° of it: the load is not judged. |

With home set and RA 60° to 120° from home (for DEC also the tube within 30° of horizontal), the page shows the balance:
`balanced`, or `+ lifts heavy side` / `- lifts heavy side` (the direction with more load is the one that lifts the heavy
side). A cancelled run says why in the bottom line: `stopped`, `other motion`, `timed out`, `at a limit` or
`driver / no data`. With a driver fault a click shows the fault's name instead; `Check refused` means the mount did not
start it for another reason: it is parked, or there is no TMC2209 UART driver on RA or DEC.

**Save as baseline** asks first, then keeps the last run's readings as what later checks are compared with (the **Load +**
and **Load -** rows under Motors). It is dotted, and answers `Nothing to save`, unless the last run finished, started at
home, and was not near stall, with no factory reset and no Current, Steps or Invert change of RA or DEC since. If another
run ends while the question stands, nothing is saved and that run is shown.

## Motors

| Motors | RA rows | RA rows (end) |
| --- | --- | --- |
| ![Motors](images/lcd-06-settings-22-motors.png) | ![RA](images/lcd-06-settings-23-motor-ra.png) | ![RA 2](images/lcd-06-settings-25-motor-ra-page2.png) |

| Editing a number | ALT rows | RA limits |
| --- | --- | --- |
| ![Editing](images/lcd-06-settings-24-motor-ra-edit.png) | ![ALT](images/lcd-06-settings-27-motor-alt.png) | ![RA limits](images/lcd-06-settings-26-motor-ra-limits.png) |

Pick a motor (RA, DEC, AZ, ALT), then its rows. A click on a choice row switches it; a click on a number row starts an
edit (`>` before the value): turn changes it, click saves, hold cancels. Changes apply at once and are stored. The rows
are locked (dotted) while the mount tracks or moves; Backlash, the limits and the load rows can change while tracking.

| Row | Unit | What it is |
| --- | --- | --- |
| **Steps** (RA, DEC) | st/deg | Motor steps per degree of the axis (slew microstepping). RA in tenths. |
| **Current** | mA | Run current (RMS). Can only go down from the configured (rated) value. Turn steps 10 mA. |
| **Hold** | % | Standstill current as a share of the run current. |
| **Mode** | | **Stealth** (stealthChop: quiet; spreadCycle only when moving fast) or **Spread** (spreadCycle always: more torque). |
| **Invert** | | Reverses the motor direction. |
| **Speed** | st/s | Maximum slew speed. |
| **Accel** | st/s² | Acceleration. |
| **Backlash** | st | Gear slack turned through first, uncounted, on every reversal, so positions stay true. 0 = off. |
| **Limit L**, **Limit R** (RA) | h | Software limits on either side of home (`RA_LIMIT_LEFT` / `RA_LIMIT_RIGHT`; which one is east depends on the hemisphere): where a GoTo flips sides. Turn steps 0.05 h. |
| **Track lim** (RA) | h | How far RA may track past home before tracking stops. |
| **Ring end** (RA) | h | Where the RA ring ends; slews never go past it. |
| **Limit up**, **Limit dn** (DEC) | ° | How far DEC may move up / down from home (the mount's stored limits). |
| **Load +**, **Load -** (RA, DEC) | | The [load check](#load-check-experimental)'s saved baseline, one value per direction; 0 = none. A change of Current, Steps or Invert clears them. |
| **Limit** (AZ, ALT) | ° | How far the axis may move from home, each way (1 to 15, default 5: the OAE's AZ and ALT turn about 5°). A step, `:MAZ`/`:MAL` or the polar loop's correction that would end past it is refused whole; a step back toward home is always taken. It counts from the axis's home, so set home first, and from the counted position: the gear backlash comes on top. |

All of these are your setup, stored on the board: a firmware update keeps them (the build's values are only the
first-boot defaults, [Configuration](Configuration#setup-stored-on-the-board-kept-across-updates)).

Ranges and defaults: [Field Reference](Field-Reference#lcd-and-board-settings). Measuring backlash:
[Troubleshooting](Troubleshooting#measuring-backlash).

## System

| Boot splash | Connecting to Iris | System |
| --- | --- | --- |
| ![Splash](images/lcd-01-boot-01-splash.png) | ![Connecting](images/lcd-01-boot-02-connecting.png) | ![System](images/lcd-06-settings-28-system.png) |

At power-on the LCD shows OAC, the version, the board and **Official build** (a signed release image) or **Custom
build** (your own compile: it updates only with the installer) for 3 s. Then **Connecting to Iris** waits for
Iris (the camera module) to answer: it ends at the first answer, after 15 s, or on any input (a click or the knob). With Iris on a phone
hotspot with internet, the clock arrives by itself a few seconds later and the SET DATE & TIME bar clears (SET SITE and
SET HOME follow); with no Iris the screen goes on to the status screen after 15 s and you set the clock by hand. After a
power-up with Iris already running (a Motus reset), Iris sets the clock again. Settings > System:

| Row | What it is |
| --- | --- |
| **Start track** | Start tracking once, as soon as the date and time, the site and home are set after power-on (if the mount is idle then). |
| **Knob invert** | Reverses the knob. |
| **Updates** | The update channel of Iris (and of Motus's updates through it): **Stable** or **Beta**, as on the phone (Settings > Update). A click switches it. `-` while Iris does not report it: a click says **No Iris**, or **Iris too old** for an Iris older than this Motus. |
| `Motus 0.16.0`, board, build | The firmware: version, board, Official build / Custom build. |

## Warnings, faults and the screen saver

| Rebooted | Fault | Screen saver |
| --- | --- | --- |
| ![Rebooted](images/lcd-02-status-08-rebooted.png) | ![Fault](images/lcd-02-status-09-fault.png) | ![Saver](images/lcd-02-status-10-saver.png) |

- **Rebooted**: the board restarted unplanned (power dip): the date and time are lost. Click to set them.
- **Fault**: `RA DRIVER FAULT`, `DEC DRIVER FAULT`, `ALT DRIVER FAULT`, `DRIVER FAULT` or `MOUNT FAULT`. All motors
  are stopped; click acknowledges. Motion rows stay locked while the fault lasts; Stop tracking and Settings stay live.
  Run Settings > Drivers to see which coil.
- **Screen saver**: after 2 minutes without input while idle or tracking: big clock, state and position (or the active
  warning). The first turn, click or hold wakes it to the status screen and does nothing else (a STOP while moving
  still comes first). Motion started elsewhere (the phone, Stellarium) ends it on the status screen too.
