# Bridge + web UI Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (fixed by the
> `feature-workflow` skill). Steps use checkbox (`- [ ]`) syntax for tracking. Ledger: `plans/<slice>/progress.md`.

**Goal:** Phone ↔ mount over WiFi from any stock browser with no preparation: an ESP32-S3 CAM bridge that serves the
app over plain HTTP, pipes LX200 for several clients at once, and later the camera; then the LCD-mirroring web UI.

**Architecture:** Pure logic (LX200 framing, reply shapes, arbiter, `:XN` poll builder, WiFi policy, origin check)
lives in `bridge/src/core/` and is host-tested like the firmware's `src/core/`; Arduino/ESP-IDF glue lives in
`bridge/src/net/` and `bridge/src/hw/`. The web app is static files in `app/`, copied into the bridge's LittleFS image.

**Tech Stack:** PlatformIO (`.venv/Scripts/pio.exe`), `espressif32` platform, Arduino framework on ESP32-S3,
`ESPAsyncWebServer` + `AsyncTCP` (or `esp_http_server`, implementer's pick in Task B1, recorded in the ledger),
LittleFS, ESPmDNS, Preferences (NVS), `Update`; googletest on `native` (same as `firmware/`).

**Spec:** [design.md](design.md) (umbrella; decisions D1-D8). Research: [findings.md](findings.md).

## Scope of this plan

| Slice | Detail here | Branch |
|---|---|---|
| 1 `spike-bridge` | checklist (throwaway, no release) | none (scratch folder `bridge/spike/`, not committed to `dev`) |
| 2 `fw-ui-protocol` | outline; gets its own `plans/fw-ui-protocol/` design + plan | `feature/fw-ui-protocol` |
| 3 camera test | checklist (throwaway) | none |
| 4 `bridge-core` | **task level** (Tasks B1-B8) | `feature/bridge-core` |
| 5 `camera-live`, 6 `webui-core`, 7 `camera-stack`, 8 `focus-esp32` | outlines; each re-planned with `writing-plans` when it starts, using what 1 and 3 found | one `feature/<slug>` each |

## Global Constraints

- Phones: stock Safari, Chrome, Firefox only; no native app; nothing to install or configure on the phone.
- No HTTPS, no certificates, no CA anywhere (D1). App and WebSocket on the same plain-HTTP origin.
- No PC step after the first ESP32 flash; updates by upload from the phone (`/api/update`).
- Own WiFi default name `OAE-Bridge`, password `oae12345` (D7; WPA2 needs ≥ 8 characters), changeable from the app.
- Bridge ↔ Robin: UART 115200 8N1, 3.3 V, two free GPIOs chosen in the spike (never GPIO 17/18 on Freenove-style
  boards: camera data). Recorded in `docs/wiring.md` "ESP32-S3 CAM bridge".
- LX200: commands `:…#`, max 31 characters; one command in flight to the Robin.
- Clients: ≤ 2 WebSocket + ≤ 2 TCP :4030 + the bridge's own polls.
- STOP (`:Q#`, `:Qe#`, `:Qw#`, `:Qn#`, `:Qs#`) reaches the Robin within 20 ms of arriving at the bridge.
- Target hold 2 s; unknown-command reply: until `#` or 150 ms silence, max 1 s.
- `:XN` status poll about once a second; values sanitised as `docs/architecture.md` §6 specifies (SSID ≤ 20 printable
  ASCII, `#`, 0x06 and control bytes → `?`).
- Flash layout for 8 MB: two OTA app slots + LittleFS.
- MIT repo: no GPL code copied in. C++17, `-Wall -Wextra -Werror` on native like `firmware/`.
- Text the user sees exists in EN and TR.

## Review Focus

1. **A client disconnects mid-command or mid-target-hold** (phone locks, Stellarium quits): its reply is discarded,
   its hold released, nothing stalls the other clients. → test `ArbiterTest.DisconnectReleasesHoldAndInFlight` (B3).
2. **STOP while another client's GoTo sequence is held or a long reply is streaming**: STOP still goes out within
   budget. → tests `ArbiterTest.StopBypassesTargetHold`, `ArbiterTest.StopAfterKnownReplyEnds` (B3).
3. **Garbage from a client** (bytes before `:`, no `#`, > 31 chars, a stray `#`, binary): dropped or refused with `0`,
   never forwarded half. → tests `FramerTest.*` (B2).
4. **Robin silent or unplugged**: replies time out, clients get nothing (not a hang), `:XN` polls keep retrying, the
   LCD shows No bridge on its own. → test `ArbiterTest.RobinSilentTimesOutAndContinues` (B3).
5. **Hotspot credentials wrong or hotspot gone mid-session**: Auto falls back to the own access point, On/Off obey
   `:XNG`, stored credentials survive a reboot. → tests `WifiPolicyTest.*` (B5).

---

## Slice 1: `spike-bridge` (checklist, throwaway)

Code in `bridge/spike/` on a scratch branch, never merged. Results go to `plans/archive/bridge-webui/spike-bridge.md`, one
line per item: yes/no, browser + OS version, notes. Then update design.md where an answer changes it, and tell the
user before `bridge-core` starts if any item fails.

- [ ] Board facts: module name, flash size (`ESP.getFlashChipSize()`), PSRAM size, the two UART GPIOs that work with
      the camera attached; write them into `docs/wiring.md` (that doc change ships with `bridge-core`).
- [ ] Minimal sketch: own AP `OAE-Bridge`, mDNS `oae`, HTTP page + WebSocket that forwards bytes to UART and back,
      TCP :4030 forwarding.
- [ ] iPhone Safari, Android Chrome, Android Firefox: `http://192.168.4.1` and `http://oae.local` open with no warning;
      same on the phone hotspot (Android hotspot included); WebSocket `:GVP#` answers.
- [ ] Each phone on the own AP: stays joined? keeps cellular data? reaches `192.168.4.1`? If Android drops it, try the
      connectivity-check responder (design §5) and record the result.
- [ ] Pages hop prototype (a plain HTML file on a test Pages branch): GPS returned by `window.opener.postMessage` and by
      redirect with `#loc=…`, from a browser tab and from an iOS home-screen icon; note which works where.
- [ ] Stellarium Mobile (iOS) GoTo over :4030 while a browser tab polls `:GR#`/`:GD#` through the WebSocket.
- [ ] Stock `CameraWebServer` example: MJPEG fps at 640x480 over HTTP with the WebSocket busy.
- [ ] Worst-case Robin reply time per command family (a reply later than 1 s + 150 ms drain would land on the next
      command); with modem sleep off, round-trip time of `:Q#` from a phone tap.
- [ ] Back-to-back silent commands (`:Me#:Qe#:Mw#…` at full rate): does the Robin's serial RX buffer overflow or
      drop a `#`?

## Slice 2: `fw-ui-protocol` (outline)

Own design + plan in `plans/fw-ui-protocol/` before code (feature-workflow). Content from design §9:
`:XU#` UI state (time set, synced incl. LX200 sync/time/site changes, fault per axis, fitted axes, last target);
`:XC` table list/get/set with EN/TR labels and per-axis step lists; LX200 `:MS` runs `checkTarget` (min altitude, Sun)
and answers the Meade error form; read-only Polar alt row (\|latitude\|, 0.1°) on the LCD Setup screen. Every reply
ends with `#`. Native tests first, `bash tools/gate.sh`. Can run alongside slice 1.

## Slice 3: camera test (checklist, throwaway)

Results in `plans/archive/bridge-webui/camera-test.md`: longest exposure esp32-camera allows on the OV5640 (low XCLK, long
VTS); RAW vs JPEG noise on a dark frame; MJPEG fps over HTTP at 640x480 / 1280x960 with the WebSocket busy; time to
add one 800x600 frame into a uint16 accumulator in PSRAM; a 30-frame stack of a bright target by hand. If exposure is
too short for stacking to help, stop and re-decide D4 with the user.

---

## Slice 4: `bridge-core` (task level)

Branch `feature/bridge-core` off `dev`. Board pins and flash size come from `spike-bridge.md`.

### Task B1: Bridge project, partitions, gate

**Files:**
- Create: `bridge/platformio.ini` (`[env:esp32s3cam]`: `espressif32`, Arduino, board per spike, OPI PSRAM,
  `board_build.partitions = partitions_8mb.csv`, `board_build.filesystem = littlefs`; `[env:native]`: googletest,
  `build_src_filter = +<./core>`, flags as `firmware/[env:native]`)
- Create: `bridge/partitions_8mb.csv` (nvs, otadata, app0, app1, littlefs; app slots ≥ 2.5 MB each)
- Create: `bridge/src/main.cpp`, `bridge/src/core/Version.hpp` (`constexpr const char *kBridgeVersion`)
- Create: `bridge/test/test_core/test_smoke.cpp`
- Modify: `tools/gate.sh` (after the firmware steps: `cd "$root/bridge"`, `pio test -e native`, `pio run -e esp32s3cam`)
- Modify: `.gitignore` (bridge `.pio/`)

- [ ] Step 1: smoke test `SmokeTest.VersionIsSet` asserts `kBridgeVersion` is non-empty.
- [ ] Step 2: `bash tools/gate.sh` → firmware tests pass, bridge native test passes, `esp32s3cam` builds.
- [ ] Step 3: commit `build(bridge): platformio project, 8 MB partitions, gate runs bridge tests`.

### Task B2: LX200 framer and reply-shape table

**Files:**
- Create: `bridge/src/core/Lx200Framer.hpp/.cpp`, `bridge/src/core/ReplyShape.hpp/.cpp`
- Test: `bridge/test/test_core/test_framer.cpp`, `test_reply_shape.cpp`

**Interfaces — Produces:**
```cpp
namespace bridge {
enum class Shape : uint8_t { None, OneChar, Hash, GotoReply /* '0' or '1<msg>#' */, Ack /* 0x06 -> 1 char */, Unknown };
Shape replyShape(const char *cmd, size_t len);   // cmd is the full ":...#" (or the single 0x06)
bool isStop(const char *cmd, size_t len);        // :Q# :Qe# :Qw# :Qn# :Qs#
bool isTargetSet(const char *cmd, size_t len);   // :Sr :Sd
bool endsTarget(const char *cmd, size_t len);    // :MS :CM
class Lx200Framer {                              // one per client
 public:
  static constexpr size_t kMax = 31;
  // Feeds bytes; calls onCommand(cmd,len) per complete command, onRefuse() for an over-long one.
  template <class OnCmd, class OnRefuse> void feed(const uint8_t *p, size_t n, OnCmd onCommand, OnRefuse onRefuse);
};
}
```

- [ ] Step 1: framer tests: `FramerTest.SplitsTwoCommandsInOneChunk`, `FramerTest.JoinsCommandAcrossChunks`,
      `FramerTest.DropsBytesBeforeColon`, `FramerTest.RefusesOver31Chars` (onRefuse once, framer resyncs at next `:`),
      `FramerTest.StrayHashIgnored`, `FramerTest.AckByteIsACommand` (0x06 outside a command).
- [ ] Step 2: shape tests from `firmware/src/core/meade/MeadeProtocol.hpp`: `:GR#`→Hash, `:Q#`→None, `:Sr12:00:00#`→
      OneChar, `:MS#`→GotoReply, `:MXr-100#`→OneChar, `:XNM1,2,-60#`→OneChar, `:XUZZ#`→Hash (rule: any `:X` not in the
      table is Hash, design §9), `:ZZ#`→Unknown; plus `ReplyShapeTest.EveryAppCommandKnown` over a list the web app
      will use (`:GVP :GX :GR :GD :GC :GL :GG :Gt :Gg :SC :SL :SG :St :Sg :Sr :Sd :MS :CM :SY :Q :Me :Mw :Mn :Ms
      :MXr :MXd :MXz :MXl :MXf :SHP :hF :hP :XGAA`), none Unknown.
- [ ] Step 3: run → fail; implement (a sorted prefix table in `ReplyShape.cpp`, one line per command with its source
      comment line in MeadeProtocol.hpp); run → pass.
- [ ] Step 4: commit `feat(bridge): lx200 framer and reply-shape table`.

### Task B3: Arbiter

**Files:** Create `bridge/src/core/Arbiter.hpp/.cpp`; Test `bridge/test/test_core/test_arbiter.cpp`

**Interfaces — Consumes:** B2. **Produces:**
```cpp
namespace bridge {
using ClientId = uint8_t;                 // 0 = bridge itself, 1..4 clients
struct RobinPort { virtual void write(const char *p, size_t n) = 0; };
struct ClientSink { virtual void reply(ClientId c, const char *p, size_t n) = 0; };
class Arbiter {
 public:
  Arbiter(RobinPort &robin, ClientSink &sink);
  void submit(ClientId c, const char *cmd, size_t len);   // a complete command from a framer
  void disconnect(ClientId c);
  void onRobinBytes(const uint8_t *p, size_t n, uint32_t nowMs);
  void tick(uint32_t nowMs);                              // timeouts, next send
  bool idle() const;                                      // nothing in flight or queued (bridge polls only then)
};
}
```
Rules (design §6): one in flight; STOP class first; round-robin across clients; bridge (id 0) only when no client
command waits; target hold 2 s from a client's `:Sr`/`:Sd` until its `:MS`/`:CM` (other clients' `:Sr :Sd :MS :CM`
wait, their other commands pass); None-shape commands complete on send; Unknown waits for `#` or 150 ms silence, max
1 s, and is abandoned at once when STOP is queued; known shapes time out at 1 s (Robin silent) with no reply to the
client; replies routed only to the sender; per-client queue ≤ 8 (over → refuse with `0`).

