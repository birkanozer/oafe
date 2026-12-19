#pragma once

// Link board: Freenove-style ESP32-S3 WROOM CAM (ESP32-S3, 16 MB flash, 8 MB octal PSRAM, OV2640/OV5640 on the DVP
// port, microSD on SDMMC 1-bit, native USB). Status: fully supported (the project's bench and sky board).
// Pins: camera 4-13 and 15-18, SD 38-40, octal PSRAM 35-37, USB 19/20, straps 0/3/45/46 are taken by the board.
// GPIO43/44 (UART0) are avoided: the ROM boot log goes out on 43 and would reach the controller at every boot.
// Source: Freenove ESP32-S3 WROOM CAM pinout (camera map as in the vendor's CameraWebServer example), confirmed in the
// spike and on the bench. Every value is #ifndef: Configuration_bridge_local.hpp may override a pin.
// Selected by OAFE_BRIDGE_BOARD (BridgeBoard.hpp, the PlatformIO env's -D). docs/porting-a-board.md: adding a board.

// ---- Drive UART link (docs/wiring.md "OAFE Link (ESP32-S3 CAM)") ----
#ifndef OAFE_ROBIN_UART_NUM
#define OAFE_ROBIN_UART_NUM 1  // ESP32-S3 UART number for the controller; 1 or 2 (0 carries the boot log)
#endif
#ifndef OAFE_ROBIN_RX_PIN
#define OAFE_ROBIN_RX_PIN 41  // ESP32 RX <- Robin E3 PA2 (USART2 TX); a free GPIO, not a camera/flash pin
#endif
#ifndef OAFE_ROBIN_TX_PIN
#define OAFE_ROBIN_TX_PIN 42  // ESP32 TX -> Robin E3 PA3 (USART2 RX)
#endif

// ---- Focus: stock 28BYJ-48 on the camera module's ULN2003, IN1..IN4 ----
#ifndef OAFE_FOCUS_IN1_PIN
#define OAFE_FOCUS_IN1_PIN 1
#endif
#ifndef OAFE_FOCUS_IN2_PIN
#define OAFE_FOCUS_IN2_PIN 14
#endif
#ifndef OAFE_FOCUS_IN3_PIN
#define OAFE_FOCUS_IN3_PIN 21
#endif
#ifndef OAFE_FOCUS_IN4_PIN
#define OAFE_FOCUS_IN4_PIN 47
#endif

// ---- Camera (DVP), -1 = not wired ----
#ifndef OAFE_CAM_XCLK_PIN
#define OAFE_CAM_XCLK_PIN 15
#endif
#ifndef OAFE_CAM_SIOD_PIN
#define OAFE_CAM_SIOD_PIN 4  // SCCB SDA
#endif
#ifndef OAFE_CAM_SIOC_PIN
#define OAFE_CAM_SIOC_PIN 5  // SCCB SCL
#endif
#ifndef OAFE_CAM_D0_PIN
#define OAFE_CAM_D0_PIN 11  // Y2
#endif
#ifndef OAFE_CAM_D1_PIN
#define OAFE_CAM_D1_PIN 9  // Y3
#endif
#ifndef OAFE_CAM_D2_PIN
#define OAFE_CAM_D2_PIN 8  // Y4
#endif
#ifndef OAFE_CAM_D3_PIN
#define OAFE_CAM_D3_PIN 10  // Y5
#endif
#ifndef OAFE_CAM_D4_PIN
#define OAFE_CAM_D4_PIN 12  // Y6
#endif
#ifndef OAFE_CAM_D5_PIN
#define OAFE_CAM_D5_PIN 18  // Y7
#endif
#ifndef OAFE_CAM_D6_PIN
#define OAFE_CAM_D6_PIN 17  // Y8
#endif
#ifndef OAFE_CAM_D7_PIN
#define OAFE_CAM_D7_PIN 16  // Y9
#endif
#ifndef OAFE_CAM_VSYNC_PIN
#define OAFE_CAM_VSYNC_PIN 6
#endif
#ifndef OAFE_CAM_HREF_PIN
#define OAFE_CAM_HREF_PIN 7
#endif
#ifndef OAFE_CAM_PCLK_PIN
#define OAFE_CAM_PCLK_PIN 13
#endif
#ifndef OAFE_CAM_PWDN_PIN
#define OAFE_CAM_PWDN_PIN -1
#endif
#ifndef OAFE_CAM_RESET_PIN
#define OAFE_CAM_RESET_PIN -1
#endif

// ---- Camera temperature sensor: NTC divider on one ADC pin, -1 = the board has none ----
#ifndef OAFE_CAM_TEMP_PIN
#define OAFE_CAM_TEMP_PIN 2  // ADC1 channel 1, the only free ADC1 pin (ADC2 is unusable while WiFi runs)
#endif

// ---- microSD (SDMMC 1-bit) ----
#ifndef OAFE_SD_CMD_PIN
#define OAFE_SD_CMD_PIN 38
#endif
#ifndef OAFE_SD_CLK_PIN
#define OAFE_SD_CLK_PIN 39
#endif
#ifndef OAFE_SD_D0_PIN
#define OAFE_SD_D0_PIN 40
#endif
