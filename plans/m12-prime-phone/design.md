# m12 prime phone: design

One phone controls the mount, the others watch. Source: BACKLOG "One controlling phone (prime device)" (user,
2026-12-11). The user's decisions are binding:

- The first phone to connect becomes the prime device, remembered on the Link (NVS, no database).
- Other phones watch (status, images) and press STOP. STOP from any client is always accepted.
- Takeover: another phone taps "Take control". The prime phone gets a prompt and may refuse within 30 s. No answer
  hands control over.
- Stellarium (TCP :4030): each command opens a prompt on the prime phone whose action stops that command. Otherwise it
  runs as if the prime phone sent it.
- The Drive LCD always has priority over every other input.
  m12 ships with the LCD never gated: it acts on the Drive directly and its STOP stops everything. Refusing LX200
  moves during an LCD move is a separate later task (section 7).
- This replaces the Arbiter's multi-phone hold rules where they no longer apply.

The rule coordinates people at one rig. It is not access control: anyone on the WiFi can forge an id. The WiFi
password stays the only lock.

## 1. Phone identity

- **Id.** The page makes a random id once: 8 bytes from `crypto.getRandomValues` (it works on plain HTTP, unlike
  `randomUUID`), as 16 lowercase hex characters, kept in `localStorage` key `oae-pid`. With no storage (private tab,
  storage refused), the id lives only as long as the page.
- **Sent with.**
  - Every HTTP request: header `X-OAFE-Id: <id>`, added once in `ui.js fetchApi`. It is a same-origin custom header,
    so there is no CORS preflight.
  - The WebSocket: `ws://<host>/ws?id=<id>`. Browsers cannot set WebSocket headers, and `UpgradeGate` already accepts a
    query.
  - The live view: `http://<host>:81/...?id=<id>`.
  - The built-in `/update` page sends no id: its signed upload is open to every phone (P18).
