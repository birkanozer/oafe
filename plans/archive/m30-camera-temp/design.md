# m30 camera-temp: camera fixes from the 2026-12-21 bench, temperature log

Source: bench run of 2026-12-21 (stage 5 of the 2026-12-14 bench plan) and the user's requests in that session.

## 1. Camera off WiFi's core (done, t00)

With the camera on, the Link lost 60-100 % of pings and live view fell to 0 fps (BACKLOG "Live view vs WiFi",
2026-12-09). Cause: esp32-camera's `cam_task` (priority 23) was pinned to core 0 with WiFi (23) and lwIP (18), and live
view captures continuously (`CAMERA_GRAB_LATEST`). `CONFIG_CAMERA_CORE1=y` moves it: 0 % loss, live view 10-20 fps.
Bench: 15 cm ribbon works, 35 cm freezes live view (`docs/wiring.md`).

Stop capture with no viewer (`CAMERA_GRAB_WHEN_EMPTY` for live view): decided by a measurement, not assumed. The 15 cm
run showed 181-640 ms and 10 % loss in its first minutes after boot (R.2b), 9 ms four minutes later (R.2c); the first
core-1 run also started at 125 ms. A discriminating run (reboot, first 3 min, camera on vs `cam off` right after boot,
`.progress/.../boot-discriminate.txt`) rules: camera-on clearly worse -> t08 below goes in; equal -> the boot load
is not the camera, the item is dropped as a ruling and the 2026-12-09 BACKLOG item stays open until a soak.

Core 1 now also carries `cam_task` (priority 23) next to the Arduino loop task (LCD/Drive polls, priority 1) and the
Link's tasks pinned to core 1 (t01 lists them from `xTaskCreatePinnedToCore`). Bench checks for regressions: a 20-frame
session (no lost slot), the Drive link with live view on, a focus / autofocus run.

## 2. Frame loop blocks sessions and dark runs

Bench: with the Camera page in Frame mode, Start session and the dark question's "Prepare dark" failed with "camera not
ready" 2-3 s after the start; with the page on Live and the laptop's page closed, the session started. The page's own
`stopLoop()` runs before a start (`app/ses.js:218, 296`), so the likely restarter is **another page** (the laptop, a
watcher, also in Frame mode) whose poll calls `startFrame()` whenever the loop is off (`app/cam.js:90`).

The error seen was "kamera hazır değil" (not ready), not `busy`, and the Link log showed the Frame loop starting and
ending every ~2 s with live view re-armed in between. So t01 starts with a trace, before any remedy:
- which path returns not-ready (session start, dark run start) and on what state;
- why the Frame loop ends by itself every ~2 s (lease, a refusal, live view taking the camera back) and who starts it
  again (this page's poll, another page's poll);
- then the fix at the root, on the Link where that covers every page. Candidate remedies, only if the trace shows them:
  a camera job ends a running Frame loop itself instead of refusing; a loop start is refused `busy` while a job holds
  the camera; a watcher page does not start the loop.

## 3. "Later" on the dark question

Bench: Start session -> "no master dark" -> Later: nothing started; the next start did not ask again, so Later was
probably stored (`oae-darklater`, `app/ses.js:202-206`) and the start then failed like §2. Folded into t01: after the
§2 fix, reproduce the Later path (host or page test); change it only if it still fails.

## 4. Temperature log

User rulings (2026-12-21): a sample every 10 s; the last 6 h on the phone by default; every sample on the card at once;
chip and camera.

- Sample: in the loop task at the existing 10 s die timer (`main.cpp` dieAt): `temperatureRead()` (chip) and
  `camtemp::read()` (camera NTC; only when trusted, else empty). One sample = UTC seconds (0 with no clock) + uptime s
  + chip 0.1 C + camera 0.1 C or none.
