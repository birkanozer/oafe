# Brief R: RAW init must not fail on an aged internal heap (opus, high)

Repo `<repo>`, branch `feature/link-perf` (already checked out; do NOT switch branches or commit).
Read first: `CLAUDE.md` (root), `firmware/link/CLAUDE.md` (esp. "Internal RAM and TLS", "Imaging sessions own the
camera"), `plans/archive/link-perf/design.md`.

## Problem (measured on the board, Link 0.21.0-beta.3)
- `hw/Session.cpp` `initRaw()` (esp32-camera, PIXFORMAT_GRAYSCALE, FRAMESIZE_QSXGA, fb in PSRAM, fb_count 1) needs a
  ~30 KB contiguous **internal DMA** block (prebuilt sdkconfig `CONFIG_CAMERA_DMA_BUFFER_SIZE_MAX=32768`,
  `CONFIG_CAMERA_PSRAM_DMA` off; the S3 ll_cam picks 6 lines x 2560 B per half buffer = 30720 B, plus descriptors).
- Boot log: `heap tasks up: internal free 116400 largest 73716`; `heap cam ready: internal free 66688 largest 31732`;
  after the first outbound HTTPS (`oafe_gh`, background release check) `heap tls open: free 34604 largest 18420`,
  `heap tls up (session low 16416): free 35072 largest 13300`; afterwards steady state
  `internal free ~59000 largest 17396 min 16316`.
- Then `guide loop RAW init failed: internal free 76916 largest 21492 DMA 21492` (after `esp_camera_deinit()` of the
  live view) -> Frame view / sessions / solves report `lowmem`. Right after a reboot it works.

## Goal
After any amount of uptime (several outbound TLS sessions, httpd traffic, downloads), RAW init still finds its block,
and outbound TLS still gets its memory (`TLS alloc fails 0`).

## What to do
1. Find what the first outbound session leaves behind in internal RAM (net/Update, net/TlsMem, net/Outbound, Sntp,
   DNS, lwIP): long-lived allocations made during/after it that land in the big internal block. Check whether
   `cfg::kTlsPsramFrom` (256) can go lower, or whether something else (e.g. task stacks created on demand like
   `oafe_gh` 12 KB internal, its HTTPClient objects) is the fragmenter. Fix what you can at the source.
2. Add a **RAW DMA reserve**: one internal DMA block, sized to what the RAW init actually allocates (state how you
   sized it), taken at boot early in `setup()` (before WiFi/httpd/tasks fragment the heap; decide exactly where), freed
   immediately before every `initRaw()` call (session, guide/Frame loop, solve: all in `hw/Session.cpp`, run in the
   camera task) and taken back right after the RAW camera is deinitialised. Also release it while an outbound TLS
   session needs internal RAM (net/Update `open()` path, Planes stays off) and re-take after, best effort: if
   re-taking fails, log it with `mem::log` and carry on (the RAW init then tries as today). Put the logic in
   `hw/Mem` (it already wraps heap_caps) with any pure decision in `core/` + a GoogleTest if there is one worth testing.
   Thread safety: the camera task and the `oafe_gh` task may both touch it; guard it.
3. Move the `stack` task stack (`hw/Session.cpp` `kStackStack`, 8 KB) and the autofocus task stack
   (`hw/Autofocus.cpp`, 8 KB) to PSRAM with `xTaskCreatePinnedToCoreWithCaps` (as `net/Files.cpp` does) **only after
   checking** they never write flash or NVS (Preferences, nvs_*, LittleFS, esp_partition, Update) directly or via
   anything they call; if one does, leave it and say why. Note the freed internal bytes.
4. Keep the `mem::log` lines meaningful: log the reserve's take/release so the bench can see it.

## Constraints
- Code + native tests only. Do NOT build the esp32 firmware, do NOT open COM8, do NOT send HTTP to the board
  (an imaging batch is running on it). The main loop builds and flashes.
- Native tests: from `firmware/link/`, `PATH=../../.tools/mingw64/bin:$PATH ../../.venv/Scripts/pio.exe test -e native`
  (must stay green, -Werror). Another agent edits `app/ui.js`, `src/net/Files.cpp`, `src/net/Http.cpp`; don't touch
  those. Use Edit (not whole-file Write) on `include/BridgeConfig.hpp` if you add constants there.
- clang-format style of the file you edit; comments in the repo's prose style; ponytail: smallest change that fully
  solves it. No new dependencies.
- Do not commit. Do not spawn subagents.

## Report (<= 15 lines) to `plans/archive/link-perf/report-ram.md` and as your final message
What the fragmenter is (evidence), what you changed (files), reserve size and why, stacks moved and bytes freed,
native test result line, risks / what the bench must check.
