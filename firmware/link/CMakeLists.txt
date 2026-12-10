# ESP-IDF project file of the esp32s3cam build (framework = arduino, espidf: Arduino as an IDF component, so lwIP and
# the rest of IDF are built from source with sdkconfig.defaults). PlatformIO drives it; the sources are in src/.
cmake_minimum_required(VERSION 3.16.0)
# The app description's version is the Link's own (OAFE_BRIDGE_VERSION), not `git describe` (reproducible images).
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/src/core/Version.hpp" _oafe_ver REGEX "^#define OAFE_BRIDGE_VERSION \"")
string(REGEX REPLACE "^#define OAFE_BRIDGE_VERSION \"([^\"]*)\".*" "\\1" PROJECT_VER "${_oafe_ver}")
# The project component named esp32-camera (vendor/, patched: PATCHES.md) overrides the managed espressif__esp32-camera;
# the registry entry and dependencies.lock stay as they are.
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/vendor/esp32-camera")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(oafe_link)