- **Validation at the boundary.** Exactly 16 characters `[0-9a-f]`. Anything else counts as no id. Ids are compared
  in full and never echoed to other phones (no push or GET carries the prime's id).
- **Origins (ruling P1).** `localStorage` is per origin, so `http://oafe.local`, the access point IP and the station
  IP each give the same phone a different id. Taken at face value, a second origin is a second phone until it takes
  control. Nothing recognises it automatically: an IP or MAC match would hand control over without the prime's 30 s
  refusal, and phones randomise MACs per network anyway. Cost: the first time a phone uses another address, it taps
  Take control. When its other tab is closed or asleep, control comes after 30 s. The same holds when the id is lost
  (private tab, cleared storage, Safari's 7-day storage cap for sites not added to the Home Screen). Reported as
  friction (open risk O1).
- **The location hop keeps the origin.** `pages/loc.html` opens in a new window and posts back to its opener, so the
  page never changes origin mid-session.

## 2. Roles

| Role | Who | May |
|---|---|---|
| LCD | the Drive's own screen and knob | everything, never gated (priority over LX200 moves: section 7, later) |
| Local | the Link's USB console; any client that is not a browser page: no `Origin` on a WebSocket upgrade or POST (`curl`, scripts, the on-device self-test); TCP :4030 (Stellarium, section 6) | control. The console has no mount commands. |
| Prime | the page whose id is the stored prime id | control |
| Watcher | any other page: another id, or no id while `Origin` is present | read everything, STOP, ask to take control |

- **Claim (P2).** While no prime is stored, the first WebSocket upgrade with a valid id claims it. HTTP never claims:
  the page always opens the socket, and a GET is no act of control.
- **No prime stored (P16).** There is nobody to defer to, so every client has control until the first claim. This
  covers a Link just updated to m12 whose new page fails to load: the built-in `/update` uploader still installs.
- **Remembered.** The prime id is kept in NVS until a handover or the console's `prime clear`. Disconnecting changes
  nothing.
- **No `Origin` = local.** Browsers always send `Origin` on a POST and on a WebSocket upgrade (Fetch spec), so a page
  cannot drop it to pass as a tool. This keeps every script, tool and the self-test working unchanged, and it matches
  the existing rule in `originAllowed` ("no Origin: not a browser page"). A same-origin GET carries no `Origin`, so a
  GET's role comes from the id header only, and GETs need no role anyway.

## 3. What "connected" means (P3)

The prime role never depends on being connected. Being connected matters only for delivering prompts and for the
socket budget.

- **Connected.** The page holds a WebSocket slot that is alive: any frame within `kWsPongTimeoutMs` (12 s), the
  existing kick rule. A locked or backgrounded phone stops answering pings. The Link drops the slot within 12 s, which
  is what iOS and Android do to a sleeping page anyway.
- **A sleeping prime phone** stays prime until someone takes control.
- **Takeover waits only when the prompt can be shown (P17).** The 30 s window runs only while the prime has a live
  socket: a prime slot open now, or closed less than `kPrimeGapMs` (5 s) ago, which covers a page's reconnect.
  With no prime socket, the request hands over at once, and so does a running request whose prime socket goes away.
  The user's own reason for the wait is "may refuse". A phone with no socket cannot see the prompt, so making the
  requester wait 30 s would only add delay. This departs from the literal 30 s and is logged as a ruling.
- **A take request lives on the Link.** It holds the requester's id and its start time and counts down on the Link's
  clock, so it survives the prime phone reconnecting within the 30 s. The page shows the prompt from the pushed state
  whenever it (re)subscribes.
- **The requester must stay.** Its page renews the request by polling `GET /api/prime` (every 2 s while waiting;
  `RunLease`, `kRunLeaseMs` 15 s). A requester that left lets its request lapse, so control is never handed to a phone
  that is gone.

## 4. Control vs watch: every surface

### HTTP

All state changes go through two existing chokepoints: `http::requestAllowed(req, true)` (Host + Origin) and
`http::readPost` (the small JSON body). Add one function, `http::controlAllowed(req, body)`. Origin and Host stay
checked first. Then:

- local (no `Origin`), prime, or no prime stored (P16): allowed;
- else, `POST /api/prime` and `POST /api/stop` are allowed for every phone;
- else, the signed Link image upload (`POST /api/update?target=app&sig=...`, the built-in `/update` page's request)
  is allowed for every phone (P18). Without this, a broken page plus a stored prime plus no PC would be a lock-out:
  the uploader sends `Origin`, and a broken page has no id or no control. The upload is already guarded: Ed25519
  signature, no downgrade without `downgrade=1`, refused while the mount moves (`mountQuiet`). The JSON commands on
  the same route (GitHub install, channel) stay control. Pure function `prime::openPost(uri, hasQuery)`;
- else, the docked STOP's fan-out is allowed: a body that is exactly a stop (`{"stop":true}`) on `/api/guide`,
  `/api/cam/solve`, `/api/focus/auto` or `/api/focus`. These are what `emit("stop")` posts beside `:Q#`. Pure
  function `prime::stopOnly(uri, body)` in `core/`.
- else, `409 Conflict` `{"ok":false,"error":"notprime"}`. It is 409 because `fetchApi` retries a 403 and the page
  must show its own reason.

Upload routes skip `readPost` (`/api/update`, `/api/robin/update`, `/api/catalog/upload`). They call
`controlAllowed` where they call `requestAllowed(req, true)` today, and refuse through their existing refused-upload
path (reply, FIN, linger), so the phone sees the 409 and not a reset.

| Route | Method | Class |
|---|---|---|
| `/api/info`, `/api/mount`, `/api/jobs`, `/api/wifi`, `/api/update`, `/api/robin/update`, `/api/robin/backups`, `/api/sd`, `/api/catalog`, `/api/cam`, `/api/cam/session`, `/api/cam/darks`, `/api/cam/file`, `/api/files`, `/api/images`, `/api/objects`, `/api/stars`, `/api/cam/solve`, `/api/cam/frame` (status), `/api/focus`, `/api/focus/auto`, `/api/optics`, `/api/guide`, `/update`, static files, **`/api/prime` (new)** | GET | watch (anyone). Downloads, listings, the object search and the star cone share the `net/Files` worker (two sessions) with the prime: allowed, since "images" are the watchers' (see GETs below) |
| **`/api/stop` (new)**, **`/api/prime` (new)**, `/api/update?target=app&sig=...` (signed upload, P18) | POST | anyone |
| `/api/guide`, `/api/cam/solve`, `/api/focus/auto`, `/api/focus` with exactly `{"stop":true}` | POST | anyone (the STOP fan-out) |
| `/api/jobs/cancel`, `/api/wifi`, `/api/update`, `/api/robin/update`, `/api/sd/format`, `/api/sd/layout`, `/api/catalog`, `/api/catalog/upload`, `/api/cam`, `/api/cam/session` (Cancel included: a mount STOP never ends a session), `/api/cam/darks`, `/api/cam/stack`, `/api/files` (deletes), `/api/cam/solve`, `/api/cam/frame`, `/api/focus`, `/api/focus/auto`, `/api/optics`, `/api/guide` | POST | control |
| `:81` live view (`hw/Cam`) | GET | **control (P4).** A viewer claims the camera (`cam::liveHeld`: it ends a Frame loop and pauses the finder's automatic guiding), and there is one viewer socket, so a watcher would take it from the prime. It needs `?id=` of a control phone (prime, or anyone while none is stored). A tool adds the id too: an `<img>` GET carries no `Origin`, so "no Origin = local" cannot apply here. Any other request gets 409. |

**GETs that start work or take a resource** are control. A watcher's request gets 409 or has no effect:

| GET | Why it is control | Gate |
|---|---|---|
| `:81` stream | claims the camera, one viewer socket | 409 |
| `/api/cam/frame?img=1` | takes the one Frame preview send slot (`reading`: one send at a time), so the prime's next preview would wait | 409 |
| `?run=<n>` on `/api/cam/frame`, `/api/cam/solve`, `/api/focus/auto`; `?centre=<n>` on `/api/cam/frame` | renews a leased run's lease, which keeps a run that moves the mount or focus going | ignored (the status is still answered) |
| `/api/prof/blast` (only in `OAFE_FILES_PROF` builds) | fills the send path with test data | 409 |

The rest of the GETs only read state. Card listings and downloads use the shared `net/Files` worker, a known
contention, not a lock. The self-test and the catalog build are not GETs: the self-test is a build flag started from
the serial port, and the catalog build is `POST /api/catalog`.

- **`POST /api/stop`** (new, body `{"stop":true}`): STOP for a page with no WebSocket. The page has no socket when
  both slots are taken, or while it reconnects. The httpd task sets an atomic flag. The loop submits `:Q#` as the
  pseudo-client `kHttpStop = Arbiter::kClients`. `Arbiter::submit` handles a STOP before its `c >= kClients` check,
  so the STOP is written at once, counted in `stops()` and `interventions()`, reaches `watch_` (guiding stops), drops
  queued motion and halts the focus. `app.js halt()` posts it when `stop(":Q#")` returns false. Today that path only
  stops the focus.
- **`GET /api/prime`** → `{"role":"prime|watch","has":bool,"live":bool,"take":<s left|0>,"mine":bool,"stel":{"n":N,"k":"goto|sync|move|home|track|focus","age":s}|null}`.
  `has` says whether a prime is stored, and `live` whether it has a socket. `mine` says the pending request is this
  phone's. A GET from the pending requester renews its lease.
- **No endpoint returns the stored prime id** (P19). `GET /api/prime`, the `prm` push, the console and the logs give
  only flags: `role` is the caller's own, worked out from the id it sent. A test builds every body with a known id and
  checks the id is not in it.
- **`POST /api/prime`**:
  - `{"take":true}` from a watcher starts a request. `409 busy` while another phone's request is pending; a no-op
    from the prime.
  - `{"keep":true}` from the prime refuses the pending request.
  - `{"give":true}` from the prime hands over now.
  - `{"cancel":true}` from the requester withdraws its own request.
  - Anything else: 400.

### WebSocket `/ws`

- **Slot role.** `UpgradeGate` captures `id=` from the request line. `net/Ws` keeps the id per slot. Every loop pass,
  `ws::poll` sets `Arbiter::setWatcher(c, !prime::control(id))` for each live slot. Two slots make this cheap.
- **Arbiter gate (P5).** A watcher's command that is not on the read list is answered at once in
  its own reply shape, through the canned-reply path the offline refusal already uses, so the reply order holds (R16).
  - `:MS#` gets `1Not in control#`; Hash gets `0#`; OneChar and DateReply get `0`; a silent command is dropped.
  - The check sits right after the length and printable check, before `watch_`. A refused command must leave no
    trace: the guider is not paused, `clientClock_` is not set, the focus responder is not called, and
    `interventions_` and `gotos_` do not change.
  - A watcher's `:Q#` takes the normal STOP path with all its effects. Its directional `:Qe#`/`:Qw#`/`:Qn#`/`:Qs#` is
    dropped (fix round 1): a watcher holds no jog of its own (the page sends no holds while watching), and as STOP class
    it would end the prime's guiding and drop the prime's queued moves.
- **Read list** (`prime::watchCmd`, `core/`): default deny, so anything not listed is refused.
  - `:Q#` (the STOP every client may send).
  - Getters: `:G…`, `:XU…`, `:XG…`, the settings reads `:XCN#`, `:XCL…`, `:XCG…`, `:XCA…`, `:XCD…`, `:XCI…`, and
    `:FB#`, `:Fp#`, `:D#` (slewing bars), the ACK byte. (`:gT` is a GPS clock set, so it is refused.)

  `isMotion` alone under-covers control (`:CM`, `:SY`, `:XCS`, `:XH…`, `:hZ#`, `:XFR`), hence the allowlist.
  - **Table walk test.** `core/ReplyShape` exposes its rows (`replyShapeRows()`, `replyShapeKey(i)`). The test walks
    every row, builds a sample command, and checks `watchCmd` against an explicit list of the rows a watcher may send.
    A new row that nobody classified fails the test, and an unlisted command is refused anyway.
  - The commands of `ReplyShapeTest.EveryAppCommandKnown` are classified in the same test.
- **Socket budget (P6).** There are two WebSocket slots, and the 16 lwIP sockets are all spoken for. The prime must
  never be locked out, so watchers may hold at most `kMaxWsClients - 1` slots. A watcher upgrade that would leave no
  slot free gets 503 (the "slots full" path). The last slot is kept for a control id: the prime, a tool, or anyone
  while no prime is stored. No eviction and no race with a watcher's quick reconnect.
  - With the prime away, one watcher has a socket. Other watchers still have `POST /api/stop`, `POST /api/prime` and
    every GET, and show "link down" as a third phone does today (a known limit, not widened).
  - The prime in two tabs takes both slots: watchers then have no socket.
  - On a handover, the requester's watcher slot becomes the prime's. The old prime's kicked socket comes back as the
    one watcher.
- **Handover kick.** A slot whose id stops being control is kicked once (`ws::kick`: `Arbiter::drop` stops its held
  jog, manual slew, hold run and focus run, as any disconnect does). The page reconnects as a watcher. This reuses the
  tested disconnect path, so no run ever goes on without its owner.

### TCP :4030 (Stellarium)

Always control (P7). See section 6.

### USB console

Local, LCD level (P8). It is not gated: physical access to the Link's USB port is enough, and it has no mount
commands. New: `prime` shows the stored prime (set or none, never the id), connected prime slots, and a pending
request with its seconds left. `prime clear` forgets it, so the next phone to connect claims (bench and recovery).

## 5. Takeover

1. A watcher taps **Take control** → `POST /api/prime {"take":true}`. With no live prime socket, the handover
   happens now (P17), and the reply says so. Otherwise the Link records `{id, t0}` and bumps the change counter `n`.
   The `prm` push goes to every subscribed slot.
2. The prime page sees `take > 0` and shows a prompt: "Another phone asks for control." It has a countdown and two
   buttons, **Keep control** (`keep`) and **Hand over** (`give`).
3. The requester shows "Waiting for the controlling phone (n s)" with Cancel, and polls `GET /api/prime` every 2 s
   (its lease).
4. Outcomes:
   - `keep`: the request ends; the requester shows "Refused".
   - `give`, or 30 s (`kPrimeAskMs`) with the requester's lease alive, or the prime's socket gone for `kPrimeGapMs`
     (P17): the requester's id becomes the prime and is saved to NVS.
   - The lease lapsed, or `cancel`: the request ends.
5. **On handover:**
   - The old prime's sockets are kicked (section 4).
   - The Link's leased runs (solve, polar, automatic alignment and autofocus started with `"lease":true`) lapse
     (`Lease::lapse`: they stop at the next tick with reason `lease`, as if the phone had left). They belong to the phone that leased them, and a mount-moving run must not go on under
     the old phone.
   - Link-owned work goes on: guiding, sessions, dark runs, the automatic Centre, downloads, an update or upload whose
     request already passed the gate. The new prime can cancel any of it.
6. **Edge cases:**
   - One request at a time: a second requester gets `409 busy`.
   - A Link reboot drops a pending request (RAM) but keeps the prime (NVS).
   - With no prime stored, there is no takeover: the next socket claims.

## 6. Stellarium

- **TCP clients are control** (any host on the network, as today). Their commands run as the prime's would.
- **Which commands prompt (P9).** "Each command" cannot be literal: Stellarium polls `:GR#`/`:GD#` every second.
  - Prompt: a command for which `isMotion` holds (GoTo, jogs, `:MX`, `:XCM`, `:XCR`, home and park, `:MT1`, focus
    moves) and a Sync (`:CM#`, `:SY…`).
  - No prompt: getters, target sets `:Sr`/`:Sd` (their `:MS#` prompts), clock and site sets, and STOPs.
- **Delivery.**
  - `net/Tcp4030` calls `prime::stellarium(cmd)` at submit. The Link keeps the last one as `{n, kind, t}` and pushes
    it in `prm`. The prime page shows the newest one while it is under 30 s old.
  - It shows a toast: "Stellarium: GoTo", "Stellarium: move" and so on, with **Stop**. Stop sends `:Q#`, the docked
    STOP's action.
  - A Sync cannot be undone: its toast is a notice with OK only.
  - The toast is updated, never stacked: a jog burst gives one toast with the newest kind.
  - Noted at submit, so a GoTo the Drive refuses still shows. Stop then does nothing harmful.
- **No prime page open (P10).** The command runs. The user's rule is "otherwise it runs". The usual setup is
  Stellarium in front on the prime phone with the OAFE page in the background and its socket dropped, so refusing
  would break the main use. The notice waits 30 s for a prime page to subscribe. Any phone (the docked STOP or
  `/api/stop`) and the LCD can stop at any time. Reported: :4030 stays an ungated control path for any host on the
  network (open risk O3).

## 7. Drive LCD priority (P11): split out of m12, a later task

m12 ships with the LCD never gated. It acts on the Drive directly, its click stops any move (M1), and its STOP
count ends the Link's runs (m03, once m03 lands). What is missing is a refusal: today an LX200 `:MS#` during an LCD
GoTo starts a new slew (`onStartSlewToTarget` has no source check).

Later task (plan.md, "Later: t06"):
- On the Drive, LX200 motion is refused on both UARTs while a move the LCD started runs.
- `:MS#` answers `1LCD in use#`.
- `:XU#` gets field 21 `lcd`, appended (after 18 pmEpoch, 19 stops, 20 nets; m15 t06).
- The page shows that the LCD is in use.
- `:Q#` and every other STOP form are never refused.

## 8. Arbiter hold rules: rule by rule (P12)

The watcher gate stops every multi-phone conflict before it reaches the rules. Each rule still has another control
source that needs it:

| Rule | Still needed for |
|---|---|
| Target hold (`kHoldMs`, R24) | prime page vs Stellarium vs the Link's own Centre (`:Sr`/`:Sd`/`:MS#` as client 0), and the prime's two tabs |
| Jog owner `jog_`, manual slew `manual_`, `armer_` | the prime's own disconnect and the handover kick end its held runs |
| `armer_` handed on while another client owns a manual slew | the prime's second tab or a tool; rare, but tested and cheap |
| Hold run `run_` and the Z rule (another client's `:XSQ` is not its to stop) | the prime's old socket vs its reconnected one, a tool. The cross-phone case of BACKLOG "Z" ends: a watcher's `:XSQ` is refused before it gets there |
| `focusRun_` | the prime's disconnect |
| Round robin | prime vs TCP vs the Link's own commands |

Ruling: nothing is removed. The gate goes in front, and the Arbiter comment and BACKLOG Z note that the multi-phone
cases are unreachable for watchers.

m12 is based on `dev` (edb2fb3), not on m03. The gate is a few lines at the top of `Arbiter::submit` and needs none
of m03's rules (the hold-run Z refinements, the Drive STOP counter). Whichever lands second resolves a small conflict
in `Arbiter.cpp` and `test_arbiter.cpp`.

## 9. NVS

- Key `prime` in namespace `oae`: `{u8 version=1; char id[16]}`, 17 bytes.
- Loaded in `setup()` beside `optics::begin()` (after the RAW DMA reserve, as every NVS reader; never inside a loan).
- Written only on a claim, a handover or `prime clear`, through a short saver task (`optsave` pattern: internal
  stack, never from the loop or httpd task, flash off the STOP path).
- **Wear.** A handful of writes a night at most, spread by NVS over its pages: negligible.
- A failed write keeps the prime in RAM for this boot and logs `prime: save failed`.
- A blob of another size or version reads as no prime: the next phone claims.

## 10. Threading

- `core/Prime` is pure: the stored id, the request, the Stellarium notice, the change counter, the clock passed in.
  `net/Prime` wraps it with a `portMUX` lock: the httpd task (role checks, `/api/prime`, the upgrade decision) and the
  loop (tick, Stellarium, slot roles) both call it. No call waits; the saver task copies the id under the lock.
- The arbiter is touched only from the loop, as before: `setWatcher` in `ws::poll`, the HTTP STOP flag read in the
  loop.
- `prime::tick(now)` in the loop: the 30 s handover and the lease lapse.

## 11. Failure modes

| Case | Result |
|---|---|
| Prime phone lost, dead or asleep, no socket | Take control hands over at once (P17) |
| Prime phone connected but not answering | 30 s, then handover |
| Id lost (other origin, private tab, cleared storage, Safari 7-day cap) | a new phone: take control (O1) |
| Old cached page (no id) on a new Link | watcher. Its next fingerprint check reloads it with the new page |
| New page on an old Link | `/api/prime` 404 → the page assumes prime (no banner); `/ws?id=` and the header are ignored |
| Watcher sends a jog (silent) | dropped; the watcher banner explains |
| Watcher sends a GoTo | `1Not in control#`; the toast says so |
| Watcher POSTs | 409 `notprime`; the toast says so |
| Prime comes back while a watcher has a socket | the second slot is kept for it (watchers hold at most one) |
| Page broken, no prime stored | everyone has control: the built-in `/update` page installs |
| Page broken, prime stored | the built-in `/update` signed upload is open to every phone (P18) |
| Prime holds both slots | watchers have no socket: STOP over `/api/stop`, take over HTTP |
| Requester leaves while waiting | lease lapses within 15 s; the request ends; the prime's prompt closes |
| Prime answers after the request ended | 409 `none` |
| Link reboot | prime kept (NVS), a pending request dropped |
| NVS write fails | prime in RAM this boot, log line |
| Handover during a held jog or hold run | the old sockets are kicked, `Arbiter::drop` stops the runs |
| Handover during a leased run | its lease lapses: stopped, reason `lease` |
| Handover during a session, guiding, download or install | goes on (Link-owned) |
| Stellarium with no prime page | runs; the notice is held 30 s; anyone can STOP (O3) |
| LCD move while the prime phone sends a GoTo | the GoTo overrides it until the later LCD priority task; the LCD's click still stops |
| Clock wrap | signed differences (`RunLease`) |

## 12. Tests

- **`core/Prime` (GoogleTest):**
  - claims and roles;
  - take, keep, give, cancel, the 30 s handover, the lease lapse, busy;
  - an immediate handover with no live prime socket, and one when the socket goes during the wait (P17);
  - `openPost` (the signed upload open; the JSON commands on `/api/update` not);
  - no body carries the prime id (P19);
  - a no-op take from the prime;
  - id validation;
  - blob round trip, and corrupt or short blobs read as none;
  - `stopOnly`, the Stellarium kind;
  - `watchCmd`: the table walk over every `ReplyShape` row, plus the `EveryAppCommandKnown` commands;
  - the GET and push bodies.
- **`ArbiterTest`:**
  - the reply shape of each watcher refusal, and R16 order with queued replies;
  - a watcher's STOP has every effect;
  - a refused command leaves no trace (`watch_`, `clientClock`, the focus responder, `interventions`, `gotos`);
  - a watcher's `:XSQ2#` is refused;
  - the `kHttpStop` STOP.
- **`UpgradeGate`:** the id from the query; invalid, long or missing ids.
- **On-device self-test (`OAFE_SELFTEST`):**
  - the self-test forgets the prime and claims with its own id;
  - a POST with `Origin` and a watcher id gets 409;
  - `/api/stop` from a watcher stops (counted);
  - a WebSocket watcher's `:MS#` gets `1Not in control#`;
  - `:81` without the prime id gets 409;
  - `POST /api/update?target=app&sig=<bad>` with `Origin` and a watcher id passes the gate and fails on the
    signature (400 `nosig`, not 409), so a broken page can still install (P18).
- **Page:** `tools/check_app_text.py` (keys in five languages); the `serve.py` mock serves `/api/prime`, `prm` and
  `/api/stop`. No JS unit tests exist, so the decision logic stays in `core/`.
- **Bench** (after the user's go, as a later step): two phones, takeover with and without an answer and with the
  prime's page closed, a Stellarium GoTo with the prompt's Stop.

## 13. Open risks

| # | Risk |
|---|---|
| O1 | One id per origin: a phone using another Link address, or one whose id is lost, has to take control again, and waits 30 s when its other tab does not answer. A follow-up could carry a stable id through the HTTPS Pages hop (needs internet), or recognise a phone by IP while its prime tab is live. That would skip the user's 30 s refusal, so it needs the user's call |
| O2 | Two WebSocket slots: one watcher socket at most, none while the prime holds both. Watchers without a socket keep STOP and take control over HTTP but show "link down" |
| O3 | TCP :4030 stays an ungated control path for any host on the network, as the user's Stellarium rule asks |
| O4 | Hot files across streams (`Http.cpp`, `main.cpp`, `hw/Cam`, `app/index.html`, `app/lang/*`) while m08 runs in parallel; m12 is based on `dev`, not on m03 (small `Arbiter.cpp` conflict for whichever lands second) |
| O5 | Safari's 7-day storage cap: an iPhone page not opened for a week (and not on the Home Screen) loses its id and becomes a new phone |

## 14. Rulings

| # | Ruling (P = prime; R numbers elsewhere are the Arbiter's own rules) |
|---|---|
| P1 | One id per origin; no automatic recognition across origins (it would skip the 30 s refusal) |
| P2 | Only a WebSocket upgrade with an id claims |
| P3 | "Connected" = a live WebSocket slot (12 s rule); the role never depends on it; the request lives on the Link, the requester keeps a lease |
| P4 | The live view (:81) is control: it claims the camera and has one socket |
| P5 | The watcher gate is in the Arbiter, before `watch_`, through the canned-reply path; an allowlist of reads |
| P6 | Watchers hold at most `kMaxWsClients - 1` WebSocket slots; the last is kept for control; slot-less watchers keep STOP and take control over HTTP |
| P7 | TCP :4030 is always control |
| P8 | The USB console is local, LCD level, not gated; `prime` / `prime clear` |
| P9 | Stellarium prompts for motion and Sync only; Stop = `:Q#`; Sync is a notice |
| P10 | Stellarium runs with no prime page; the notice waits 30 s |
| P11 | LCD priority (refusing LX200 moves while an LCD-started move runs, `:XU#` field 21) is split out of m12 into a later task; `:Q#` is never refused. m12 never gates the LCD |
| P12 | No Arbiter rule is removed; the gate goes in front |
| P13 | No `Origin` on a POST or upgrade = local (tools, self-test), as `originAllowed` already treats it |
| P14 | Handover kicks the old prime's sockets and stops its leased runs; Link-owned work goes on |
| P15 | No "release control" button and no per-control disabling on watcher pages: a banner and refusal toasts (YAGNI) |
| P16 | While no prime is stored, every client has control |
| P17 | The 30 s takeover window runs only while the prime has a live socket (open, or closed under `kPrimeGapMs` 5 s ago); otherwise the handover is immediate. This departs from the literal 30 s: a phone without a socket cannot see the prompt |
| P18 | The signed Link image upload (`/api/update` with a query, the built-in `/update` page) is open to every phone: no lock-out with a broken page and a stored prime |
| P19 | No endpoint, push, console line or log gives the stored prime id; only flags |
| P20 | GETs that start work or take a resource are control: the `:81` stream, `/api/cam/frame?img=1`, `/api/prof/blast`; lease renewals (`?run=`, `?centre=`) from a watcher are ignored |
