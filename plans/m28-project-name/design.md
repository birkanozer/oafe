# m28: rename to OpenAstroCam (OAC), Iris and Motus

## Goal

The camera, once an add-on, is the centre of the project. The project and both parts get new names, everywhere: UI,
docs, code, wire and disk formats. No behaviour changes.

| Was | Is |
|---|---|
| OpenAstroFirmware Extended, OAFE | OpenAstroCam, OAC |
| OAFE Link (older: bridge), the ESP32-S3 camera module | OAC Iris |
| OAFE Drive (older: Robin firmware), the mount controller | OAC Motus |

## Rulings (user, 2026-12-21 and 2026-12-22)

- N1 Name OpenAstroCam, short name OAC. The user keeps the OpenAstro prefix knowing of OpenAstroTech (its
  `OpenAstroFirmware` repo, its OpenAstroGuider V3 camera) and of the unrelated openastro.net group.
- N2 Parts: Iris and Motus. Head and Base were dropped: "base" already means the mount's tripod base (wiki
  Pointing-Model) and the camera module's printed base (`module_base`).
- N3 The whole codebase and the wiki change, code identifiers included.
- N4 Signature domains, the NVS namespace and the catalog magics change too. No old name is kept or read: no migration,
  no fallback (no field users), except N6. Both boards are reinstalled once by cable and the SD card is formatted at the end.
- N5 GitHub repo `birkanozer/openastrocam`.
- N6 (user, 2026-12-22) The Iris settings are carried over: a custom build copies every NVS key from `oae` to `oac` and
  reads it back, before the switch. The OAC firmware itself knows only `oac`.

## What does not change

- Board and hardware names: MKS Robin E3, Robin Nano V3, their envs (`robin_e3`, ...), pins files and board ids.
- "OAE" where it names the mount (OpenAstroExplorer), and `OAT` / `OpenAstroTracker` names in upstream files.
- Ordinary words: a web link, the serial link, "linked", a motor driver, a USB drive, a bridge rectifier. These are why
  a blind search and replace is not allowed.
- LX200 commands (`:XN`, `:XU`, ...), the app header's layout, the settings row ids and store slots.
- The Ed25519 release key itself (only its folder and file name change).
- History: `CHANGELOG.md` entries already released, `plans/archive/`, git tags, published releases. The old dated
  decisions in `CLAUDE.md` keep their meaning; names in them are updated, and one new line records this rename and
  replaces the lists of names "kept for compatibility".

## Name map

This table is the spec. A name not covered here follows the same pattern; a new kind of name gets a row first.

### Folders, files, code

| Was | Is |
|---|---|
| `firmware/link/`, `firmware/drive/` | `firmware/iris/`, `firmware/motus/` |
| `firmware/common/oafe_loader`, `oafe_pointing` | `oac_loader`, `oac_pointing` |
| `OAFE_*` macros and build flags | `OAC_*` |
| `OAFE_BRIDGE_VERSION`, `OAFE_BRIDGE_BOARD`, `OAFE_FOCUS_ON_BRIDGE` | `OAC_IRIS_VERSION`, `OAC_IRIS_BOARD`, `OAC_FOCUS_ON_IRIS` |
| `OAFE_ROBIN_BAUD`, `OAFE_ROBIN_RX_PIN` (the controller link) | `OAC_MOTUS_BAUD`, `OAC_MOTUS_RX_PIN` |
| namespace `oafe`, `Oafe*` types and files (`OafeSig`, `OafeImage`, `OafeReleaseKey`) | `oac`, `Oac*` |
| `BridgeConfig.hpp`, `BridgeBoard.hpp`, `Configuration_bridge.hpp` (+ `_local`) | `IrisConfig.hpp`, `IrisBoard.hpp`, `Configuration_iris.hpp` (+ `_local`) |
| `RobinFw`, `RobinUart`, `RobinUpdate`, `robinMotion` (the controller, not the board) | `MotusFw`, `MotusUart`, `MotusUpdate`, `motusMotion` |
| `bridge*` identifiers and text ids (`bridgeFocus`, `NetNoBridge`) | `iris*`, `NetNoIris` |
| `RobinClock` in the controller's adapters | `MotusClock` |
| `tools/oafe_console.py`, `tools/robin_image.py`, `scripts/oafe_*.py` | `oac_console.py`, `motus_image.py`, `oac_*.py` |
| `boards/OAFE_COMMON`, `ldscript_oafe_app.ld` | `boards/OAC_COMMON`, `ldscript_oac_app.ld` |

### Wire and disk formats

