# Round v0.20 — plan

Spec: `design.md` and the BACKLOG items it names. Ledger: `progress.md`. Execution: subagent-driven, one implementer
per slice, a Sonnet reviewer per slice, an Opus final review. One commit per slice on `feature/round-v0.20` (off
`dev`), squashed into `dev` at release. Gate per slice: `bash tools/gate.sh`.

Almost everything is serial: the Drive slices share `Mount.cpp`, `TextId` and the five LCD `lang/*.hpp`; the page
slices share `app/index.html` and the five `app/lang/*.js`. Only A1 (Link only) may run beside A3/A4 (Drive only).

## Slices

| # | Slice | Parts | Model | Depends on |
|---|---|---|---|---|
| A1 | Link diagnostics: console `cam off`/`cam on` (camera task deinit / re-init), `status` and `wifi` print the station and AP IP, channel, RSSI and the WiFi power-save mode; WebSocket kicks and refusals logged with reason and slot and counted in `status`. Bench step: ping with the camera off vs on, and against the PS mode | Link, bench-test.md | sonnet | – |
| A2 | Mount-state push `mnt` with heartbeat and age; page stops its own polls while subscribed; bar 3 s grace (STOP-only); `:XNF` 1 s when idle (+ Drive "focus row open" flag if missing) | Link core/net, page, Drive (flag), mock serve.py, tests | opus | A1 |
| A3 | AZ/ALT software limits: rows `azlim`/`altlim` (default 5°), refused past the limit on the LCD, `:MAZ`/`:MAL`, `:MX z/l`, the polar loop (Link refusal text) | Drive, Link (polar loop reply), wiki Field Reference, bench-test.md | sonnet | – |
| A4 | RA/DEC hold 30 % default (`RA_HOLD_PERCENT`, `DEC_HOLD_PERCENT`, rows' defaults), wiki, bench-test.md Motors rows | Drive, docs | sonnet | A3 |
| B1 | Runtime home and setup locks, Drive side: per-axis home flags (Focus counts only with the Link), per-axis set-home and set-home-all over LX200, site-since-boot flag, locks on `:MS`/`:MT1`/`:CM`/`:XHS`/`:hF`/`:hP` (shapes kept, reason in `:XU#`), `:XU#` appended fields, start track after setup, Sync on target removed | Drive core + meade, Link ReplyShape, docs/lx200-extensions.md, host tests | opus | A4 |
| B2 | LCD: six-row menu (Set home / Go home, Status), `SET HOME` and `SET SITE` bars, setup tags on locked rows, ≡ options cell with the new footers and the OPTIONS stop text, Focus only with the Link, screen saver wakes to Status, Home vs Status names, renders, wiki LCD guide, `test_ui_flows` | Drive UI, 5 lang/*.hpp, renders, wiki | opus | B1 |
| B3 | Boot: Link first, then the clock (Connecting to Link step, SNTP/phone time skips the date step, Own WiFi Auto per open point B) | Drive UI, Link ClockSync, wiki | sonnet | B2 |
| B4 | Driver check results over LX200 (new `:X` read per axis), Link `GET /api/robin/drivers`, phone display, Drivers text (wiki, LCD footer) | Drive, Link, page, wiki | sonnet | B3 |
| B5 | Angle step lists (new `:X` list command, six sizes per axis, LCD Step row follows), move-by-angle with fine microstepping for RA/DEC up to 2′ and the rate argument, AZ/ALT hold run (start/stop, `ReplyShape`, `Arbiter::drop`, guiding stop), Focus mm settings on the Link | Drive, Link, LCD, tests, docs | opus | B4 |
| C1 | Phone Adjust: Step and Hold tabs (axis row, angle sizes, −/+ with axis names, speed bar, Set home for axis / all, Go home, focus rows; symmetric 3x3 pad, centre readout, readout row, focus row), `esPad` removed, help sheets, `adMoving` and Sync on target removed, setup lock texts, "Phone icon" rename | page, 5 lang/*.js, wiki | opus | B5 |
| C2 | Align inside Adjust: bottom Align tab removed, readiness row, optics advice, automatic stages (autofocus, solve at home, RA turn, polar, correct ALT/AZ, true home, back home), Solve and sync here, optional bright-star test, one Camera and focus settings row with Auto exposure/gain/autofocus range and step (Link side), removed cards | page, Link Solve/Autofocus, 5 lang/*.js, wiki | opus | C1 |
| C3 | Turkish "kundak" in `tr.js`, `tr.hpp` and any Turkish wiki text | page, LCD | sonnet | C2 |
| Z | Final whole-branch review, docs pass (BACKLOG, CHANGELOG, DECISIONS lines incl. the Home/Status naming and runtime home, CLAUDE.md decisions), phone shots re-shot, bench-test.md complete, gate | all | opus | all |

Mentioned only, not built: "Finder telescope as a camera optic" (waits for the finder's specs).

## Release

One beta at the end, `v0.20.0-beta.1`, after Z. Tagging, signing and publishing wait for the user's go. `main` is not
touched.
