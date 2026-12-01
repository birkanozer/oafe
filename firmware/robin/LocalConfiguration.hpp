#pragma once

#include "Constants.hpp"

// OAFE release builds (tools/build_release.sh sets OAFE_RELEASE): the image must be built from the committed example,
// never from a git-ignored local file.
#if defined(OAFE_RELEASE)
    #if __has_include("Configuration_local.hpp") || __has_include("Configuration_local_robin_e3.hpp")
        #error "OAFE_RELEASE: a git-ignored Configuration_local*.hpp is present; build releases with tools/build_release.sh"
    #elif __has_include("Configuration_local_skr_mini_e3_v2.hpp") || __has_include("Configuration_local_skr_mini_e3_v1_2.hpp")
        #error "OAFE_RELEASE: a git-ignored Configuration_local*.hpp is present; build releases with tools/build_release.sh"
    #elif __has_include("Configuration_local_robin_nano_v3.hpp")
        #error "OAFE_RELEASE: a git-ignored Configuration_local*.hpp is present; build releases with tools/build_release.sh"
    #endif
#endif

#if defined(NO_LOCAL_CONFIG)
// Don't load local configuration file
#elif defined(MATRIX_LOCAL_CONFIG)
    #include "Configuration_local_matrix.hpp"
#elif BOARD == BOARD_AVR_RAMPS && __has_include("Configuration_local_ramps.hpp")
    #include "Configuration_local_ramps.hpp"
#elif BOARD == BOARD_AVR_MKS_GEN_L_V21 && __has_include("Configuration_local_mksgenlv21.hpp")
    #include "Configuration_local_mksgenlv21.hpp"
#elif BOARD == BOARD_AVR_MKS_GEN_L_V2 && __has_include("Configuration_local_mksgenlv2.hpp")
    #include "Configuration_local_mksgenlv2.hpp"
#elif BOARD == BOARD_AVR_MKS_GEN_L_V1 && __has_include("Configuration_local_mksgenlv1.hpp")
    #include "Configuration_local_mksgenlv1.hpp"
#elif BOARD == BOARD_ESP32_ESP32DEV && __has_include("Configuration_local_esp32dev.hpp")
    #include "Configuration_local_esp32dev.hpp"
#elif BOARD == BOARD_OAE_V1 && __has_include("Configuration_local_oae.hpp")
    #include "Configuration_local_oae.hpp"
#elif BOARD == BOARD_RP2040_JACKW01 && __has_include("Configuration_local_rp2040_jackw01.hpp")
    #include "Configuration_local_rp2040_jackw01.hpp"
#elif BOARD == BOARD_RP2040_SKR_PICO && __has_include("Configuration_local_rp2040_skr_pico.hpp")
    #include "Configuration_local_rp2040_skr_pico.hpp"
#elif BOARD == BOARD_STM32_MKS_ROBIN_E3 && __has_include("Configuration_local_robin_e3.hpp")
    #include "Configuration_local_robin_e3.hpp"
#elif BOARD == BOARD_STM32_MKS_ROBIN_E3
    #include "Configuration_local_examples/Configuration_local_robin_e3.hpp"
// Other OAFE boards: your Configuration_local_<board>.hpp in firmware/robin/, else the committed example (docs/configuration.md)
#elif BOARD == BOARD_STM32_BTT_SKR_MINI_E3_V2 && __has_include("Configuration_local_skr_mini_e3_v2.hpp")
    #include "Configuration_local_skr_mini_e3_v2.hpp"
#elif BOARD == BOARD_STM32_BTT_SKR_MINI_E3_V2
    #include "Configuration_local_examples/Configuration_local_skr_mini_e3_v2.hpp"
#elif BOARD == BOARD_STM32_BTT_SKR_MINI_E3_V1_2 && __has_include("Configuration_local_skr_mini_e3_v1_2.hpp")
    #include "Configuration_local_skr_mini_e3_v1_2.hpp"
#elif BOARD == BOARD_STM32_BTT_SKR_MINI_E3_V1_2
    #include "Configuration_local_examples/Configuration_local_skr_mini_e3_v1_2.hpp"
#elif BOARD == BOARD_STM32_MKS_ROBIN_NANO_V3 && __has_include("Configuration_local_robin_nano_v3.hpp")
    #include "Configuration_local_robin_nano_v3.hpp"
#elif BOARD == BOARD_STM32_MKS_ROBIN_NANO_V3
    #include "Configuration_local_examples/Configuration_local_robin_nano_v3.hpp"
#elif __has_include("Configuration_local.hpp")
    #include "Configuration_local.hpp"
#endif