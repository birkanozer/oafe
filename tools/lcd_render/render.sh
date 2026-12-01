#!/usr/bin/env bash
# Builds tools/lcd_render (the real LCD UI code + U8g2 on the host, MinGW g++ from .tools/ or any g++ on PATH), renders
# every LCD screen to docs/wiki/images/lcd-*.png (4x, crisp pixels) and refreshes the generated tables (settings, phone
# page fields) in docs/wiki/Field-Reference.md (tools/wiki_fields.py). U8g2 comes from the robin_e3 build's library folder: run
# `.venv/Scripts/pio.exe pkg install -e robin_e3` in firmware/drive first (the gate's robin_e3 build also fetches it).
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export PATH="$root/.tools/mingw64/bin:$PATH"
u8g2="$root/firmware/drive/.pio/libdeps/robin_e3/U8g2/src/clib"
if [ ! -f "$u8g2/u8g2.h" ]; then
  echo "U8g2 not found in $u8g2: run '.venv/Scripts/pio.exe pkg install -e robin_e3' in firmware/drive first" >&2
  exit 1
fi
py="$root/.venv/Scripts/python.exe"
[ -x "$py" ] || py="$root/.venv/bin/python"
build="$root/tools/lcd_render/.build"
mkdir -p "$build/obj" "$build/pbm"
src="$root/firmware/drive/src"
# U8g2 once (it does not change): one object per C file, then the UI code and the renderer on every run.
if [ ! -f "$build/libu8g2.a" ]; then
  for f in "$u8g2"/*.c; do
    gcc -c -O1 -w -I"$u8g2" "$f" -o "$build/obj/$(basename "$f" .c).o"
  done
  ar rcs "$build/libu8g2.a" "$build"/obj/*.o
fi
g++ -std=gnu++17 -O1 -Wall -I"$src" -I"$u8g2" "$root/tools/lcd_render/main.cpp" "$src"/core/ui/*.cpp "$src"/core/*.cpp "$src"/core/types/*.cpp \
  "$build/libu8g2.a" -o "$build/lcd_render"
rm -f "$build"/pbm/*.pbm
"$build/lcd_render" "$build/pbm"
"$py" "$root/tools/lcd_render/png.py" "$build/pbm" "$root/docs/wiki/images"
"$build/lcd_render" --settings-md > "$build/settings.md"
"$py" "$root/tools/wiki_fields.py" "$build/settings.md"
