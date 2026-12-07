# Brief F1: review fixes (sonnet, high)

Repo `D:\Dev\Projeler\oafe`, branch `feature/link-perf` (checked out; do NOT switch branches, do NOT commit).
Read `firmware/link/CLAUDE.md` (Threading, Sockets, Internal RAM and TLS incl. the RAW DMA reserve) and
`plans/link-perf/design.md`. The branch's last commit (`git show HEAD`) is the change under fix.

## Fix 1: re-stack must not lose memory to the parked reserve
`hw/Session.cpp` ~2257 `mem::refusal("re-stack", memNeedStack(true))` needs internal free >= 24.5 KB and one 20 KB DMA
block; the re-stack task then allocates `kMemCardIo` as DMA (~881). The ~31 KB RAW reserve (hw/Mem `reserve*`,
core/MemBudget `DmaReserve`) is parked while idle, so on an aged heap the re-stack may now get `lowmem`.
Do: give the stack run the reserve when it needs it, the same way the live view does (`lendIfShort`-style: only when no
DMA block of the needed size is free; a new owner bit `Stack` in DmaReserve, or reuse the existing mechanism if it fits
without ambiguity), and count `mem::reserved()` in that refusal check as the catalog checks do. Take it back when the
stack's card buffer is freed (every path). Applies to the stack after a session too if it allocates the same buffer
(check). Add/extend the GoogleTest in `test/test_core/test_mem.cpp` for the new owner.

## Fix 2: page/asset sends off the httpd task
`net/Http.cpp` `getStatic` (~334) sends the bundled page/assets (index.html ~200 KB gzip) on the httpd task; with the
new 4 s per-stall timeout a slow phone holds the httpd task for the whole transfer (WS STOPs and pongs wait; the 12 s pong
timeout kicks other clients). Do: hand the 200 response body send to `net/Files`' worker as a new job kind (an async
request: `httpd_req_async_handler_begin` as Files already does for downloads; the body is a pointer+length into flash,
no copy), keeping headers/ETag/304 logic exactly as now (304 and small replies may stay synchronous if simpler). Use the
Files worker's 10 s per-stall timeout (already set in its `run()`), send in chunks (`httpd_resp_send_chunk`, e.g. 16 KB)
or one `httpd_resp_send` - pick what keeps Content-Length/ETag behaviour the browser needs (a page must not become
chunked if the code relies on Content-Length; check). If the Files queue is full, fall back to today's synchronous send
with `kAssetSendTimeoutS`. Remove the then-unused code/constant if any. Respect the Sockets rule text in CLAUDE.md
(a Files request keeps its httpd session while it runs or waits, at most 2) and update that CLAUDE.md sentence.

## Fix 3: restore SO_SNDTIMEO before a close
`net/Files.cpp` `send()` calls `httpd_sess_trigger_close(...)` on a mid-file failure while `http::SendTimeout` (scope in
`run()`) restores later on a possibly closed/reused fd. Do: give `SendTimeout` a `restore()` (idempotent, the destructor
then skips) and call it before every `httpd_sess_trigger_close` in the Files worker paths (send() needs access: pass
it, or restore inside send() before trigger_close via a small helper). Keep it minimal.

## Fix 4: stop/cancel ahead of lease GETs (app/ui.js)
In `fetchApi`'s urgent lane, stop/cancel POSTs go to the head (`unshift`), lease GETs (`?run=`, `?centre=`) to the tail.
Also make the 8 s timeout cover only up to the response headers for callers that read a large body (`/api/cam/frame`
image blobs in cam.js): simplest acceptable fix is a longer timeout (e.g. 20 s) when the URL contains `img=1`; say what
you chose.

## Constraints
- Build the firmware to check it compiles: from `firmware/link/`, `../../.venv/Scripts/pio.exe run -e esp32s3cam`
  (no upload!). Native tests: `PATH=../../.tools/mingw64/bin:$PATH ../../.venv/Scripts/pio.exe test -e native`.
  From the repo root: `.venv/Scripts/python.exe tools/check_app_text.py` and
  `.venv/Scripts/python.exe -m unittest discover -s tools/tests`.
- Do NOT open COM8, do NOT send HTTP to the board, do NOT flash, do NOT commit, no subagents.
- clang-format v12 style, repo prose comments, LF line endings (never CRLF), ponytail: smallest change that fully works.

## Report (<= 15 lines) as your final message
Per fix: what changed (file:line), test/build result lines, anything left for the bench.
