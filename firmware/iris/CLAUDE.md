# CLAUDE.md (firmware/iris/)

OAC Iris (ESP32-S3 CAM): phone hotspot or own access point, HTTPS app + WebSocket `/ws` + TCP :4030, one arbiter
in front of the Robin E3's USART2. Root `CLAUDE.md` rules apply. This file holds only what you need before touching the
code. On demand:

- `docs/iris-code-map.md`: what each module does, one line each, and the background of every trap below under the same
  heading unless the trap says otherwise. Read that section before you change the code it is about.
- `docs/architecture.md` §6: the design. Older rulings: `plans/archive/bridge-webui/` (`design.md` §5-§6,
  `progress.md`).

## Layout

- `src/core/` pure C++17, no Arduino includes, host-tested. New logic goes here first, with a test.
- `src/net/` ESP32 glue for the network: WiFi, HTTP, WebSocket, TCP :4030, updates, TLS memory, card files, console.
- `src/hw/` ESP32 glue for the board: camera, sessions, solve, guide, focus, SD card, Motus UART and updates.
- `src/main.cpp` wires it all in the loop task.
- `src/selftest/` on-device tests, compiled only with their build flag; never part of a release.
- `include/IrisConfig.hpp` the one place the code reads pins and tunables from (`cfg::k...`). Pins come from
  `include/boards/<board>.hpp`, user options from `include/Configuration_iris.hpp` (+ git-ignored `_local`). Protocol
  facts (31-char LX200, `:XN` limits) stay with their code.
- `vendor/esp32-camera/` a patched esp32-camera: a component update re-applies `PATCHES.md`.
- `test/test_core/` GoogleTest. `tools/` build scripts, catalog builders, prototypes. `spike/` throwaway, never merged.

## Commands

Run from `firmware/iris/` with `../../.venv/bin/pio` (Windows: `../../.venv/Scripts/pio.exe`, and
`../../.tools/mingw64/bin` on PATH for the native tests).

- Native tests: `pio test -e native`. Whole gate: `bash tools/gate.sh` from the repo root.
- Build: `pio run -e esp32s3cam`. Arduino as an ESP-IDF component, IDF compiled from source. **A clean build takes
  14-22 min, longer than a 10 min command limit: run it in the background.** Any `platformio.ini` or
  `PLATFORMIO_BUILD_FLAGS` change means a clean build; a `sdkconfig.defaults` change ~2 min, nothing to do ~35 s.
- Versions are pinned (`platform_packages`, `idf-pip-constraints.txt`, committed `dependencies.lock`); a CI or release
  build that rewrites `dependencies.lock` fails.
- Flash: `pio run -e esp32s3cam -t upload` over the board's own USB port. Unplug the link cable first: it carries 15 V.
  A local build is unsigned, so USB is its only way in.
- **Self-test**: `PLATFORMIO_BUILD_FLAGS=-DOAC_SELFTEST pio run -e esp32s3cam -t upload --upload-port <port>`, with no
  Motus connected and the access point up; prints `ST PASS|FAIL ...` to `ST DONE` (~6 min). Its card tests, started by
  the line `card`, **format the card** (only one with `SCRATCH.TXT` in its root).
  `-DOAC_SESSIONTEST` **formats the card** after a `go` line: on a card with real sessions add
  `-DOAC_SESSIONTEST_NOFORMAT`. `-DOAC_CARDDUMP` copies the card to the PC read-only. Flash the normal build
  afterwards. Options and output: code map, "Self-test".
- The phone page is built into the firmware from `app/` at each build (`tools/embed_app.py`, `tools/app_bundle.py`); a
  new file type must be added to `TYPES` in `app_bundle.py`. The same tree lands in
  `.pio/build/esp32s3cam/generated/app_dist/`; serve it with the mock API for a browser check:
  `python tools/wiki_shots/serve.py <that dir> 8790 <xcl file>` (from the repo root).

## Rules and traps

### Build and board