- [ ] Step 1: tests with a fake port/sink and a manual clock: `ArbiterTest.OneInFlight`, `ArbiterTest.RoutesReplyToSender`,
      `ArbiterTest.RoundRobinTwoClients`, `ArbiterTest.StopJumpsQueue`, `ArbiterTest.StopAfterKnownReplyEnds`,
      `ArbiterTest.StopAbandonsUnknown`, `ArbiterTest.StopBypassesTargetHold`, `ArbiterTest.TargetHoldBlocksOtherTarget`,
      `ArbiterTest.TargetHoldPassesReads`, `ArbiterTest.TargetHoldExpiresAfter2s`, `ArbiterTest.GotoReplyBothForms`
      (`0` and `1Below horizon#`), `ArbiterTest.UnknownEndsOnSilence150ms`, `ArbiterTest.RobinSilentTimesOutAndContinues`,
      `ArbiterTest.DisconnectReleasesHoldAndInFlight` (late reply bytes dropped), `ArbiterTest.BridgePollsOnlyWhenIdle`,
      `ArbiterTest.QueueFullRefuses`.
- [ ] Step 2: run → fail; implement; run → pass.
- [ ] Step 3: commit `feat(bridge): arbiter shares the robin link between clients`.

### Task B4: `:XN` status poller