- RAM: a 2160-sample ring (6 h at 10 s) in PSRAM, about 17 KB at 8 bytes a sample.
- Card: the loop task never touches the card. It hands the sample to a small writer task (queue of a few samples; a
  full queue drops the oldest and counts it) that appends one line through `sd::job` to
  `/OAFE/LOGS/TEMP_<yyyymmdd>.csv` (UTC date), header `utc,uptime_s,chip_c,camera_c` on a new file. No clock:
  `TEMP_NODATE.csv`, `utc` empty. Written only when `sd::writable()`; no card = RAM only. The card check
  (`sd: check ... not the Link's`) must count `/OAFE/LOGS` as the Link's.
- A torn last line (power pulled mid-append) is tolerated: readers (the phone, PC tools) skip a line that does not
  parse; the writer starts each append on a new line if the file does not end in `\n`.
- API: `GET /api/temps` returns the ring oldest first: `{"step":10,"now":<utc s or 0>,"up":<uptime s>,"chip":[...],
  "cam":[...]}` (`null` = no camera reading; a sample's time = now - (n - 1 - i) x step, gaps from a reboot are not
  bridged: the ring starts empty at boot). 2160 samples are ~25 KB of JSON against ~14 KB free internal RAM: the reply
  is sent in chunks (httpd chunked send from a small buffer), never built whole in internal RAM. Open to every page.
- `/OAFE/LOGS` must be listed and downloadable through the existing files API (check its folder whitelist). Note:
  beta.19 and older treat `/OAFE/LOGS` as foreign and stop writing to such a card until Format / Use anyway: going
  back to an older image after this one needs that choice on the phone (CHANGELOG line).
- Phone: a Temperatures card (Settings > System, beside the chip temperature it already shows, or where the implementer
  finds the system readouts) with a plain SVG line chart, chip and camera, last 6 h, min/max/now, and a link to the
  day's CSV through the existing file download. No chart library.
- Longer than 6 h: the card files (one per UTC day). No setting for the ring length (YAGNI).

## 5. Camera temperature in the stack

Each light frame's FITS already carries `CCD-TEMP` (camera, when trusted) and `OAFEDIE` (chip) (`hw/Session.cpp:3498-3501`,
per frame at readout; t05 adds a host test that proves it). Add:
- the stack FITS: `CCD-TEMP` = median of its frames' readings (when any frame had one). `core/Fits.hpp:75` says the
  stack header has no card free: either swap a less useful card or let the header grow by a 2880-byte block, and then
  check every reader of stack FITS for a fixed one-block header (re-stack on the Link, `app/`, `pages/` compare,
  `tools/`, the bench scripts);
- the stacked JPEG: EXIF Temperature (tag 0x9400, SRATIONAL, C) with the same value, from the stack header
  (`core/Exif.cpp`). No camera reading: no tag (the chip temperature is not the sensor's).

## 6. Camera page UX (bench notes)

- Start session says what it starts: the button (or a line right above it) reads the preset, e.g. "Start: 10 s, x2,
  20 frames".
- The imaging session card sits right under the camera view, not at the page end.
- Help text under the Frame nudge (RA/DEC fine moves) and Autofocus shortened to one line each; the long text goes
  behind the page's existing help button (`help_*` keys, `app/help.js`).
- RA/DEC fine moves without a guide calibration: buttons disabled with a one-line reason, not silently doing nothing.

Out of scope, to BACKLOG: on-screen alerts as one modal for every page warning (design of its own); why Auto exposure
drifts during a scan (question, not yet understood); keep the phone screen on during long jobs (already in BACKLOG);
saving images to Photos (already in BACKLOG).

## Tests

- Host tests (native): the ring (wrap, order, 6 h length), the CSV line format (no clock, no camera), the stack
  median of CCD-TEMP, the EXIF Temperature tag bytes.
- `tools/gate.sh`.
- Bench (user, at the next bench session): flash the new beta first (needs the user's OK: nothing is flashed while
  they are away), then the temperature card fills and the card file grows a line every 10 s, Frame mode on two pages
  plus Start session, the Later path, live view rate, the core-1 regression checks (§1), then 5.4/5.5.
