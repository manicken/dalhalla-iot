# DALHAL recovery updater (factory partition), plain ESP-IDF, nothing of DALHAL
cmake_minimum_required(VERSION 3.16)

# the app description version (esp_app_desc_t, read by DALHAL's System Info from the factory partition) is
# RECOVERY_VERSION of main/rc_version.h, not git describe
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/main/rc_version.h" rc_version_line REGEX "#define RECOVERY_VERSION")
string(REGEX MATCH "\"([^\"]+)\"" rc_version_match "${rc_version_line}")
set(PROJECT_VER "${CMAKE_MATCH_1}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(dalhal_recovery)