**Files:** Create `bridge/src/core/XnPoller.hpp/.cpp`; Test `test_xn_poller.cpp`

**Interfaces — Produces:**
```cpp
namespace bridge {
enum class Mode : uint8_t { Off = 0, Hotspot = 1, OwnWifi = 2, Connecting = 3 };
enum class OwnWifi : uint8_t { Auto = 0, On = 1, Off = 2 };
struct NetState { Mode mode; uint8_t clients; int8_t rssi; uint32_t ipv4; char ssid[33]; };
size_t buildXnm(const NetState &s, char *out, size_t cap);   // ":XNM2,1,0#"
size_t buildXni(uint32_t ip, char *out, size_t cap);         // ":XNI192.168.4.1#"
size_t buildXnn(const char *ssid, char *out, size_t cap);    // sanitised, ≤ 20 chars
bool parseXng(const char *reply, size_t n, OwnWifi &out);    // "0#" "1#" "2#"
class XnPoller {   // decides which poll is due; ~1 s cycle M, I, N, G; I/N only when changed or every 10 s
 public:
  size_t next(const NetState &s, uint32_t nowMs, char *out, size_t cap);  // 0 = nothing due
};
}
```
- [ ] Step 1: tests: `XnTest.XnmClampsRanges` (clients > 9 → 9, rssi < -127 → -127, > 0 → 0), `XnTest.XnnReplacesHashAckControl`,
      `XnTest.XnnCutsTo20KeepsSpaces`, `XnTest.XniFormats`, `XnTest.ParseXngValidAndInvalid`, `XnTest.PollerCycleTiming`.
