# Ledger: driver-check

Branch `feature/driver-check` off `feature/adjust-per-axis` @ 27179f4, worktree `.claude/worktrees/driver-check`
(tool folders junctioned to the main checkout). Design in `design.md`, user decisions 2026-11-28.

## Tasks

- [x] Task 1 core + Settings > Drivers page (`task1-core-ui.md`) — sonnet/high — 3a9ed82
- [x] Task 2 Mount port, adapter, boot GSTAT clear, docs (`task2-mount.md`) — opus/high — dfd0c8a

## Rulings

- 2026-11-28 Worktree instead of a branch switch: the main checkout is shared with other sessions.
- 2026-11-28 GSTAT reset is reported, not cleared, by the check (cleared once at boot).
- 2026-11-28 Check locked unless Idle; boot driver faults (faultCode 1-3) do not lock it (final review).
- 2026-11-28 Rebased onto dev 314e64a (adjust-per-axis shipped as v0.7.0).
- 2026-11-28 Fix round 1 (task 1 minors) c11f678/669dc61; IFCNT unreadable skips the write proof 5519de6.
- 2026-11-28 Final review (Opus): fix first; all six Important + minors fixed in bdd1a7e (slow legs, no move on reset,
  retry layer dropped, uint16 counters, dead UI removed, fault lock). Notes only: tracking-on microstep switch during
  an RA leg, arrival block between legs, LX200 state during the check.
- 2026-11-28 Not flashed: user is running a tracking test; bench proof (page names the DEC/ALT coil) still open.
