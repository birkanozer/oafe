#!/usr/bin/env bash
# File send profiling (OAFE_FILES_PROF build). Usage: files.sh <label> [extra query, e.g. "&nodelay=1"]. H=<ip>.
# Downloads: blast 4 MB, the 875 KB stack.jpg x2, one 9.8 MB FITS; then the Link's "files prof:" log lines.
S=$(cd "$(dirname "$0")" && pwd)
[ -f "$S/local.env" ] && . "$S/local.env"  # git-ignored: OAFE_REPO, OAFE_PY, OAFE_HOME_SSID (see local.env.example)
R=${OAFE_REPO:-$(git -C "$S" rev-parse --show-toplevel)}
PY=${OAFE_PY:-$R/.venv/Scripts/python.exe}
CON="$PY $R/tools/oafe_console.py"
H=${H:-${OAFE_LINK_HOST:-oafe.local}}
X=$2
J="OAFE%2FNIGHTS%2FNODATE%2FSESSIONS%2FS0005_MORNING_0.1s_x1_n10%2Fstack.jpg"
F="OAFE%2FNIGHTS%2F2026-12-06%2FSESSIONS%2F044014_UMA_50s_x4_n20%2F0001.fits"
W='%{http_code} %{size_download}B %{time_total}s %{speed_download}B/s\n'
echo "===== $1 H=$H X=$X $(date +%H:%M:%S)"
ping -n 5 -w 1000 $H | tail -1
echo -n "blast4 "; curl -s -o /dev/null -w "$W" --max-time 40 "http://$H/api/prof/blast?mb=4$X"
for i in 1 2; do echo -n "jpg875 "; curl -s -o /dev/null -w "$W" --max-time 40 "http://$H/api/cam/file?path=$J$X"; done
[ -z "$NOFITS" ] && { echo -n "fits98 "; curl -s -o /dev/null -w "$W" --max-time 60 "http://$H/api/cam/file?path=$F$X"; }
$CON log 12 2>/dev/null | grep "files prof" | cut -c1-230