- [ ] Step 2: run → fail; implement; run → pass. Step 3: commit `feat(bridge): xn status poll builder`.

### Task B5: WiFi policy and credentials

**Files:** Create `bridge/src/core/WifiPolicy.hpp/.cpp` (pure state machine), `bridge/src/net/Wifi.cpp/.hpp`
(Arduino `WiFi` + `Preferences` glue, mDNS `oae`); Test `test_wifi_policy.cpp`

**Interfaces — Produces:**
```cpp
namespace bridge {
struct WifiInputs { bool haveCreds; bool staConnected; OwnWifi ownWifi; uint32_t nowMs; };
enum class WifiAction : uint8_t { None, StartSta, StartAp, StopAp, StopSta };
class WifiPolicy { public: WifiAction step(const WifiInputs &in); Mode mode() const; };
constexpr const char *kDefaultApSsid = "OAE-Bridge";
constexpr const char *kDefaultApPass = "oae12345";
constexpr uint32_t kStaTimeoutMs = 20000;
}
```
Rules (the default is On, also before the first `:XNG#` answer): Off → STA only, retry forever; On → AP always (STA too when creds exist); Auto → STA first, AP after 20 s
without connection, keep trying STA in the background, AP stays up once started until the next boot (no flapping);
no creds → Auto/On start AP at once. Credentials and AP password in NVS namespace `oae`; AP password ≥ 8 chars.

