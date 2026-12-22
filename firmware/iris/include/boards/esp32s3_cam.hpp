#pragma once

// Iris board: Freenove-style ESP32-S3 WROOM CAM (ESP32-S3, 16 MB flash, 8 MB octal PSRAM, OV2640/OV5640 on the DVP
// port, microSD on SDMMC 1-bit, native USB). Status: fully supported (the project's bench and sky board).
// Pins: camera 4-13 and 15-18, SD 38-40, octal PSRAM 35-37, USB 19/20, straps 0/3/45/46 are taken by the board.
// GPIO43/44 (UART0) are avoided: the ROM boot log goes out on 43 and would reach the controller at every boot.
// Source: Freenove ESP32-S3 WROOM CAM pinout (camera map as in the vendor's CameraWebServer example), confirmed in the
// spike and on the bench. Every value is #ifndef: Configuration_iris_local.hpp may override a pin.
// Selected by OAC_IRIS_BOARD (IrisBoard.hpp, the PlatformIO env's -D). docs/porting-a-board.md: adding a board.

// ---- Motus UART link (docs/wiring.md "OAC Iris (ESP32-S3 CAM)") ----
#ifndef OAC_MOTUS_UART_NUM
#define OAC_MOTUS_UART_NUM 1  // ESP32-S3 UART number for the controller; 1 or 2 (0 carries the boot log)
#endif
#ifndef OAC_MOTUS_RX_PIN
#define OAC_MOTUS_RX_PIN 41  // ESP32 RX <- Robin E3 PA2 (USART2 TX); a free GPIO, not a camera/flash pin
#endif
#ifndef OAC_MOTUS_TX_PIN
#define OAC_MOTUS_TX_PIN 42  // ESP32 TX -> Robin E3 PA3 (USART2 RX)
#endif

// ---- Focus: stock 28BYJ-48 on the camera module's ULN2003, IN1..IN4 ----
#ifndef OAC_FOCUS_IN1_PIN
#define OAC_FOCUS_IN1_PIN 1
#endif
#ifndef OAC_FOCUS_IN2_PIN
#define OAC_FOCUS_IN2_PIN 14
#endif
#ifndef OAC_FOCUS_IN3_PIN
#define OAC_FOCUS_IN3_PIN 21
#endif
#ifndef OAC_FOCUS_IN4_PIN
#define OAC_FOCUS_IN4_PIN 47
#endif

// ---- Camera (DVP), -1 = not wired ----
#ifndef OAC_CAM_XCLK_PIN
#define OAC_CAM_XCLK_PIN 15
#endif
#ifndef OAC_CAM_SIOD_PIN
#define OAC_CAM_SIOD_PIN 4  // SCCB SDA
#endif
#ifndef OAC_CAM_SIOC_PIN
#define OAC_CAM_SIOC_PIN 5  // SCCB SCL
#endif
#ifndef OAC_CAM_D0_PIN
#define OAC_CAM_D0_PIN 11  // Y2
#endif
#ifndef OAC_CAM_D1_PIN
#define OAC_CAM_D1_PIN 9  // Y3
#endif
#ifndef OAC_CAM_D2_PIN
#define OAC_CAM_D2_PIN 8  // Y4
#endif
#ifndef OAC_CAM_D3_PIN
#define OAC_CAM_D3_PIN 10  // Y5
#endif
#ifndef OAC_CAM_D4_PIN
#define OAC_CAM_D4_PIN 12  // Y6
#endif
#ifndef OAC_CAM_D5_PIN
#define OAC_CAM_D5_PIN 18  // Y7
#endif
#ifndef OAC_CAM_D6_PIN
#define OAC_CAM_D6_PIN 17  // Y8
#endif
#ifndef OAC_CAM_D7_PIN
#define OAC_CAM_D7_PIN 16  // Y9
#endif
#ifndef OAC_CAM_VSYNC_PIN
#define OAC_CAM_VSYNC_PIN 6
#endif
#ifndef OAC_CAM_HREF_PIN
#define OAC_CAM_HREF_PIN 7
#endif
#ifndef OAC_CAM_PCLK_PIN
#define OAC_CAM_PCLK_PIN 13
#endif
#ifndef OAC_CAM_PWDN_PIN
#define OAC_CAM_PWDN_PIN -1
#endif
#ifndef OAC_CAM_RESET_PIN
#define OAC_CAM_RESET_PIN -1
#endif

// ---- Camera temperature sensor: NTC divider on one ADC pin, -1 = the board has none ----
#ifndef OAC_CAM_TEMP_PIN
#define OAC_CAM_TEMP_PIN 2  // ADC1 channel 1, the only free ADC1 pin (ADC2 is unusable while WiFi runs)
#endif

// ---- microSD (SDMMC 1-bit) ----
#ifndef OAC_SD_CMD_PIN
#define OAC_SD_CMD_PIN 38
#endif
#ifndef OAC_SD_CLK_PIN
#define OAC_SD_CLK_PIN 39
#endif
#ifndef OAC_SD_D0_PIN
#define OAC_SD_D0_PIN 40
#endif
