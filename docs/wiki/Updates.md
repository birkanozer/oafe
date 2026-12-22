# Updates

## Channels, official images and custom builds

- **Update channel** (Settings > Update, or the LCD on OAC Motus (the mount controller): Settings > System > Updates; kept by OAC Iris (the camera module)): **Stable** gets the tested releases (`vX.Y.Z`, the
  default); **Beta** also gets the pre-releases (`vX.Y.Z-beta.N`) before they become stable, and a stable release when
  it is the newest. Motus's update follows the same channel. Going back from Beta to Stable never installs an older
  version on its own: the page says Iris runs a newer beta, offers nothing until a newer stable release is out,
  and offers the latest stable only as an explicit downgrade (**Install X.Y.Z (older)**, with a confirm).
- **Official images** are built by GitHub Actions from a release tag, one per supported board, and signed. Only they
  update over WiFi. Both firmwares say which one runs: the Motus LCD's boot splash and Settings > System ("Official
  build" / "Custom build", the version and the board), Iris's Update page for itself and for Motus.
- **A custom build** (your own compile) gets **no WiFi updates**: the boxes are disabled with "Custom build: update
  with the installer", and Iris refuses its own GitHub, upload and `/update` installs and an official Motus image
  over a custom Motus. Update it with the [Installer](Installer) (USB, ST-Link).
