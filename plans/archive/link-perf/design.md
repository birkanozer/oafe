# Link responsiveness and RAM (v0.21 follow-up)

Measured on the bench 2026-12-07 (Link 0.21.0-beta.3 official, home WiFi, -40 dBm), details in `progress.md`:

1. **WebSocket drops on page bursts.** A held `/ws` plus 8 parallel GETs: the WebSocket is closed ~1 s later; 3 in
   parallel: it survives. `kHttpMaxSockets` is 5 with `lru_purge_enable`, and a WebSocket that only receives pushes
   is the least recently used session. The Camera page fires ~7 requests on open: the page shows "not connected" for
   ~3 s and its link-gated items vanish and come back.
2. **Frame view / sessions / solves fail with `lowmem` after uptime.** `initRaw()` (grayscale QSXGA) makes the
   esp32-camera driver allocate a ~30 KB contiguous internal DMA buffer (`CONFIG_CAMERA_DMA_BUFFER_SIZE_MAX` 32768,
   6 lines x 2560 x 2). After some uptime the largest internal block is 17-21 KB (31.7 KB right after boot).
3. **High, random latency.** Ping to the Link 10 ms - 1.2 s, average 180-345 ms, against 2 ms to the router from the same
   PC. With the camera off (`cam off`) the average halves. The live view camera runs all the time, even with no viewer:
   esp32-camera's `cam_task` (priority 23, core 0, the WiFi task's priority, above lwIP's 18) handles every frame.
4. **Downloads cut off.** `send_wait_timeout` is 1 s on every httpd socket; a download in `net/Files` stops at the
   first 1 s stall (stack.jpg: 15 KB then cut, ~2 KB/s).

## Changes

- **A. Page: at most 2 API requests in flight** (`app/ui.js` `fetchApi`, which `getJson`/`postJson` use): a small
  FIFO queue. The WebSocket plus two keep-alive sockets stay within the 5 sessions, with room for an image download.
- **B. The camera sleeps when nobody uses it.** The live view setup is started on demand (a :81 viewer, a capture,
  `grabJpeg`, a settings change that needs the sensor) and deinitialised after `cfg::kCamIdleOffMs` with no user
  (the same deinit as `cam off`). A RAW run (session, Frame/guide loop, solve, darks) leaves it off afterwards instead
  of re-initialising the live view. Frees ~50 KB internal RAM and the `cam_task` load while idle, so the RAW
  re-init finds its 30 KB block and WiFi/lwIP are not pre-empted by a camera nobody watches. `cam off` stays a hard off.
- **C. Task stacks in PSRAM** for tasks that never write flash or NVS (CLAUDE.md "Internal RAM and TLS"): `af`
  (autofocus, 8 KB) and `stack` (8 KB). Solve and Guide use `Preferences`: stay internal.
- **D. Downloads survive stalls.** `net/Files` `send()` sets a longer `SO_SNDTIMEO` (`cfg::kFileSendTimeoutS`) on its
  socket for the download and restores the 1 s afterwards; the httpd task's own sends keep the 1 s.

Not in this round: the photo resolution (the failure is internal contiguity, not PSRAM; the RAW DMA buffer depends on
the line width only through the 6-line split), a RAW DMA reserve block (only if B is not enough on an aged heap).

## Checks

Native tests and the gate; on the board: aged heap (several `update check` runs, page bursts, downloads), then a
Frame loop start and a session must not report `lowmem`, TLS `alloc fails 0`; wsburst 8 keeps the WebSocket; ping
with the page closed; a stack.jpg download completes.
