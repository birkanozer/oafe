#!/usr/bin/env bash
# Local gate: phone page text check, then Robin (firmware/robin) native tests and STM32 build, then bridge (firmware/esp32)
# native tests and ESP32-S3 build, then the other controller boards (build only, tools/build_boards.sh).
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="$root/.tools/mingw64/bin:$PATH"
pio="$root/.venv/Scripts/pio.exe"
"$root/.venv/Scripts/python.exe" "$root/tools/check_app_text.py"  # phone page texts, every language (seconds)
"$root/.venv/Scripts/python.exe" -m unittest discover -s "$root/tools/tests"  # installer tests (docs/installer.md)
cd "$root/firmware/robin"
"$pio" test -e native
if grep -q '^\[env:robin_e3\]' platformio.ini; then
  "$pio" run -e robin_e3
fi
cd "$root/firmware/esp32"
"$pio" test -e native
"$pio" run -e esp32s3cam
# Other controller boards, build only (tools/build_boards.sh)
if [ "${OAFE_GATE_SKIP_BOARDS:-0}" != "1" ]; then
  bash "$root/tools/build_boards.sh"
fi
