# Camera page redesign (round v0.21) — design

Discussed with the user on 2026-12-05/06. **This file is the spec of record and wins over BACKLOG** where they differ:
the BACKLOG Camera item grew in layers (it still names an Eyepiece/Finder switch, "Guiding: today's block" and
Preset/Free/Auto tabs, all superseded here).

- **Layout and flow spec:** the interactive mock `plans/camera-page/mock3/index.html` (open it in a browser; the
  switches at the bottom of its Camera page simulate no camera and no calibrations). The mock is the spec for **what
  the user sees and how it flows**, not for numbers: every figure marked "verify" below is a placeholder.
- Older mocks `mock/` and `mock2/` are history only.
- Decisions: `decisions/0001-session-modes-c4.md` (session modes, binding), `decisions/0002-frame-presets.md`.

## Defaults (confirmed by the user 2026-12-06; 1 changed to UTC)

1. **File and folder names use UTC everywhere** (decided by the user 2026-12-06: shots, sessions, dark runs, night
   folders, master darks; no local time in any name, no UTC offset needed for naming). A night folder is the evening's
   UTC date, **noon to noon UTC**; a session past midnight UTC stays in its evening's folder. (Noon UTC is evening east
   of about UTC+8; there a night can split in two folders. Accepted: names stay pure UTC.)
