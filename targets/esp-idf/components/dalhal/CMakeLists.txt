# DALHAL core as an ESP-IDF component, sources come from the shared src/ and ports/ folders
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)

# the same library copies as the PC CMake build (installed by building the root esp32dev env once)
set(LIBDEPS "${REPO_ROOT}/.pio/libdeps/esp32dev")

# As in the Arduino build: everything under src/ is built (.cpp and .c), plus the Arduino core subset in ports/.
# A new file or folder anywhere in src/ is picked up without touching this file: tools/idf_srcwatch.py (pre-script)
# makes CMake glob again when the file list changed (no CONFIGURE_DEPENDS, it made PlatformIO's "clean" run a build).
set(DALHAL_SRCS)
foreach(dir src ports/common ports/esp-idf)
    file(GLOB_RECURSE dir_srcs "${REPO_ROOT}/${dir}/*.cpp" "${REPO_ROOT}/${dir}/*.c")
    list(APPEND DALHAL_SRCS ${dir_srcs})
endforeach()
# The only files in src/ that are NOT built here: the Arduino core versions (ESP-IDF has its own in ports/esp-idf
# and targets/esp-idf/main; they test ESP32, which ESP-IDF also defines), REST devices (not ported yet), PC tests.
set(DALHAL_EXCLUDE_REGEX
    "/src/main\\.cpp$"
    "/src/System/(FS_Http|HttpServer|OTA|System)\\.cpp$"
    "/src/DALHAL/Devices/API/"
    "_Parser_Tests\\.cpp$"
)
foreach(re ${DALHAL_EXCLUDE_REGEX})
    list(FILTER DALHAL_SRCS EXCLUDE REGEX "${re}")
endforeach()
# library sources (outside the repo source folders)
list(APPEND DALHAL_SRCS
    "${REPO_ROOT}/lib/PubSubClient/src/PubSubClient.cpp"
    "${REPO_ROOT}/lib/PubSubClient/src/PubSubClient_ErrorStrings.cpp"
    # WS2812FX with its effects, on Adafruit_NeoPixel; the pixel output (espShow) is Drivers/WS2812 on the
    # ESP-IDF RMT driver, the library's esp.c (Arduino RMT HAL) is not built
    "${LIBDEPS}/Adafruit NeoPixel/Adafruit_NeoPixel.cpp"
    "${LIBDEPS}/WS2812FX/src/WS2812FX.cpp"
    "${LIBDEPS}/WS2812FX/src/modes.cpp"
    "${LIBDEPS}/WS2812FX/src/modes_funcs.cpp"
    # SSD1306 display: Adafruit_GFX (drawing, fonts) + Adafruit_SSD1306 on ports/esp-idf/Wire (Drivers::I2C_Bus)
    "${LIBDEPS}/Adafruit GFX Library/Adafruit_GFX.cpp"
    "${LIBDEPS}/Adafruit SSD1306/Adafruit_SSD1306.cpp"
)

# ports/common + ports/esp-idf provide the Arduino core subset, each folder is a header root
file(GLOB PORT_DIRS LIST_DIRECTORIES true "${REPO_ROOT}/ports/common/*" "${REPO_ROOT}/ports/esp-idf/*")

idf_component_register(
    SRCS ${DALHAL_SRCS}
    INCLUDE_DIRS
        "${REPO_ROOT}/src"
        ${PORT_DIRS}
        "${LIBDEPS}/ArduinoJson/src"
        "${LIBDEPS}/Adafruit NeoPixel"
        "${LIBDEPS}/WS2812FX/src"
        "${LIBDEPS}/Adafruit GFX Library"
        "${LIBDEPS}/Adafruit SSD1306"
        "${REPO_ROOT}/lib/PubSubClient/src"
    REQUIRES driver esp_timer esp_system freertos lwip esp_wifi esp_netif esp_event nvs_flash esp_http_server app_update esp_partition spi_flash espcoredump
             fatfs sdmmc esp_driver_sdmmc esp_driver_sdspi esp_driver_spi # SD card (Drivers/SD)
             esp_eth # W5500 link (System/Network/Links/EthW5500Link_ESPIDF.cpp)
)

