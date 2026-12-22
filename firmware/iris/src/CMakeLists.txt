# Iris's sources as one IDF component (see ../CMakeLists.txt); PlatformIO compiles them with its own flags.
FILE(GLOB_RECURSE app_sources ${CMAKE_CURRENT_SOURCE_DIR}/*.*)
idf_component_register(SRCS ${app_sources})
# net/FrontDoor.cpp hands finished TLS sessions to esp_http_server through its internal header (pinned IDF, checked there).
idf_component_get_property(_httpd_dir esp_http_server COMPONENT_DIR)
target_include_directories(${COMPONENT_LIB} PRIVATE "${_httpd_dir}/src" "${_httpd_dir}/src/port/esp32")
