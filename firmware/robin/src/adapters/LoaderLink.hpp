#pragma once

// The firmware's side of the OAFE loader (docs/loader-protocol.md): the image header the loader checks, the :XNV# info
// and the :XNB# restart into the loader. STM32 OAFE boards; the loader itself runs only where the env sets OAFE_LOADER
// (the Robin E3: app at 0x08004000, loader at 0x08000000).

// ":XNV#" body: "<version>,<board id>,<O|C>,<loader 0/1>" (O: built by tools/build_release.sh with OAFE_RELEASE).
const char *oafeFirmwareInfo();
// The release version (scripts/oafe_version.py) and whether this is an official release build (OAFE_RELEASE): the LCD's
// boot line and About page.
const char *oafeFirmwareVersion();
bool oafeFirmwareOfficial();
// :XNB# accepted (the caller checked that nothing moves): true when the board has the loader; the reset follows the
// reply (oafeLoaderPending, f_serial.hpp).
bool oafeRequestLoader();
bool oafeLoaderPending();
// Leaves the update request in backup registers DR1/DR2 (the loader reads and clears them) and resets. Never returns.
[[noreturn]] void oafeEnterLoader();
