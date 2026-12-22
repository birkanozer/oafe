# m29: the phone page builds the catalogs

Status: approach approved (user, 2026-12-22), proven on an iPhone; this text waits for the user's review. Starts after
m28 and m32. Names below are today's (Link = Iris after m28).

## Goal

The page the Link serves downloads Tycho-2 and OpenNGC, builds `stars.bin`, `stars.ids` and `objects.bin` in the browser and
uploads only the finished files. The Link's own builders are removed.

## What the spike showed (2026-12-22, `spike-worker.js`, throwaway)

| | Headless Chrome, PC | iPhone (Brave) |
|---|---|---|
| Download | 149 MB, 54 s | 149 MB, 33 of 35 parts in 61 s |
| Parse, all parts | 2.9 s | 1.3 s |
| Assemble (2 008 703 stars) | 0.4 s | 0.2 s |
| Longest page stall | 1 ms | 5 ms |

- The iPhone page was in the background for 2 min 39 s; two running downloads failed, were retried on return and the build
  ended. Total 153 s with the pause.
- Both files from the iPhone are identical to Chrome's. `stars.ids` equals `make_catalog.py`'s from the original files;
  `stars.bin` equals it too once the unknown-colour marker is the same (see below).
- Not tried: a page reload in the middle (the stored parts), Safari itself, Android, the upload to the board.

## Source

- Tycho-2: `https://vizier.cfa.harvard.edu/viz-bin/asu-tsv` (sends CORS `*`; no gzip). The CDS main server answered 404. One
  source only: when it is down, the page says so and names the PC script.
- 35 requests, three at a time: `tyc2` in 32 ranges of TYC1 with `VTmag<=12`; stars without VT; stars without a mean
  position (`pflag=X`, observed position); `suppl_1`.
- The observed position is asked as `RA(ICRS)` / `DE(ICRS)`. The service silently drops column names it does not know, so
  each reply's header line is checked against the asked columns.
- OpenNGC: the pinned release files on `raw.githubusercontent.com`.

## Build

- One Worker, so the page and STOP keep working. Each parsed part is stored on the phone (IndexedDB); a retry, a reload or a
  later visit goes on from there. Parts are cleared once the files are on the card, or when the format version changes.
- A build with fewer than 1 500 000 stars is refused, as today.
- **Fix that comes with it:** an unknown colour is written as -32768. Today's builders write -32767, which the reader takes
  for a real colour of -32.767 mag (2 182 stars). The reader accepts both, so older cards are fixed too.

## Upload

- The existing `/api/catalog/upload`: pieces in order, `.part` file, header check, swap at the end. The old catalog stays
  until the new file is complete. Order: `stars.bin`, then `stars.ids` (24 MB together), or `objects.bin`.
- A failed upload is started again from the stored parts, without a new download.

## Page

- Settings > SD card, same place and buttons; the "catalog missing" banner opens the same dialog.
- The dialog says: about 150 MB (mobile data is named), the internet it needs, keep the page open, and the credits.
- During the build: progress, Cancel, a warning on leaving, the screen kept on (from m32).
- Refused during a session, as an upload is today.
- Limit: a phone that is only on the Link's own WiFi may have no internet. The dialog then offers the shared hotspot or the
  PC script. Stored parts allow this too: download on any network with the page open, upload once back on the Link.

## Removed and kept

- Removed from the Link: the download, gunzip and build code in `hw/Catalog.cpp`, the parsers in `core/Tycho.cpp` and
  `core/Objects.cpp` that only the build uses, `POST /api/catalog {build}` and its texts.
- Kept: the readers, the upload, and what the star names and the chart use (`tycho::move`, `tycText`).
- Kept: `make_catalog.py` and `make_objects.py`, for the card reader route and as the test's reference.
- Changes the 2026-12-06 decision ("built on the Link or a PC") to "on the phone page or a PC".
