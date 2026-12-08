# Round 3: Robin firmware items, fw-ui-protocol, camera-live, focus-esp32, webui-core, autofocus

User 2026-11-29: build all of it with subagents, fast; no per-task reviews, one final review and extensive testing at
the end. Bridge update items (GitHub-only updates, signing, GoTo update gate) stay in the backlog.

Umbrella design: `plans/archive/bridge-webui/design.md` §7 (pages), §8 (Pages hop), §9 (fw-ui-protocol), §10 (camera),
§11 (slices); `docs/architecture.md`. Root `CLAUDE.md` rules bind, including the Robin ↔ bridge parity rule.

## Wave 1 (parallel, own worktrees)

- **A `fw-items` (firmware, Sonnet).** BACKLOG "Motor currents and RA steps" exactly as written (values, SPR, comments).
  Driver check: per-coil flagged/valid counts (`A 12/60`) instead of the OR. Clock: LCD DWT delays from
  `SystemCoreClock`; run the PLL from the 8 MHz HSE at 72 MHz with a fallback to the current HSI clock when HSE does not
  start (board must still boot without a crystal); report the measured `SystemCoreClock` path. Native tests + robin_e3.
- **B `fw-ui-protocol` (firmware + bridge ReplyShape, Opus).** Design §9 items 1-4: `:XU#` UI state, `:XC` settings
  table (list/get/set, EN/TR labels, per-axis step lists), GoTo safety on LX200 `:MS` (min altitude + Sun, Meade error
  reply), Polar alt row on the LCD Setup screen. Writes its formats to `docs/lx200-extensions.md` (new; the contract
  for wave 2). Bridge: `ReplyShape` rows for every new command (parity rule).
- **D `camera-live` (bridge, Opus).** esp32-camera from the Arduino core (Apache-2.0), pins from `BridgeConfig.hpp`,
  sensor autodetect (OV2640/OV5640/OV3660), frame buffers in PSRAM. MJPEG stream on its own port
  (`cfg::kCamStreamPort`, e.g. 81, its own small server/task so it never blocks the main httpd), `GET /api/cam`
  (sensor, framesize, quality, exposure, gain, ok), `POST /api/cam` (set framesize/quality/aec/exposure/gain/
  vflip/hmirror), `POST /api/cam/capture` → full-resolution JPEG saved to the SD card (`/sd/DCIM/OAE_nnnn.jpg`,
  202 + file name; 503 no card) and `sd::captureActive()` true while saving. Camera absent → `ok:false`, no crash.
  Longest exposure the driver allows: report it.
- **E `focus-esp32` (bridge + firmware, Opus).** ULN2003 on IN1-4 (`kFocusIn1..4Pin` 1/14/21/47), half-step driver in
  its own timer or task (never in the loop's critical path), position in NVS, coils off when idle. The bridge answers
  the LX200 focus commands itself (OAT's `:F…` set the firmware uses: read `firmware/src/core/meade/` for the exact
  list and reply forms) instead of forwarding them to the Robin; STOP (`:Q#`) also stops focus. Robin side: LCD focus
  moves go into a queue the bridge picks up with a new `:XN` command in its poll; example config switches the Robin's
  own focus off (code stays as a fallback). `GET/POST /api/focus` (position, moving, move to / by, stop, set zero).

## Wave 2 (after wave 1 is merged)

- **C `webui-core` (app + Pages hop, Opus).** Design §7 pages: Status, Main menu, Point (catalog search with a compact
  offline catalog, the project's own `app/astro.js` for Sun/Moon/planets (shipped choice)), Adjust (step lists + hold-to-move
  pad with release-stops), Camera (live view, controls, capture), Focus (in Adjust), Settings (Setup with automatic
  time, location via the Pages hop and typed entry, Network, SD, firmware table rows from `:XC`), Update. STOP pinned on
  every page. `pages/loc.html` (design §8). Night theme kept. EN/TR.
- **F `autofocus` (bridge, Opus).** Bridge task: pick the brightest star in a centre crop of the live frame, measure
  HFD, step the focuser across a range, fit the V-curve (or parabola on the near-minimum points), move to the minimum
  with backlash taken up in one direction. `POST /api/focus/auto` (start, range, step), `GET /api/focus/auto` (state,
  samples, result), stop on `:Q#`/STOP. Pure HFD + curve-fit logic in `core/` with tests (synthetic star images).

## End

Merge, one final whole-branch review (Opus), the full gate, then extensive bench testing on the boards (bridge: every
route, SD write/format, camera stream, focus motor, autofocus; Robin: flash and LCD/LX200 checks with the user), docs
pass, release v0.11.0.
