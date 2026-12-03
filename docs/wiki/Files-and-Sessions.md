# Files and Sessions

The **Files** page shows what the Link keeps on its SD card: your imaging sessions and every folder the Link writes.
You can view, download and delete files from the phone, without taking the card out. It has no tab of its own: open
it from the Camera page (**All sessions and files on the card**, under the session's files) or from Settings > SD card
(the same link). The tab bar marks Camera meanwhile.

## Contents

- [Imaging sessions](#imaging-sessions)
- [Files on the card](#files-on-the-card)
- [Downloads](#downloads)
- [Deleting](#deleting)
- [While the Link is busy](#while-the-link-is-busy)

## Imaging sessions

![Files page](images/web-files.png)

Every long-exposure session in `OAFE/RAW`, newest first, ten at a time (**More** loads the next ten). Each line shows the
target, the date and time (your phone's clock when the session started, shown in local time), the frames on the card,
the exposure, the gain, and whether the session is stacked. The session that is running now shows as **running now**
and cannot be opened until it ends.

Tap a session to open it:

![A session](images/web-files-session.png)

| Item | What it does |
| --- | --- |
| **Back** | Back to the list. |
| **Delete** | Deletes the session after a confirm: its folder (every frame and session.txt) and its stack JPEG and FITS. A dark session's master dark in `OAFE/DARK` stays (later sessions use it; delete it under Files if you want). |
| Date, Target, Frames, Exposure, Gain, Stack | The session's settings. Frames: on the card / asked for. |
| Stack picture | The stack JPEG at full size, loaded when you open the session. |
| **Stack JPEG**, **Stack FITS**, **session.txt** | Downloads at full size. |
| Frames | Every file in the session folder: **View** draws a RAW frame at full size; **Download** saves it as stored (16-bit FITS). |

A RAW frame is the sensor's colour mosaic (Bayer BGGR), so its preview shows a fine checker pattern: that is the data,
not a fault. Use Siril or DeepSkyStacker on the FITS files for real work.

Sessions numbered `S0001_...` (started without the phone's clock) are listed before the dated ones.

## Files on the card

Pick a folder: `OAFE/RAW` (one folder per session), `OAFE/STACK` (stacks), `OAFE/DARK` (master darks), `DCIM` (Capture
to SD pictures), `OAFE/BACKUP` (the Drive's settings backups) or `OAFE/FIRMWARE` (Drive firmware the Link downloaded).
Each row shows the name, the size and the date. In `OAFE/RAW`, **Open** goes into a session folder and **Up one folder**
comes back. Nothing outside these folders is reachable from the phone, and the phone cannot upload here.

Dates come from the card and are right only when the Link's clock was set: it sets it from the internet once it joins a
hotspot that has internet. Without that, rows show no date (session dates come from their names and are always shown).

The list shows the newest names first, 20 at a time (**More** for the next ones). The Link reads the whole folder for
each page, so a folder with thousands of pictures takes a moment.

## Downloads

**Download** saves the file to the phone at full size and full bit depth, exactly as it is on the card: no smaller
copy. The page stays where it is (Safari puts the file in Files > Downloads; Chrome and Firefox in their downloads).
A RAW frame is about 9.8 MB and a stack FITS about 19.6 MB; over the Link's WiFi that takes several seconds each.

![Preview](images/web-files-view.png)

**View** opens a JPEG or a FITS file at full size above the page; **Download** there saves it, **Close** (or STOP) ends
the transfer.

## Deleting

Every delete asks first and cannot be undone. A file goes at once; a session folder goes a file at a time (a session of
hundreds of frames takes up to a minute). Meanwhile the page says **Deleting…** and the lists wait.

## While the Link is busy

The Link does one card job at a time (one more may wait): a download, a list or a delete. A third one gets **Link busy**:
try again in a moment. A folder that is being written cannot be listed, downloaded from or deleted from until it is
done (**being written now**): the session's own folder while it exposes, `OAFE/STACK` and `OAFE/DARK` while it stacks,
`DCIM` while a picture is saved, `OAFE/FIRMWARE` and `OAFE/BACKUP` during a Drive update, and the whole card during a
format. A card format waits until a download or delete ends.

For developers, the routes (`GET /api/sessions`, `GET`/`POST /api/files`, `GET /api/cam/file`) are described in
`docs/architecture.md` ("Card files").
