#!/usr/bin/env bash
# Build-only check of the controller boards that are not the bench board (docs/boards.md: "Built, not tested").
# tools/gate.sh runs it after the main builds; OAFE_GATE_SKIP_BOARDS=1 skips it there (about 2 min per board).
# A board env added to firmware/robin/platformio.ini goes into BOARDS below.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
pio="$root/.venv/Scripts/pio.exe"
BOARDS=(skr_mini_e3_v2 skr_mini_e3_v1_2 robin_nano_v3)
cd "$root/firmware/robin"
for env in "${BOARDS[@]}"; do
  "$pio" run -e "$env"
done