- **Your setup stays**: motors, limits, languages and the other settings live on the board and an
  update never overwrites them ([Configuration](Configuration#setup-stored-on-the-board-kept-across-updates)).
- **Restore settings**: every Motus update saves all settings to the card first. Settings > Update > **Restore Motus
  settings** lists those backups (`/OAC/BACKUP/motus-settings-*.json`); **Restore** writes one back after a confirm.
  Rows are matched by name; rows this firmware does not know, or whose value is now out of range, are skipped and listed.
- **From a PC**: [Advanced Usage](Advanced-Usage) (Iris's USB console) and `tools/ota.py` (WiFi, for images
  Iris accepts) trigger the same updates; custom builds go by USB and ST-Link.

## The update that moves the page to HTTPS

The first release with HTTPS changes the page's address to `https://oac.local` (or `https://192.168.4.1` on `OAC-Iris`).
**After it, reload the page at once**: the page that was open before cannot reach Iris any more, so its STOP does nothing. An old `http://` bookmark still arrives, port 80 forwards it. Per phone, once:

- the browser warns about the certificate ([what to tap](Onboarding#the-certificate-warning));
- the phone takes control once (**Take control** on the banner), because Iris knows a phone by its page's address, which is new;
- the page's language and optics choice start fresh, as they are kept per address: pick them again.

Nothing on the board changes: the mount's settings and Iris's own settings stay. Updating from `tools/ota.py` or the
installer works as before.

If you go back to a version before HTTPS, `https://` no longer answers: type `http://oac.local` (or
`http://192.168.4.1`) yourself, as the browser may add the `https://`.

## Update all (both parts, Motus first)

Settings > Update > **Update all to X.Y.Z** (also the update banner's **Update all**, and `update all --yes` on the
[USB console](Advanced-Usage)) takes Iris and Motus to the same release of your channel in one go, so
Motus is not forgotten after an Iris update. It is shown when Iris has internet (a joined hotspot) and at least one
part is older than the channel's latest release. The Iris firmware already installed runs it:

1. **Download Motus**, **download Iris**: both files are downloaded and their signatures checked before anything
   changes. The Motus image goes to the card (`OAC/FIRMWARE/`); the Iris image goes into Iris's spare slot but is
   **not** started yet.
2. **Install Motus**: settings backup, the OAC loader, then Iris waits until Motus reports the new version
   (exactly as [below](#motus-from-the-phone-through-iris)).
3. **Restart Iris**: the new Iris image is selected and Iris restarts once the mount stands still.

The page shows "Update all, step 2 of 4: download Iris 40%" and so on. A part already on that release is skipped
(after an Iris-only update it is only Motus's two steps). If a step fails, Iris stays as it was and the page
says so. If Motus's install failed, its image is on the card: the page points to **Install X.Y.Z from the card** in
the Motus box (a Motus left waiting in its loader no longer answers, so Update all cannot reach it). When Update all has
nothing to start (no internet, a custom build, a Motus without the loader, or a Motus already on the channel's latest
release but older than Iris), the page says why. A part that is newer
than the release (back from Beta to Stable) goes back only after you confirm the versions. A Motus that does not
answer, has no loader or runs a custom build is not part of it: use its own box below. The same gates apply as for
each update alone (the mount must stand still, nothing installs over a custom build).

**Banner:** while Motus is older than Iris or than the channel's latest release, every page shows "Motus
firmware update available" (with Iris's own "update available" when there is one) and **Update all**, until both
match, also after an Iris-only update or an upload. Mixed versions keep working either way.

## Iris (from the phone, no PC)

The phone page is built into the Iris firmware, so one image updates both. Iris takes **only images signed
with the project's release key** (Ed25519): anyone on its WiFi could flash it otherwise. Settings > Update shows
Iris's version and the latest GitHub release.

![Update](images/web-06-settings-17-update-newer.png)

- **Online:** join Iris to a phone hotspot with mobile data (Settings > Network), tap **Check for update**, then
  **Install X.Y.Z**. Iris downloads the release itself, checks the signature and restarts.
- **Offline:** download `iris-firmware.bin` and `iris-firmware.bin.sig` from the
  [release page](https://github.com/birkanozer/openastrocam/releases/latest) onto the phone, pick both under **Update
  from files (offline)** and **Upload**. If the page itself is broken, `https://oac.local/update` is a bare uploader
  that still works.

Either way:

- An unsigned or wrongly signed file is refused and the old version keeps running.
- A file **not newer** than Iris (going back to an older release, or reinstalling the same one) is installed only
  after you confirm the versions the page shows.
- The update is refused while the mount moves (GoTo, home, hand move), autofocus or an imaging session
  runs, and the restart waits until the mount stands still.
- Whenever Iris has internet it also checks for a newer release by itself (at each hotspot connection, then
  every 6 hours) and shows a banner with **Update all** ([above](#update-all-both-parts-motus-first)). It never
  installs on its own. No check runs while an imaging session, a dark run or a stack runs: Iris checks after it,
  and **Check** says "an imaging session is running".
- Releases v0.12.0 and older are not signed. An Iris still on v0.12.0 takes the first signed release from the Update
  form (the `.bin` only).
- A locally built `firmware.bin` is unsigned: flash it over USB ([Manual Installation](Manual-Installation#7-flash-iris-esp32-usb)).

## Motus (from the phone, through Iris)

From v0.16 the Robin E3 runs the **OAC loader**: a small program in the first 16 KB of its flash that starts the
firmware, or takes a new one from Iris over the same cable. Settings > Update > **OAC Motus** shows
Motus's version, whether it is an official release or a custom build, the latest release and the image on the card.

- **Online:** with Iris on a phone hotspot with mobile data, **Check for update**, then **Install X.Y.Z on
  Motus**. Iris downloads `motus-robin_e3-firmware.bin` and its `.sig` from the release, keeps them on the card
  (`OAC/FIRMWARE/`) and installs.
- **Offline:** download both files onto the phone, pick them under the Motus box, **Save to the card**, then **Install
  X.Y.Z from the card**.

What happens:

1. Iris checks the release signature and that the image is for the board Motus reports. A file not newer
   than Motus is installed only after you confirm the versions.
2. It refuses while the mount moves or tracks, or a session, plate solve, guiding or focus runs.
3. It saves **every Motus setting** to the card (`OAC/BACKUP/motus-settings-<date>.json`).
4. Motus restarts into its loader. During the update (about a minute) **nothing can move the mount**: the phone
   and Stellarium get "refused", the LCD keeps its last picture. Keep the power on.
5. The loader writes the new firmware, checks it and **checks the release signature itself**, then starts it. Iris
   reads the settings again and lists any that differ (a new firmware may add or migrate settings, see the
   [CHANGELOG](https://github.com/birkanozer/openastrocam/blob/dev/CHANGELOG.md)).

**Interrupted update** (power cut, cable pulled): the old firmware is gone from the moment writing starts, so Motus
stays in its loader and waits; its LCD stays blank or frozen. The image is still on the card: tap **Install X.Y.Z from
the card**. If Iris says it waits for the loader, switch Motus off and on: at every power-up the loader
listens briefly for Iris first.

**Custom builds** (your own configuration) are never replaced over Iris: the box says "Custom build: update with
the installer". Flash them with the ST-Link as before ([Manual Installation](Manual-Installation#6-flash-motus-st-link),
the app alone at `0x08004000`).

### First time: install the loader (ST-Link, once)

A Motus flashed before v0.16 has no loader; the box says so. Install loader + app once with the ST-Link, **board on its
12/24 V supply**: run the [Installer](Installer) with Motus as the target (it builds or downloads
`motus-robin_e3-full.bin` and writes it at `0x08000000`), or write that file yourself
([Manual Installation](Manual-Installation#6-flash-motus-st-link)). Motus's settings live in its EEPROM and
stay. Every later update goes over Iris.

The SKR Mini E3 and Robin Nano V3 keep their vendor SD-card bootloader and are not updated through Iris.

## Stopping an update

While an update runs, the activity banner above the mount bar shows it with a **Stop** (after a confirm). An Iris update
can be stopped until it starts writing its image, a Motus update until Motus enters its loader, Update all while it
downloads the Motus image; Iris and Motus stay on their current versions. After that point Stop is not offered
(`Cannot be stopped now`), because a half-written image or loader session must run to its end.

## What changed

[CHANGELOG.md](https://github.com/birkanozer/openastrocam/blob/dev/CHANGELOG.md). Firmware versions are the tags `vX.Y.Z`
(stable) and `vX.Y.Z-beta.N` (beta); other tags are not firmware.

## Releases (maintainer)

Official images are built by GitHub Actions from the release tag on a clean runner, never on a personal computer, and
every image is scanned for data from the computer that built it (paths, user and host names, WiFi names and passwords
from local configs); the maintainer only signs them, locally, with a key that never goes to GitHub. Full steps and the
leak protection: [docs/releasing.md](https://github.com/birkanozer/openastrocam/blob/dev/docs/releasing.md). In short:

Two channels: `dev` is **beta** (tags `vX.Y.Z-beta.N`, GitHub pre-releases) and `main` is **stable** (tags `vX.Y.Z`,
normal releases); `main` only fast-forwards from `dev`. Both carry the same asset names (`iris-firmware.bin`,
`motus-robin_e3-firmware.bin` (the app Iris installs), `motus-robin_e3-full.bin` (loader + app for the first
ST-Link install) and their `.sig`). Iris and `install --release` follow the latest stable release.

1. Set `OAC_IRIS_VERSION` in `firmware/iris/src/core/Version.hpp` to the tag without `v`, commit, push (stable:
   then fast-forward `main` to that `dev` commit).
2. Tag it (`vX.Y.Z-beta.N` on `dev`, `vX.Y.Z` on `main`) and push the tag: `.github/workflows/release.yml` builds every
   image in `tools/release_matrix.txt` with `tools/build_release.sh`, leak-scans each one (`tools/leak_scan.py`) and
   uploads them with their SHA-256 list.
3. `.venv/Scripts/python.exe tools/sign_release.py release <tag> --upload` (Linux and macOS: `.venv/bin/python`): it
   checks the tag is on its branch, downloads the images of the run built from the tag's commit, checks them, scans
   them again, signs and verifies each, creates a draft release (a pre-release for a beta) and attaches the images and
   their `.sig` files. Publish it.

The release key lives in `~/.oac-keys/release-ed25519.pem`; back it up offline (losing it means every Iris
needs a USB flash with a new public key). Do not rebuild after signing. Never attach the star catalog (Tycho-2 data) to
a release. `install --release` refuses a Motus image without a valid `.sig` for its release version (v0.14.0 and older
have none) and needs `motus-robin_e3-full.bin` (v0.16.0 and newer). The Motus images are signed with the domain
`"oac-motus "`; the OAC loader checks the app's signature again before it commits it.

### GitHub Pages

The Pages site (imaging calculator, explainer, image compare) is published by `.github/workflows/pages.yml` from `pages/` on every
push to `dev` (the default branch) that changes `pages/` or the workflow, or when run by hand. Once, the repository
owner sets Settings > Pages > Source: GitHub Actions; nothing else is needed when deploying from the default branch.