2. **No clock fallback:** `NIGHTS/NODATE/S0001_...` (today's `S%04lu` id).
3. **Auto-centre after a GoTo is run by the Link**, not the page, so GoTos from Stellarium and the LCD get it too. Off
   switch in Settings › Camera ("Centre after every GoTo", default on).
4. **Keep centred vs guiding at the eyepiece:** Keep centred works only while no session runs (Frame mode, framing);
   during a session the automatic guiding does that job from the session frames. They never run together.
5. **Auto exposure entries:** Auto x1 / Auto x2 / Auto x4 in the Frame preset picker (the user picks the gain, as
   decision 0001 says).

## Recorded decisions this round changes (update CLAUDE.md `## Decisions` in the docs slice)

- 2026-11-30 "any STOP or move ends guiding" → STOP still ends it until tracking starts again; every other move
  (GoTo, Centre on target, nudge, jog) **pauses** it and it resumes by itself after a settle time.
- 2026-11-30 (rename) "`DCIM/OAE_nnnn.jpg` kept" → reversed: every image goes under `/OAFE/NIGHTS/` (below).
- New: guiding has no Start button; one guide calibration per camera position; the finder is an optics preset.

## The three camera purposes (the user's)

1. Behind the eyepiece, alignment assistant: Adjust › Align (shipped in v0.20). The Camera page does not repeat it.
2. Behind the eyepiece, imaging: Frame / Live view, Centre on target, Keep centred, imaging sessions, guiding from the
   session frames.
3. On the finder, guide only: it never saves photos; guiding keeps the mount on target while the user's own camera
   takes the photos (camera shutter: **not this round**, see Out of scope).

## Pages (as in mock3)

### Camera
- **Optics** dropdown first (only the dropdown). The **finder is a preset** in the list (Settings › Optics gets a
  "finder" camera position on a preset); picking it switches the page to the finder layout and the guide calibration
  to the finder's. Switching asks first and is refused while a session, Centre on target or a solve runs.
- **Target line**: common name and id ("Orion Nebula (M42)"), "Change in Point" link.
- **Image** with overlays (font `--fs-s`): top left the field and scale, under it the target's distance from centre;
  bottom left camera, resolution, rate (`OV5640 · 1280×960 · 12 fps` in Live, `OV5640 · RAW · 2 s x4` in Frame);
  top right a **cog** opening the view settings sheet; bottom right a **camera icon** = Save image. Crosshair, tap to
  zoom 1/2/4× (Frame).
- **View settings sheet** (the user liked it): opens over the lower part, image stays visible. Live: size, quality,
  automatic exposure + exposure, automatic gain + gain, flip, mirror (today's Advanced sensor controls). Frame: the
  **histogram** (moved here from the page), automatic stretch + stretch slider, frame exposure and gain. Pickers and
  help open above it.
- **Frame / Live** (finder: **Guide view / Live**). Frame = a loop of short RAW exposures on the Link, each sent as a
  stretched binned preview (~640 px) through an existing route (no new socket). Live = today's MJPEG.
- **Save image** reports in an **alert at the top with Close**, gone by itself after 6 s. Frame saves FITS, Live JPEG,
  full sensor frame (Photo rule).
- **Framing card** (compact): Centre on target; one row **RA − + · DEC − +**; **Keep centred, on by default**.
  - Centre on target: solve, compare with the target, nudge, up to 3 rounds until within 1′. Shared with Point.
  - Nudge: the smallest step the mount can make cleanly (mock says 5″ = one guide pulse: **verify** against B5's
    move-by-angle and the guide pulse minimum), hold to repeat; a nudge moves the spot Keep centred holds.
  - Keep centred (no session running): corrections every frame as guide pulses, a solve on the frame's own stars every
    5 min for slow drift.
- **Imaging session card** (compact): **Frame preset** picker (the presets list + Auto x1/x2/x4, "· no dark yet"
  marked), **Shots** (10/20), one line "Dark ready · about 8 min, 0.2 GB"; **Start session**, **Advanced** (custom
  form: exposure, frames, gain, target name). Running: status, bar, frame counter, time left, over-exposure warning,
  Cancel. Dark box before a preset without a dark; dark advice after Auto/Advanced (decision 0001).
- **Last stack** card: header, status line with the folder path, the stack image, then Stack JPEG / Stack FITS /
  session.txt **under** the image. No RAW frames list, no "All sessions" link.
- **Guiding card**: header "Guiding" (help holds the old intro text); **Guide automatically** (default on); State line
  saying why it is or is not guiding; calibration; RMS; the graph with **time marks** (−3/−2/−1 min/now); the "Correct
  the polar error from the guide drift" checkbox with its limits text in its "?". **No Start button.**
- **No camera**: one card ("No camera", Retry, what still works) instead of the page.
- Help texts live behind "?" buttons; the page shows almost no prose.

### Automatic guiding (the Link decides; works with no phone connected)
- Eyepiece: guides during every session. Finder: guides whenever the mount tracks.
- Pauses on every move; resumes after the settle time (Settings › Camera, verify a default); after STOP waits until
  tracking is on again; needs the position's calibration; paused while Live video holds the camera.
- `guideStopReason` splits into stop (STOP, park, home, tracking off) and pause (GoTo, Centre on target, nudge, jog).
- The API reports the state and its reason (the page's State line).
- **One calibration per camera position** (eyepiece, finder), stored on the Link. A preset switch within a position
  rescales the px/s rates by the scale ratio; far off (the 1-30 % rule of the solve scale offer) asks for a new one.

### Point
- After every GoTo with the camera on an eyepiece: the **Arrived card at the top of the page** (in the flow, not a
  sheet over the list) with one frame, then **Centre on target runs by itself** (rule 3 above; skipped with the reason
  for the Sun, Moon, planets, a typed position, no star catalog or no camera). Buttons: Centre on target, Open in Camera,
  Close.
- **Camera view** button at the top of Point reopens that card with one fresh frame (eyepiece only).
- SYNC never moves the mount (correct as today).
- **Common names first** everywhere ("Orion Nebula" with "M42 · nebula" beside it). File and folder names keep the short
  id (`M42`), else the name cut to letters, digits and `-`.

### Settings › Camera (new tab)
- **Frame presets** (decision 0002): the exposure x gain list, frames per master dark, the summary ("15 presets, 14 with
  a master dark; no dark yet: 50x4"), Create dark frames.
- **Guiding**: one row per position (Eyepiece, Finder) with its own Calibrate button, enabled only while the camera
  sits there (with the reason when not); today's guide settings (source, exposure, aggressiveness, min move, max pulse,
  DEC mode) and the settle time; "Centre after every GoTo".
- Live view settings stay on the Camera page (the cog sheet), not here.

### Images (new tab, replaces the Files page)
- By night (`/OAFE/NIGHTS/<date>/`), newest first: sessions (Stack JPEG, Stack FITS, session.txt, Frames, Delete),
  shots, dark runs; master darks one line each.
- **No thumbnails**: a picture loads only when tapped (connection and RAM). **Paged**: three nights per page ("Older
  nights"), five items per group ("More sessions (n)"), six master darks per page. The API pages too (offset/limit).
- No "All files" box. (Catalog, firmware and backup files stay reachable from Settings › SD card as today.)
- Tab bar: Status, Point, Adjust, Camera, Images, Settings.

### Adjust
- Align › Camera and focus settings: "Range" → **Focus range**, "Step" → **Focus step**.

## SD card layout and naming (BACKLOG "SD card image folders", decided)

```
/OAFE/NIGHTS/2026-12-05/                      the evening's UTC date (noon to noon UTC)
  SHOTS/213012_M42.fits, 213230_MOON.jpg      Save image + shots.txt (one line each)
  SESSIONS/213000_M42_20s_x2_n20/             0001.fits ..., stack.jpg, stack.fits, session.txt
  DARKRUNS/023000_20s_x2_n20/                 a dark run's frames + session.txt
  SHUTTER/                                    reserved for the shutter round
/OAFE/DARKS/20s_x2.fits (+ .txt)              master darks, shared by every night
/OAFE/CATALOG, /OAFE/FIRMWARE, /OAFE/BACKUP   unchanged
```
- `x` always means gain, `n` the count.
- `session.txt` holds everything: mode (preset, Auto with the probe and the locked exposure, custom), exposure, gain,
  count, target (name and id), start and end (UTC; local too when the page gave its offset), site, mount RA/DEC at the start, camera position and
  optics, the dark used, frames kept and dropped, the stack result, guiding RMS or Keep centred corrections,
  saturation, end reason (done / cancel / STOP), Link and Drive versions.
- Old cards: `core/SdCheck` moves `/DCIM/OAE_*.jpg`, `/OAFE/RAW`, `/OAFE/STACK`, `/OAFE/DARK` into the new tree at mount
  (FAT renames; the night from DATE-OBS or the file date), like the `/OAE` → `/OAFE` rename. Never deletes.
- Touches (start points): `core/Files.cpp` `kRoots` and the busy-folder rule, `core/SdCheck.cpp` `kFolders` and the
  unfinished-session scan, `core/Session` `sessionId`, `core/Darks` names, `core/SdApi.cpp` capture name, `/api/sessions`,
  re-stack, the self-test and `SessionRun` paths.

## Small fixes in this round
- Help "?" on checkbox rows: `label.inline > .hq { position:static }` makes the ?'s touch ring cover the whole row
  (measured 532x64 px); keep `position:relative` (the mock's fix) and check every page.

## Constraints (from `firmware/link/CLAUDE.md`; read it)
- All 16 lwIP sockets are taken: the frame loop, Images and every new route reuse existing connections (push or an
  existing route).
- One live-view viewer; a session, a solve or the guide loop owns the camera; the 4.9 MB RAW buffer needs one free PSRAM
  block; internal RAM is scarce (measure).
- Drive ↔ Link parity: Centre on target and auto-centre move the rig from the Link. Decide whether the LCD needs anything
  (rule in root CLAUDE.md: LCD needs a Link feature only when it moves the rig; auto-centre after an LCD GoTo is Link
  side, so likely no LCD change; record the answer).
- Every new phone text in all five `app/lang/*.js` (gate checks it); wiki pages updated in the same change; phone shots
  re-shot.

## Tail: object catalog and star chart (in this round, decided by the user 2026-12-06; see decisions/0003)
- **Object catalog** `objects.bin` built on the Link (like `stars.bin`) from **OpenNGC** (NGC, IC, Messier with common
  names): downloaded over a joined hotspot, written through `.part` and a hash, served as `/api/objects?q=`; Point
  searches it ("from the card"); Settings › SD card shows it with Build / Upload. **Verify** the URL, format, size and
  licence (CC BY-SA 4.0 expected: attribution shown in Settings › SD card and the wiki) before coding. Nothing in the
  firmware or the repo.
- **Star chart** on Point's confirm card: the Link answers a cone query from `stars.bin` (the solver's tile reader):
  **the camera field around the target, stars to mag 11, at most 300**; the phone draws; tap a star, Point here.
- **Star names, both:** (1) about 450 IAU WGSN proper names (Vega, Altair, ...) matched by position, shown first;
  (2) **Tycho IDs** ("TYC 1234-5678-1") for every star. Tycho-2 stays: solving, Align, Centre on target, Keep centred
  and the polar run need it; OpenNGC has no field stars. A star with neither shows "Star, mag 8.5" and RA/DEC.

## Out of scope (stays in BACKLOG)
- **Camera shutter** (phone Bluetooth button, camera Bluetooth by maker protocol, wire on a 3.5 mm jack) and its
  Settings UI: first a bench spike measuring BLE RAM and WiFi coexistence on the Link; the jack GPIO from
  `docs/wiring.md` and the porting rule. No UI without a backend.
- Live video plus Keep centred; option C offset; Camera-page autofocus; Moon preset; screenshot renaming (its own item,
  may ride in the docs slice if cheap).
