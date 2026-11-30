# CLAUDE.md (bridge/)

ESP32-S3 CAM bridge: phone hotspot or own access point, plain HTTP app + WebSocket `/ws` + TCP :4030, one arbiter
in front of the Robin's USART2. Design: `docs/architecture.md` §6, `plans/bridge-webui/design.md` §5-§6 (rulings
in `plans/bridge-webui/progress.md`). Root `CLAUDE.md` rules apply; MIT repo, no GPL code.

## Layout

- `src/core/` pure C++17, no Arduino includes, host-tested: framer, `ReplyShape`, `Arbiter`, `XnPoller`,
  `WifiPolicy` (+ `JoinCycle`: scan and join rounds, auto-join beside the access point), `SavedNets` (saved hotspots), `OriginCheck`, `UpgradeGate`,
  `JsonLite`, `SdApi`, `Fits`, `Session` (session body, ids, OV5640 timing), `Stack` (alignment, accumulation, preview), `FocusStepper` (half-step ramp), `FocusApi` (local `:F...` answers, `/api/focus` bodies), `Autofocus` (star HFD, sweep plan, V-curve
  fit, `/api/focus/auto` bodies). New logic goes here first, with a test.
- `src/net/` ESP32 glue: `Wifi` (STA/AP/mDNS, saved hotspots in NVS), `Http` (esp_http_server, `/api/*`, the page from flash), `Ws`, `Tcp4030`,
  `Update` (`/api/update`), `NetView` (state shared with the httpd task).
- `src/hw/` `RobinUart`, `Sd` (microSD task: probe, mount, format, capture files, jobs for sessions; `GET /api/sd`,
  `POST /api/sd/format`), `Session` (imaging sessions: RAW exposures in the camera task, FITS to the card, the stack
  task; `/api/cam/session`, `/api/cam/stack`, `/api/cam/file`),
  `Cam` (camera task: esp32-camera init, settings, MJPEG live view server on :81, captures; `/api/cam`), `Focus`
  (focus motor: esp_timer steps, NVS position task, `GET/POST /api/focus`), `Autofocus` (its own task: sweep, frames from
  `cam::grabJpeg`, ROM JPEG decode of the centre crop, `GET/POST /api/focus/auto`). `src/main.cpp` wires it all in the
  loop task.
- `src/selftest/` the on-device self-test, built only with `-DOAE_SELFTEST` (Commands); never part of a release.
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
- **Self-test** (`src/selftest/`, compiled only with `-DOAE_SELFTEST`; empty otherwise): from `bridge/`,
  `PLATFORMIO_BUILD_FLAGS=-DOAE_SELFTEST pio run -e esp32s3cam -t upload --upload-port COMx`. About 8 s after boot its
  task drives the running bridge over loopback (every HTTP route, POST refusals, `/ws` handshakes and keepalive, live
  view :81, captures, SD file I/O and a **format of the card**, focus over HTTP/LX200, the arbiter with no Robin,
  autofocus, its STOPs) and prints `ST PASS|FAIL <name> <detail>`; `ST HEALTH` (internal heap, PSRAM, stack marks) every
  5 s, then `ST SUMMARY` every 5 s and the whole table every 30 s, `ST DONE` after a 2-minute leak watch (~6 min in all).
  `prev=[...]` on the START/SUMMARY lines is the previous run's breadcrumb (RTC memory, survives an esptool reset):
  last result, last health print vs a 1 s timer tick (print far behind tick = only the USB log stalled), longest print.
  Needs the access point up (Own WiFi On, the default) and no Robin (`:GVP#` must time out). It moves the focus motor
  and leaves its counter where it found it. `-DOAE_SESSIONTEST` (`src/selftest/SessionRun.cpp`, add
  `-DOAE_SESSIONTEST_QUICK` for one short run) waits for a `go` line on the serial port (a reboot never reformats),
  then formats the card, checks the session interlocks, a stop, 8 s and 20 s sessions, a capture and the restored
  camera settings, formats again, runs a fixed list of imaging sessions, dumps each stack preview as `SR JPG` hex lines
  and leaves the sessions on the card (`SR DONE`). `-DOAE_CARDDUMP` (`src/selftest/CardDump.cpp`) copies the card's
  `/OAE` and `/DCIM` to the PC read-only: `ls`, then `get <path>` (raw bytes framed by `BEGIN <size>` and
  `END <crc32>`, about 0.75 MB/s). Flash the normal build afterwards. Read it with pyserial (serial-read trap below), e.g. log every line until
  `ST DONE`. Flash the normal build (no flag) afterwards.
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
- **Sockets.** lwIP has 16 (`CONFIG_LWIP_MAX_SOCKETS`, fixed in the prebuilt core): httpd `kHttpMaxSockets` + 3,
  :4030 listener + clients + one refused, live view listener + viewer + one refused. A new server or client slot must
  take its sockets from one of these.
