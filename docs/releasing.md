# Releasing

How an official OAC release is made, and what keeps the maintainer's computer out of it. Users update with the
images attached to a GitHub release (OAC Iris (the camera module): phone Updates page or the installer; OAC Motus (the mount controller): `install --release`), so every
image there must be reproducible from the tag and carry nothing from the machine that built it.

## Branches and channels

| Branch | Channel | Tag | GitHub release |
| --- | --- | --- | --- |
| `dev` | **beta** | `vX.Y.Z-beta.N` (N = 1, 2, ...) | pre-release |
| `main` | **stable** | `vX.Y.Z` | normal release ("Latest") |

- Feature branches merge into `dev` (pull request, CI green). A beta is cut from `dev`: tag `vX.Y.Z-beta.N` on a `dev`
  commit.
- A version is promoted by fast-forwarding `main` to the tested `dev` commit (`git push origin dev:main`, never a merge
  commit, never a commit made on `main`), then tagging that commit `vX.Y.Z`. Every stable version therefore went out as
  at least one beta first, and its stable images are built again from the stable tag (the version inside differs).
- Version strings: `X.Y.Z-beta.N` and `X.Y.Z`, the tag without the `v`, in `OAC_IRIS_VERSION`
  (`firmware/iris/src/core/Version.hpp`), the Iris image's version marker and every `.sig` (`<version>:<hex>`).
  Semver order: `X.Y.Z-beta.1 < X.Y.Z-beta.2 < X.Y.Z`. At most **15 characters** (the devices sign over 15 and the
  Motus header holds 15): `tools/sign_release.py` refuses a longer one, e.g. `0.16.10-beta.100`.
- Asset names are the same on both channels: `iris-firmware.bin`, `motus-robin_e3-firmware.bin` (the app Iris
  installs through the OAC loader), `motus-robin_e3-full.bin` (loader + app, the first ST-Link install) and their
  `.sig` (the list is `tools/release_matrix.txt`). Download URL: `https://github.com/birkanozer/openastrocam/releases/download/<tag>/<asset>`.
  GitHub's `/releases/latest` never points at a pre-release, so `install --release` sees only stable releases.
- **On the device** Iris keeps an update channel (NVS, default Stable; phone Settings > Update, the USB console's
  `channel`, `tools/ota.py channel`). Stable follows `/releases/latest` (the releases Atom feed as fallback); Beta reads
  the feed, which lists pre-releases too, and takes the newest of both kinds by the semver order above. The release
  check (each new hotspot connection, then every 6 h) and both installs (Iris's own and Motus's) follow it.
  Switching Beta -> Stable never downgrades on its own: the page says Iris runs a newer beta and offers the
  stable release only as an explicit downgrade (the same confirm as any older image). Iris builds before v0.17 know only
  `X.Y.Z`: they ignore beta tags.

## The rules

- **Official images are built by GitHub Actions, never on a personal computer.** `.github/workflows/release.yml` runs on
  every pushed tag (or by hand) on a fresh runner without a cache: it works out the channel from the tag (`vX.Y.Z`
  stable, `vX.Y.Z-beta.N` beta, any other tag fails; a manual run on a branch is "test"), runs the tests, then
  `tools/build_release.sh`, which builds every image in `tools/release_matrix.txt` from a clean `git worktree` export of
  the tag with `-DOAC_RELEASE` (official images; it `#error`s on any git-ignored local config; a manual run or a local
  try has no tag and builds custom images), scans each image with
  `tools/leak_scan.py` and fails on a hit, and writes `SHA256SUMS`. The images and the list are uploaded as the
  workflow artifact `release-images-stable`, `release-images-beta` or `release-images-test` (never signed).
- **Signing happens only on the maintainer's computer.** The Ed25519 release key lives in
  `~/.oac-keys/release-ed25519.pem` (or `$OAC_RELEASE_KEY`), never in the repository and never in GitHub
  secrets. `tools/sign_release.py release <tag>` downloads the artifact, re-runs the same leak scan and refuses to sign
  on a hit. Back the key up offline: losing it means every Iris needs a USB flash with a new public key.
- **Actions pinned by commit.** Every `uses: actions/...` in `.github/workflows/` names a commit SHA with its release
  in a comment (`@<sha>  # v7.0.1`), so a moved tag cannot change what builds a release; bump the SHA and the comment
  together (`gh api repos/actions/<name>/git/ref/tags/<tag>`).
