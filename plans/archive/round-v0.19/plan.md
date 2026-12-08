# Round v0.19 — plan

Spec: `design.md`. Ledger: `progress.md`. Execution: subagent-driven, one implementer per task (Sonnet/high; Opus/high
for S2, S4 and S5), a Sonnet reviewer per task, an Opus final review. Gate per task: `bash tools/gate.sh`.

## Branches

Round branch `feature/round-v0.19` off `dev`. Parallel tasks run in their own worktrees branched from the round
branch and are merged back into it by the controller after review. Squash into `dev` at release.

## Tasks

| # | Task | Wave | Model | Depends on |
|---|---|---|---|---|
| 1 | F1 step move ends in the state it started (idle stays idle, tracking returns to tracking) + host test | 1 | sonnet | – |
| 2 | F2 `fetchUrl`: log host and step, one retry on a network error | 1 | sonnet | – |
| 3 | F3 WiFi default-password Ignore (Link NVS, shown again when the password returns to a default) | 1 | sonnet | – |
| 4 | S1 Update all (download+verify both, Drive first, then Link slot select; banner while the Drive is older) | 2 | opus | 2 |
| 5 | S2 Remove the MPU-6050 (Drive, LCD, Link, page, docs, wiki) + Set home from solve | 2 | opus | 1 |
| 6 | S4a Correct AZ + automatic polar loop + guide-drift polar correction, Link side and host tests | 1 | opus | – |
| 7 | S3 One STOP bar + grey band | 3 | sonnet | 5 |
| 8 | S5 Align tab, Camera page, UI audit "?" lines, S4 page parts, wiki + shots | 4 | opus | 5, 6, 7 |
| 9 | S6 Create dark frames | 5 | sonnet | 8 |
| 10 | S7 Own select sheet | 5 | sonnet | 8 |
| 11 | S8 Optics presets repro (and fix) | 5 | sonnet | 8 |
| 12 | Final review, docs pass (BACKLOG, CHANGELOG, wiki, CLAUDE.md decision update for the MPU-6050), gate | 6 | opus | all |

## Release

User decision 2026-12-03: one beta at the end, `v0.19.0-beta.1`, after task 12. Tagging, signing and publishing wait
for the user's go. `main` is not touched.

Defaults confirmed by the user 2026-12-03: dark presets 10/20/30/50 s at x1/x4/x8, 10 frames each; polar loop under
3 arcmin, at most 5 rounds, stop if the error grows twice in a row; drift nudge cap 2 arcmin per nudge, 20 arcmin per
night.

Worktrees: the controller creates them under `<repo>-wt/<task>` (next to the main checkout) on branch `wt/<task>` from the round
branch, with junctions to the main checkout's `.venv`, `.pio-core` and `.tools` (the gate and `core_dir` need them).
