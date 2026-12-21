# m12 prime phone: plan

Spec: `design.md` (rulings P1-P20). Branch `feature/m12-prime-phone`, based on `dev` (edb2fb3). t01-t05 need nothing
from m03, so m12 can land without waiting for the m03 bench. One commit per task.

- Sizes: S ≈ 1-2 h, M ≈ half a day, L ≈ a day of agent work.
- Estimate: about 2 days for t01-t05 and t07, plus the bench step.
- Hot files have owners in the sprint: `net/Http.cpp`, `app/index.html` and `app/lang/*.js` are stream B;
  `main.cpp` and `hw/Cam` are stream C. The main loop schedules m12 against m08.

Order: t01 → t02 → t03 → t04 → t05 → t07 (t08 after the user's go). t06 is out of m12 (below).

| # | Task | Files | Hot | Size |
|---|---|---|---|---|
| t01 | `core/Prime`: id validation, stored id, claim, roles (local/prime/watch, none stored = control), take/keep/give/cancel, the 30 s window only with a live prime socket (`kPrimeGapMs`, P17), requester lease (`RunLease`, `kRunLeaseMs`), the Stellarium notice and kind, change counter, NVS blob, `stopOnly`, `openPost`, `watchCmd` (default deny), GET and push bodies (never the id, P19). `core/ReplyShape` row accessors for the table walk test. `net/Prime`: portMUX wrapper, load in `setup()` before the DMA reserve, a `primesave` short task (as `optsave`). Console `prime` / `prime clear`. Host tests | `src/core/Prime.{hpp,cpp}` (new), `src/core/ReplyShape.{hpp,cpp}`, `src/net/Prime.{hpp,cpp}` (new), `include/BridgeConfig.hpp`, `src/core/Console.{hpp,cpp}`, `src/net/Console.cpp`, `src/main.cpp`, `test/test_core/test_prime.cpp` (new), `test/test_core/test_console.cpp` | main.cpp | M |
| t02 | Arbiter watcher gate: `setWatcher(c, bool)`; the refusal goes through the canned path right after the clean check and before `watch_` (`:MS#` `1Not in control#`, Hash `0#`, OneChar/DateReply `0`, silent dropped); STOP passes with every effect; `kHttpStop = kClients` named and tested | `src/core/Arbiter.{hpp,cpp}`, `test/test_core/test_arbiter.cpp` | – | M |
| t03 | WebSocket and TCP wiring: `UpgradeGate` captures `id=`; `net/Ws` keeps the id per slot, sets watcher flags every poll, tells `net/Prime` whether a prime slot is live, kicks a slot that lost control, gives watchers at most `kMaxWsClients - 1` slots (confirm `ws::match` sees `/ws` without the query: it tests `len == 3`); `net/Tcp4030` notes Stellarium commands; loop: the HTTP STOP flag → `submit(kHttpStop, ":Q#")`, `prime::tick`, a handover lapses the leased solve, Frame and autofocus runs (`Lease::lapse`) | `src/core/UpgradeGate.{hpp,cpp}`, `src/net/Ws.cpp`, `src/net/Tcp4030.cpp`, `src/main.cpp`, `src/hw/Solve.{hpp,cpp}`, `src/hw/Autofocus.{hpp,cpp}`, `test/test_core/test_upgrade_gate.cpp` | main.cpp | L |
| t04 | HTTP: `http::controlAllowed` in `readPost` and on the upload routes (refused through their existing upload refusal and linger path; the signed `/api/update` upload is open, P18); `GET`/`POST /api/prime`, `POST /api/stop`; push topic `prm`; control GETs (P20): the `:81` gate (`?id=`, 409), `/api/cam/frame?img=1`, `/api/prof/blast`, lease renewals only from control; the built-in `/update` page sends the header | `src/net/Http.{hpp,cpp}`, `src/core/Push.{hpp,cpp}`, `src/net/Update.cpp`, `src/hw/RobinUpdate.cpp`, `src/hw/Catalog.cpp`, `src/hw/Cam.cpp`, `src/hw/Frame.cpp`, `src/hw/Solve.cpp`, `src/hw/Autofocus.cpp`, `src/net/Files.cpp`, `test/test_core/test_push.cpp` | Http.cpp, hw/Cam | M |
| t05 | Page: `app/prime.js` (new: id, `GET /api/prime` on link up and on a `prm` change, polls while waiting or without pushes, the watcher banner with Take control, waiting and refused lines, the prime's prompt with countdown and Keep control / Hand over, the Stellarium toast with Stop or OK, refusal toasts for `notprime` and `1Not in control#`). `ui.js` header; `lx.js` `/ws?id=`; `cam.js` stream `?id=`; `app.js` `halt()` → `POST /api/stop` when the link is down; `push.js` `prm`. A watcher page skips what the page sends by itself on link up (grep it: clock and site sets), so a connect raises no refusal toasts. Text keys in all five `app/lang/*.js`; `tools/wiki_shots/serve.py` mock (`/api/prime`, `prm`, `/api/stop`; prime by default) | `app/prime.js`, `app/app.js`, `app/ui.js`, `app/lx.js`, `app/cam.js`, `app/push.js`, `app/index.html`, `app/style.css`, `app/lang/{en,de,fr,es,tr}.js`, `tools/wiki_shots/serve.py` | index.html, lang | L |
| t07 | Self-test cases (design §12); docs: `docs/architecture.md` §6, `firmware/link/CLAUDE.md` rule "Prime gate", root `CLAUDE.md` decision line, wiki `Link-and-Phone-Guide.md`, `Troubleshooting.md`, `FAQ.md`, `Advanced-Usage.md` (console `prime`), `CHANGELOG.md` [Unreleased], BACKLOG (the item becomes m12, LCD priority stays as the later item, the cross-phone half of "Z" closes); full gate | `src/selftest/SelfTest.cpp`, docs listed | – | M |
| t08 | Bench (needs the user's go to flash): two phones (claim, watcher refusals, a watcher's STOP with and without a socket, takeover answered, unanswered and with the prime's page closed, the requester leaving), a Stellarium GoTo with the prompt's Stop, a broken-page `/update` as a watcher, the self-test run; `docs/bench-test.md` rows | `docs/bench-test.md` | – | S |

## Gate rules (fixed before coding)

- **WebSocket LX200 frames from a watcher** go through a default-deny allowlist (`prime::watchCmd`): `:Q#` (a
  watcher's directional `:Qx#` is dropped) plus getters (`:G…`, `:XU…`, `:XG…`, `:XCN#`, `:XCL…`, `:XCG…`, `:XCA…`,
  `:XCD…`, `:XCI…`, `:FB#`, `:Fp#`, `:D#`, ACK).
  - A test walks every `ReplyShape` table row and compares it with an explicit list of the rows a watcher may send,
    so a new, unclassified row fails the test and is refused at run time anyway.
- **GETs that start work or take a resource are control** (P20):
  - the `:81` live stream (claims the camera, one viewer);
  - `/api/cam/frame?img=1` (the one preview send slot);
  - `/api/prof/blast` (profiling builds only);
  - lease renewals `?run=` on `/api/cam/frame`, `/api/cam/solve`, `/api/focus/auto`, and `?centre=` on
    `/api/cam/frame` (keep a moving run alive): ignored from a watcher.

  Not GETs: the self-test (a build flag, started from the serial port) and the catalog build (`POST /api/catalog`).
  Every other GET reads only.
- **No endpoint returns the stored prime id to anyone** (P19): only `role` (the caller's own), `has` and `live`
  flags. A test checks that no body contains a known prime id.
- **The signed Link image upload is open to every phone** (P18), so a broken page with a stored prime is no lock-out.
  Covered by a host test (`openPost`) and a self-test case.

## Exit criteria

- A second phone cannot move, configure or start anything. Its STOP always works, with or without a socket.
- Takeover follows P17: 30 s with a live prime socket (a refusal keeps control), at once without one.
- Stellarium runs as the prime, and the prime phone gets a Stop toast for its moves.
- The built-in `/update` uploader installs a signed image from a watcher.
- Native tests, `check_app_text.py` and `bash tools/gate.sh` pass. The self-test passes on the bench (t08).

## Later: t06, Drive LCD priority (out of m12)

- **What.** While a move the LCD started runs, the Drive refuses LX200 motion on both UARTs. `:MS#` answers
  `1LCD in use#` (a new `GotoVerdict` beside `lcdUiGotoCheck`). `:MX`, `:MT1` and `:MAA` answer `0`; `:XCM` and
  `:XCR` answer `0#`; silent moves do nothing.
- **Never refused:** `:Q#` and every other STOP form, `:MT0#`, `:XSQ`, reads, settings.
- **`:XU#` field 21 `lcd`**, appended (after 18 pmEpoch, 19 stops, 20 nets; m15 t06). Older Links ignore it; a missing field reads as 0.
- **Page and docs:** the page shows "The mount's LCD is in use" and maps the reason; `docs/lx200-extensions.md`.
- **Rules:** Drive ↔ Link parity in the same change; upstream diffs guarded (`#if OAFE_STM32`).
- Size M. It needs the Drive's UI move call sites checked first.

## Not built (YAGNI, P15)

- A "release control" button.
- Per-control disabling on watcher pages.
- Recognising one phone across origins (P1, O1).
- A live view for watchers (P4).
- More WebSocket slots.
- A mount display for a page with no socket.
