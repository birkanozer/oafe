# Compare Images

The **compare page** puts several of your images side by side: two stacks of the same target, a frame and its stack, a
dark frame next to a light frame, last week's session next to tonight's. It is a static page on the project's GitHub
Pages site (<https://birkanozer.github.io/openastrocam/compare.html>, linked from the calculator and the explainer), in the same
five languages as the other Pages. It opens FITS and JPEG files from OAC Iris (the camera module), and FITS files from any other
software too.

**Nothing leaves your browser.** The files are read on your phone or computer only: nothing is uploaded. They stay in
memory and are gone when you close the page, unless you switch on [Keep on this device](#keep-on-this-device) (only the
order you chose and the language are remembered otherwise). The page needs internet once, to
load; the browser then keeps a copy of the page, so after that one visit it also opens without a connection (for
example next to the telescope with no signal), so long as the browser keeps its copy of the site. The location in a file (the site's latitude and longitude, a JPEG's GPS tags) is
never shown and never copied; the same goes for the sky altitude cards (`SKYALT`, `SKYALTB`), which hint at the latitude. The measured
sky brightness (`SKYMAG`, SQM) is shown, in the label line and the table.

## Contents

- [Getting the files off Iris](#getting-the-files-off-iris)
- [Opening files](#opening-files)
- [The grid](#the-grid)
- [Zoom, move and the pixel probe](#zoom-move-and-the-pixel-probe)
- [Stretch](#stretch)
- [Blink](#blink)
- [Header table](#header-table)
- [Measures](#measures)
- [Benchmark](#benchmark)
- [Gallery and Share](#gallery-and-share)
- [Keep on this device](#keep-on-this-device)
- [Limits and supported browsers](#limits-and-supported-browsers)

## Getting the files off Iris

The page opens files on the device it runs on, so first save the images from Iris: on the
[Images page](Images-and-Sessions#downloads) open a night and a session, then **Download** the stack (`<name>.fits`),
a frame (`<name>_001.fits`) or the JPEG. They land in your phone's Files or downloads; or take the SD card to a computer
(`OAC/NIGHTS/<night>/RAWS/<name>/` holds the FITS files, `STACKED/` the JPEGs;
[the card's folders](Images-and-Sessions#the-cards-folders)). Then open the compare page on the same device and pick the
files.

## Opening files

![Compare page, four images](images/cmp-01-grid.png)

On a phone the page is one column. Its first screen: the title and language, the two open buttons, the limits and the
privacy note, **Keep on this device**, the latitude box, the **View** switch (Images, Measures, Benchmark), **Linked
stretch**, **Order** and **Blink**:

![Compare page on a phone, first screen: Open files, Keep on this device, View, Linked stretch, Order and Blink](images/cmp-04-phone-blink.png)

- **Open files (FITS, JPEG)** picks any number of files at once; you can also drop files anywhere on the page, or add
  more later. **Open a folder** (computers; not on iPhone) opens every FITS and JPEG in a folder.
- A file that cannot be read is named with the reason ("cut short", "not a FITS or JPEG file", "a pixel format this page
  does not read") and the rest still opens.
- What went wrong with something you tapped drops from the top of the page and stays until you close it or try again; a
  short confirmation ("Copied.") leaves by itself after a few seconds.
- Up to **8 images** at once. The size limits depend on the device: on a phone or tablet 24 megapixels in total and 6
  per image, on a computer 48 and 24 (a colour image counts double). The page shows the numbers for your device. A file
  over a limit is refused with the reason and nothing else changes: remove an image, then add it again.

## The grid

On a phone the images stack, one under the other, each with its label, **In blink**, **Options** and the next image
(the page scrolled, two more screens):

| Grid, scrolled | Grid, scrolled |
| --- | --- |
| ![Compare grid on a phone: the 10 s frame, the 26 s frame and the 10 s stack under their labels, each with In blink and Options](images/cmp-04-phone-blink-3.png) | ![Compare grid on a phone: the 26 s frame and the JPEG with In blink and Options](images/cmp-04-phone-blink-4.png) |

Images are grouped by target, then exposure and time, each group under its own heading; the label under each image says
the target, exposure x gain, frames in the stack (or "dark master" / "dark frame"), the Iris version, the file name and
the size. **Order** can instead keep the images in the order they were opened. Each image's **Options** hold what is
specific to it:

| Control | What it does |
|---|---|
| **Colour (Bayer pattern)** | **Auto** reads the pattern from the file; **RGGB**, **BGGR**, **GRBG**, **GBRG** override it when another program wrote a wrong or missing one; **Mono** shows the raw mosaic as it is. |
| **Flip vertically** | For files stored the other way up. |
| **Black point**, **Midtone**, **White point** | The stretch of this image (see below). |
| **Reset (auto stretch)** | Back to the automatic stretch. |
| **Use as reference** | Makes this image the one whose stretch the others share. |
| **Remove** | Takes the image off the page and frees its memory. |

A JPEG is already stretched, so it is shown **as stored** and has no stretch controls.

## Zoom, move and the pixel probe

![Zoom and probe](images/cmp-02-zoom-probe.png)

One zoom and one position apply to every image, so a star or a defect stays in the same place in all of them.

- Mouse: wheel to zoom, drag to move, double click to fit again. Phone: pinch to zoom, drag to move, double tap to fit.
  Keyboard (click an image first): **+** and **-** zoom, the arrow keys move, **0** fits.
- Hover (or tap) a spot: a ring marks the same spot in every image, and the lines below the grid give each image's value
  there (R, G, B), its **background** and its **noise**. Values are in **ADU** for Iris's FITS files (the 8-bit scale
  Iris's own numbers use), "data" for other FITS files, and "display values" for JPEGs. A pixel that is not a number
  shows "-".

## Stretch

Raw data is dark, so every FITS is stretched to show faint detail: a black point, a midtone and a white point, set
automatically from the image's own background and noise. With **Linked stretch** on (the default) every image uses the
**reference image's** three values, so a brighter background in one image looks brighter: that is the point of comparing
a frame with a stack or last week with tonight. Change the sliders on the reference image and all of them follow; on
another image the sliders are locked while the stretch is linked. Turn **Linked stretch** off and each image uses its own
stretch. A FITS in other units than Iris's ADU is always stretched separately, and the line under the checkbox names it.
A JPEG is already stretched: it is always shown as stored, with no sliders, and never counts as the reference.

## Blink

![Blink on a phone, scrolled: the blink picture, Start, Step every, and the first image of the grid](images/cmp-04-phone-blink-2.png)

**Blink** shows one image at a time, in the same place and zoom as the others, and steps through them: **Start** steps
by itself every 0.5, 1 or 2 s; tapping the image, or the left and right arrow keys, steps by hand. What differs between
the images (a hot pixel, a satellite trail, a drifting star, a sensor that glows) blinks. Tick **In blink** under an image
to include or leave it out.

## Header table

On a phone the **Header table** is the closed row at the end of the page:

![Compare page on a phone, the end of the page: the last image and the closed Header table row](images/cmp-04-phone-blink-5.png)

![Header table](images/cmp-03-table.png)

**Header table** lists the FITS header (or JPEG metadata) of every image in columns, with the useful rows first
(target, exposure, gain, stack count, image type, focal length, temperature, Iris version) and a **≠** on every row where
the images differ, so the setting you changed between two shots is easy to spot. **Copy as text** copies the table
(tab separated) for a forum post or a bug report. The location is left out of the table and the copy.

## Measures

![Measures table](images/cmp-05-measures.png)

The **View** switch (Images, Measures, Benchmark) changes what the page shows for the images already open. **Measures**
lists one column per image, with a **≠** on every row where the images differ:

- **Stars found** and the **FWHM** (star width, in pixels and in arcseconds), from a Gaussian fit on the brightest stars
  that are not saturated (saturated stars are skipped). A FWHM under 2 cells (2 pixels on a mono sensor,
  4 pixels on a colour sensor, whose 2x2 pixels are measured as one cell) is marked "undersampled".
- **Background** and **noise** (ADU, measured on the image's grid), and the **SNR** of the stars.
- **Limit at SNR 5**: the faintest star the image would show at a signal to noise of 5, worked out from the stars it
  does show. It is a property of the rig and the sky, unlike the faintest star found, so it is in ADU per second; it is
  in **magnitudes** only for images that carry Iris's sky zero point (`SKYZP`, with `SKYMETH` = `oac-sky 1`).

Only FITS files are measured: a JPEG is already stretched, so it gets no numbers. The measure uses the same
2x2-cell luminance and aperture rule as Iris's own sky meter ([Images and Sessions](Images-and-Sessions)).

## Benchmark

![Benchmark view 2](images/cmp-06-benchmark.png)

**Benchmark** puts an image next to other images taken with a similar rig and sky. Pick the **Question** and the
**Image**; the line under the graph says how many images match and how many come from this device. The sliders widen
how near the sky (mag/arcsec²), the sensor temperature, the latitude and the altitude band must be. A value a file does
not have (no sky measurement, no temperature) matches anything and is marked with "?"; a sky given only as a lower bound
(`floor`) matches only darker or equal skies.

1. **Does my rig give what it should?** Your image beside images of the same rig, target class and settings: the limit,
   the FWHM and the star SNR, with a median line and the middle half from 3 matches up.
2. **Best settings for my rig:** the same rig with any exposure and gain: the limit against the total exposure, with the
   curve a limit should follow with the square root of time.
3. **What would another rig give?** Any rig, with the limit for one second of total exposure, the faintest rig first.

In 2 and 3 the limit is in magnitudes when the image you look at has Iris's sky zero point (only matches with one
are drawn). Otherwise it is in ADU per second divided by the gain (Iris's x1 to x8), so images at different gains
compare; view 3 then also divides by the light the rig collects and takes only rigs within 25 % of your pixel scale.
A file without a gain counts as x1.

The telescope, eyepiece, Barlow, camera and camera lens must be equal for 1 and 2. A file with no optics values (older
Iris versions, other software) shows a small form in its **Options** to fill them in (aperture, focal length, eyepiece,
Barlow, camera position, camera lens, camera, pixel scale); a Barlow left empty means none, an Iris file without a camera
name gets the OV5640, and the measurement record notes which values were typed. A typed pixel scale also gives the FWHM
in arcseconds. The latitude for
matching is a value you type; it is never read from a file, and kept only to the nearest 5 degrees. A **Target** select
(star field, deep sky, planet, Moon) is set from the target name and can be changed.

Your own images count as matches, so the views work from the first image. Shared images from the image database will
join them once it opens ([Gallery and Share](#gallery-and-share)). Nothing is sent from the page.

## Gallery and Share

**Today the shared image database is not open.** The **Gallery** says "The image database is not open yet" and lists
nothing. **Share** (the button under each FITS image) only *checks* the stack: it tells you which values are ready and
what is missing, and how to fix it on Iris (for example the optics settings, or a stack of light frames instead of a
single frame). It makes no files, asks for no names and sends nothing.

When the database opens (it waits for the image repository to go public, see
[Contributing](Contributing)), the Gallery will list the shared stacks, filter them by rig and sky and
open them in the compare page, each with its credit. Share will then make three files in your browser (the stack's
FITS with the exact location, the time of day and your optics note removed, its JPEG, and a small manifest), and you
upload them to the image repository as a GitHub pull request. The latitude is read once, rounded to the nearest
5 degrees, and the exact value is never shown or kept. Images are shared under CC BY-NC 4.0 with a contributor licence;
a name or photo is removed on request.

## Keep on this device

By default the images and their measurements live in memory only. **Keep on this device** stores each opened file, as it
is, in this browser (IndexedDB, for this site), together with its measurements: the place, the count and the size are
shown under **Stored data**, where one image or all can be deleted. The next time you open the page with kept data a
dialog asks **Keep** or **Delete**: **Keep** opens the kept images again (with their target class and typed values) and
adds kept measurements whose file was not kept to the Benchmark as this device's own; **Delete** removes everything.
Turning the switch on after images are open keeps their measurements and their files; when some file can no longer be
read, the page says to open it again to keep the picture too. **Delete all** also forgets the typed latitude. A private-browsing window or blocked storage cannot keep data: the switch says so
and stays off. A measurement record holds no site value, no pointing and no time: the date only, the altitude as a
10-degree band and the latitude to the nearest 5 degrees. Nothing is kept unless the switch is on, and nothing is
uploaded either way.

## Limits and supported browsers

The page needs a browser that runs module workers and OffscreenCanvas: Safari on iOS 16.4 or later, or a current Chrome
or Firefox. Anything older gets one "not supported" message and the other Pages keep working. If the page's image engine
stops (usually out of memory on a phone), it says so; reload and open fewer or smaller images.
Compare reads the same FITS files Iris writes ([Images and Sessions](Images-and-Sessions)); FITS files with 8, 16
or 32 bit integers or 32 or 64 bit floating point data, mono or an RGB cube, open.
