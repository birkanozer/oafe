#!/usr/bin/env bash
# Local gate: retired-name check, phone page text check, then Motus (firmware/motus) native tests and STM32 build, the OAC loader
# (firmware/loader) build, then Iris (firmware/iris)
# native tests and ESP32-S3 build, then the other controller boards (build only, tools/build_boards.sh).
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
. "$root/tools/pio_env.sh"  # $pio, $py: .venv on Windows / Linux / macOS, else PATH (CI)
"$py" "$root/tools/check_names.py"  # no retired project name in tracked files or file names (seconds)
"$py" "$root/tools/check_app_text.py"  # phone page texts, every language (seconds)
"$py" "$root/tools/check_images.py"  # every committed PNG decodes (seconds)
"$py" "$root/tools/leak_scan.py" --repo --root "$root"  # no personal details in tracked files (the repo is public)
"$py" -m unittest discover -s "$root/tools/tests"  # installer, signing and leak scan tests
cd "$root/firmware/motus"
"$pio" test -e native
if grep -q '^\[env:robin_e3\]' platformio.ini; then
  "$pio" run -e robin_e3
fi
# The OAC loader (docs/loader-protocol.md): built in its own project, bare metal, must fit its 16 KB slot (its linker
# region is 16 KB, so an overflow fails the link; say why, and print the margin either way)
if ! "$pio" run -d "$root/firmware/loader" -e robin_e3_loader; then
  echo "gate: the OAC loader did not build. 'region FLASH overflowed' above means it no longer fits its 16 KB slot"     "(docs/loader-protocol.md): make it smaller, the slot cannot grow (loaders in the field)." >&2
  exit 1
fi
echo "gate: OAC loader $(wc -c < "$root/firmware/loader/.pio/build/robin_e3_loader/firmware.bin") of 16384 bytes"
cd "$root/firmware/iris"
"$pio" test -e native
"$pio" run -e esp32s3cam
# Other controller boards, build only (tools/build_boards.sh)
if [ "${OAC_GATE_SKIP_BOARDS:-0}" != "1" ]; then
  bash "$root/tools/build_boards.sh"
fi
