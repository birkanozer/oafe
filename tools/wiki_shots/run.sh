#!/usr/bin/env bash
# Phone page screenshots for the wiki: serves app/ with a mock bridge (serve.py) and shoots every job in jobs.py with a
# headless Edge (BROWSER=<path to Chrome/Edge> elsewhere) into docs/wiki/images/web-NN-<page>-MM-<screen>.png (names:
# jobs.py). Needs tools/lcd_render/render.sh run first (its lcd_render binary prints the settings rows the mock serves).
# Optional: a name filter, e.g. run.sh camera (a full run deletes the old web-*.png first and writes the below-the-fold
# report: FOLD_REPORT=<file>, default tools/wiki_shots/.out/below-the-fold.md, git-ignored).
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
[ -n "${1:-}" ] || [ "${SHOT_AUDIT:-}" = 1 ] || rm -f "$root"/docs/wiki/images/web-*.png  # a full run: no shot of a dropped job stays behind
# the below-the-fold report of a full run (FOLD_REPORT=<file> picks where; a filtered run writes none)
mkdir -p "$here/.out"
[ -z "${1:-}" ] && export FOLD_REPORT="${FOLD_REPORT:-$here/.out/below-the-fold.md}" && echo "below-the-fold report: $FOLD_REPORT"
"$py" "$here/shoot.py" "$root/docs/wiki/images" "http://127.0.0.1:$port" "${1:-}"