# ESP32 = chip family, as the Arduino core defines it. DALHAL_BACKEND_ESPIDF comes from Platform.h
# (ESP_PLATFORM without ARDUINO) and tells the Arduino core and the ESP-IDF backend apart.
# board define, selects the GPIO list in DALHAL_GPIO_Manager.cpp (as -D ESP32DEV etc in the Arduino envs)
# override with: idf.py -DDALHAL_BOARD=ESP32WROVER_E_IE build
if(NOT DALHAL_BOARD)
    if(IDF_TARGET STREQUAL "esp32c6")
        set(DALHAL_BOARD waveshare_esp32c6_zero)
    elseif(IDF_TARGET STREQUAL "esp32c3")
        set(DALHAL_BOARD seeed_xiao_esp32c3)
    else()
        set(DALHAL_BOARD ESP32DEV)
    endif()
endif()
target_compile_definitions(${COMPONENT_LIB} PUBLIC ESP32 ${DALHAL_BOARD})
# board settings as build flags (as -D in the Arduino envs), e.g. the SD card wiring (Drivers/SD/DALHAL_SD_Card.h):
# board_build.cmake_extra_args = -DDALHAL_DEFINES=DALHAL_SD_SDMMC_PULLUP_PIN=23 (more: separated with ;)
if(DALHAL_DEFINES)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC ${DALHAL_DEFINES})
endif()
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-variable -Wno-unused-function)

# Adafruit_NeoPixel / WS2812FX: Adafruit_NeoPixel.h includes Arduino.h only when ARDUINO is defined (not on this
# backend) and tests ESP_IDF_VERSION, so the library files get both headers forced in (DALHAL_NeoPixel_Prelude.h).
# Its destructor releases the output (shows 0 bytes -> Drivers/WS2812 gives the RMT channel back) only under
# ARDUINO_ARCH_ESP32, Adafruit_NeoPixel.cpp is the only file that gets it.
set(NEOPIXEL_LIB_SRCS
    "${LIBDEPS}/Adafruit NeoPixel/Adafruit_NeoPixel.cpp"
    "${LIBDEPS}/WS2812FX/src/WS2812FX.cpp"
    "${LIBDEPS}/WS2812FX/src/modes.cpp"
    "${LIBDEPS}/WS2812FX/src/modes_funcs.cpp"
)
set_source_files_properties(${NEOPIXEL_LIB_SRCS} PROPERTIES COMPILE_OPTIONS "-include;${REPO_ROOT}/src/DALHAL/Drivers/WS2812/DALHAL_NeoPixel_Prelude.h")
set_source_files_properties("${LIBDEPS}/Adafruit NeoPixel/Adafruit_NeoPixel.cpp" PROPERTIES COMPILE_DEFINITIONS ARDUINO_ARCH_ESP32)
# Adafruit_GFX / Adafruit_SSD1306: they expect an Arduino core, see DALHAL_Adafruit_SSD1306.h (forced in, lib mode)
set(ADAFRUIT_GFX_LIB_SRCS
    "${LIBDEPS}/Adafruit GFX Library/Adafruit_GFX.cpp"
    "${LIBDEPS}/Adafruit SSD1306/Adafruit_SSD1306.cpp"
)
set_source_files_properties(${ADAFRUIT_GFX_LIB_SRCS} PROPERTIES
    COMPILE_OPTIONS "-include;${REPO_ROOT}/src/DALHAL/Devices/Display/SSD1306/DALHAL_Adafruit_SSD1306.h"
    COMPILE_DEFINITIONS DALHAL_ADAFRUIT_LIB_SOURCE)

# FrontendFiles/Generated from APIFrontendFiles/ in the repo root (the same generator as the PlatformIO and PC
# builds), only rewrites the header when a GUI file changed
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(python PYTHON)
    execute_process(COMMAND ${python} "${REPO_ROOT}/tools/gen_frontend.py" WORKING_DIRECTORY "${REPO_ROOT}")
    # re-run cmake (and so the generator) when a GUI file changes, a new file is seen by the next re-run;
    # not for APIFrontendFiles/ext/ (the extensions, not built in: an edit there needs no cmake run)
    file(GLOB_RECURSE FRONTEND_WWW_FILES "${REPO_ROOT}/APIFrontendFiles/*")
    list(FILTER FRONTEND_WWW_FILES EXCLUDE REGEX "/APIFrontendFiles/ext/")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FRONTEND_WWW_FILES})
endif()
