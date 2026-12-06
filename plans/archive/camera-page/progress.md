# Camera page redesign (round v0.21) — ledger

Subagent ledger (feature-workflow / subagent-driven-development). One section per slice: brief file, implementer
report, reviewer verdict, fix rounds, rulings. Raw command output stays out (it goes to the session's scratch folder).

## Status

| Slice | State | Commit | Notes |
|---|---|---|---|
| L1 | done | a0eb372, 34e5f03 | DONE_WITH_CONCERNS: captures/dark runs NODATE on own AP; lang texts and docs still name OAFE/RAW, OAFE/STACK |
| L2 | done | f9c1a3b, b539583 | review approved |
| L3 | done | d1cc0cd, cad9ffb, a92e787 | finder yields to camera jobs; finder focal length |
| L4 | done | bb4b77b, 0456d58, b7d51f1 | re-review passed; controller fixed tx stack 6 KB, queue cleanup, big flag |
| P1 | done | 155ab3e, merge 8bc0b34 | review findings fixed in P2+ |
| P2 | done (P2+) | 61c8684, f3a8152 | merged page slice |
| P3 | done (P2+) | 61c8684, f3a8152 | merged page slice |
| P4 | done (P2+) | 61c8684, f3a8152 | merged page slice |
| P5 | done (P2+) | 61c8684, f3a8152 | merged page slice |
| T1 | done | 5b81115, 622ccd9, 4b4aa9d, merges 04801cb, 076add2 | page side in P2+ |
| T2 | done | see T1, cab2cd8 | one tile walk (core/Solve catWalk) |
| Z | done | 93a6480, d4cda7b, 1138037, 22157d7 | final review fixed; gate exit 0 on 22157d7 |

## Rulings

- 2026-12-06 User: every file and folder name uses UTC (default 1 changed); defaults 2-5 confirmed as written.
  Ruling: the night folder is the evening's UTC date, noon to noon UTC (a night may split east of about UTC+8; accepted).
- 2026-12-06 L1 review (sonnet): spec met, no Critical. Fix round 1: phone time for captures and dark runs, light
  /api/images items (no folder walk), real end_reason, re-stack block marked `restack=`, pre-2020 time 400, orphan stacks
  into the new tree, shots busy rule, dead enum, lang texts sesHint/darkAsk, Link CLAUDE.md core/Nights.
  Parked: SdCheck listOld batching (bench), stack-task path buffer marks (bench), /api/sessions paging (P4 decides).
  Bench (slice Z bench-test steps): first mount of an old card (time, SD stack), /api/images on many nights, FatFs
  directory move across parents, FAT timestamps UTC.
- 2026-12-06 L1 re-review: all 9 ADDRESSED, approved. Gate exit 0 (run by the controller). Rulings: a mount STOP does not
  end a session (as today, decision 0001), so no STOP end_reason; the firmware/link/CLAUDE.md `core/Nights` line moves to
  slice Z. Three Minor carry-overs went into the L2 brief (phoneUtc year cap, STOP comment, capture body comment).
- 2026-12-06 L2 review (sonnet): spec met, approved, minors. Probe exclusion and lock traced clean. Fix round: plan check
  outside the critical section, `have` marks refresh after dark runs, longest status body test, explicit exp>0 guard.
  Parked for the bench: 2 frames dropped after the probe→locked change, 67 ADU black and 5 s probe under a real sky.
  Rulings kept: `"preset":true` marker; off-list preset gets the custom advice; a mismatched existing master counts as
  there (no advice). Notes for P1: `metering` counts as running; Auto start reply has `"id":""` until the lock.
- 2026-12-06 L3 (d1cc0cd) rulings: at the finder the automatic guide loop never blocks other work: solves, Align,
  polar, captures, autofocus and updates preempt it (pause `busy`, resume after the job plus settle, only while
  tracking). A finder preset carries its own focal length for scale, solve window, FITS and graph arcsec. An old
  calibration guiding every session by default after the upgrade is the design. Old page POST start → 409 `auto`.
  Settle default 5 s. docs/architecture.md (guideStopReason, manual start) for slice Z.
- 2026-12-06 Speed-up (user): TL (T1+T2 Link/tool) in a parallel worktree; P2-P5 and the T page parts merged into one
  page slice P2+; no re-review after Minor-only fix rounds.
- 2026-12-06 L3 review (sonnet): spec met, no Critical, 4 Important: finder loop held the camera during pauses;
  `measured` on a finder preset corrupted eyepiece scales; Alt/Az/Polar solve moves did not pause guiding; POST /api/cam
  refused during the auto loop (now a distinct retry token for P1). Fix round with those plus 5 minors; needs a scoped
  re-review (Important). Left: main.cpp dropMotionOf gate, OPT4 blob from d1cc0cd, docs (slice Z).
- 2026-12-06 L3 re-review: all 9 ADDRESSED. One residual (a queued guide pulse could go out in the pass after an
  Alt/Az/polar accept): folded into L4's commit (consume takeDrop before arbiter.tick).
- 2026-12-06 L4 review: Centre by offset GoTo kept (Sync re-bases the Drive's counters; one bad solve would poison every
  later GoTo). Fix round: preview send async off the httpd task, alignGate again before :MS#, directional stop during a
  GoTo cancels its arrival, diverging margin, step() refused during calibration, preview-over-cap token.
- 2026-12-06 TL done in a worktree that started at dev; the agent reset it to eb7b7c4 first. Merged as 04801cb; route
  conflict resolved (max_uri_handlers 56). OpenNGC v20260501 CC BY-SA 4.0 built on device; IAU 2022 list (449 names)
  ships as a table. objects.bin 14 023 objects / 334 KB; stars.ids 8.0 MB. Worktrees start from dev: check the base.
- 2026-12-06 TL review: spec met, no Critical. Fix round (in its worktree, reset to 04801cb): 32-bit overflow in catalog
  number parsing (core and make_objects.py), cone radius capped at min(5°, the optics field), header check at the last
  piece. Deferred: the second stars.bin tile walk (core/Stars vs hw/Solve): make hw/Solve call stars::search after L4's
  fix lands. Page slice must show the IAU and OpenNGC credits (Settings › SD card).
- 2026-12-06 cab2cd8 one stars.bin tile walk. Ruling: a damaged stars.bin now fails the solve with `catalog` (band
  table / tile range checked) instead of reading on silently: accepted, a corrupt catalog should say so.
- 2026-12-06 P1 review: spec met, no Critical, 4 Important (session named after a stale target, Centre failures with
  polar texts, guide graph time marks estimated, zoom not keyboard-reachable) + lows: all folded into P2+. Ruling: the
  graph keeps real time marks; P2+ may add the measured sample period to the guide body (small Link change, host test).
- 2026-12-06 P2+ (61c8684) rulings: no guide "source" picker (the Link has no such setting); the old folder browser
  stays for BACKUP and FIRMWARE under Settings › SD card (backups must stay downloadable); the Arrived card's frame comes
  after the automatic centring (frames are refused while a solve runs). `period` added to GET /api/guide (+480 B RAM).
- 2026-12-06 P2+ review: 3 Important (settings messages erased by the poll, objects build waiting text, dead Files
  delete branch) + lows, fixed in f3a8152 (also master dark .txt sidecar deleted with it); re-review all ADDRESSED.
- 2026-12-06 Z1 harvest (docs pass): L4's parity answer recorded in CLAUDE.md Decisions: no Drive or LCD change, the
  Link reacts to an LCD or Stellarium GoTo through :XU#. Numbers carried into the docs: Auto background target 170 ADU
  (black 67 ADU), 5 s probe (L2); nudge 5″ by :XCM at the Guide rate (L4). Wiki Files-and-Sessions renamed
  Images-and-Sessions with a stub; Field-Reference (generated) and the shots left for Z2.
- 2026-12-06 Final whole-branch review (opus): fix first, 1 Important (nudge cancelled by Keep centred's yield race,
  fails safe) + 13 Minor; no Critical; no parked item needs fixing before beta; /api/sessions has no caller: deleted.
  Fix round dispatched. Housekeeping before the squash: remove the agent worktrees and branches; never commit .claude/.
- 2026-12-06 Final fix round 1138037: all review findings + Optics finder checkbox, guide graph marks, shot naming docs.
  Known limit to BACKLOG: catalog builds wait while automatic guiding runs at the finder (guiding counts as moving).
- 2026-12-06 Round complete on feature/camera-page (28 commits over dev). Gate exit 0 on 22157d7 (drive 816/816, link
  776/777 + 1 skipped, all boards, loader 15588/16384, images 117 / 0 problems). Waiting for the user's go to squash into
  dev and cut v0.21.0-beta.1.
- 2026-12-06 Review of 9106c22 + 1138037: 1 Important — the catalog stopReason widening also removed the memory hand-over
  (builds give back PSRAM/internal RAM by stepping aside), so a Frame/finder loop could fail lowmem during a build.
  Ruling: revert to stepping aside for every camera loop (builds at the finder already wait on mountMoving, so the
  widening bought nothing). Minors: cameraTaken() adds darks::running()/hold and session::imaging(); dark-pair guard
  case-insensitive; dead Kind::Sessions/offset removed. session.txt missing fields -> BACKLOG.
- 2026-12-06 3ad4f54: catalog widening reverted, cameraTaken covers sessions and dark runs, dark guard case-insensitive. Gate exit 0. Round ready for the user's release go.