- **Bundler rule.** The page is served as one inline script, so in `app/*.js` only these forms work, one per line at
  column 0, double quotes: `import { a, b as c } from "./x.js";`, `import * as X from "./x.js";`,
  `import x from "./x.js";`, `import "./x.js";`, `export const|function|async function|class NAME`,
  `export default <expr>`, and the one dynamic `import("./lang/" + l + ".js")` (also with `+ q`). Anything else fails
  the build (`export let`, `export { }`, two consts in one export, multi-line imports, `import.meta`, top-level await,
  cycles, a `.js` never imported, `</script` or `<!--` in the text). `app/measure.js`, `fits.js`, `imgcore.js` are
  byte copies of `pages/`: change both.
- **Serial-read trap.** Opening the USB serial port with DTR/RTS asserted resets the board or drops it into download
  mode. With pyserial set `dtr` and `rts` to False before `open()`; on Linux also `dsrdtr = True`
  (`tools/oac_console.py` does it).
- **XMC bootloader patch.** This board's XMC flash boot-loops with the stock IDF bootloader, so
  `tools/patch_xmc_bootloader.py` patches it (needs `dio` flash mode) and fails the build when its byte pattern is not
  found, e.g. after an IDF upgrade: update the pattern, never skip the patch.
- **sdkconfig rule.** Change IDF options in `sdkconfig.defaults` only, never with menuconfig or in the generated
  `sdkconfig.esp32s3cam`. `cfg::kFileSendSlice` must stay at or below the TCP send buffer.
- **Partitions.** `partitions_8mb.csv`: two 3 MB OTA slots and 1.9 MB LittleFS on 16 MB flash; it can grow.
- **No GPIO 17/18/43/44.** Camera data and the ROM boot log (it would reach Motus). Pin changes go to `docs/wiring.md`
  too.
- **Signed images only.** A new way to install an image must go through `net/Update`'s `Writer` (it verifies the
  signature before the slot is selected). The private key lives in `~/.oac-keys/`; never commit it.
- **Custom builds update over USB only.** `kIrisOfficial` gates every WiFi install path; a new install path checks it
  too, and every release lookup follows `update::channel()`.
- Credentials and keys never go in the repo.

### Tasks, memory, sockets

- **Threading rule.** The arbiter, framers, poller and WiFi glue run only in the Arduino loop task. The httpd task hands
  bytes over through queues and one pending-request slot (`net/Ws`, `net/Http`): never call the arbiter or `wifi::*`
  from it. Keep a loop pass under 5 ms (STOP latency).
- **Sockets.** lwIP has 22, all spoken for (httpd 8 + 2, front door 7, :4030 4, one outbound HTTPS). A new
  server or client slot must take its sockets from one of these; an outbound client shares the `net/Outbound` slot.
- **HTTPS sockets belong to `net/Tls`.** Never a raw `send`/`recv`/`shutdown`/`setsockopt` timeout on one: `tls::end`,
  `http::SendTimeout`, `http::asyncDone` (never `httpd_sess_trigger_close` or `httpd_req_async_handler_complete`).
- **The httpd task's waits are bounded** (`core/HttpWait`), since every WebSocket STOP waits behind them: a longer body
  read needs `ws::Upload` and a new worst case in the code map ("Sockets").
- **Internal RAM and TLS.** Internal RAM runs out first; PSRAM has megabytes. The rules (reasons in the code map):
  - `net/TlsMem::begin()` stays first in `setup()`; no second allocator, no TLS option that pins buffers internal.
  - Every outbound HTTPS session goes through `net/Update` `open()`: it logs the heap and
    reports an allocation failure as `tlsmem`.
  - A task that touches flash (NVS reads too) needs an internal stack; a PSRAM stack only for one that never does.
  - The ~30 KB RAW DMA reserve (`mem::reserve*`) is taken first in `setup()`, used in place by the camera (or a
    re-stack) and **never freed**: a block lent to the heap comes back split, because any task's long-lived object
    (access point start, mDNS) can land in it.
  - A buffer of ordinary tasks over ~2 KB goes to PSRAM: `mem::psramArray` for a static one; a plain `malloc` over
    512 bytes does it by itself. Ask for internal RAM by capability when a DMA or a cache-off path needs it.
  - Keep long-lived PSRAM allocations small: the Frame loop and a solve need one free 4.9 MB block.
  - A new internal-RAM user of more than a few KB states its size and is checked against the boot log's `heap` lines.
- **The loop never waits for the guider's mutex** (`hw/Guide`): the loop uses `guide::running()`, `stop()`, `ask()` and
  `settle()`, which never wait for it.
