#pragma once

// The firmware's side of the OAC loader (docs/loader-protocol.md): the image header the loader checks, the :XNV# info
// and the :XNB# restart into the loader. STM32 OAC boards; the loader itself runs only where the env sets OAC_LOADER
// (the Robin E3: app at 0x08004000, loader at 0x08000000).

// ":XNV#" body: "<version>,<board id>,<O|C>,<loader 0/1>" (O: built by tools/build_release.sh with OAC_RELEASE).
const char *oacFirmwareInfo();
// The release version (scripts/oac_version.py) and whether this is an official release build (OAC_RELEASE): the LCD's
// boot line and About page.
const char *oacFirmwareVersion();
bool oacFirmwareOfficial();
// :XNB# accepted (the caller checked that nothing moves): true when the board has the loader; the reset follows the
// reply (oacLoaderPending, f_serial.hpp).
bool oacRequestLoader();
bool oacLoaderPending();
// Leaves the update request in backup registers DR1/DR2 (the loader reads and clears them) and resets. Never returns.
[[noreturn]] void oacEnterLoader();
