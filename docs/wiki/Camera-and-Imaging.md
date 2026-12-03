# Camera and Imaging

The ESP32-S3 CAM on the eyepiece does all camera work on the Link: live view, captures, long RAW exposures saved as
FITS and stacked on the board, dark frames, plate solving, polar alignment by solving, autoguiding and autofocus. Camera
frames never go through the Drive; guide pulses and solve syncs are ordinary LX200 commands to it. Words you may not
know: [Glossary](Glossary).

## Contents

- [Live view and captures](#live-view-and-captures)
- [Telescope and optics](#telescope-and-optics)
- [Imaging sessions](#imaging-sessions)
- [Dark frames](#dark-frames)
- [White balance of the stack JPEG](#white-balance-of-the-stack-jpeg)
- [Files on the card](#files-on-the-card)
- [Plate solving](#plate-solving)
- [Polar alignment by solving](#polar-alignment-by-solving)
- [Autoguiding](#autoguiding)
- [Autofocus](#autofocus)
- [Limits of this camera](#limits-of-this-camera)

## Live view and captures

![Live view and controls](images/web-camera-controls.png)

| Field | What it is |
| --- | --- |
| Live view | The camera's picture (MJPEG). One viewer at a time: the stream closes when you leave the page. It pauses during an imaging session and while the guider takes its own exposures. |
| Full frame line | The field of view and pixel scale of the optics preset in use (`1.02° × 0.76° · 1.43″/px`). |
| **Capture to SD** | Saves one live-view picture to the card as a JPEG (`DCIM/OAE_nnnn.jpg`). **Retry** restarts a stream that dropped. |
| **Live view size** | QVGA up to QXGA. Bigger is sharper but slower over WiFi. |
| **Live view JPEG quality** | 4 to 63; lower is better quality and bigger pictures. |
| **Auto exposure**, **Exposure** | Switch auto exposure off for a fixed exposure (needed at night); the slider sets it. |
| **Auto gain**, **Gain** | The same for the sensor gain; the lowest gain is the cleanest. |
| **Flip vertical**, **Mirror** | Turn the picture upside down / mirror it (a diagonal reverses the view). |
| Sensor line | Sensor, frame size and frame rate (`OV5640 · 1280×960 · 12 fps`). |

## Telescope and optics

The Link works out the pixel scale and field of view from the telescope, the eyepiece, the Barlow and the camera
lens. Plate solving starts its search at that scale, guiding converts pixels to arc-seconds with it, and every FITS file
gets `FOCALLEN`, `XPIXSZ`/`YPIXSZ`, `PIXSCALE`, `TELESCOP` and the eyepiece and Barlow in a comment (Siril and ASTAP read
them).

A fresh Link has none of this set up: no telescope, eyepieces, Barlows or presets. Until a telescope and a preset in use
exist the pixel scale is unknown: plate solving and polar alignment refuse to start ("set up the telescope and a preset
in Settings > Optics first"), FITS files get no optics cards, and guiding runs on its own calibration's scale.

Settings > Optics sets it up in three steps:

| 1. Telescope | 2. Eyepieces and Barlows | 3. Presets |
| --- | --- | --- |
| ![Telescope](images/web-settings-optics-1.png) | ![Eyepieces](images/web-settings-optics-2.png) | ![Presets](images/web-settings-optics-3.png) |

1. **Telescope**: name (optional, up to 23 characters), **focal length** (100 to 5000 mm, 700 for the stock 76/700)
   and **aperture** (20 to 500 mm), then **Save**. Steps 2 and 3 stay greyed out until a telescope is saved. **New
   telescope** starts empty (the lists and presets go, the camera settings stay).
2. **Eyepieces and Barlows**: add, edit (pencil) or remove eyepieces (focal length 2 to 60 mm, optional apparent field
   20 to 120°; up to 8) and Barlows or reducers (factor 0.2 to 6, up to 6; "none" is always there). Removing one also
   removes the presets that use it.
3. **Presets**: a grid of eyepieces (rows) by Barlows (columns, "none" first). Tick a cell and that combination becomes
   a preset (up to 16), with its pixel scale. The list below shows each preset's pixel scale, field and magnification,
   and a ⚠ warning when the exit pupil is wider than the camera lens (about 1.5 mm: light lost, "vignetting likely",
   e.g. the 25 mm) or the eyepiece's field circle is narrower than the frame. **Use** switches to it; the pencil
   renames it ("Moon", "Deep sky"). With the camera at prime focus the grid is one row: a preset per Barlow. The same
   eyepiece may be a preset with and without a Barlow (two cells). Each tick or untick waits for the Link's answer: the
   lists dim and "Saving..." shows meanwhile, a tap with no answer is tried once more, and if the Link still does not
   answer, "Not saved: no answer from the Link" shows and the grid goes back to what the Link has stored.

![Camera settings](images/web-settings-optics-camera.png)

**Camera** (below the steps):

| Field | What it is |
| --- | --- |
| **Camera** | **Afocal** (the camera looks through the eyepiece with its own lens) or **Prime focus** (the bare sensor at the focus). Each mode keeps its own presets. |
| **Camera lens focal length** | The module's own lens, about 3.6 mm on OV5640 modules (only typical: after a good plate solve, **Use measured** sets it from the measured scale). |
| **Pixel size** | 1.4 µm on the OV5640. |
| **Stack JPEG red gain**, **blue gain** | White balance of the stack's colour JPEG only (0 and 0 = automatic). |

The **Optics** chip on the Status page and on the Camera page shows the preset in use with its pixel scale:

![Optics on the Camera page](images/web-camera-optics.png)

Picking another opens a confirm ("Switch to 12.5 mm + 3x? Pixel scale 0.48″/px, plate solving and guiding use it.")
and only **Switch** changes it. The same confirm comes with every other change of the preset in use (Use in the list,
the camera mode, unticking it, removing its eyepiece or Barlow: the first other preset of the mode takes over, or none,
and then plate solving is refused until a preset is in use). While an imaging session, a plate solve or guiding runs, the
Link refuses anything that would change the pixel scale (stop it first).

Defaults: nothing is set up (no telescope, eyepieces, Barlows or presets), only the camera's own values: the OV5640
afocal behind the eyepiece through its ~3.6 mm lens, 1.4 µm pixels. Lists saved on the Link earlier stay as they are
after an update. For example a 76/700 telescope with a 12.5 mm eyepiece gives about 1.43″/px and a 1.02 x 0.76° frame.

## Imaging sessions

| Done, with the stack | Running |
| --- | --- |
| ![Session](images/web-camera-session.png) | ![Running](images/web-camera-session-running.png) |

| Field | What it is |
| --- | --- |
| **Exposure** | Each frame, 0.01 to 50 s. Longer shows fainter stars, but stars trail if tracking or polar alignment is off. |
| **Frames** | 1 to 999. They are stacked at the end: more frames, less noise. |
| **Gain** | x1 to x16. Higher shows fainter stars sooner but adds noise. |
| **Target name** | Letters, digits and dashes, up to 16; names the session folder. |
| **Dark** | Makes this session a dark-frame session (cap on), see below. |
| **Start session** / **Stop** | Stop keeps (and stacks) the frames so far; during stacking it ends the stack (the frames stay). |
| Progress line | `exposing frame 5 of 12…`, `saving`, `stacking`, `done, 12 of 12 frames, stack below`. |
| **Overexposed** warning | More than about 1 % of the last frame at full scale: use a shorter exposure or less gain. |
| Stack picture | The stretched stack in colour, full size, scaled to the screen. |
| Files | **Stack JPEG**, **Stack FITS**, **session.txt**, and every **RAW frame**: downloads at full size (saved to the phone, the page stays). |
| **All sessions and files on the card** | Opens the Files page: every session, previews, downloads, delete ([Files and Sessions](Files-and-Sessions)). |

The Link takes long RAW exposures with the OV5640 (full driver frame, 8-bit RAW, Bayer BGGR), saves each to the card
as FITS and stacks them (aligned on the stars) when the last one is in. Live view, captures and autofocus wait while it
runs.

Timing: the first frame comes **60 s after Start** (the sensor settles); then each frame takes one exposure (from about
10 s up) or 2 x the exposure plus about 5 s to write (9.8 MB at about 2 MB/s) for short ones.

## Dark frames

Tick **Dark**, put the cap on and run a session with the exposure and gain of your lights (10 frames or more). Its stack
becomes the **master dark** for that exposure and gain (a newer one replaces it). Every later light session with the
same exposure and gain subtracts it before stacking (hot pixels and the ~67 ADU black level go); session.txt and the
stack FITS (`HISTORY`) say so. No matching master dark: the stack is made without.

## White balance of the stack JPEG

The stack JPEG is white-balanced from the stack itself (grey world above each colour's black level). The FITS keeps
the sensor's colours; its header and session.txt record the gains. Settings > Optics > Camera can fix the red and blue
gains instead (0 and 0 = automatic).

## Files on the card

All of these can be viewed, downloaded and deleted from the phone: [Files and Sessions](Files-and-Sessions).

`<id>` is `YYYYMMDD-HHMMSS_<target>_<exp>s_x<count>` (phone UTC time), or `S0001_<target>_...` without a time.

```
OAFE/RAW/<id>/<id>_0001.fits ...   RAW frames (16-bit FITS, BAYERPAT BGGR), Siril / DeepSkyStacker ready
OAFE/RAW/<id>/session.txt          settings, sensor registers, per-frame light level and stats, alignment, noise check
OAFE/STACK/<id>_stack.fits         the mean (32-bit float, 0..1), still Bayer: debayer BGGR in Siril
OAFE/STACK/<id>_stack.jpg          the stack in colour, full 2556x1920 (bilinear demosaic, stretched)
OAFE/DARK/<exp>s_g<gain>_dark.fits master dark (32-bit float), the stack of a Dark session
DCIM/OAE_nnnn.jpg                  Capture to SD pictures
```

## Plate solving

![Plate solve](images/web-camera-solve.png)

The Link finds where the telescope really points by matching a short RAW exposure against the star catalog on the
card (`OAFE/CATALOG/stars.bin`, [Star Catalog](Star-Catalog)), near the mount's position (5° around it by default).

| Field | What it is |
| --- | --- |
| **Exposure**, **Gain** | Of the solve picture: 2 to 4 s at gain 8 is a good start. |
| **Solve** | Takes the picture and solves it (about 3 x the exposure, then the search: a few seconds once a first solve has stored the scale, longer the first time). Nothing moves. |
| **Sync** | Tells the Drive it points at the solved position. |
| **Solve + GoTo again** | Reads the Drive's target, solves, syncs and goes to the target again, so it lands closer. |
| **Use measured** | After a solve whose scale differs from the preset's: sets the camera lens focal length from the measured scale. |
| Result | **RA**, **Dec** (of date), **Rotation** (camera angle, "mirrored" when flipped), **Scale** (″/px), **Fit error** (″), **Off from the mount** (RA and Dec, arc-minutes), and the Sync state. |

A solve needs about **8 or more stars** in the frame. Tycho-2 has only 14 to 17 stars down to magnitude 12 in the ~1°
field near the galactic poles, so pick a field with brighter stars (or the Milky Way) and a longer exposure if it says
"too few stars". Switch the optics preset when you change the eyepiece or Barlow.

## Polar alignment by solving

![Polar alignment](images/web-camera-polar.png)

1. Point roughly at the pole region (any field with stars works), set the **RA turn** (default 60°, a bigger turn is
   more accurate) and **Start**.
2. The Link solves, turns RA, solves again and shows **"Raise/Lower ALT by x′"** and **"Turn AZ left/right by y′"**
   (as seen from behind the mount, facing the pole). If the turn would pass the RA limit it turns the other way, or says
   so (then GoTo nearer home first).
3. Turn the knobs (or **Correct ALT**, which moves the ALT motor by the error, once per result), then **Solve again**.
   Repeat until both are a few arc-minutes.

Do not move DEC in between. The site and the phone's time are needed. Refraction is not counted (about 1′ at 40°).

## Autoguiding

![Autoguiding](images/web-camera-guide.png)

| Field | What it is |
| --- | --- |
| **Guide from** | **short exposures** (the guider's own; no live view meanwhile) or **imaging session frames** (one correction per frame). |
| **Exposure** | Of the calibration and the short exposures, 0.1 to 10 s (default 2 s). |
| **Calibrate** | Sends guide pulses (`:Mg`) in RA and DEC and measures how the star field moves (about 6 pulses, a minute): the camera angle, the px/s of each axis, a DEC backlash and the scale. |
| **Start guiding** / **Stop guiding** | Starts correcting what drifts. Calibrate first. |
| **Use as DEC backlash** | Stores the DEC backlash the calibration measured in the Drive's DEC Backlash setting (GoTos and jogs). It measures at most one 5 s pulse (about 38″ or 20 DEC steps on the stock gearing); a larger one shows as "over n steps": measure it by hand. |
| Status line | `Guiding on imaging session frames: offset 0.4 / -0.3 px, pulses RA 120 ms, DEC 0 ms, 9 stars.` |
| **RMS** | The typical wobble of the star in arc-seconds, RA, DEC and total. Smaller is better. |
| Graph | The star's offset over the last 60 frames: solid RA, dashed DEC, with the full scale. |
| **Guide settings**: RA / DEC aggressiveness | How much of the error is corrected each time, 0 to 1 (default 0.7). |
| **Min move (px)** | Offsets smaller than this are ignored, so the mount does not chase noise (default 0.2). |
| **Max pulse (ms)** | The longest single correction, 20 to 9999 ms (default 2000). |
| **DEC corrections** | Both directions, north only or south only (one direction can help with DEC backlash). |

Calibrate near the declination you will image (the RA rate changes with cos dec) and again after turning the camera.
Each DEC correction that reverses direction starts with the measured backlash extra (at most the max pulse).
**Any STOP, GoTo, park, home, jog or tracking off ends guiding**, from the phone, Stellarium or the LCD.

## Autofocus

On the Adjust page's Focus tab ([Link and Phone Guide](Link-and-Phone-Guide#adjust)):

![Autofocus](images/web-adjust-focus.png)

1. Point at a bright star near the centre of the frame. Set the camera to manual exposure and gain (auto exposure
   drifts during the sweep).
2. **Range** (default 2000 steps) and **Step** (default 200): 5 to 41 positions in the sweep. Start with a range wide
   enough to pass through focus.
3. **Start**. The focuser sweeps while the camera measures how sharp the star is, then goes to the sharpest position.
   The curve shows the sharpness per position; the dashed line is the best. Link updates wait while it runs.

Errors it may name: no star found, star saturated (shorter exposure or less gain), no minimum in the range (widen it),
interrupted, focus off on the Link.

## Limits of this camera

The OV5640 on this board gives 2556 x 1920 of the sensor's 2592 x 1944 pixels and 8 of its 10 bits in RAW. Exposures
go up to 50 s. The live view is MJPEG at up to QXGA.
