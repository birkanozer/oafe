# Night tools: plan

Spec: [design.md](design.md). Ledger: `plans/night-tools/progress.md` (create at start). Subagent-driven, per
`feature-workflow`.
- Implementers: Sonnet/high. Tasks 3 and 5 go to Opus/high (design-heavy).
- Per-task reviews: Sonnet/high.
- Final review: Opus/high.

Start: `git switch feature/night-tools` (cut from `feature/link-perf`). Gate: `bash tools/gate.sh`.

Tasks 2, 3 and 4 touch the same `core/Session`/`core/Nights`/`core/SdCheck` files: run them one after another.
Task 1 (profiling) needs the Link on the bench and touches only `net/Files` and a test endpoint: it can run alongside
them. Task 5 (banner) touches `app/` and the job sources; start it after task 4 so their `hw/Session` edits don't
collide.

## 1. File send profiling and fix (main loop on the bench; Sonnet for the code)

1. Add timing counters to the `net/Files` worker, behind a `-DOAFE_FILES_PROF` flag or as a console command
   (`files prof`). For each job record:
   - read time (`fread` inside `sd::job`) and the bytes per read
   - send time (`httpd_resp_send_chunk`) and the bytes per send
   - total time, and bytes/s
2. Add a bench-only `GET /api/prof/blast?mb=N`: N MB from a static PSRAM buffer, the same chunking, no card. This is
   the network ceiling.
3. Bench, on the Link's own access point and on home WiFi, with the camera on, the camera off, and a session running:
   - blast 4 MB
   - a 9.8 MB FITS
   - the 875 KB stack.jpg

   Record the numbers in `progress.md`.
4. Decide from the split:
   - **Read-bound:** bigger SD reads, a double buffer (read the next block while sending), check the SDMMC bus width
     and clock.
   - **Send-bound:** bigger chunks, check `CONFIG_LWIP_TCP_SND_BUF_DEFAULT`/`TCP_WND` in the prebuilt `sdkconfig`
     (cannot change without a custom core: note it), avoid PSRAM-to-internal copies.
   - **Camera-bound:** pause the live view stream during a large download (the user is not looking at it then).
5. Re-bench; keep the counters behind the flag. Acceptance: the 875 KB JPEG at least 3x faster on the Link's access
   point, STOP latency unchanged (`wsburst` and a STOP during a download).

## 2. Session names: `auto<exp>` and `NT` (Sonnet)

1. `core/Session`: build `auto<exp>` for Auto sessions (after lock), and `NT` for an empty target. Native tests for
   both, and for the old forms still parsing.
2. Folder creation timing for Auto: confirm the folder is made after the lock. If it is made earlier, rename it at the
   lock and test that.
3. `core/Files` name parser and `core/Nights` keys accept the old and new forms (tests).
4. `app/images.js`, `ses.js`: show "Auto 50 s" for `auto50s`, and "no target" for `NT`.
5. `targetOk`: refuse `NT` as a user target, with error text in every language (or the rule chosen in the review).
6. Docs: the wiki Images/Camera pages, `firmware/link/CLAUDE.md` SD layout lines, CHANGELOG.

## 3. Nights switch 2 h before local solar noon (Opus)

1. The Link learns the site longitude: read `:Gg#` at boot (after the Drive's first `:XNM`) and after a client `:Sg`.
   - Parse it into degrees east.
   - Check the sign convention against OAT's `:Gg` and `app/setup.js` `:Sg`.
   - Native tests for the parser.
2. `core/Nights`:
   - `nightOf(utc, lon, known)`.
   - The sort key relative to local noon.
   - `startUtcOf` takes the night's UTC noon.
   - The switch is 10:00 local solar time (`kNightSwitchBeforeNoonH` = 2, design.md goal 3).
   - Tests at the edges: the switch minute at lon 0, +135 (Japan) and -105 (UTC-7), lon ±180, no site.
3. Every caller that names a night uses it. Callers: sessions, shots, dark runs (their date part) and `SdCheck`
   migration.
4. session.txt: `night_noon_utc=` (and `site_lon=`, which BACKLOG's session.txt item also wants).
5. The page's nights list: night labels unchanged (the date). Inside a night, the order follows the new key.
6. Docs: the CLAUDE.md Decision line (2026-12-06 SD layout: "night noon to noon UTC" becomes local solar noon), wiki,
   CHANGELOG.

## 4. Dark runs under `OAFE/DARKS/RUNS` (Sonnet)

1. New folder name from the dark session start: `<YYYY-MM-DD>_<HHMMSS>_<exp>_x<gain>_n<count>`, or
   `NODATE_S<nnnn>_...`. Built in `core/Darks` and `core/Session`; tests.
2. `hw/Darks`/`hw/Session` write there; the masters are unchanged.
3. `core/SdCheck` migration at mount:
   - `NIGHTS/*/DARKRUNS/*` is renamed into `DARKS/RUNS/` (renames only; the clash suffix).
   - An emptied `DARKRUNS` folder is removed with rmdir only.
   - Tests in `test_core` with a fake tree. Include a card that holds both trees, and a half-migrated card (a power
     cut mid-way).
4. `core/Files` and `net/Files`: list `DARKS/RUNS` for `/api/images` and `/api/files`.
5. `app/images.js`: a "Dark runs" group; delete keeps the masters. Optional: "Delete RAW" on a run whose master
   exists.
6. Self-test (`selftest/`): the bench cleanup that matches dark runs (`target=NIGHTTEST`) follows the new path.
7. Docs: the CLAUDE.md Decision (2026-12-06 SD layout), `firmware/link/CLAUDE.md`, the wiki Images and Dark frames
   pages, CHANGELOG.

## 5. Activity banner with confirmed cancel (Opus)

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

## 6. Finish

Gate, final Opus review, flash, bench:
- a session with no target (`NT`)
- an Auto session (`auto..`)
- a dark run (new path)
- an old card's `DARKRUNS` migrated
- the banner cancel of each kind

Then the docs pass, and squash per `feature-workflow` when the user says release.
