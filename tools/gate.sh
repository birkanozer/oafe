#!/usr/bin/env bash
# Local gate: Robin (firmware/robin) native tests and STM32 build, then bridge (firmware/esp32) native tests and ESP32-S3 build.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="$root/.tools/mingw64/bin:$PATH"
pio="$root/.venv/Scripts/pio.exe"
cd "$root/firmware/robin"
"$pio" test -e native
if grep -q '^\[env:robin_e3\]' platformio.ini; then
  "$pio" run -e robin_e3
fi
cd "$root/firmware/esp32"
"$pio" test -e native
"$pio" run -e esp32s3cam
