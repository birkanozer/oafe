# SDD ledger — plan: plans/archive/bridge-webui/plan.md

Spec: plans/archive/bridge-webui/design.md. Branch feature/bridge-core (worktree .claude/worktrees/bridge-core), off dev 3feb929.
Workspace (briefs, reports, packages): .superpowers/sdd/plan/ (git-ignored). Binding context: .superpowers/sdd/plan/constraints.md.

## Scope of this run
User (2026-11-28): "start implementation by orchestrating the subagents". Spike and camera test need the bench (board +
phones), so this run builds the host-testable part of bridge-core: B1-B5.

## Rulings
- Ruling R1: bridge-core B1-B5 start before spike-bridge — they are pure logic, independent of spike answers; only B1's
  board/flash values depend on the spike and are marked "confirm in spike-bridge" — cost if wrong: a few lines in
  platformio.ini/partitions.
- Ruling R2: B6-B8 wait for the spike (pins, library choice, bench steps) — cost: none, they are later tasks.
- Ruling R3: ledger lives here (CLAUDE.md `ledger: plans/<slug>/progress.md`), artifacts in .superpowers/sdd/plan/.

- Ruling R4 (user, mid-run: "make it faster, only tests for modified code, full test at the end"): implementers run
  only their module's bridge native tests; the full gate runs once before the final review. After B1, run B2 ∥ B4,
  then B3 ∥ B5 (disjoint files; each agent stages only its own files) — cost if wrong: an index.lock retry or a
  re-commit.

## Pre-flight scan
| Pair / task | Produces → consumes | Finding |
|---|---|---|
| B1 → B2..B5 | platformio `[env:native]`, `bridge/test/test_core/`, gate runs bridge tests | consistent |
| B2 → B3 | `Shape`, `replyShape`, `isStop`, `isTargetSet`, `endsTarget` | consistent; B3 rules use exactly these |
| B4 → B5 | `Mode`, `OwnWifi` enums in XnPoller.hpp | B5 includes XnPoller.hpp for them; consistent |
| B2 self | `:X` not in table → Hash vs `:XN*` → OneChar | consistent: `:XN*` are table entries |
| B3 self | STOP abandons Unknown vs Unknown silence rule | consistent (design §6) |
| B4 self | poll cycle M,I,N,G | consistent with architecture §6 (~1 s) |
| B5 self | Auto keeps AP once started vs HotspotLostMidSession test | consistent: STA loss before AP start → AP after 20 s |

## Tasks
- Task B1: implemented 8ab788d (DONE_WITH_CONCERNS: junctions re-made, littlefs subtype needs label "littlefs" in
  LittleFS.begin — note for B6/B7). Review dispatched. B2 ∥ B4 dispatched from base 8ab788d.
- Task B1: review — spec ✅, 2 Important (main() in smoke test; ponytail note), fix round 1 dispatched (resume).
- Task B1: fix round 1/5 (2 addressed, 0 open; commits 8ab788d..38f13b7). Ruling R5: the re-review of this
  9-line comment/move diff was read by the controller instead of a reviewer seat (user asked for speed) — cost if
  wrong: the final whole-branch review still covers it.
- Task B1: complete (commits c9d2785..38f13b7, review clean)
- Task B4: implemented 8a5b6af (DONE; native tests need MinGW on PATH). Review dispatched. B5 dispatched (base 8a5b6af).
- Task B4: complete (commits 38f13b7..8a5b6af, review clean; spec ✅, 0 Critical/Important)
- Task B4: minor (deferred): SSID change detection compares 32 bytes, only 20 sent (XnPoller.cpp:96,103)
- Task B4: minor (deferred): Mode cast unchecked (XnPoller.cpp:24)
- Task B4: minor (deferred): clang-format alignment (XnPoller.hpp:36-44, .cpp:73-77)
- Task B4: minor (deferred): tests ignore next() return, may read stale buf (test_xn_poller.cpp:117-137)
- Task B4: minor (deferred): comment claims an unasserted fact (test_xn_poller.cpp:163)
- Task B2: implemented 08181bf (DONE_WITH_CONCERNS). Framer header-only (no .cpp: template). Code beat doc in 3
  places (:MG None, :XS None, :CM Hash).