- **Never rebuild after signing**, and never attach the Tycho-2 star catalog (CC BY-NC) to a release.

## Steps

1. Beta: on `dev`, set `OAC_IRIS_VERSION` in `firmware/iris/src/core/Version.hpp` to `X.Y.Z-beta.N`, commit and
   push. The release that ships m26 (the image database) also sets `MIN_IRIS` in `pages/contrib.js` to its own version,
   never higher: the Share sheet refuses stacks from an older Iris. Stable: on `dev`, set it to `X.Y.Z`, move the
   `CHANGELOG.md` [Unreleased] entries under `## [vX.Y.Z]`, commit, push, wait for CI, then fast-forward `main`
   (`git push origin dev:main`).
   Once that commit is on GitHub's `dev`, set `tools/OAC_REF` in the `openastrocam-images` repo to it. Do the same after
   every later push that changes `pages/contrib.js` (its `CLA_VERSION` too): the page is live at once, but the image
   repo checks contributions with the pinned commit and can refuse new ones until the pin moves.
2. Tag that commit (`vX.Y.Z-beta.N` on `dev`, `vX.Y.Z` on `main`) and push the tag. The release workflow starts; its
   build step fails at once when the tag and `Version.hpp` disagree.
3. When the run is green: `.venv/Scripts/python.exe tools/sign_release.py release <tag> --upload` (Linux and macOS:
   `.venv/bin/python`; needs the GitHub CLI, `gh auth login`, and `git fetch origin` first). Without `--upload` it signs
   and prints the `gh release upload` command. It:
   - refuses a tag that is not `vX.Y.Z` / `vX.Y.Z-beta.N`, and a stable tag that is not on `origin/main` or a beta tag
     that is not on `origin/dev`;
   - takes the newest **successful** release-workflow run **started by the tag's push** and built from **the tag's
     commit** (a manual run, even on the same commit, or an older tag never counts) and downloads its `release-images-<channel>` artifact into `release/<tag>/`;
   - checks every file against `SHA256SUMS` and the tag's `tools/release_matrix.txt` (this proves the download
     is what the workflow uploaded; the list travels in the same artifact, so it proves nothing more);
   - runs `tools/leak_scan.py` on every file, with this computer's user name, host name, home folder, repo path,
     local configs and personal list, and signs nothing on a hit;
   - signs each image as the tag's version and verifies it (Iris image: domain `"oac-iris "` over its own version
     marker, which must say the same; `motus-*` images: domain `"oac-motus "`; see `tools/sign_release.py`). The
     public key it checks against is `kReleasePubKey` in this checkout's
     `firmware/common/oac_loader/src/OacReleaseKey.hpp`
     (the key does not change between releases); the asset list is read from the tag's own
     `tools/release_matrix.txt`, so the checkout does not have to be at the tag;
   - with `--upload`: creates the GitHub release when it does not exist yet, as a **draft** (a draft **pre-release**
     for a beta tag; notes from the tag's `CHANGELOG.md` section, else generated from the commits), and attaches every
     image and its `.sig`.
4. Read the draft, then publish it with `.venv/bin/python tools/sign_release.py publish <tag>`: it takes the draft off
   and copies `docs/wiki` to the GitHub wiki (`tools/sync_wiki.py`, leak scan first, commits as the GitHub noreply
   address). The wiki follows every release; on top of that, the post-commit hook `tools/githooks/post-commit` runs
   `tools/sync_wiki.py` in the background after every commit on `dev` that changes `docs/wiki` (log:
   `.git/sync_wiki.log`). Enable it once per clone: `git config core.hooksPath tools/githooks`.

`install --release` and Iris refuse an image without a valid `.sig` for its release version.

## Trying a release build locally

`bash tools/build_release.sh` does what the workflow does, on your computer, into `release/build-vX.Y.Z/` (never
`release/vX.Y.Z/`, where the signed official images go). Use it to check a release build and the leak scan before you
tag; do not sign or publish its output.

## Leak protection

- **Paths stripped at build time.** `tools/pio_strip_paths.py` (a PlatformIO pre-script in both `platformio.ini`
  files, every env) passes `-ffile-prefix-map`, `-fmacro-prefix-map` and `-fdebug-prefix-map` for the project, the
  PlatformIO packages (frameworks and cores), the downloaded libraries and the repo root, so `__FILE__` in asserts and
  log macros and the debug info say `./...` instead of `D:\...\.pio-core\packages\...`. v0.15.0's Iris image still
  had such paths from the ESP32 Arduino core. Only the `.bin` images are released and scanned: Iris's
  `firmware.elf` keeps Espressif's own build paths (`/home/runner/work/esp32-arduino-lib-builder/...`) in the debug
  info of the precompiled ESP-IDF libraries, which no flag of ours can change.
- **Leak scan.** `tools/leak_scan.py FILE...` fails on absolute Windows, macOS and Linux paths, this computer's user
  name, host name, home folder and repo path, e-mail addresses, any string in a git-ignored local config that is not a
  committed default (WiFi names and passwords in `Configuration_iris_local.hpp`, a personal
  `Configuration_local_<board>.hpp`), and each line of the git-ignored `.leak-scan-personal.txt` in the repo root (add
  your real name, town, home network names: anything you never want in an image). Expected public strings (the repo
  name, its Pages host, the default access point `OAC-Iris` / `oac12345`) are allowed. It runs in
  `build_release.sh`, in the CI workflow on every push to `dev` and `main`, and in `sign_release.py release`.
- **Tracked files.** The repo is public, so `tools/leak_scan.py --repo` (run early by `tools/gate.sh`, also in CI)
  scans every tracked text file for the same personal strings: the personal list, this computer's user name (a whole
  word), home folder and repo path (also the main checkout's, and as `/c/Users/...`), git-ignored local config strings,
  and home or modem LAN addresses (`192.168.0.x`, `192.168.1.x`). Without the personal list (CI, another computer) it
  checks the rest and says so. The few generic exceptions are exact (file, string) pairs in `REPO_ALLOW`. Plans,
  BACKLOG and bench scripts use neutral names ("the home WiFi", `<repo>`); local values go in git-ignored files
  (`plans/<slug>/bench/local.env`, from `local.env.example`).
- **No local config in a release.** `-DOAC_RELEASE` makes both firmwares `#error` when a git-ignored local config is
  present, and the clean export never contains one.

## Adding a release image

One line in `tools/release_matrix.txt`: project folder, PlatformIO env, asset name and, when it is not `firmware.bin`,
the file in `.pio/build/<env>/`. The workflow, `build_release.sh` and `sign_release.py` all read it. A new controller
board gets its line when it moves to "Under testing" (`docs/boards.md`).

## Developer flashing (USB, ST-Link, WiFi)

While developing, the USB and ST-Link paths always work, whatever the loader and the update rules say:

- **Iris over its own USB port**: `cd firmware/iris && ../../.venv/Scripts/pio.exe run -e esp32s3cam -t upload`
  (unplug the link cable first: it carries 15 V). This is the only way for a custom (unsigned) Iris build: a custom
  Iris refuses every WiFi update, and an official one refuses unsigned images.
- **Motus over the ST-Link**: `pio run -e robin_e3 -t upload` (the app at `0x08004000`) or the installer; the board on
  its 12/24 V supply. Custom builds go only this way: the OAC loader commits only release-signed images.
- **Over WiFi, for images Iris accepts**: `tools/ota.py` pushes a release-signed Iris image (`iris` with its
  `.sig`), saves a signed Motus image to Iris's card and installs it (`motus ... --install`), triggers the GitHub
  installs (`github iris|motus`), switches the channel (`channel beta`) and
  prints both status bodies (`status`).
  It uses the same routes as the phone page, so the same gates apply (mount quiet, no session, official Iris).
- **Over Iris's USB console**: `tools/oac_console.py update motus --yes` etc. with only Iris's USB cable
  in a PC (the wiki's Advanced Usage page: read its power warning first).

## GitHub Pages

The Pages site (`https://birkanozer.github.io/openastrocam/`: imaging calculator, explainer, image compare) is
published by `.github/workflows/pages.yml` on every push to `dev` (the default branch) that changes `pages/` or the
workflow, or by hand (Actions > pages > Run workflow). Once, the owner sets Settings > Pages > Source: GitHub Actions;
nothing else is needed when deploying from the default branch. The phone page does not use it: its location is read
directly.

## CI

`.github/workflows/ci.yml` runs `tools/gate.sh` (phone page texts, tool tests, native tests, every build) and the
leak scan on every push and pull request to `dev` and `main`, on Linux with PlatformIO 6.2.0 (the version the repo's `.venv`
runs). `tools/gate.sh` and `tools/build_release.sh` find PlatformIO and Python in `.venv/Scripts` (Windows),
`.venv/bin` (Linux, macOS) or on the PATH (CI).
