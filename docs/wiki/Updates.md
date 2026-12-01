# Updates

## Bridge (from the phone, no PC)

The phone page is built into the bridge firmware, so one image updates both. The bridge takes **only images signed
with the project's release key** (Ed25519): anyone on its WiFi could flash it otherwise. Settings > Update shows this
bridge's version and the latest GitHub release.

![Update](images/web-settings-update-newer.png)

- **Online:** join the bridge to a phone hotspot with mobile data (Settings > Network), tap **Check for update**, then
  **Install X.Y.Z**. The bridge downloads the release itself, checks the signature and restarts.
- **Offline:** download `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the
  [release page](https://github.com/birkanozer/oae-firmware/releases/latest) onto the phone, pick both under **Update
  from files (offline)** and **Upload**. If the page itself is broken, `http://oafe.local/update` is a bare uploader
  that still works.

Either way:

- An unsigned or wrongly signed file is refused and the old version keeps running.
- A file **not newer** than the bridge (going back to an older release, or reinstalling the same one) is installed only
  after you confirm the versions the page shows.
- The update is refused while the mount moves (GoTo, home, level run, hand move), autofocus or an imaging session
  runs, and the restart waits until the mount stands still.
- Whenever the bridge has internet it also checks for a newer release by itself (at each hotspot connection, then
  every 6 hours) and shows a banner. It never installs on its own.
- Releases v0.12.0 and older are not signed. A bridge still on v0.12.0 takes the first signed release from the Update
  form (the `.bin` only).
- A locally built `firmware.bin` is unsigned: flash it over USB ([Manual Installation](Manual-Installation#7-flash-the-esp32-bridge-usb)).

## Robin

Flash `robin-firmware.bin` again with the ST-Link, **board on its 12/24 V supply** (the release also carries
`robin-firmware.bin.sig`; the installer checks it)
([Manual Installation](Manual-Installation#6-flash-the-robin-st-link)), or run the [Installer](Installer) with the
Robin as the target. The firmware migrates the settings stored on the board (see the
[CHANGELOG](https://github.com/birkanozer/oae-firmware/blob/dev/CHANGELOG.md) of each release).

## What changed

[CHANGELOG.md](https://github.com/birkanozer/oae-firmware/blob/dev/CHANGELOG.md). Only tags of the form `vX.Y.Z`
count as firmware versions.

## Releases (maintainer)

The release key lives outside the repository in `~/.oae-keys/bridge-release-ed25519.pem`. Back it up offline: losing
it means every bridge needs a USB flash with a new public key. For each release:

1. Set `OAFE_BRIDGE_VERSION` in `firmware/esp32/src/core/Version.hpp` to the tag (without `v`) and commit.
2. `bash tools/build_release.sh`. It builds both images from a clean `git worktree` export of HEAD with
   `-DOAFE_RELEASE`, which stops the build if a git-ignored local config (WiFi passwords, a personal controller setup)
   is present, and writes `release/v<version>/bridge-firmware.bin` and `robin-firmware.bin`. Never build release images
   in your working tree.
3. Sign and verify both: `.venv/Scripts/python.exe tools/sign_release.py sign release/v<version>/bridge-firmware.bin`,
   the same for `robin-firmware.bin`, then `... verify` for each. The bridge image is signed over its own version marker
   with the domain `"oae-bridge "` (after checking the key matches `kReleasePubKey` in
   `firmware/esp32/include/BridgeConfig.hpp`); the Robin image with the domain `"oafe-robin "` and the release version,
   so neither signature passes for the other.
4. Tag `v<version>` and attach both `.bin` files and both `.sig` files to the GitHub release.

Do not rebuild after signing. Never attach the star catalog (Tycho-2 data) to a release. `install --release` refuses a
Robin image without a valid `.sig` for its release version (v0.14.0 and older have none).

### GitHub Pages (location hop)

"Use phone location" opens `pages/loc.html` on GitHub Pages. `.github/workflows/pages.yml` publishes `pages/` on every
push to `main` (or run it by hand). Once, the repository owner sets Settings > Pages > Source: GitHub Actions, and
allows `main` under Settings > Environments > github-pages (only the default branch may deploy there at first).
