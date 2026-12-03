# Round v0.19 — design

v0.18.0 is tagged stable, so the BACKLOG items marked "v0.18" land in v0.19.0. The decisions in the BACKLOG items are the
user's and are taken as the spec; this file only sorts the backlog, orders the work and lists the open points.

## 1. What this round can and cannot close

**Code this round (closed when shipped):**

| Id | Item (BACKLOG title) | Size | Parts |
|---|---|---|---|
| F1 | Adjust step move leaves the mount tracking | patch | Drive `Mount.cpp`, host test, LCD check |
| F2 | Drive update cannot download from GitHub on some networks: log host + step in `fetchUrl`, retry once on a network error | patch (stays open until field-verified) | Link `update` |
| F3 | Dismiss the default WiFi password warning (Ignore, stored on the Link) | patch | Link NVS + page |
| S1 | One update for both parts, Drive first ("Update all") | feature | Link update/RobinFw, console, page |
| S2 | Remove the MPU-6050, add Set home from solve | feature | Drive, LCD, Link (`:XL`, ReplyShape), page, docs, wiki |
| S3 | One STOP bar with the mount state + the empty grey band | feature | page |
| S4 | Four-axis tracking: Correct AZ, automatic polar loop, polar correction from guide drift | feature | Link `Solve`, `Guide`, page |
| S5 | Align tab (Menu -> Align), Camera page simplified, UI audit "?" lines | feature | page, lang x5, wiki, shots |
| S6 | Create dark frames with preset pairs (drops `sesDark`) | feature | Link session runner, page |
| S7 | Own select sheet instead of native `<select>` pickers (night colours on iOS) | feature | page |
| S8 | Optics presets of eyepiece + Barlow only: reproduce on the mock, fix if it reproduces | patch / ask | page, `core/Optics` |

**Needs hardware, a sky or the user (stays in BACKLOG, never marked done):** every "bench test" item, memory bench,
phone connections bench, Files page bench, camera calibration, camera module fit test, OAFE loader bench, the TLS
verification bug, the DEC/ALT buzz bug, enabling GitHub Pages, the iOS large-text audit render. Each feature shipped
here adds its own bench item.

**Later / Debate / small follow-ups:** out of this round unless the user pulls them in (Round 9 (4), Round 10 (2)(3),
Link update follow-ups, Easy start follow-ups, planes, pointing model, etc.).

**Closed as a side effect of S2:** robin-level bench, the DEC sensor steps of robin-config (#9), the MPU-6050 parts of
the Round 10 setup bench, the MPU-6050 -> SCL3300 upgrade note in Later.

## 2. Order and dependencies

- F2 before S1 (S1's download step uses `fetchUrl`).
- S2 before S5 (Home card, Easy start's level offer and the Settings Level card change).
- S3 before S5 (one STOP empties the Menu tab that Align replaces).
- S4's Link side before S5's Polar card; its page parts land in S5 or after.
- S6 and S7 after S5 (the Camera layout and the selects move).
- Page slices touch `app/index.html`, all five `app/lang/*.js` and the wiki: they run one after another.
- Parallel only where files are disjoint: the Drive track (F1, then S2's Drive part) and the Link update track (F2, S1)
  run beside the page track.

Waves:

1. In parallel: F1 (Drive), F2 (Link update), F3 (Link NVS + small page change).
2. In parallel: S1 (Link update + page Update card), S2 (Drive + Link + page; the largest), S4 Link part (Solve/Guide,
   host tests).
3. S3 (page).
4. S5 (page, with S4's page parts).
5. S6, then S7, then S8.
6. Final whole-branch review, docs pass, gate, release.

## 3. Binding constraints (go into every brief that touches the area)

- Settings rows: retired rows keep their ids (reserved, never reused); a board updated from v0.17/v0.18 keeps every other
  setting; the store layout stays readable.
- Drive <-> Link parity in the same change: `:XL` removal, `ReplyShape` rows, `:XCN#` count, `:XU` fields.
- Loader header layout and the 16 KB loader limit are fixed.
- Wiki pages, LCD renders (`tools/lcd_render/render.sh`) and phone shots (`tools/wiki_shots/run.sh`) go in the same
  change as the UI they describe; every new page string goes into all five `app/lang/*.js`.
- The automatic polar loop stops when the error grows (not only after N rounds) and on any STOP; the `:MAZ` sign is
  not bench-verified.
- Guide-drift polar correction: moves only between frames, capped per nudge and per night, any STOP ends it; host-tested
  only, flagged unverified.
- STOP: a moving mount stops with one tap from every page, also with a stale state or a lost link; never a start action
  from a stale state; the bar follows the mount's mechanical state only.
- Gate per slice: `bash tools/gate.sh`.

## 4. Open points (defaults used unless the user says otherwise)

- Dark preset defaults: 10/20/30/50 s at x1/x4/x8 (12 pairs), 10 frames each.
- Polar loop target: under 3 arcmin on both axes, at most 5 rounds, stop if the error grows twice in a row.
- Drift nudge cap: 2 arcmin per nudge, 20 arcmin per night.
- Release shape: one beta at the end (user, 2026-12-03). Defaults above confirmed.