- **Camera task owns the sensor.** Only `hw/Cam`'s task calls `esp_camera_*` and `sensor_t` functions; handlers leave
  requests for it. There is no capture path: a single shot is a session of one frame, autofocus uses `cam::grabJpeg`.

### Talking to Motus

- **Reply-shape rule.** Every command a client may send needs a `ReplyShape` row (`core/ReplyShape.cpp`) with the
  firmware's reply form (`firmware/motus/src/core/meade/`), or the arbiter does not know when the reply ends and
  whether a STOP drops it. `ReplyShapeTest.EveryAppCommandKnown` checks the page's commands.
- **`:XN` is Iris's.** Clients are refused `:XN...`.
- **Iris's own commands** go as client 0 only while the arbiter is idle, one at a time, STOP first. A new one needs a
  `Poll` kind in `main.cpp` to route its reply. The list and when each goes out: code map.
- **One `:XU#` sender.** Only `XnPoller::nextUi` sends `:XU#`. A module that needs a fresh mount state asks for it
  through `xuWanted` in `main.cpp` and gets the next poll's reply; never add a second sender.
- **A client's runs end with it.** On disconnect, kick or overflow `Arbiter::drop` stops the jog, slew, hold run and
  focus run that client held. A new way to start a continuous run must be tracked there.
- **A controller update owns the controller UART.** From `:XNB#` on, `hw/MotusUpdate` alone talks to the loader and the
  arbiter is offline; clients never reach the loader. No blind takeover: an app without the loader gets `noloader`.
- **Focus is Iris's.** With `kFocusOnIris` the arbiter answers every `:F...`, `:MXf` and `:XCM3,...` itself; they never
  reach Motus. The motor state is behind one mutex, and only `hw/Focus`'s task writes NVS.

### Moving the mount from Iris

