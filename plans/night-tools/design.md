# Night tools: design

Round requested by the user on 2026-12-07, after the link-perf bench. Branch `feature/night-tools`, cut from
`feature/link-perf` (that branch is not merged into `dev` yet; merge it first, or ship both together).

## Goals

1. **Faster file sends.** Measured 2026-12-07, Link 0.21.0-beta.3 plus link-perf, stacked JPEG of 875 KB:
   - On the Link's own access point: 89 KB/s.
   - On home WiFi: 24 KB/s.
   - The radio and lwIP can carry several hundred KB/s or more.
   - Find where the time goes, then fix the biggest cost.
2. **Session names** (inside the new layout, goal 6).
   - An Auto session says so: `UMA_auto50s_x1_n20_20261207031233`. Today the name reads like the 50 s preset.
   - A session with no target writes `NT` where the target goes. Today that part is left out.
   - Times stay UTC.
3. **Nights switch at 10:00 local solar time, 2 h before local solar noon** (user, 2026-12-07). The night is computed
   from the site's longitude, which the Drive stores. Switching before noon keeps late-morning and afternoon test
   sessions, and daylight targets such as Venus before sundown, with the evening they lead into.
   - Today a night switches at noon UTC. East of about UTC+6 that splits one observing night in the evening.
   - Names and FITS stay UTC.
   - No site set: noon UTC, as today.
4. **Dark runs move next to the master darks.**
   - Path: `OAFE/DARKS/RUNS/DARK_<exp>_x<gain>_n<count>_<yyyymmddhhmmss>/`, from the UTC start (the same shape as a
     RAWS session folder, target `DARK`). The frames inside keep their current names.
   - No clock: `DARK_<exp>_x<gain>_n<count>_S0007`.
   - The masters stay at `OAFE/DARKS/<exp>_x<gain>.fits`.
   - Old cards: `NIGHTS/<night>/DARKRUNS/<id>` folders are renamed into the new place at mount, never deleted. This
     follows the 2026-12-06 SD layout rule.
5. **Activity banner.**
   - A permanent strip above STOP, on every page. It lists what runs:
     - imaging session (frame n/N, then stacking)
     - re-stack
     - dark run (pair i/N, frame n/N)
     - a download the page streams (%)
     - Link or Drive update (step and %)
     - catalog build
   - Each item has a cancel button. The button opens a confirm modal: "Stop <job>? <what is lost>".
   - Cancellable: all of the above while safe. A Link or Drive update stops being cancellable once it writes flash
     (the Link's OTA write, the Drive loader's install). From then on it shows progress only.

6. **New card layout per night** (user, 2026-12-07 afternoon). Replaces `SHOTS/` and `SESSIONS/`:
   ```
   NIGHTS/<night date>/
     STACKED/   only the stacked JPEGs: <base>.jpg
     RAWS/<base>/
          <base>_001.fits ...   the frames (3 digits; 999 is the session maximum)
          <base>.fits           the stacked FITS
          <base>.txt            the session text (was session.txt)
   <base> = <target>_<exp>_x<gain>_n<count>_<yyyymmddhhmmss>
   ```
   - The RAWS folder name matches the stacked JPEG's name exactly.
   - `<night date>` is the local date of the evening (goal 3). Every name inside is UTC.
   - Every name that carries a time uses the full UTC `yyyymmddhhmmss` (sessions, frames, stacks, dark runs), so names
     sort right. No clock: night `NODATE`, `S<nnnn>` in place of the timestamp.
   - `<target>` is `NT` with no target; `<exp>` is `auto<exp>` for Auto sessions (goal 2).
   - **Single shots are 1-frame sessions** (`n1`). The capture buttons start a light session with count 1, with full
     session behaviour (RAW buffer, guiding rules, settle, centring as for any session). The Live JPEG capture and
     the Frame loop's single FITS save go away; there is no SHOTS folder or shot code path.
   - Old cards (superseded 2026-12-07: no migration; a card with anything under `/OAFE` the Link does not make gets
     Format or Use anyway on the phone, nothing is written until the choice; the list below is history):
     - `SESSIONS/<old id>/` → `RAWS/<base>/`, its files renamed to the base form; its `stack.jpg` → `STACKED/<base>.jpg`.
     - `SHOTS/*.jpg` → `STACKED/<target|NT>_<exp>_x<gain>_n1_<ts>.jpg`, exposure and gain from `shots.txt` where it
       has them, else `NA`. `SHOTS/*.fits` → `RAWS/<base>/<base>.fits`.
     - `DARKRUNS/<id>` → `DARKS/RUNS/DARK_..._<ts>` (goal 4).
     - Emptied old folders are removed with rmdir only; a clash gets the `-2` suffix rule.

## Decisions (user, 2026-12-07)

| Topic | Choice |
|---|---|
| Card layout | `NIGHTS/<night>/STACKED/<base>.jpg` + `RAWS/<base>/`, base `<target>_<exp>_x<gain>_n<count>_<ts>` |
| Time in names | full UTC `yyyymmddhhmmss`; no clock: `NODATE` night, `S<nnnn>` for the time |
| Frames | `<base>_001.fits` (3 digits) |
| Single shots | 1-frame sessions (`n1`), full session behaviour; Live JPEG capture and Frame loop save removed |
| Old SHOTS | renamed into STACKED, exposure/gain from `shots.txt` or `NA` |
| Dark run folder | `OAFE/DARKS/RUNS/DARK_<exp>_x<gain>_n<count>_<ts>` (frames inside unchanged) |
| File sends | 4 KB send slices from larger card reads, read overlapped with send; then try a custom lwIP config |
| Bench network | `bench-wifi` (mobile hotspot): the Link and the PC both join it; the access point counts as the same radio |
| Auto in the name | `auto<exp>`, e.g. `auto50s` |
| Local noon from | the site's longitude (solar noon, no daylight-saving jumps), fallback noon UTC |
| Switch time | 2 h before local solar noon (10:00 solar), one constant `kNightSwitchBeforeNoonH` in BridgeConfig |
| Cancel scope | every safe job; flash writes show progress only |
| Time in names | UTC stays |
| No target | `NT` |

