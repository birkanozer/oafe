#!/usr/bin/env bash
# Builds tools/lcd_render (the real LCD UI code + U8g2 on the host, MinGW g++ from .tools/ or any g++ on PATH), renders
# every LCD screen to docs/wiki/images/lcd-NN-<group>-MM-<screen>.png (4x, crisp pixels; NN in the menu tree's order,
# MM in the order a user meets the screens, 00 the group's main screen: the map below) and refreshes the generated tables (settings, phone
# page fields) in docs/wiki/Field-Reference.md (tools/wiki_fields.py). U8g2 comes from the robin_e3 build's library folder: run
# `.venv/Scripts/pio.exe pkg install -e robin_e3` in firmware/motus first (the gate's robin_e3 build also fetches it).
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export PATH="$root/.tools/mingw64/bin:$PATH"
u8g2="$root/firmware/motus/.pio/libdeps/robin_e3/U8g2/src/clib"
if [ ! -f "$u8g2/u8g2.h" ]; then
  echo "U8g2 not found in $u8g2: run '.venv/Scripts/pio.exe pkg install -e robin_e3' in firmware/motus first" >&2
  exit 1
fi
py="$root/.venv/Scripts/python.exe"
[ -x "$py" ] || py="$root/.venv/bin/python"
build="$root/tools/lcd_render/.build"
mkdir -p "$build/obj" "$build/pbm"
src="$root/firmware/motus/src"
# U8g2 once (it does not change): one object per C file, then the UI code and the renderer on every run.
if [ ! -f "$build/libu8g2.a" ]; then
  for f in "$u8g2"/*.c; do
    gcc -c -O1 -w -I"$u8g2" "$f" -o "$build/obj/$(basename "$f" .c).o"
  done
  ar rcs "$build/libu8g2.a" "$build"/obj/*.o
fi
g++ -std=gnu++17 -O1 -Wall -I"$src" -I"$u8g2" "$root/tools/lcd_render/main.cpp" "$src"/core/ui/*.cpp "$src"/core/*.cpp "$src"/core/types/*.cpp \
  "$build/libu8g2.a" -o "$build/lcd_render"
rm -f "$build"/pbm/*.pbm "$build"/png/*.png
"$build/lcd_render" "$build/pbm"
"$py" "$root/tools/lcd_render/png.py" "$build/pbm" "$build/png"
# Scene name (main.cpp) -> wiki name. A scene with no line here, or a line with no scene, stops the render.
img="$root/docs/wiki/images"
rm -f "$img"/lcd-*.png
n=0
while read -r scene name; do
  [ -f "$build/png/lcd-$scene.png" ] || { echo "render.sh: no scene '$scene' in main.cpp (map line '$name')" >&2; exit 1; }
  cp "$build/png/lcd-$scene.png" "$img/$name.png"
  n=$((n + 1))
done <<'EOF'
splash              lcd-01-boot-01-splash
connecting          lcd-01-boot-02-connecting
status-tracking     lcd-02-status-00-tracking
status-idle         lcd-02-status-01-idle
status-goto         lcd-02-status-02-goto
status-no-clock     lcd-02-status-03-no-clock
status-set-site     lcd-02-status-04-set-site
edit-site           lcd-02-status-05-edit-site
status-set-home     lcd-02-status-06-set-home
status-low          lcd-02-status-07-low
rebooted            lcd-02-status-08-rebooted
fault               lcd-02-status-09-fault
saver               lcd-02-status-10-saver
menu                lcd-03-menu-00
menu-tracking       lcd-03-menu-01-tracking
menu-locked         lcd-03-menu-02-locked
menu-moving         lcd-03-menu-03-moving
menu-sethome        lcd-03-menu-04-sethome
menu-status         lcd-03-menu-05-status
point-ra            lcd-04-point-01-ra
point-dec           lcd-04-point-02-dec
point-confirm-go    lcd-04-point-03-confirm-go
point-confirm-sync  lcd-04-point-04-confirm-sync
point-refused       lcd-04-point-05-refused
adjust              lcd-05-adjust-00
adjust-alt          lcd-05-adjust-01-alt
adjust-options-stop lcd-05-adjust-02-options-stop
adjust-options      lcd-05-adjust-03-options
adjust-options-2    lcd-05-adjust-04-options-page2
adjust-sethome      lcd-05-adjust-05-sethome
adjust-step         lcd-05-adjust-06-step
adjust-move         lcd-05-adjust-07-move
settings            lcd-06-settings-00
settings-2          lcd-06-settings-01-page2
setup               lcd-06-settings-02-setup
setup-2             lcd-06-settings-03-setup-page2
edit-date           lcd-06-settings-04-edit-date
edit-time           lcd-06-settings-05-edit-time
edit-utc            lcd-06-settings-06-edit-utc
clears-sync         lcd-06-settings-07-clears-sync
edit-lat            lcd-06-settings-08-edit-lat
edit-lon            lcd-06-settings-09-edit-lon
edit-minalt         lcd-06-settings-10-edit-minalt
network             lcd-06-settings-11-network
network-hotspot     lcd-06-settings-12-network-hotspot
network-none        lcd-06-settings-13-network-none
network-saved       lcd-06-settings-14-network-saved
network-saved-list  lcd-06-settings-15-network-saved-list
drivers             lcd-06-settings-16-drivers
drivers-2           lcd-06-settings-17-drivers-page2
load-check          lcd-06-settings-18-load-check
load-running        lcd-06-settings-19-load-running
load-result         lcd-06-settings-20-load-result
load-save           lcd-06-settings-21-load-save
motors              lcd-06-settings-22-motors
motor-ra            lcd-06-settings-23-motor-ra
motor-ra-edit       lcd-06-settings-24-motor-ra-edit
motor-ra-2          lcd-06-settings-25-motor-ra-page2
motor-ra-limits     lcd-06-settings-26-motor-ra-limits
motor-alt           lcd-06-settings-27-motor-alt
system              lcd-06-settings-28-system
EOF
have=$(ls "$build"/png/lcd-*.png | wc -l)
[ "$n" -eq "$have" ] || { echo "render.sh: $have scenes, $n in the map: name the new scene in the map" >&2; exit 1; }
echo "$n LCD screens -> docs/wiki/images"
"$build/lcd_render" --settings-md > "$build/settings.md"
"$py" "$root/tools/wiki_fields.py" "$build/settings.md"
