# Night tools: plan

Spec: [design.md](design.md). Ledger: `plans/archive/night-tools/progress.md`. Subagent-driven, per `feature-workflow` and
`orchestration`:
- Implementers: Sonnet/high, or Opus/high where marked (design-heavy).
- Per-task reviews: Sonnet/high.
- Final review: Opus/high.

Branch `feature/night-tools` (cut from `feature/link-perf`). Gate: `bash tools/gate.sh` before every commit. Bench
network: the bench 4G modem (the Link and the PC both join it; the Link's access point counts as the same radio path).

Order: task 1 first. Tasks 2-6 run one after another (they share `core/Session`, `core/Nights`, `core/SdCheck`,
`core/Files`). Task 7 (banner) after task 6.

## 1. File sends (main loop on the bench)

1. Done (`7e023c9`): `-DOAFE_FILES_PROF` instrumentation, `/api/prof/blast`, knobs, console `wifi txpower`, chip
   temperature. Findings in progress.md: send-bound; sends larger than `TCP_SND_BUF` (5744) stall; 4 KB sends run
   smooth; the card read is 33-45 % of a download, serial with the send; TX power, nodelay, camera, internal RAM and
   temperature (flat 59-62 C) change nothing.
2. 1b (Opus): send in 4 KB slices from larger card reads, and read the next block while sending (double buffer).
   Knob `slice=KB`. STOP and WebSocket unchanged.
3. 1c (Opus, spike first): a custom lwIP config (`TCP_SND_BUF`, `TCP_WND`, window scaling) for the Link.
   - First check that the pinned platform (`espressif32@8.0.0`, with the bootloader patch script) can take a custom
     sdkconfig at all, and what it costs (build setup, CI `tools/build_release.sh`, RAM).
   - A separate bench env first, never the release env until the numbers justify it; then ask the user.
   - Result: jpg 392 KB/s, ceiling ~800 KB/s; the user adopted it (2026-12-07).
4. 1d (Opus): the lwIP build becomes the release env `esp32s3cam` (same asset names), components pinned, 16 KB
   slices, release path checked; the main loop bench-boots its bootloader over USB.
5. Acceptance: the 875 KB JPEG at least 3x faster than the 89 KB/s baseline (bench 4G modem); STOP latency and the
   WebSocket unchanged (`wsburst`, a STOP during a download).

## 2. Base names (Sonnet)

1. `core/Session` builds `<base>` = `<target>_<exp>_x<gain>_n<count>_<yyyymmddhhmmss>`:
   - `auto<exp>` for Auto sessions (after the lock; if the folder is made before the lock, rename it at the lock).
   - `NT` for an empty target; `targetOk` refuses `NT` as a user target (text in every `app/lang/*.js`).
   - No clock: `S<nnnn>` in place of the timestamp.
   - Frames `<base>_001.fits` (3 digits); stack `<base>.fits`; session text `<base>.txt`.
2. `core/Files` and `core/Nights` parse both the old names (`HHMMSS_TARGET_exp_xg_nN`, `S0005_...`, `0001.fits`,
   `stack.jpg`, `session.txt`) and the new ones. Native tests for every form.
3. `app/images.js`, `ses.js`: "Auto 50 s" for `auto50s`, "no target" for `NT`.
4. Docs: wiki Images/Camera pages, `firmware/link/CLAUDE.md` SD layout lines, CHANGELOG.

## 3. Nights switch at 10:00 local solar time (Opus)

1. The Link learns the site longitude: read `:Gg#` at boot (after the Drive's first `:XNM`) and after a client `:Sg`.
   - Parse it into degrees east.
   - Check the sign convention against OAT's `:Gg` and `app/setup.js` `:Sg`.
   - Native tests for the parser.
2. `core/Nights`:
   - `nightOf(utc, lon, known)`.
   - The sort key relative to local noon.
   - `startUtcOf` takes the night's UTC noon.
   - The switch is 10:00 local solar time (`kNightSwitchBeforeNoonH` = 2, design.md goal 3). The night folder's date
     is the local date of the evening; every name inside stays UTC.
   - Tests at the edges: the switch minute at lon 0, +135 (Japan) and -105 (UTC-7), lon ±180, no site.
3. Every caller that names a night uses it: sessions (single shots are sessions from task 5).
4. The session text (`<base>.txt` from task 2): `night_noon_utc=` (and `site_lon=`, which BACKLOG's session.txt item also wants).
5. The page's nights list: night labels unchanged (the date). Inside a night, the order follows the new key.
6. Docs: the CLAUDE.md Decision line (2026-12-06 SD layout: "night noon to noon UTC" becomes local solar noon), wiki,
   CHANGELOG.

## 4. Card layout STACKED / RAWS; old cards: Format or Use anyway (Opus)

Changed 2026-12-07 (user): no migration. Items 2 below is replaced by: remove every rename at mount (`core/SdCheck`
old-card moves, the 2026-12-06 moves, `/OAE` to `/OAFE`); a card with anything under `/OAFE` the Link does not make
gets a phone offer, Format (the existing format path) or Use anyway (a marker file on the card; old files untouched,
unlisted); until the choice, the Link writes nothing to the card (sessions refuse with a clear message). Files outside
`/OAFE` are ignored. Tests for the detection and the marker. Task 6 drops its migration step too.

1. Writers (`hw/Session`, re-stack): frames, stack and text into `NIGHTS/<night>/RAWS/<base>/`, the stacked JPEG into
   `NIGHTS/<night>/STACKED/<base>.jpg`.
2. `core/SdCheck` at mount, renames only, safe when cut half-way (rerun finishes it), clash suffix `-2`, emptied old
   folders removed with rmdir only:
   - `SESSIONS/<old id>/` → `RAWS/<base>/` (files to the base form), its `stack.jpg` → `STACKED/<base>.jpg`; the old
     id's `HHMMSS` plus the night (and `night_noon_utc` when present) give the full timestamp.
   - `SHOTS/*.jpg` → `STACKED/<target|NT>_<exp>_x<gain>_n1_<ts>.jpg` (exposure/gain from `shots.txt`, else `NA`);
     `SHOTS/*.fits` → `RAWS/<base>/<base>.fits`.
   - Tests in `test_core` with a fake tree: a fresh old card, a mixed card, a half-migrated card (power cut mid-way).
3. Readers follow the new tree: `core/Files`, `core/Nights`, `/api/images`, `/api/files`, `app/images.js`, `ses.js`,
   re-stack, the darks lookup, self-test cleanup.
4. Docs: the CLAUDE.md 2026-12-06 SD layout decision (new line), `firmware/link/CLAUDE.md`, wiki Images page,
   CHANGELOG.

## 5. Single shots are 1-frame sessions (Opus)

1. The capture buttons (camera page, Frame loop save, any LCD/console path) start a light session with count 1 and
   full session behaviour (RAW buffer, guiding rules, settle, centring): names `..._n1_<ts>`.
2. Remove the Live JPEG capture (`POST /api/cam/capture`), the Frame loop's single FITS save, `SdApi` shot paths,
   `shots.txt`, and their page code and text keys (every `app/lang/*.js`).
3. Tests: the session with count 1 (native); the removed endpoints answer 404 or are gone from the route table.
4. Docs: wiki Camera page and shots (`tools/wiki_shots/run.sh`), CHANGELOG.

## 6. Dark runs under `OAFE/DARKS/RUNS` (Sonnet) — deferred to BACKLOG 2026-12-08 (user: the camera round first)

1. Folder `DARK_<exp>_x<gain>_n<count>_<yyyymmddhhmmss>` (no clock: `..._S<nnnn>`), built in `core/Darks` /
   `core/Session`; the frames inside keep their names; tests.
2. `hw/Darks`/`hw/Session` write there; the masters are unchanged.
3. `core/SdCheck`: `NIGHTS/*/DARKRUNS/*` → `DARKS/RUNS/` (renames only, clash suffix, rmdir of emptied folders);
   tests including both trees and a half-migrated card.
4. `core/Files`, `net/Files`: list `DARKS/RUNS` for `/api/images` and `/api/files`.
5. `app/images.js`: a "Dark runs" group; delete keeps the masters.
6. Self-test cleanup (`target=NIGHTTEST`) follows the new path.
7. Docs: CLAUDE.md decision, `firmware/link/CLAUDE.md`, wiki Images and Dark frames pages, CHANGELOG.

## 7. Activity banner with confirmed cancel (Opus) — deferred to BACKLOG 2026-12-08 (user: the camera round first)

1. Link: the `jobs` list in the push and `GET /api/jobs`. Sources:
   - `session::` (light, dark, re-stack)
   - `update::` and `robinfw::` (phase, percent, cancellable)
   - `catalog::`

   Native test for the JSON shape (`core/`).
2. Cancel endpoints:
   - re-stack stop
   - catalog build cancel
   - Link update abort before the OTA write starts
   - Drive update abort before the loader session starts

   Each one refuses `409 notnow` once unsafe. Tests for the state rules.
3. `app/ui.js`: a confirm modal component (focus trap, Esc, buttons "Stop" and "Keep going"), plus a banner component
   docked above STOP (chips, tap to expand).
4. Images page downloads:
   - Under 50 MB: a streamed fetch to a Blob with progress, shown in the banner and cancellable through an
     AbortController.
   - Above the cap: the plain link as today.
5. Text keys in `app/lang/en.js` and every other language (`tools/check_app_text.py`).
6. Check on 375 px and on desktop in the built-in browser against the bench Link. Re-render the wiki shots, CHANGELOG.

## Releases (user, 2026-12-07)

Beta releases with the patch number bumped per release, never `-beta.N` counting up on one patch: the first
`v0.21.1-beta.1`, then `v0.21.2-beta.1` after the next task, and so on (a plain `vX.Y.Z` would be a stable release
offered to every Stable-channel Link). Each goes out only when the user says when: merge to `dev`, set
`OAFE_BRIDGE_VERSION`, tag on `dev`, push (docs/releasing.md); the user signs and publishes.

## 8. Finish

2026-12-08: the round ends after task 5 (plus the gain dropdown, a camera-bench finding); the bench items for
tasks 6 and 7 below go with them.

Gate, final Opus review, flash, bench on the bench 4G modem:
- the 875 KB JPEG speed and a STOP during a download (`wsburst`)
- a session with no target (`NT`), an Auto session (`auto..`), a single shot (`n1`)
- a dark run (new path)
- an old card migrated (SESSIONS, SHOTS, DARKRUNS)
- the banner cancel of each kind

Then the docs pass, and squash per `feature-workflow` when the user says release.
