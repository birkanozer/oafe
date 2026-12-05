# Round v0.20 — progress ledger

Controller: main loop. Briefs and reports: scratchpad `round-v0.20/` (not committed).

## Rulings

- 2026-12-04 Stall measurements before any code (design.md §1): 60 s / ~20 s bursts, router clean, loop not starved,
  camera size has no effect. The camera is no longer the main suspect.

- 2026-12-04 User: plan approved; Claude flashes the A1 diagnostic Link build over COM8 (after the user confirms the
  15 V link cable is unplugged); Own WiFi Auto becomes the row default (stored choice kept), open point B option 1.

## Log
- A1 dispatched (sonnet/high, in place); A3+A4 dispatched (sonnet/high, worktree ../oafe-wt/A3, branch wt/A3)
- pio.exe shim reinstalled (uv, platformio 6.2.0): stock gate works again; drop the BACKLOG Later tooling note in Z
- A1 done 76a1896 (DONE_WITH_CONCERNS: stopCamera window, ws padding, Windows ping spacing, :4030 kicks uncounted)
- Bench 2026-12-04: A1 flashed over COM8 (custom build on the Link now; official image goes back at the end of the round). Camera off: bursts unchanged -> camera ruled out (design.md §1)
- A1 review: 1 Important (queued session leaks claim when camera off) + 6 minor -> fix round 1 sent
- A1 fix 04e248a (refuseQueued nocam, counters in-lock, logs): checked by controller; A1 closed. Stock gate EXIT 0
- A2 dispatched (opus/high, in place). :XNF reply unchanged (version skew); cadence from motion + 10 s after an order
- A3+A4 done on wt/A3 (c082fd7, 3a488fc), gate EXIT 0; :XU# field 14 = AZ/ALT limit-refusal count (implementer's addition, under review); B1 fields go after it
- A2 done 56ffaae, gate EXIT 0; mock-checked polls stop, grace STOP-only; review dispatched
- A3 review: field 14 kept; 1 Important (foreign refusal reads as nothing moved) + minors -> fix round 1 sent
- A3 fix 2ae7b4e checked; merged wt/A3 -> 77b683b (CHANGELOG conflict resolved). A2 review: minors only -> fix round 1 sent
- B1 dispatched (opus/high, worktree ../oafe-wt/B1 off 77b683b)
- A2 fix 37eb690 (96-byte :XU field, pushNow after RA/DEC, mnt resend 900 ms), gate EXIT 0; A2 closed. Phase A complete
- B1 done b2f44fb on wt/B1, gate EXIT 0 (:MT1 0, :CM FAIL#, :SY 0, :hF/:hP silent, :MAA 1; phone Set home all -> :XHPA#); Opus review dispatched
- B1 review (Opus): no Critical; 2 Important (wiki site lines, v0.19 Link focus skew -> doc) + minors -> fix round 1 sent. Ruling: '(Adjust)' hint kept, C1 moves Set home there
- B1 fix b383795; merged wt/B1 (clean). B2 dispatched in place (opus/high); its gate covers the B1 merge
- B4 dispatched (sonnet/high, worktree ../oafe-wt/B4 off d2dc407, no LCD files). Ruling: no JSON route for driver results; the PC reads :XCD over :4030
- User 2026-12-04: runs the stall tests (own AP, phone hotspot, static ARP, driver counters) after the round; Z adds them to bench-test.md 'Network stalls' (driver counters need a console line: add in Z if cheap)
- B4 done 5db9446 on wt/B4, gate EXIT 0. Rulings: :XCD percentages use the LCD's rounding (never 0 if any sample flagged, 100 only if all) so wire = LCD page; existing XC ReplyShape prefix row covers :XCD; formatter in core/DriverCheck. After merge: point UiScreens olPercent at core::flaggedPercent; controller adds the Drivers spreadCycle paragraph to docs/wiki/Drive-LCD-Guide.md (B2 owns that file now). Sonnet review dispatched
- B4 review (sonnet): FIX — non-UTF-8 byte in MeadeParser.hpp, bench wording vs LCD format, Read busy state, per-row v0.19 detection, de/es/fr hint words -> fix round 1 sent. LCD-guide paragraph + olPercent dedupe at merge (controller)
- B4 fix 51b0b65 checked (UTF-8, busy state, per-row v0.19, LCD header words), gate EXIT 0; B4 accepted. Merge of wt/B4 waits until B2 commits (B2 has the main checkout dirty, shared files CHANGELOG/bench-test/wiki)
- Merged wt/B4 (clean) + LCD guide Drivers note 51fd9b6; worktree removed. B2 done 9c88dca (gate EXIT 0); Opus review dispatched. olPercent dedupe goes with the B2 fix round
- B2 review (Opus): code ACCEPT, no lock bypass or swallowed STOP; docs fixed by controller (wiki Adjust table, lx200-extensions Sync on target) + olPercent -> core::flaggedPercent. Rulings: Set home all marks Focus homed without the Link: kept; '≡' lists 'Step': kept; '!' on every screen: consistent. Parked minors -> BACKLOG in Z: (home) tag does not fit Track here in fr/es/tr; SET SITE confirms the default 45N/100E on a never-stored board in two clicks; saver ended by motion (not input) returns to the covered screen
- B2 fixes f006252, gate EXIT 0; B2 closed. B3 dispatched in place (sonnet/high); B5 dispatched in parallel (opus/high, worktree ../oafe-wt/B5 off f006252), both append TextIds as one block for the merge
- B3 done 77ae27b, gate EXIT 0 (re-arm needs set-then-unset; Link fallback without :XNG stays On); sonnet review dispatched
- B3 review: FIX — Link ran as On until the first :XNG, so Auto raised the AP at every boot (docs said otherwise). Ruling: fix in code, the policy waits for the first :XNG or ~5 s, no answer -> On. Parked -> BACKLOG in Z: Drive reset between :SC and :SL leaves date unset; same-tick click with the first :XNM acts as a Status click. Fix round 1 sent
- B3 fix 19c6dc0 checked (AP only through WifiPolicy; boot waits for the first :XNG or 5 s, kOwnWifiWaitMs), gate EXIT 0; B3 closed
- User 2026-12-04: dark frame defaults 10/20/30/40 s x1/x2/x4 (lower gain, more frames preferred over x8); committed by controller. Phone shots of the dark settings re-shot in Z
- B5 done on wt/B5 (0a9429b, 3d084aa), gate EXIT 0 via a wrapper (B5 junctions broken: controller's mklink quoting bug, harmless). Commands :XCI/:XCM/:XCR/:XSQ/:XNP. Opus review dispatched
- User 2026-12-05: dark frames per pair default 25 (about 2 h 50 min, 2.9 GB RAW)
- User 2026-12-05: dark default 20 frames (max stays 99), list adds 50 s (15 pairs, ~3 h 20 min); Moon preset -> BACKLOG Later. New slice C4 (opus): session modes Preset (10-50 s, x1/x2/x4, 10/20 shots) / Free / Auto (meter once, lock, ladder 1-50 s), dark advice after Free/Auto
- B5 review (Opus): FIX — Important: set-home/hemisphere/solve-home during a fine move corrupts RA/DEC by degrees (fold first everywhere positions reset); minors: Arbiter slew ownership on refused :XCM, cross-axis fine cut, refused :XCR overwrites run_, AZ/ALT :XCM 1# when nothing started, slow speed into GoTo -> fix round 1 sent. Parked -> BACKLOG: :Q# does not suppress tracking resume after a step/fine move (pre-existing since v0.19)
- User 2026-12-05: C4 is planned in another session; C4 agent stopped here, skipped in this round. Continue C1-C3, Z
- C3 dispatched in place (sonnet). C1/C2 briefs written (C1 adds the phone one-tap site confirm and the Phone icon rename; C2 builds on C1). C1 waits for B5 fix + merge
- C3 done 199c58e (83 hits in tr.js incl. the 4 'montaj', tr.hpp FaultMount 'KUNDAK HATASI'), gate EXIT 0; suffixes spot-checked by controller; C3 closed
- B5 fix 32a91a7 (fold before every position reset, per-axis fine end, Arbiter run_/slew ownership, :XCM 0# when nothing started, saved speed cleared at GoTo/home); Opus scoped re-review running. Merged wt/B5 -> 250401e (CHANGELOG + link CLAUDE.md conflicts combined); gate running. C1 dispatched (opus/high, worktree ../oafe-wt/C1 off 250401e: the main checkout holds the user's other session's uncommitted BACKLOG edit — never stage it)
- B5 re-review (Opus): ACCEPT; B5 closed (sync/re-base/any Set home also end a fine nudge: doc line added)
- User 2026-12-05: speed up. Ruling: C2 runs in parallel with C1 (worktree ../oafe-wt/C2 off e8a70dd; Align content inside today's Align tab, no start.js; controller moves Align into Adjust and drops the Easy start card after C1 merges). Z0 (sonnet, ../oafe-wt/Z0): stall tests 1-4 in bench-test + WiFi driver counter line. One gate per merge; re-review only after risky motion fixes
- Gate on the B5 merge (250401e) EXIT 0; B5 worktree removed
- Z0 2da4da6 merged (stall tests 1-4 in bench-test 'Network stalls'; no counter line: esp_wifi_statis_dump logs to IDF, not the console; test 4 uses status/wifi lines)

## C1 (2026-12-05)
- Implemented 1b58626 on wt/C1, gate green. Review: FIX (RA sign mismatch Step/LCD vs pad; :XSQ not STOP-class at Link; stale :XCR reply race; docs).
- Ruling: RA + = RA increases = east = `:Me` on every surface (BACKLOG spec), `:XCM`/LCD changed to match; readout rises on +. `:XSQ` becomes STOP-class for its client in the Arbiter. Sticky slow focus rate: no change (slower is safe, page sends :F4# first).
- C1 fixes 4e1dd51 + fc84105 (v0.19 :MX fallback sign, lat<=0 southern as the Drive). Re-review ACCEPT. Merged cd9b63e.

## C2 (2026-12-05)
- Implemented 525cbad on wt/C2 (run on the Link in hw/Solve beside paAuto, lease 15 s), gate green. Review: FIX.
  - B1: an LCD STOP between moves was ignored; check `:XU#` tracking before every move.
  - M1: STOP gap between autofocus and the align POST; the page re-enabled `:MT1#`.
  - M2: stage state not reset on "Align again".
  - Minors: docs, reasons, lease renewal, bench text.
