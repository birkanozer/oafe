#ifdef ARDUINO
    #include "../../Configuration.hpp"
#endif

#if defined(ARDUINO_ARCH_STM32) && OAFE_STM32

    #include <stdio.h>

    #include "stm32_def.h"  // CMSIS registers without Arduino.h (its Interrupts.h trips -Wshadow)
    #include "LoaderLink.hpp"

    #ifndef OAFE_FW_VERSION
        #define OAFE_FW_VERSION "0.0.0"  // scripts/oafe_version.py sets it from firmware/esp32/src/core/Version.hpp
    #endif
    #ifndef OAFE_LOADER
        #define OAFE_LOADER 0
    #endif
    #if defined(OAFE_RELEASE)
        #define OAFE_FW_FLAG 'O'
    #else
        #define OAFE_FW_FLAG 'C'
    #endif
    #ifndef OAFE_FW_VARIANT
        #define OAFE_FW_VARIANT 0  // the image header's variant field: 0 = the standard image (no language pack)
    #endif

    #if OAFE_LOADER
        #include <stddef.h>
        #include "../../../common/oafe_loader/src/OafeImage.hpp"

namespace
{
// The 64-byte image header (OafeImage.hpp) at app base + 0x200: the linker script puts section .oafe_header there
// (boards/STM32_MKS_ROBIN_E3/ldscript_oafe_app.ld); tools/robin_image.py fills length and CRC into the .bin after the
// link. Little-endian, as the loader reads it.
struct AppHeader
{
    uint32_t magic;
    uint16_t headerVersion;
    uint16_t boardId;
    uint32_t flags;
    char version[oafe::kVersionLen];
    uint32_t length;
    uint32_t crc;
    uint32_t commit;
    uint16_t variant;
    uint16_t reserved16;
    uint32_t reserved[5];
};
static_assert(sizeof(AppHeader) == oafe::kHeaderSize, "header size");
static_assert(offsetof(AppHeader, version) == oafe::kOffVersion, "header layout");
static_assert(offsetof(AppHeader, length) == oafe::kOffLength, "header layout");
static_assert(offsetof(AppHeader, commit) == oafe::kOffCommit, "header layout");
static_assert(offsetof(AppHeader, variant) == oafe::kOffVariant, "header layout");
static_assert(sizeof(OAFE_FW_VERSION) <= oafe::kVersionLen, "OAFE_FW_VERSION is longer than 15 characters");
}  // namespace

extern "C" __attribute__((section(".oafe_header"), used)) const AppHeader oafeAppHeader = {
    oafe::kHeaderMagic, oafe::kHeaderVersion, BOARD, OAFE_FW_FLAG == 'O' ? oafe::kFlagOfficial : 0u, OAFE_FW_VERSION, 0, 0,
    oafe::kErasedWord,  OAFE_FW_VARIANT, 0, {}};
    #endif

namespace
{
bool pending = false;
char info[40];
}  // namespace

const char *oafeFirmwareVersion()
{
    return OAFE_FW_VERSION;
}

bool oafeFirmwareOfficial()
{
    return OAFE_FW_FLAG == 'O';
}

const char *oafeFirmwareInfo()
{
    if (!info[0])
        snprintf(info, sizeof info, "%s,%d,%c,%d", OAFE_FW_VERSION, BOARD, OAFE_FW_FLAG, OAFE_LOADER);
    return info;
}

bool oafeRequestLoader()
{
    pending = OAFE_LOADER != 0;
    return pending;
}

bool oafeLoaderPending()
{
    return pending;
}

void oafeEnterLoader()
{
    #if OAFE_LOADER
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
