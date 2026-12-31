# DALHAL on the Raspberry Pi Pico (RP2040), plain pico-sdk, no Arduino core (as targets/esp-idf: the Arduino subset
# comes from ports/common + ports/pico-sdk). Wired Ethernet with a W5500 (MACRAW + lwIP), the serial API over USB.
#   cmake -S targets/pico -B targets/pico/build -G Ninja      (once; the pico-sdk of the Pico VS Code extension)
#   cmake --build targets/pico/build                          (firmware: targets/pico/build/dalhal_pico.uf2)
# Flash (2 MB): see ports/pico-sdk/PicoFlashLayout.h, LittleFS at the top so it survives a firmware update.
cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# the pico-sdk and the toolchain of the Raspberry Pi Pico VS Code extension (~/.pico-sdk)
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0-a4)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()

set(PICO_BOARD pico CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(dalhal_pico C CXX ASM)

pico_sdk_init()

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
# the same library copies as the ESP-IDF and PC builds (installed by building the root esp32dev env once)
set(LIBDEPS "${REPO_ROOT}/.pio/libdeps/esp32dev")
if(NOT EXISTS "${LIBDEPS}/ArduinoJson/src/ArduinoJson.h")
    message(FATAL_ERROR "ArduinoJson not found in ${LIBDEPS}: build the PlatformIO env esp32dev once")
endif()

# As in the Arduino build: everything under src/ is built (.cpp and .c), plus the Arduino core subset in ports/.
# A new file in src/ needs a new cmake run (cmake -S ... -B ..., no CONFIGURE_DEPENDS).
set(DALHAL_SRCS)
foreach(dir src ports/common ports/pico-sdk)
    file(GLOB_RECURSE dir_srcs "${REPO_ROOT}/${dir}/*.cpp" "${REPO_ROOT}/${dir}/*.c")
    list(APPEND DALHAL_SRCS ${dir_srcs})
endforeach()
# the files in src/ that are NOT built here: the ESP entry point and its OTA, PC tests. The web stack of src/System
# (HttpServer, FS_Http, System) is built: the Pico has the same ESPAsyncWebServer API as Teensy (the polled port).
set(DALHAL_EXCLUDE_REGEX
    "/src/main\\.cpp$"
    "/src/System/OTA\\.cpp$"
    "/src/DALHAL/Devices/API/"     # REST_VAR / REST_CMD: obsolete, not registered (as on ESP-IDF)

    "_Parser_Tests\\.cpp$"
    # their Arduino libraries are not ported yet (DALHAL_HAS_WS2812FX / DALHAL_HAS_ADAFRUIT_SSD1306, Platform.h)
    "/src/DALHAL/Devices/Lights/WS2812/"
    "/src/DALHAL/Devices/Display/SSD1306/"
)

foreach(re ${DALHAL_EXCLUDE_REGEX})
    list(FILTER DALHAL_SRCS EXCLUDE REGEX "${re}")
endforeach()
list(APPEND DALHAL_SRCS
    "${CMAKE_CURRENT_LIST_DIR}/main_pico.cpp"
    # generic parts of the Teensy port: the polled Ticker, the polled web server (on PicoTcp here), HTTPClient
    # (on Network::TcpClient)
    "${REPO_ROOT}/ports/teensy/Ticker/Ticker.cpp"
    "${REPO_ROOT}/ports/teensy/ESPAsyncWebServer/ESPAsyncWebServer.cpp"
    "${REPO_ROOT}/ports/teensy/HTTPClient/HTTPClient.cpp"
    "${REPO_ROOT}/lib/PubSubClient/src/PubSubClient.cpp"
    "${REPO_ROOT}/lib/PubSubClient/src/PubSubClient_ErrorStrings.cpp"
)

add_executable(dalhal_pico ${DALHAL_SRCS})

# ports/common + ports/pico-sdk: each folder is a header root (as on ESP-IDF)
file(GLOB PORT_DIRS LIST_DIRECTORIES true "${REPO_ROOT}/ports/common/*" "${REPO_ROOT}/ports/pico-sdk/*")
target_include_directories(dalhal_pico PRIVATE
    "${REPO_ROOT}/src"
    ${PORT_DIRS}
    "${REPO_ROOT}/ports/esp-idf/Stream"      # the Stream of the ESP-IDF port, plain C++
    "${REPO_ROOT}/ports/esp-idf/WiFiClient"  # Client.h (Arduino's Client interface, plain C++)
    "${REPO_ROOT}/ports/teensy/Ticker"
    "${REPO_ROOT}/ports/teensy/ESPAsyncWebServer"
    "${REPO_ROOT}/ports/teensy/HTTPClient"
    "${LIBDEPS}/ArduinoJson/src"
    "${REPO_ROOT}/lib/PubSubClient/src"
)

# DALHAL_PICO_SDK: the backend (System/Platform/Platform.h); the chip comes from the SDK (PICO_RP2040 / PICO_RP2350)
target_compile_definitions(dalhal_pico PRIVATE
    DALHAL_PICO_SDK=1
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    LFS_NO_DEBUG LFS_NO_WARN LFS_NO_ERROR    # littlefs: no printf on the serial port (it carries the API)
    PICO_STDIO_ENABLE_CRLF_SUPPORT=0       # the serial API writes its own line endings (and binary frames)
    PICO_STDIO_USB_ENABLE_RESET_VIA_VENDOR_INTERFACE=1   # picotool can reboot it to BOOTSEL over USB
    # the W5500 when /sys/cfg.json has none (and in failsafe mode): the wiring of the WIZnet W5500-EVB-Pico,
    # spi0 GP16 MISO, GP17 CS, GP18 SCK, GP19 MOSI, GP20 RST, GP21 INT
    DALHAL_NET_LINK_W5500
    DALHAL_ETH_W5500_SPI_BUS=0 DALHAL_ETH_W5500_SCK=18 DALHAL_ETH_W5500_MISO=16 DALHAL_ETH_W5500_MOSI=19
    DALHAL_ETH_W5500_CS=17 DALHAL_ETH_W5500_RST=20 DALHAL_ETH_W5500_IRQ=21
)
target_compile_options(dalhal_pico PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-psabi>
    -Wno-unused-variable -Wno-unused-function
)

target_link_libraries(dalhal_pico
    pico_stdlib
    pico_lwip           # lwIP core (NO_SYS, ports/pico-sdk/PicoNet/lwipopts.h), polled by PicoNet
    pico_lwip_arch
    pico_lwip_mdns
    pico_lwip_sntp

    pico_rand
    pico_unique_id
    pico_multicore
    pico_flash
    hardware_flash
    hardware_adc
    hardware_pwm
    hardware_watchdog
    hardware_spi
    hardware_uart
    hardware_i2c
)

# the serial console / API on USB (CDC), not on the UART
pico_enable_stdio_usb(dalhal_pico 1)
pico_enable_stdio_uart(dalhal_pico 0)

pico_set_program_name(dalhal_pico "DALHAL")
pico_add_extra_outputs(dalhal_pico)   # .uf2 .bin .hex .dis
target_link_options(dalhal_pico PRIVATE "-Wl,-Map=${CMAKE_BINARY_DIR}/dalhal_pico.map")

# FrontendFiles/Generated from APIFrontendFiles/ and src/BUILD_INFO_Generated.h, the same generators as the other
# builds (they only rewrite their header when something changed)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND ${Python3_EXECUTABLE} "${REPO_ROOT}/tools/gen_frontend.py" WORKING_DIRECTORY "${REPO_ROOT}")
add_custom_target(dalhal_frontend_files COMMAND ${Python3_EXECUTABLE} "${REPO_ROOT}/tools/gen_frontend.py" WORKING_DIRECTORY "${REPO_ROOT}")
add_dependencies(dalhal_pico dalhal_frontend_files)