- **Photos at the sensor's best.** Every photo the bridge keeps (session frames, captures, test frames left on the
  card) uses the sensor's largest frame and the most bits the board carries, by default in the code, never a setting:
  the frame size and quality in `/api/cam` are the live view's only. OV5640 here: the driver's 2560x1920 (2556 stored
  in RAW, 3 invalid columns), 8-bit RAW (the DVP wires D9..D2; a packed RAW10 mode was not tested), JPEG captures from
  quality 4 and coarser only on overflow. A limit that keeps a photo below the sensor's 2592x1944 / 10 bits is reported, never silent
  (`docs/architecture.md` "Photo rule").
- **Imaging sessions own the camera and the card while they run.** `hw/Session` runs the exposures inside the camera
  task (deinit, RAW re-init, back to the live view setup), writes through `sd::job` (the SD task runs it) and stacks in
  its own task; captures, autofocus, camera settings, live view, format and updates are refused or wait
  (`session::busy()`); a new stop path for imaging goes through `POST /api/cam/session {"stop":true}`. The 4.9 MB RAW
  frame buffer needs one free PSRAM block: keep long-lived PSRAM allocations small.
- **Camera task owns the sensor.** Only `hw/Cam`'s task calls `esp_camera_*` and `sensor_t` functions; handlers
  leave requests for it. Captures go to the card through the SD task (`sd::reserveCapture` / `submitCapture`);
  autofocus gets its frames only through `cam::grabJpeg` (a PSRAM copy the camera task hands over).
- **WebSocket control frames are ours.** `/ws` is registered with `handle_ws_control_frames`: the server no longer answers
  PING/CLOSE, `net/Ws` does, and any frame (pong included) stamps the slot. The loop pings every `kWsPingMs` and kicks
  a client silent for `kWsPongTimeoutMs` (arbiter disconnect once, then shutdown frees the slot).
- **`:XN` is the bridge's.** Clients are refused `:XN…`; the bridge sends its own polls only between client commands.
- **Focus is the bridge's.** With `kFocusOnBridge` the arbiter's `LocalResponder` answers every `:F...` and `:MXf`
  (effect at submit, reply in the client's order) and `:Q#` stops the focus; they never reach the Robin. The motor
  state is shared by the esp_timer, loop, httpd and autofocus tasks under one mutex (`hw/Focus`); NVS writes only in
  its task.
- **Every focus STOP ends autofocus.** The LX200 halts (`:Q#`, `:FQ#`) reach it through `main.cpp`'s `LxFocus` (the
  motor as the local responder sees it: its `stop()` also calls `autofocus::stop()`; the arbiter has one responder
  slot), the LCD's `:XNF` S order and `POST /api/focus {"stop":true}` call `autofocus::stop()`; a new stop path must too. The autofocus task moves the motor only through its `command()`
  (under its mutex, refused after a stop) and blocks only in its own task (`focus::waitStopped`, `cam::grabJpeg`).
- **A client's runs end with it.** The arbiter stops a client's jog (`:Qx#` for each direction whose `:Mx#` it sent
  last), the axis of its `:XSX`/`:XSY` manual slew (`:Qe#` RA, `:Qn#` DEC; forgotten once a jog, `:hF#`, `:hP#` or
  `:MXr`/`:MXd` ended it in the firmware) and its `:F+#`/`:F-#` focus run when it disconnects, is kicked or overflows; all go through `Arbiter::drop`.
  A new way to start a continuous run must be tracked there too.
- Credentials and keys never go in the repo.
