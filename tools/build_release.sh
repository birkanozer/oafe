#!/usr/bin/env bash
# Builds every release image in tools/release_matrix.txt from a clean export of HEAD, never from the working tree, then
# scans each one for leaked local data (tools/leak_scan.py) and writes their SHA-256 list (docs/releasing.md).
# Official images come from .github/workflows/release.yml, which runs this script on a fresh runner from the tag; run it
# here to try a release build. A git-ignored local config (firmware/link/include/Configuration_bridge_local.hpp holds
# WiFi passwords, firmware/drive/Configuration_local_<board>.hpp a personal setup) is never in a fresh `git worktree`,
# and OAFE_RELEASE makes either build stop with #error if one shows up anyway.
#
#   bash tools/build_release.sh      -> release/build-v<version>/<asset>... and SHA256SUMS
#
# Matrix lines: "<project> <env> <asset> [file]" builds an env and copies its image as <asset> ("-": build only, no
# asset, e.g. the OAFE loader); "=combine <loader env>+<app env> <asset>" joins two images built above into the loader +
# app image for a first ST-Link install (tools/robin_image.py combine, docs/loader-protocol.md).
#
# OAFE_RELEASE_TAG=vX.Y.Z (set by the workflow on a tag) must match firmware/link/src/core/Version.hpp; only then are the
# images official (-DOAFE_RELEASE).
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
. "$root/tools/pio_env.sh"
sha="$(git -C "$root" rev-parse --short=12 HEAD)"
version="$(sed -n 's/^#define OAFE_BRIDGE_VERSION "\([^"]*\)".*/\1/p' "$root/firmware/link/src/core/Version.hpp")"
if [ -z "$version" ]; then
  echo "build_release: no OAFE_BRIDGE_VERSION in firmware/link/src/core/Version.hpp" >&2
  exit 1
fi
if [ -n "${OAFE_RELEASE_TAG:-}" ] && [ "$OAFE_RELEASE_TAG" != "v$version" ]; then
  echo "build_release: tag $OAFE_RELEASE_TAG but Version.hpp says $version: bump Version.hpp, commit, tag again" >&2
  exit 1
fi
if [ -n "$(git -C "$root" status --porcelain --untracked-files=no)" ]; then
  echo "build_release: NOTE: uncommitted changes are not in the release (it builds HEAD $sha)"
fi

# Inside the repo (git-ignored .worktrees/), not the temp folder: the ARM GCC fails past Windows' MAX_PATH on long roots.
export_dir="$root/.worktrees/release-$sha"
# Not release/v<version>/: that is where tools/sign_release.py release puts the official images it signs.
out="$root/release/build-v$version"
cleanup() { git -C "$root" worktree remove --force "$export_dir" >/dev/null 2>&1 || true; }
trap cleanup EXIT
cleanup
git -C "$root" worktree add --detach "$export_dir" HEAD >/dev/null

# The export has no .venv / .pio-core: this checkout's tools build it. PLATFORMIO_BUILD_FLAGS adds to every env's flags.
# OAFE_RELEASE (the OFFICIAL flag, WiFi updates allowed) only for a tag build: a local try or a manual workflow run makes
# custom images (no local config can be in the clean export either way), so nothing official exists that was not built
# from a release tag.
export PLATFORMIO_CORE_DIR="$root/.pio-core"
if [ -n "${OAFE_RELEASE_TAG:-}" ]; then
  export PLATFORMIO_BUILD_FLAGS="-DOAFE_RELEASE"
else
  export PLATFORMIO_BUILD_FLAGS=""
  echo "build_release: no OAFE_RELEASE_TAG: custom images (the OFFICIAL flag is set only for a release tag)"
fi
rm -rf "$out"
mkdir -p "$out"
assets=()
declare -A built=()  # env -> its image in the export
while IFS= read -r line; do
  read -r project env asset file _ <<< "${line%%#*}" || true
  [ -n "${project:-}" ] || continue
  if [ "$project" = "=combine" ]; then
    # The app's firmware.bin already carries its header length and CRC (firmware/drive/scripts/oafe_image.py).
    "$py" "$root/tools/robin_image.py" combine "${built[${env%%+*}]}" "${built[${env##*+}]}" "$out/$asset" < /dev/null
    assets+=("$asset")
    continue
  fi
  # stdin from /dev/null: inside this loop it is the matrix file, and the ESP32 compilers hang reading it (Windows)
  "$pio" run -d "$export_dir/$project" -e "$env" < /dev/null
  # The Link's ESP-IDF build re-solves its registry components when the manifests and the lock disagree: a release must
  # be built from the committed versions, so a rewritten lock fails it.
  if [ -n "$(git -C "$export_dir" status --porcelain -- "$project/dependencies.lock")" ]; then
    echo "build_release: the build rewrote $project/dependencies.lock: build it locally and commit the new lock" >&2
    exit 1
  fi
  built[$env]="$export_dir/$project/.pio/build/$env/${file:-firmware.bin}"
  [ "$asset" != "-" ] || continue
  cp "${built[$env]}" "$out/$asset"
  case "$asset" in
    robin-*-firmware.bin) "$py" "$root/tools/robin_image.py" check "$out/$asset" < /dev/null ;;  # header, length, CRC
  esac
  assets+=("$asset")
done < "$root/tools/release_matrix.txt"

(cd "$out" && "$py" - "${assets[@]}" <<'EOF'
import hashlib, sys
with open("SHA256SUMS", "w", newline="\n") as f:
    for name in sys.argv[1:]:
        f.write(f"{hashlib.sha256(open(name, 'rb').read()).hexdigest()}  {name}\n")
EOF
)
# --root: this checkout's local configs and path (the export has neither) are what must not be in the images.
(cd "$out" && "$py" "$root/tools/leak_scan.py" --root "$root" "${assets[@]}" SHA256SUMS)

echo
echo "Release images for v$version (HEAD $sha) in ${out#"$root"/}:"
ls -l "$out"
cat <<EOF

Official images come from the release workflow on the tag; sign those, not these (docs/releasing.md):
  ${py#"$root"/} tools/sign_release.py release v$version --upload
EOF
