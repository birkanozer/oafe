# Field Reference

Every field on the phone page and every setting on the board, in one place. The tables between the
`generated` markers are written from the sources by `tools/lcd_render/render.sh` (which runs `tools/wiki_fields.py`):
the settings rows come from the firmware's settings table, the phone page fields from `app/index.html` and the English
help texts in `app/lang/en.js` (the texts behind the **?** buttons). Do not edit them by hand.

Screens with pictures: [Motus LCD Guide](Motus-LCD-Guide) and [Iris and Phone Guide](Iris-and-Phone-Guide).
Camera boxes: [Camera and Imaging](Camera-and-Imaging).

## Contents

- [LCD and board settings](#lcd-and-board-settings)
- [LCD screens](#lcd-screens)
- [Phone page fields](#phone-page-fields)

## LCD and board settings

One table in the OAC Motus (the mount controller) firmware is the single source of these rows: the LCD's Settings, Network, Motors and System
pages and the phone's Settings > Mount and Network pages are generated from it, so the two always match.
Values are stored on the board and kept across power cycles; a factory reset (`:XFR#`) goes back to the defaults. On boards
without an EEPROM chip (flash-emulated: SKR Mini E3 V1.2, Robin Nano V3) a change is written once the mount stands still
and nothing tracks: one made while tracking is lost if the power goes off first ([Supported Boards](Supported-Boards)).

- **Where**: the LCD page (Settings, Settings > Network, Settings > Motors > axis, Settings > System). On the phone:
  Settings > Mount (Settings, System and Motors rows), Settings > Network (Own WiFi). The retired MPU-6050 level rows
  (`lvlalt`, `lvlra`, `lvltol`, `lvldec`, `mpu`) stay in the board's store and are shown nowhere.
- **Range** and **Default** are in the unit shown; the Motors defaults and maxima are the stock OAE example config's
  (a board built with other motor values gets its own). Currents can only go below the configured (rated) value; speeds
  and accelerations up to twice the configured one.
- **st** = motor steps (slew microsteps), **st/s2** = steps per second squared. Motor rows are refused while the mount
  tracks or moves (Backlash also while tracking).
- The phone shows the labels in its own language; the LCD in its build languages.

<!-- generated:lcd-settings -->
| Key | Where | Label (LCD and phone) | Type | Range | Default | Unit | Values | What it does |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `lang` | Settings | Dil/Lang | choice |  | English |  | English, Turkce | Language of the mount's LCD. This page has its own language menu at the top. |
| `minalt` | Settings | Min alt | number | -10 to 30 | 0 | deg |  | The mount refuses GoTos below this height above the horizon, to keep clear of the horizon and obstacles. |
| `beep` | Settings | Beep | on/off |  | On |  | Off, On | The buzzer on the mount's LCD. |
| `supply` | Settings | Supply | choice |  | Auto |  | Auto, 12 V, 15 V, 20 V, 24 V | The supply voltage the mount runs on. Auto reads it where the board can; otherwise pick the voltage of your power supply. |
| `ownwifi` | Network | Own WiFi | choice |  | Auto |  | Auto, On, Off | Iris's own WiFi network. On: always up. Auto: the saved hotspot first, its own WiFi only while none is joined. Off: never. |
| `rasteps` | Motors > RA | RA Steps | number | 100.0 to 999.9 | 881.2 | st/deg |  | Microsteps per degree of the axis: motor steps times microstepping times gear ratio, divided by 360. A wrong value makes GoTo miss. |
| `racur` | Motors > RA | RA Current | number | 100 to 707 | 707 | mA |  | Motor run current in mA. Higher is stronger but hotter; too low loses steps. |
| `rahold` | Motors > RA | RA Hold | number | 0 to 100 | 30 | % |  | Current kept while standing still, as a percent of the run current. Lower runs cooler. |
| `rachop` | Motors > RA | RA Mode | choice |  | Stealth |  | Stealth, Spread | Driver mode: Stealth is quiet, Spread gives more torque at speed. |
| `rainv` | Motors > RA | RA Invert | on/off |  | Off |  | Off, On | Reverses the motor direction. Use it when the axis turns the wrong way. |
| `raspd` | Motors > RA | RA Speed | number | 100 to 2400 | 1200 | st/s |  | Top speed of the axis in microsteps per second. Lower it if the motor stalls. |
| `raacc` | Motors > RA | RA Accel | number | 100 to 9999 | 6000 | st/s2 |  | How quickly the axis speeds up and slows down, in microsteps per second squared. Lower is gentler. |
| `decsteps` | Motors > DEC | DEC Steps | number | 100 to 9999 | 2000 | st/deg |  | Microsteps per degree of the axis: motor steps times microstepping times gear ratio, divided by 360. A wrong value makes GoTo miss. |
| `deccur` | Motors > DEC | DEC Current | number | 100 to 707 | 707 | mA |  | Motor run current in mA. Higher is stronger but hotter; too low loses steps. |
| `dechold` | Motors > DEC | DEC Hold | number | 0 to 100 | 30 | % |  | Current kept while standing still, as a percent of the run current. Lower runs cooler. |
| `decchop` | Motors > DEC | DEC Mode | choice |  | Stealth |  | Stealth, Spread | Driver mode: Stealth is quiet, Spread gives more torque at speed. |
| `decinv` | Motors > DEC | DEC Invert | on/off |  | Off |  | Off, On | Reverses the motor direction. Use it when the axis turns the wrong way. |
| `decspd` | Motors > DEC | DEC Speed | number | 100 to 2600 | 1300 | st/s |  | Top speed of the axis in microsteps per second. Lower it if the motor stalls. |
| `decacc` | Motors > DEC | DEC Accel | number | 100 to 9999 | 6000 | st/s2 |  | How quickly the axis speeds up and slows down, in microsteps per second squared. Lower is gentler. |
| `azcur` | Motors > AZ | AZ Current | number | 50 to 162 | 162 | mA |  | Motor run current in mA. Higher is stronger but hotter; too low loses steps. |
| `azhold` | Motors > AZ | AZ Hold | number | 0 to 100 | 30 | % |  | Current kept while standing still, as a percent of the run current. Lower runs cooler. |
| `azchop` | Motors > AZ | AZ Mode | choice |  | Stealth |  | Stealth, Spread | Driver mode: Stealth is quiet, Spread gives more torque at speed. |
| `azinv` | Motors > AZ | AZ Invert | on/off |  | Off |  | Off, On | Reverses the motor direction. Use it when the axis turns the wrong way. |
| `azspd` | Motors > AZ | AZ Speed | number | 100 to 9999 | 6400 | st/s |  | Top speed of the axis in microsteps per second. Lower it if the motor stalls. |
| `azacc` | Motors > AZ | AZ Accel | number | 100 to 6400 | 3200 | st/s2 |  | How quickly the axis speeds up and slows down, in microsteps per second squared. Lower is gentler. |
| `altcur` | Motors > ALT | ALT Current | number | 50 to 162 | 162 | mA |  | Motor run current in mA. Higher is stronger but hotter; too low loses steps. |
| `althold` | Motors > ALT | ALT Hold | number | 0 to 100 | 30 | % |  | Current kept while standing still, as a percent of the run current. Lower runs cooler. |
| `altchop` | Motors > ALT | ALT Mode | choice |  | Stealth |  | Stealth, Spread | Driver mode: Stealth is quiet, Spread gives more torque at speed. |
| `altinv` | Motors > ALT | ALT Invert | on/off |  | Off |  | Off, On | Reverses the motor direction. Use it when the axis turns the wrong way. |
| `altspd` | Motors > ALT | ALT Speed | number | 100 to 6400 | 3200 | st/s |  | Top speed of the axis in microsteps per second. Lower it if the motor stalls. |
| `altacc` | Motors > ALT | ALT Accel | number | 100 to 3200 | 1600 | st/s2 |  | How quickly the axis speeds up and slows down, in microsteps per second squared. Lower is gentler. |
| `rabl` | Motors > RA | RA Backlash | number | 0 to 2000 | 0 | st |  | RA gear slack in steps: taken up uncounted on every reversal. Reverse a jog and count the dead steps. |
| `decbl` | Motors > DEC | DEC Backlash | number | 0 to 2000 | 0 | st |  | DEC gear slack in steps: taken up uncounted on every reversal. The guider's calibration can fill it in. |
| `azbl` | Motors > AZ | AZ Backlash | number | 0 to 9999 | 0 | st |  | AZ gear slack in steps: taken up uncounted on every reversal. 0 = off. |
| `altbl` | Motors > ALT | ALT Backlash | number | 0 to 9999 | 0 | st |  | ALT gear slack in steps: taken up uncounted on every reversal. 0 = off. |
| `raliml` | Motors > RA | RA Limit L | number | 1.00 to 9.00 | 5.00 | h |  | RA software limit on one side of home (RA_LIMIT_LEFT), in hours: where a GoTo flips sides. |
| `ralimr` | Motors > RA | RA Limit R | number | 1.00 to 9.00 | 7.00 | h |  | RA software limit on the other side of home (RA_LIMIT_RIGHT), in hours: where a GoTo flips sides. |
| `ratrklim` | Motors > RA | RA Track lim | number | 1.00 to 9.00 | 6.75 | h |  | How far RA may track past home, in hours, before tracking stops. |
| `raphys` | Motors > RA | RA Ring end | number | 1.00 to 9.00 | 7.00 | h |  | Where the RA ring physically ends, in hours from home. Slews never go past it. |
| `declimu` | Motors > DEC | DEC Limit up | number | 1 to 180 | 135 | deg |  | How far DEC may move up from home, in degrees. |
| `declimd` | Motors > DEC | DEC Limit dn | number | 1 to 180 | 135 | deg |  | How far DEC may move down from home, in degrees. |
| `trackboot` | System | Start track | on/off |  | Off |  | Off, On | Start tracking once, as soon as the date and time, the site and home are set after power-on (and the mount is idle then). |
| `knobinv` | System | Knob invert | on/off |  | Off |  | Off, On | Reverses the direction of the LCD knob. |
| `azlim` | Motors > AZ | AZ Limit | number | 1 to 15 | 5 | deg |  | How far AZ or ALT may move from home, each way, in degrees. A move past it is refused. The OAE turns about 5 degrees. |
| `altlim` | Motors > ALT | ALT Limit | number | 1 to 15 | 5 | deg |  | How far AZ or ALT may move from home, each way, in degrees. A move past it is refused. The OAE turns about 5 degrees. |
| `raloadf` | Motors > RA | RA Load + | number | 0 to 510 | 0 |  |  | The mount check's saved result for the + direction (lower = more load). A new check at home is compared with it. 0 = none; a change of this motor's current, steps or direction clears it. |
| `raloadr` | Motors > RA | RA Load - | number | 0 to 510 | 0 |  |  | The same for the - direction. |
| `decloadf` | Motors > DEC | DEC Load + | number | 0 to 510 | 0 |  |  | The mount check's saved result for the + direction (lower = more load). A new check at home is compared with it. 0 = none; a change of this motor's current, steps or direction clears it. |
| `decloadr` | Motors > DEC | DEC Load - | number | 0 to 510 | 0 |  |  | The same for the - direction. |
<!-- /generated:lcd-settings -->

## LCD screens

Not settings, but every line the LCD shows on its other screens:

| Screen | Field | Meaning |
| --- | --- | --- |
| Status | Header left | Mount state: IDLE, TRACKING, GOTO, JOGGING, PARKING, HOMING, PARKED, FAULT; for a moment SYNCED, HOME SET, ARRIVED, STOPPED. |
| Status | Header right | Local time, `!` when a warning is active. |
| Status | RA, HA | Right ascension of date (h:m:s) and hour angle (h:m, minus = east of the meridian). |
| Status | DE | Declination (° ′ ″). |
| Status | Alt, Az | Altitude and azimuth of the pointing from the site (degrees). |
| Status | LST, UTC | Local sidereal time and the UTC offset; during a GoTo the target, while parking or homing `> park/home position`. |
| Status | Bottom bar | `click: menu`, `click: STOP` while moving, or the warning (in this order): a driver fault, REBOOTED - SET TIME, SET DATE & TIME, SET DATE, SET TIME, SET SITE, SET HOME, BELOW MIN ALT, NOT SAVED YET (a setting waits for the flash write until the mount is idle). |
| Point confirm | Alt, Az, Sun | Altitude, azimuth and Sun distance of the target (GO). |
| Point confirm | Move dRA dDE | The correction a SYNC makes (h:m, degrees); BIG JUMP - CHECK above 5°. |
| Refused | Reason | BELOW HORIZON (altitude and minimum), TOO CLOSE TO SUN (distance, minimum 15°), INVALID INPUT. |
| Adjust | Pos | Axis position in motor steps from home (RA counts + east: it rises while RA + turns). |
| Adjust | Step | Steps per knob detent and that angle. |
| Adjust options | Step | An angle per knob detent: RA, DEC: 5″, 30″, 2′, 10′, 1°, 10°; AZ, ALT: 1″, 10″, 1′, 10′, 1°, 2°; Focus: 0.1, 0.5, 1, 2, 5 mm (default RA, DEC 2′, AZ, ALT 1′, Focus 1 mm). |
| Setup | Date, Time | Local date and time (`----------`, `--:--:--` until set; not kept across power cycles). |
| Setup | UTC offset | Hours, -12 to +14. |
| Setup | Latitude, Longitude | Site, degrees and arc-minutes with N/S, E/W. |
| Setup | Polar alt | Read-only: the latitude without its sign, the polar axis elevation. |
| Network | Mode | Own WiFi, Hotspot, Connecting, Off, No Iris (silent 5 s). |
| Network | Name, IP, Clients | Iris's WiFi name, address and phones on its access point; dBm signal in Hotspot mode. |
| Drivers | Per axis | `--`, none, test, OK, No UART, No data, Hot, Overtemp, Open A/B/A+B, Short A/B, Reset, Drv err. |
| Drivers | Footer | `A x% B y% n<samples> G<gstat>` of the selected axis. |
| Drivers | Load check, Save as baseline | The two rows under the axes. Save is dotted until a finished run that started at home can be saved. |
| Load check | Per axis (turn: RA, DEC) | The verdict (normal, high load, low load, near stall, no baseline, other supply, profile only), then per direction the load against the baseline in % (+ = more) or the driver's count, then the balance word in the balance pose, else the advice after high, low or near stall. |
| Load check | Footer | `click: check`, or why the last run was cancelled: stopped, other motion, timed out, at a limit, driver / no data. |
| Saver | | Clock, state, RA/DEC (or the warning); after 2 minutes idle or tracking. |

## Phone page fields

Every field with a **?** button, page by page. "shown" = a read-only value; "choice" = a menu; limits as the page
enforces them.

<!-- generated:web-fields -->
### Status

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| State (big line) |  | What the mount is doing now: idle, tracking the sky, slewing (a GoTo), moving by hand, parking, homing, parked, or in a fault. |  |
| Optics |  | The eyepiece and Barlow in the light path now, or the finder. Plate solving, guiding and the FITS headers use its pixel scale; the finder also switches the Camera page and the guide calibration to the finder's. Switching asks first; not while a session, Centre on target or a solve runs. | choice |
| Synced / Target line |  | Synced: the mount's position was corrected with SYNC against a known object. Target: where the last GoTo is heading. |  |
| Local time |  | Local time at your site, from the clock and the time zone stored in the mount. | shown |
| UTC |  | Universal time (UTC): the world clock the sky maths uses. It does not depend on your time zone. | shown |
| LST |  | Local sidereal time: the right ascension that crosses the meridian right now. Objects with an RA close to it are highest in the sky. | shown |
| RA |  | Right ascension: the sky's version of longitude, written hours:minutes:seconds. With Dec it names a spot on the sky. | shown |
| Dec |  | Declination: the sky's latitude in degrees. +90 is the north celestial pole, 0 the celestial equator, -90 the south pole. | shown |
| HA |  | Hour angle: the time since the object crossed the meridian, the north-south line through the point overhead. Negative means it has not got there yet. | shown |
| Alt |  | Altitude: the angle above the horizon in degrees. 0 is on the horizon, 90 straight up. | shown |
| Az |  | Azimuth: the compass direction in degrees. 0 is north, 90 east, 180 south, 270 west. | shown |
| Site |  | Your latitude and longitude as stored in the mount (east is positive). The sky maths and GoTo need it. | shown |
| Elevation (phone only) |  | Height above sea level from the phone's GPS. It stays on the phone. | shown |

### Point

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| arrived |  | After a GoTo with the camera behind an eyepiece Iris centres the target by itself (it solves a frame and moves, up to 3 rounds until within 1′; not for the Sun, Moon, planets or a typed position, and only with the star catalog on the card), then one frame shows here. Centre on target runs it again; Open in Camera goes on there. |  |
| Camera view |  | One fresh frame through the eyepiece, here on Point, with Centre on target. Only while the camera sits behind an eyepiece. |  |
| Coordinates | Coordinates | Type a position by hand, then Check target to see the details before anything moves. JNow means the coordinates of today's sky, as the LCD shows. |  |
| RA | Coordinates | Right ascension: the sky's version of longitude, written hours:minutes:seconds. With Dec it names a spot on the sky. | e.g. 12:34:56 |
| Dec | Coordinates | Declination: the sky's latitude in degrees. +90 is the north celestial pole, 0 the celestial equator, -90 the south pole. | e.g. +45:30:00 |
| Check target | Coordinates | Checks the typed position (height above the horizon, distance from the Sun, minimum altitude) and opens a card with GO and SYNC. Nothing moves yet. |  |
| Catalog | Catalog | Common names first, the catalog number beside them. Built in: the Messier objects, the brightest named stars, the Sun, Moon and planets. With the object catalog on the card (Settings › SD card) thousands of galaxies, nebulae and clusters are searched there too (marked "from the card"). Tap a result to see it and go there. |  |
| Above the horizon only | Catalog | Hides objects that are below the horizon right now. | on/off |
| Only what this optics can show | Catalog | Hides the catalog objects the active optics preset cannot show from your site's sky (an estimate: signal to noise 10 within 999 frames). Objects shown keep their ready-made session beside them. The Sun, Moon, planets, stars and objects not in the object catalog stay. | on/off |
| Next 5 nights | Catalog | Tonight: what the active optics preset can reach that stands above 30° in full darkness tonight (Iris's night), each with a ready-made session (Frame preset, frames, shooting time, its dark). Those that fit come first, by shooting time; ⚠ marks a run that may need a meridian flip or is longer than the object's time in the dark. A cluster with a nebula is planned for its stars: the catalog has only their light. Next 5 nights: the same over five nights, with each object's best night. Needs the site, date, time and home. |  |
| Site sky (SQM) | Catalog | Your site's sky brightness in mag/arcsec² (16.0 to 22.5; about 20.5 for a suburb, 21.5 for a dark site). Kept on this phone. The sky meter's newest value from your last sessions is offered here; it is used only when you tap Use. | 16 to 22.5, step 0.1 |
| GO | Target card | GoTo: the mount slews to the object and then tracks it. Read the warning line first. Never point a telescope at the Sun. |  |
| SYNC | Target card | SYNC tells the mount that what it points at right now is this object. It corrects the mount's idea of its position and does not move it. |  |
| Star chart | Target card | The stars around the target from the star catalog on the card (to magnitude 11, at most 300), the camera field framed. Tap a star for its name, then Point here to pick it. Wide shows 10° around it. The objects this optics preset can reach are drawn as ellipses (filled: on tonight's list and it fits); tap one to pick it. |  |
| RA | Target card | Right ascension: the sky's version of longitude, written hours:minutes:seconds. With Dec it names a spot on the sky. | shown |
| Dec | Target card | Declination: the sky's latitude in degrees. +90 is the north celestial pole, 0 the celestial equator, -90 the south pole. | shown |
| Alt | Target card | Altitude: the angle above the horizon in degrees. 0 is on the horizon, 90 straight up. | shown |
| Az | Target card | Azimuth: the compass direction in degrees. 0 is north, 90 east, 180 south, 270 west. | shown |
| Sun distance | Target card | The angle between the object and the Sun. The mount refuses targets too close to the Sun, which is dangerous for eyes and sensors. | shown |

### Adjust

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Home | Home | Home is the position every axis counts from, the RA limits and the meridian flip too. Set it by eye at the OAE marks; after fine polar alignment, refine it by plate solving. |  |
| Go home | Home | Moves every axis back to its home position. It waits until home is set on every axis since power-up. |  |
| Set home for all | Home | Takes the current position of every axis as home. |  |
| Axis tabs | Axis | Choose the axis: RA and DEC are the main axes, AZ and ALT adjust the polar alignment, Focus is the focuser. The ? at Step size says which way each button turns it. |  |
| Step size | Step size | Tap a size, then RA − or RA + moves RA by it at the speed below. RA + (RA increases, east): the RA axis turns anticlockwise, looking at it head on at the RA ring. RA − (west, the way tracking turns): clockwise. At southern sites RA turns the other way. If RA turns the wrong way, set the RA motor's Invert row (Settings > Mount). |  |
| Set home for (axis) | Step size | Takes where the selected axis is now as its home. Do it with that axis at its OAE mark and the mount at rest. |  |
| Position | Step: Focus | The focuser's position in half steps, counted from its zero. Set the zero wherever suits you. |  |
| Target position | Step: Focus | The focuser position to run to, in half steps. | from 0 |
| Set zero | Step: Focus | Calls the focuser's current position zero. |  |
| Autofocus | Autofocus | Autofocus: the focuser sweeps through a range while the camera measures how sharp a star is, then it goes to the sharpest position. |  |
| Manual exposure and gain, a bright star near the centre. | Autofocus | Set the camera to manual exposure and gain first (Camera, Live, View settings): auto exposure drifts during the sweep. Point at a bright star near the centre. Iris updates wait while it runs. |  |
| Autofocus curve | Autofocus | Star sharpness at each focuser position. The peak is the best focus. |  |
| Backlash (half steps) | Advanced | Gearbox slack: on a reversal the motor turns this far first without counting it. 0 = off. | 0 to 2000, step 1 |
| Half steps per motor turn | Advanced | Half steps for one turn of the focus motor's shaft (28BYJ-48: 4096). | 1 to 100000, step 1 |
| Gear ratio | Advanced | Motor turns per turn of the focuser knob (a 1:4 gear: 4). | 0.01 to 1000, step 0.01 |
| Drawtube mm per knob turn | Advanced | How far the drawtube moves for one turn of the focuser knob. Turn the knob once and measure it. | 0.01 to 1000, step 0.01 |
| Pad (nine buttons) | Hold to move | Hold a button to move; it stops when you let go, on STOP, on leaving the page or when the link drops. One button at a time, at the speed below. RA + (east): the RA axis turns anticlockwise, looking at it head on at the RA ring. RA − (west, like tracking): clockwise. DEC + (toward the pole): the DEC axis turns anticlockwise, looking at it head on at its home marker. DEC −: clockwise. ALT +: the telescope looks higher (the rear of the mount comes down). ALT −: lower. AZ +: the telescope looks further right (from the telescope's perspective): the mount turns clockwise seen from above. AZ −: further left. AZ and ALT stop at their limits. Focus Out + lengthens the drawtube, In − shortens it. At southern sites RA turns the other way. Grey buttons: that axis is not fitted or its driver failed or something else moves. If a button turns the wrong way, set that motor's Invert row (Settings > Mount). |  |
| In − / Out + | Hold to move | Hold In − or Out + to run the focuser at the speed below; it stops when you let go. Out + lengthens the drawtube. For exact moves use Step with Focus. |  |
| Automatic alignment | Automatic alignment | One button aligns the mount from the sky: autofocus, plate solves at home and with RA turned, the ALT and AZ motors until the polar axis is under 3′, then the true home from a solve 20° off the pole, and back home. Set home at the OAE marks first. |  |
| alReady | Automatic alignment | What the automatic alignment needs: the clock, the site and home set since power-up, the star catalog on the card, the camera and tracking on. A crossed item says what to do; the button waits until all are ticked. |  |
| alOptics | Automatic alignment | The preset whose field suits the plate solver best (about 1° across, 0.7 to 3″ per pixel), from Settings › Optics: put that eyepiece and Barlow in the focuser. |  |
| alUsePreset | Automatic alignment | Makes the suggested preset the one in use, so the solver expects its pixel scale. |  |
| Start automatic alignment | Automatic alignment | Runs the whole alignment. Iris moves the mount itself: RA, the ALT and AZ motors, DEC 20° off the pole and back home. Any STOP ends it; so does locking the phone, switching apps or closing the page. Tapping another page leaves it running. |  |
| Solve and sync here | Automatic alignment | Takes a picture, solves it and syncs the mount to where it really points. A plain solve needs no polar alignment. Nothing moves. |  |
| alStages | Automatic alignment | Each step of the run and its result. A failed step says why; nothing moves after it. |  |
| Test on a bright star | Automatic alignment | After the alignment: goes to a bright star that is up now, solves there and shows how far off the GoTo landed. |  |
| Pointing model | Pointing model | Iris fits six small errors of the mount from your plate solves (IH, ID, MA, ME, CH, NP) and sends them to the mount, which corrects every GoTo with them. It loads by itself: every good solve while the mount tracks adds a point. A Sync, Set home, an ALT or AZ move, a change of camera position and Clear start it again; STOP does not. The eyepiece and the finder each have their own model. |  |
| Turn off / Turn on | Pointing model | Off stops correcting GoTos; points keep collecting and the model is kept. On applies it again. Off lasts until Iris restarts. |  |
| Clear | Pointing model | Throws away the points and the model; collecting starts again. |  |
| Camera and focus settings | Camera and focus settings | Exposure, gain and search radius for the solves, range and step for the autofocus. Leave a field empty for Auto. |  |
| Exposure (s) | Camera and focus settings | Exposure of the solve picture, in seconds. Empty: Auto (Iris raises it until enough stars show and lowers it when the picture clips). | 0.01 to 26, step 0.5 |
| Gain | Camera and focus settings | Gain amplifies the sensor's signal: higher shows fainter stars sooner but adds noise. The lowest value is the cleanest. | choice |
| Search radius (°, 0.5–10) | Camera and focus settings | How far from the mount's position the solver looks, in degrees (default 5). Wider finds a mount that is far off but takes longer. | 0.5 to 10, step 0.5, default 5 |
| Focus range (steps) | Camera and focus settings | How far the autofocus sweeps, in focuser steps. Empty: from the telescope's focal ratio. | 1 to 100000, step 1 |
| Focus step | Camera and focus settings | The distance between two autofocus measurements, in steps. Empty: from the focal ratio (two critical focus zones). | 1 to 100000, step 1 |
| Use measured | Camera and focus settings | Sets the camera lens focal length so the optics give the scale the last solve measured. |  |
| Mount check (experimental) | Mount check (experimental) | Set the mount up well, run the check and save it as the baseline. Later checks show when the load has changed, which may mean a belt too tight or too loose, a binding spot, or in the balance pose a heavy side. One run is not proof. Tension is judged only at home. The limits are provisional. |  |
| Save as baseline | Mount check (experimental) | The baseline is the load of a well set up rig. It holds for one supply voltage; changing a motor's Current, Steps or Invert row clears it. |  |
| Check after every automatic alignment (moves the mount after Align) | Mount check (experimental) | Off by default. After a successful Adjust > Align the mount also runs the check, about 20 seconds, and notes the result here. | on/off |
| Speed | Speed | One speed for every move on this page (the steps, the pad and the focuser): Guide is the slowest (fine nudges), then Center and Find, and Max for crossing the sky. |  |
| RA | Automatic alignment | Right ascension: the sky's version of longitude, written hours:minutes:seconds. With Dec it names a spot on the sky. | shown |
| Dec | Automatic alignment | Declination: the sky's latitude in degrees. +90 is the north celestial pole, 0 the celestial equator, -90 the south pole. | shown |
| Rotation | Automatic alignment | The angle of the camera against the sky. | shown |
| Scale | Automatic alignment | Pixel scale: arc-seconds of sky per pixel. It follows from the focal length and the pixel size. | shown |
| Fit error | Automatic alignment | Fit error: how well the matched stars fit, in arc-seconds. Small is good. | shown |
| Exposure (s) | Automatic alignment | Exposure of the solve picture, in seconds. Empty: Auto (Iris raises it until enough stars show and lowers it when the picture clips). | shown |
| Terms in use | Pointing model | IH, ID: RA and DEC index offsets. MA, ME: polar axis error in azimuth and altitude. CH: cone. NP: DEC axis not square to RA. More terms join as the points spread over the sky. | shown |
| Error before → after | Pointing model | How far the solved points are from where the mount thought it pointed, before the model and after it (rms, arcminutes). | shown |
| Corrects | Pointing model | A model fitted on one pier side can be wrong on the other. It is applied only on the side its points cover; the other side is corrected once points are taken there. | shown |

### Camera

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| No camera | No camera | The camera on Iris did not start (ribbon cable, power or a fault). Everything that needs pictures waits for it; Retry starts it again. |  |
| Optics | View | The eyepiece and Barlow in the light path now, or the finder. Plate solving, guiding and the FITS headers use its pixel scale; the finder also switches the Camera page and the guide calibration to the finder's. Switching asks first; not while a session, Centre on target or a solve runs. | choice |
| Frame / Live | View | Frame: short RAW exposures one after another, stretched so faint targets show; what a session will catch. Tap the picture to zoom 1×, 2×, 4×. Live: the camera's video, for the Moon, planets, focusing and rough pointing. Guide view (finder): the guide camera's frames. The camera button takes a single shot: a session of one frame with the Imaging session card's choice (Frame preset, Auto, Advanced or Moon), stacked and saved like any session; the cog opens the settings of the mode shown. |  |
| Imaging session | Imaging session | Long RAW exposures saved to the SD card as FITS and stacked on Iris, one folder per session under OAC/NIGHTS (by UTC night). 1280×948 frames, the sensor's 2×2 hardware binning with its defect-pixel correction (ISP RAW), 8-bit (limits of this board). The target name comes from the last GoTo. Everything about the session (settings, optics, mount position, corrections, result) goes into session.txt in its folder. |  |
| Frame preset | Imaging session | Exposure and gain from the Frame presets (the dark frames list, Settings › Camera), so a preset normally has its dark ready; "no dark yet" marks one without. Auto x2 / x4: you pick the gain; one probe frame at the start picks the exposure and keeps it for the whole session; its dark is offered after. Any other values: Advanced. Moon (x1): the exposure is metered on the disc at the start (see its help). | choice |
| Shots | Imaging session | How many frames go into the stack: 10 is the default and nearly as good as more with today's darks; 20 is a little better. The Moon: 50 or 100. | choice |
| Advanced | Imaging session | Any exposure, frame count and gain, and your own target name. The matching dark is offered after the session. |  |
| Framing | Framing | Bring the target into the frame and keep it there. Centre on target: takes a frame, plate-solves it, compares it with the GoTo target and moves the mount, up to 3 rounds until the target is within 1′ (needs the star catalog on the card; any STOP ends it). RA and DEC − / +: 5″ per tap, hold to repeat; RA + is east, DEC + is north. Keep centred (no session running): corrects every frame with short guide pulses and solves the frame every 5 minutes for slow drift; a nudge moves the spot it holds. It needs the eyepiece's guide calibration; during a session guiding takes over. |  |
| Last stack | Last stack | The last finished session: its folder on the card, its stack and its files. Every earlier session is in Images. |  |
| Sky test | Sky test | A standard test of your rig on one fixed field near the celestial pole (NPS1: RA 12h40m, Dec +89°), the same on every rig: it shows what to expect, compares cameras and optics, and how your rig changes over time. The phone moves the mount there and centres it; then Iris shoots on its own (guiding and dither off), stacks, and the phone measures each stack: stars, FWHM, the faintest star (limit) and the sky brightness. Magnitudes are also brought to the zenith, so tests at other altitudes compare. Short is the standard (10 × 10 s at x2); Long runs six presets. |  |
| Location for this test | Sky test | How much of the site goes into this test's images and text, for this test only (Settings › Optics keeps its own choice). At this field the altitude gives the latitude, so Latitude only and Fuzzy carry the latitude anyway; Off carries no altitude, and its magnitudes stay uncorrected for altitude. | choice |
| Earlier tests | Earlier tests | Your earlier tests from the card, newest first, with their limit at the zenith. "same optics": the same optics preset and camera position as the newest one, the tests to compare it with. |  |
| Measure sky | Measure sky | Measures how dark your sky is overhead, the standard value for comparing sites and nights (SQM, mag/arcsec²: the higher, the darker). The mount goes near the zenith, takes one frame, measures the sky brightness and goes back to the target it tracked (centred again), or home. Needs the clock, the site, home and the star catalog. STOP ends it where the mount stands. Keep this page open. |  |
| Guiding | Guiding | Keeps a star on the same pixel with small RA/DEC pulses. With Guide automatically on it guides during every imaging session (eyepiece, from the session's frames) or whenever the mount tracks (finder, from short exposures of its own). Every move pauses it until the mount has settled; STOP ends it until tracking starts again. Calibrate once per camera position on a star field with tracking on (Settings › Camera; again after turning the camera). |  |
| Guide automatically | Guiding | On: guiding runs by itself, with no Start button. Eyepiece: during every imaging session. Finder: whenever the mount tracks. It pauses during every move and resumes once the mount has settled (settle time in Settings › Camera). After STOP it waits until tracking starts again. Off: no guiding. | on/off |
| RMS line | Guiding | Guiding error (RMS): the typical wobble of the star in arc-seconds, in RA, in DEC and together. Smaller is better. |  |
| Guide graph | Guiding | The star's offset over the last 60 frames: solid line RA, dashed line DEC. A flat line near the middle is good guiding. |  |
| Correct the polar error from the guide drift (ALT/AZ motors) | Guiding | While guiding, Iris measures the slow DEC drift the guider keeps cancelling and moves ALT/AZ a little between frames to remove the polar error behind it. Off by default; needs the ALT and AZ motors and Motus's clock. It turns itself off when a correction made the drift worse. Limits: RA/DEC guiding fixes short-term errors (periodic error, gear slop, wind); ALT/AZ fixes the polar error, the cause of slow DEC drift and field rotation. At most 2′ a correction and 20′ until Iris restarts, between frames only. Rotation already in the frames is not undone (the stack aligns it out). Not yet tested under the sky. | on/off |
| Live view size | Live video settings | Size of the live view picture. Bigger is sharper but slower over WiFi. | choice |
| Live view JPEG quality (lower = better) | Live video settings | JPEG compression of the live view. A lower number means better quality and bigger pictures. | 4 to 63 |
| Auto exposure | Live video settings | Auto exposure: the camera picks the exposure time itself. Switch it off for a fixed exposure, as you need at night. | on/off |
| Exposure | Live video settings | Exposure time of the live view when auto exposure is off. Longer shows fainter stars but updates more slowly. | from 0 |
| Auto gain | Live video settings | Auto gain: the camera picks the sensor amplification itself. Switch it off for a fixed gain. | on/off |
| Gain | Live video settings | Gain amplifies the sensor's signal: higher shows fainter stars sooner but adds noise. The lowest value is the cleanest. | choice |
| Flip vertical | Live video settings | Turns the picture upside down. Use it when the camera sits the other way up. | on/off |
| Mirror | Live video settings | Mirrors the picture left to right. A diagonal or mirror in the light path reverses the view. | on/off |
| Histogram | Frame settings | How many pixels have each brightness, dark on the left, bright on the right. Most of a night picture is sky: one big hump near the left. The left line (black point) sits at the sky; everything darker turns black. The right line (white point): everything brighter turns white. Faint nebulae live just right of the hump; the stretch pulls them up. |  |
| Automatic stretch | Frame settings | On: Iris places the black and white points for each frame. Off: the Stretch slider brightens the picture on the phone (the white point moves left); saved images are not changed. | on/off |
| Exposure (s, 0.01–26) | Custom session | Exposure time of each frame, 0.01 to 26 s. Longer shows fainter stars, but stars trail if tracking or the polar alignment is poor. | 0.01 to 26, step 0.01, default 2 |
| Frames (1–999) | Custom session | How many frames to take. They are stacked at the end: more frames mean less noise. | 1 to 999, step 1, default 10 |
| Gain | Custom session | Gain amplifies the sensor's signal: higher shows fainter stars sooner but adds noise. The lowest value is the cleanest. | choice |
| Target name (letters, digits, -) | Custom session | A name for the session; it names its folder on the SD card. Letters, digits and dashes only. | up to 16 characters |
| Limit (zenith) | Result | The faintest star the stack shows (SNR 5), as a magnitude brought to the zenith (an estimated 0.25 mag per airmass), so tests at different altitudes compare. "raw": no altitude (location Off). Without enough catalog stars for a zero point the limit stays in ADU/s: no magnitude this time. | shown |

### Images

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Nights | Nights | Sessions (frames, stack, session.txt; a single shot is a session of one frame) by night (an older Iris's dark runs too): /OAC/NIGHTS/<evening's UTC date>/. A few nights load at a time; a picture loads only when you tap it, so Iris's connection and memory stay free. |  |
| Master darks | Master darks | One master dark per exposure, gain and camera temperature step, shared by every night: /OAC/DARKS/<exp>s_x<gain>_b2ispB_<notemp\|t<°C>>.fits (t5 = the 5 °C step, notemp = no temperature reading). |  |
| Dark runs | Dark runs | The RAW frames each dark run leaves, beside the master darks: /OAC/DARKS/RUNS/. Once its master dark is made, Delete RAW frees the space (the master stays); Stack again makes the master from a whole run's frames. |  |

### Settings > Setup

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Set clock from phone |  | Sends the phone's date, time and time zone to the mount. |  |
| Use phone location |  | Reads your position from the phone's GPS (the browser asks once) and sets the mount's site. The position goes only to Iris, nowhere else. Without a position, type the site: decimal degrees, east and north positive (or add E/W, N/S). |  |
| Latitude |  | Latitude in degrees, north positive. Decimal degrees, or add N or S. | e.g. 41.0082 |
| Longitude |  | Longitude in degrees, east positive. Decimal degrees, or add E or W. | e.g. 28.9784 |
| Clock |  | Whether the mount knows the date and time. GoTo needs it. Set clock from phone fills it in. | shown |
| Local time |  | Local time at your site, from the clock and the time zone stored in the mount. | shown |
| UTC offset |  | Hours between UTC and your local time, in whole hours. | shown |
| Polar alt |  | The height the polar axis must have above the horizon: it equals your latitude. | shown |
| Elevation (phone only) |  | Height above sea level from the phone's GPS. It stays on the phone. | shown |

### Settings > Mount

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Motors | Motors | Motor and gear settings of each axis, stored on the board. Change them with the mount stopped. Stop the mount first (tracking off): these rows are refused while it moves or tracks. Applied at once and kept on the board. Steps = microsteps per degree; current in mA RMS; hold in % of it; Mode Stealth (quiet) or Spread (more torque); speeds in microsteps per second. |  |
| Drivers | Drivers | The result of the last driver check, run on Motus's screen (Settings > Drivers) with the mount idle: per axis the verdict, the share of samples that flagged coil A and coil B as open, the number of valid samples, and GSTAT, the driver's status bits (1 reset, 2 driver error, 4 charge pump undervoltage). During the check the motors run in spreadCycle at 50 full steps per second, so AZ and ALT are much louder than in normal (stealthChop) use. That is expected, not a fault. Start the check on Motus's screen (Settings > Drivers) with the mount idle, then read the results here. |  |

### Settings > Optics

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Name (optional) | 1 · Telescope | Any name for the telescope, shown in the list. Optional. | up to 23 characters |
| Telescope type | 1 · Telescope | What gathers the light. A refractor counts its full aperture (no central obstruction) in the reach estimate and shows colour fringes on bright stars, stronger without an IR filter. A mirror telescope needs collimation. The type is added to the TELESCOP card of every image. | choice |
| Telescope focal length (mm) | 1 · Telescope | The telescope's focal length, printed on the tube (700 mm for the 76/700). | 100 to 5000 |
| Aperture (mm) | 1 · Telescope | The main mirror or lens diameter (76 mm). Used for the exit pupil and the f-ratio. | 20 to 500 |
| New telescope | 1 · Telescope | Starts empty: deletes the eyepieces, Barlows and presets so you can enter another telescope. |  |
| Eyepiece (mm) | 2 · Eyepieces and Barlows | Focal length printed on the eyepiece, mm. | 2 to 60 |
| Apparent field (°, optional) | 2 · Eyepieces and Barlows | Apparent field of the eyepiece in degrees (Plössl about 50°). Leave empty when not known. | 20 to 120, e.g. 50 |
| Factor (2 = 2× Barlow, 0.5 = reducer) | 2 · Eyepieces and Barlows | 2 for a 2× Barlow, 3 for 3×, 0.5 for a 0.5× reducer. No Barlow is always there. | 0.2 to 6 |
| 3 · Presets | 3 · Presets | Rows are eyepieces, columns Barlows. A ticked cell is a preset: its pixel scale, field and magnification show below. |  |
| Preset list | 3 · Presets | Your presets with their pixel scale, field and magnification. Use switches to one (after a confirm); a warning means part of the light misses the camera lens. |  |
| Camera | Camera | Afocal: the camera looks through the eyepiece. Prime focus: the bare sensor at the focus, no eyepiece or lens. Each mode has its own presets. | choice |
| Location in images | Camera | How much of the site stored on Motus goes into the images: the FITS files (SITELAT, SITELONG), the stacked JPEG's GPS tags and the session text. Off by default: a shared image would otherwise show where you observe, often at home. Fuzzy keeps whole degrees (about 100 km), Latitude only leaves the longitude out. Images already taken keep what they have. | choice |
| Camera lens focal length (mm) | Camera | The camera module's own lens. About 3.6 mm on OV5640 modules; a plate solve can measure it (Use measured). | 1 to 100 |
| Finder aperture (mm, 20–1000) | Camera | The aperture of your finder (guide scope), 20–1000 mm, one value for every finder preset. Images taken with a finder preset record it as APTDIA; the telescope's own aperture belongs to the eyepiece presets. Leave it empty while you have no finder. | 20 to 1000, step 1 |
| Pixel size (µm) | Camera | The sensor's pixel size: 1.4 µm on the OV5640. | 0.5 to 20 |
| Stack JPEG red gain (0 = auto) | Camera | White balance of the stack's colour JPEG only (the FITS keeps the sensor's colours). 0 and 0: measured from each stack (grey world). Set both (0.25-4) to fix them, e.g. from a calibration on a white target. | 0 to 4 |
| Stack JPEG blue gain (0 = auto) | Camera | White balance of the stack's colour JPEG only (the FITS keeps the sensor's colours). 0 and 0: measured from each stack (grey world). Set both (0.25-4) to fix them, e.g. from a calibration on a white target. | 0 to 4 |

### Settings > Camera

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Frame presets | Frame presets | The exposure and gain pairs used everywhere: the Imaging session's Frame preset list and Create dark frames work through this one list, so every preset can have its master dark. A dark frame (lens cap on) removes hot pixels and sensor glow; it must match the exposure and gain exactly. |  |
| Exposure x gain (s x gain) | Frame presets | The exposure and gain pairs Create dark frames makes, written seconds x gain and separated by commas, for example 10x2, 10x4, 20x4. Up to 24 pairs, 0.01 to 26 s, gain 1 to 8. Leave it empty to get the defaults back. | e.g. 10x2, 10x4, 20x4 |
| Frames per master dark | Frame presets | How many frames each dark session takes (1 to 99, default 30). Take them the same night as the lights, at the same temperature: a master made at another temperature adds its own noise. A new run with at least as many frames replaces the master. | 1 to 99, step 1 |
| Create dark frames | Frame presets | Makes the master dark of every Frame preset that has none, one after another, with the lens cap on. Each is a dark run of its frames; Cancel keeps the ones finished so far. It runs on Iris, so the phone may lock meanwhile; the Camera page shows its progress. |  |
| Guiding | Guiding | One calibration per camera position. A position is calibrated only while the camera sits there (picked in Optics), on a star field with tracking on; it takes about 2 minutes. The settings below are the guider's fine tuning; the defaults are a good start. |  |
| Calibrate | Guiding | Calibration: the mount nudges RA and DEC so Iris learns which way and how far the star moves per pulse. Do it once on a star field with tracking on, and again after turning the camera. |  |
| Use as DEC backlash | Guiding | Stores the backlash the calibration measured in Motus's DEC backlash setting (GoTos and jogs). |  |
| Guide automatically | Guiding | On: guiding runs by itself, with no Start button. Eyepiece: during every imaging session. Finder: whenever the mount tracks. It pauses during every move and resumes once the mount has settled (settle time in Settings › Camera). After STOP it waits until tracking starts again. Off: no guiding. | on/off |
| Centre after every GoTo | Guiding | After every GoTo (from this page, the LCD or Stellarium) with the camera behind an eyepiece, Iris plate-solves a frame and moves until the target is within 1′. Needs the star catalog on the card. | on/off |
| Guide exposure (s, 0.1–10) | Guiding | Exposure of the guide pictures and of the calibration, 0.1 to 10 s. A star must be clearly visible in it. | 0.1 to 10, step 0.1 |
| Guide gain | Guiding | Gain amplifies the sensor's signal: higher shows fainter stars sooner but adds noise. The lowest value is the cleanest. | choice |
| RA aggressiveness (0–1) | Guiding | How much of the measured error is corrected each time, 0 to 1. Lower is gentler and slower; 1 corrects it all at once and can overshoot. | 0 to 1, step 0.05 |
| DEC aggressiveness (0–1) | Guiding | How much of the measured error is corrected each time, 0 to 1. Lower is gentler and slower; 1 corrects it all at once and can overshoot. | 0 to 1, step 0.05 |
| Min move (px) | Guiding | Offsets smaller than this, in pixels, are ignored so the mount does not chase noise. | 0 to 10, step 0.1 |
| Max pulse (ms, 20–9999) | Guiding | The longest single correction pulse, in milliseconds. | 20 to 9999, step 10 |
| DEC corrections | Guiding | Which DEC directions may be corrected. North only or South only can help with DEC backlash; both directions is the normal choice. | choice |
| Settle after a move (s, 2–120) | Guiding | How long guiding waits after a GoTo, centring, nudge or jog before it guides again, so the mount has stopped shaking. | 2 to 120, step 1 |
| Camera temperature sensor | Camera temperature sensor | On by default (GPIO2; see the Hardware page of the wiki). With no NTC fitted it shows no reading ("--") and darks stay without a temperature (notemp); switch it Off to silence it. With an NTC the Camera page shows the camera's temperature after about 30 s of steady readings, and each session and dark uses the master dark of its own temperature step. |  |
| Use the camera temperature sensor | Camera temperature sensor | On by default (GPIO2; see the Hardware page of the wiki). With no NTC fitted it shows no reading ("--") and darks stay without a temperature (notemp); switch it Off to silence it. With an NTC the Camera page shows the camera's temperature after about 30 s of steady readings, and each session and dark uses the master dark of its own temperature step. | on/off |
| NTC B value (2000–6000) | Camera temperature sensor | On by default (GPIO2; see the Hardware page of the wiki). With no NTC fitted it shows no reading ("--") and darks stay without a temperature (notemp); switch it Off to silence it. With an NTC the Camera page shows the camera's temperature after about 30 s of steady readings, and each session and dark uses the master dark of its own temperature step. | 2000 to 6000, step 1 |
| NTC resistance at 25 °C (ohm, 1000–200000) | Camera temperature sensor | On by default (GPIO2; see the Hardware page of the wiki). With no NTC fitted it shows no reading ("--") and darks stay without a temperature (notemp); switch it Off to silence it. With an NTC the Camera page shows the camera's temperature after about 30 s of steady readings, and each session and dark uses the master dark of its own temperature step. | 1000 to 200000, step 1 |
| Divider resistor (ohm, 1000–200000; enter the measured value) | Camera temperature sensor | On by default (GPIO2; see the Hardware page of the wiki). With no NTC fitted it shows no reading ("--") and darks stay without a temperature (notemp); switch it Off to silence it. With an NTC the Camera page shows the camera's temperature after about 30 s of steady readings, and each session and dark uses the master dark of its own temperature step. | 1000 to 200000, step 1 |

### Settings > Network

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| OAC Iris |  | The version of OAC Iris, the firmware of the ESP32 that serves this page. |  |
| Connection |  | How this page reaches Iris: through its own WiFi or through a phone hotspot. |  |
| Address |  | The address of Iris on the network. Open https://oac.local, or https://192.168.4.1 on Iris's own WiFi (some Android phones do not find .local names). The browser warns once about the certificate. |  |
| WiFi name |  | The name of the WiFi network Iris is on. |  |
| Hotspot connection |  | Whether Iris is connected to a phone hotspot, and the signal if so. |  |
| Phone hotspots | Phone hotspots | Hotspots Iris may join, so it can reach the internet for updates. Saved hotspots. With Own WiFi off Iris tries them in this order; with Own WiFi up it joins the strongest one (the order breaks ties). With Own WiFi On, while no phone is on Iris's own WiFi, it looks for these hotspots about once a minute and joins the strongest it can see; its own WiFi stays up. With Auto it also looks while a phone is on its own WiFi, and once it has stayed joined for about 20 s with the mount at rest and no session, download or update running, its own WiFi goes down (the phone rejoins through the hotspot). A new order applies the next time it joins. Hidden hotspots (Android option) can't be joined. |  |
| Phone hotspot name | Phone hotspots | The name of your phone's hotspot, exactly as it shows on the phone. | up to 32 characters |
| Hotspot password (empty for an open hotspot) | Phone hotspots | The hotspot's password. Leave empty for an open hotspot. | up to 63 characters |
| Own WiFi password (8 or more characters) | Own WiFi | The password of Iris's own WiFi, 8 or more characters. Change it from the default. | up to 63 characters, at least 8 |

### Settings > SD card

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Card size and free space |  | Size and free space of the SD card, where pictures, sessions and the star catalog live. |  |
| Format card… |  | Erases the whole card and formats it. Everything on it is lost, so copy what you need first. |  |
| Folder check |  | What Iris found and repaired in the card's folders when it started. |  |
| Star catalog (plate solving) | Star catalog (plate solving) | The star catalog is what plate solving matches its pictures against. It lives on the SD card. This page builds the catalog from the Tycho-2 data on VizieR (CDS) and sends it to the card: about 150 MB over this phone's internet (mobile data too), a few minutes. Keep the page open; if it was closed or the internet went away, tap Build again and it goes on from the parts already on this phone. It starts only when you tap Build (here or on the “catalog missing” banner). A phone on Iris's own WiFi may have no internet: put the phone and Iris on a shared hotspot first. Or upload a stars.bin made on a PC with firmware/iris/tools/make_catalog.py, or copy it with a card reader. |  |
| Catalog on the card | Star catalog (plate solving) | How many stars the catalog holds, down to which magnitude (smaller number = brighter), and its size. |  |
| Tycho IDs for the star chart: on the card. | Star catalog (plate solving) | stars.ids gives every star of the star chart its Tycho-2 number (TYC 1234-5678-1). Plate solving does not need it. |  |
| Object catalog (search) | Object catalog (search) | Galaxies, nebulae and clusters with their common names (OpenNGC) for Point's search. This page builds objects.bin itself from OpenNGC (about 4 MB over this phone's internet); nothing of it ships with the firmware. |  |
| Catalog file (stars.bin, stars.ids or objects.bin) | Object catalog (search) | A stars.bin and stars.ids made on a PC with firmware/iris/tools/make_catalog.py, or an objects.bin from make_objects.py. Iris tells them apart. | file |
| Upload to the card | Object catalog (search) | Sends the chosen file to Iris's card in small pieces. The old one stays until the new one is complete and checked. |  |
| Build from Tycho-2 | Object catalog (search) | This page downloads Tycho-2 from VizieR (about 150 MB) with this phone's internet, builds stars.bin and stars.ids and sends them to Iris's card. What is downloaded stays on this phone until then, so an interrupted build goes on where it stopped. |  |
| Build from OpenNGC | Object catalog (search) | This page downloads OpenNGC (about 4 MB) with this phone's internet, builds objects.bin and sends it to the card. |  |
| Cancel the build | Object catalog (search) | Stops the build. What was downloaded stays on this phone: Build goes on from there. |  |
| Files on the card | Files on the card | The settings backups and Motus firmware images that Iris keeps on the card. View shows a picture; Download saves the file to the phone; Delete removes it from the card for good. |  |

### Settings > Update

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| This Iris / latest release |  | The OAC Iris firmware you run now, and the newest release found on GitHub. |  |
| Update channel |  | Stable gets the tested releases. Beta also gets test versions (pre-releases) before they become stable. Motus's update follows the same channel. Going back to Stable never installs an older version on its own. |  |
| Check for update |  | Asks GitHub for the newest release. Iris needs internet through a hotspot. |  |
| Update all to |  | Updates Motus and this Iris to the channel's latest release in one go: both files are downloaded and checked first, then Motus is updated (every setting saved to the card first, the mount cannot move meanwhile), then Iris restarts once the mount stands still. A part already on that release is skipped; if a step fails, Iris stays as it was. |  |
| Install |  | Downloads the new release, checks its signature and installs it. Iris restarts when the mount stands still. |  |
| updOlder |  | Installs the latest stable release although this Iris runs a newer beta. Asks first. |  |
| Update from files (offline) | Update from files (offline) | For updating without internet: choose the two release files from a computer, then Upload. |  |
| OAC Iris firmware (iris-firmware.bin), page included | Update from files (offline) | The OAC Iris firmware file from the release: iris-firmware.bin. | file |
| Its signature (iris-firmware.bin.sig) | Update from files (offline) | The signature file that goes with it, iris-firmware.bin.sig. Iris refuses files that are not signed. | file |
| OAC Motus | OAC Motus | OAC Motus, the firmware of the controller board. Iris updates it: the board restarts into its loader, takes the signed release and restarts. Custom builds and a board without the loader are updated with the installer. |  |
| Check for update | OAC Motus | Asks GitHub whether the latest release has a newer OAC Motus. Iris needs internet through a hotspot. |  |
| Install on Motus | OAC Motus | Saves every Motus setting to the card, then installs the firmware and compares the settings afterwards. The mount cannot move meanwhile. |  |
| OAC Iris firmware (iris-firmware.bin), page included | OAC Motus | Without internet: choose the release's motus-<board>-firmware.bin and its .sig, save them to the card, then install from the card. | file |
| Its signature (iris-firmware.bin.sig) | OAC Motus | Without internet: choose the release's motus-<board>-firmware.bin and its .sig, save them to the card, then install from the card. | file |
| Restore Motus settings | Restore Motus settings | Writes a settings backup from the card back to Motus. Backups are saved to /OAC/BACKUP before every Motus update. |  |
| Backup | Restore Motus settings | Writes a settings backup from the card back to Motus. Backups are saved to /OAC/BACKUP before every Motus update. | choice |
| Restore | Restore Motus settings | Writes a settings backup from the card back to Motus. Backups are saved to /OAC/BACKUP before every Motus update. |  |
| Phone icon | Phone icon | This is a bookmark with an icon, not an installed app. |  |
<!-- /generated:web-fields -->
