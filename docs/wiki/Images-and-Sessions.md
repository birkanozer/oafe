# Images and Sessions

The **Images** page (its own tab) shows every image OAC Iris (the camera module) keeps on its SD card, by night: your imaging sessions
(a single shot from the Camera page's camera button is a session of one frame), the master darks and the dark runs beside them. You can view, download, stack again and delete them from the phone, without
taking the card out. It replaces the Files page of earlier versions.

## Contents

- [Nights](#nights)
- [A session](#a-session)
- [Sky brightness](#sky-brightness)
- [Master darks](#master-darks)
- [Dark runs](#dark-runs)
- [The card's folders](#the-cards-folders)
- [A card from an older layout or another tool](#a-card-from-an-older-layout-or-another-tool)
- [Downloads](#downloads)
- [Deleting](#deleting)
- [While Iris is busy](#while-iris-is-busy)

## Nights

![Images page, first screen: Nights, the open night and its first sessions](images/web-05-images-00.png)

Nights come newest first, three at a time (**Older nights** loads the next three); the first one is open. A night
starts at 10:00 local solar time (2 hours before the sun is highest at the site set on OAC Motus (the mount controller)) and is named by the
local date of that evening, so the small hours after midnight, and a test or a daylight target such as Venus that
afternoon, stay with their evening ("Tonight · 2026-12-05" for the current one). Solar time follows the longitude, not
the time zone or daylight saving, so it can differ from the clock by an hour or more. Until the site is set or confirmed on Motus since
it started (phone or LCD), a night runs from noon to noon UTC. A session stays in the night it started in; folders already on the card never move. **No date** holds what was saved without a clock (no phone time and no
internet time on Iris); it is always on top. Each night's line counts its sessions (and an older Iris's dark runs).

Inside a night, newest first, five at a time (**More sessions (n)**):

![More sessions](images/web-05-images-01-night.png)

The page scrolled one screen further shows the rest of the open night and its **More sessions (n)** button:

![Images page scrolled: more sessions of the open night, the line of an Auto session and More sessions](images/web-05-images-00-2.png)

Under it come the older nights (closed, each with its session count), **Older nights** and then the master darks:

![Images page scrolled: More sessions, the older nights, Older nights and the start of Master darks](images/web-05-images-00-3.png)

| Group | Each line | Buttons |
| --- | --- | --- |
| **Sessions** | Local time, the target's common name ("No target" for a session named `NT`), then "M42 · 10 s x4 · 12 frames" ("Auto 20 s x4" for an Auto session). One line is the session's stacked JPEG (`STACKED`) and its folder (`RAWS`) together (a JPEG whose folder you deleted on a computer shows alone). A single shot is a session of one frame (`..._n1_<time>`). A session that runs now shows **running now** and has no Delete. A finished session shows its [sky brightness](#sky-brightness) on a line of its own ("SQM 20.4 mag/arcsec²", or why there is none). | **Stack JPEG** (opens on tap), **Stack FITS**, **session.txt**, **Frames** (each when it is there), **Stack again**, **Delete** (the JPEG and the folder) |
| **Dark runs** | Only on a card from an older Iris, which kept dark runs by night; new ones are under [Dark runs](#dark-runs). | as there |

There are no thumbnails: a picture loads only when you tap it, so Iris's connection and memory stay free.

## A session

![A session](images/web-05-images-02-frames.png)

**Frames** lists every file in the session's folder (paged): **View** draws a RAW frame at full size; **Download**
saves it as stored (16-bit FITS). A RAW frame is the sensor's colour mosaic (Bayer GRBG), so its preview shows a fine
checker pattern: that is the data, not a fault. Use Siril or DeepSkyStacker on the FITS files for real work.

**Stack again** stacks the session's frames once more on Iris, with today's master dark for its exposure and gain:
use it for a session made before its dark (Later in the dark box), or one whose stack failed or was stopped. Its
progress shows on the Camera page; the line here says **Stacked again.** when it is done, and the new stack replaces
the old one only once it is whole. The frames stay as they are. It needs the camera free (no session running). A Moon run ([Camera and Imaging](Camera-and-Imaging#the-moon)) is stacked again
by its disc, with no dark, as the first time; a run with a card frame whose disc cannot be found takes zero offset for it,
said in session.txt.

session.txt starts with one `key=value` line per fact (mode, exposure, gain, frames, start in UTC and in your local
time, the target and its common name, the site as the location setting allows, mount position, camera position, optics,
Iris's and Motus's versions), then the per-frame log, then more `key=value` lines at the end (frames saved, end
in UTC and local time, why it ended, the guiding RMS over the last corrections, the most saturated frame and how many
frames were over 1 %, the dark used, frames kept, the stack result).

A Moon run's session.txt also has `mode=moon`, `exposure_lines`, `moon_probes`, `disc` and a `disc=... sharp=...` ending on each
frame line, then a `moon:` line (frames saved, skipped, sharpness min/median/max): see [The Moon](Camera-and-Imaging#the-moon).

What the files say about themselves:

- **FITS** (frames and stacks): date (UTC), exposure, gain, target (`OBJECT`; `FIELD` when a light has no target), where the mount pointed at the start
  (`OBJCTRA`, `OBJCTDEC`, J2000; only when a page showed the mount), the telescope and optics (`TELESCOP` with the telescope type, `APTDIA`, also the finder's own aperture at a finder preset,
  `FOCALLEN` the effective focal length, `XPIXSZ`, `PIXSCALE`) and, only as **Location in images** allows
  (Settings > Optics > Camera, Off by default), the site (`SITELAT`, `SITELONG`). The optics are also written as
  separate values: `TELFOCAL` (the telescope's or finder's own focal length, mm), `EYEPFL` (eyepiece, mm; `0` at prime
  focus), `EYEPAFOV` (its apparent field, deg, when known), `BARLOW` (factor, 1 = none), `CAMLENS` (the camera lens, mm,
  `0` at prime focus) and `CAMPOS` (`eyepiece`, `finder` or `prime`). Light frames and stacks carry two header blocks (any
  FITS reader handles that); master darks and dark runs stay one.
- **Stacked JPEG**: the same in its EXIF block, which photo apps and galleries show: the date (UTC), exposure, ISO
  (100 x gain), focal length, the telescope as the camera make and the optics as the model, the target, stack count and
  pointing in the description, the other FITS values as text in the user comment (`KEY=value`), and GPS only as
  **Location in images** allows, and the camera sensor's temperature as the EXIF Temperature tag when the stack has
  one (the median of its frames' readings, the same value as `CCD-TEMP`; none without a reading).

## Sky brightness

At the end of every light session (a single shot too; dark runs and Moon runs are never measured) Iris solves the session's last frame against the star catalog on the card, fits the camera's zero point
on the Tycho stars it matched and turns the sky around those stars into a **sky brightness in mag/arcsec² (SQM)**: a
bigger number is a darker sky (a city is about 18, a dark site 21.5 to 22). It goes into the stack FITS, the stack JPEG's
EXIF and session.txt, and the session's line on this page shows it ("SQM 20.4 mag/arcsec²") with **Open in the calculator**,
which opens the Pages calculator with the value filled in and marked as measured (as "at least" for a lower bound). The measurement adds a few seconds
before the stack (up to 30 s when frames have to be retried); a failure never fails the session, it only leaves the value out and says why ("No sky value: ..."). The plate solver is busy for those seconds, so a solve started then answers "busy": try again.

What the value needs, and what it means:

- **A master dark** for the session's exposure and gain. The sky is a fraction of one grey level in an 8-bit frame, so
  only a matching master dark gives the zero level; without one there is no SQM (`nodark`), only the zero point.
- **At least 8 usable stars** (matched, not saturated), measured at the catalog positions. With the default presets
  that is typical at a 25 mm eyepiece and often missing at 12.5 mm and shorter (`fewstars`). A frame that did not solve
  (`nosolve`), no catalog star (`nocat`: no star catalog on the card, or none of its stars in the frame), no optics set
  (`noscale`: set the telescope or a preset in Settings › Optics) or another plate solve running at that moment (`busy`)
  gives no value either (Measure sky adds `notrack`: the mount was not tracking at the zenith); clouds or a trailed last frame fall back to the
  frame before it, up to three.
- **Flags**: *Moon up*, *twilight* (the Sun above -18 deg), and *at least this dark* (`floor`): under a dark sky the sky
  is under three times its own uncertainty, so the number is the faintest value still certain, a lower bound.
- The numbers are a model until they have been checked under a clear sky; expect about 0.3 mag of error.
- **Measure sky** (Camera page) measures the same way at the zenith, the value that compares across sites and nights ([Camera and Imaging](Camera-and-Imaging#measure-sky)). Each run is a line in the night's `SKY.txt`, listed on this page under **Zenith sky** inside the night.

The cards, for programs that read them (the compare page, the [shared image database](Compare-Images#gallery-and-share)): `SKYMAG` (mag/arcsec²), `SKYZP` (the
zero point, mag at 1 ADU/s for one 2x2 luminance cell and one frame's exposure), `SKYNSTAR`, `SKYRMS` (mag), `SKYALT`
(the altitude of the field, whole degrees, only with **Location in images** set to Exact), `SKYALTB`
(the altitude's 10-degree band, lower edge; the only altitude with Off, Fuzzy or Latitude only: a whole altitude with the
latitude, the time and the pointing would give the longitude back), `SKYFLAG` (comma-separated, or empty),
`SKYERR` (only when not measured) and `SKYMETH` (`oac-sky 1`: compare values only with the same method). session.txt
has them on one line, `sky: sqm=20.41 zp=18.32 n=14 rms=0.12 alt=43 altb=40 flags=moon meth=oac-sky 1`, and a
**Stack again** copies that line into the new stack (no new solve); a session from before this version has none. The
altitude can narrow down where a session was taken, so the compare page hides `SKYALT` and `SKYALTB` with the site
values.

The images of a [sky test](Camera-and-Imaging) also carry `BENCHVER` (`oac-bench 1`: the field, the sequences and the
rules of the test; the compare page matches test results only within one version), and its `bench:` line in
session.txt ends with `meth=oac-bench 1`.

## Master darks

One line per master dark (exposure and gain), six at a time (**More (n)**): the FITS download and **Delete** (its
`.txt` goes with it). They are
shared by every night ([Dark frames](Camera-and-Imaging#dark-frames)).

A master is named `<exp>s_x<gain>_b2ispB_<step>.fits`. The two keys say how it was made: `b2ispB` is the mode (2x2
hardware binning, ISP RAW, register set B), the step the camera's temperature. Without the camera temperature sensor
([Hardware](Hardware#camera-temperature-sensor-optional-not-bench-tested)) it is always `notemp` (also with the sensor On and no NTC fitted), and a light subtracts
only a master with the same keys. With the sensor on, the step is the median of the run's readings in 5 °C steps (`t5`,
`t0`, `t-5`); a light takes the master of its own step, else the nearest within 10 °C, else the `notemp` one
([Dark frames](Camera-and-Imaging#dark-frames)). The dark list shows each step ("· 5 °C"); a `notemp` master shows
nothing. The frame count is not part of the name: it is in the master (`STACKCNT`) and its `.txt`, and a dark run with at
least as many frames replaces the master of the same step.

A master from before binning (full resolution, no keys in its name) is listed with "old, unused": it is kept, never subtracted and never counted for "no dark yet". Delete it when you like.

The FITS files carry the camera's mode: `XBINNING` and `YBINNING` (2), `OACMODE` (`b2ispB`), `OACTEMP` (the step, `notemp` without a reading),
`OACVTS` (the sensor's frame length written), `EXPTIME`, `OACDIE` (the ESP32's die temperature, for information only),
`CCD-TEMP` (the camera sensor's temperature in °C, on every frame with a reading; in a stack the median of its frames' readings),
and in a master `OACBIAS` (the median of its bias frames) and `STACKCNT` (frames combined). A stack's `HISTORY` lists
the bias, the master used and the range of the dark scale k.

![Master darks](images/web-05-images-04-darks.png)

![Images page scrolled: the end of Master darks and the first Dark runs](images/web-05-images-00-4.png)

## Dark runs

Below the master darks, newest first, five at a time (**More dark runs (n)**): each pair of Create dark frames (or any
dark session) leaves a dark run in `OAC/DARKS/RUNS/`, beside the masters: its RAW frames, its text and a preview JPEG
of the master it made. The line shows the date and time it started, then the exposure, gain and frame count.

![Dark runs](images/web-05-images-05-darkruns.png)

![Images page scrolled to the end: Dark runs with Delete RAW](images/web-05-images-00-5.png)

- **Delete RAW** shows once the run's master dark is on the card: it deletes the run's folder (its frames, text and
  JPEG, about 2.4 MB a frame) and **keeps the master dark**, which later sessions use. A dark run is only needed again to
  make its master anew. Iris checks the master is still on the card first: if it is gone (deleted from another
  phone, say), nothing is deleted, the page says so and the line shows **Delete** again. Deleting a master reloads
  these lines too.
- **Delete** shows instead when there is no master dark for its exposure and gain yet (a run that was stopped, failed,
  or whose master you deleted); the question says so. For a whole run, **Stack again** first makes the master from its
  frames.
- **Stack again** stacks the run's frames into the master dark, by the same rule as the run itself: a master with more
  frames stays, and the run's own bias measurement (the `bias=` line of its text) goes into the master. Only a whole
  run makes a master: one stopped early (fewer frames than its name counts) or whose text has no bias line is stacked
  into its own folder and keeps the master as it is. A master already on the card is replaced only by a run newer than
  the one that made it; the same or an older run is stacked into its own folder and its text says the master stayed.

Nothing is deleted on its own: a run stays until you delete it.

## The card's folders

```
OAC/NIGHTS/<night>/STACKED/     the stacked JPEGs only: <name>.jpg, one per session
OAC/NIGHTS/<night>/RAWS/        one folder per session, named as its JPEG, <target>_<exp>s_x<gain>_n<count>_<UTC
                                 start>: its frames (<name>_001.fits), <name>.fits and <name>.txt (the session text)
OAC/DARKS/                      master darks (<exp>s_x<gain>_b2ispB_<notemp|t<C>>.fits)
OAC/DARKS/RUNS/                 one folder per dark run (target DARK), its preview JPEG in it
OAC/NIGHTS/<night>/DARKRUNS/    an older Iris's dark runs (listed, never moved)
OAC/CATALOG/                    the star and object catalogs (Settings > SD card)
OAC/BACKUP, OAC/FIRMWARE       Motus's settings backups and the Motus firmware Iris downloaded
OAC/LOGS/                       the temperature log (TEMP_<yyyymmdd>.csv, one line every 10 s)
```

Names: [Files on the card](Camera-and-Imaging#files-on-the-card). Settings > SD card lists `OAC/BACKUP`,
`OAC/FIRMWARE` and `OAC/LOGS` (name, size, date) for downloads. Nothing outside these folders is reachable from the phone, and the
phone cannot upload images.

## A card from an older layout or another tool

Iris writes only to a card it knows as its own. When the card holds anything under `OAC` that Iris does not
make (folders from an older Iris such as `SESSIONS`, `SHOTS`, `RAW`, `STACK` or `DARK`, or another program's files), the
Images page says **This card has files from an older layout or another tool**, with the first of those names, and
offers two buttons:

- **Format card** erases the whole card (after a confirm), as Settings > SD card does.
- **Use anyway** (after a confirm) keeps those files exactly as they are; Iris does not show them and writes its
  own next to them. It leaves a small file, `OAC/LAYOUT`, so it does not ask again for this card.

Until you choose, Iris writes nothing to the card: sessions (single shots too), dark frames, catalog uploads, Motus
update downloads and deletes are refused with a message pointing here, and Settings > SD card says the same. Reading
goes on: Iris's own images are listed and can be downloaded, and plate solving uses the catalogs on the card. Files outside `OAC` (a camera's `DCIM`,
your own folders) are never looked at. A new or freshly formatted card is taken as Iris's at once. Iris never
moves or renames files from an older layout; copy them to a computer if you want to keep them, then format.

File dates come from the card and are right only when Iris's clock was set: it sets it from the internet once it
joins a hotspot that has internet. (Folder and file names use the phone's time instead when it sent one.)

## Downloads

**Download** saves the file to the phone at full size and full bit depth, exactly as it is on the card: no smaller
copy. The page stays where it is (Safari puts the file in Files > Downloads; Chrome and Firefox in their downloads).
A RAW frame is about 2.4 MB and a stack FITS about 4.9 MB; over Iris's WiFi that takes several seconds each.

![Preview](images/web-05-images-03-view.png)

**View** opens a JPEG or a FITS file at full size above the page; **Download** there saves it, **Close** (or STOP) ends
the transfer. Where the browser can share files (Safari on an iPhone, Chrome on Android) a **Share** button sits beside
it and opens the phone's share sheet. On an iPhone or iPad a JPEG has one button instead, **Save / Share**: its sheet
offers **Save Image** (into Photos) and **Save to Files**; a download would only reach Files. The list rows have
**Download**, but not for a JPEG on an iPhone or iPad: use **View** there.

To set images side by side (two stacks, a frame and its stack, tonight and last week) with one zoom, one stretch, blink
and a header table, open the downloaded files in the [compare page](Compare-Images); nothing is uploaded.

## Deleting

Every delete asks first and cannot be undone. A file goes at once; a session or dark run goes a file at a time, with
its stacks, a session's JPEG in `STACKED` too (a session of hundreds of frames takes up to a minute). A dark run's master dark stays (later sessions use
it; delete it under Master darks). Meanwhile the page says **Deleting…** and the lists wait.

## While Iris is busy

Iris does one card job at a time (one more may wait): a download, a list or a delete. A third one gets **Iris busy**:
try again in a moment. A folder that is being written cannot be listed, downloaded from or deleted from until it is
done (**being written now**): the running session's or dark run's folder and its stacked JPEG, the master darks while a
stack runs (the other dark runs stay reachable),
`OAC/FIRMWARE` and `OAC/BACKUP` during a Motus update, and the whole card during a
format. A card format waits until a download or delete ends.

For developers, the routes (`GET /api/images`, `GET`/`POST /api/files`, `GET /api/cam/file`) are described in
`docs/architecture.md` ("Card files").
