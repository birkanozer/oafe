# Updates

## Channels, official images and custom builds

- **Update channel** (Settings > Update, or the Drive's LCD: Settings > System > Updates; kept by the Link): **Stable** gets the tested releases (`vX.Y.Z`, the
  default); **Beta** also gets the pre-releases (`vX.Y.Z-beta.N`) before they become stable, and a stable release when
  it is the newest. The Drive's update follows the same channel. Going back from Beta to Stable never installs an older
  version on its own: the page says the Link runs a newer beta, offers nothing until a newer stable release is out,
  and offers the latest stable only as an explicit downgrade (**Install X.Y.Z (older)**, with a confirm).
- **Official images** are built by GitHub Actions from a release tag, one per supported board, and signed. Only they
  update over WiFi. Both firmwares say which one runs: the Drive LCD's boot splash and Settings > System ("Official
  build" / "Custom build", the version and the board), the Link's Update page for itself and for the Drive.
- **A custom build** (your own compile) gets **no WiFi updates**: the boxes are disabled with "Custom build: update
  with the installer", and the Link refuses its own GitHub, upload and `/update` installs and an official Drive image
  over a custom Drive. Update it with the [Installer](Installer) (USB, ST-Link).
- **Your setup stays**: motors, limits, languages and the other settings live on the board and an
  update never overwrites them ([Configuration](Configuration#setup-stored-on-the-board-kept-across-updates)).
- **Restore settings**: every Drive update saves all settings to the card first. Settings > Update > **Restore Drive
  settings** lists those backups (`/OAFE/BACKUP/robin-settings-*.json`); **Restore** writes one back after a confirm.
  Rows are matched by name; rows this firmware does not know, or whose value is now out of range, are skipped and listed.
- **From a PC**: [Advanced Usage](Advanced-Usage) (the Link's USB console) and `tools/ota.py` (WiFi, for images the
  Link accepts) trigger the same updates; custom builds go by USB and ST-Link.

## Update all (both parts, the Drive first)

Settings > Update > **Update all to X.Y.Z** (also the update banner's **Update all**, and `update all --yes` on the
[USB console](Advanced-Usage)) takes the Link and the Drive to the same release of your channel in one go, so the
Drive is not forgotten after a Link update. It is shown when the Link has internet (a joined hotspot) and at least one
part is older than the channel's latest release. The Link that is already installed runs it:

1. **Download Drive**, **download Link**: both files are downloaded and their signatures checked before anything
   changes. The Drive image goes to the card (`OAFE/FIRMWARE/`); the Link image goes into the Link's spare slot but is
   **not** started yet.
2. **Install Drive**: settings backup, the OAFE loader, then the Link waits until the Drive reports the new version
   (exactly as [below](#drive-from-the-phone-through-the-link)).
3. **Restart Link**: the new Link image is selected and the Link restarts once the mount stands still.

The page shows "Update all, step 2 of 4: download the Link 40%" and so on. A part already on that release is skipped
(after a Link-only update it is only the Drive's two steps). If a step fails, the Link stays as it was and the page
says so. If the Drive's install failed, its image is on the card: the page points to **Install X.Y.Z from the card** in
the Drive box (a Drive left waiting in its loader no longer answers, so Update all cannot reach it). When Update all has
nothing to start (no internet, a custom build, a Drive without the loader, or a Drive already on the channel's latest
release but older than the Link), the page says why. A part that is newer
than the release (back from Beta to Stable) goes back only after you confirm the versions. A Drive that does not
answer, has no loader or runs a custom build is not part of it: use its own box below. The same gates apply as for
each update alone (the mount must stand still, nothing installs over a custom build).

**Banner:** while the Drive is older than the Link or than the channel's latest release, every page shows "Drive
firmware update available" (with the Link's own "update available" when there is one) and **Update all**, until both
match, also after a Link-only update or an upload. Mixed versions keep working either way.

## Link (from the phone, no PC)

The phone page is built into the Link firmware, so one image updates both. The Link takes **only images signed
with the project's release key** (Ed25519): anyone on its WiFi could flash it otherwise. Settings > Update shows this
Link's version and the latest GitHub release.

![Update](images/web-06-settings-17-update-newer.png)

- **Online:** join the Link to a phone hotspot with mobile data (Settings > Network), tap **Check for update**, then
  **Install X.Y.Z**. The Link downloads the release itself, checks the signature and restarts.
- **Offline:** download `bridge-firmware.bin` and `bridge-firmware.bin.sig` from the
  [release page](https://github.com/birkanozer/oafe/releases/latest) onto the phone, pick both under **Update
  from files (offline)** and **Upload**. If the page itself is broken, `http://oafe.local/update` is a bare uploader
  that still works.

Either way:

- An unsigned or wrongly signed file is refused and the old version keeps running.
- A file **not newer** than the Link (going back to an older release, or reinstalling the same one) is installed only
  after you confirm the versions the page shows.
- The update is refused while the mount moves (GoTo, home, hand move), autofocus or an imaging session
  runs, and the restart waits until the mount stands still.
- Whenever the Link has internet it also checks for a newer release by itself (at each hotspot connection, then
  every 6 hours) and shows a banner with **Update all** ([above](#update-all-both-parts-the-drive-first)). It never
  installs on its own. No check runs while an imaging session, a dark run or a stack runs: the Link checks after it,
  and **Check** says "an imaging session is running".
- Releases v0.12.0 and older are not signed. A Link still on v0.12.0 takes the first signed release from the Update
  form (the `.bin` only).
- A locally built `firmware.bin` is unsigned: flash it over USB ([Manual Installation](Manual-Installation#7-flash-the-oafe-link-esp32-usb)).

## Drive (from the phone, through the Link)

From v0.16 the Robin E3 runs the **OAFE loader**: a small program in the first 16 KB of its flash that starts the
firmware, or takes a new one from the Link over the same cable. Settings > Update > **OAFE Drive** shows the
Drive's version, whether it is an official release or a custom build, the latest release and the image on the card.

- **Online:** with the Link on a phone hotspot with mobile data, **Check for update**, then **Install X.Y.Z on the
  Drive**. The Link downloads `robin-robin_e3-firmware.bin` and its `.sig` from the release, keeps them on the card
  (`OAFE/FIRMWARE/`) and installs.
- **Offline:** download both files onto the phone, pick them under the Drive box, **Save to the card**, then **Install
  X.Y.Z from the card**.

What happens:

1. The Link checks the release signature and that the image is for the board the Drive reports. A file not newer
   than the Drive is installed only after you confirm the versions.
2. It refuses while the mount moves or tracks, or a session, plate solve, guiding or focus runs.
3. It saves **every Drive setting** to the card (`OAFE/BACKUP/robin-settings-<date>.json`).
4. The Drive restarts into its loader. During the update (about a minute) **nothing can move the mount**: the phone
   and Stellarium get "refused", the LCD keeps its last picture. Keep the power on.
5. The loader writes the new firmware, checks it and **checks the release signature itself**, then starts it. The Link
   reads the settings again and lists any that differ (a new firmware may add or migrate settings, see the
   [CHANGELOG](https://github.com/birkanozer/oafe/blob/dev/CHANGELOG.md)).

**Interrupted update** (power cut, cable pulled): the old firmware is gone from the moment writing starts, so the Drive
stays in its loader and waits; its LCD stays blank or frozen. The image is still on the card: tap **Install X.Y.Z from
the card**. If the Link says it waits for the loader, switch the Drive off and on: at every power-up the loader
listens briefly for the Link first.

**Custom builds** (your own configuration) are never replaced over the Link: the box says "Custom build: update with
the installer". Flash them with the ST-Link as before ([Manual Installation](Manual-Installation#6-flash-the-drive-st-link),
the app alone at `0x08004000`).

### First time: install the loader (ST-Link, once)

A Drive flashed before v0.16 has no loader; the box says so. Install loader + app once with the ST-Link, **board on its
12/24 V supply**: run the [Installer](Installer) with the Drive as the target (it builds or downloads
`robin-robin_e3-full.bin` and writes it at `0x08000000`), or write that file yourself
([Manual Installation](Manual-Installation#6-flash-the-drive-st-link)). The Drive's settings live in its EEPROM and
stay. Every later update goes over the Link.

The SKR Mini E3 and Robin Nano V3 keep their vendor SD-card bootloader and are not updated through the Link.

## Stopping an update

While an update runs, the activity banner above the mount bar shows it with a **Stop** (after a confirm). A Link update
can be stopped until it starts writing its image, a Drive update until the Drive enters its loader, Update all while it
downloads the Drive image; the Link and the Drive stay on their current versions. After that point Stop is not offered
(`Cannot be stopped now`), because a half-written image or loader session must run to its end.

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
`robin-robin_e3-firmware.bin` (the app the Link installs), `robin-robin_e3-full.bin` (loader + app for the first
ST-Link install) and their `.sig`). Links and `install --release` follow the latest stable release.

1. Set `OAFE_BRIDGE_VERSION` in `firmware/link/src/core/Version.hpp` to the tag without `v`, commit, push (stable:
   then fast-forward `main` to that `dev` commit).
2. Tag it (`vX.Y.Z-beta.N` on `dev`, `vX.Y.Z` on `main`) and push the tag: `.github/workflows/release.yml` builds every
   image in `tools/release_matrix.txt` with `tools/build_release.sh`, leak-scans each one (`tools/leak_scan.py`) and
   uploads them with their SHA-256 list.
3. `.venv/Scripts/python.exe tools/sign_release.py release <tag> --upload` (Linux and macOS: `.venv/bin/python`): it
   checks the tag is on its branch, downloads the images of the run built from the tag's commit, checks them, scans
   them again, signs and verifies each, creates a draft release (a pre-release for a beta) and attaches the images and
   their `.sig` files. Publish it.

The release key lives in `~/.oae-keys/bridge-release-ed25519.pem`; back it up offline (losing it means every Link
needs a USB flash with a new public key). Do not rebuild after signing. Never attach the star catalog (Tycho-2 data) to
a release. `install --release` refuses a Drive image without a valid `.sig` for its release version (v0.14.0 and older
have none) and needs `robin-robin_e3-full.bin` (v0.16.0 and newer). The Drive images are signed with the domain
`"oafe-robin "`; the OAFE loader checks the app's signature again before it commits it.

### GitHub Pages (location hop)

"Use phone location" opens `pages/loc.html` on GitHub Pages. `.github/workflows/pages.yml` publishes `pages/` on every
push to `dev` (the default branch) that changes `pages/` or the workflow, or when run by hand. Once, the repository
owner sets Settings > Pages > Source: GitHub Actions; nothing else is needed when deploying from the default branch.