## Design notes

### Files (goal 1)

Measure before changing anything. Instrument `net/Files` with timings per job:
- time spent in `fread` (through `sd::job`)
- time spent in `httpd_resp_send_chunk`
- chunk size and number of chunks
- time waiting for the worker

Run three tests, so the camera's share shows on its own:
- camera on
- camera off (`cam off`)
- a session running

Also measure the raw TCP speed (an endpoint that sends N MB from RAM with no card read). That gives the ceiling the
radio allows, on the Link's own access point and on home WiFi.

Likely costs, in order:
- small SD reads (the SD task's buffer size, SDMMC 1-bit vs 4-bit, clock)
- small send chunks
- lwIP's send buffer and window (the prebuilt Arduino core fixes `TCP_SND_BUF`/`TCP_WND`; check what
  `sdkconfig` gives)
- PSRAM copies
- the camera's DMA load on core 0

Fix what the numbers show. Never trade away STOP latency: a long send must not hold the httpd task, and that rule stays.

### Names (goal 2)

- The session id is built in `core/Session` (`sessionFolderName`, or the function that builds it).
- Auto mode knows its exposure only after `sessionAutoLock`. The folder is created later (the folder is created at
  the first frame after metering today; check this, and if it is created earlier, rename it once locked).
- Parsers: `core/Files` (date/exp/gain/count from a name), the `core/Nights` sort keys, `app/images.js` and `ses.js`.
  They must accept the old names (no target part; `50s` for Auto) and the new ones (`NT`; `auto50s`).
- Dark runs keep `DARK` as their target.
- `NT` is a reserved target id. A user target named `NT` is refused or kept as typed: decide in the plan and write the
  rule in `targetOk`.

### Local noon (goal 3)

- The Drive keeps the site longitude. The Link reads it with `:Gg#` (Meade format: sign and degrees, *west* positive
  in the classic protocol). Check what OAT returns and how `app/setup.js` writes `:Sg`.
- Cache the value in the Link. Read it at boot, and again after any client `:Sg` the arbiter sees (`ClockSync`
  already reads `:GG`).
- `nightOf(utc, lonEastDeg, known)`: the date of `utc + lonEast/15 h - (12 h - kNightSwitchBeforeNoonH)`. With no
  longitude: noon UTC as today (`utc - 12 h`); keep that fallback unshifted.
- The session's night is decided once, at its start. A later site change never moves a folder.
- The sort key "seconds since noon" (Nights.hpp) becomes "seconds since that night's local noon". The key only orders
  folders inside one night, so keep it monotonic.
- `startUtcOf(head, night)` ("before noon: the next day") needs the night's noon in UTC. Store the longitude used, or
  the UTC noon, in session.txt (`night_noon_utc=`), so a reader never has to guess. Files without that line use noon
  UTC.

### Dark runs (goal 4)

- New paths come from `core/Darks`, `core/Session` (the dark-session folder) and `hw/Darks`.
- `core/SdCheck` migration:
  - For each `NIGHTS/<night>/DARKRUNS/<id>`, rename it to `DARKS/RUNS/<date>_<id-without-head?>`. The date and time
    come from the night and head via the existing UTC-start helper.
  - A name clash gets the `-2` suffix rule.
  - An empty `DARKRUNS` folder left behind is removed only if empty (rmdir, never a recursive delete).
- Images page:
  - Dark runs show in their own "Dark runs" group (newest first), not under each night.
  - Deleting a run's RAW keeps the master. This is the BACKLOG item "offer deleting a pair's RAW once its master
    exists", and it fits here; optional for this round.
- `GET /api/images` and `/api/files` (`core/Files`) list the new tree. The old `DARKRUNS` paths disappear after
  migration.

### Activity banner (goal 5)

- One source of truth on the Link: a `jobs` list in the existing push (`net/push`) and in a `GET /api/jobs`
  fallback. Each entry carries:
  - `kind` (`session`, `restack`, `darks`, `linkupd`, `driveupd`, `catalog`)
  - `label` and `progress` (0..1 or -1 when unknown)
  - `cancel`: true while safe
  - `id`
- Phone downloads are page-side only: the page adds its own entries for the downloads it streams with `fetch`.
  - A plain `<a download>` cannot be tracked or cancelled: switch the Images page's "Download" to a streamed fetch
    with a `Blob`, but only below a size cap (say 50 MB).
  - Larger files keep the plain link and show no banner entry.
- Cancel paths:
  - session and dark run: the existing stop POSTs.
  - re-stack: new stop.
  - catalog build: new cancel; it resumes per source file anyway.
  - Link or Drive update: cancel in its download and verify phases only. `net/Update` and `hw/RobinUpdate` gain an
    abort flag, checked between reads.
- Confirm modal:
  - one shared component in `app/ui.js`, reused by every cancel
  - says what is lost (frames taken so far are kept, the stack is not made; the download restarts from zero; and so on)
  - text in every `app/lang/*.js`
- The banner shares the docked area with STOP: it never pushes STOP off screen. It stacks as a compact row of chips
  that expand on tap. Check this on a 375 px wide screen.
- Wiki pages: re-render the phone shots (`tools/wiki_shots/run.sh`).

## Out of scope (next round, in BACKLOG)

Network selector on the LCD and USB console; help tooltips in Settings; the camera audit gaps; the Southern Hemisphere
alignment; USB drive mode (below); HTTPS/PWA (below).
