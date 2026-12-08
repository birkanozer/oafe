#!/usr/bin/env bash
# Bench measurements against the Link over home WiFi. Usage: bench.sh <label>. Appends to bench.log.
S=$(cd "$(dirname "$0")" && pwd)
[ -f "$S/local.env" ] && . "$S/local.env"  # git-ignored: OAFE_REPO, OAFE_PY, OAFE_HOME_SSID (see local.env.example)
R=${OAFE_REPO:-$(git -C "$S" rev-parse --show-toplevel)}
PY=${OAFE_PY:-$R/.venv/Scripts/python.exe}
CON="$PY $R/tools/oafe_console.py"
H=${H:-${OAFE_LINK_HOST:-oafe.local}}
L=$S/bench.log
exec >> $L 2>&1
echo "===== $1 $(date +%H:%M:%S)"
$CON status 2>/dev/null | grep -E "^link|^memory|^ws"
echo "-- ping 40"
ping -n 40 -w 2000 $H | grep -o "time[=<][0-9]*ms" | grep -o "[0-9]*" | sort -n | awk '{a[NR]=$1; s+=$1} END {printf "n=%d avg=%d med=%d p90=%d max=%d\n", NR, s/NR, a[int(NR/2)+1], a[int(NR*0.9)], a[NR]}'
echo "-- GET / x3 (identity)"
for i in 1 2 3; do curl -s -o /dev/null -w "%{http_code} %{size_download}B %{time_total}s exit=%{exitcode}\n" --max-time 60 http://$H/; done
echo "-- GET /api/info x10"
for i in $(seq 1 10); do curl -s -o /dev/null -w "%{time_total} " --max-time 10 http://$H/api/info; done; echo
echo "-- wsburst 8, 8, 3"
$PY $S/wsburst.py $H 8 | tail -1
$PY $S/wsburst.py $H 8 | tail -1
$PY $S/wsburst.py $H 3 | tail -1
echo "-- stack.jpg x2"
P="OAFE%2FNIGHTS%2FNODATE%2FSESSIONS%2FS0005_MORNING_0.1s_x1_n10%2Fstack.jpg"
for i in 1 2; do curl -s -o /dev/null -w "%{http_code} %{size_download}B %{time_total}s %{speed_download}B/s exit=%{exitcode}\n" --max-time 120 "http://$H/api/cam/file?path=$P"; done
$CON status 2>/dev/null | grep -E "^memory|^ws"
$CON log 30 2>/dev/null | grep -E "heap|reserve|lowmem|fail" | tail -12
echo "===== end $1 $(date +%H:%M:%S)"
