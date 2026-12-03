# Field Reference

Every field on the phone page and every setting on the board, in one place. The tables between the
`generated` markers are written from the sources by `tools/lcd_render/render.sh` (which runs `tools/wiki_fields.py`):
the settings rows come from the firmware's settings table, the phone page fields from `app/index.html` and the English
help texts in `app/lang/en.js` (the texts behind the **?** buttons). Do not edit them by hand.

Screens with pictures: [Drive LCD Guide](Drive-LCD-Guide) and [Link and Phone Guide](Link-and-Phone-Guide).
Camera boxes: [Camera and Imaging](Camera-and-Imaging).

## Contents

- [LCD and board settings](#lcd-and-board-settings)
- [LCD screens](#lcd-screens)
- [Phone page fields](#phone-page-fields)

## LCD and board settings

One table in the Drive firmware is the single source of these rows: the LCD's Settings, Network, Motors and System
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
| `ownwifi` | Network | Own WiFi | choice |  | On |  | Auto, On, Off | The Link's own WiFi network. On: always up. Auto: the saved hotspot first, its own WiFi only while none is joined. Off: never. |
| `rasteps` | Motors > RA | RA Steps | number | 100.0 to 999.9 | 881.2 | st/deg |  | Microsteps per degree of the axis: motor steps times microstepping times gear ratio, divided by 360. A wrong value makes GoTo miss. |
| `racur` | Motors > RA | RA Current | number | 100 to 707 | 707 | mA |  | Motor run current in mA. Higher is stronger but hotter; too low loses steps. |
| `rahold` | Motors > RA | RA Hold | number | 0 to 100 | 50 | % |  | Current kept while standing still, as a percent of the run current. Lower runs cooler. |
| `rachop` | Motors > RA | RA Mode | choice |  | Stealth |  | Stealth, Spread | Driver mode: Stealth is quiet, Spread gives more torque at speed. |
| `rainv` | Motors > RA | RA Invert | on/off |  | Off |  | Off, On | Reverses the motor direction. Use it when the axis turns the wrong way. |
| `raspd` | Motors > RA | RA Speed | number | 100 to 2400 | 1200 | st/s |  | Top speed of the axis in microsteps per second. Lower it if the motor stalls. |
| `raacc` | Motors > RA | RA Accel | number | 100 to 9999 | 6000 | st/s2 |  | How quickly the axis speeds up and slows down, in microsteps per second squared. Lower is gentler. |
| `decsteps` | Motors > DEC | DEC Steps | number | 100 to 9999 | 2000 | st/deg |  | Microsteps per degree of the axis: motor steps times microstepping times gear ratio, divided by 360. A wrong value makes GoTo miss. |
| `deccur` | Motors > DEC | DEC Current | number | 100 to 707 | 707 | mA |  | Motor run current in mA. Higher is stronger but hotter; too low loses steps. |
| `dechold` | Motors > DEC | DEC Hold | number | 0 to 100 | 50 | % |  | Current kept while standing still, as a percent of the run current. Lower runs cooler. |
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
| `trackboot` | System | Start track | on/off |  | Off |  | Off, On | Start tracking as soon as the controller powers on. |
| `knobinv` | System | Knob invert | on/off |  | Off |  | Off, On | Reverses the direction of the LCD knob. |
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
| Status | Bottom bar | `click: menu`, `click: STOP` while moving, or the warning: SET DATE & TIME, SET DATE, SET TIME, REBOOTED - SET TIME, BELOW MIN ALT, NOT SAVED YET (a setting waits for the flash write until the mount is idle), a driver fault. |
| Point confirm | Alt, Az, Sun | Altitude, azimuth and Sun distance of the target (GO). |
| Point confirm | Move dRA dDE | The correction a SYNC makes (h:m, degrees); BIG JUMP - CHECK above 5°. |
| Refused | Reason | BELOW HORIZON (altitude and minimum), TOO CLOSE TO SUN (distance, minimum 15°), INVALID INPUT. |
| Adjust | Pos | Axis position in motor steps from home. |
| Adjust | Step | Steps per knob detent and that angle. |
| Adjust options | Step | RA, DEC: 10, 100, 1000, 10000, 50000; AZ, ALT: 100, 1000, 10000, 60000, 300000; Focus: 1, 10, 100, 1000, 10000 (default the middle one). |
| Setup | Date, Time | Local date and time (`----------`, `--:--:--` until set; not kept across power cycles). |
| Setup | UTC offset | Hours, -12 to +14. |
| Setup | Latitude, Longitude | Site, degrees and arc-minutes with N/S, E/W. |
| Setup | Polar alt | Read-only: the latitude without its sign, the polar axis elevation. |
| Network | Mode | Own WiFi, Hotspot, Connecting, Off, No Link (silent 5 s). |
| Network | Name, IP, Clients | The Link's WiFi name, address and phones on its access point; dBm signal in Hotspot mode. |
| Drivers | Per axis | `--`, none, test, OK, No UART, No data, Hot, Overtemp, Open A/B/A+B, Short A/B, Reset, Drv err. |
| Drivers | Footer | `A x% B y% n<samples> G<gstat>` of the selected axis. |
| Saver | | Clock, state, RA/DEC (or the warning); after 2 minutes idle or tracking. |

## Phone page fields

Every field with a **?** button, page by page. "shown" = a read-only value; "choice" = a menu; limits as the page
enforces them.

<!-- generated:web-fields -->
### Status

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| State (big line) |  | What the mount is doing now: idle, tracking the sky, slewing (a GoTo), moving by hand, parking, homing, parked, or in a fault. |  |
| Optics |  | The eyepiece and Barlow in the light path now. Plate solving, guiding and the FITS headers use its pixel scale; switching asks first. | choice |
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

### Align

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Home | Home | Home is the position every axis counts from, the RA limits and the meridian flip too. Set it by eye at the OAE marks; after fine polar alignment, refine it by plate solving. |  |
| Set RA/DEC home | Home | Takes where RA and DEC are now as their home (zero). Do it only with the mount in its home position. |  |
| Set AZ/ALT home | Home | Takes where AZ and ALT are now as their home position. |  |
| Set home all | Home | Takes the current position of every axis as home. |  |
| Refine by solving | Home | Opens Solve & sync, where Set home from solve corrects the home you set by eye, so the RA limits and the meridian flip count from the true home. |  |
| Easy start | Easy start | A guided alignment on one or two bright stars: GoTo, centre it on the cross (pad or plate solving), SYNC. |  |
| Finish | Pick a star | Ends the alignment. One star is enough; the second one only shows how good the alignment is. |  |
| Solve & Sync | Centre it | Plate solving: the camera takes a picture, the Link finds its stars in the catalog and works out where the telescope really points, then syncs the mount. It needs the star catalog and a few stars in view. |  |
| SYNC | Centre it | SYNC tells the mount that what it points at right now is this object. It corrects the mount's idea of its position and does not move it. |  |
| N / S / E / W pad | Centre it | Hold a button to move the mount; it stops when you let go. N, S, E, W are sky directions. The speed is chosen below. |  |
| Speed | Centre it | Speed of the direction buttons: Guide is the slowest (fine nudges), then Center and Find, and Max for crossing the sky. | choice |
| Pick another | Centre it | Shows another suitable star, for when you cannot see this one. |  |
| Start over | Done | Starts the alignment again from the first star. |  |
| Solve & sync | Solve & sync | Plate solving finds out where the telescope really points by matching the stars in a camera picture against the star catalog on the SD card. |  |
| Solve | Solve & sync | Takes a picture and solves it: shows the real position, the rotation and the pixel scale. Nothing moves. |  |
| Sync | Solve & sync | Tells the mount its position is the solved one. It corrects the mount without moving it. |  |
| Set home from solve | Solve & sync | Use it after fine polar alignment (the polar error would land in the RA home), with tracking on. Shown after a solve near home (both axes within 30° of home, DEC turned 15-30° off the pole with N on the pad, a correction under 5°; northern sites only). It corrects the home you set by eye at the marks, so the RA limits and the meridian flip count from the true home, not only the pointing. Nothing moves. |  |
| Solve + GoTo again | Solve & sync | Syncs to the solved position, then sends the mount to the target again so it lands closer. |  |
| Polar alignment | Polar alignment | Polar alignment points the RA axis at the celestial pole. That keeps stars from drifting in long exposures and eases guiding. It uses plate solving. |  |
| Start | Polar alignment | Starts: solve, turn RA, solve again. Then it tells you how to turn the AZ and ALT adjusters. |  |
| Automatic | Polar alignment | Polar alignment, then the ALT and AZ motors move by the error and it solves again, until both are under 3′ (at most 5 rounds). Needs both motors and a tracking mount. Any STOP ends it; it stops by itself when the error grows twice in a row. |  |
| Solve again | Polar alignment | Solves again after you turned an adjuster, to show the error that is left. |  |
| Correct ALT | Polar alignment | Moves ALT by the advised amount with its motor, when the ALT axis is fitted, and waits until it stops. Once per result; then Solve again. |  |
| Correct AZ | Polar alignment | Moves AZ by the advised amount with its motor, when the AZ axis is fitted, and waits until it stops. Once per result; then Solve again. |  |
| Exposure (s) | Advanced | Exposure of the solve picture. 2 to 4 s at gain 8 is a good start; it needs about 8 stars. | 0.01 to 50, step 0.5, default 2 |
| Gain (×1–×16) | Advanced | Gain amplifies the sensor's signal: higher shows fainter stars sooner but adds noise. The lowest value is the cleanest. | 1 to 16, step 1, default 8 |
| Search radius (°, 0.5–10) | Advanced | How far from the mount's position the solver looks, in degrees (default 5). Wider finds a mount that is far off but takes longer. | 0.5 to 10, step 0.5, default 5 |
| RA turn (°) | Advanced | How far RA turns between the two solves, 15 to 90 degrees. A bigger turn is more accurate. | -90 to 90, step 5, default 60 |
| Use measured | Advanced | Sets the camera lens focal length so the optics give the scale the last solve measured. |  |

### Point

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Coordinates | Coordinates | Type a position by hand, then Check target to see the details before anything moves. JNow means the coordinates of today's sky, as the LCD shows. |  |
| RA | Coordinates | Right ascension: the sky's version of longitude, written hours:minutes:seconds. With Dec it names a spot on the sky. | e.g. 12:34:56 |
| Dec | Coordinates | Declination: the sky's latitude in degrees. +90 is the north celestial pole, 0 the celestial equator, -90 the south pole. | e.g. +45:30:00 |
| Check target | Coordinates | Checks the typed position (height above the horizon, distance from the Sun, minimum altitude) and opens a card with GO and SYNC. Nothing moves yet. |  |
| Catalog | Catalog | Search stars, planets, the Moon and deep-sky objects by name or number, for example M31 or Vega. Tap a result to see it and go there. |  |
| Above the horizon only | Catalog | Hides objects that are below the horizon right now. | on/off |
| GO | Target card | GoTo: the mount slews to the object and then tracks it. Read the warning line first. Never point a telescope at the Sun. |  |
| SYNC | Target card | SYNC tells the mount that what it points at right now is this object. It corrects the mount's idea of its position and does not move it. |  |
| Alt | Target card | Altitude: the angle above the horizon in degrees. 0 is on the horizon, 90 straight up. | shown |
| Az | Target card | Azimuth: the compass direction in degrees. 0 is north, 90 east, 180 south, 270 west. | shown |
| Sun distance | Target card | The angle between the object and the Sun. The mount refuses targets too close to the Sun, which is dangerous for eyes and sensors. | shown |

### Adjust

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Axis tabs | Axis | Choose the axis to move: RA and DEC are the main axes, AZ and ALT adjust the polar alignment, Focus is the focuser. |  |
| Step sizes | Step size | Step sizes for the minus and plus buttons below: tap a size, then minus or plus moves the axis by that amount. |  |
| N / S / E / W pad | Hold to move | Hold a button to move the mount; it stops when you let go. N, S, E, W are sky directions. The speed is chosen below. |  |
| Speed | Hold to move | Speed of the direction buttons: Guide is the slowest (fine nudges), then Center and Find, and Max for crossing the sky. | choice |
| Position | Focus tab | The focuser's position in half steps, counted from its zero. Set the zero wherever suits you. |  |
| In (hold) / Out (hold) | Focus tab | Hold In or Out to run the focuser; it stops when you let go. For small changes use the Go to field. |  |
| Target position | Focus tab | The focuser position to run to, in half steps. | from 0 |
| Set zero | Focus tab | Calls the focuser's current position zero. |  |
| Autofocus | Autofocus | Autofocus: the focuser sweeps through a range while the camera measures how sharp a star is, then it goes to the sharpest position. |  |
| Autofocus curve | Autofocus | Star sharpness at each focuser position. The peak is the best focus. |  |
| Backlash (half steps) | Advanced | Gearbox slack: on a reversal the motor turns this far first without counting it. 0 = off. | 0 to 2000, step 1 |
| Range (steps) | Advanced | How far the focuser sweeps in total, in steps. Start with a range wide enough to pass through focus. | from 1, default 2000 |
| Step | Advanced | The distance between two measurements, in steps. A smaller step is finer but slower. | from 1, default 200 |
| Sync on target | Options | Tells the mount it points exactly at the last target (SYNC). Use it after centring the object by hand. |  |
| Go home | Options | Moves every axis back to its home position. |  |

### Camera

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Capture to SD |  | Saves one picture of the live view to the SD card as a JPEG. |  |
| Imaging session | Imaging session | Long exposures saved to the SD card and stacked at the end. The results come under the progress line: a stack is the frames lined up on the stars and averaged into one cleaner picture, a JPEG to look at and a FITS for astro software; RAW frames are the single exposures. |  |
| Exposure (s, 0.01–50) | Imaging session | Exposure time of each frame, 0.01 to 50 s. Longer shows fainter stars, but stars trail if tracking or the polar alignment is poor. | 0.01 to 50, step 0.01, default 2 |
| Frames (1–999) | Imaging session | How many frames to take. They are stacked at the end: more frames mean less noise. | 1 to 999, step 1, default 10 |
| Gain (×1–×16) | Imaging session | Gain amplifies the sensor's signal: higher shows fainter stars sooner but adds noise. The lowest value is the cleanest. | 1 to 16, step 1, default 1 |
| Target name (letters, digits, -) | Imaging session | A name for the session; it names its folder on the SD card. Letters, digits and dashes only. | up to 16 characters |
| Create dark frames | Imaging session | Makes the master darks for a list of exposure and gain pairs, one after another, with the lens cap on. The list is under Advanced (default: 10, 20, 30 and 50 s at x1, x4 and x8). Each pair is a dark session of its frames; a pair that already has a master dark is skipped, so delete one under Files to make it again. Cancel keeps the pairs finished so far. It runs on the Link, so the phone may lock meanwhile. |  |
| Guide during the session | Guide during the session | Autoguiding watches a star and corrects the mount's tracking with tiny RA and DEC pulses, so the star stays on the same pixel in long exposures. |  |
| Start guiding | Guide during the session | Starts correcting: from the session's frames while a session is imaging, otherwise as Guide from (Advanced) says. Calibrate first (Advanced). Any STOP, GoTo or move ends guiding. |  |
| RMS line | Guide during the session | Guiding error (RMS): the typical wobble of the star in arc-seconds, in RA, in DEC and together. Smaller is better. |  |
| Guide graph | Guide during the session | The star's offset over the last 60 frames: solid line RA, dashed line DEC. A flat line near the middle is good guiding. |  |
| Correct the polar error from the guide drift (ALT/AZ motors) | Guide during the session | While guiding, the Link measures the slow DEC drift the guider keeps cancelling and moves ALT/AZ a little between frames to remove the polar error behind it. Off by default; needs the ALT and AZ motors and the Drive's clock. It turns itself off when a correction made the drift worse. | on/off |
| Live view size | Advanced: live view | Size of the live view picture. Bigger is sharper but slower over WiFi. | choice |
| Live view JPEG quality (lower = better) | Advanced: live view | JPEG compression of the live view. A lower number means better quality and bigger pictures. | 4 to 63 |
| Auto exposure | Advanced: live view | Auto exposure: the camera picks the exposure time itself. Switch it off for a fixed exposure, as you need at night. | on/off |
| Exposure | Advanced: live view | Exposure time of the live view when auto exposure is off. Longer shows fainter stars but updates more slowly. | from 0 |
| Auto gain | Advanced: live view | Auto gain: the camera picks the sensor amplification itself. Switch it off for a fixed gain. | on/off |
| Gain | Advanced: live view | Gain amplifies the sensor's signal: higher shows fainter stars sooner but adds noise. The lowest value is the cleanest. | from 0 |
| Flip vertical | Advanced: live view | Turns the picture upside down. Use it when the camera sits the other way up. | on/off |
| Mirror | Advanced: live view | Mirrors the picture left to right. A diagonal or mirror in the light path reverses the view. | on/off |
| Optics | Telescope & optics | The eyepiece and Barlow in the light path now. Plate solving, guiding and the FITS headers use its pixel scale; switching asks first. | choice |
| Dark frames | Dark frames | Makes the master darks for a list of exposure and gain pairs, one after another, with the lens cap on. The list is under Advanced (default: 10, 20, 30 and 50 s at x1, x4 and x8). Each pair is a dark session of its frames; a pair that already has a master dark is skipped, so delete one under Files to make it again. Cancel keeps the pairs finished so far. It runs on the Link, so the phone may lock meanwhile. |  |
| Pairs (seconds x gain) | Dark frames | The exposure and gain pairs Create dark frames makes, written seconds x gain and separated by commas, for example 10x1, 10x4, 30x1. Up to 24 pairs, 0.01 to 50 s, gain 1 to 16. Leave it empty to get the defaults back. | e.g. 10x1, 10x4, 20x1 |
| Frames per pair | Dark frames | How many frames each dark session takes (1 to 99, default 10). More frames mean less noise in the master dark. | 1 to 99, step 1 |
| Guide settings | Guide settings | Fine tuning of the guider. The defaults are a good start. |  |
| Guide from | Guide settings | Where the guider gets its pictures: short exposures of its own, or the frames of the running imaging session. | choice |
| Exposure for calibration and short exposures (s, 0.1–10) | Guide settings | Exposure of the guide pictures and of the calibration, 0.1 to 10 s. A star must be clearly visible in it. | 0.1 to 10, step 0.1, default 2 |
| Calibrate | Guide settings | Calibration: the mount nudges RA and DEC so the Link learns which way and how far the star moves per pulse. Do it once on a star field with tracking on, and again after turning the camera. |  |
| RA aggressiveness (0–1) | Guide settings | How much of the measured error is corrected each time, 0 to 1. Lower is gentler and slower; 1 corrects it all at once and can overshoot. | 0 to 1, step 0.05 |
| DEC aggressiveness (0–1) | Guide settings | How much of the measured error is corrected each time, 0 to 1. Lower is gentler and slower; 1 corrects it all at once and can overshoot. | 0 to 1, step 0.05 |
| Min move (px) | Guide settings | Offsets smaller than this, in pixels, are ignored so the mount does not chase noise. | 0 to 10, step 0.1 |
| Max pulse (ms, 20–9999) | Guide settings | The longest single correction pulse, in milliseconds. | 20 to 9999, step 10 |
| DEC corrections | Guide settings | Which DEC directions may be corrected. North only or South only can help with DEC backlash; both directions is the normal choice. | choice |
| Use as DEC backlash | Guide settings | Stores the backlash the calibration measured in the Drive's DEC backlash setting (GoTos and jogs). |  |

### Files

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Imaging sessions | Imaging sessions | The long-exposure sessions on the SD card, newest first. Tap one for its stack, its frames and downloads. Files are saved at full size, exactly as stored. |  |
| Files on the card | Files on the card | Every folder the Link writes. View shows a JPEG or FITS at full size; Download saves the file to the phone; Delete removes it from the card for good. A folder a session or an update is writing to waits until it is done. |  |

### Settings > Setup

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Set clock from phone |  | Sends the phone's date, time and time zone to the mount. |  |
| Use phone location |  | Gets your position from the phone's GPS through a small GitHub page (needs internet), then sets the mount's site. |  |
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
| Motors | Motors | Motor and gear settings of each axis, stored on the board. Change them with the mount stopped. |  |

### Settings > Optics

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Name (optional) | 1 · Telescope | Any name for the telescope, shown in the list. Optional. | up to 23 characters |
| Telescope focal length (mm) | 1 · Telescope | The telescope's focal length, printed on the tube (700 mm for the 76/700). | 100 to 5000 |
| Aperture (mm) | 1 · Telescope | The main mirror or lens diameter (76 mm). Used for the exit pupil and the f-ratio. | 20 to 500 |
| New telescope | 1 · Telescope | Starts empty: deletes the eyepieces, Barlows and presets so you can enter another telescope. |  |
| Eyepiece (mm) | 2 · Eyepieces and Barlows | Focal length printed on the eyepiece, mm. | 2 to 60 |
| Apparent field (°, optional) | 2 · Eyepieces and Barlows | Apparent field of the eyepiece in degrees (Plössl about 50°). Leave empty when not known. | 20 to 120, e.g. 50 |
| Factor (2 = 2× Barlow, 0.5 = reducer) | 2 · Eyepieces and Barlows | 2 for a 2× Barlow, 3 for 3×, 0.5 for a 0.5× reducer. No Barlow is always there. | 0.2 to 6 |
| 3 · Presets | 3 · Presets | Rows are eyepieces, columns Barlows. A ticked cell is a preset: its pixel scale, field and magnification show below. |  |
| Preset list | 3 · Presets | Your presets with their pixel scale, field and magnification. Use switches to one (after a confirm); a warning means part of the light misses the camera lens. |  |
| Camera | Camera | Afocal: the camera looks through the eyepiece. Prime focus: the bare sensor at the focus, no eyepiece or lens. Each mode has its own presets. | choice |
| Camera lens focal length (mm) | Camera | The camera module's own lens. About 3.6 mm on OV5640 modules; a plate solve can measure it (Use measured). | 1 to 100 |
| Pixel size (µm) | Camera | The sensor's pixel size: 1.4 µm on the OV5640. | 0.5 to 20 |
| Stack JPEG red gain (0 = auto) | Camera | White balance of the stack's colour JPEG only (the FITS keeps the sensor's colours). 0 and 0: measured from each stack (grey world). Set both (0.25-4) to fix them, e.g. from a calibration on a white target. | 0 to 4 |
| Stack JPEG blue gain (0 = auto) | Camera | White balance of the stack's colour JPEG only (the FITS keeps the sensor's colours). 0 and 0: measured from each stack (grey world). Set both (0.25-4) to fix them, e.g. from a calibration on a white target. | 0 to 4 |

### Settings > Network

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| OAFE Link |  | The version of OAFE Link, the firmware of the ESP32 that serves this page. |  |
| Connection |  | How this page reaches the Link: through its own WiFi or through a phone hotspot. |  |
| Address |  | The address of the Link on the network, for example to type into a browser. |  |
| WiFi name |  | The name of the WiFi network the Link is on. |  |
| Hotspot connection |  | Whether the Link is connected to a phone hotspot, and the signal if so. |  |
| Phone hotspots | Phone hotspots | Hotspots the Link may join, so it can reach the internet for updates, the star catalog and planes. |  |
| Phone hotspot name | Phone hotspots | The name of your phone's hotspot, exactly as it shows on the phone. | up to 32 characters |
| Hotspot password (empty for an open hotspot) | Phone hotspots | The hotspot's password. Leave empty for an open hotspot. | up to 63 characters |
| Own WiFi password (8 or more characters) | Own WiFi | The password of the Link's own WiFi, 8 or more characters. Change it from the default. | up to 63 characters, at least 8 |

### Settings > SD card

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| Card size and free space |  | Size and free space of the SD card, where pictures, sessions and the star catalog live. |  |
| Format card… |  | Erases the whole card and formats it. Everything on it is lost, so copy what you need first. |  |
| Folder check |  | What the Link found and repaired in the card's folders when it started. |  |
| Star catalog (plate solving) | Star catalog (plate solving) | The star catalog is what plate solving matches its pictures against. It lives on the SD card. |  |
| Catalog on the card | Star catalog (plate solving) | How many stars the catalog holds, down to which magnitude (smaller number = brighter), and its size. |  |
| Catalog file (stars.bin) | Star catalog (plate solving) | A stars.bin made on a PC with firmware/link/tools/make_catalog.py. | file |
| Upload to the card | Star catalog (plate solving) | Sends the chosen stars.bin to the Link's card in small pieces. The old catalog stays until the new one is complete and checked. |  |
| Build from Tycho-2 | Star catalog (plate solving) | The Link downloads Tycho-2 from CDS over the joined hotspot (about 160 MB) and writes stars.bin itself. |  |
| Cancel the build | Star catalog (plate solving) | Stops the build and deletes what it downloaded. |  |

### Settings > Update

| Field | Section | What it is | Values |
| --- | --- | --- | --- |
| This Link / latest release |  | The OAFE Link firmware you run now, and the newest release found on GitHub. |  |
| Update channel |  | Stable gets the tested releases. Beta also gets test versions (pre-releases) before they become stable. The Drive's update follows the same channel. Going back to Stable never installs an older version on its own. |  |
| Check for update |  | Asks GitHub for the newest release. The Link needs internet through a hotspot. |  |
| Update all to |  | Updates the Drive and this Link to the channel's latest release in one go: both files are downloaded and checked first, then the Drive is updated (every setting saved to the card first, the mount cannot move meanwhile), then the Link restarts once the mount stands still. A part already on that release is skipped; if a step fails, the Link stays as it was. |  |
| Install |  | Downloads the new release, checks its signature and installs it. The Link restarts when the mount stands still. |  |
| updOlder |  | Installs the latest stable release although this Link runs a newer beta. Asks first. |  |
| Update from files (offline) | Update from files (offline) | For updating without internet: choose the two release files from a computer, then Upload. |  |
| OAFE Link firmware (bridge-firmware.bin), page included | Update from files (offline) | The OAFE Link firmware file from the release: bridge-firmware.bin. | file |
| Its signature (bridge-firmware.bin.sig) | Update from files (offline) | The signature file that goes with it, bridge-firmware.bin.sig. The Link refuses files that are not signed. | file |
| OAFE Drive | OAFE Drive | OAFE Drive, the firmware of the controller board. The Link updates it: the board restarts into its loader, takes the signed release and restarts. Custom builds and a board without the loader are updated with the installer. |  |
| Check for update | OAFE Drive | Asks GitHub whether the latest release has a newer OAFE Drive. The Link needs internet through a hotspot. |  |
| Install on the Drive | OAFE Drive | Saves every Drive setting to the card, then installs the firmware and compares the settings afterwards. The mount cannot move meanwhile. |  |
| OAFE Link firmware (bridge-firmware.bin), page included | OAFE Drive | Without internet: choose the release's robin-<board>-firmware.bin and its .sig, save them to the card, then install from the card. | file |
| Its signature (bridge-firmware.bin.sig) | OAFE Drive | Without internet: choose the release's robin-<board>-firmware.bin and its .sig, save them to the card, then install from the card. | file |
| Restore Drive settings | Restore Drive settings | Writes a settings backup from the card back to the Drive. Backups are saved to /OAFE/BACKUP before every Drive update. |  |
| Backup | Restore Drive settings | Writes a settings backup from the card back to the Drive. Backups are saved to /OAFE/BACKUP before every Drive update. | choice |
| Restore | Restore Drive settings | Writes a settings backup from the card back to the Drive. Backups are saved to /OAFE/BACKUP before every Drive update. |  |
<!-- /generated:web-fields -->