- [ ] Step 1: tests `WifiPolicyTest.AutoStartsApAfter20s`, `.AutoNoCredsStartsApAtOnce`, `.OnAlwaysAp`,
      `.OffNeverAp`, `.ApDoesNotFlapWhenStaReturns`, `.HotspotLostMidSessionAutoFallsBack`, `.OwnWifiChangeFromLcdApplies`.
- [ ] Step 2: run → fail; implement policy; run → pass; implement glue (compile-only check via gate build).
- [ ] Step 3: commit `feat(bridge): wifi policy, nvs credentials, mdns`.

### Task B6: Servers: HTTP, WebSocket, TCP :4030, Robin UART

**Files:** Create `bridge/src/core/OriginCheck.hpp/.cpp`; `bridge/src/net/Http.cpp/.hpp` (static LittleFS gzip,
`/api/info`, `/api/wifi`), `bridge/src/net/Ws.cpp`, `bridge/src/net/Tcp4030.cpp`, `bridge/src/hw/RobinUart.cpp`
(implements `RobinPort`, pins from the spike); wire everything in `main.cpp`. Test `test_origin_check.cpp`.

**Interfaces — Produces:**
```cpp
namespace bridge {
// True when a WebSocket upgrade may proceed: no Origin header (non-browser), or Origin is http://<host> where host is
// the bridge's current IPv4, "oae.local" or "192.168.4.1" (optional :80). Anything else (other sites, https://) false.
bool originAllowed(const char *origin /*nullable*/, uint32_t bridgeIp);
}
```
API: `GET /api/info` → `{"version":"<kBridgeVersion>","mode":0..3,"ip":"a.b.c.d","ssid":"…","defaultPass":true|false}`;
`POST /api/wifi` JSON `{"ssid":"…","pass":"…"}` (hotspot) or `{"apPass":"…"}` (≥ 8 chars, else 400), stores to NVS,
applies after reply. Each WebSocket/TCP client gets a framer feeding the arbiter; replies via `ClientSink`. A third
WebSocket or TCP client is closed at once (limits in Global Constraints). If `spike-bridge.md` says Android drops the
own AP, add the connectivity-check responder here (DNS catch-all on the AP + `204` on `/generate_204`, `200` "Success"
on `/hotspot-detect.html`), AP mode only.

- [ ] Step 1: tests `OriginCheckTest.AllowsBridgeIp`, `.AllowsOaeLocal`, `.AllowsMissingOrigin`, `.RejectsOtherSite`,
      `.RejectsHttpsSameHost`, `.RejectsLookalike` (`http://oae.local.evil.com`).
