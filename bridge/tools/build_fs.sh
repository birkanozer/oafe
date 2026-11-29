#!/usr/bin/env bash
# Builds the bridge's LittleFS image from app/: every file is gzipped into bridge/data/ as <name>.gz (the bridge serves
# <path>.gz with Content-Encoding gzip), then PlatformIO packs it. Result: bridge/.pio/build/esp32s3cam/littlefs.bin,
# the file to pick under Update > App files on the phone (or `pio run -t uploadfs` over USB).
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
data="$root/bridge/data"
rm -rf "$data"
mkdir -p "$data"
cd "$root/app"
find . -type f ! -name '.gitkeep' | while read -r f; do
  mkdir -p "$data/$(dirname "$f")"
  gzip -9 -n -c "$f" > "$data/$f.gz"
done
cd "$root/bridge"
"$root/.venv/Scripts/pio.exe" run -e esp32s3cam -t buildfs
ls -l "$root/bridge/.pio/build/esp32s3cam/littlefs.bin"
