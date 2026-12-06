# Camera page redesign (round v0.21) — plan

Spec: `design.md` (wins over BACKLOG), the mock `mock3/index.html` (layout and flow), `decisions/`. Ledger:
`progress.md`. Execution: subagent-driven (`feature-workflow`), one implementer per slice, a Sonnet reviewer per slice,
an Opus final review. Branch `feature/camera-page` off `dev`, one commit per slice, squashed into `dev` at release.
Gate per slice: `bash tools/gate.sh`. Never flash; no push, tag or release without the user's go.

The five defaults at the top of `design.md` are confirmed (2026-12-06; file and folder names in UTC).

Serial constraints: the Link slices share `core/Session`, `core/Guide`, `hw/Session.cpp` and the API; the page slices
share `app/index.html`, `app/style.css` and the five `app/lang/*.js`. Run them in order; only L-slices and P-slices
that touch disjoint files may overlap, and only in separate worktrees.

## Slices

| # | Slice | Parts | Model | Depends on |
|---|---|---|---|---|
| L1 | SD layout and naming: `/OAFE/NIGHTS/<night>/{SHOTS,SESSIONS,DARKRUNS}`, `/OAFE/DARKS/<exp>s_x<gain>.fits`, UTC names everywhere (times in names are UTC), noon-to-noon UTC night, NODATE fallback, `x`=gain `n`=count, full `session.txt`, `shots.txt`; `core/SdCheck` migration of old folders (renames only); `/api/sessions` and re-stack on the new paths; paged listing API for Images (offset/limit, by night); host tests | Link core/hw/net, tests | opus | – |
| L2 | Session modes and Frame presets on the Link: preset request (exp, gain, shots), Auto with gain (probe, median, ladder, lock; probe kept out of the stack, the guider and the alignment reference), custom; dark advice data in the status; host tests per decision 0001 | Link core/hw, tests | opus | L1 |
| L3 | Guiding on the Link: one calibration per camera position (NVS, migration of today's single calibration to "eyepiece"), the finder flag on an optics preset, preset-switch rescale, automatic guiding state machine (session at the eyepiece, tracking at the finder, pause on moves and resume after settle, STOP until tracking on, paused by Live), `guideStopReason` split stop/pause, state + reason in the guide API, settle time and "Centre after every GoTo" settings; host tests | Link core/hw, tests | opus | L2 |
| L4 | Framing on the Link: Frame loop (short RAW, stretched binned preview through an existing route, no new socket), histogram data, Centre on target (solve, nudge rounds, 1′, run lease and `:XU#` gate like Align), auto-centre after any GoTo when the camera is on an eyepiece (skips: Sun, Moon, planets, typed position, no catalog, no camera; the setting), Keep centred (no session: pulses every frame, solve every 5 min), the smallest nudge (derive from B5 move-by-angle / guide pulse); LCD parity answer recorded; host tests | Link core/hw, tests, docs/lx200-extensions.md if a command is added | opus | L3 |
| P1 | Camera page per mock3: optics dropdown with the finder preset, target line, image overlays, cog view-settings sheets (Live sensor controls; Frame histogram, stretch, exposure, gain), camera-icon Save image with the top alert, Frame / Live / Guide view, compact Framing and Imaging session cards, Advanced form, dark box and advice, Last stack card, Guiding card without Start, no-camera card, finder layout; help texts; mock `tools/wiki_shots/serve.py` covers the new states | page, 5 lang/*.js, serve.py | opus | L4 |
| P2 | Point: Arrived card at the top with auto-centre progress, Camera view button, common names first in the catalog and every target line | page, catalog.js, 5 lang/*.js | sonnet | P1 |
| P3 | Settings › Camera tab: Frame presets (rename, summary, Create dark frames), Guiding rows with per-position Calibrate, guide settings moved from the Camera page, settle time, Centre after every GoTo; Settings › Optics: mark a preset as the finder | page, 5 lang/*.js | sonnet | P2 |
| P4 | Images tab replacing Files: nights paged, groups paged, no thumbnails, master darks one line, Delete with confirm; tab bar of six | page, 5 lang/*.js | sonnet | P3, L1 |
| P5 | Small fixes: help "?" touch ring on checkbox rows (all pages), Align "Focus range" / "Focus step" | page, 5 lang/*.js | sonnet | P4 |
| T1 | Tail (in this round, decision 0003): object catalog from OpenNGC built on the Link (`objects.bin`, sources verified first), `/api/objects?q=`, Point search "from the card", Settings › SD card Build / Upload | Link, page, tools, 5 lang/*.js, THIRD_PARTY_NOTICES if a tool is added | opus | P5 |
| T2 | Tail (in this round, decision 0003): star chart (cone query on `stars.bin`, camera field, mag 11, at most 300; Point confirm card, tap, Point here); `stars.ids` sidecar with Tycho IDs from the Link build and `make_catalog.py` (byte-identical, fixture regenerated); IAU proper names | Link, page, 5 lang/*.js | opus | T1 |
| Z | Final whole-branch review; docs pass: wiki Camera and Imaging, Files → Images, Point, Settings, Field Reference if generated, Onboarding values; `CHANGELOG.md` [Unreleased]; BACKLOG (shipped items out, the Camera item trimmed); root CLAUDE.md `## Decisions` lines (this repo has no docs/DECISIONS.md) (guiding pause/resume and automatic, one calibration per position, DCIM reversal, Frame presets); `docs/bench-test.md` steps (Auto exposure under the sky, auto guiding resume after a GoTo, migration of an old card, frame loop RAM); phone shots re-shot with the new screenshot names (BACKLOG "Screenshot names follow the pages") and every wiki link updated; gate | all | opus | all |

## Faster order (user asked for speed, 2026-12-06)

- **TL** (Link and tool side of T1 + T2) runs now in its own worktree, in parallel with L4; it stays out of L4's files
  and `app/`. Merged into the branch after L4.
- **P2-P5 + the page side of T1/T2** run as one page slice ("P2+", Sonnet) after P1: Point (Arrived card, Camera view,
  common names, search from the card, star chart), Settings (Camera tab, Optics finder, SD card objects and ids),
  Images, small fixes.
- One review per slice; a fix round with only Minor findings gets no re-review; Critical/Important ones do.

## Release

One beta at the end, `v0.21.0-beta.1`, after Z. Version, tag, signing and publishing follow root CLAUDE.md
`## Workflow` and wait for the user's go. `main` is not touched.
