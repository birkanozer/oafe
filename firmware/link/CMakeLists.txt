# ESP-IDF project file of the esp32s3cam build (framework = arduino, espidf: Arduino as an IDF component, so lwIP and
# the rest of IDF are built from source with sdkconfig.defaults). PlatformIO drives it; the sources are in src/.
cmake_minimum_required(VERSION 3.16.0)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(oafe_link)
