# OAFE loader and its protocol

The OAFE loader is a small bare-metal program at the start of the controller's flash. It starts the firmware ("the
app"), and it lets the Link write a new app over the same UART the Link already uses for LX200, so the Drive is
updated from the phone. Code: `firmware/loader/` (the bare-metal glue), `firmware/common/oafe_loader/` (the image
header, the wire protocol, the loader's state machine and the Link's session, shared and host-tested in
`firmware/link/test/test_core/test_loader.cpp`), `firmware/drive/src/adapters/LoaderLink.cpp` (the app's side),
`firmware/link/src/hw/RobinUpdate.cpp` (the Link's side), `tools/robin_image.py` (header, combined image).

Why a loader of our own: on the Robin E3 v1.1 BOOT0 is tied to GND, so the STM32 always starts from main flash and its
ROM bootloader (which would only listen on USART1 anyway) is never reachable; the Drive-Link cable has only RX and TX, no
reset or BOOT line. The factory MKS SD bootloader was overwritten by the first OAFE install (CLAUDE.md, 2026-11-10).

## Flash layout (Robin E3, STM32F103RC, 256 KB, 2 KB pages)

| Range | What |
| --- | --- |
| `0x08000000`..`0x08003FFF` (16 KB) | the loader (`robin_e3_loader`, about 15.4 KB). Never erased by the loader itself. |
| `0x08004000`..`0x0803F7FF` (238 KB) | the app (`robin_e3`, linked here, `VECT_TAB_OFFSET` 0x4000) |
| `0x0803F800`..`0x0803FFFF` (2 KB) | the settings page of the flash EEPROM emulation: never part of the app (START refuses an image reaching it), never erased by the loader |

The settings live in the board's I2C EEPROM (AT24C32). Without one answering at boot the firmware falls back to
STM32duino's flash emulation, pinned to the page `0x0803F800` (`FLASH_BASE_ADDRESS` in the F103RC envs). Until v0.17 it
sat at the core's default `0x0807F800` (the F103xE header's bank end), above the 256 KB the F103RC is specified for,
which works only on chips that carry the extra flash. The first boot of a newer image takes the settings from the old
page once (`core/storage/FlashPageMove.hpp`): every complete write of the new page ends with a sentinel in its last byte,
so the move runs while the sentinel is missing (also again after a power cut during the move) and the new page does
not read as a factory reset; the old page is read behind a bus-fault guard and never written. The numbers are the same in the loader
(`kLayout`), the app linker script, `tools/robin_image.py` and the Link (`RobinFw` `kBoards`), pinned by
`tools/tests/test_robin_image.py`.

The loader carries an id, `OAFELDR1` at `0x08000040` (right after its 16 core vectors): `pio run -e robin_e3 -t
upload` reads it over the ST-Link and refuses to write the app alone on a board without the loader.

## Boot

At every reset the loader:

1. runs from the 8 MHz crystal ×9 = 72 MHz (an accurate UART on a cold night), falling back to the internal 8 MHz;
2. reads and clears the update request: backup registers `DR1 = 0x4F41`, `DR2 = 0x5544`, left by the app's `:XNB#`
   just before its reset (a planned reset: the loader also clears `RCC->CSR` so the app does not report a "rebooted");
3. checks the app at `0x08004000`: the header (below), the vectors, and the commit marker;
4. no request and a committed app: listens **300 ms** for the Link's HELLO on USART2 (`PA2`/`PA3`, 115200 8N1), then
   starts the app. A HELLO in that window (the Link offering an update while the user power-cycles the Drive) or a
   request: it serves the Link. With no committed app it serves the Link until there is one.
5. While serving, 30 s without a frame: it starts the app if a committed one is there (an update that never got past
   HELLO, or a COMMIT whose BOOT was lost), else it keeps waiting.

The loader never speaks first; LX200 bytes that reach it (the Link's polls at power-up, a STOP the Link lets
through while it owns the link) are skipped.

Starting the app: flash locked, SysTick off, USART2 and GPIOA reset, clocks back to the internal 8 MHz, `VTOR` set,
stack pointer and reset vector taken from the app's vector table.

## Image header

64 bytes at app base + `0x200` (after the vector table: 0x130 bytes on the F103, 0x188 on the F407), little-endian:

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 4 | magic `OAFH` |
| 4 | 2 | header version (1) |
| 6 | 2 | board id (the firmware's `BOARD`: 3001 = Robin E3) |
| 8 | 4 | flags: bit 0 OFFICIAL (built by `tools/build_release.sh` with `-DOAFE_RELEASE`), else CUSTOM |
| 12 | 16 | version, ASCII, NUL-padded (`0.16.0`, from `firmware/link/src/core/Version.hpp`) |
| 28 | 4 | image length in bytes (the whole `.bin`, a multiple of 4) |
| 32 | 4 | CRC-32 (zlib) over the image, the CRC and commit fields counted as `FF` bytes |
| 36 | 4 | commit marker |
| 40 | 2 | variant: 0 = the board's standard image; any other value names a language-pack variant of the same board (e.g. a Cyrillic LCD font and texts, `robin-<env>-cyr-firmware.bin`, BACKLOG). Reserved now so an updater can offer the variant matching the installed one; images from before the field carry 0 |
| 42 | 22 | reserved (0) |

The app emits the header (`adapters/LoaderLink.cpp`, section `.oafe_header`, placed by
`boards/STM32_MKS_ROBIN_E3/ldscript_oafe_app.ld`); `scripts/oafe_image.py` writes length and CRC into `firmware.bin`
after every link (`tools/robin_image.py patch`). The `.elf` keeps them 0: an app loaded from the `.elf` by a debugger is
not started by the loader.

**Commit marker**, two halfwords the F1 flash can each program once from erased:

| Value | Meaning | Boots? |
| --- | --- | --- |
| `FFFFFFFF` | as built: an app written by ST-Link | the loader checks its CRC once, commits it, starts it |
| `FFFF0000` | Pending: written over the UART by this loader | never, until COMMIT with a valid release signature |
| `00000000` | committed | yes, without a CRC pass |

## Wire protocol

Strict request/reply on the Link UART. The Link sends one frame and waits for its reply or a timeout, then sends the
same frame again (same seq). Every command is idempotent, so a retry after a lost reply is safe. The loader never sends
anything unsolicited. The CPU stalls while flash is erased or programmed (code runs from flash), which is why nothing
is sent before the reply.

Frame: `A5 5A | cmd | seq | len (u16 LE) | payload | CRC-32 (u32 LE, zlib) over cmd..payload`. A reply has
`cmd | 0x80`, the request's seq and a payload starting with a status byte. Payload at most 1028 bytes.

| Cmd | Request payload | Reply after the status | Does |
| --- | --- | --- | --- |
| `01` HELLO | `OAFE` | protocol version, board id, flash size, app base, app max, page size, max chunk (1024), app valid, reason (0 boot window, 1 requested, 2 no app), loader version (12 chars) | the Link is here: stay in the loader |
| `02` START | the image's 64 header bytes | - | checks magic, header version, board, length; then **erases every page of the image's range** and leaves the marker Pending. The old app is gone from here. |
| `04` WRITE | address u32 + 4..1024 data bytes (multiples of 4) | - | programs inside `[app base, app base + length)`; the same data again is Ok, other data over written flash is NotErased; the commit field is never programmed from the image |
| `05` VERIFY | - | - | Ok when the started image in flash matches its header CRC, else BadCrc. No CRC value is returned, and only after START. |
| `06` COMMIT | the 64-byte release signature | - | header in flash equals START's, image CRC, then **Ed25519 over the image in flash** (domain `"oafe-robin "`, the header's version, the release key in `OafeReleaseKey.hpp`); only then the marker is committed |
| `07` BOOT | - | - | replies, then starts the app; NoApp unless it is committed |

`03` is unused. Statuses: 0 Ok, 1 UnknownCmd, 2 BadLength, 3 State (before START), 4 BadHeader, 5 WrongBoard, 6 TooBig,
7 BadAddress (outside the started image: the loader area, past the end), 8 BadAlign, 9 NotErased, 10 FlashError,
11 BadCrc, 12 NoApp, 13 BadSig.

The Link's order (`oafe::ldr::Host`): HELLO every 100 ms until answered; checks board, size and app base against the
image; START (timeout grows with the pages it erases, 40 ms each); WRITE from the second page to the end, then the first
page (vectors and header) last; VERIFY; COMMIT (timeout 10 s: the Ed25519 check takes seconds on a 72 MHz Cortex-M3);
BOOT. A frame without a reply is sent again up to 6 times; a session that ends in no reply runs again from HELLO (three
sessions per install). A BOOT left unanswered after the acknowledged COMMIT still ends the session as done: the image is
committed and the loader starts it after 30 s without a frame, and the Link then waits for the app's `:XNV#` (up to
60 s) instead of a new HELLO round, which would only meet the new app and report `nosync`.

