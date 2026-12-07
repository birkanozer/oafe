# The Link's sources as one IDF component (see ../CMakeLists.txt); PlatformIO compiles them with its own flags.
FILE(GLOB_RECURSE app_sources ${CMAKE_CURRENT_SOURCE_DIR}/*.*)
idf_component_register(SRCS ${app_sources})
