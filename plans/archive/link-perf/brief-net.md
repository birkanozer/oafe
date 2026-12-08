# Brief N: page request cap and sends that survive stalls (sonnet, high)

Repo `<repo>`, branch `feature/link-perf` (checked out; do NOT switch branches or commit).
Read first: `CLAUDE.md` (root), `firmware/link/CLAUDE.md` ("Bundler rule", "Threading rule", "Sockets"),
`plans/archive/link-perf/design.md` (changes A and D).

## A. Page: at most 2 API requests in flight (`app/ui.js` `fetchApi`)
Measured: a held `/ws` plus 8 parallel GETs -> the Link (httpd `kHttpMaxSockets` 5, `lru_purge_enable`) closes the
WebSocket ~1 s later; 3 parallel keep it. The Camera page fires ~7 requests on open.
1. Add a small FIFO limiter in `fetchApi` (used by `getJson`/`postJson`): at most 2 fetches in flight; the rest wait.
   Each queued request's 8 s timeout starts when it actually goes out (not while waiting).
2. Some requests must never wait behind slow GETs: a session stop (`POST /api/cam/session` with `{"stop":true}`) and
   any other stop/cancel POST the page sends (grep `stop: true`, `cancel` in `app/*.js`), and lease-renewing status
   GETs (the `?run=<n>` polls; `kRunLeaseMs` is 15 s on the Link). Give these a priority lane: they jump to the head
   of the queue (still counted). Keep it minimal: e.g. an optional `{prio:true}` in opts set by the few callers, or
   a URL/body test inside ui.js; choose the smaller, clearer one.
3. Also grep the page for other `fetch(` calls outside `fetchApi` (e.g. images, uploads in net.js, fresh.js) and
   decide per call whether it should go through the limiter; uploads of firmware must not hold a slot for minutes
   if that starves the page (say what you decided).
4. Bundler rule: only the import/export forms listed in firmware/link/CLAUDE.md. Run
   `python tools/check_app_text.py` and `python -m pytest firmware/link/tools/tests -q` (use `.venv/Scripts/python.exe`)
   from the repo root.

## D. Downloads and page sends survive a stall
`src/net/Http.cpp` sets `send_wait_timeout = 1` (and recv 1) on every httpd socket. Measured: a stack.jpg download via
`net/Files` `send()` stopped after 15 KB; the same `GET /` returned 87 519 and 144 034 bytes in two tries (truncated).
1. In `src/net/Files.cpp` `send()`: before the chunk loop set `SO_SNDTIMEO` on `httpd_req_to_sockfd(req)` to a new
   `cfg::kFileSendTimeoutS` (e.g. 10 s, in `include/BridgeConfig.hpp`, with a comment), restore 1 s after (every path).
2. The static page/asset sends in `Http.cpp` (`httpd_resp_send` of the bundled app at ~line 334, the httpd task):
   they run in the httpd task, which also receives WebSocket STOPs, so a long block there delays STOP. Pick a bounded
   timeout (e.g. 3-4 s, its own constant) for asset sends only, restored after, and explain the trade-off in a
   comment. If you find a cleaner way (e.g. sending large assets in chunks with a retry on EAGAIN), say why.
3. Anything else in Http.cpp/Files.cpp/hw/Frame.cpp that sends large bodies with the 1 s timeout (e.g. the Frame
   preview send task `frame_tx`, the `/api/images` pages): apply the same where it is off the httpd task.

## Constraints
- Do NOT build the esp32 firmware, do NOT run `pio test` (another agent runs native tests in the same build dir),
  do NOT open COM8, do NOT send HTTP to the board (an imaging batch runs on it).
- Another agent edits `hw/Session.cpp`, `hw/Autofocus.cpp`, `hw/Mem.*`, `net/Update.cpp`, `net/TlsMem.*`; don't touch
  those. Use Edit (never whole-file Write) on `include/BridgeConfig.hpp`.
- Every user-visible page text change goes into all `app/lang/*.js` (probably none needed).
- clang-format v12 style in C++; repo prose comments; ponytail: smallest change that fully solves it.
- Do not commit. Do not spawn subagents.

## Report (<= 15 lines) to `plans/archive/link-perf/report-net.md` and as your final message
Files changed, the limiter's design (priority lane, which callers), fetch calls left outside and why, timeouts chosen,
test command result lines, risks for the bench.