- Ruling R6: `:SC` gets its own `Shape::DateReply` ('0' or '1…#…#', two '#') instead of GotoReply — the OAT reply
  has a second '#' after 30 spaces that would corrupt the next reply — cost if wrong: one enum value.
- Ruling R7: isStop stays the five spec commands; `:Qa#` waits its turn (a few ms) — cost if wrong: one table line.
- Ruling R8: B3 also discards Robin bytes that arrive with nothing in flight (defence against stray tails).
- Task B2: fix c370939 (DateReply). Review dispatched (package review-B2.diff). B3 dispatched on opus/high (safety core).
- Task B5: implemented 05799d4 (DONE; extras validApPass/validStaCreds, StopSta on cleared creds). Review dispatched.
- Task B5: review — spec ✅, 1 Important (setSleep(false) for STOP latency); fix round 1 dispatched with 2 cheap minors
  (persistent(false), putString result).
- Task B5: fix round 1/5 (1 addressed + 2 minors, 0 open; commit 21ab26a; controller-read re-review per R5)
- Task B5: complete (commits 05799d4..21ab26a on B5 files, review clean)
- Task B5: minor (deferred): mDNS ponytail lacks ceiling; begin failure not retried (Wifi.cpp:60)
- Task B5: minor (deferred): setCreds/setApPass write globals read by loop(); single-task rule undocumented (Wifi.cpp:78-101) — B6 must call them from loop context or add a pending flag
- Task B5: minor (deferred): clearCreds() has no caller (Wifi.cpp:89)
- Task B5: minor (deferred): clang-format alignment (Wifi.cpp:19-21, Wifi.hpp:10-13)
- Task B5: minor (deferred): missing tests: creds cleared in Auto/On; creds appear while AP up
- Task B2: review — spec ✅, 1 Important (refused tail re-framed at ':'). Ruling R9: discard to next '#' after a
  refusal, like the firmware — the brief's "resync at next ':'" would forward fragments (Review Focus 3 says never
  forward half) — cost if wrong: none. Fix round 1 dispatched with NUL-terminated buffer + exact-shape test pairs.
- Task B2: fix round 1/5 (1 addressed + 2 minors, 0 open; commits c370939..47151e7; controller-read re-review per R5)
- Task B2: complete (commits 8a5b6af..47151e7 on B2 files, review clean)
- Task B3: implemented 0525128, 8d9ce06 (DONE_WITH_CONCERNS; 61/61 native). Automated commit security review raised
  3 findings (':' mid-command differential, late bytes after timeout misrouted, STOP waits behind slow known reply).
- Ruling R11: STOP drops all queued `:M…` moves (any client; `0` to those expecting a reply) and never waits > 20 ms
  behind an in-flight command (orphan + drain) — "STOP first" must also mean no stale move after it — cost if wrong: a
  queued GoTo from another client is cancelled by someone's STOP, which is what STOP means.
- Ruling R12: after a timeout, drain to 150 ms silence before the next send; framer restarts at a mid-command ':'.
- Task B3: fix round 1 dispatched (resume) before the task review, so the review sees the fixed code.
- Task B3: fix round 1/5 (STOP drop + 20 ms orphan + drain-after-timeout addressed in 6fc3a44; ':' restart refused
  by the implementer with evidence: the Robin does not restart at ':' and the rule would break `:Sr12:00:00#`).
