#!/usr/bin/env bash
# Join the Link's own access point, run files.sh with each given extra query, then rejoin home WiFi (the access point
# has no internet). Usage: ap.sh <label> ["" "&nodelay=1" ...]. Needs Own WiFi On (:XCS4,1#).
S=$(cd "$(dirname "$0")" && pwd)
[ -f "$S/local.env" ] && . "$S/local.env"  # git-ignored: OAFE_HOME_SSID, OAFE_REPO, OAFE_PY (see local.env.example)
: "${OAFE_HOME_SSID:?set OAFE_HOME_SSID (the WiFi to rejoin) in local.env}"
L=$1; shift
netsh wlan disconnect >/dev/null
for i in $(seq 1 24); do netsh wlan show networks | grep -q OAFE-Link && break; sleep 5; done
netsh wlan connect name=OAFE-Link ssid=OAFE-Link >/dev/null; sleep 6
for x in "$@"; do
  netsh wlan show interfaces | grep -q "SSID *: OAFE-Link" || { echo "NOT ON OAFE-Link, stop"; break; }
  H=192.168.4.1 bash $S/files.sh "$L" "$x"
done
netsh wlan show interfaces | grep " SSID"
netsh wlan connect name="$OAFE_HOME_SSID" ssid="$OAFE_HOME_SSID" >/dev/null; sleep 6
netsh wlan show interfaces | grep " SSID"
