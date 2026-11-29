# Bridge round 2: page in the firmware, several WiFi networks, WS ping, SD format, night page

Items from `BACKLOG.md` "Next", bridge and phone page only. Skipped this round: Robin firmware items (motor currents,
driver counts, bench tests) and bridge-update items (GitHub-only updates, signing, GoTo update gate). No Robin change,
so the Robin ↔ bridge parity rule has nothing to carry.

## Global constraints (every task)

- MIT repo, no GPL/LGPL code. esp_http_server stays the server. Stock Safari/Chrome/Firefox, plain HTTP.
- Arbiter, framers and WiFi glue run only in the Arduino loop task; other tasks hand work over (existing pattern).
- STOP latency: nothing new may block the httpd task or the loop for more than a few ms (SD format runs in its own task).
- Every new state-changing POST passes `requestAllowed` (Host + Origin check) like `/api/wifi`.
- Tunables go to `bridge/include/BridgeConfig.hpp` with a one-line comment each.
- Pure logic goes to `bridge/src/core/` with native tests (`-Werror -Wpedantic -Wshadow`).
- Ponytail ladder: YAGNI → reuse → stdlib → platform → installed dep → minimum code.
- Gate: `bash tools/gate.sh` green before merge.

## T1 Page built into the firmware (Sonnet)

- A PlatformIO pre-script (`bridge/tools/embed_app.py`) gzips every file in `app/` and writes a generated header
  (into the build dir or a git-ignored `bridge/src/generated/`) with a table {path, content type, gzip bytes}.
  Types: .html .js .css .json (`application/manifest+json` for `manifest.json`) .png .svg .ico; anything else fails
  the build loudly. Rebuilds when `app/` changes.
- `Http.cpp` serves `/` → `/index.html` and every table path from flash, `Content-Encoding: gzip`,
  `Cache-Control: no-cache`; unknown path 404. LittleFS page serving goes. The built-in fallback page stays at a fixed
  path (`/update`), firmware uploader only, so a broken page never leaves USB as the only way back.
- LittleFS stays mounted for data only (format on mount failure is fine now: it holds no page).
- `/api/update` accepts only `target=app` (fs → 400). `build_fs.sh` and `.gitignore` `bridge/data/` go; docs
  (README, `bridge/CLAUDE.md`, `docs/architecture.md`, release notes) drop the LittleFS image.
- Partition table unchanged (a change needs a serial flash).

## T2 Several saved WiFi networks (Opus)

- Up to `cfg::kMaxSavedNets = 5` hotspots (SSID + password) in NVS, in user order; the old single entry migrates on
  first boot.
- Join: scan, try the saved networks seen in the scan in the user's order (the list order is the priority; signal
  strength only reports), each with its own timeout; Own WiFi Auto still
  falls back to the access point after `kStaTimeoutMs` without a link; when a link drops, the cycle starts again.
- Scans never run while the mount is not quiet (`mountQuiet`), and while the access point has clients they back off
  to `kScanBackoffMs` (60 s): Own WiFi On is the default, so a missing hotspot must not scan forever under a phone.
- Pure list + selection logic in `core/` with native tests (add/update/remove/reorder/cap, migration, order of tries).
- API (contract for T5):
  - `GET /api/wifi` → `{"nets":["ssid1","ssid2"],"max":5}` (no passwords).
  - `POST /api/wifi`: `{"ssid":"…","pass":"…"}` adds or updates (goes to the end if new; full list → 409
    `{"ok":false,"error":"full"}`), `{"remove":"ssid"}`, `{"up":"ssid"}` (moves it one place up; one SSID per request keeps
    bodies inside `kMaxBody`),
    `{"apPass":"…"}` as today. Replies `{"ok":true}` / `{"ok":false,"error":"…"}`.
  - `/api/info` unchanged (ssid = current link).

## T3 WebSocket ping (Sonnet)

- Ping every WS client every `kWsPingMs` (5000); no pong (or any frame) within `kWsPongTimeoutMs` (12000) → close the
  session so `arbiter.disconnect()` runs and the slot frees. Pongs from browsers are automatic. Check in the pinned
  IDF's `httpd_ws.c` whether pongs reach the handler only with `handle_ws_control_frames = true`, and if so answer
  PING and CLOSE in the handler too.

## T4 SD card info and format (Opus)

- microSD on SDMMC 1-bit: CMD 38, CLK 39, D0 40 (`BridgeConfig.hpp`, Freenove layout, unverified on this board), never
  auto-formatted. Mount, probe and free-space count run in the SD task (they can take seconds on a big card);
  `GET /api/sd` returns cached values. Untested until a card is fitted: say so in the release notes.
- `GET /api/sd` → `{"present":bool,"sizeMB":n,"freeMB":n,"busy":bool,"error":"…"?}`.
- `POST /api/sd/format` body `{"confirm":"format"}` → 202 and the format runs in its own FreeRTOS task (FAT32,
  quick format); 409 while busy or while a capture runs (a `captureActive()` stub returning false for now);
  503 when no card. The page polls `GET /api/sd` until `busy` is false.
- Bridge only: nothing on the Robin.

## T5 Phone page (Sonnet)

- Night theme: near-black background, dim red text and controls, no white areas, low-contrast borders.
- Home-screen icon: `apple-touch-icon` PNG (180×180), `manifest.json` (name, icons, `display: standalone`),
  `apple-mobile-web-app-capable`; a short EN/TR how-to on the page ("Add to Home Screen"); README note.
- Network section: list saved networks (`GET /api/wifi`), add, remove, move up (`up`), AP password as today.
- SD section: size and free space, Format button with a confirm step, progress while busy.
- Update section: firmware `.bin` only; the page/firmware version-mismatch warning goes (they ship together).
- All text EN/TR in `text.js`.

## Order

T1-T5 in parallel, each in its own worktree branch off `feature/bridge-round2` (made with `git branch`; the shared
checkout stays on dev, integration happens in a worktree). Each task exposes its own `registerRoutes(httpd_handle_t)`
so its `Http.cpp` diff is one line; after merging, `/*` is still last and `max_uri_handlers` covers every route, and
the flashed board answers every route before release. `BACKLOG.md` is edited last, on dev, staging only this round's
hunks; merged into the feature branch in the
order T1, T2, T3, T4, T5 (conflicts expected only in `Http.cpp` route lists and `BridgeConfig.hpp`). Then per-task
review, final whole-branch review, gate, flash, release v0.10.0.