- Ruling R13 (replaces R12's framer half): framer drops spaces inside a command, matching the firmware's space strip —
  the real differential (`:X NM`, `: Q#`, `: Me#`) — cost if wrong: none, the Robin ignores those spaces.
- Ruling R14: a dropped `:MS` replies `1Stopped#` (not `0` = accepted); a dropped held `:MS/:CM` releases the hold.
- Task B3: fix round 2 dispatched (resume).
- Task B3: fix round 2 d462286 (70/70). Task review dispatched on opus/high (package review-B3.diff).
- Full gate at d462286: firmware 566/566, robin_e3 SUCCESS, bridge 70/70, esp32s3cam SUCCESS, exit 0.
- Task B3: review (opus) — spec ❌ (20 ms + one tick), 3 Critical (deadline off-grid; :hP/:hF/focus survive STOP;
  malformed :MG '0' misrouted), 3 Important (dropped-reply order, duplicate STOP list, missing tests).
- Task B3: the two brief readings accepted: "no client command waits" = "none sendable"; under a hold "other commands
  pass" only at the head of that client's queue (per-client order is kept).
- Advisor at round 3: fix the rules, not instances. Ruling R15: no motion-starting command submitted before a STOP
  reaches the Robin; set sourced from firmware handlers, flagged in the ReplyShape table (one source for STOP + moves).
  Ruling R16: one reply per reply-bearing command per client, in order, Robin bytes credited only to their cause;
  dropped = canned slot; queue-full re-decided; every None row audited, malformed forms refused locally.
  Deadline = kStopWaitMs - tick period (named 5 ms).
- Task B3: fix round 3 dispatched (resume); scoped re-review on opus with findings verbatim after; gate re-run after.
- Task B3: fix round 3 17a9c01 (83/83). M and F families flagged motion as a whole with query carve-outs; queue: 8
  real + refusal slots, ring 16 (ponytail). Implementer questions ruled: :Qa# stays out of the STOP class (R7);
  timed-out/orphaned commands get no reply (accepted exception, confirmed); :F1P5# no-reply drop accepted;
  Hash-shape refusal `0` vs `0#` → minor (deferred) for the final fix wave.
- Task B3: minor (deferred): Hash-shape local refusals send bare `0` (no `#`), a `#`-reading client glues it to its next reply
- Scoped re-review of round 3 dispatched on opus; gate re-run at 17a9c01.
- Task B3: fix round 3/5 (6 + spec item addressed, 2 new Important; commit 17a9c01). Gate at 17a9c01 green
  (566/566, robin_e3, 83/83, esp32s3cam).
- Ruling R17: `:XSX/:XSY/:XSM` are motion only with a non-zero value; the zero forms end a manual slew and are never
  dropped by a STOP — cost if wrong: none (zero = stop).
- Ruling R18: a client overflowing its 16-slot ring is kicked (new ClientSink::kick), keeping the reply invariant.
- Task B3: fix round 4 dispatched to a fresh opus implementer.
- Task B3: fix round 4 4f379d2 (fresh opus; 86/86): XSM1 motion, XSX/XSY motion only when non-zero; ring overflow
  kicks via ClientSink::kick; Unknown refusal = no reply in both paths.
- Ruling R19: round 4's scoped re-review is folded into the final whole-branch review (opus), which gets N1/N2
  verbatim — cost if wrong: none, the final review reads the same diff.
- Task B3: complete (commits 47151e7..4f379d2 on B3 files; review findings addressed, verification in final review)
- Final review (opus): fix first — 1 Critical (silent Robin after `:Q#` treated as idle → late reply misrouted),
  6 Important (full queue drops slew-enders; bare `0` to Hash commands; mDNS retry; clearCreds dead; platform
  unpinned; softAP result ignored + AP password printable). N1, N2 ADDRESSED.
- Ruling R20: STOP is written at once even with a reply in flight (Robin answers in order; STOP has no reply); silence
  never ends an owed reply, cap 3 s (bench-tuned) then orphan + 150 ms drain. Replaces R11's 20 ms orphan and R12's
  timeout drain — cost if wrong: a dead Robin blocks clients 3 s per command instead of 1 s.
- Ruling R21: clearCreds and the cleared-creds StopSta path are deleted (no caller in the plan).
- Ruling R22 (after an automated security review flagged the softAP default-password fallback as a downgrade): no
  fallback to the default on softAP failure; keep the stored password and retry from loop(); the default is used only
  when the stored password is missing/invalid — cost if wrong: a stuck AP until the radio recovers.
- Final fix wave: 6baf4d8, 1a5560b, ec96fb4, fb48357 (86/86 native, esp32s3cam clean; platform espressif32@8.0.0).
- Ruling R23 (parked): an Unknown-shape command sent while the Robin is still deaf after a STOP ends on 150 ms silence
  and its late reply could land on the next command — no client we ship sends Unknown commands — cost if wrong: a
  third-party tool's odd command misroutes one reply; revisit with the bench reply-time numbers.
- Ruling R24 (parked → B6): the 2 s target hold can lapse while the holder's command waits under the 3 s reply cap;
  B6 pauses the hold timer while the holder has a command in flight — cost if wrong: two Stellarium+app GoTos at the
  same second could mix targets.
- Scoped re-review of the fix wave dispatched (opus); gate running.
- Fix-wave re-review (opus): all 8 ADDRESSED, no new Critical/Important. Gate at fb48357: firmware 566/566, robin_e3,
  bridge 86/86, esp32s3cam, exit 0.
- Final: minor (deferred): STOPs not merged; tap spam while the Robin is deaf could overrun its 64-byte RX ring (bench)
- Final: minor (deferred): power cut between setCreds writes can pair old SSID with new pass; comment says "never"
- Final: minor (deferred): state() reports OwnWifi while softAP retries
- Final: minor (deferred): one immediate softAP retry in the same pass (apTryMs stamped after the blocking call)
- Ruling R25: B1-B5 done; the branch is not merged — the bridge-core slice still needs B6-B8 (after the spike) before
  its release; the SDD workspace stays until then — cost if wrong: none.
- Final fix wave dispatched (one opus agent, complete list).
- User 2026-11-29: Own WiFi defaults to On. Bridge part ff6f06f (WifiPolicy own_ = On, test). B6 note: the caller's
  `ownWifi` variable must start as OwnWifi::On before the first :XNG answer (the policy takes it from the input).
- Bench: board is ESP32-S3 rev v0.2, 16 MB flash (XMC), 8 MB embedded PSRAM (AP_3v3), native USB-Serial/JTAG on
  COM8. Spike flashed with env esp32s3cam_cdc. B6/B8: flash size 16 MB (partition layout can grow).
- B6 note: after kick(c) the transport must stop feeding that id (no latch in the arbiter).
- Task B3: minor (deferred): family rows drop odd answered spellings (`:F1p#`, `:FBx#`)
- Task B3: minor (deferred): holder whose `:MS#` was refused for a full queue keeps the hold until 2 s
- Task B3: minor (deferred): wrap test comment off by one call (test_arbiter.cpp:635)
- FIRMWARE finding for the user / BACKLOG (from code reading, needs bench): `:Q#` during a manual slew (`:XSX/:XSY`
  runSpeed) may not stop it — AccelStepper stop() does not halt runSpeed — and may hang in waitUntilAllStopped()
  (Mount.cpp:3008-3025). The robin's 64-byte UART RX buffer may overflow on silent-command bursts.
- Bench items for the spike checklist: worst-case Robin reply time (late reply > 1 s + 150 ms lands on the next
  command); whether back-to-back None commands overflow the Robin's serial RX buffer.
- Ruling R10: clients may not send `:XN…` (bridge status channel); refused with `0` in the arbiter — cost if wrong: a
  client tool can no longer fake bridge status, which no client needs. `:XFR` stays allowed (anyone on the WiFi can
  control the mount by design, D7).
- Task B2: minor (deferred): 0x06 inside a command dropped (firmware resets and answers 'P'); documented
- Task B2: minor (deferred): `:gT#` can block 2 min in GPS builds, row lacks ponytail note
- Task B2: minor (deferred): `:MG/:Mg` malformed payload replies '0' though row says None (stray-byte discard covers it)
- Spike sketch done: 1c9e78a on spike/bridge (bridge/spike/, builds; camera + responder build too). User sets UART
  pins, optional STA creds, publishes pages/loc.html. Note for B6: spike uses ESPAsyncWebServer 3.12.1 = LGPL-3.0;
  for the MIT product prefer ESP-IDF esp_http_server (Apache-2.0, has WebSocket) — decide in B6, not GPL-copy but
  static-link obligations.
- Security review (automated) flagged a missing WebSocket Origin check in bridge/spike/src/main.cpp. Acknowledged, no
  change: throwaway bench spike on spike/bridge, never merged; the product's Origin check is B6 (`originAllowed`).
- Spike sketch dispatched (worktree .claude/worktrees/spike-bridge, branch spike/bridge).
- Security review (automated) flagged the fixed default AP password in WifiPolicy.hpp. Acknowledged, no change: the
  user chose a fixed default (D7) over the recommended random-on-LCD option after seeing the tradeoff; mitigation is
  the "default password — change it" banner in B7. Re-raise to the user in the run report.
- Task B1: minor (deferred): report lacks raw output; first full gate at the end is the evidence.
- Bench 2026-11-29: the board boot-looped — its 16 MB flash (JEDEC 20 70 18) trips the prebuilt IDF bootloader's XMC
  startup flow ("XMC flash startup fail ... reboot!"). Spike fix 2507aa5: post-build script patch_xmc_bootloader.py
  patches bootloader.bin to skip that flow; flash mode dio / dio_opi (PSRAM 8 MB works). AP OAE-Bridge up, seen by a
  PC scan. B6 must apply the same workaround to bridge/platformio.ini (or a bootloader built with the XMC check off).

## B6-B8 run (2026-11-29)
- User 2026-11-29: phone joined OAE-Bridge and opened the spike page ("it works"); "continue the development, pick the
  pins yourself, create a config file for easy manipulation of different variables".
- Ruling R26: Robin UART = GPIO41 RX / GPIO42 TX (UART1); focus IN1-4 reserved GPIO1/14/21/47; GPIO43/44 avoided (ROM
  boot log on 43 would reach the Robin), 17/18 camera — cost if wrong: one line in BridgeConfig.hpp; user to confirm
  41/42 on the header silk before soldering.
- Ruling R27: one compile-time header `bridge/include/BridgeConfig.hpp` holds pins and tunables (rebuild to change).
- Ruling R28: the IDF core has no WS pre-handshake hook; accepted workaround: recv override + core/UpgradeGate judges the
  first request, non-granted /ws → 403/503 handler (verified by disassembly in two reads) — bench-check 403/101/503.
- Ruling R29: on the TCP 4030 link, a connection whose first byte is not ':' '#' or 0x06 closes (cross-protocol fetch from web pages).
- Security review: /api/wifi and /api/update need no extra auth (joining the WiFi needs its password; Origin checked);
  unsigned OTA images raised to the user as a decision (block while default pass / signed images).
- Task B6: 22e5099 config, ee67a9d R24 hold pause, fad8c73 servers, 0c3ec7f security follow-up (119/119 native).
- Task B7 part A: 59d29b6 (Update.cpp, app/ first-run page EN/TR, build_fs.sh); route registered in B6 fix round.
- Task B6: review (opus) — spec ❌ C1 (lwIP before init → boot loop), Important I1 kick w/o disconnect, I2 queue_work
  datagram loss, I3 STOP before close dropped, I4 httpd task bounds WS STOP latency; minors (hold cap, wifi seq, UTF-8,
  SSID sanitise + Host check, EINTR). Fix round 1 dispatched (resume), with B7 route registration.
- Task B6: fix round 1/5 — 31d4f3f, da3ffcb (absolute hold cap, not during holder flight; cap cans queued :MS/:CM),
  365c126 (C1 Network.begin, I1-I4, seq on /api/wifi, printable frames/SSID, Host check, EINTR, /api/update route).
- Task B8: 2e853dd docs pass (gate green).
- Re-review (sonnet): C1/I2/M1-M5 ADDRESSED; I1/I3/I4 partial → N1 kick inside onRobinBytes, N2 upload stalls httpd,
  N3 failed fs upload leaves no uploader; minors N5/N6.
- Task B6: fix round 2/5 — c27ff11 (Arbiter::kicked, quiet), 5902f85 (upload deadline 120 s + 16 KB/s, 64 KB refuse
  drain, 409 unless mount quiet 5 s, fallback uploader, I3 closed). 128/128 native.
- Minor (deferred): "quiet" counts only motion the arbiter sent — a long GoTo still slewing does not block an update
  after 5 s; later read the slewing state from the Robin (:XU in fw-ui-protocol).
