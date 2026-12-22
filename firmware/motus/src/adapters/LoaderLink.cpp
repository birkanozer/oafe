#ifdef ARDUINO
    #include "../../Configuration.hpp"
#endif

#if defined(ARDUINO_ARCH_STM32) && OAC_STM32

    #include <stdio.h>

    #include "stm32_def.h"  // CMSIS registers without Arduino.h (its Interrupts.h trips -Wshadow)
    #include "LoaderLink.hpp"

    #ifndef OAC_FW_VERSION
        #define OAC_FW_VERSION "0.0.0"  // scripts/oac_version.py sets it from firmware/iris/src/core/Version.hpp
    #endif
    #ifndef OAC_LOADER
        #define OAC_LOADER 0
    #endif
    #if defined(OAC_RELEASE)
        #define OAC_FW_FLAG 'O'
    #else
        #define OAC_FW_FLAG 'C'
    #endif
    #ifndef OAC_FW_VARIANT
        #define OAC_FW_VARIANT 0  // the image header's variant field: 0 = the standard image (no language pack)
    #endif

    #if OAC_LOADER
        #include <stddef.h>
        #include "../../../common/oac_loader/src/OacImage.hpp"

namespace
{
// The 64-byte image header (OacImage.hpp) at app base + 0x200: the linker script puts section .oac_header there
// (boards/STM32_MKS_ROBIN_E3/ldscript_oac_app.ld); tools/motus_image.py fills length and CRC into the .bin after the
// link. Little-endian, as the loader reads it.
struct AppHeader
{
    uint32_t magic;
    uint16_t headerVersion;
    uint16_t boardId;
    uint32_t flags;
    char version[oac::kVersionLen];
    uint32_t length;
    uint32_t crc;
    uint32_t commit;
    uint16_t variant;
    uint16_t reserved16;
    uint32_t reserved[5];
};
static_assert(sizeof(AppHeader) == oac::kHeaderSize, "header size");
static_assert(offsetof(AppHeader, version) == oac::kOffVersion, "header layout");
static_assert(offsetof(AppHeader, length) == oac::kOffLength, "header layout");
static_assert(offsetof(AppHeader, commit) == oac::kOffCommit, "header layout");
static_assert(offsetof(AppHeader, variant) == oac::kOffVariant, "header layout");
static_assert(sizeof(OAC_FW_VERSION) <= oac::kVersionLen, "OAC_FW_VERSION is longer than 15 characters");
}  // namespace

extern "C" __attribute__((section(".oac_header"), used)) const AppHeader oacAppHeader = {
    oac::kHeaderMagic, oac::kHeaderVersion, BOARD, OAC_FW_FLAG == 'O' ? oac::kFlagOfficial : 0u, OAC_FW_VERSION, 0, 0,
    oac::kErasedWord,  OAC_FW_VARIANT, 0, {}};
    #endif

namespace
{
bool pending = false;
char info[40];
}  // namespace

const char *oacFirmwareVersion()
{
    return OAC_FW_VERSION;
}

bool oacFirmwareOfficial()
{
    return OAC_FW_FLAG == 'O';
}

const char *oacFirmwareInfo()
{
    if (!info[0])
        snprintf(info, sizeof info, "%s,%d,%c,%d", OAC_FW_VERSION, BOARD, OAC_FW_FLAG, OAC_LOADER);
    return info;
}

bool oacRequestLoader()
{
    pending = OAC_LOADER != 0;
    return pending;
}

bool oacLoaderPending()
{
    return pending;
}

void oacEnterLoader()
{
    #if OAC_LOADER
    __disable_irq();
    RCC->APB1ENR |= RCC_APB1ENR_PWREN | RCC_APB1ENR_BKPEN;
    (void) RCC->APB1ENR;
    PWR->CR |= PWR_CR_DBP;
    BKP->DR1 = 0x4F41;  // "OA"
    BKP->DR2 = 0x5544;  // "UD": an update was asked for (firmware/loader/src/main.cpp)
    NVIC_SystemReset();
    #endif
    for (;;)
    {
    }
}

#endif
