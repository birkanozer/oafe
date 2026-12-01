## What and why

<!-- One or two sentences. Link the issue. -->

## Checks

- [ ] `bash tools/gate.sh` passes (CI runs it too)
- [ ] `CHANGELOG.md` [Unreleased], and `docs/` / `docs/wiki/` for anything user-visible
- [ ] No local data: no WiFi names or passwords, no git-ignored local config, no personal paths

## Board changes (skip otherwise; docs/boards.md "How a board gets on the list and moves up")

- Status move: <!-- e.g. Planned -> Built, not tested -->
- [ ] Pins file with a vendor source cited for every pin (docs/porting-a-board.md), nothing copied from Marlin or Klipper
- [ ] Env in `platformio.ini` and `tools/build_boards.sh`; it builds
- [ ] Moving to Under testing: the board's line in `tools/release_matrix.txt`; `bash tools/build_release.sh` builds it
      and the leak scan passes
- [ ] Bench-test report (board report issue): <!-- link -->
- [ ] `docs/boards.md`, the README table and `docs/wiki/Supported-Boards.md` updated together
