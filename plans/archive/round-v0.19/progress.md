# Round v0.19 — progress ledger

Controller: main loop. Briefs and reports: scratchpad `round-v0.19/` (not committed).

## Rulings

- 2026-12-03 Scope, one beta at the end, defaults: user approved (plan.md).
- S4a moved to wave 1 (Link only, no page files).

## Log
- F3 merged (15b7fb5, 54b1445); review minors fixed; stale shot web-banner-password.png
- F2 merged (475308a, aa87155, d5de9a3); fetchRetry dropped (ruling); field check stays open
- F1 merged (d56d055, f69cccf). Bench notes: :MT0# during a manual run armed from tracking restarts at arrival; checkRALimit stop does not clear the record; lone step move from idle unexplained
- Ruling: phone wiki shots re-shot once by the controller at the end of the round (task 12); tasks list stale shots. LCD renders go with the task.
- S1 merged (144d02c, c8f833b); minor open: banner lookup refusal leaves #allMsg empty (optional fallback)
- S4a merged (0a5c56e..64dafb6 + nudgeEnd fix). Residual: LCD STOP during Correct ALT/AZ or polar RA turn from idle missed (needs :XU STOP counter)
- Link native on round branch after S4a merge: 604 cases, 603 passed, 1 skipped (first run ERRORED: MinGW not on PATH)
- S3 merged (75e9445..bccdb50). Grey band cause on iOS unverified (html bg + empty-state line added)
- S8: not reproduced (page + real Optics.cpp); host test merged (fc720e6); asking user what they saw
- S8 closed: user 2026-12-03 says it works (misunderstood the flow); BACKLOG item goes, no code change
- F4 added (user 2026-12-03): Auto prefers the hotspot (AP down once linked; scan/join with AP clients when quiet and not moving)
- S2 merged (7e70853..0cb4dd3): level removed, Set home from solve (tracking only, north only, after polar alignment)
- S7 merged (65d1d8a, 332d47a, 5216aea). Not on a real phone yet.
- F4 merged (9f10455..358dbcd)
- S5 merged (6cb18a0..ae0dbc0); style.css conflict: kept S7's removal of select.hbtn
- Integrated gate on cfac9a6: EXIT 0 (Drive 760, Link 616/1 skipped, loader 15588, all boards)
- S6 merged (c0416c6..770e42f): dark run task on a PSRAM stack (suspend + delete at next start), RAWs kept
- Final review fixes merged (340ae77): ask() everywhere, askNo label, Auto AP waits for Link update/catalog, STOP/tracking docs. onStopAll unchanged (documented).
- 2026-12-03 Screens re-rendered (LCD unchanged), phone shots re-shot (7 new, 3 orphans removed), UI audit 5 languages x 4 sizes: no findings. Plan archived.
