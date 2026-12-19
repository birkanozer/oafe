# Compare Images

The **compare page** puts several of your images side by side: two stacks of the same target, a frame and its stack, a
dark frame next to a light frame, last week's session next to tonight's. It is a static page on the project's GitHub
Pages site (<https://birkanozer.github.io/oafe/compare.html>, linked from the calculator and the explainer), in the same
five languages as the other Pages. It opens FITS and JPEG files from the OAFE Link, and FITS files from any other
software too.

**Nothing leaves your browser.** The files are read on your phone or computer only: nothing is uploaded, nothing is
stored (no cache, no database; only the order you chose and the language are remembered). The page needs internet once, to
load; the browser then keeps a copy of the page, so after that one visit it also opens without a connection (for
example next to the telescope with no signal), so long as the browser keeps its copy of the site. The location in a file (the site's latitude and longitude, a JPEG's GPS tags) is
never shown and never copied; the same goes for the sky altitude cards (`SKYALT`, `SKYALTB`), which hint at the latitude. The measured
sky brightness (`SKYMAG`, SQM) is shown, in the label line and the table.

## Contents

- [Getting the files off the Link](#getting-the-files-off-the-link)
- [Opening files](#opening-files)
- [The grid](#the-grid)
- [Zoom, move and the pixel probe](#zoom-move-and-the-pixel-probe)
- [Stretch](#stretch)
- [Blink](#blink)
- [Header table](#header-table)
- [Limits and supported browsers](#limits-and-supported-browsers)

## Getting the files off the Link

The page opens files on the device it runs on, so first save the images from the Link: on the
[Images page](Images-and-Sessions#downloads) open a night and a session, then **Download** the stack (`<name>.fits`),
a frame (`<name>_001.fits`) or the JPEG. They land in your phone's Files or downloads; or take the SD card to a computer
(`OAFE/NIGHTS/<night>/RAWS/<name>/` holds the FITS files, `STACKED/` the JPEGs;
[the card's folders](Images-and-Sessions#the-cards-folders)). Then open the compare page on the same device and pick the
files.

## Opening files

![Compare page, four images](images/cmp-01-grid.png)

- **Open files (FITS, JPEG)** picks any number of files at once; you can also drop files anywhere on the page, or add
  more later. **Open a folder** (computers; not on iPhone) opens every FITS and JPEG in a folder.
- A file that cannot be read is named with the reason ("cut short", "not a FITS or JPEG file", "a pixel format this page
  does not read") and the rest still opens.
- Up to **8 images** at once. The size limits depend on the device: on a phone or tablet 24 megapixels in total and 6
  per image, on a computer 48 and 24 (a colour image counts double). The page shows the numbers for your device. A file
  over a limit is refused with the reason and nothing else changes: remove an image, then add it again.

## The grid

Images are grouped by target, then exposure and time, each group under its own heading; the label under each image says
the target, exposure x gain, frames in the stack (or "dark master" / "dark frame"), the Link version, the file name and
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
  there (R, G, B), its **background** and its **noise**. Values are in **ADU** for the Link's FITS files (the 8-bit scale
  the Link's own numbers use), "data" for other FITS files, and "display values" for JPEGs. A pixel that is not a number
  shows "-".

## Stretch

Raw data is dark, so every FITS is stretched to show faint detail: a black point, a midtone and a white point, set
automatically from the image's own background and noise. With **Linked stretch** on (the default) every image uses the
**reference image's** three values, so a brighter background in one image looks brighter: that is the point of comparing
a frame with a stack or last week with tonight. Change the sliders on the reference image and all of them follow; on
another image the sliders are locked while the stretch is linked. Turn **Linked stretch** off and each image uses its own
stretch. A FITS in other units than the Link's ADU is always stretched separately, and the line under the checkbox names it.
A JPEG is already stretched: it is always shown as stored, with no sliders, and never counts as the reference.

## Blink

![Blink on a phone](images/cmp-04-phone-blink.png)

**Blink** shows one image at a time, in the same place and zoom as the others, and steps through them: **Start** steps
by itself every 0.5, 1 or 2 s; tapping the image, or the left and right arrow keys, steps by hand. What differs between
the images (a hot pixel, a satellite trail, a drifting star, a sensor that glows) blinks. Tick **In blink** under an image
to include or leave it out.

## Header table

![Header table](images/cmp-03-table.png)

**Header table** lists the FITS header (or JPEG metadata) of every image in columns, with the useful rows first
(target, exposure, gain, stack count, image type, focal length, temperature, Link version) and a **≠** on every row where
the images differ, so the setting you changed between two shots is easy to spot. **Copy as text** copies the table
(tab separated) for a forum post or a bug report. The location is left out of the table and the copy.

## Limits and supported browsers

The page needs a browser that runs module workers and OffscreenCanvas: Safari on iOS 16.4 or later, or a current Chrome
or Firefox. Anything older gets one "not supported" message and the other Pages keep working. If the page's image engine
stops (usually out of memory on a phone), it says so; reload and open fewer or smaller images.
Compare reads the same FITS files the Link writes ([Images and Sessions](Images-and-Sessions)); FITS files with 8, 16
or 32 bit integers or 32 or 64 bit floating point data, mono or an RGB cube, open.
