# DALHAL core as an ESP-IDF component, sources come from the shared src/ and ports/ folders
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)

# the same library copies as the PC CMake build (installed by building the root esp32dev env once)
set(LIBDEPS "${REPO_ROOT}/.pio/libdeps/esp32dev")

# the parts of src/ that are built on ESP-IDF so far, the rest follows when its ports exist
set(DALHAL_SRC_DIRS
    src/DALHAL/API
    src/DALHAL/Core
    src/DALHAL/ScriptEngine
    src/DALHAL/Support
    src/DALHAL/Devices/Script
    src/DALHAL/Devices/GeneralInputs
    src/DALHAL/Devices/GeneralOutputs
    src/DALHAL/Devices/DeviceContainer
    src/DALHAL/Devices/HomeAssistant
    src/DALHAL/Devices/Actuators
    src/DALHAL/Devices/RF433
    src/DALHAL/Devices/I2C_Master
    src/DALHAL/Devices/SPI_Master
    src/DALHAL/Drivers/I2C
    src/DALHAL/Devices/REGO600
    src/DALHAL/Drivers/REGO600
    src/DALHAL/Drivers/UART
    src/DALHAL/Devices/UART_Bridge
    src/DALHAL/Devices/HAN
    src/DALHAL/Drivers/HAN
    src/DALHAL/Devices/Sensors/OneWireTemp
    src/DALHAL/Drivers/OneWire
    src/DALHAL/Devices/Sensors/DHT
    src/DALHAL/Drivers/DHT
    src/DALHAL/Devices/Lights/WS2812
    src/DALHAL/Drivers/WS2812
    src/DALHAL/Drivers/SD
    src/DALHAL/Drivers/SPI
    src/DALHAL/Devices/System
    src/DALHAL/Devices/Display
    src/DALHAL/Devices/DataStorageServices/ThingSpeak
    src/App
    src/DALHAL/Devices/_Registry
    src/DALHAL/Devices/Template
    src/Scheduler
    src/System/Network
    src/System/Platform
    ports/common
    ports/esp-idf
)

set(DALHAL_SRCS)
foreach(dir ${DALHAL_SRC_DIRS})
    # no CONFIGURE_DEPENDS, ESP-IDF also evaluates this file in script mode, new files need a reconfigure
    file(GLOB_RECURSE dir_srcs "${REPO_ROOT}/${dir}/*.cpp")
    list(APPEND DALHAL_SRCS ${dir_srcs})
endforeach()
# PC only test code
list(FILTER DALHAL_SRCS EXCLUDE REGEX ".*_Parser_Tests\\.cpp$")
# single files from folders that are not built as a whole yet
list(APPEND DALHAL_SRCS
    "${REPO_ROOT}/src/DALHAL/DALHAL.cpp"
    "${REPO_ROOT}/src/DALHAL/Drivers/RF433.cpp"
    "${REPO_ROOT}/src/DALHAL/Drivers/HeartbeatLed.cpp"
    "${REPO_ROOT}/src/Support/LittleFS_ext.cpp"
    "${REPO_ROOT}/src/Support/FS_Json.cpp"
    "${REPO_ROOT}/src/Support/NTP.cpp"
    "${REPO_ROOT}/src/Support/mimetable.cpp"
    "${REPO_ROOT}/src/Support/Time_ext.cpp"
    "${REPO_ROOT}/src/System/WiFiConnectionManager.cpp"
    "${REPO_ROOT}/src/System/DeviceUID.cpp"
    "${REPO_ROOT}/src/System/Info.cpp"
    "${REPO_ROOT}/src/System/RecoveryUpdater.cpp"
    "${REPO_ROOT}/lib/PubSubClient/src/PubSubClient.cpp"
    "${REPO_ROOT}/lib/PubSubClient/src/PubSubClient_ErrorStrings.cpp"
    "${LIBDEPS}/Time/Time.cpp"
    "${LIBDEPS}/TimeAlarms/TimeAlarms.cpp"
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
        "${LIBDEPS}/Time"
        "${LIBDEPS}/TimeAlarms"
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

# FrontendFiles/Generated from FrontendFiles/www (the same generator as the PlatformIO and PC builds),
# only rewrites the header when www/ changed
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(python PYTHON)
    execute_process(COMMAND ${python} "${REPO_ROOT}/tools/gen_frontend.py" WORKING_DIRECTORY "${REPO_ROOT}")
    # re-run cmake (and so the generator) when a www/ file changes, a new file is seen by the next re-run
    file(GLOB_RECURSE FRONTEND_WWW_FILES "${REPO_ROOT}/src/DALHAL/API/WebSocket/FrontendFiles/www/*")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FRONTEND_WWW_FILES})
endif()
