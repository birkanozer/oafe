# CLAUDE.md (bridge/)

ESP32-S3 CAM bridge: phone hotspot or own access point, plain HTTP app + WebSocket `/ws` + TCP :4030, one arbiter
in front of the Robin's USART2. Design: `docs/architecture.md` §6, `plans/bridge-webui/design.md` §5-§6 (rulings
in `plans/bridge-webui/progress.md`). Root `CLAUDE.md` rules apply; MIT repo, no GPL code.

## Layout

- `src/core/` pure C++17, no Arduino includes, host-tested: framer, `ReplyShape`, `Arbiter`, `XnPoller`,
  `WifiPolicy` (+ `JoinCycle`: scan and join rounds), `SavedNets` (saved hotspots), `OriginCheck`, `UpgradeGate`,
  `JsonLite`, `SdApi`. New logic goes here first, with a test.
- `src/net/` ESP32 glue: `Wifi` (STA/AP/mDNS, saved hotspots in NVS), `Http` (esp_http_server, `/api/*`, the page from flash), `Ws`, `Tcp4030`,
  `Update` (`/api/update`), `NetView` (state shared with the httpd task).
- `src/hw/` `RobinUart`, `Sd` (microSD task: probe, mount, format; `GET /api/sd`, `POST /api/sd/format`). `src/main.cpp` wires it all in the loop task.
- `include/BridgeConfig.hpp` the one place for pins and tunables (compile-time: rebuild and flash). Pure C++, so the
  native tests build it. Pin changes go to `docs/wiring.md` too. Protocol facts (31-char LX200, `:XN` limits) stay
  with their code.
- `test/test_core/` GoogleTest. `tools/` `embed_app.py`, `make_icon.py` (writes `app/icon-180.png`), `patch_xmc_bootloader.py`. `spike/` is the throwaway bench
  sketch, never merged into `src/`.

## Commands

Run from `bridge/` (PlatformIO is `../.venv/Scripts/pio.exe`) unless noted.

- Native tests: put `../.tools/mingw64/bin` on PATH first, then `pio test -e native` (`-Wall -Wextra -Werror`).
- Build: `pio run -e esp32s3cam`. The whole gate is `bash tools/gate.sh` from the repo root.
- Flash: `pio run -e esp32s3cam -t upload` over the board's own native USB port (it shows up as a COM port, no UART
  chip). Unplug the Robin link cable first: it carries 15 V (README safety note).
- The phone page is part of the firmware: `tools/embed_app.py` (a PlatformIO pre-script) gzips every file in `app/`
  into `.pio/build/esp32s3cam/generated/app_assets.hpp` at each build (a file type it does not know fails the build:
  add it to its `TYPES`). `Http.cpp` serves that table from flash; `/update` is a built-in uploader that works even
  when the page is broken. Phones upload only `firmware.bin` (`/api/update?target=app`), no PC needed after the first
  flash. LittleFS stays mounted for data only (formatted on a failed mount: it holds nothing precious).

## Rules and traps

- **Reply-shape rule.** Every command a client may send needs a `ReplyShape` row (`core/ReplyShape.cpp`), so the arbiter
  knows when the Robin's reply ends and whether the command moves anything (a STOP drops motion commands). An unknown
  `:X…` command is `Hash`, any other unknown command is `Unknown` (ends on `#` or 150 ms of silence). A command the app
  sends with no row fails `ReplyShapeTest.EveryAppCommandKnown`: add the row, with the firmware's reply form
  (`firmware/src/core/meade/`).
- **Threading rule.** The arbiter, framers, poller and WiFi glue run only in the Arduino loop task. The httpd task
  (esp_http_server: pages, `/api/*`, WebSocket frames) hands bytes over through queues and one pending-request slot
  (`net/Ws`, `net/Http`); never call the arbiter or `wifi::*` from it. Keep a loop pass under 5 ms (STOP latency).
- **Serial-read trap.** Opening the board's USB serial port with DTR/RTS asserted resets it or drops it into download
  mode. With pyserial set `dtr`/`rts` to False before opening (`s = serial.Serial(); s.port = ...; s.dtr = False;
  s.rts = False; s.open()`).
- **XMC bootloader patch.** This board's 16 MB XMC-type flash (JEDEC 20 70 18) makes the stock IDF bootloader boot-loop
  ("XMC flash startup fail"). `tools/patch_xmc_bootloader.py` patches the built `bootloader.bin` (needs `dio` flash mode)
  and fails the build when its byte pattern is not found exactly once, e.g. after a platform upgrade: update the pattern,
  never skip the patch. `platform` is pinned to `espressif32@8.0.0`.
- **Partitions.** `partitions_8mb.csv` (two 3 MB OTA slots + 1.9 MB LittleFS) on 16 MB flash; it can grow.
- **No GPIO 17/18/43/44.** Camera data and the ROM boot log (it would reach the Robin). See `BridgeConfig.hpp`.
- **WebSocket control frames are ours.** `/ws` is registered with `handle_ws_control_frames`: the server no longer answers
  PING/CLOSE, `net/Ws` does, and any frame (pong included) stamps the slot. The loop pings every `kWsPingMs` and kicks
  a client silent for `kWsPongTimeoutMs` (arbiter disconnect once, then shutdown frees the slot).
- **`:XN` is the bridge's.** Clients are refused `:XN…`; the bridge sends its own polls only between client commands.
- Credentials and keys never go in the repo.
