#!/usr/bin/env bash
# Phone page screenshots for the wiki: serves app/ with a mock bridge (serve.py) and shoots every job in jobs.py with a
# headless Edge (BROWSER=<path to Chrome/Edge> elsewhere) into docs/wiki/images/web-*.png. Needs tools/lcd_render/render.sh
# run first (its lcd_render binary prints the settings rows the mock serves). Optional: a name filter, e.g. run.sh camera.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
here="$root/tools/wiki_shots"
py="$root/.venv/Scripts/python.exe"
[ -x "$py" ] || py="$root/.venv/bin/python"
bin="$root/tools/lcd_render/.build/lcd_render"
[ -x "$bin" ] || [ -x "$bin.exe" ] || { echo "run tools/lcd_render/render.sh first" >&2; exit 1; }
xcl="$(mktemp)"
"$bin" --xcl > "$xcl"
port=8790
"$py" "$here/serve.py" "$root/app" "$port" "$xcl" &
srv=$!
trap 'kill $srv 2>/dev/null; rm -f "$xcl"' EXIT
sleep 1
"$py" "$here/shoot.py" "$root/docs/wiki/images" "http://127.0.0.1:$port" "${1:-}"
