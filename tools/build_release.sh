#!/usr/bin/env bash
# Builds the two release images from a clean export of HEAD (CLAUDE.md "Release"), never from the working tree: a
# git-ignored local config (firmware/esp32/include/Configuration_bridge_local.hpp holds WiFi passwords,
# firmware/robin/Configuration_local_<board>.hpp a personal setup) is never in a fresh `git worktree`, and OAFE_RELEASE
# makes either build stop with #error if one shows up anyway.
#
#   bash tools/build_release.sh      -> release/v<version>/bridge-firmware.bin and robin-firmware.bin
#
# Bump firmware/esp32/src/core/Version.hpp to the tag and commit first: the export is HEAD, uncommitted edits are not in it.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
pio="$root/.venv/Scripts/pio.exe"
[ -x "$pio" ] || pio="$root/.venv/bin/pio"
sha="$(git -C "$root" rev-parse --short=12 HEAD)"
version="$(sed -n 's/^#define OAFE_BRIDGE_VERSION "\([^"]*\)".*/\1/p' "$root/firmware/esp32/src/core/Version.hpp")"
if [ -z "$version" ]; then
  echo "build_release: no OAFE_BRIDGE_VERSION in firmware/esp32/src/core/Version.hpp" >&2
  exit 1
fi
if [ -n "$(git -C "$root" status --porcelain --untracked-files=no)" ]; then
  echo "build_release: NOTE: uncommitted changes are not in the release (it builds HEAD $sha)"
fi

# Inside the repo (git-ignored .worktrees/), not the temp folder: the ARM GCC fails past Windows' MAX_PATH on long roots.
export_dir="$root/.worktrees/release-$sha"
out="$root/release/v$version"
cleanup() { git -C "$root" worktree remove --force "$export_dir" >/dev/null 2>&1 || true; }
trap cleanup EXIT
cleanup
git -C "$root" worktree add --detach "$export_dir" HEAD >/dev/null

# The export has no .venv / .pio-core: this checkout's tools build it. PLATFORMIO_BUILD_FLAGS adds to every env's flags.
export PLATFORMIO_CORE_DIR="$root/.pio-core"
export PLATFORMIO_BUILD_FLAGS="-DOAFE_RELEASE"
"$pio" run -d "$export_dir/firmware/esp32" -e esp32s3cam
"$pio" run -d "$export_dir/firmware/robin" -e robin_e3

mkdir -p "$out"
cp "$export_dir/firmware/esp32/.pio/build/esp32s3cam/firmware.bin" "$out/bridge-firmware.bin"
# firmware.bin is PlatformIO's objcopy of firmware.elf (raw image for 0x08000000)
cp "$export_dir/firmware/robin/.pio/build/robin_e3/firmware.bin" "$out/robin-firmware.bin"
rm -f "$out"/*.sig

py=".venv/Scripts/python.exe"
[ -x "$root/$py" ] || py=".venv/bin/python"
echo
echo "Release images for v$version (HEAD $sha) in ${out#"$root"/}:"
ls -l "$out"
cat <<EOF

Next (no rebuild after signing):
  $py tools/sign_release.py sign   ${out#"$root"/}/bridge-firmware.bin
  $py tools/sign_release.py sign   ${out#"$root"/}/robin-firmware.bin
  $py tools/sign_release.py verify ${out#"$root"/}/bridge-firmware.bin
  $py tools/sign_release.py verify ${out#"$root"/}/robin-firmware.bin
Then tag v$version on $sha and attach the two .bin files and their .sig files to the GitHub release.
EOF
