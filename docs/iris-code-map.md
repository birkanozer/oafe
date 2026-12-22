# Iris code map

What each module of OAC Iris (`firmware/iris/`) does, by folder, and the background of the traps in
[firmware/iris/CLAUDE.md](../firmware/iris/CLAUDE.md). One line per module or fact, so it can be grepped. The rules are in
that file; the design is in [architecture.md](architecture.md) section 6.

## `src/core/`

Pure C++17, no Arduino includes, host-tested (`test/test_core/`). New logic goes here first, with a test.

- `core/Arbiter`: shares the one Motus serial link between Iris and its clients: one command in flight, STOP first.
- `core/Autofocus`: star HFD, sweep plan, V-curve fit, `/api/focus/auto` bodies.
- `core/BayerWalk`: `hw/BayerFix`'s name filter and per-file counts.
- `core/Bench`: the sky test, m21: its fixed pairs, the location a test run lets out, the `bench:` and `bench result:` lines, the pointing, tracking-lost, run end and repeat verdicts, `/api/cam/bench` bodies.
- `core/Calib`: the binned frames' calibration: valid and free pixels, high-pass, k fit, repairs, the sigma-clip combiner, the camera task's per-frame `calibFrame`, the stack's strip steps `calibApply`/`calibShiftRow` and the stack rule run one part behind the combine `calibRuleNext`/`calibRuleAdd`, design `plans/archive/camera/design.md` §5.
- `core/CamApi`: the pure half of the camera API (`hw/Cam`): frame size names, `/api/cam` bodies.
- `core/CamTemp`: the NTC's node voltage to °C, `NtcTrust`, the `t<C>` step key, `tempStats`, the setting's ranges.
- `core/Catalog`: `stars.bin` size/header check, SHA-256 text, sidecar, upload pieces, `/api/catalog` body.
- `core/Cert`: the TLS certificate (m32, H4): the names `oac.local` and `192.168.4.1` (`dnsName`), the fixed validity dates, the serial fix and the one stored blob (`pack`/`unpack`: version byte 1, key and certificate lengths, both DER; a short, long, half or other-version entry is refused with its reason).
- `core/ClockSync`: Motus's clock from SNTP when no phone sets it; `SiteRead`, the site longitude and latitude read.
- `core/Console`: the USB console's line reader, parser, help, log ring.
- `core/Darks`: the Frame presets pair list that Create dark frames and the session picker share, missing-master lookup, time estimate, `/api/cam/darks` bodies.
- `core/Exif`: the stack JPEG's APP1 from the FITS header fields.
- `core/Files`: the card paths a phone may reach, the busy-folder rule, folder pages, session rows, the `/api/images` pages.
- `core/Fits`: light frames and stacks have two header blocks since m18, masters and dark runs one: a reader finds the data through `fitsHeaderBytes`, never at 2880.
- `core/FocusApi`: local `:F...` and `:XCM3` answers, the focus mm settings, `/api/focus` bodies.
- `core/FocusStepper`: half-step ramp, focus backlash take-up.
- `core/FrontDoor`: port 80's redirect (own hosts only, else the address the client reached) and how long a TLS handshake may take (`net/FrontDoor`).
- `core/Frame`: the Frame loop's preview: histogram, stretch, grey JPEG; the brightest star's SNR, the target's distance carried from a Centre's solve by the field's shift; Centre on target's rounds and aim, the nudges, Keep centred's state and drift-solve timer, the GoTo end in `:XU#` and the automatic Centre's skips, `/api/cam/frame` bodies.
- `core/Guide`: guide calibration, corrections, the guider state machine, the automatic guiding supervisor `GuideAuto`, which commands pause or stop it, one calibration per camera position and its NVS record `GDE2` and, in its own key `gdCalX` (`GuideMeta`), each calibration's DEC (RA rates follow cos(DEC)) and the recalibrate hint's baseline from a solve, the dither pattern and setpoint moves, `/api/guide` bodies.
- `core/HttpCache`: If-None-Match against an ETag.
- `core/ImageSig`: release signature: SHA-512 + Ed25519 verify.
- `core/Jobs`: the activity banner's list (`GET /api/jobs` and the `jobs` push topic).
- `core/Jpeg`: strip-wise baseline JPEG encoder.
- `core/JsonLite`: just enough JSON for Iris's small API bodies, bounded and allocation-free.
- `core/Lease`: a run's lease: no status GET for `kRunLeaseMs` stops it; `lapse` at a handover.
- `core/Lx200Framer`: splits a client's byte stream into LX200 commands (`:...#`, at most 31 characters) and the lone ACK byte 0x06 (the layout list's "framer").
- `core/MemBudget`: the imaging runs' buffer sizes, the stack's strip rows `memStackRows` and its peak over every frame count, the loose `lowmem` check before a run, the heap line, `BufSet`: one owner per run's buffers, handed on with `take`/`adopt`.
- `core/Moon`: m23: the Moon meter's ladder and next step, the disc finder with its refusals, the per-frame sharpness and the frame-drop verdict, all on the plain binned luminance.
- `core/MountCheck`: the mount's load check, m20: Motus's `:XKR#` and `:XKP` replies, the belt tension, the binding spots, the NVS baseline record, the `MOUNT.txt` line, `/api/mount/check` bodies.
- `core/MountWatch`: the guiding watch, m20: a period in the uncorrected RA error while guiding sets `mountHint` (fed by `hw/Guide`; it moves nothing).
- `core/MotusFw`: the controller update: `:XNV#`, asset names, offer and refusals, settings backup and diff, `/api/motus/update` body, the settings restore plan and backup list; the loader protocol itself is the shared `firmware/common/oac_loader`, also built here.
- `core/Nights`: the card's nights tree: night folders from 10:00 local solar time at the site, noon UTC with none (`nightOf`), the `:Gg#` longitude parser, `NODATE`, run and master names, the files inside a run folder by its name, `runFile`, a RAWS run's STACKED JPEG, `stackJpg`, the order inside a night.
- `core/Objects`: reading `objects.bin` (built by `app/catwork.js` or `make_objects.py`): header and records; version 2 since m22: 19 fixed bytes with the minor axis and SurfBr, `checkHead` takes 1 and 2, `fixedBytes(version)` sizes the walk; `GET /api/objects?raw=1` sends the whole file as a worker download with the catalog's SHA-256 as ETag, the phone's `app/reachplan.js` parses it; the `/api/objects` search, its ranking and body, the record walk every read and upload goes through.
- `core/Optics`: telescope, eyepieces, Barlows, the presets with their camera position (eyepiece or finder, a finder preset with its own focal length) and the active one, camera settings, the location setting and its site filter `opticsSite`, the OPT4, OPT3 and OPT2 migrations, the derived pixel scale and field, the solver's scale window, FITS optics cards, `/api/optics` bodies.
- `core/OriginCheck`: whether a browser request may drive the mount, from its `Origin`: `https://`, an own host, no port but 443.
- `core/Photometry`: forced aperture photometry at catalog positions on 2x2 luminance cells, the zero point, the sky per star, the SQM; m18.
- `core/Pointing`: m25: the pointing model's points (ring of 64, task-only) and fit over `firmware/common/oac_pointing`, the same formula Motus links; `pmBody`, the side mask; the wire builders `lxBuildXpt`/`lxBuildXpa` are in `Solve`, the push and the `:XPC#` owed live in `hw/Solve`'s `pmWork`.
- `core/Prime`: one controlling phone: id check, claim, take window and lease, the watcher read list `watchCmd`, `stopOnly`, `openPost`, the Stellarium notice, `/api/prime` and `prm` bodies, the NVS blob.
- `core/Push`: the page's push subscription, change table, frame header.
- `core/ReplyShape`: what Motus sends back for an LX200 command, so the arbiter knows when a reply is complete (reply-shape rule).
- `core/SavedNets`: saved hotspots.
- `core/SdApi`: the pure half of the microSD API: `/api/sd`, `/api/sd/format` and `/api/sd/layout` bodies.
- `core/SdCheck`: the card's folder check at mount: the layout scan and its marker, the folder repair, a master's or a run's stack .part restored when it is the only copy, a cut stack's .part removed, over an `Fs` port.
- `core/Session`: session bodies and modes (Auto, Moon), Auto metering and its lock, run names, dark advice, the session text head and its temperature lines, the master names `darkName` and `pickMaster`, OV5640 timing.
- `core/Sky`: the cells of a stored frame, the pointing and altitude, the `SKY*` cards, the session text's `sky:` line and its parse.
- `core/Solve`: precession as astro.js, LX200 text, the `stars.bin` reader, the triangle matcher, polar axis from two solves, `/api/cam/solve` bodies.
- `core/Stack`: alignment, darks, demosaic, stretch; `StackLook`, the stack's colour JPEG as `tools/stack_jpeg_proto.py`: hot-pixel fix, background model, full-size luminance with smoothed colour, stretch from the full image; `test/test_core/stack_look_fixture.py` writes its fixture from the prototype.
- `core/Stars`: the star chart's cone from `stars.bin` through a read port: mag 11, the 300 brightest, IDs from `stars.ids`, IAU proper names from `StarNames.inc` by position, `/api/stars` query and body; `wide=1` skips the optics' field cap and goes to 10° (`searchFit` shrinks a cone over `kMaxTiles`, the reply's `"r"` is the radius used).
- `core/SunMoon`: the Sun and Moon altitude for the `twilight` and `moon` flags.
- `core/TempLog`: the temperature log's pure half (m30); the rest is under `hw/TempLog`.
- `core/TlsFails`: TLS allocation failures per calling task (`net/TlsMem`).
- `core/Tycho`: what the readers share with the catalog builders: the epoch and proper motion, the `stars.ids` header and the Tycho ID text.
- `core/UpdateApi`: `/api/update` commands, tags, GitHub URLs, status body, the Atom-feed tag scan, `OnlineTimer` for jobs on each new connection.
- `core/UpgradeGate`: watches the first request on an HTTP session byte by byte and keeps what the WebSocket upgrade needs.
- `core/WifiPolicy`: Own WiFi's policy (Off, On, Auto), and `JoinCycle`: scan and join rounds, auto-join beside the access point.
- `core/XnPoller`: Iris's own `:XN` polls to Motus and the one `:XU#` poll (`nextUi`).
- `core/Zenith`: Measure sky, m27: the zenith target and its RA ring check in both axis positions, the refusal order, the exposure pick, the run's order behind a port, the `SKY.txt` line, `/api/sky/zenith` bodies.

## `src/net/`

ESP32 glue for the network.

- `net/Cert`: the key and certificate in NVS `tlspair`: `begin()` (setup, after `wifi::begin()`, before the radio, ADC and camera start) makes an ECDSA P-256 key and self-signed certificate (SAN `oac.local` + `192.168.4.1`, serverAuth, random serial) in the `oaccert` task (8 KB internal stack) only when no stored pair parses and matches; `take()` hands it to the TLS front door, once. NVS broken: a pair for this boot only, stored nowhere (the phone warns again after each restart). The key is never logged, and its buffers are zeroed.
- `net/Console`: the USB console on `Serial`, polled by the loop, a few bytes a pass; left out of `OAC_SELFTEST` / `OAC_SESSIONTEST` / `OAC_CARDDUMP`, which read the port themselves.
- `net/Files`: one worker task for `GET /api/cam/file`, `GET`/`POST /api/files`, `GET /api/images`, `GET /api/objects`, `GET /api/stars`: downloads, folder pages, the nights listing, deletes, the object search, the star cone, off the httpd task; beside it two page tasks that send the bundled page assets (each within 2 KB/s plus 10 s; one only beside a download or the Frame loop; one more at once gets 503, except manifest.json and the icon, sent at once from the httpd task) and linger over a refused upload's body before the close, also off the httpd task.
- `net/FrontDoor`: the task that owns ports 443 and 80: accepts, runs up to `cfg::kHandshakes` TLS handshakes side by side with short limits, hands finished sessions to esp_http_server (the one file that uses its internals, compile-checked for the ESP-IDF version); port 80 answers only the redirect, or 503 in plain text when no certificate could be made.
- `net/Http`: esp_http_server, `/api/*`, the page from flash.
- `net/Log`: `blog::printf`: the USB log plus a ring for the console.
- `net/NetView`: state shared with the httpd task.
- `net/Outbound`: the one outbound HTTPS socket slot the Iris and Motus update downloads and checks share.
- `net/Prime`: `core/Prime` under a lock for the httpd task and the loop, NVS `prime` written by a short task of its own.
- `net/Sntp`: SNTP once the station has an address.
- `net/Tcp4030`: raw LX200 over TCP :4030 (Stellarium and other planetarium apps).
- `net/Tls`: the HTTPS sessions by socket (mbedTLS directly, one shared configuration, TLS 1.2, AES-128-GCM in software, session tickets): every send, receive, push and close on such a socket.
- `net/TlsMem`: mbedTLS's allocator: its own 320 KB piece of PSRAM first (`cfg::kTlsArena`), then the common one; the heap numbers for logs and `status`.
- `net/Update`: `/api/update`: signed uploads, GitHub release downloads in their own task, the background release check, `fetchUrl` for other HTTPS files.
- `net/Wifi`: STA/AP/mDNS, saved hotspots in NVS.
- `net/Ws`: LX200 over WebSocket at `/ws` on the HTTP server.

## `src/hw/`

ESP32 glue for the board: tasks, drivers, the card.

- `hw/Autofocus`: its own task: sweep, frames from `cam::grabJpeg`, ROM JPEG decode of the centre crop, `GET/POST /api/focus/auto`.
- `hw/Bench`: the sky test's batch, m21: its own on-demand PSRAM-stack task as the dark run's, the masters by the session's pick, one held session per pair at NPS1, the tracking watch on the loop's `:XU#`, the repeat, the runs' `bench:` end lines; the result line queued to a short task of its own, one `sd::job` each, never waited on by the httpd task; `GET/POST /api/cam/bench`.
- `hw/Cam`: camera task: esp32-camera init, settings, the live view's frames (`GET /stream`: the httpd task checks the request and leaves it for the camera task, which sends on its session); `/api/cam`.
- `hw/CamTemp`: the camera's NTC on `OAC_CAM_TEMP_PIN`: the loop task probes the pin with its pull-down (< 200 mV: no sensor), then averages 32 ADC reads every 2 s (`camtemp::tick`); core `NtcTrust` (15 steady readings within 2 C, 30 s, -25..60 C, no 3 C step) makes `have`, so an unfitted board keeps `notemp`; `read()` / `cfg()` for any task, `set()` saves the setting (NVS `ntc1`, On by default, `kNtcDefaultOn`) in a short task of its own; shown in `GET/POST /api/cam` `"ntc"`; the sensor's step keys `hw/Session` and `hw/Darks`, see "One master pick" below.
- `hw/Catalog`: the star catalog: piece uploads in the httpd task, the swap through `sd::job`; the object catalog `objects.bin`: its uploads, `queryObjects` for `net/Files`; `/api/catalog`, `/api/catalog/upload`.
- `hw/Darks`: Create dark frames: the batch of dark sessions on its own on-demand run, check and save tasks, `session::holdBegin` keeps the camera claimed between pairs; list in NVS `darkpairs2`/`darkfrm2`; `GET/POST /api/cam/darks`.
- `hw/Focus`: focus motor: esp_timer steps, NVS position task, `GET/POST /api/focus`.
- `hw/Frame`: the Frame loop's state, its two preview buffers, the small task that sends a preview off the httpd task, and `GET`/`POST /api/cam/frame`; the loop itself is `hw/Session`'s guide loop job with `frame`; the automatic Centre after a GoTo from each `:XU#` reply; Keep centred's drift solve.
- `hw/Guide`: autoguider task: frames from the session or its guide loop, automatic guiding, one calibration per position and the settings in NVS, `GET/POST /api/guide`.
- `hw/Mem`: `core/MemBudget` on the board: heap_caps as `BufSet`'s port, `mem::view()`, `mem::log()`'s `heap <step>:` lines, `mem::refusal()`, the RAW DMA reserve.
- `hw/MotusUart`: owned by `MotusUpdate` during a controller update.
- `hw/MotusUpdate`: controller updates through the OAC loader in their own task: GitHub download, uploads to `/OAC/FIRMWARE`, settings backup, `:XNB#`, the loader session; Update all (both parts, Motus first, `core/MotusFw` `allPlan`); `GET/POST /api/motus/update`.
- `hw/Optics`: the optics settings in NVS, `OPT7`, an `OPT6`, `OPT5`, `OPT4`, `OPT3` or `OPT2` copy migrated at boot, saved by a short task of its own; `optics::get()` / `scale()` / `finder()` for any task; `GET/POST /api/optics`, refusing a pixel scale or camera position change while an imaging session, a solve or a guide calibration runs.
- `hw/Sd`: microSD task: probe, mount, the folder check at every mount, `BayerFix`'s steps after it, format, jobs for sessions, `net/Files`' one posted read (`sd::post`/`posted`: a download's next block while it sends); `GET /api/sd`, `POST /api/sd/format`.
- `hw/Session`: imaging sessions: RAW exposures in the camera task, the master prep in the settle and the live calibration per frame, FITS to the card, the stack task; `/api/cam/session`, `/api/cam/stack`; its files go out through `net/Files`.
- `hw/Solve`: its own task: plate solve and polar alignment, the RAW exposure through the camera task, the catalog through `sd::job`, its LX200 commands through the loop; `GET/POST /api/cam/solve`; also the quiet `Kind::Sky` job a light session runs at its end, see "The sky meter is a quiet solve job" below, Measure sky's `Kind::Zenith`, `GET/POST /api/sky/zenith`, see "Measure sky" below, and the mount's load check, `Kind::Check`, `GET/POST /api/mount/check`, see "The load check" below.
- `hw/TempLog`: with `core/TempLog`, m30: the temperature log; `add()` in the loop task at the 10 s die timer never waits (a busy ring mutex skips the ring push), a PSRAM ring of 2160 samples, a writer task appending `/OAC/LOGS/TEMP_<yyyymmdd>.csv` through `sd::job`, `GET /api/temps` sends 360 one-minute slots placed by UTC time (null = gap, empty arrays with no clock) in chunks from httpd-only snapshot and slot buffers; the loop stamps this boot's unclocked samples when the clock first turns valid and the writer task backfills the ring once from the card's CSV tail; the writer's stack is in PSRAM.

## `src/main.cpp`

Wires it all in the loop task: Iris's own commands, guide pulses and the one `:XU#` poll go out there.

## Other folders

- `vendor/esp32-camera/`: the patched esp32-camera 2.2.0 every env builds (`PATCHES.md`: frame size override, the app's DMA block, early hand-over of an override frame); a component update re-applies the patches.
- `src/selftest/`: the on-device self-test, built only with `-DOAC_SELFTEST` (Commands); never part of a release.
- `include/IrisConfig.hpp`: the one place the code reads pins and tunables from (`cfg::k...`, compile-time: rebuild and flash); pins come from `include/boards/<board>.hpp` (picked by `OAC_IRIS_BOARD` in `include/IrisBoard.hpp`), user options from `include/Configuration_iris.hpp` (+ the git-ignored `Configuration_iris_local.hpp`). Pure C++, so the native tests build it. Pin changes go to `docs/wiring.md` too. Protocol facts (31-char LX200, `:XN` limits) stay with their code.
- `test/test_core/`: GoogleTest.
- `tools/embed_app.py`, `tools/app_bundle.py`: build the page into the image, tested by `tools/tests/test_app_bundle.py`.
- `tools/make_icon.py`: writes `app/icon-180.png`.
- `tools/make_catalog.py`: `stars.bin`, its `.sha256` and `stars.ids` from Tycho-2.
- `tools/make_objects.py`: `objects.bin` and its `.sha256` from OpenNGC; `--fixture` writes the `core/Objects` test fixture.
- `tools/make_star_names.py`: `src/core/StarNames.inc` from the IAU WGSN list.
- `tools/make_tycho_fixture.py`: the `core/Tycho` test fixture.
- `tools/patch_xmc_bootloader.py`: patches the built bootloader (XMC bootloader patch, below).
- `tools/sdkconfig_fresh.py`: deletes an outdated generated sdkconfig (sdkconfig rule, below).
- `tools/reach_estimate.py`: which OpenNGC objects each eyepiece x Barlow can show from a site, and their stacking presets: the reference of the reach model that `pages/reach.js` and the phone's `app/reach.js` copy.
- `tools/stack_jpeg_proto.py`: the stack JPEG fixes against today's JPEG, on a card copy; needs numpy and pillow.
- `tools/bench_prime.py`: the one-controlling-phone bench check from a PC: several ids over HTTP/WebSocket, the console's `prime`; `docs/bench-test.md`.
- `tools/make_loader_test_sigs.py`: prints the test key and signatures `test_loader.cpp` and `test_image_sig.cpp` use.
- `tools/bin_proto.py`, `tools/dark_sub_proto.py`: PC-only prototypes for software binning and dark subtraction.
- `spike/`: the throwaway bench sketch, never merged into `src/`.

## Commands: background

### Native tests

- Windows: put `../../.tools/mingw64/bin` on PATH first (Linux and macOS use the system gcc), then `pio test -e native` (`-Wall -Wextra -Werror`).

### Build

- `pio run -e esp32s3cam`.
- The whole gate is `bash tools/gate.sh` from the repo root.
- The env is Arduino as an ESP-IDF component (`framework = arduino, espidf`, IDF 5.5.5, both frameworks and tool-cmake pinned in `platform_packages`, IDF's Python env by `idf-pip-constraints.txt` (`PIP_CONSTRAINT` in both workflows); a release or CI build that rewrites `dependencies.lock` fails): IDF, lwIP included, is compiled from source with `sdkconfig.defaults` (sdkconfig rule below), the project's `CMakeLists.txt` and `src/CMakeLists.txt`, esp32-camera from the component registry (`src/idf_component.yml`, every component pinned by the committed `dependencies.lock`; `managed_components/` is downloaded, git-ignored).
- A clean build takes 14-18 min here (22 min on Linux from an empty core, downloads included: IDF ~460 MB and its Python env into `.pio-core`, ~590 MB of components into the project), longer than a 10 min command limit: run it in the background.
- A `sdkconfig.defaults` change reconfigures in ~2 min; a build with nothing to compile takes ~35 s.
- Any `platformio.ini` change, a `PLATFORMIO_BUILD_FLAGS` change included, makes PlatformIO wipe `.pio/build/esp32s3cam`: a clean build again.
- IDF's `-Werror=all` holds for every source, `src/` included, except `-Wformat-truncation` in `src/` (`build_src_flags`, which land after IDF's flags) and IDF's own `-Wno-error=` list (unused functions and variables, deprecated, `-Wextra`).

### Flash

- `pio run -e esp32s3cam -t upload` over the board's own native USB port (it shows up as a COM port, `/dev/ttyACM*` on Linux, no UART chip).
- Unplug the link cable first: it carries 15 V (README safety note).

### Self-test

- In `src/selftest/`, compiled only with `-DOAC_SELFTEST`; empty otherwise.
- From `firmware/iris/`, `PLATFORMIO_BUILD_FLAGS=-DOAC_SELFTEST pio run -e esp32s3cam -t upload --upload-port COMx`.
- About 8 s after boot its task drives the running Iris over loopback (every HTTP route, POST refusals, `/ws` handshakes and keepalive, live view `/stream` (`POST /api/cam/capture` gone), SD file I/O, focus over HTTP/LX200, the arbiter with no Motus, autofocus, its STOPs, one HTTPS session to api.github.com with the camera up when a hotspot is joined, else a skip note) and prints `ST PASS|FAIL <name> <detail>`.
- The card tests (a **format of the card**, then `/api/files` and `/api/cam/file`: listing, pages, a download, refusals, deletes) run only after the line `card` on the serial port (any time until 30 s after `ST CARD READY`) and only on a card with `SCRATCH.TXT` in its root (else `sd.scratch` fails and they are skipped; the mark is written back after the format).
- `ST HEALTH` (internal heap, PSRAM, stack marks) every 5 s, then `ST SUMMARY` every 5 s and the whole table every 30 s, `ST DONE` after a 2-minute leak watch (~6 min in all).
- `prev=[...]` on the START/SUMMARY lines is the previous run's breadcrumb (RTC memory, survives an esptool reset): last result, last health print vs a 1 s timer tick (print far behind tick = only the USB log stalled), longest print.
- Needs the access point up (Own WiFi On, which Iris assumes with no Motus to answer `:XNG#`) and no Motus (`:GVP#` must time out).
- It moves the focus motor and leaves its counter where it found it.
- `-DOAC_SESSIONTEST` (`src/selftest/SessionRun.cpp`, add `-DOAC_SESSIONTEST_QUICK` for one short run) waits for a `go` line on the serial port (a reboot never reformats), then formats the card, checks the session interlocks, a stop, 8 s and 20 s sessions (the 20 s one a single frame) and the restored camera settings, formats again, runs a fixed list of imaging sessions, dumps each stack preview as `SR JPG` hex lines and leaves the sessions on the card (`SR DONE`).
- Add `-DOAC_SESSIONTEST_NOFORMAT` and it never formats (its `format()` refuses): it lists the nights tree (`/OAC/DARKS`, `/OAC/DARKS/RUNS`, each night's `STACKED`, `RAWS`, `DARKRUNS`), streams the live view 60 s, runs the long-exposure ladder (5-26 s, x1 and x4, target `NIGHTTEST`) and lists the card again; with `-DOAC_SESSIONTEST_DARKCHECK` too, a short level check, a dark session and a light one that subtracts it; with `_FILECHECK`, full-size downloads; with `_CLEANUP`, it removes only the bench's own run folders and STACKED JPEGs (a name starting `NIGHTTEST_`, or a dark run whose session text says `target=NIGHTTEST`, in any night or `OAC/DARKS/RUNS`) and its master dark of 0.5 s x1 (`OAC/DARKS/0.5s_x1_b2ispB_notemp.fits`, the `darkName` key) with its `.txt`, then checks one colour JPEG (SOF 1280x948, a binned run).
- Use these on a card that holds real sessions.
- `-DOAC_CARDDUMP` (`src/selftest/CardDump.cpp`) copies the card's `/OAC` and `/DCIM` to the PC read-only: `ls`, then `get <path>` (raw bytes framed by `BEGIN <size>` and `END <crc32>`, or `ERR` after a failed card read or 20 s of a port taking nothing; about 0.75 MB/s before the 16 KB block jobs, not measured since; the logs stay off the port during a get).
- Read it with pyserial (serial-read trap below), e.g. log every line until `ST DONE`.
- After any of these, flash the normal build (no flag).

### The phone page

- The phone page is part of the firmware: `tools/embed_app.py` (a PlatformIO pre-script) builds it from `app/` with `tools/app_bundle.py` into `.pio/build/esp32s3cam/generated/app_assets.hpp` at each build (a file type it does not know fails the build: add it to `TYPES` in `app_bundle.py`), plus a plain copy of the served tree in `generated/app_dist/` (`python tools/wiki_shots/serve.py <that dir> 8790 <xcl file>` serves it with the mock API for a browser check).
- `Http.cpp` serves that table from flash; `/update` is a built-in uploader that works even when the page is broken.
- Phones install signed release images only: Iris downloads them from GitHub over a joined hotspot, or the phone uploads the `.bin` with its `.sig` (`/api/update?target=app&sig=<hex>`); no PC needed after the first flash.
- A locally built `firmware.bin` is unsigned: flash it over USB (or sign it with the release key).
- LittleFS stays mounted for data only (formatted on a failed mount: it holds nothing precious).

## Traps: background

Same headings as the rules in `firmware/iris/CLAUDE.md`.

### Bundler rule

- Iris serves the page as ONE file: index.html with ONE script built from the module graph of `app/` (`tools/app_bundle.py`) inline in its `<script type="module">` and `style.css` inline in a `<style>` (a `</script`, `<!--` or `<script` in the bundle, or `</style` in the CSS, fails the build; `app/index.html` itself keeps the `src`/`href` tags, so `app/` still runs as plain modules): each module a function scope, so only these forms work, one per line at column 0 with double quotes: `import { a, b as c } from "./x.js";`, `import * as X from "./x.js";`, `import x from "./x.js";`, `import "./x.js";`, `export const|function|async function|class NAME`, `export default <expr>`, and the one `import("./lang/" + l + ".js")` or `import("./lang/" + l + ".js" + q)` (language files stay separate, content-hashed; `q` is the retry query).
- Anything else fails the build: `export let/var` (no live bindings), `export const a = 1, b = 2`, `export { }`, `export *`, an import/export not at the start of its line, multi-line imports, bare specifiers, `import.meta`, top-level await, cycles, a named import the module does not export, a `.js` the page never imports.
- Worker entry: when the graph holds `app/measwork.js` (its `startWorker`), the bundle's last line requires the module `self.oacEntry` names (`startWorker(entry)`: `measwork.js`, `catwork.js`) in a `WorkerGlobalScope` and the page's entry otherwise; the Worker is started from the inline bundle's text (a Blob URL, a classic Worker), so there is no second served file (proved in chromium, firefox and webkit, 2026-12-20; the bundle has no import/export statement left and its `import(` is never run in the Worker).
- `app/measure.js`, `fits.js`, `imgcore.js` are byte copies of `pages/` (`tools/tests/test_app_copies.py`).
- `app/fresh.js` holds the `"@PAGE_FINGERPRINT@"` string the build replaces.
- Static files: ETag (SHA-256 of the raw bytes) + 304; hashed language files immutable, index.html no-cache, manifest and icon 7 days; an unknown `/app.*.js` (a shell from another build, any v0.17 page) gets a stub that refreshes the shell once. index.html's inline watchdog (`window.oacLoad`) shows a Reload message unless `app.js` calls `oacLoad.up()` within 8 s.

### Reply-shape rule

- Every command a client may send needs a `ReplyShape` row (`core/ReplyShape.cpp`), so the arbiter knows when Motus's reply ends and whether the command moves anything (a STOP drops motion commands).
- An unknown `:X…` command is `Hash`, any other unknown command is `Unknown` (ends on `#` or 150 ms of silence).
- A command the app sends with no row fails `ReplyShapeTest.EveryAppCommandKnown`: add the row, with the firmware's reply form (`firmware/motus/src/core/meade/`).

### Threading rule

- The arbiter, framers, poller and WiFi glue run only in the Arduino loop task.
- The httpd task (esp_http_server: pages, `/api/*`, WebSocket frames) hands bytes over through queues and one pending-request slot (`net/Ws`, `net/Http`); never call the arbiter or `wifi::*` from it.
- Keep a loop pass under 5 ms (STOP latency).

### Serial-read trap

- Opening the board's USB serial port with DTR/RTS asserted resets it or drops it into download mode.
- With pyserial set `dtr`/`rts` to False before opening (`s = serial.Serial(); s.port = ...; s.dtr = False; s.rts = False; s.open()`).
- On Linux also set `s.dsrdtr = True` before `open()` (as `tools/oac_console.py` does): pyserial otherwise lowers DTR before RTS after the kernel raised both, and RTS high with DTR low is the reset.

### XMC bootloader patch

- This board's 16 MB XMC-type flash (JEDEC 20 70 18) makes the stock IDF bootloader boot-loop ("XMC flash startup fail").
- `tools/patch_xmc_bootloader.py` patches the built `bootloader.bin` (built from source since the IDF build; needs `dio` flash mode) and fails the build when its byte pattern is not found exactly once, e.g. after a platform or IDF upgrade: update the pattern, never skip the patch.
- `platform` is pinned to `espressif32@8.0.0`, the frameworks in `platform_packages`.

### sdkconfig rule

- `sdkconfig.defaults` is the one source of the IDF configuration (the prebuilt Arduino core's own dio_opi sdkconfig with only `CONFIG_LWIP_TCP_SND_BUF_DEFAULT` / `CONFIG_LWIP_TCP_WND_DEFAULT` raised from 5744 / 5760 to 23360, `CONFIG_LWIP_TCP_RTO_TIME` lowered from 3000 to 1000 (one lost packet of a new connection cost 3 s), and `CONFIG_APP_REPRODUCIBLE_BUILD` on: no build time or paths; `CMakeLists.txt` sets the app description's version from `OAC_IRIS_VERSION`, never `git describe`).
- The build writes `sdkconfig.esp32s3cam` (git-ignored), and IDF keeps that file's values over the defaults, so `tools/sdkconfig_fresh.py` (pre-script) deletes it whenever the defaults are newer.
- Change options in `sdkconfig.defaults` only, never with menuconfig or in the generated file.
- `cfg::kFileSendSlice` must stay at or below the send buffer (a `static_assert` in `net/Files.cpp`).

### Partitions

- `partitions_8mb.csv` (two 3 MB OTA slots + 1.9 MB LittleFS) on 16 MB flash; it can grow.

### Bayer phase

- Binned set B frames (sessions, single shots, dark runs) are GRBG, the full-resolution SNR RAW (guide loop, Frame loop, solve exposure) BGGR; both measured with the sensor's colour-bar test pattern.
- `kBayer` (`hw/Session`) and `core/Stack`'s `stackPreviewRow` / `stackDebayerRowF` are GRBG only: a colour path for full-res frames needs its own phase.
- Binned FITS written before v0.22.0-beta.1 said BGGR: at every mount the SD task rewrites their `BAYERPAT` value to GRBG in place (`hw/BayerFix` with `core/Fits fitsBayerFix` and `core/BayerWalk`: frames, stacks and masters under the layout scan's names only, each folder listed once, one file a pass while nothing else wants the card (`sd` `walkHeld`), modified time kept); a walk with no failure stores the card id (CID serial and FAT volume serial) in NVS `bayerfix`, so a card is walked once (a format makes a new id).
- No file on the card.

### No GPIO 17/18/43/44

- Camera data and the ROM boot log (it would reach Motus).
- See `include/IrisConfig.hpp`.

### Signed images only

- Every image reaches the OTA slot through `net/Update`'s `Writer` (hash while writing, `imagesig::verifyDigest` against `cfg::kReleasePubKey`, then `Update.end`, which writes the held-back first 16 bytes and selects the slot).
- A new way to install an image must use it.
- Update all stages the Iris image verified but not ended (`update::stage`, not bootable) and selects it with `update::select()` only after the Motus install; every other exit drops it (`update::release()`), and `update::hold()` keeps every other install out meanwhile.
- The private key lives outside the repo (`~/.oac-keys/`, `tools/sign_release.py`); never commit it.

### Sockets

- lwIP has 22 (`CONFIG_LWIP_MAX_SOCKETS` in `sdkconfig.defaults`; the prebuilt core has 16), all spoken for: httpd `kHttpMaxSockets` (8, the live view among them) + 2 internal, the front door's 2 listeners, 3 handshakes and 2 port 80 clients, :4030 listener + 2 clients + one refused, and one outbound HTTPS client (`net/Outbound`: an update download or check, one at a time; the next gets `busy`).
- SNTP, DNS and mDNS use lwIP pcbs; guiding and plate solving open none; a `net/Files` request (download, listing) keeps its httpd session while it runs or waits (at most 2), a page asset (`sendAsset`) or a refused upload's linger in a page task too (at most 2, 1 beside a download or the Frame loop, nothing waits: a third gets 503 and closes (an asset of 2 KB or less is sent from the httpd task instead), since async sessions are never LRU-purged; `net/Ws` refreshes a WebSocket's LRU place on each push), and so does a Frame preview being sent by `hw/Frame`'s send task (at most 1, off the httpd task).
- A new server or client slot must take its sockets from one of these.
- A new HTTPS session in a full pool closes the least recently used one (`net/FrontDoor` `adopt`): never an async one, never a WebSocket; nothing else left (6 async, 2 WebSockets) refuses the new one.
- lwIP's TCP connections (`CONFIG_LWIP_MAX_ACTIVE_TCP`, 32, allocated on demand) are counted apart from sockets: 25 at most in use (8 sessions, 3 handshakes, 2 port 80 clients, backlogs 4 and 2, :4030's 3 and backlog 2, 1 outbound), the rest is for closing ones, so idle sessions cannot keep :4030 out.
- **STOP's worst case** (WebSocket, or `POST /api/stop` on an open connection): about **9 s** behind a pool full of clients that send or read as slowly as they can (`core/HttpWait`: a request's reads and sends take 3 s in all, less when others just did, and with the time up nothing more is read, bytes there or not; `core/IoLimit` ends a TLS call on time even when the client never stops sending); one slow client holds it at most 3 s, a normal one not measurably. Longer only behind an upload (a catalog piece 20 s, an Iris or Motus image 120 s, a silent one 3 s; an image is only taken with the mount quiet) or by a handler's own work (`POST /api/wifi` up to 2 s). `POST /api/stop` on a new connection adds its handshake, and the wait for one of the 3 handshake places: a client that stands still leaves within 1 s (silent) or 4.5 s (`core/FrontDoor` `HandshakeTime`: bytes buy no time, only a step does). Known limit: clients that finish real handshakes over and over share the places and the chip's ~2 handshakes a second with it (bench: 8 of them, a new STOP took 3.9 s in the middle and 8.2 s at worst). TCP :4030 and the Motus LCD never wait for any of it.
- A handler that must read a body for longer than `core/HttpWait` allows puts a `ws::Upload` around the reads, and raises the number above.
- Never `httpd_req_async_handler_complete` (it waits without limit while an upload holds the server: `http::asyncDone`), and every end of a WebSocket passes `ws::handler`'s `door::endOnce` (the server's own queued close would free the place's next session).
- The request in work names its session (`door::requestFd()`); never remember the last read's socket: a pipelined request needs no read.
- Every task with TLS maths on core 0 sleeps a tick now and then (`net/Tls` `step`, `breathe` before each socket read or write): AES and the curves are software, and the idle task feeds the 5 s watchdog.
- An HTTPS socket belongs to `net/Tls`: a raw `send`, `recv`, `shutdown` or `SO_SNDTIMEO` on one breaks or bypasses its stream. An async request goes back through `http::asyncDone`, and a session is ended with `tls::end`, never `httpd_sess_trigger_close` (it could free the session under the task that sends on it).
- httpd's `select()` does not see bytes TLS has already decrypted: `net/Ws` wakes the server when a second frame came in the same record, else a STOP behind another command would wait.

### Internal RAM and TLS

- Internal RAM is what runs out first (task stacks, camera DMA, WiFi and lwIP buffers, httpd), PSRAM has megabytes. mbedTLS is built for internal RAM only (`sdkconfig.defaults`, as in the prebuilt core), so `net/TlsMem::begin()` (first in `setup()`, before WiFi) replaces its allocator: its own PSRAM piece, then the common PSRAM, internal RAM as the fallback. The piece keeps a page's long-lived sessions from splitting the 4.9 MB block a full frame needs. A session takes about 2 KB of internal RAM besides its task stack (bench m32 t04).
- Plain mallocs over 512 bytes come from PSRAM (`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL`, 4096 in the prebuilt core); FreeRTOS objects, task stacks and the WiFi driver's buffers ask for internal RAM by capability. The big fixed buffers (log ring, FITS headers, optics reply, update buffer) are `mem::psramArray`s, made by the static constructors.
- WiFi send buffers are internal RAM (~1.6 KB each while in use, 24 at most: `sdkconfig.defaults` plus `WiFi.useStaticBuffers(true)`, without which the Arduino core forces 32) and are what a stream plus a download eats (bench m32 t04: 12.2 KB free at the lowest in a release download, 8.3 KB in a catalog build; 22.8 KB with the hold). A card download beside it left 18.8 KB (bench m32 t10). So the live view sends no frame while `outbound::held` or `files::busy()` (`hw/Cam` `streamFrame`): the viewer stays connected, the picture stands still.
- PSRAM splits: a full RAW frame needs 4.9 MB in one piece, and a connection opened while the camera held its buffers used to stay in the middle of it (the Frame loop then said `lowmem` until the page was closed). `net/TlsMem` `begin` gives the IDF a 256 KB heap of its own (`kPsramSmall`) that is asked first, so small objects stay out of the big one.
- Keep them at 24 (bench 2026-12-22, a page reloading in a loop): 32 left 18.5 to 20.7 KB of internal RAM, under the 20 KB floor in 2 of 3 rounds, 24 left 30.5 to 31.2 KB with the same `:Q#:GVP#` latency on :4030 beside a stream and card downloads (median 78 ms, max 0.8 s, seven rounds each). With 16 it took up to 3.8 s.
- `Update.begin()` allocates the 4 KB buffer its flash writes come from: `net/Update` `Writer::begin` keeps it in internal RAM. From PSRAM `esp_flash_write` copies 32 B per cache-off window (a full image 17.9 s instead of 12.6 s). Any new flash writer needs an internal buffer too.
- Not `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY` with `EXT_RAM_BSS_ATTR`: it turns `CONFIG_SPIRAM_IGNORE_NOTFOUND` off, which makes the WiFi TX buffers static (16 of ~1.6 KB, internal) and moves the lwIP and WiFi `.bss` to PSRAM.
- Keep it that way: no second allocator, no `esp_tls`/mbedTLS option that pins buffers internal.
- Every outbound HTTPS session goes through `net/Update` `open()` and logs `heap tls open` / `tls up (session low N)`, plus one `update: <step> <host> status|failed ...` line per hop (esp, mbedTLS, errno, ms; steps `iris|motus lookup|sig|image`); `open()` tries a failed connection once more after `cfg::kGhRetryPauseMs` (never a memory failure, a refused redirect or an HTTP status: `updapi::retryOpen`), the first client cleaned up first; a failure that is an allocation (`updapi::tlsNoMemory` or its own task's `tlsmem::taskFails()` grew; `fails()` is the total, for the console) reports `tlsmem`, never `net`.
- A task that touches flash (writes, and reads too: an NVS get, LittleFS, `esp_partition_read`; each turns the cache off, and with it PSRAM; `oac_gh`, `oac_rfw`, guide, focus, optics, the NVS savers) keeps an internal stack; a PSRAM stack (`xTaskCreatePinnedToCoreWithCaps`) only for a task that never does.
- A TLS session puts ~40 KB of short-lived blocks in PSRAM: the session RAW buffer's one 4.9 MB block must still fit, so keep long-lived PSRAM allocations small.
- A new internal-RAM user of more than a few KB states its size and is checked against the boot log's `heap tasks up` / `cam ready` lines and the self-test's `tls.github` margin.
- The SD driver's bounce for PSRAM buffers is one fixed 2 KB internal DMA block (`hw/Sd` `bounce`, the host's `dma_aligned_buffer`): never a malloc per transfer (up to 8 KB each, competing with WiFi's TX buffers; bench t02d cut downloads).
- A cut download logs `heap download cut: <name>: <card read|send> failed, errno <n>, <bytes> sent`.
- The camera init needs an internal DMA buffer (~30 KB for RAW, 16 KB for the live view). The **RAW DMA reserve** (`core/MemBudget DmaReserve`, `hw/Mem` `reserve*`, `heap reserve ...` log lines) is that block: one block, taken first in `setup()`, never freed.
- Reserve, camera: every init, RAW (`hw/Session` `initRaw`) or live view (`hw/Cam` `startCamera`), hands the block to the driver (`mem::reserveCamera`, `esp_camera_oac_dma_buffer`; log `heap reserve camera <bytes>`), the deinit hands it back. None (boot found no block, or a re-stack has it) is logged, and the driver's own malloc either finds a block or the init fails `lowmem`. A 16 KB buffer of the live view's own beside the idle block left 1-3 KB of DMA-capable RAM and starved the card's bounce buffer and lwIP's sends (t02).
- Reserve, re-stack: the card buffer (`hw/Session` `stackRun`, `mem::reserveIfShort`) uses the block in place only when no DMA block of its own is free. The re-stack's refusal check counts it (`refusal(..., true)`).
- Until m32 t04 the block was lent to the heap for each outbound HTTPS session, with the live view down. It could not be protected: the heap hooks showed the access point's start (hostapd state, beacon buffers), mDNS (its 4 KB task stack, queue, timer), event handler nodes and newlib's `dtoa` lists allocated in it by other tasks during a session, each kept for the uptime, and the camera stayed Failed `reserve` until a reboot. Never lend it again.
- The heap-hook walk that named them: `CONFIG_HEAP_USE_HOOKS`, `esp_heap_trace_alloc_hook` recording address, size, task and backtrace for the block's range.
- The RTC heap (the `largest` ~7.6 KB) is internal but not DMA: watch `DMA` in the `heap` lines.

### Photos in the session RAW mode

- Every photo Iris keeps (session frames and stacks, single shots included: a single shot is a session of one frame; dark runs and masters) uses the session RAW mode by default in the code, never a setting: hardware 2x2 binned ISP RAW set B, 1280x948, 8-bit (ruling 2026-12-09; `hw/Session` `kB2`, `setupBin2`, FITS `OACMODE` `b2ispB`).
- A full-resolution mode, when added, is its own mode key.
- The Frame loop and plate solve keep the full 2560x1920 SNR RAW frame (`kFull`, `setupRaw`; they keep no photo), the guide loop at the finder its 1280x960 centre window at full resolution (`kGuideWin`, v0.22: two 1.2 MB buffers, cadence = exposure; a window that does not start falls back to `kFull` for that loop).
- The frame size and quality in `/api/cam` are the live view's only.
- A limit that keeps a photo below the sensor's 2592x1944 / 10 bits is reported, never silent (`docs/architecture.md` "Photo rule").

### One master pick (camera temperature sensor)

- Every subtraction uses `core/Session` `pickMaster` (own `t<C>` step, else the nearest within 10 C, the colder on a tie, else `notemp`, else none; it asks `have(name)` for at most 6 names, no directory listing): the camera task's calibration and the stack (picked once, at the run's start), a re-stack, the status `used` and `/api/files` `darkFile`.
- Create dark frames (`darkTodo`, the step read at the batch's start), `masterOf` (the run text's `master=` line) and the self-test ask for their own step's exact `darkName`, never `pickMaster` (a neighbour step's master must not count as made).
- A dark run's master is keyed by the median of its readings (`tempStats`), named at the stack's end through the existing `.part` swap; the frame-count replace rule is per step file.
- With the sensor Off (or no reading) every key is `notemp` and every path is the one from before the sensor: keep it so.

### Imaging sessions own the camera and the card while they run

- `hw/Session` runs the exposures inside the camera task (deinit, RAW re-init, back to the live view setup), writes through `sd::job` (the SD task runs it) and stacks in its own task; autofocus, camera settings, live view, format and updates are refused or wait (`session::busy()`); a new stop path for imaging goes through `POST /api/cam/session {"stop":true}`.
- A mount STOP does not end a session (only Cancel, an error or the guider's polar-nudge halt, `session::stop(..., "nudge")`); a sky test session also ends when tracking is lost (`hw/Bench` stops it, `session::stop(true, "tracking")`).
- A binned run takes two 1.2 MB RAW frame buffers (plus a 1.2 MB copy it saves from, so a slow card save never holds a driver buffer); the Frame loop and solve exposure take the full 4.9 MB RAW frame buffer, which needs one free PSRAM block (the guide loop two 1.2 MB ones, its 4.9 MB fallback the one): keep long-lived PSRAM allocations small.
- A re-stack takes binned runs only (`oldrun` for an older one, nothing written to it).
- The Frame loop (`hw/Frame`) is the guide loop's job with `frame`, so it owns the camera the same way: a session (a single shot too), solve, autofocus, dark run or calibration refuses its start, a Live request ends it, a STOP does not; its PSRAM (two previews, ~430 KB over the guide loop) is freed when it ends.

### A Moon run (m23) is never guided, has no sky meter and drops bad frames

- `SessionMode::Moon`: the exposure comes only from the meter (1..256 lines at x1, `core/Moon`), nothing reaches the card before the disc check passes (`nomoon`, `moonedge`, `moonbig` fail the run like a stop while metering), and every saved frame is aligned on the disc (`stackEvenShift`): a frame without the whole disc is dropped before its save, 10 in a row end the run `moonlost`.
- No `calibFrame`, master, stack rule, sky meter, dither or nudge.
- It stays a light session for `session::lightImaging()` (jobs banner, finder busy rule, Keep centred) but `unguidedImaging()` (bench or Moon) keeps `hw/Guide` from guiding it.
- A re-stack reads `mode=moon` from the text head.
- `sessionExpText` prints 5 decimals below 10 ms only; every value from 10 ms keeps its bytes.

### The sky meter is a quiet solve job (m18)

- At the end of a light session `hw/Session skyMeasure` hands the last frames' stars to the solve task (`solve::sky`, `Kind::Sky`: `st` untouched, the stack task waits on `skySem`, all tries together at most `cfg::kSkyMaxMs`, 30 s), so `solve::busy()` is true for a few seconds (up to 30 s) at each light session's end and a phone solve then answers busy; a mount STOP ends it as `nosolve`.
- It never fails the stack: any failure writes `SKYERR` and the stack runs as before.
- `core/Photometry` measures at the solved catalog positions (the finder's 30 are mostly saturated), so its star list must carry every projected star; the `sky:` text line is what a re-stack copies (`core/Sky skyLine`).

### Measure sky is a Zenith solve job that keeps no frame (m27)

- `hw/Solve` `runZenith` (core/Zenith `zenithRun`): the zenith GoTo (`gotoAim` with `zenithGate`, core `zenithMoveGate`, which allows the start from idle but not a Motus STOP since the run began; the RA ring check first), one frame from `session::skyShot` through the camera task (the solve exposure's hand-over with `Exposure::sky`; the light session's master pick, prep and k fit, calibrated in memory; no master: `nodark`, refused in `aim()` before any move, `skyShot`'s own check a backstop; its luminance buffer comes back with `exposureDone` and a stop never gives up a frame the camera task took), `runSky` inline (never `sky()`, which would answer busy to its own job; `skyUntil` is the 30 s budget), the `SKY.txt` line (the night's, through `sd::job`), then the return GoTo and Iris's Centre, or Go home.
- Nothing of the frame reaches the card: no file, pointing or DATE-OBS (a zenith frame's pointing and time give the site away).
- Its GoTos are Iris's own (`ownArrival`), each waiting 180 s.
- Idle after the zenith GoTo: within 1° of the zenith (`zenithIdleArrival`) no frame (`notrack`) and the return runs with `zenithGate`/`before=-1`, no Centre while idle; farther it is a STOP.
- A STOP, a client's move or the lapsed lease ends it where the mount is.

### The load check runs on Motus; one place in Iris reads its results (m20)

- `Kind::Check` only gates (`zenithGate`), starts (`:XKS`) and waits; always leased, and `GET /api/mount/check` renews the lease (it carries no run number). Align runs the same check after the return home when NVS `mntauto` is on; it never fails the alignment, and the polar status stays at `return`.
- `mcTake`, in the solve task between jobs, reads `:XKR#` and records a run whose `seq` is new: ours, the LCD's (an `:XU#` state 3 that ended asks for a read), a stopped one. The first `seq` after Iris's or Motus's boot is only noted, never logged again.
- Motus judges the load against its own baseline. Iris adds the belt tension (with the newest guiding calibration's DEC backlash), the binding spots, and the `MOUNT.txt` line.
- The baseline's means have one owner, Motus's rows `raloadf` ... `decloadr` (`:XCL50#`-`:XCL53#`), read after each run and save and every 10 s while a page looks. NVS `mntbase` adds the profiles, the backlash and the time, and counts only while the rows are the ones it was saved beside (`loadBaseHolds`).
- A Motus without `:XK` (`#`, or silent twice) is not asked again until `pointingMotusReset`: a silent command costs the arbiter a whole reply cap.
- The list of runs lives in PSRAM and starts from the newest 30 nights' `MOUNT.txt`. A night that holds nothing else is not listed on Images (`net/Files onlyLoadLog`).
- A save (`:XKB#`) means the run at the POST (`mcBaseSeq`): refused (`baseErr`) when a newer one is read or the mount moves, and at the POST (`norun`) for a run from before Iris's boot, which the page never got, or one Motus would not take (core `loadSavable`).

### A plate solve holds the camera for its exposure

- `hw/Solve` asks the camera task for one RAW frame (`session::snapStars`, live view restored on every path); sessions and autofocus are refused while it runs and it is refused while they run (a `"source":"session"` solve only reads the session's last stars).
- Its LX200 commands go one at a time through `solve::nextCommand` in the loop (replies by `Poll::Solve`, a reply cap ends in `solve::noReply`); a new one needs its `ReplyShape` row.
- Every STOP (`Arbiter::stops` changes) ends a solve or polar run; a new stop path must call `solve::stop()`.
- A run started with `"lease":true` (solve, autofocus) stops when no GET of its status came for `cfg::kRunLeaseMs` (`solve::tick`/`autofocus::tick` in the loop): a page that holds a lease polls GET (pushes do not renew it); only the phone that started the run renews it (`?run=<n>`, other phones do not).
- The automatic alignment (`Align` in `hw/Solve`, v0.20) moves the mount itself: a fresh `:XU#` (`core/Solve` `alignMoveGate`, `altAzGate`) must show it still tracking and no client move or STOP since the start (`Arbiter::interventions`) before every one of its moves and before `:XHS`; an LCD STOP (tracking off) ends it `trackoff`.
- A new move in that run needs the gate.
- Motus's STOP count (`:XU#` field 19; `core/XnPoller MotusStops`, the `:Q#` the arbiter wrote left out) is the LCD STOP's sure sign: every `:XU#` a job reads (`readXu`) that shows it above the job's start ends its gates and move waits (`motusStopped`), even when a move of ours overrode the STOP and tracking reads on again.
- Older Motus builds send none.

### The Motus LCD has priority (m15)

- `:XU#` field 21 (`XuMotors::lcd`, `lxXuLcd`; absent = 0) is 1 while a move the LCD started runs, and field 22 (`XuMotors::lcdn`, 0..255 wrapping, absent = -1) counts the LCD-move starts: `main.cpp` feeds it to core `LcdStarts` (`hw/Solve::noteLcdStarts`), a job snapshots the count at its start (`runLcd`, as `runStops`) and every `:XU#` it reads compares (`lcdTaken`: flag now, or a start counted since), so an LCD step that began and ended between two polls (our silent `:hF#`/`:MAL` dropped) still ends the run.
- Every Iris run that moves the mount then ends with the reason `"lcd"`: `altAzGate`, `alignMoveGate` (also before `:XHS`) and `frameNudgeGate` return it, `waitStill` returns it, `gotoAim` maps `:MS#`'s `1LCD in use#`, and a refused `:MXr`/`:MXd`/`:XCM` reads `:XU#` once (`lxRefusalReason`).
- `halt("lcd")` sends no `:Q#` (`lxHaltOwed`): the move is the LCD's and a `:Q#` would stop it.
- Guiding: `guideXuMount` maps the flag to `XuMount::Lcd`, `main.cpp` hands `Lcd` also for a changed count, and `GuideAuto` pauses on it even during the guider's own nudge (a nudge ending `"lcd"` does not stop the run; the pause does; resume after the settle time); a calibration running then ends `"lcd"`.
- The arbiter needs nothing: `1LCD in use#` is a `GotoReply` that ends on `#`, the silent refusals are `Shape::None`, and `drop()` writes only the directional `:Qx#`, `:XSM0#`, a hold run's `:XSQ2#`/`:XSQ4#` and `:FQ#` (every STOP acts on Motus), never an escalation to `:Qa#`/`:Q#` because of an LCD move.
- A new Iris move must read fields 21 and 22 in its gate and end `"lcd"`, never `:Q#`.

### Centre on target and the nudges move the mount from Iris (v0.21)

- They are `hw/Solve` jobs (every STOP ends them); before every Centre GoTo a fresh `:XU#` passes `alignMoveGate` (tracking, no client move or STOP since the start) and before a nudge `frameNudgeGate` (idle or tracking); both call `guide::yieldNow()` (a Pause also when no run is going) before and after the move.
- A Centre GoTo is in the mount's own coordinates (`core/Frame centreAim`), never a Sync.
- The automatic Centre after a GoTo (Slewing -> Tracking in `:XU#`, or a client GoTo shorter than one poll: the `:XU#` last target changed between two Tracking polls with one accepted client `:MS#` (`Arbiter::gotos`) as the only intervention, `core/Frame GotoWatch`; a Sync changes the target with none and must never start one) runs with no lease and never for Iris's own GoTos (a Centre round: `core centreOwnArrival`, the arrival's target is the Centre's last aim).
- Another GoTo ending while a Centre runs ends that Centre and starts the automatic one once the solve task is free (`core ArrivalWait`).

### Camera task owns the sensor

- Only `hw/Cam`'s task calls `esp_camera_*` and `sensor_t` functions; handlers leave requests for it.
- There is no capture path: a single shot is a session of one frame (camera button, count 1); autofocus gets its frames only through `cam::grabJpeg` (a PSRAM copy the camera task hands over).

### WebSocket control frames are ours

- `/ws` is registered with `handle_ws_control_frames`: the server no longer answers PING/CLOSE, `net/Ws` does, and any frame (pong included) stamps the slot.
- The loop pings every `kWsPingMs` and kicks a client silent for `kWsPongTimeoutMs` (arbiter disconnect once, then shutdown frees the slot).

### Status pushes are opt-in and binary

- A `/ws` text frame starting with `{` is a push subscription (`core/Push`), never LX200; pushes are binary frames, built in the httpd task by `http::pushBody` from the same `statusBody()` the GET route uses (a new pushed topic: a name in `core/Push`, a case there, its module in `app/push.js` users), one frame per work item, never ahead of a queued reply, each send capped at `cfg::kWsPushSendMs` (never the server's 1 s: another client's STOP waits behind it).
- Never push to a socket that did not subscribe: a page from before pushes reads every frame as LX200 bytes.
- `mnt` (the mount state: the `:XU#` poll's reply, `:GR#`/`:GD#`, the reply's age) is a heartbeat (`push::keepMs`: every round even unchanged; its `age` is left out of the change hash), pushed at once after each reply pair (`ws::pushNow`); the page stops its own mount polls while it comes (and polls again 5 s after it stops).

### Iris's own commands

- They go as client 0 only while the arbiter is idle, one at a time, STOP first; `main.cpp`'s `Poll` kind routes each reply back (a new Iris command needs one).
- The `:XN` polls (`:XNF` fast only while the focus moves or just after an LCD order) and the one `:XU#` poll.
- `:GR#`/`:GD#` after each answered `:XU#` while a page subscribes to `mnt` or guiding runs or calibrates (`XnPoller::nextPos`; the guider's cos(DEC) rescale reads the DEC).
- Guide pulses (`:Mg`).
- The plate solver's `:GR`/`:GD`/`:Sr`/`:Sd`/`:CM`/`:XHS`/`:XCA0`/`:GX`/`:XGT`/`:MXr`/`:MAL`/`:MAZ` (also the guider's polar nudge, run by the solve task, with `:XGL#`/`:Gt#`).
- The automatic alignment's `:hF#`/`:XCA1#`/`:MXd` (v0.20).
- Centre on target's `:Gr#`/`:Gd#`/`:Sr`/`:Sd`/`:MS#` and the Frame page's nudge `:XCM0`/`:XCM1` (v0.21, solve task, `Poll::Solve`).
- `:XNZ#` after a client zeroed the focus (fire and forget, `Poll::Other`; Motus's Focus home flag).
- `:XNP<n>#` (the focus half steps per mm for the LCD's Focus sizes: at boot, on a Focus card change and once Motus answers after a lost `:XU#`; fire and forget, only to a Motus whose `:XU#` has the lock field, as `:XNZ#`).
- `:XNC` (only to a Motus with `:XU#` field 20; the update channel each second, `Poll::C`: its reply carries the LCD's channel pick and saved-network join).
- `:XNS` (the saved list in turn while Motus's `:XU#` field 20 is not its tag; `XnPoller::nextNets`, also only to a Motus with that field).
- The USB console's `wifi own` (`:XCS4,<v>#`, `Poll::Console`).
- The SNTP clock set (`:GG#`, `:SC`, `:SL`; `core/ClockSync`, once per Motus boot: Iris's own, or a Motus reset with Iris up seen as `:XU` date and time unset after set (`observeXu`, which also forgets the old boot's client clock commands); never over a clock a client or the LCD set, nor under a Sync; not while the mount tracks or moves).
- `:Gg#` then `:Gt#` (`core/ClockSync SiteRead`, `Poll::Site`: the site longitude for the night rule and the latitude for the images' site, trusted only while `:XU#` field 16 says a site is set since Motus's boot; read when that flag comes on, after a client's `:Sg` or `:St`, when Motus answers after a lost `:XU#` or resets (`ClockSync::observeXu`) and every `cfg::kSiteRecheckMs` (an LCD edit), each read only with no client command and no motion Motus reports (guiding, a session or a download do not hold it); published through `net/NetView`; a dark batch keeps its first pair's site and night, `SessionStart::nightUtc`).
- A polar run ending for its own reason writes `:Q#` at once from the loop (`solve::takeStop`; it also halts the focus, as every `:Q#`): a STOP never waits for the idle gate.

### The loop never waits for the guider's mutex

- `hw/Guide`: the guide task holding the mutex can be preempted by the camera task. So `guide::running()` is a flag, `stop()` is left for the next holder, `ask()`/`confirm()` only try it and `guide::settle()` (every pass) hands over a pulse answer held back.

### One `:XU#` sender

- Only `XnPoller::nextUi` sends `:XU#` (every second; the update gate's `MotusMotion`).
- A module that needs the mount state newer than its own trigger (guide pulse, clock push, polar RA turn) waits for it (`xuWanted` in `main.cpp`, `XnPoller::uiNow` sends the poll at once) and gets the reply of the poll that went out after it asked; never add a second `:XU#` sender.

### Prime gate (one controlling phone, m12)

- A watcher (a page whose `X-OAC-Id` / `/ws?id=` is not the stored prime, while one is stored) reads and STOPs only.
- A new state-changing route goes through `http::controlAllowed` (`readPost` does it; an upload route that skips `readPost` calls it); a route every phone may use goes into `prime::openPost`, a new STOP fan-out body into `prime::stopOnly`.
- A new WebSocket command is refused to watchers unless it is on `prime::watchCmd`'s read list (its test walks every `ReplyShape` row: a new row is classified there).
- A GET that starts work, takes a resource or renews a lease asks `http::controlGet` (a tool, no `Origin`: only with `X-OAC-Tool: 1`; a navigation or `<img>` GET carries no `Origin` either).
- No body, push, log or console line gives the stored id.
- The arbiter's watcher refusal runs before `watch_`: a refused command leaves no trace.

### `:XN` is Iris's

- Clients are refused `:XN…`; Iris sends its own polls only between client commands.

### A STOP stops guiding, a move pauses it; automatic guiding brings it back

- Any client `:Q...`, GoTo, park, home, jog, manual slew, step move or `:MT0#` ends a guiding run at submit (`Arbiter::setWatch` -> `core/Guide guideCmdOf` -> `guide::command`, which never waits for the mutex) and drops Iris's queued pulses (`Arbiter::dropMotionOf(0)`); a new way to move the mount must reach `guideCmdOf` (an `isMotion` row does) and gets the Pause class unless it is a STOP, park, home or tracking off.
- `core/Guide GuideAuto` (in the guide task; no phone needed) then resumes a Pause after the settle time once an `:XU#` whose poll went out after the move shows Tracking, and a stop class only once tracking is on again; every `:XU#` reply reaches it (`guide::mountState`), so the LCD's moves and STOP count too, and a poll sent during the guider's own polar nudge does not.
- A failed run is not restarted until something interrupts it (never a sensor re-init per tick).
- Pulses go only after an `:XU#` answer says Tracking, as Iris's own commands between client commands; the guide loop is a session job (`session::startLoop`), so the camera interlocks hold for it, but the finder's automatic loop never blocks the user's other work: a live view request claims the camera (`cam::liveHeld`), and a solve (Align, polar), autofocus or update preempts it (`guide::autoLoop`: their refusals and the update gates leave it out, the guide task pauses it `busy`, then settles).
- A new camera job that the user starts must do the same.
- One calibration per camera position (eyepiece, finder: the active optics preset's), rescaled at use within a position (`guideCalAt`, the solve offer's 30 % rule); the optics refuse a scale or position change during a calibration.

### Dithering moves the setpoint, never sends its own pulse

- A session's dither (`Guider::ditherNext`) rides on the next frame's correction pulse, so the Tracking-only, STOP, pause and DEC take-up rules hold for it; the first settled frame after it becomes the reference as measured, and the drift fit starts a new segment there (`DriftFit::cut`), so neither the jump rule nor the drift fit sees the move, short or not.
- `hw/Session` drops the frames that began before the move settled.
- A new dither source must go the same way.

### Guide-pulse backlash is Iris's

- `core/Guide guideDecTakeUp` adds the calibrated DEC backlash to a DEC pulse that reverses the last one; Motus never lengthens a pulse (its own backlash model only books the guide steps).
- A second compensation on either side would double it.

### Focus is Iris's

- With `kFocusOnIris` the arbiter's `LocalResponder` answers every `:F...`, `:MXf` and `:XCM3,...` (micrometres, v0.20) (effect at submit, reply in the client's order) and `:Q#` stops the focus; they never reach Motus.
- The motor state is shared by the esp_timer, loop, httpd and autofocus tasks under one mutex (`hw/Focus`); NVS writes only in its task.

### Every focus STOP ends autofocus

- The LX200 halts (`:Q#`, `:FQ#`) reach it through `main.cpp`'s `LxFocus` (the motor as the local responder sees it: its `stop()` also calls `autofocus::stop()`; the arbiter has one responder slot), the LCD's `:XNF` S order and `POST /api/focus {"stop":true}` call `autofocus::stop()`; a new stop path must too.
- The autofocus task moves the motor only through its `command()` (under its mutex, refused after a stop) and blocks only in its own task (`focus::waitStopped`, `cam::grabJpeg`).

### A client's runs end with it

- The arbiter stops a client's jog (`:Qx#` for each direction whose `:Mx#` it sent last), the axis of its `:XSX`/`:XSY` manual slew (`:Qe#` RA, `:Qn#` DEC; forgotten once a jog, `:hF#`, `:hP#` or `:MXr`/`:MXd` ended it in the firmware), the manual mode its `:XSM1#` armed last (`:XSM0#`, unless another client still owns a manual slew), its AZ/ALT hold run (`:XCR`, stopped with the silent `:XSQ<id>#`, v0.20; `:XSQ2#`/`:XSQ4#` are STOP class for their client: written at once, a queued `:XCR` of that client is answered `0#`; another client's release of the run is dropped, the same phone reconnected on another slot counts as its owner: `Arbiter::setIdentity`) and its `:F+#`/`:F-#` focus run when it disconnects, is kicked or overflows; all go through `Arbiter::drop`.
- A new way to start a continuous run must be tracked there too.

### A controller update owns the controller UART

- After its `:XNB#` (or for a recovery install, only when Motus answers neither `:XNV#` nor `:GVP#`: an app without the loader gets `noloader`, never a blind takeover) `hw/MotusUpdate` owns the UART (`MotusUart::own`): `write()`/`read()` do nothing (a STOP `:Q...` still goes out), the arbiter is offline (every client command answered with a refusal, nothing queued), Iris's polls wait, and only the update's task talks to the loader.
- Its LX200 commands (`:XCN#`, `:XCL`, `:XNB#`, `:XNV#`, `:GVP#`) go through the loop as `Poll::Fw`.
- The mount gate stays shut (no Iris reboot), and card formats wait (`motusfw::busy()`).
- Clients never reach the loader: `:XN` is refused to them and bytes outside printable ASCII never pass the framer or the arbiter.

### The card's tree is the SD check's, and Iris writes only to a card that is its own

- At every mount `core/SdCheck` runs before anything else sees the card.
- A card without the marker `/OAC/LAYOUT` is scanned: only what Iris makes may be under `/OAC` (`NIGHTS/<night>/{STACKED/<run>.jpg, RAWS/<run>/, DARKRUNS/<run>/, SKY.txt, MOUNT.txt}`, `DARKS/*.fits|*.txt`, `DARKS/RUNS/<run>/`, files in `CATALOG`, `FIRMWARE`, `BACKUP`, `LOGS`, `boot-check.txt`, `*.part`; files outside `/OAC` are never looked at).
- Anything else, or a folder it cannot read, makes the layout unknown: nothing is written, not even the folders or `boot-check.txt`; `sd::writable()` stays false (`sd::layoutUnknown()`) while `sd::mounted()` stays true, so reads go on (solves, catalogs, lists, downloads, backups, the Motus image) and every writer (sessions, re-stack, darks, catalog builds and uploads, Motus update downloads and backups, deletes) asks `sd::writable()` and refuses with `"layout"` (`sd::cardError()` / `cardErrorJson()`; a new writer does the same, a new reader asks `mounted()` and says `"nocard"`).
- The phone offers Format or Use anyway (`POST /api/sd/layout`: `sdcheck::check(..., true)` writes the marker first, then checks the card as Iris's; a marker that cannot be written leaves it unknown and shows `"error":"marker"`).
- The unknown entries stay untouched and are never listed.
- An empty card, or one holding only Iris's files, gets the marker at once.
- A new file or folder Iris writes under `/OAC` goes into the scan's list (`scan`/`scanNight`) in the same change, or a card that holds one and lost its marker reads as "unknown".
- No renames at mount (no migration of older layouts, decision 2026-12-07): the check makes the expected folders (`/OAC`, `NIGHTS`, `DARKS`, `CATALOG`, `FIRMWARE`, `BACKUP`, `LOGS`), puts back a whole master's `.part` whose master is gone (`restoreMasters`), removes `*.part` in `CATALOG`, `DARKS`, `FIRMWARE`, `BACKUP` and the cut stack's `.part` files in a night's run folders and `DARKS/RUNS`' (never in `/OAC` itself; a run's stack part that is the only copy after a failed swap is put back instead), finishes or undoes the catalog swap and lists unfinished runs; a new temp file must end in `.part`.
- Images live only under `/OAC/NIGHTS/<night>/` (`STACKED/<base>.jpg` the stacked JPEGs only, `RAWS/<base>/` a session's frames, stack FITS and text, the folder named as its JPEG, an older Iris's `DARKRUNS/<base>/`; a single shot is a session `..._n1_<ts>`, no SHOTS folder (one on a card is a stranger for the layout check); names from `core/Nights`, UTC) and `/OAC/DARKS` (the masters, and `RUNS/<base>/` a dark run with its JPEG inside, v0.22; `nights::runDir("", DarkRuns, ...)`; a night's `DARKRUNS` is only read, listed, deleted and re-stacked, never written).
- A run's JPEG path comes only from `nights::stackJpg` (writers, readers, the busy rule, delete).
- It never deletes user data and never formats on its own.
- A night starts at 10:00 local solar time at the site Motus stores (`nights::nightOf`, `cfg::kNightSwitchBeforeNoonH`; noon UTC while no site is set since Motus's boot), decided once at a session's start (`SessionStart::site`, filled by `session::start`), so every new name that a night holds carries its full UTC time; old names with HHMMSS heads were filed noon to noon UTC, which is how `runDate` and `orderKey` read them.
- A run folder is `<target>_<exp>s_x<gain>_n<count>_<yyyymmddhhmmss>` (`NT` with no target, `auto<exp>s` for Auto, `DARK` for a dark run, `S<nnnn>` instead of the time with no clock), its files `<name>_001.fits` (999 at most), `<name>.fits`, `<name>.jpg`, `<name>.txt`: only through `nights::runFile` (writers and readers), which gives an old-form folder (`<HHMMSS|Snnnn>[_<target>]_...`) its old names (`0001.fits`, `stack.*`, `session.txt`).
- Every parser takes both forms by the end of the name (`nights::parseLeaf`, tail first), and a user target `NT` is refused (`targetOk`).

### The catalog is data with its own licence

- `stars.bin` (Tycho-2, CC BY-NC 3.0 IGO) is never committed, attached to a release or otherwise shipped: the phone page builds it (`app/catwork.js`, which must stay byte-identical to `tools/make_catalog.py`: change both together, raise its `FORMAT` and regenerate `tycho_fixture.inc` with `tools/make_tycho_fixture.py`), or the user uploads or copies a PC-built one.
- `objects.bin` (OpenNGC, CC BY-SA 4.0) is handled the same way: built on the phone page from the pinned release (`app/catwork.js`, byte-identical to `tools/make_objects.py`; change both and rerun `make_objects.py --fixture`), never committed (test fixtures are made-up rows), and every read walks its records with bounds checked (a card-reader copy is checked nowhere else).
- `stars.ids` (the Tycho IDs, one per `stars.bin` record) is Tycho-2 data too: written by the same build and uploaded after its `stars.bin`, removed by any `stars.bin` swap, used only while its count matches.
- The IAU proper names (`core/StarNames.inc`) are facts that ship, with the WGSN credit.
- Every catalog write goes through `hw/Catalog` (`.part`, size and header checked, then the swap).
- Sessions, re-stacks, solves, firmware installs and formats are refused during an upload (`catalog::uploading()`); a new heavy card writer must be in its `gate()`.

### Custom builds update over USB only

- `kIrisOfficial` (`core/Version.hpp`, `OAC_RELEASE`) gates every WiFi install path (`net/Update` upload, GitHub install, `/update`); a new install path checks it too.
- The update channel (`update::channel()`) drives every release lookup, Motus's included.

### The console is the page's twin

- `net/Console` calls the same start functions as the HTTP handlers (`update::consoleStart`, `motusfw::startJob`, `motusfw::startAll`, `wifi::upNet`/`putNet`/`removeNet`); never a second install path, never a password printed (the console scrubs its line buffer after each line).
- `ping` is one esp_ping session whose callbacks only count and queue; the loop prints.
