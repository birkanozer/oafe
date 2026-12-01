# Updates

## Channels, official images and custom builds

- **Update channel** (Settings > Update, kept by the bridge): **Stable** gets the tested releases (`vX.Y.Z`, the
  default); **Beta** also gets the pre-releases (`vX.Y.Z-beta.N`) before they become stable, and a stable release when
  it is the newest. The Robin's update follows the same channel. Going back from Beta to Stable never installs an older
  version on its own: the page says the bridge runs a newer beta, offers nothing until a newer stable release is out,
  and offers the latest stable only as an explicit downgrade (**Install X.Y.Z (older)**, with a confirm).
- **Official images** are built by GitHub Actions from a release tag, one per supported board, and signed. Only they
  update over WiFi. Both firmwares say which one runs: the Robin LCD's boot splash and Settings > System ("Official
  build" / "Custom build", the version and the board), the bridge's Update page for itself and for the Robin.
- **A custom build** (your own compile) gets **no WiFi updates**: the boxes are disabled with "Custom build: update
  with the installer", and the bridge refuses its own GitHub, upload and `/update` installs and an official Robin image
  over a custom Robin. Update it with the [Installer](Installer) (USB, ST-Link).
- **Your setup stays**: motors, limits, languages, the level sensor and the other settings live on the board and an
  update never overwrites them ([Configuration](Configuration#setup-stored-on-the-board-kept-across-updates)).
- **Restore settings**: every Robin update saves all settings to the card first. Settings > Update > **Restore Robin
  settings** lists those backups (`/OAFE/BACKUP/robin-settings-*.json`); **Restore** writes one back after a confirm.
  Rows are matched by name; rows this firmware does not know, or whose value is now out of range, are skipped and listed.
- **From a PC**: [Advanced Usage](Advanced-Usage) (the bridge's USB console) and `tools/ota.py` (WiFi, for images the
  bridge accepts) trigger the same updates; custom builds go by USB and ST-Link.

## Bridge (from the phone, no PC)

The phone page is built into the bridge firmware, so one image updates both. The bridge takes **only images signed
with the project's release key** (Ed25519): anyone on its WiFi could flash it otherwise. Settings > Update shows this
bridge's version and the latest GitHub release.

![Update](images/web-settings-update-newer.png)

- **Online:** join the bridge to a phone hotspot with mobile data (Settings > Network), tap **Check for update**, then
  **Install X.Y.Z**. The bridge downloads the release itself, checks the signature and restarts.
- **Offline:** download `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the
  [release page](https://github.com/birkanozer/oafe/releases/latest) onto the phone, pick both under **Update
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

## Robin (from the phone, through the bridge)

From v0.16 the Robin E3 runs the **OAFE loader**: a small program in the first 16 KB of its flash that starts the
firmware, or takes a new one from the bridge over the same cable. Settings > Update > **Robin firmware** shows the
Robin's version, whether it is an official release or a custom build, the latest release and the image on the card.

- **Online:** with the bridge on a phone hotspot with mobile data, **Check for update**, then **Install X.Y.Z on the
  Robin**. The bridge downloads `robin-robin_e3-firmware.bin` and its `.sig` from the release, keeps them on the card
  (`OAFE/FIRMWARE/`) and installs.
- **Offline:** download both files onto the phone, pick them under the Robin box, **Save to the card**, then **Install
  X.Y.Z from the card**.

What happens:

1. The bridge checks the release signature and that the image is for the board the Robin reports. A file not newer
   than the Robin is installed only after you confirm the versions.
2. It refuses while the mount moves or tracks, or a session, plate solve, guiding or focus runs.
3. It saves **every Robin setting** to the card (`OAFE/BACKUP/robin-settings-<date>.json`).
4. The Robin restarts into its loader. During the update (about a minute) **nothing can move the mount**: the phone
   and Stellarium get "refused", the LCD keeps its last picture. Keep the power on.
5. The loader writes the new firmware, checks it and **checks the release signature itself**, then starts it. The bridge
   reads the settings again and lists any that differ (a new firmware may add or migrate settings, see the
   [CHANGELOG](https://github.com/birkanozer/oafe/blob/dev/CHANGELOG.md)).

**Interrupted update** (power cut, cable pulled): the old firmware is gone from the moment writing starts, so the Robin
stays in its loader and waits; its LCD stays blank or frozen. The image is still on the card: tap **Install X.Y.Z from
the card**. If the bridge says it waits for the loader, switch the Robin off and on: at every power-up the loader
listens briefly for the bridge first.

**Custom builds** (your own configuration) are never replaced over the bridge: the box says "Custom build: update with
the installer". Flash them with the ST-Link as before ([Manual Installation](Manual-Installation#6-flash-the-robin-st-link),
the app alone at `0x08004000`).

### First time: install the loader (ST-Link, once)

A Robin flashed before v0.16 has no loader; the box says so. Install loader + app once with the ST-Link, **board on its
12/24 V supply**: run the [Installer](Installer) with the Robin as the target (it builds or downloads
`robin-robin_e3-full.bin` and writes it at `0x08000000`), or write that file yourself
([Manual Installation](Manual-Installation#6-flash-the-robin-st-link)). The Robin's settings live in its EEPROM and
stay. Every later update goes over the bridge.

The SKR Mini E3 and Robin Nano V3 keep their vendor SD-card bootloader and are not updated through the bridge.

## What changed

[CHANGELOG.md](https://github.com/birkanozer/oafe/blob/dev/CHANGELOG.md). Firmware versions are the tags `vX.Y.Z`
(stable) and `vX.Y.Z-beta.N` (beta); other tags are not firmware.

## Releases (maintainer)

Official images are built by GitHub Actions from the release tag on a clean runner, never on a personal computer, and
every image is scanned for data from the computer that built it (paths, user and host names, WiFi names and passwords
from local configs); the maintainer only signs them, locally, with a key that never goes to GitHub. Full steps and the
leak protection: [docs/releasing.md](https://github.com/birkanozer/oafe/blob/dev/docs/releasing.md). In short:

Two channels: `dev` is **beta** (tags `vX.Y.Z-beta.N`, GitHub pre-releases) and `main` is **stable** (tags `vX.Y.Z`,
normal releases); `main` only fast-forwards from `dev`. Both carry the same asset names (`bridge-firmware.bin`,
`robin-robin_e3-firmware.bin` (the app the bridge installs), `robin-robin_e3-full.bin` (loader + app for the first
ST-Link install) and their `.sig`). Bridges and `install --release` follow the latest stable release.

1. Set `OAFE_BRIDGE_VERSION` in `firmware/esp32/src/core/Version.hpp` to the tag without `v`, commit, push (stable:
   then fast-forward `main` to that `dev` commit).
2. Tag it (`vX.Y.Z-beta.N` on `dev`, `vX.Y.Z` on `main`) and push the tag: `.github/workflows/release.yml` builds every
   image in `tools/release_matrix.txt` with `tools/build_release.sh`, leak-scans each one (`tools/leak_scan.py`) and
   uploads them with their SHA-256 list.
3. `.venv/Scripts/python.exe tools/sign_release.py release <tag> --upload` (Linux and macOS: `.venv/bin/python`): it
   checks the tag is on its branch, downloads the images of the run built from the tag's commit, checks them, scans
   them again, signs and verifies each, creates a draft release (a pre-release for a beta) and attaches the images and
   their `.sig` files. Publish it.

The release key lives in `~/.oae-keys/bridge-release-ed25519.pem`; back it up offline (losing it means every bridge
needs a USB flash with a new public key). Do not rebuild after signing. Never attach the star catalog (Tycho-2 data) to
a release. `install --release` refuses a Robin image without a valid `.sig` for its release version (v0.14.0 and older
have none) and needs `robin-robin_e3-full.bin` (v0.16.0 and newer). The Robin images are signed with the domain
`"oafe-robin "`; the OAFE loader checks the app's signature again before it commits it.

### GitHub Pages (location hop)

"Use phone location" opens `pages/loc.html` on GitHub Pages. `.github/workflows/pages.yml` publishes `pages/` on every
push to `dev` (the default branch) that changes `pages/` or the workflow, or when run by hand. Once, the repository
owner sets Settings > Pages > Source: GitHub Actions; nothing else is needed when deploying from the default branch.
