# Drive LCD Guide

OAFE Drive, the mount controller firmware, draws its own screens on the stock Ender-3 LCD. The LCD (128x64 pixels, a knob with a click, a buzzer) runs the mount with no phone at all: tracking,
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
- [Level (MPU-6050)](#level-mpu-6050)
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
  STOP: every motor halts, tracking included. The footer then shows `click: STOP`.
- Turning the knob does nothing during motion, except on the Adjust screen.
- **Point and Track here stay locked** until both the date and the time are set since the board booted (the Drive has
  no clock battery). The menu tags them `(time)`.
- **GoTo refuses** targets below the minimum altitude or within 15° of the Sun. GoTos from the phone and Stellarium get
  the same checks.
- A driver fault stops everything and shows the fault page.

## Status screen

![Status, tracking](images/lcd-status-tracking.png)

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
| ![Idle](images/lcd-status-idle.png) | ![GoTo](images/lcd-status-goto.png) | ![No clock](images/lcd-status-no-clock.png) | ![Low](images/lcd-status-low.png) |

- **SET DATE & TIME** (or SET DATE, SET TIME): the board has no clock since it booted. Click the bar to go straight to
  the date editor, then the time editor. The phone sets the clock by itself when it connects.
- **BELOW MIN ALT**: the mount tracks something that has sunk below the minimum altitude (Settings > Min alt). Three
  beeps when it starts; it clears 1° above the limit.
- **NOT SAVED YET**: only on a board without an I2C EEPROM (settings in flash): a setting changed while the mount moves
  or tracks is written once it stands still. Cutting the power before that loses the change. The phone page shows the
  same note.

## Main menu

| Idle | Tracking | No clock | Moving |
| --- | --- | --- | --- |
| ![Menu](images/lcd-menu.png) | ![Menu tracking](images/lcd-menu-tracking.png) | ![Menu locked](images/lcd-menu-locked.png) | ![Menu moving](images/lcd-menu-moving.png) |

| Row | What it does |
| --- | --- |
| **Track here** / **Stop tracking** / **STOP** | Starts sidereal tracking where the mount points, stops it, or (while anything moves) stops everything. |
| **Point** | Type RA and Dec, then GO (GoTo) or SYNC. |
| **Adjust** | Move one axis by fixed steps; set home; go home. |
| **Settings** | Clock and site, language, minimum altitude, beep, supply, network, drivers, level, motors. |

A dotted underline means the row is locked; clicking it shows why (`Set date+time first`). Hold goes back to Status.

## Point (GoTo and Sync)

Point opens with the last target (or where the mount points now) and walks through RA, then Dec, then a confirm screen.

| RA editor | Dec editor |
| --- | --- |
| ![Point RA](images/lcd-point-ra.png) | ![Point Dec](images/lcd-point-dec.png) |

The editors show the value in big digits with the selected group inverted, the group number (`1/3`) top right and the
group's name under it (`hours`, `sign +/-`, `degrees`, ...). Turn changes the group, click goes to the next group,
hold goes back. RA and Dec are **of date (JNow)**, as the phone shows them.

| Confirm, GO selected | Confirm, SYNC selected | Refused |
| --- | --- | --- |
| ![Confirm GO](images/lcd-point-confirm-go.png) | ![Confirm SYNC](images/lcd-point-confirm-sync.png) | ![Refused](images/lcd-point-refused.png) |

- **Confirm**: the target, then for GO its altitude, azimuth and distance from the Sun (`Sun149` = 149°), for SYNC the
  move it would make (`Move dRA+0:02 dDE+0°`; a frame `BIG JUMP - CHECK` above 5°). Turn picks **GO** or **SYNC**;
  the click is armed 0.6 s after the screen appears (`CLICK = GO`). Hold cancels.
- **GO** slews there and tracks on arrival (`ARRIVED`, two beeps). **SYNC** tells the mount it points there now; it
  does not move.
- **Refused**: `BELOW HORIZON` (with the altitude and the minimum), `TOO CLOSE TO SUN` (within 15°) or
  `INVALID INPUT`. Click goes back to the RA editor with the values kept.

## Adjust (step moves and home)

![Adjust](images/lcd-adjust.png)

| Line | Meaning |
| --- | --- |
| Header right | The selected axis. |
| `Pos 1234` | The axis position in motor steps from its home. |
| `Step 1000 = 1.13°` | One knob detent moves this many steps, and what that is in degrees (arc-seconds when tiny). |
| `RA DEC AZ ALT FOCUS` | The fitted axes; the selected one inverted. AZ, ALT and FOCUS show only when configured. |

**Turn** moves the selected axis by one step size per detent (the mount must not be busy with a GoTo, park or home). An
RA step that would pass the RA ring end (Settings > Motors > RA Ring end) does not move (error beep); a step back inside
always does.
**Click** picks the next axis; after the last axis comes an **OPTIONS** stop; click there opens the options. **Hold**
goes back to the menu. A click while a step move runs stops it and stays on Adjust.

| ALT selected | Options stop |
| --- | --- |
| ![Adjust ALT](images/lcd-adjust-alt.png) | ![Options stop](images/lcd-adjust-options-stop.png) |

### Adjust options

| Top | Bottom | Set home confirm |
| --- | --- | --- |
| ![Options](images/lcd-adjust-options.png) | ![Options 2](images/lcd-adjust-options-2.png) | ![Set home](images/lcd-adjust-sethome.png) |

| Row | What it does |
| --- | --- |
| **Axis: RA** | The axis the rows below act on; starts on the axis you last moved. Click picks the next one. |
| **Step** | Step size of that axis per detent. RA and DEC: 10, 100, 1000, 10000, 50000; AZ and ALT: 100, 1000, 10000, 60000, 300000; Focus: 1, 10, 100, 1000, 10000. Default the middle one. |
| **Sync on target** | Tells the mount it points exactly at the last Point (or phone) target. Use it after centring by hand. |
| **Set RA home** (the Axis row's axis) | That axis's position now becomes its home (zero). Only while idle; asks first. |
| **Set home all** | Every axis's position now becomes home. AZ and ALT keep it across power cycles; the Drive's own focus until the next boot; the Link's focus keeps its zero (set only by Set Focus home) across power cycles. |
| **Go home** | Moves every axis back to home. |
| **Back** | Back to Adjust. |

Use Adjust to line the mount up with the OAE marks, then set home. It works before the date and time are set.

## Settings

| Top | Bottom |
| --- | --- |
| ![Settings](images/lcd-settings.png) | ![Settings 2](images/lcd-settings-2.png) |

| Row | Values | What it does |
| --- | --- | --- |
| **Setup** | | Date, time, UTC offset, latitude, polar altitude, longitude. |
| **Dil/Lang** | English, Türkçe | LCD language (the phone page has its own). A click switches. |
| **Min alt** | -10 to 30°, default 0° | GoTos below this altitude are refused; tracking below it shows BELOW MIN ALT. Click opens an editor. |
| **Beep** | On, Off | Click ticks. Safety beeps (fault, arrival, low) always sound. |
| **Supply** | Auto, 12, 15, 20, 24 V | The motor supply: sets the TMC2209 starting values and caps slew speed (70 % on 12 V, 87.5 % on 15 V). The row shows the applied and measured voltage (`Auto 15 15.1`). See [Supply Sense](Supply-Sense). |
| **Network** | | What the OAFE Link (ESP32) reports; Own WiFi. |
| **Drivers** | | Checks the four TMC2209 drivers. |
| **Level** | | The MPU-6050 page (only when built with it and Settings > System > MPU-6050 is On; the sensor is an optional add-on). |
| **Motors** | | Currents, speeds, steps, backlash and the software limits per motor (RA: limit L / R, track limit, ring end in hours; DEC: limit up / down in degrees). |
| **System** | | Start track (at power-on), Knob invert, MPU-6050 (use the optional sensor), then the firmware: `Drive <version>`, the board, **Official build** or **Custom build**. |

Language, minimum altitude, beep, supply, Own WiFi and every Motors and System row are kept across power cycles and
firmware updates; the date and time are not (no clock battery). At power-on (and after the reset button or an update)
the LCD shows a boot splash for 3 s: OAFE, the version, the board and Official build / Custom build; after an unplanned
reset (watchdog) it goes straight to the REBOOTED page. Official images offer five LCD languages (English, Türkçe,
Français, Deutsch, Español).

![Min alt editor](images/lcd-edit-minalt.png)

## Setup: date, time, site

| Top | Bottom |
| --- | --- |
| ![Setup](images/lcd-setup.png) | ![Setup 2](images/lcd-setup-2.png) |

| Row | What it is |
| --- | --- |
| **Date** | Today's date, local (`----------` until set). |
| **Time** | Local time (`--:--:--` until set). |
| **UTC offset** | Hours between local time and UTC (`+3`), -12 to +14. |
| **Latitude** | Site latitude, degrees and arc-minutes, N or S. |
| **Polar alt** | Read-only: the latitude without its sign. Set the mount's polar axis to this elevation. |
| **Longitude** | Site longitude, degrees and arc-minutes, E or W. |

Each row opens its editor:

| Date | Time | UTC offset |
| --- | --- | --- |
| ![Date](images/lcd-edit-date.png) | ![Time](images/lcd-edit-time.png) | ![UTC](images/lcd-edit-utc.png) |

| Latitude | Longitude | After a Sync |
| --- | --- | --- |
| ![Latitude](images/lcd-edit-lat.png) | ![Longitude](images/lcd-edit-lon.png) | ![Clears Sync](images/lcd-clears-sync.png) |

Changing the date, time, UTC offset or longitude after a Sync asks **Clears Sync. Sure?** first (click = yes, hold =
cancel): the Sync is no longer valid then. The phone sets all of this for you when it connects.

## Network

| Own WiFi | On a phone hotspot | No Link |
| --- | --- | --- |
| ![Network](images/lcd-network.png) | ![Network hotspot](images/lcd-network-hotspot.png) | ![No Link](images/lcd-network-none.png) |

| Line | Meaning |
| --- | --- |
| **Mode** | `Own WiFi` (its own access point), `Hotspot` (joined to a phone hotspot), `Connecting`, `Off`, or `No bridge` when the Link has been silent for 5 s. |
| Second line | The WiFi name. |
| **IP** | The Link's address (`192.168.4.1` on its own WiFi). |
| **Clients** | Phones on its own WiFi; in Hotspot mode also the signal (dBm, closer to 0 is stronger). |
| **Own WiFi** (bottom bar) | Click to change: **On** (default: the Link's own access point always up), **Auto** (own access point only when no saved hotspot shows up within about 20 s), **Off** (phone hotspot only). |

## Drivers

![Drivers](images/lcd-drivers.png)

Click runs a check of the RA, DEC, AZ and ALT TMC2209 drivers: each axis makes a short out-and-back move (about 3 s a
leg) while the board reads its driver. Any click stops it. Turn moves between the rows.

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

## Level (MPU-6050)

The MPU-6050 is an **optional add-on**. Without one (or with Settings > System > MPU-6050 Off) this page is not
shown, or its runs are greyed out with `No sensor`; no fault page appears. Home by hand: Adjust > Options > Set home.

| Top | Bottom | Calibrate |
| --- | --- | --- |
| ![Level](images/lcd-level.png) | ![Level 2](images/lcd-level-2.png) | ![Calibrate](images/lcd-level-calibrate.png) |

The header right shows the run going (`Homing RA`, `Levelling`, `Homing DEC`) or the last outcome: `OK`, `Done`,
`Stopped`, `No sensor`, `Timeout`, `No move`, `Busy`, `Home RA 1st`, `Out of range`, `Calibrate 1st`, `No DEC sensor`.

| Row | What it does |
| --- | --- |
| **Home+level** | The startup sequence: Home RA, then Home DEC (with the DEC sensor), then Level ALT. Mount idle. |
| **Level ALT** `41.02°` | Moves ALT until the polar axis stands at the polar altitude (the latitude without its sign). Shows the polar-axis elevation now. RA must be home. |
| **Home RA** `-0.4°` | Turns RA until the sensor reads home (counterweight down). Shows the RA angle from home now. |
| **Calibrate** | Once, with RA at the home mark: type the real polar-axis elevation measured another way (inclinometer, phone level app). Home RA and Level ALT are refused until this is done. |
| **Tolerance** | How close Level ALT and Home RA must get, 0.05 to 1.00°, default 0.10°. |
| **ALT offset** | Trim added by the calibration, -20 to +20°. |
| **RA zero** | The angle the sensor reads at RA home, set by the calibration. |
| **Home DEC** | Moves DEC to the pole (optional second sensor at 0x69). |
| **Calibrate DEC** | Once: RA at home, telescope along the polar axis; tells the DEC sensor this is the pole. |
| **DEC zero** | The DEC sensor's zero, set by Calibrate DEC. |

A run is stopped by any click, as every motion is.

## Motors

| Motors | RA rows | RA rows (end) |
| --- | --- | --- |
| ![Motors](images/lcd-motors.png) | ![RA](images/lcd-motor-ra.png) | ![RA 2](images/lcd-motor-ra-2.png) |

| Editing a number | ALT rows | RA limits |
| --- | --- | --- |
| ![Editing](images/lcd-motor-ra-edit.png) | ![ALT](images/lcd-motor-alt.png) | ![RA limits](images/lcd-motor-ra-limits.png) |

Pick a motor (RA, DEC, AZ, ALT), then its rows. A click on a choice row switches it; a click on a number row starts an
edit (`>` before the value): turn changes it, click saves, hold cancels. Changes apply at once and are stored. The rows
are locked (dotted) while the mount tracks or moves; Backlash and the limits can change while tracking.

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

All of these are your setup, stored on the board: a firmware update keeps them (the build's values are only the
first-boot defaults, [Configuration](Configuration#setup-stored-on-the-board-kept-across-updates)).

Ranges and defaults: [Field Reference](Field-Reference#lcd-and-board-settings). Measuring backlash:
[Troubleshooting](Troubleshooting#measuring-backlash).

## System

| Boot splash | System |
| --- | --- |
| ![Splash](images/lcd-splash.png) | ![System](images/lcd-system.png) |

At power-on the LCD shows OAFE, the version, the board and **Official build** (a signed release image) or **Custom
build** (your own compile: it updates only with the installer) for 3 s. Settings > System:

| Row | What it is |
| --- | --- |
| **Start track** | Start tracking at power-on. |
| **Knob invert** | Reverses the knob. |
| **MPU-6050** | Use the optional level sensor (not shown in a build without it). Off: no Level page, nothing faults. |
| `Drive 0.16.0`, board, build | The firmware: version, board, Official build / Custom build. |

## Warnings, faults and the screen saver

| Rebooted | Fault | Screen saver |
| --- | --- | --- |
| ![Rebooted](images/lcd-rebooted.png) | ![Fault](images/lcd-fault.png) | ![Saver](images/lcd-saver.png) |

- **Rebooted**: the board restarted unplanned (power dip): the date and time are lost. Click to set them.
- **Fault**: `RA DRIVER FAULT`, `DEC DRIVER FAULT`, `ALT DRIVER FAULT`, `DRIVER FAULT` or `MOUNT FAULT`. All motors
  are stopped; click acknowledges. Motion rows stay locked while the fault lasts; Stop tracking and Settings stay live.
  Run Settings > Drivers to see which coil.
- **Screen saver**: after 2 minutes without input while idle or tracking: big clock, state and position (or the active
  warning). The first turn or click only wakes it.