Power cut at any point: before START the old app is untouched; from START until COMMIT there is no bootable app and the
loader waits for the Link (the next session starts from HELLO); after COMMIT the new app runs. The native tests cut the
power after every single frame and check exactly that.

## Threat model

- Over the Link UART the loader writes only an image signed with the release key: anything written over the UART
  stays Pending, and neither BOOT, the boot check nor the 30 s path ever starts a Pending app. VERIFY reveals nothing
  but match/no match for this session's own bytes (START erased the range first), so no flash can be read out.
- The Link checks the same signature before it sends `:XNB#`, and refuses an image whose header does not match the
  board the Drive reports, an older version without the user's confirm, a custom image, and any update over a custom
  build.
- No WiFi or TCP client reaches the loader: `:XNB#` is an `:XN` leaf, which the arbiter refuses to clients, and the
  framer and arbiter drop every byte outside printable ASCII, so a loader frame (`A5 5A ...`) cannot ride inside an
  LX200 command. Only the Link's updater writes to the UART while it owns it.
- Someone with a wire on USART2 can send `:XNB#` and keep the Drive in its loader (a denial of service until the power
  is cycled) but cannot install unsigned code. `:XNB#` from any other port (USART1, USB) is refused (`0#`): the loader
  listens on the Link's UART only. Physical SWD access (ST-Link) can of course write
  anything: an app written by ST-Link (marker as built) is committed by its CRC alone, which is how custom builds run.
