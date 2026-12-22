#pragma once

// Iris board selection: one pins file per camera board under include/boards/, chosen by OAC_IRIS_BOARD (set by
// the PlatformIO env, e.g. -D OAC_IRIS_BOARD=OAC_IRIS_BOARD_ESP32S3_CAM). Without it (native tests) the ESP32-S3
// CAM is used. docs/boards.md lists the boards and their status; docs/porting-a-board.md says how to add one.
#define OAC_IRIS_BOARD_ESP32S3_CAM 1  // Freenove-style ESP32-S3 WROOM CAM (fully supported)

#ifndef OAC_IRIS_BOARD
#define OAC_IRIS_BOARD OAC_IRIS_BOARD_ESP32S3_CAM
#endif

#if OAC_IRIS_BOARD == OAC_IRIS_BOARD_ESP32S3_CAM
#include "boards/esp32s3_cam.hpp"
#else
#error Unknown OAC_IRIS_BOARD: add include/boards/<board>.hpp and a line here (docs/porting-a-board.md)
#endif