- [ ] Step 2: run → fail; implement; run → pass. Build the servers; gate builds `esp32s3cam`.
- [ ] Step 3: bench (needs board + Robin): `:GVP#` over the WebSocket and over :4030 (`nc` from a laptop on the AP),
      both at once; LCD Network page shows Own WiFi, client count, IP, then Hotspot after storing credentials.
- [ ] Step 4: commit `feat(bridge): http, websocket and tcp 4030 through the arbiter`.

### Task B7: Phone updates and the first-run page

**Files:** Create `bridge/src/net/Update.cpp` (`POST /api/update?target=app|fs`, Arduino `Update`, reboot after
success); `app/index.html`, `app/net.js`, `app/text.js` (EN/TR): a minimal page until `webui-core` — connection
state, Network form (hotspot name/password, AP password), banner "WiFi password is the default — change it" /
TR "WiFi parolası varsayılan — değiştirin" while `defaultPass` is true, version mismatch warning, Update form (two
file pickers); `bridge/tools/build_fs.sh` (gzip `app/` into `bridge/data/`, then `pio run -e esp32s3cam -t buildfs`).

- [ ] Step 1: bench: upload a new bridge `.bin` and a LittleFS image from an iPhone and an Android phone with no PC;
      the bridge reboots into them; a wrong file (e.g. a JPEG) is refused and the old image keeps running.
- [ ] Step 2: bench: first run with blank NVS → AP `OAE-Bridge`, banner shown; change AP password → banner gone after
      rejoin; store hotspot → bridge joins it within 20 s on the next boot.
- [ ] Step 3: commit `feat(bridge): phone upload updates and first-run network page`.

### Task B8: Docs (release docs pass, feature-workflow phase 7 step 0)

**Files:** `docs/architecture.md` (§2 diagram text, §6: plain HTTP, arbiter, `:XN` unchanged, Pages hop, default
WiFi; §7: app served over HTTP, no service worker, Pages hop; §8 slices table from design §11), root `CLAUDE.md`
(dated decision lines for D1, D2, D6, D7 superseding the HTTPS/CA and one-client wording), `README.md` (first run:
join `OAE-Bridge` / `oae12345`, open `http://192.168.4.1`, change the password; phone updates), `docs/wiring.md`
(ESP32 UART GPIOs, board, flash size), `BACKLOG.md` (bridge slice item → CHANGELOG; spike follow-ups),
`CHANGELOG.md` `[Unreleased]`, a `bridge/CLAUDE.md` (layout core/net/hw, commands, the reply-shape rule).

- [ ] Step 1: write the changes; drift check: every path named in README and the CLAUDE.md files exists.
- [ ] Step 2: `bash tools/gate.sh` → green; commit `docs: bridge core over plain http, arbiter, first run`.

---

## Slices 5-8 (outlines; each re-planned when it starts)

- **5 `camera-live`** (after 3, 4): camera task on the second core; MJPEG on its own port (`/stream`); `/api/cam`
  resolution/exposure/gain; capture full frames to SD; minimal Camera page in `app/`. Tests: pure settings
  validation in `core/`; bench fps with the arbiter busy.
- **6 `webui-core`** (after 2, 4): pages from design §7 (Status, Main menu, Point + catalog, Adjust + Options + jog
  pad, Settings: Setup with phone time/location and Polar alt, Network, `:XC` rows); time rules (push when unset; off
  > 2 s pushes only when idle and not synced, else the "clears Sync" prompt); jog stop on pointer up, page hide, socket
  loss; `pages/loc.html` + GitHub Actions Pages deploy, return-address allowlist (10/8, 172.16/12, 192.168/16,
  `*.local`, `http://` only), postMessage origin check; EN/TR. Needs a JS test runner decision (no global tools: a
  portable Node in `.tools/` or tests in the browser), made in that slice's plan.
- **7 `camera-stack`** (after 5; re-decided if the camera test says so): ESP32 translation-only stack at ~800x600 into
  a uint16 PSRAM accumulator, every full frame to SD, preview JPEG, phone-side stretch in WebGL and save.
- **8 `focus-esp32`** (after 4): ULN2003 on 4 GPIOs, the bridge answers `:F…` itself (arbiter intercepts them), the
  LCD focus queue via a new `:XN` command (firmware side in the same slice), example config switches the Robin focus
  off.