- Downgrades: the loader accepts any signed release; the Link asks the user before an image not newer than the Drive.
  No anti-rollback in the chip.

## The app's side

- `:XNV#` -> `<version>,<board id>,<O|C>,<loader 0/1>#`, e.g. `0.16.0,3001,O,1#`.
- `:XNB#` -> `1#` and the reset into the loader once the reply is out; `0#` while anything slews, tracks, guides, homes,
  parks or a motor runs, on a board without the loader, and from any port but the Link's. Both are Link-only (`:XN`).

## The Link's side

`hw/RobinUpdate`: Settings > Update > OAFE Drive on the phone (docs/wiki/Updates.md). Images and their `.sig` are
kept in `/OAFE/FIRMWARE/` on the card (`robin-<env>-firmware.bin`, e.g. `robin-robin_e3-firmware.bin`); the settings
backup goes to `/OAFE/BACKUP/robin-settings-<UTC>.json` (every `:XCL` row: id, key, value and the raw row) before
`:XNB#`. During the session the update owns the UART: the arbiter answers every client command with a refusal and
nothing can move. The Link's own OTA reboot, card format and catalog build wait for it.

## Boards

| Board | Loader | Why |
| --- | --- | --- |
| MKS Robin E3 v1.1 | `robin_e3_loader`, app at `0x08004000` | BOOT0 tied low, factory bootloader gone: this loader is the only way to update without an ST-Link |
| BTT SKR Mini E3 V2.0 / V1.2 | not used | the vendor SD bootloader stays (app at `0x08007000`, `firmware.bin` on the board's own card) |
| MKS Robin Nano V3 | not used | the vendor SD bootloader stays (app at `0x0800C000`); the F407 would need its own flash driver (sectors) |

A later port could chain the OAFE loader behind a vendor bootloader; until then those boards report `loader 0` and the
phone points to the installer.

## First install (once per board, ST-Link)

The release carries `robin-robin_e3-full.bin` (loader + 0xFF gap + app, `tools/robin_image.py combine`), written at
`0x08000000`. The installer does this for a Drive without the loader. From then on every update goes over the Link.
