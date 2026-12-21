# m15-lcd-priority plan · est. 1.5 d · status: built, waits for m08 (approved 2026-12-19)

Design: `design.md`. Branch `feature/m15-lcd-priority` on `feature/m08-lcd-network`. Built, not bench-tested.
Read `firmware/drive/CLAUDE.md` (upstream guide) before touching Drive code; upstream diffs small and guarded.

- **t01 Drive (opus).** The LCD-move flag with its start latch in `UiMountAdapter`; the pure command classifier +
  the pre-dispatch gate in `processCommand`; the new GotoVerdict text; `:XU#` field 20 (21 since t06). Native tests: the latch
  (moving seen, never seen, STOP, GoTo ending in Tracking clears in the same `:XU#` reply), the classifier against the real parser for both lists.
- **t02 Link (sonnet).** `lxParseXuMotors` field 20, 21 since t06 (absent = 0), run ends with "LCD in use", guiding pauses, arbiter
  passes the refusal; native tests.
- **t03 page (sonnet).** `parseXu` + banner + `MS_REPLY`; five languages; mock; wiki shots.
- **t04 docs (sonnet).** `docs/lx200-extensions.md`, wiki LCD and phone pages, CHANGELOG.