| Was | Is |
|---|---|
| signature domains `"oae-bridge "`, `"oafe-robin "` | `"oac-iris "`, `"oac-motus "`; assets `"oac-asset "` |
| loader hello `OAFE`, app header magic `OAFH`, loader info `OAFELDR1` | `OACM`, `OACH`, `OACMLDR1` |
| catalog magics `OAESTAR1`, `OAETYCID`, `OAFEOBJ1`, `OAFEOBJ2` | `OACSTAR1`, `OACTYCID`, `OACNOBJ1` (8 bytes, fixed; the version field tells v1 from v2, there is no `OBJ2` magic) |
| NVS namespace `oae` | `oac` |
| card folder `/OAFE` | `/OAC` |
| FITS / EXIF keys `OAFETEMP`, `OAFEMODE`, `OAFEBIAS`, `OAFEDIE`, `OAFEVTS` | `OACTEMP`, `OACMODE`, `OACBIAS`, `OACDIE`, `OACVTS` |
| method texts `oafe-sky`, `oafe-bench`, `oafe-measure` | `oac-sky`, `oac-bench`, `oac-measure` (version numbers unchanged) |
| headers `X-OAFE-Id`, `X-OAFE-Tool` | `X-OAC-Id`, `X-OAC-Tool` |
| `/api/robin/...`, `robin` / `bridge` JSON keys | `/api/motus/...`, `motus` / `iris` keys |
| browser storage `oae-*`, `oafe-*`, IndexedDB `oafe-cmp`, the hop message `oae-loc` | `oac-*`, `oac-cmp`, `oac-loc` |

### User-visible defaults, releases, hosting

| Was | Is |
|---|---|
| WiFi `OAFE-Link` / `oafe12345`; the `oae12345` legacy check | `OAC-Iris` / `oac12345`; the legacy check is removed |
| `oafe.local` | `oac.local` |
| `bridge-firmware.bin` | `iris-firmware.bin` |
| `robin-<env>-firmware.bin`, `robin-<env>-full.bin` | `motus-<env>-firmware.bin`, `motus-<env>-full.bin` |
| `~/.oae-keys/bridge-release-ed25519.pem`, `$OAFE_RELEASE_KEY` | `~/.oac-keys/release-ed25519.pem`, `$OAC_RELEASE_KEY` |
| `birkanozer/oafe`, `birkanozer.github.io/oafe/` | `birkanozer/openastrocam`, `birkanozer.github.io/openastrocam/` |
| wiki `Link-and-Phone-Guide`, `Robin-LCD-Guide` | `Iris-and-Phone-Guide`, `Motus-LCD-Guide`; the stub `Bridge-and-Phone-Guide` is removed |

## Text rules

- First mention on a page or in the README: "OAC Iris (the camera module)", "OAC Motus (the mount controller)". After
  that Iris and Motus alone. The names are not translated.
- README: "OpenAstroCam is an independent project, not affiliated with OpenAstroTech or with OpenAstro
  (openastro.net). It works with the OpenAstroExplorer mount."
- Turkish suffixes follow the new names' sounds: Iris'e, Iris'i; Motus'a, Motus'u.

## Consequences

- An OAFE board cannot update to OAC over WiFi: the loader and the old Link refuse the new signature domains, and the
  asset names differ. Later OAC to OAC updates work as today.
- Iris keeps its settings (N6). The phone has to take control again: its id belongs to the old address. The mount's own
  settings survive too: they live in a flash page the image does not cover (`docs/loader-protocol.md`), checked in t08.
- `http://oac.local` is a new origin, so the phone page's own settings start empty.
- Old FITS and JPEG files open, but their OAFE-specific fields (mode, temperature, sky method) are not recognised. The
  compare page's kept images start empty.
- GitHub redirects the old repo name; Pages does not redirect: the old calculator, compare and GPS hop addresses die.
- m26's image repo takes the new name. m03, m08, m12 and m15 bench items continue under the new names.

## Keeping it clean

`tools/check_names.py` in the gate fails on old names in tracked files: `oafe` in any case, `oae-` storage and domain
names, the old magics, `firmware/link`, `firmware/drive`, `bridge-firmware`, `OAFE Link/Drive`. Excluded: the released
part of `CHANGELOG.md`, `plans/archive/`, this plan and the new decision line. It cannot judge the words "Link", "Drive",
"bridge" and "robin", which have real uses: those are read through by the reviewer from a listing.

## Open before the repo is renamed

- Trademark registers (TMview, WIPO, TURKPATENT) have not been queried; web searches found no registration of
  OpenAstro, OpenAstroTech or OpenAstroTracker. The user decides whether to check first.
