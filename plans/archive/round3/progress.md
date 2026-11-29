# Ledger: round 3

- 2026-11-29 SD card test before the round: debug build reports present, 30528 MB, 30503 MB free (FAT32 card from the user). Write/format tests at the end.
- 2026-11-29 Wave 1 dispatched: A fw-items sonnet, B fw-ui-protocol opus, D camera-live opus, E focus-esp32 opus; worktrees ../oae-r3-{a,b,d,e}. No per-task review (user: faster, test at the end).
- 2026-11-29 A done: 7580207 6a389a5 f9b645f (609 tests). Clock HSE 72 with HSI 64 fallback; ADC prescaler /6 fix. Check main checkout local config overrides before flashing Robin.
- 2026-11-29 D done: 782c28b 55249d9 eeb46e9 8bcd4e5 (182 bridge tests). MJPEG :81, /api/cam, capture to DCIM. Longest exposure ~1 frame (60-110 ms): live view only, camera-stack needs re-decision. Sockets 7->6. F needs a frame-access call in hw/Cam.
- 2026-11-29 B done: ce8cfd9 2d6091e e07fcc3 78ac577 (fw 626, bridge 167). Rulings: :MS refusing with clock unset or any fault accepted (matches LCD locks; the page pushes time on connect); :St not clearing sync accepted (LCD rule). Gap: motor/gear settings not in :XC table (backlog).
- 2026-11-29 A, B, D merged in ../oae-r3-int (feature/round3) with no conflicts. C webui-core started early off that merge (opus, ../oae-r3-c), coding to the pinned focus/autofocus contracts. F waits for E.
- 2026-11-29 E done: 4267ec9 fc603a2 6e80c00 2c24310 12c581a (bridge 200, fw 616). LocalResponder answers :F/:MXf on the bridge; :XNF poll; FocusPort API for F. E agent now merging r3/e into integration (JsonLite dedupe, max_uri 24, POST /api/focus -> {ok:true}).
- 2026-11-29 E merged into integration (0ef9c59 + c22cb1d; fw 635, bridge 217). F autofocus dispatched (opus, ../oae-r3-f off c22cb1d).
- 2026-11-29 F done: abf8fcd d351633 f2c6549 647e288 (bridge 245). Merged into integration. Contract additions forwarded to C.
- 2026-11-29 C done: 2481f03..9a69bb2 (page 44.5 KB gz, astro own code, hop consent+nonce). Merged. Open: WS-loss jog gap (bridge must stop a client's jog on disconnect) -> final fix round; catalog rows unchecked; Pages workflow not added.
- 2026-11-29 Gate on merged round 3 green (fw 635, robin_e3 66.9% flash; bridge 245, esp32 38.9% flash). C follow-up 7e14f33 merged (222baa6). Final review split: firmware (opus) + bridge/app (opus).
- 2026-11-29 R firmware review: medium stored RA steps override -> one-time migration if stored == old default; focus motion not Jogging, LCD click stops only focus; FocusLink STOP delivery-safe + stale STOP dropped; footer fit; docs. Accepted: unguarded core/meade edits, flash-emulation wear, no CSS/IWDG. Fix agent in ../oae-r3-fixfw.
- 2026-11-29 R bridge review: HIGH jog survives disconnect -> arbiter per-client jog/focus bits, stops on drop; focus hold moves to LX200 :F+/:F-/:FQ over WS; camera frame deadline; :XNF backoff after 3 misses; STOP latched on reconnect; Pages workflow added (user enables); GO/SYNC locked while moving. Accepted: :81 Host-only (deny-only). Fix agent in ../oae-r3-fixbr.
- 2026-11-29 fixfw done ec4927e 1434c01 e4e49da (fw 648), merged. :XU state 3 no longer covers bridge focus.
- 2026-11-29 fixbr done 95825fb..dce43f1 (bridge 260), merged. Ruling: per-direction last-sender ownership accepted (better than per-client bits). Open: lx200-extensions:242 autofocus moving line; :XSX/:XSY not stopped on disconnect -> backlog. User: test over USB only, no Robin today -> on-device self-test build.
- 2026-11-29 User: phone/Stellarium are optional; Robin owns motion (GoTo, tracking, park, home continue on disconnect). Confirmed: only held jogs and focus runs stop when their client drops.
- 2026-11-29 Robin flashed with round 3 (2209fad tree), Verified OK. SWD: SystemCoreClock 72000000, robinClockPath 1 (HSE). Target 3.27 V.
- 2026-11-29 Self-test 121/121 after fixes 2209fad d61c10d 800ea1a (+3739b4c selftest). OV5640 VGA 22 fps, capture 2560x1920, 32 GB format 8.3 s, heap steady 120 KB, min stack free 2.4 KB (focus saver). AP verified up on normal build. Docs pass dispatched (sonnet).
