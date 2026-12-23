# Camera and Imaging

The ESP32-S3 CAM on the eyepiece (or on the finder) does all camera work on OAC Iris (the camera module): the Frame and Live views, saved
images, long RAW exposures saved as FITS and stacked on the board, dark frames, Centre on target, plate solving, polar
alignment by solving, automatic guiding and autofocus. Camera frames never go through OAC Motus (the mount controller); guide pulses, solve
syncs and centring moves are ordinary LX200 commands to it. Words you may not know: [Glossary](Glossary).

Where it is on the phone: the **Camera** page has the view, the Framing card, the imaging session, the last stack, the
Sky test and guiding. **Settings > Camera** holds the Frame presets (and Create dark frames), the guide calibrations and the guide
settings. Plate solving and polar alignment are on Adjust's **Align** tab (Solve and sync here, the automatic run and
the Camera and focus settings), autofocus on the Camera page, on Adjust > Step > Focus and as the run's first stage. Point centres the
target after a GoTo ([Iris and Phone Guide](Iris-and-Phone-Guide#point)). The saved images are on the **Images** page
([Images and Sessions](Images-and-Sessions)).

## Contents

- [The view: Frame and Live](#the-view-frame-and-live)
- [Framing](#framing)
- [Telescope and optics](#telescope-and-optics)
- [Imaging sessions](#imaging-sessions)
- [The Moon](#the-moon)
- [Dark frames](#dark-frames)
- [White balance of the stack JPEG](#white-balance-of-the-stack-jpeg)
- [Files on the card](#files-on-the-card)
- [Plate solving](#plate-solving)
- [Polar alignment by solving](#polar-alignment-by-solving)
- [Autoguiding](#autoguiding)
  - [Polar correction from the guide drift](#polar-correction-from-the-guide-drift)
- [Autofocus](#autofocus)
- [Sky test](#sky-test)
- [Measure sky](#measure-sky)
- [Limits of this camera](#limits-of-this-camera)

## The view: Frame and Live

| Frame view | Frame settings | Live video settings |
| --- | --- | --- |
| ![Camera page, Frame view](images/web-04-camera-00.png) | ![Frame settings](images/web-04-camera-01-frame-settings.png) | ![Live video settings](images/web-04-camera-02-live-settings.png) |

At the top of the Camera page: the **Optics** dropdown (the preset in use; finder presets are marked "· finder"), the
target line ("Target: Orion Nebula (M42)", **Change in Point**), then the picture.

| Field | What it is |
| --- | --- |
| **Frame** / **Live** | Frame: short RAW exposures one after another on Iris, each stretched so faint targets show (what a session will catch); the default. Live: the camera's video, for the Moon, planets, focusing and rough pointing. At the finder they read **Guide view** / Live. One viewer at a time; leaving the page stops both. |
| Top left | The field and pixel scale of the preset in use (`1.02° × 0.76° · 1.43″/px`), the zoom, and the target's distance from the centre on every Frame picture (`0.6′ from centre`): the last Centre on target (yours or the one after a GoTo) put the target on its solved frame, and each later frame's stars carry it along, so a nudge, guiding or drift shows at once. Hidden until such a solve, after another GoTo or Sync, with other optics, and on a frame whose stars do not match the solved one (another field, clouds). |
| Star box (finder, Guide view) | The frame's brightest star in a box with its signal-to-noise ratio beside it (`SNR 23`): a quick check that the guide frames see the star well (guiding follows the whole star field; a low value: give the guide frames more exposure or gain in Settings > Camera). |
| Bottom left | Camera, size and rate: `OV5640 · 1280×960 · 12 fps` in Live, `OV5640 · RAW · 2 s x8` in Frame. |
| Tap the picture | Frame at the eyepiece: zoom 1×, 2×, 4× around the centre (focus check). |
| Cog (top right) | Opens the view settings over the lower part of the screen; the picture stays in view. |
| Camera button (bottom right) | **Single shot**: an imaging session of one frame with the Imaging session card's choice (Frame preset, Auto or Advanced, and the target), with everything a session does (the settle, guiding, the stack FITS and its colour JPEG). It shows on the session card while it runs and lands in Images like any session, named `..._n1_<time>`. A refusal shows in an alert at the top. Eyepiece only, like the session card. |

**Frame settings** (the cog in Frame):

| Field | What it is |
| --- | --- |
| Histogram | How many pixels have each brightness, dark left, bright right. Most of a night picture is sky: one hump near the left. The lines are the black and white points. |
| **Automatic stretch** | On: Iris places the black and white points for each frame. Off: the **Stretch** slider brightens the picture on the phone (saved images are not changed). |
| **Frame exposure**, **Frame gain** | Of the Frame loop's exposures (default 2 s at x8). |

**Live video settings** (the cog in Live):

| Field | What it is |
| --- | --- |
| **Live view size** | QVGA up to QXGA. Bigger is sharper but slower over WiFi. |
| **Live view JPEG quality (lower = better)** | 4 to 63; lower is better quality and bigger pictures. |
| **Auto exposure**, **Exposure** | Switch auto exposure off for a fixed exposure (needed at night); the slider sets it. |
| **Auto gain**, **Gain** | The same for the sensor gain, a dropdown of x1, x2, x4 and x8 (the OV5640's analog gain stops at x8); the lowest gain is the cleanest. |
| **Flip vertical**, **Mirror** | Turn the picture upside down / mirror it (a diagonal reverses the view). |

While a session or dark frames run the view is paused and the camera button, Centre on target and the nudges wait. With no
camera (a ribbon cable, power or a fault) the page shows one **No camera** card instead: what still works (pointing,
tracking, the catalog, Images, the settings) and **Retry**.

![No camera](images/web-04-camera-11-no-camera.png)

## Framing

![Framing after Centre on target](images/web-04-camera-03-framing.png)

| Field | What it is |
| --- | --- |
| **Centre on target** | Takes a frame, plate-solves it, compares it with the GoTo target and moves the mount, up to 3 rounds until the target is within 1′. Needs the star catalog on the card; any STOP ends it. The line under it shows the round, the offset and the result ("Centred: 0.6′ from the target."). |
| **RA −** / **RA +**, **DEC −** / **DEC +** | Nudge the mount 5″ a tap; hold to repeat. RA + is east, DEC + is north. |
| **Keep centred** | On by default, only while no session runs: corrects every frame with short guide pulses and solves the frame every 5 minutes for slow drift; a nudge moves the spot it holds. Needs the eyepiece's guide calibration (Settings > Camera); during a session automatic guiding takes over. |

Centre on target moves by a GoTo to the corrected position, never by a Sync, so one bad solve cannot spoil later GoTos. Its solves also feed the [Pointing Model](Pointing-Model) (Adjust > Align): after a few of them every GoTo lands closer to the middle, so Centre needs fewer rounds.
Before each move Iris checks that the mount still tracks and nobody moved or stopped it. It stops with a reason:
3 moves did not get within 1′, the offset grew after a move, more than 3° off (check the home and the sync), the
solver's own reasons (too few stars, no match).

**Centre after every GoTo** (Settings > Camera, on by default): after any GoTo with the camera behind an eyepiece,
from the phone, the LCD or Stellarium, Iris centres the target by itself. Not for the Sun, the Moon, the planets or
a typed position (not in the star catalog), and not without the star catalog or a camera, with the camera on the
finder or during a session. Point's Arrived card shows it ([Iris and Phone Guide](Iris-and-Phone-Guide#point)). A GoTo
from the phone or Stellarium so short that it ends between two of Iris's once-a-second looks at the mount still
counts; one that short from the LCD does not (Motus cannot tell it from the LCD's SYNC). A GoTo that ends while a
Centre on target still runs ends that Centre (it was for the old position) and the automatic one follows.

## Telescope and optics

Iris works out the pixel scale and field of view from the telescope, the eyepiece, the Barlow and the camera
lens. Plate solving starts its search at that scale, guiding converts pixels to arc-seconds with it, and every FITS file
gets `FOCALLEN`, `XPIXSZ`/`YPIXSZ`, `PIXSCALE`, `TELESCOP`, the eyepiece and Barlow in a comment (Siril and ASTAP read
them) and as separate values (`TELFOCAL`, `EYEPFL`, `EYEPAFOV`, `BARLOW`, `CAMLENS`, `CAMPOS`: [Images and sessions](Images-and-Sessions#a-session) lists them). Each light session also gets a [sky brightness](Images-and-Sessions#sky-brightness) measured on Iris.

A fresh Iris has none of this set up: no telescope, eyepieces, Barlows or presets. Until a telescope and a preset in use
exist the pixel scale is unknown: plate solving and polar alignment refuse to start ("set up the telescope and a preset
in Settings > Optics first"), FITS files get no optics cards, and guiding runs on its own calibration's scale.

What you can shoot on a night, and what a setup can show before you buy it: the **imaging calculator** on the project's
GitHub Pages site (<https://birkanozer.github.io/openastrocam/calc.html>, also linked at the top of Settings > Optics; it
needs internet). To compare your own images there is a second Pages tool, [Compare Images](Compare-Images). A button that
cannot do its job (a field out of range, no location) says why in a box that drops from the top and stays until you close
it or try again. From top to bottom:

- **Place and night**: **Use my location**, or type latitude and longitude; the night is today's by default (**Today** puts
  it back), any date works, past or future, and is kept until the browser tab closes.
- **Your setup** is one line; tap it to change it. Until you do, it is a 76/700 telescope with 25, 12.5 and 8 mm
  eyepieces, 0.5×, 2× and 3× Barlows, the OV5640 camera of Iris and a suburban sky.
  - Telescope: aperture, focal length, type. Each eyepiece: its focal length; under **Details** its apparent field (a
    new one starts at an assumed 52°, and says so) and an optional name.
  - Barlows and reducers: tap 0.5×, 2× or 3×, or type others (0.2 to 6). "No Barlow" is always counted.
  - Camera: the OV5640 or Custom; its lens, pixels, read noise, throughput, bits, longest frame and binning are under
    **Advanced**. Throughput (the share of the light that becomes signal) is 25 % for the OV5640, an estimate until a
    calibrated sky session measures it.
  - Sky: a Bortle class 1-9 (with its SQM value) or your own sky brightness value.
- **What can I shoot this night?** lists the objects that stand above 30° in full darkness long enough for a clear picture
  in that one night, with the Moon's light averaged over the time each is up in the dark. The eyepiece and Barlow that
  reach the most objects are picked at first; your own pick stays. Each row gives the object, its type, the total time
  for a clear picture and the hours it is up in the dark. The **order** is easiest first (least time, then brightest),
  brightest first or longest up first. An open cluster needs one frame: it is judged by its stars, so clusters lead the
  easiest-first list. A cluster with a nebula (NGC 2264) is one of them, because the catalog has only its stars' light; M 42
  stays a nebula. After everything in reach come the nebulae marked **worth trying**: the catalog gives one average
  brightness for a whole nebula, or none it can use, and the setup does not reach that average in that night, but the bright
  parts may still show (M 42 is the best known). They are listed brightest first and are not in the counts. The buttons above the list keep one type: **All**, **Nebulae**,
  **Galaxies** or **Clusters** (globular and open), each with its count for that night and setup; they apply to a search too. The first 100 are shown. **Search** finds any object by name, also one that does not fit that night
  (the row says why), and works without a location (then without the Moon).
- **What do I get if I shoot this?** opens when you tap an object: the frames for a faint, clear and good result, the
  best night of the coming year, and a session you can change: start time (this device's clock; at first the
  first stretch above 30° in the dark that is long enough for the frames, else the longest one), frame length (up to the
  camera's longest, 26 s on Iris) and frames (at first what a clear result needs, 999 at most). It says how long the session takes, when it ends, the result, and how
  many frames are hardly worth it (object under 30°, twilight, or a Moon that halves what a frame adds). **Details** has the
  altitude, the Moon's altitude, the sky brightness and the signal-to-noise per quarter hour. The Moon follows the
  published model of Krisciunas & Schaefer (1991): its phase, its altitude, its distance from the target and the
  target's altitude. The time counts the object's average brightness. When the whole is out of reach, a galaxy of
  magnitude 12 or brighter is judged by its bright core, and the page says so ("core only"). A nebula worth trying gets a
  short session to start with (20 of the longest frames) and no promised result. The camera's overexposure is not in the
  model: a long frame may burn out a bright centre.
- **Compare setups** (closed at first): per eyepiece and Barlow the field, the pixel scale, the light kept behind the
  eyepiece and how many galaxies, nebulae and clusters are in reach on that night and on at least one of 53 weekly
  nights of the coming year, each with its own Moon. Tap a row to use that setup.
- **The coming year** (closed at first): one row per month with its darkest night (the most dark hours without the Moon,
  checked every night), the Moon's lit share, the dark hours without the Moon and the most objects the picked eyepiece
  and Barlow reach on one of the month's scanned nights. Tap a month to plan that night.

All numbers are estimates until a calibrated sky session measures the camera. The explainer page
(<https://birkanozer.github.io/openastrocam/explain.html>) says why in plain words, worked out for the setup you gave the
calculator and the eyepiece and Barlow you pick at its top: surface brightness, pixel scale, field,
exit pupil, read noise, throughput, gain, darks, how to pick your sky (the Bortle class by eye; later Iris
measures it from its own frames), the Moon, and why removing sky glow (background extraction,
also done by Iris's stack) takes away its level and gradient but not its noise, so a bright sky still needs more
frames. The pages work in English, Turkish, German, French and Spanish (the browser's
language unless you pick one), nothing typed leaves the browser, and from the second visit on they work offline too.
Object data: OpenNGC by Mattia Verga, CC BY-SA 4.0.

Settings > Optics sets it up in three steps:

| 1. Telescope | 2. Eyepieces and Barlows | 3. Presets |
| --- | --- | --- |
| ![Telescope](images/web-06-settings-04-optics-telescope.png) | ![Eyepieces](images/web-06-settings-05-optics-eyepieces.png) | ![Presets](images/web-06-settings-06-optics-presets.png) |

1. **Telescope**: name (optional, up to 23 characters), **type** (mirror (Newtonian), the default and the stock 76/700;
   refractor (lens); or mirror with a corrector (SCT, Maksutov)), **focal length** (100 to 5000 mm, 700 for the stock
   76/700) and **aperture** (20 to 500 mm), then **Save**. The type is written after the sizes in the `TELESCOP` card
   (`76/700 mm Newtonian`, `80/400 mm refractor`, `127/1500 mm catadioptric`) and a refractor counts its full aperture,
   with no central obstruction, in the "what can my telescope reach" estimate. A refractor shows colour fringes on bright
   stars, stronger without an IR filter; a mirror needs collimation. Steps 2 and 3 stay greyed out until a telescope is saved. **New
   telescope** starts empty (the lists and presets go, the camera settings stay).
2. **Eyepieces and Barlows**: add, edit (pencil) or remove eyepieces (focal length 2 to 60 mm, optional apparent field
   20 to 120°; up to 8) and Barlows or reducers (factor 0.2 to 6, up to 6; "none" is always there). Removing one also
   removes the presets that use it.
3. **Presets**: a grid of eyepieces (rows) by Barlows (columns, "none" first). Tick a cell and that combination becomes
   a preset (up to 16), with its pixel scale. The list below shows each preset's pixel scale, field and magnification,
   and a ⚠ warning when the exit pupil is wider than the camera lens (about 1.5 mm: light lost, "vignetting likely",
   e.g. the 25 mm) or the eyepiece's field circle is narrower than the frame. **Use** switches to it; the pencil
   renames it ("Moon", "Deep sky"). With the camera at prime focus the grid is one row: a preset per Barlow. The same
   eyepiece may be a preset with and without a Barlow (two cells). Each tick or untick waits for Iris's answer: the
   lists dim and "Saving..." shows meanwhile, a tap with no answer is tried once more, and if Iris still does not
   answer, "Not saved: no answer from Iris" shows and the grid goes back to what Iris has stored.

![Camera settings](images/web-06-settings-08-optics-camera.png)

**Camera** (below the steps):

| Field | What it is |
| --- | --- |
| **Camera** | **Afocal** (the camera looks through the eyepiece with its own lens) or **Prime focus** (the bare sensor at the focus). Each mode keeps its own presets. |
| **Location in images** | How much of the site stored on Motus the images carry: **Off** (the default: none), **Fuzzy** (whole degrees, about 100 km), **Latitude only** or **Exact**. It decides the FITS cards `SITELAT` and `SITELONG`, the stacked JPEG's GPS tags and the site lines of session.txt. A shared image would otherwise show where you observe, often at home. Saved at once; images already taken keep what they have. |
| **Camera lens focal length** | The module's own lens, about 3.6 mm on OV5640 modules (only typical: after a good plate solve, **Use measured** sets it from the measured scale). It goes into every image as `CAMLENS`, so the page shows a note under this form while an afocal preset uses the default 3.6 mm: saving the form confirms the value and hides the note. |
| **Finder aperture** | Shown while a finder preset exists: the aperture of your finder (guide scope), 20-1000 mm, one value for every finder preset. Images taken with a finder preset record it as `APTDIA` (the page asks until it is set). |
| **Pixel size** | 1.4 µm on the OV5640. |
| **Stack JPEG red gain**, **blue gain** | White balance of the stack's colour JPEG only (0 and 0 = automatic). |

The **Optics** chip on the Status page and the Optics dropdown at the top of the Camera page show the preset in use
with its pixel scale. Picking another opens a confirm ("Switch to 12.5 mm + 3x? Pixel scale 0.48″/px, plate solving
and guiding use it.") and only **Switch** changes it.

![Switching the optics](images/web-01-status-01-ask-optics.png)

The same confirm comes with every other change of the preset in use (Use in the list,
the camera mode, unticking it, removing its eyepiece or Barlow: the first other preset of the mode takes over, or none,
and then plate solving is refused until a preset is in use). While an imaging session, a plate solve, Centre on target
or a guide calibration runs, Iris refuses anything that would change the pixel scale or the camera position (stop
it first).

**The finder.** With the camera on the finder (guide scope) instead of an eyepiece, edit a preset (pencil) and tick
**This preset is the finder**, with the **Finder focal length (mm, 30–2000)**: the finder's focal length replaces the
telescope's for that preset's pixel scale, the solver and the FITS headers ("finder, 200 mm" in the list). Picking it
switches the Camera page to the finder layout (Guide view / Live and the Guiding card; the Framing and Imaging session
cards and the camera button are for the eyepiece) and guiding to the finder's own calibration. A finder preset needs no telescope; **Use measured** is refused on it (correct
the finder focal length instead).

| Marking the finder | The Camera page at the finder |
| --- | --- |
| ![Finder preset](images/web-06-settings-07-optics-finder.png) | ![Finder layout](images/web-04-camera-10-finder.png) |

The Camera page at the finder, scrolled one screen: below the **Guide view** / **Live** buttons comes the **Guiding**
card, with the finder's own calibration and RMS:

![Camera page at the finder, scrolled: the Guiding card with the finder calibration and the RMS plot](images/web-04-camera-10-finder-2.png)

Defaults: nothing is set up (no telescope, eyepieces, Barlows or presets), only the camera's own values: the OV5640
afocal behind the eyepiece through its ~3.6 mm lens, 1.4 µm pixels. Lists saved on Iris earlier stay as they are
after an update. For example a 76/700 telescope with a 12.5 mm eyepiece gives about 1.43″/px and a 1.02 x 0.76° frame.

## Imaging sessions

The Imaging session card sits right under the picture (eyepiece), above Framing.

| Ready | Advanced |
| --- | --- |
| ![Session](images/web-04-camera-04-session.png) | ![Advanced](images/web-04-camera-05-session-advanced.png) |

| Auto, metering | Running |
| --- | --- |
| ![Metering](images/web-04-camera-06-session-metering.png) | ![Running](images/web-04-camera-07-session-running.png) |

| Ready-made session (after a GO from Point) |
| --- |
| ![The Frame preset picker with the object's ready-made session first](images/web-04-camera-13-ready-made.png) |

| Field | What it is |
| --- | --- |
| **Frame preset** | An exposure and gain from the Frame presets (Settings > Camera), so a preset normally has its master dark ready; "· no dark yet" marks one without. After a GO from Point, when the object is in the object catalog and your optics can reach it, the first option is its **ready-made session** ("M81 ready-made (25 s x2 · 64)"): the Frame preset, frame count and dither the plan picked ([Iris and Phone Guide](Iris-and-Phone-Guide#point)). Then **Auto x2** and **Auto x4**: you pick the gain, Iris picks the exposure (below). Last, **Moon (x1)** ([The Moon](#the-moon)). |
| **Shots** | 10 (the default) or 20 frames, stacked at the end (the Moon: 50 or 100). With today's master darks 10 is nearly as good as more; 20 is a little better. The camera button on the picture takes the same choice as a single shot (one frame). |
| **Dither between frames** | Off by default. On: after every 3rd frame the guider moves the star a few pixels (within ±6 file pixels, never the same place twice), so the sensor's hot pixels land on different sky and the stack's rejection removes them. The frame exposed during each move is dropped, so a session takes about one frame longer per move. Needs guiding (the eyepiece's calibration); session.txt says how many moves were made. Never for dark frames. |
| Summary line | "Dark ready · about 3 min, 0.1 GB", or that the dark is offered at Start or after the session. |
| **Start: ...** / **Cancel** | The button says what it starts, from the choice above it: `Start: 10 s, x2, 20 frames`, `Start: Auto x2, 10 frames`, `Start: Moon (x1), 50 frames`. At the eyepiece a second **Start session** shortcut sits beside the target at the top of the page; it does exactly what this one does (same asks), so a session starts without scrolling. Cancel keeps (and stacks) the frames so far; during stacking it ends the stack (the frames stay). The mount bar's STOP does not end a session. |
| **Advanced** | Any **Exposure (s, 0.01–26)**, **Frames (1–999)**, **Gain** (x1, x2, x4 or x8) and **Target name** (letters, digits, -; up to 16; not `NT`, the name of a session with no target), then **Use these**; **Back to presets** returns. The matching dark is offered after the session. |
| Progress line | `M42: exposing frame 5 of 12…`, `saving`, `stacking`, with a bar and the time left; `Metering: a probe frame picks the exposure…` for Auto. |
| **Overexposed** warning | More than about 1 % of the last frame at full scale: use a shorter exposure or less gain. |

The target name comes from the last GoTo (its short id, `M42`, `MOON`); a typed position gives none.

**Auto.** After the sensor settles (60 s) Iris takes one 5 s probe frame, measures the sky background (the frame's
median) and picks the exposure that brings it to about 170 of 255, rounded down to 1, 2, 5, 10 or 20 s
(common exposures, so the default master darks fit). That exposure is **locked for the whole session**, so a dark
matches it; the card shows it as soon as it is chosen, and session.txt records the probe and the lock. The probe frame
is not saved, stacked or guided on. An Auto session takes the settle, the probe and two dropped frames longer.

Iris takes long RAW exposures with the OV5640: **2x2 binned ISP RAW**, 1280 x 948 pixels, 8-bit, Bayer GRBG (the sensor
adds four pixels in hardware and its defect-pixel correction runs first; see [Glossary](Glossary)). It saves each to the card
as FITS and stacks them (aligned on the stars) when the last one is in. Live view, the camera button and autofocus wait while
it runs and until its stack is done. Timing: the first frame comes about **2 minutes after Start** (RAW setup, then the 60 s the sensor settles);
then each frame takes its exposure, because its save and calibration (about 4.7 s with a master dark, 3 s without)
overlap the next frame; at shorter exposures they set the pace. The stack then takes about 50 s plus 5 s per frame.
Over 200 frames, Start first shows the shooting time, the stacking time and the card space, and asks. A session holds 999
frames at most: four times the frames make the picture only twice as clean, so a few hundred is plenty for most targets.

**Last stack** (its own card): the last finished session's folder on the card, the stack picture (in colour, full size,
scaled to the screen) and **Stack JPEG**, **Stack FITS** and **session.txt** under it (downloads at full size). Every
earlier session, and the frames, are on the Images page.

![Last stack](images/web-04-camera-08-last-stack.png)

## The Moon

The Moon is too bright for the long exposures of the other sessions and has no stars to align on, so it has its own
entry in the Frame preset picker: **Moon (x1)**, after Auto x4. It is built, not bench-tested yet.

![The session card with Moon (x1) chosen](images/web-04-camera-17-session-moon.png)

1. **Centre the Moon yourself.** Use Adjust and the Frame loop (its shortest exposure shows the Moon as a white disc, which
   is enough to centre it). Plate solving cannot help: the Moon is not in the star catalog, so **Centre on target** skips
   it. Iris never moves the mount in a Moon run (no GoTo, no Centre, no guide pulse, no dither), and there is no
   lunar tracking rate: at the sidereal rate the Moon drifts about 1.2' over a 100-frame run, and Iris follows it
   in the frames (below).
2. **Choose Moon (x1) and 50 or 100 shots** (50 is the default; the choice is kept apart from the 10 / 20 of the other
   sessions). The card says "Exposure metered on the Moon · no dark needed" with the time. The camera button takes one
   metered frame of the same kind.
3. **Start.** After the 60 s the sensor settles, Iris meters the disc in milliseconds at gain x1: up to four probe
   frames, from 0.28 ms to 72.8 ms in whole sensor lines, aiming at about 200 of 255 so the brightest part is not
   clipped. It then locks the exposure (the card shows it, for example "Moon 4.55 ms") and shoots the frames, 2x2 binned
   RAW as in any session, each saved in about 1.3 s.

**The Moon must fit, and is checked first.** Before anything is written Iris looks for the disc in the last
unclipped probe and refuses with a reason, leaving no folder and no file on the card:

| Message | Meaning and fix |
| --- | --- |
| No Moon in the frame | No bright disc, or the lens cap is on. Point at the Moon (Adjust) and start again. A crescent thinner than about 1.5 days has too few lit pixels at 25 mm. |
| The Moon touches the edge of the frame | Part of it is cut off. Centre it (Adjust) and start again. |
| The Moon fills too much of the frame | The disc is wider or taller than 85 % of the field, so it cannot be centred to fit. Use a longer eyepiece or no Barlow. |

The phone checks the field too: when the active optics preset's field is under **40'** on its short side (the Moon is
29' to 34', plus margins), **Moon (x1)** is greyed out with the field it found ("field 27' x 23' is under 40'"). With
the default kit that means a 12.5 mm eyepiece alone passes (54' x 46') and a 25 mm one does (107' x 92'), a 12.5 mm
with the 2x Barlow (27' x 23') does not. With no optics set Iris decides.

**Frames Iris drops.** Every frame is checked before it is saved: the whole disc must be in it, about the same size
as the first frame's (within 25 %) and not shifted by more than a tenth of the frame. A frame that fails is not saved or
counted and the run takes another (the running line says "N skipped"). Ten in a row end the run ("the Moon left the
frame"); the frames saved so far are stacked.

**What the stack is.** The saved frames are lined up on the disc's centroid (not on stars) and combined by a plain mean,
with no master dark (at milliseconds the dark current is nearly nothing), no sigma clip and no hot-pixel repair (they
would take crater highlights for hot pixels). The stack JPEG has its own **Moon look**: no background model, black at
the sky level plus 3 sigma, white at the brightest 0.01 %, a plain linear stretch (a gentler curve may come after the
first Moon night). The white balance is the same grey world.

**What is not done.** No dark frames are asked for or offered. No sky brightness (SQM) is measured: it needs stars, and
the stack has no `sky:` line. No autoguiding. A Moon session still counts as a light session: it shows in the activity
banner, the finder's busy rule and Keep centred as any other. Iris does not check that the bright disc is the Moon:
never point at the Sun without a proper solar filter, the Moon entry does not make it safe.

**What the files say.** The run is named `MOON_<exposure>s_x1_n<count>_<time>` (for example
`MOON_0.00455s_x1_n100_20261229213000`). session.txt has `mode=moon`, `exposure_lines`, the meter's probes
(`moon_probes=lines:level/...`) and the disc found (`disc=x,y,pixels`), a line per frame with the disc and its
**sharpness** (`disc=... sharp=...`; a number for ranking frames, higher is sharper) and, at the end,
`moon: frames=... skipped=... sharp=min/median/max disc_n=...`. The frames are kept, so a later re-stack that keeps only
the sharpest ones needs no new capture. **Stack again** ([Images and Sessions](Images-and-Sessions#a-session)) stacks a
Moon run by its disc as the first time.

Timing: the first frame comes about 2 minutes after Start (the settle, the probes); then about 1.3 s a frame; the stack
takes about 5 s per frame. 100 frames take about 12 minutes and 0.25 GB.

## Dark frames

A **master dark** is the stack of frames taken with the lens cap on at one exposure and gain. Every later light
session with the same exposure and gain subtracts it before stacking (hot pixels and the black level go);
session.txt and the stack FITS (`HISTORY`) say so. No matching master dark: the stack is made without. A master matches
by exposure, gain, mode and temperature step (the name says which, see [Images and Sessions](Images-and-Sessions#master-darks)).
**Take the darks the same night as the lights, at the same temperature**: a master made at another temperature adds its own
noise. A new dark run with at least as many frames as the master of the same step replaces it.

**With the camera temperature sensor.** **Camera temperature sensor** (Settings > Camera) is On by default; with no NTC
fitted ([Hardware](Hardware#camera-temperature-sensor-optional-not-bench-tested)) it finds none and darks stay `notemp`
(switch it Off to silence it). With the NTC fitted, a reading is shown and used after 30 s of steady values. Then the Camera page's
bottom-left line ends with the camera's temperature ("12.3 °C", "-- °C" without a reading), every light and dark frame's FITS carries `CCD-TEMP` (the sensor,
in °C, one decimal) and the camera has a temperature step of 5 °C (`t5`, `t0`, `t-5`). A dark run makes its master at the
step of the median of its frames' readings (`..._t5.fits`). A light session takes the reading at its start and
subtracts, in this order:

1. the master of its own step;
2. else the nearest step on the card within 10 °C (the colder one on a tie, which over-subtracts less dark signal);
3. else the `notemp` master;
4. else none: the stack is made without a dark.

session.txt gets the sensor's min, median and max (`ccd_temp=`), the step (`temp_key=`) and, when it used the master of
another step, how far that step was (`dark_gap_c=`; not for its own step's master or the `notemp` one); the page's dark
advice names the step and says which master was used and how far it was. Without a reading (sensor Off, no NTC, or not steady yet) nothing changes: the `notemp` master only. The per-frame dark scale still corrects what the step leaves.

**Frame presets** (Settings > Camera) is one list of exposure x gain pairs for two things: the session card's Frame
preset picker and **Create dark frames**, so every preset can have its master dark. Pairs are written seconds x gain,
such as `10x2, 10x4, 20x4` (up to 24, 0.01 to 26 s, gain 1 to 8), with the **Frames per master dark** (1 to 99,
default 30). Leave the pairs empty to get the defaults back: 10, 20 and 25 s at x2 and x4 (six pairs). The summary
line counts them ("6 presets, 4 with a master dark; no dark yet: 25x2, 25x4").

![Frame presets and dark frames](images/web-06-settings-09-camera.png)

**Create dark frames** makes the master dark of every preset that has none:

1. Put the lens cap on.
2. Tap **Create dark frames**. The page asks once, "Lens cap on?", and says how many master darks it will make,
   about how long that takes and how much RAW data it writes to the card. For the default 4 pairs of 30 frames that is
   about 45 to 50 minutes (an estimate).
3. Iris runs one dark run per pair, back to back, and the phone may lock meanwhile. Settings > Camera shows
   `Dark frames: 3 of 4 made…` and the Camera page's session card the pair and frame. Each pair ends in
   `OAC/DARKS/<exp>s_x<gain>_b2ispB_notemp.fits` (`_t<C>` with the temperature sensor on).
4. **Cancel** stops the run: the master darks finished so far stay, the pair that was running is dropped (a few frames
   never stand in for a master dark). The same holds for any dark run that ends early on an error.

A preset that already has a master dark is **skipped**, with the sensor on only when the master exists at the temperature
step read when the batch started (a warm master does not stand in for a cold night's). To make one again, delete it in Images (Master darks) and run
Create dark frames again.

**A light session without a dark.** When you start a Frame preset that has no master dark, the page offers three
choices (Escape or the mount bar's STOP closes the box without starting anything; the last button, **Skip**, goes
ahead without a dark): **Make the dark now** (cap on; it makes that one pair, then asks you to take the cap off and
start the session), **Later** (the session starts; when it ends the page asks you to cap the scope and make the dark)
or **Skip**. When the page cannot check the card for that master dark (Iris busy, a weak link), it says so and
offers the same three choices; a dark made then is skipped by Iris if it already exists. After a complete **Auto** or **Advanced** session the page offers the dark for its exposure and gain
(lens cap on), unless that master dark exists. A dark made after a session applies to later sessions; **Stack again**
on that session in [Images](Images-and-Sessions#a-session) applies it to that one too.

Every frame is a 2.4 MB file, so the default list puts about 0.3 GB of dark runs into `OAC/DARKS/RUNS`, beside the
masters; the run checks the card has room first. Once a pair's master is made, **Delete RAW** on its run in
[Images](Images-and-Sessions#dark-runs) frees the space: the master dark stays. A whole run whose stack failed keeps its
frames: **Stack again** there makes its master (a stopped pair's few frames never do).

## White balance of the stack JPEG

The stack JPEG is white-balanced from the stack itself (grey world above each colour's black level). The FITS keeps
the sensor's colours; session.txt records the gains. Settings > Optics > Camera can fix the red and blue
gains instead (0 and 0 = automatic).

## Files on the card

All of these can be viewed, downloaded and deleted on the Images page: [Images and Sessions](Images-and-Sessions).
Every name is in UTC; a night starts at 10:00 local solar time at Motus's site and is named by the local date of
the evening (noon to noon UTC until a site is set on Motus), so a session after midnight stays in its evening's folder. A session's folder is named `<target>_<exposure>s_x<gain>_n<count>_<start>`: `x` is always the
gain, `n` the frame count, the start the full UTC time `yyyymmddhhmmss`. With no target the target part is `NT` (so a
target cannot be called NT); an **Auto** session writes `auto` before its exposure (`UMA_auto20s_x2_n10_...`: the one
the metering chose). Without a clock (no phone time and no internet time on Iris) the folder is `NODATE` and the
start is a number (`S0001`). Every file in the folder carries the folder's name; frames are numbered 001 to 999. A
single shot (the camera button) is a session of one frame: `M42_20s_x2_n1_20261205213012`, its frame, stack and text in
`RAWS` and its JPEG in `STACKED` as for any session; there is no separate shots folder.

```
OAC/NIGHTS/2026-12-05/STACKED/M42_20s_x2_n20_20261205213000.jpg   the stack in colour, full 1280x948 (bilinear
                                                            demosaic, stretched); STACKED holds only these
OAC/NIGHTS/2026-12-05/RAWS/M42_20s_x2_n20_20261205213000/          named as its JPEG
    M42_20s_x2_n20_20261205213000_001.fits ...   RAW frames (16-bit FITS, BAYERPAT GRBG), Siril / DeepSkyStacker ready
    M42_20s_x2_n20_20261205213000.fits           the mean (32-bit float, 0..1), still Bayer: debayer GRBG in Siril
    M42_20s_x2_n20_20261205213000.txt            everything about the session: mode, exposure, gain, frames, times (UTC),
                     mount position, optics, the dark used, the per-frame light level and stats, alignment, noise check,
                     the result
OAC/DARKS/20s_x2_b2ispB_notemp.fits (+ .txt)               master darks, shared by every night (_t5 etc. with the sensor)
OAC/DARKS/RUNS/DARK_20s_x2_n20_20261206023000/            a dark run's frames, text and preview JPEG, named the same way
```

A card from an older Iris (`OAC/RAW`, `OAC/STACK`, a night's `SESSIONS`, ...) is not moved into this layout: the
Images page offers Format or Use anyway, and Iris writes nothing to the card until you choose
([A card from an older layout or another tool](Images-and-Sessions#a-card-from-an-older-layout-or-another-tool)).

## Plate solving

| Automatic alignment, done | Camera and focus settings |
| --- | --- |
| ![Plate solve](images/web-03-adjust-06-align-done.png) | ![Camera and focus settings](images/web-03-adjust-08-align-camera.png) |

Iris finds where the telescope really points by matching a short RAW exposure against the star catalog on the card
(`OAC/CATALOG/stars.bin`, [Star Catalog](Star-Catalog)), near the mount's position. A plain solve needs no polar
alignment: Adjust > Align > **Solve and sync here** takes the picture, solves it and syncs Motus to the solved position
(nothing moves). The result shows **RA**, **Dec** (of date), **Rotation** (camera angle, "mirrored" when flipped),
**Scale** (″/px), **Fit error** (″) and the exposure used.

**Camera and focus settings** (closed, at the bottom of Adjust > Align):

| Field | What it is |
| --- | --- |
| **Exposure**, **Gain** | Of the solve pictures. Empty = **Auto**: Iris starts from the last auto picture (first 2 s at ×8) and takes up to 4 pictures: it doubles the exposure (up to 10 s, then the gain up to ×8) while fewer than 15 stars show, and halves it while more than 1 % of the pixels clip (never back above half of one that clipped). The picture with the most stars is solved. A typed value is used as it is. |
| **Search radius** | How far around the mount's position the solver looks, 0.5 to 10° (default 5°). Wider finds a mount that is far off, but takes longer. |
| **Focus range (steps)**, **Focus step** | Of the autofocus sweep, in focuser steps. Empty = **Auto**: the step is two critical focus zones at the telescope's focal ratio (4.88 × 0.55 µm × N², with N = focal length × Barlow / aperture of the preset in use) in focuser steps (Focus card, steps per mm), 15 positions; with no telescope set up, 200 steps over 2000. |
| **Use measured** | After a solve whose scale differs from the preset's by 1 to 30 %: sets the camera lens focal length from the measured scale. |

A solve needs about **8 or more stars** in the frame. Tycho-2 has only 14 to 17 stars down to magnitude 12 in the ~1°
field near the galactic poles, so pick a field with brighter stars (or the Milky Way) if it says "too few stars". Switch
the optics preset when you change the eyepiece or Barlow; Adjust > Align says which one suits the solver.

## Polar alignment by solving

| Automatic alignment, running | Not ready yet |
| --- | --- |
| ![Automatic alignment](images/web-03-adjust-05-align-running.png) | ![Readiness](images/web-03-adjust-04-align-ready.png) |

Adjust > **Align** does the polar alignment and the true home in one run. Set the rig up roughly at the OAE marks and
press **Set home for all** first (under the tabs).

- **Readiness row**: clock, site, home (all set since power-up), stars (`stars.bin` on the card), camera and tracking.
  A crossed item says what to do, with one tap where one tap fixes it (the phone's clock, the site stored on Motus,
  Start tracking). The button stays locked until all are ticked. The run never turns tracking on by itself, so a STOP
  in between is never undone.
- **Optics advice**: from Settings > Optics the preset whose field suits the solver best (about 1° across, 0.7 to 3″
  per pixel), e.g. "Put in the focuser: 12.5 mm eyepiece, no Barlow · 1.02° · 1.4″/px", with a button to make it the
  one in use; if none fits it says why (fields too narrow or too wide, no telescope or preset).
- **Start automatic alignment**, then each stage with its value:

| Stage | What happens |
| --- | --- |
| **Autofocus** | The autofocus sweep (Auto range and step, see above). With no star in the centre crop, a flat curve or a clipped star the focus stays as it was and the run goes on ("kept as it was"); focus not on Iris: skipped. |
| **Solve at home** | A solve where the mount stands (home: the pole region). |
| **Turn RA, solve again** | RA turns 60° (the other way if that would pass the RA limit), another solve: the RA axis from the two. |
| **Polar error** | The first measured error, total and ALT / AZ. |
| **Correct ALT/AZ** | The ALT and AZ motors move by the error and it solves again, round after round, until both are under 3′ (at most 5 rounds; the AZ/ALT limits apply). |
| **Set the true home** | Go home, DEC 20° off the pole, a solve there, then Motus's Set home from solve (`:XHS`): the home counters move by the solved offset ("RA +0.12° · DEC −0.03°"), so the RA limits and the meridian flip count from the true home. It runs at southern sites too (against the south celestial pole); that path is tested on a host simulation only, not on a real southern mount: please report what you see. If Motus refuses the solve's home, the run ends there, DEC 20° off the pole (Go home from Adjust). |
| **Back to home** | Go home; the mount tracks there. |

Every mount move is Iris's own. **Any STOP ends the run** (the mount bar, which shows STOP for the whole run, the
LCD's STOP, Stellarium), and so does a client moving the mount meanwhile, also between autofocus and the first solve;
a move going is halted. Before each of its moves (the RA turn, both Go homes, the DEC turn) and before setting home
Iris checks that the mount still tracks: a STOP on the LCD (which Iris sees as tracking off) ends the run there
("the mount stopped tracking"). Locking the phone,
switching apps or closing the page ends it too (tapping another page does not; STOP is docked on every page): the page stops the jobs when it is hidden, and Iris stops a run whose own phone has
not read its status for 15 s (another phone watching does not keep it going); the move going halts at once. A failure names its stage and why ("Stopped at Set the true home: ..."); nothing moves after it.
Errors it may name besides the solve's own: **5 rounds did not bring both under 3′** (finish by hand; gear backlash on
ALT/AZ is the usual cause), **the error grew after a correction** (a motor may turn the wrong way: the AZ direction is
not yet checked under the sky, tell us, it is one constant in Iris), **the ALT/AZ correction would pass the mount's
limit** (Settings > Motors > AZ / ALT > Limit), the Set home from solve refusals, the ALT or AZ motor is not fitted or
its driver failed.

| Failed stage |
| --- |
| ![Failed](images/web-03-adjust-07-align-failed.png) |

**Test on a bright star** (after a good run): goes to the best bright star that is up now, solves there and shows how far
off the GoTo landed; **Solve and sync here** then takes the rest out.

Refraction is counted: each solve is lifted to where the camera really points (the air raises what it sees, about
1′ at 40° altitude and 4′ at 14°), and the axis is aimed at the refracted pole, about 1′ above the true one at 40°
latitude, where the sky near the pole appears to turn. Correct ALT/AZ, the true home stage and the drift correction below are
tested on the host and in the page mock only so far, not under the sky.

## Autoguiding

| Guiding card | Guide settings (Settings > Camera) |
| --- | --- |
| ![Autoguiding](images/web-04-camera-09-guiding.png) | ![Guide settings](images/web-06-settings-10-camera-guiding.png) |

Guiding keeps a star on the same pixel with small RA and DEC pulses. It has **no Start button**: with **Guide
automatically** on (the default) Iris guides by itself, also with no phone connected:

- **Eyepiece**: during every imaging session, from the session's frames (one correction per frame). Between sessions
  Keep centred does that job from the Frame view's frames.
- **Finder**: whenever the mount tracks, from short exposures of its own (the middle 1280 x 960 pixels of the sensor at
  full resolution, so a frame comes every exposure). It gives way to Live view, plate solves,
  autofocus and updates, and comes back after them.

Every move (a GoTo, Centre on target, a nudge, a jog, a move on the LCD) **pauses** it; it comes back by itself once
the mount has settled (**Settle after a move**, 5 s by default). **STOP**, park, home and tracking off **stop** it
until tracking is started again. A calibration made with an earlier Iris is the eyepiece's after the update and guides
every session; turn Guide automatically off if you do not want that.

The **Guiding** card on the Camera page:

| Field | What it is |
| --- | --- |
| **Guide automatically** | On: guiding runs by itself as above. Off: no guiding. The same switch is in Settings > Camera. |
| **State** | What it does and why: `Guiding: 9 stars, last pulses RA 120 ms, DEC 0 ms`, `Paused: settling after a move`, `Waiting: after STOP, until tracking starts again`, `Waiting: starts with the next session`, `Paused: Live video uses the camera`, `Stopped: star lost (back after the next move or STOP)`, or no calibration for this camera position. |
| **Calibration** | The calibration of the camera position in use (date, pixel scale), or none; "the camera turned since: calibrate again" when a plate solve shows the camera turned by more than 10° since the calibration. |
| **RMS** | The typical wobble of the star in arc-seconds, RA, DEC and total. Smaller is better. |
| Graph | The star's offset over the last 60 frames: solid RA, dashed DEC, with time marks (−3, −2, −1 min, now) from the measured frame spacing. |
| **Correct the polar error from the guide drift** | Opt-in, off by default (below). |
| Mount check line | Only when the RA guiding error repeats with a period, which suggests a mechanical problem, with a link to [Mount check](Iris-and-Phone-Guide#mount-check). |

**One calibration per camera position.** The eyepiece and the finder each keep their own calibration on Iris, made
at the pixel scale of the preset in use then. Switching to another preset of the same position rescales it; a preset
30 % or more off asks for a new one ("the optics changed too much since the calibration").

**Settings > Camera > Guiding:**

| Field | What it is |
| --- | --- |
| Eyepiece, Finder rows | Each position's calibration ("calibrated 2026-12-06 · 1.43″/px" or "not calibrated") with its own **Calibrate**, enabled only while the camera sits there (picked in Optics). |
| **Calibrate** | Sends guide pulses (`:Mg`) in RA and DEC and measures how the star field moves (about 6 pulses, a minute or two): the camera angle, the px/s of each axis, a DEC backlash and the scale. On a star field with tracking on. |
| **Use as DEC backlash** | Stores the DEC backlash the calibration measured in Motus's DEC Backlash setting (GoTos and jogs). It measures up to about 10 s of pulse (about 75″ or 40 DEC steps on the stock gearing); a larger one shows as "over n steps": measure it by hand. |
| **Guide automatically**, **Centre after every GoTo** | As above and in [Framing](#framing). |
| **Guide exposure (s, 0.1–10)**, **Guide gain** | Of the calibration and the finder's own exposures (default 2 s at ×8). |
| RA / DEC aggressiveness | How much of the error is corrected each time, 0 to 1 (default 0.7). |
| **Min move (px)** | Offsets smaller than this are ignored, so the mount does not chase noise. |
| **Max pulse (ms, 20–9999)** | The longest single correction (default 2000). |
| **DEC corrections** | Both directions, north only or south only (one direction can help with DEC backlash). |
| **Settle after a move (s, 2–120)** | How long guiding waits after a GoTo, centring, nudge or jog (default 5). |

The RA rate changes with cos dec: Iris rescales the calibration from the mount's DEC when it was made to the DEC
now (as if both were at most 60°; it reads the DEC from Motus). Calibrate again after turning the camera: the first
plate solve after a calibration notes the camera's angle, and a later solve that finds it turned by more than 10°
(or upside down) shows "the camera turned since: calibrate again" on the Guiding card and on that position's row here. The longer first South pulse of a
calibration (10 s) measures a DEC backlash of up to about 10 s.
Each DEC correction that reverses direction starts with the measured backlash extra (at most the max pulse).

### Polar correction from the guide drift

With **Correct the polar error from the guide drift** ticked (stored on Iris, off by default), Iris watches the
slow DEC drift that the guider keeps cancelling while it guides (from the session's frames or its own), over windows of
5 minutes and at least 20 frames. When the drift is clear (3 sigma, at least 1′ of implied error) it moves ALT and AZ a
little **between frames**, never during one: the guider then re-centres the star with ordinary pulses and goes on. The
line under it shows what it does ("measuring the drift (14 frames, 4 min)", "moving ALT/AZ"), how many corrections were
made and how much of the 20′ is used.

Limits:

- **RA/DEC guiding fixes short-term errors**: periodic error, gear slop, wind. **ALT/AZ fixes the polar error**, which
  causes the slow DEC drift and field rotation.
- At most 2′ a correction (less at fine image scales, so the guider still finds the star) and **20′ until Iris
  restarts**.
- **Field rotation already in the frames is not undone**; the stack aligns it out.
- It needs the ALT and AZ motors and Motus's date and time (the hour angle comes from Motus's clock and RA: sync
  or home the mount first).
- It turns itself off for the rest of the guiding run when the first window after a correction drifted more the same way
  ("the error grew after a correction"), when a motor is missing, or without Motus's clock or site. A correction
  that does not end within 150 s halts the motors (tracking off) and ends guiding and the session.
- Not yet tested under the sky; session.txt records each correction.

## Autofocus

On the Camera page (eyepiece, under Framing) and on the Adjust page's Focus tab
([Iris and Phone Guide](Iris-and-Phone-Guide#adjust)), the same card, shown when the focuser is on Iris. From the
Camera page the view switches to Live for the run, so the star sharpening is seen; Frame waits until it ends.

| On Adjust > Focus | On the Camera page |
| --- | --- |
| ![Autofocus](images/web-03-adjust-01-focus.png) | ![Autofocus on the Camera page](images/web-04-camera-12-autofocus.png) |

1. Point at a bright star near the centre of the frame. Set the camera to manual exposure and gain (Camera page,
   Live, the cog: auto exposure drifts during the sweep). The card shows this as one short line; its **?** has the full text.
2. The range and step come from Adjust > Align > Camera and focus settings (**Focus range (steps)**, **Focus step**;
   empty = Auto, from the telescope's focal ratio). Start with a range wide enough to pass through focus.
3. **Start**. The focuser sweeps while the camera measures how sharp the star is, then goes to the sharpest position.
   The curve shows the sharpness per position; the dashed line is the best. Iris updates wait while it runs.

Errors it may name: no star found, star saturated (shorter exposure or less gain), no minimum in the range (widen it),
interrupted, focus off on Iris.

The automatic alignment ([above](#polar-alignment-by-solving)) runs the autofocus as its first stage, with the range and
step from Adjust > Align > Camera and focus settings (Auto: from the telescope's focal ratio). A run started with a
lease (Adjust > Align's) stops when its status is not read for 15 s (the phone locked, the app switched away or the page closed).

## Sky test

A standard test of your rig (Camera page, **Sky test**, a card that opens with a tap): one fixed field near the north
celestial pole, **NPS1** (RA 12h40m, Dec +89°, J2000, 101' from Polaris, so Polaris stays out of a 25 mm eyepiece's
field), and one fixed sequence, the same on every rig. It shows what to expect from your rig, compares cameras and
optics, and shows how one rig changes over time. The field never sets and stays at about your latitude in altitude.

| The card opened | While Iris shoots | Result and earlier tests |
| --- | --- | --- |
| ![Sky test](images/web-04-camera-14-sky-test.png) | ![Sky test running](images/web-04-camera-16-sky-test-running.png) | ![Sky test results](images/web-04-camera-15-sky-test-results.png) |

- **Short (standard):** 10 frames of 10 s at x2, stacked; about 6 min with the GoTo, the download and the measuring.
  When its stack has too few catalog stars for the sky meter's zero point, Iris shoots it once more on its own
  (4.5 min more); if that one is short of stars too, the result is kept without magnitudes ("no magnitude this time":
  the limit in ADU/s).
- **Long (optional):** the six Frame presets 10x2, 10x4, 20x2, 20x4, 25x2 and 25x4, 10 frames each, about 38 min.
  These pairs are the test's own, never your edited presets list.

Before Start the card lists its checks: this phone controls the mount, clock, site and home set, a northern site at 20°
N or more (below 35° N it warns: the field is low and haze weighs more; a southern field comes in a later version), the
star catalog (`stars.bin`), an optics preset, and nothing else running (a session, dark frames, a solve, autofocus).
**Location for this test** is asked every time, Latitude only by default, and holds for this test only (Settings ›
Optics keeps its own choice). At this field the altitude gives the latitude, so Latitude only and Fuzzy carry the
latitude anyway; Off writes no altitude at all.

**Start** then:

1. Checks the test's master darks. A missing one stops here and offers to make them (lens cap on); start the test
   again when they are made.
2. Moves the mount to the field (the ordinary GoTo) and centres it (the automatic Centre after a GoTo, or a Centre of
   its own when that is off). Keep the page open until the shots start, about 1 min.
3. Asks Iris to start. Iris checks the pointing itself: a solve under 2 min old, within 5' of the field, with no
   move since. Otherwise it refuses ("not on the test field"): Start again centres once more.

From the first exposure Iris runs the test on its own, with guiding and dither off: the phone may lock or close the
page. A STOP or the tracking limit during the shots ends the test; its result is marked "not a standard result".
**Cancel** ends it as a session's Cancel does.

At the end the phone downloads each stack and measures it (stars, FWHM, background, noise, the limit at SNR 5) with the
same code as the [compare page](Compare-Images), off the page's main thread, so STOP stays instant. Keep the phone on and
the page open meanwhile: about 20 s per stack. The controlling phone writes the result into the run's session text (a
`bench result:` line); another phone only shows it. A test not measured yet (the page was closed) is offered with
**Measure now** the next time the Camera page opens.

**Altitude:** magnitudes are also brought to the zenith with an estimated extinction of 0.25 mag per airmass, so tests
at other altitudes compare. The result keeps both: the limit and the sky brightness as measured, and at the zenith, with
the airmass used. The airmass follows the test's location choice: Exact the field's altitude, Latitude only and Fuzzy
the middle of its 10° band, Off none (then the values stay as measured, marked "raw"). **Earlier tests** lists your
tests from the card, newest first, with their zenith limit; "same optics" marks the ones with the same optics preset
and camera position as the newest, the ones to compare it with.

## Measure sky

**Measure sky** (Camera page, a card below **Sky test**) gives the standard sky value: how dark the sky is overhead, in
mag/arcsec² (SQM; a bigger number is a darker sky). Values at the zenith compare across sites and nights, and tell
nothing about where you are (the frame is always about 86° up). One tap: the mount goes near the zenith, Iris takes
one frame (the exposure of your longest Frame preset at x4 or less, at most 26 s), measures the sky as at the end of a
[session](Images-and-Sessions#sky-brightness) and the mount goes back to the target it tracked (centred again) or home.
The card shows the step ("Going to the zenith...", "Taking the frame...", "Measuring the sky...", "Going back...") and
then the result in the same words as a session: "Zenith sky: SQM 20.4 mag/arcsec²", with *Moon up*, *twilight* or
*at least this dark* when they apply, or "No sky value: ..." with the reason.

The button stays off, with the reason written under it, while another phone controls the mount, a session, a dark run,
a solve, autofocus or a move runs, the mount is parked, or the clock, the site, home or the star catalog (`stars.bin`)
is missing. A zenith past the mount's RA limit is refused before anything moves ("The zenith is past the mount's RA
limit"): Motus may place the RA axis on either side of home for it, up to about 6.3 h away, so a ring end (Settings
› Motors › RA, `raphys`) below about 6.8 h refuses every run; the default 7 h fits. Keep the page open: the run stops
when the phone stops watching (locked, switched away or closed) and the mount stays where it is. **STOP** ends it at
once, also in the middle of a move or the return, and the mount stays where it stopped.

The frame needs the master dark of that Frame preset ([Create dark frames](#dark-frames)): without one the run is
refused before anything moves ("Failed: a master dark is missing"). If the mount arrives near the zenith without
tracking (Motus did not start it), no frame is taken ("No sky value: the mount was not tracking at the zenith") and
the mount still goes back, with no Centre while it is not tracking. Stopped farther than 1° from the zenith (a STOP on
the LCD), the run ends there. If the return fails after a measurement, the Measure sky card shows the value beside the failure.

Each run adds one line to the night's `SKY.txt` on the card (`OAC/NIGHTS/<night>/SKY.txt`, UTC time, value, altitude,
flags; no pointing). The frame itself is not kept. The **Images** page lists the lines under **Zenith sky** inside the
night.

## Limits of this camera

The OV5640 on this board gives 1280 x 948 pixels in sessions (the sensor's 2x2 hardware binning, ISP RAW) and 8 of its
10 bits in RAW. Exposures go up to 26 s (26.8 s is the most the sensor takes at its current clock). The live view is MJPEG at up to QXGA.