- **Every new Iris move needs the gates.** Before each move read a fresh `:XU#` through the matching gate
  (`alignMoveGate`, `altAzGate`, `frameNudgeGate`, `zenithMoveGate`): still tracking, no client move or STOP since the
  start (`Arbiter::interventions`, Motus's STOP count in field 19). The nudge and zenith gates also allow idle. Code
  map: "A plate solve holds the camera for its exposure".
- **The Motus LCD has priority (m15).** The gate also reads `:XU#` fields 21 (`lcd`) and 22 (`lcdn`, counts LCD-move
  starts). A run they interrupt ends with `"lcd"` and never sends `:Q#`: that would stop the LCD's own move.
- **A plate solve holds the camera for its exposure.** Sessions, autofocus and solves refuse each other. Every STOP ends
  a solve or polar run; a new stop path must call `solve::stop()`. A run started with `"lease":true` ends when its page
  stops polling GET (pushes do not renew the lease).
- **Centre on target and the nudges move the mount from Iris (v0.21).** They are `hw/Solve` jobs and call
  `guide::yieldNow()` before and after the move. A Centre is an offset GoTo in the mount's coordinates, never a Sync.
  The automatic Centre follows a GoTo, never a Sync or one of Iris's own GoTos.
- **Every focus STOP ends autofocus.** A new focus stop path must call `autofocus::stop()`; the autofocus task moves the
  motor only through its own `command()`.
- **A STOP stops guiding, a move pauses it; automatic guiding brings it back.** A new way to move the mount must reach
  `guideCmdOf` (an `isMotion` row does) and gets the Pause class unless it is a STOP, park, home or tracking off. A new
  camera job that the user starts must preempt the finder's automatic guide loop (`guide::autoLoop`), never be refused
  by it.
- **Dithering moves the setpoint, never sends its own pulse.** A new dither source goes through `Guider::ditherNext`,
  so the Tracking-only, STOP and backlash rules hold for it.
- **Guide-pulse backlash is Iris's** (`guideDecTakeUp`). Motus never lengthens a pulse; a second compensation on either
  side would double it.

### Camera and sessions

- **Bayer phase.** Binned set B frames (sessions, single shots, darks) are GRBG; full-resolution SNR RAW (guide loop,
  Frame loop, solve) is BGGR. `kBayer` and `core/Stack`'s colour rows are GRBG only: a colour path for full-res frames
  needs its own phase.
- **Photos in the session RAW mode.** Every photo Iris keeps uses hardware 2x2 binned ISP RAW set B (1280x948, 8-bit),
  fixed in the code, never a setting. A limit that keeps a photo below the sensor's 2592x1944 / 10 bits is reported,
  never silent (`docs/architecture.md` "Photo rule").
- **One master pick (camera temperature sensor).** Every subtraction uses `core/Session` `pickMaster`. Code that asks
  whether a master was made (Create dark frames, `masterOf`) uses the exact `darkName`: a neighbour step's master must
  not count. With no sensor reading every key is `notemp`.
- **Imaging sessions own the camera and the card while they run.** Other camera and card users ask `session::busy()`
  and are refused or wait. A new stop path for imaging goes through `POST /api/cam/session {"stop":true}`; a mount STOP
  does not end a session. The Frame loop owns the camera the same way.
- **A Moon run (m23) is never guided, has no sky meter and drops bad frames.** It takes no master, dither or nudge
  either; nothing reaches the card before the disc check passes. It counts as `session::lightImaging()` but also as
  `unguidedImaging()`.
- **The sky meter is a quiet solve job (m18)** at a light session's end: `solve::busy()` is true for up to 30 s there.
  It never fails the stack; any failure writes `SKYERR`.
- **Measure sky is a Zenith solve job that keeps no frame (m27).** No file, pointing or DATE-OBS may reach the card: a
  zenith frame's pointing and time give the site away. Only the night's `SKY.txt` line is written.
- FITS headers have one or two blocks (`core/Fits`): find the data through `fitsHeaderBytes`, never at 2880.

### Web, phones, console

- **Prime gate (one controlling phone, m12).** A watcher page reads and STOPs only. A new state-changing route goes
  through `http::controlAllowed` (`readPost` does it); a GET that starts work, takes a resource or renews a lease asks
  `http::controlGet`; a route every phone may use goes into `prime::openPost`, a STOP body into `prime::stopOnly`. A new
  `ReplyShape` row must be classified for `prime::watchCmd`. Nothing may print or return the stored id.
- **WebSocket control frames are ours.** The server does not answer PING/CLOSE on `/ws`; `net/Ws` does, and kicks a
  silent client.
- **Status pushes are opt-in and binary.** Never push to a socket that did not subscribe (it reads frames as LX200
  bytes). One frame per work item, never ahead of a queued reply, each send capped at `cfg::kWsPushSendMs`: another
  client's STOP waits behind it. A new topic: a name in `core/Push`, a case in `http::pushBody`, its module in `app/`.
- **The console is the page's twin.** `net/Console` calls the same start functions as the HTTP handlers: never a second
  install path, never a password printed.

### SD card and catalogs

- **The card's tree is the SD check's, and Iris writes only to a card that is its own.** Every writer asks
  `sd::writable()` and refuses with `"layout"`; a reader asks `sd::mounted()` and says `"nocard"`. A new file or
  folder under `/OAC` goes into `core/SdCheck`'s `scan`/`scanNight` in the same change, or a card that lost its marker
  reads as foreign and is locked. A new temp file ends in `.part`. Iris never deletes user data, renames at mount or
  formats on its own.
- **Names on the card** come only from `core/Nights`: run files through `nights::runFile`, a run's JPEG through
  `nights::stackJpg`, the night through `nights::nightOf`. Names are UTC; parsers must take the old and the new form. A
  night's `DARKRUNS` is read, never written. Code map: "The card's tree".
- **The catalog is data with its own licence.** `stars.bin` and `stars.ids` (Tycho-2, CC BY-NC) and `objects.bin`
  (OpenNGC, CC BY-SA) are never committed or shipped: the phone page or a PC builds them, never Iris. `app/catwork.js`
  (the page's builder) must stay byte-identical to `tools/make_catalog.py` and `tools/make_objects.py`: change both (and
  the readers, `core/Solve`, `core/Stars`, `core/Tycho`, `core/Objects`), raise `FORMAT` in `catwork.js` and regenerate the fixtures
  (`make_tycho_fixture.py`, `make_objects.py --fixture`). Writes go through `hw/Catalog`; a new heavy card writer must
  be in its `gate()`.
