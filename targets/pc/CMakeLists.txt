# The second build of pc_sim, next to the PlatformIO envs pc_sim / pc_sim_debug (platformio.ini here): its own
# exe (build/test.exe) in its own build folder, so a test build never stops or overwrites the program.exe of a
# running simulator and never runs into a PlatformIO build of the IDE at the same time. Also builds pc_sim without
# PlatformIO (Linux, CI). Same sources; ArduinoJson from .pio/libdeps/pc_sim (pio run -e pc_sim once).
#   cmake -S targets/pc -B targets/pc/build -G "MinGW Makefiles"   (once)
#   cmake --build targets/pc/build -j 8                             (exe: targets/pc/build/test.exe, FS: targets/pc/fs)
cmake_minimum_required(VERSION 3.20)
project(DalhalPC LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_BUILD_PARALLEL_LEVEL 8)

# ---------------------------------------
# Platform specific flags
# ---------------------------------------

if (WIN32)
    add_compile_definitions(_WIN32 _WIN32_WINNT=0x0A00)
    add_compile_options(-Wall -g -O0)
	#add_compile_options(-fsanitize=address,undefined -g -O1)
    set(EXECUTABLE_NAME test)
else()
    add_compile_options(-Wall -g -O0 -fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
    set(EXECUTABLE_NAME test)
endif()

# ---------------------------------------
# Include directories
# ---------------------------------------

set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

# ports/common: platform independent Arduino core subset, shared by all non Arduino targets
set(PORTS_COMMON_DIRS
    ${REPO_ROOT}/ports/common/Arduino
    ${REPO_ROOT}/ports/common/WString
    ${REPO_ROOT}/ports/common/Print
    ${REPO_ROOT}/ports/common/IPAddress
    ${REPO_ROOT}/ports/common/PgmSpace
)

# ports/pc: implementations on top of the host OS (threads, sockets, files, iostream)
set(PORTS_PC_DIRS
    ${REPO_ROOT}/ports/pc/Arduino
    ${REPO_ROOT}/ports/pc/Stream
    ${REPO_ROOT}/ports/pc/Ticker
    ${REPO_ROOT}/ports/pc/LittleFS
    ${REPO_ROOT}/ports/pc/WiFi
    ${REPO_ROOT}/ports/pc/WiFiClient
    ${REPO_ROOT}/ports/pc/HTTPClient
    ${REPO_ROOT}/ports/pc/DALHAL_WebSocketAPI
)

# ports/pc/stubs: fake hardware drivers, replaced by real drivers on hardware targets
set(PORTS_PC_STUB_DIRS
    ${REPO_ROOT}/ports/pc/stubs/DHTesp
    ${REPO_ROOT}/ports/pc/stubs/OneWire
    ${REPO_ROOT}/ports/pc/stubs/DallasTemperature
    ${REPO_ROOT}/ports/pc/stubs/WS2812FX
    ${REPO_ROOT}/ports/pc/stubs/Adafruit_GFX
    ${REPO_ROOT}/ports/pc/stubs/Adafruit_SSD1306
    ${REPO_ROOT}/ports/pc/stubs/Wire
)

# ArduinoJson: the copy PlatformIO downloads for the env pc_sim of this folder (pio run -e pc_sim once), else the
# old one of the root project
find_path(ARDUINOJSON_DIR ArduinoJson.h
    PATHS ${CMAKE_CURRENT_SOURCE_DIR}/.pio/libdeps/pc_sim/ArduinoJson/src
          ${REPO_ROOT}/.pio/libdeps/pc_sim/ArduinoJson/src
          ${REPO_ROOT}/.pio/libdeps/esp32dev/ArduinoJson/src
    NO_DEFAULT_PATH)
if(NOT ARDUINOJSON_DIR)
    message(FATAL_ERROR "ArduinoJson not found: build the PlatformIO env pc_sim once (it downloads it to targets/pc/.pio/libdeps)")
endif()

set(INCLUDE_DIRS
    ${REPO_ROOT}/src   # <-- THIS IS THE IMPORTANT ONE
    ${PORTS_COMMON_DIRS}
    ${PORTS_PC_DIRS}
    ${PORTS_PC_STUB_DIRS}
    ${ARDUINOJSON_DIR}
    ${REPO_ROOT}/lib/PubSubClient/src
)

# ---------------------------------------
# Source discovery
# ---------------------------------------

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/main_pc.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/commandLoop.cpp
    ${REPO_ROOT}/src/*.cpp
    ${REPO_ROOT}/src/*.c
    ${REPO_ROOT}/ports/common/*.cpp
    ${REPO_ROOT}/ports/pc/*.cpp
    ${REPO_ROOT}/lib/PubSubClient/src/PubSubClient.cpp
    ${REPO_ROOT}/lib/PubSubClient/src/PubSubClient_ErrorStrings.cpp
)

# Remove CMake-generated files
list(FILTER SOURCES EXCLUDE REGEX "CMakeFiles|cmake_")

# ---------------------------------------
# Exclude specific files
# ---------------------------------------

list(FILTER SOURCES EXCLUDE REGEX ".*DALHAL_REST\\.cpp$")
list(FILTER SOURCES EXCLUDE REGEX ".*/DALHAL\\.cpp$")

# ---------------------------------------
# Create executable
# ---------------------------------------

add_executable(${EXECUTABLE_NAME} ${SOURCES})

# ---------------------------------------
# Generate embedded frontend files
# ---------------------------------------

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(GEN_FRONTEND ${REPO_ROOT}/tools/gen_frontend.py)
# run once at configure time so the header exists for the first build
execute_process(COMMAND ${Python3_EXECUTABLE} ${GEN_FRONTEND})
# and before every build, the script only rewrites the header when the APIFrontendFiles/ content changed
add_custom_target(frontend_files COMMAND ${Python3_EXECUTABLE} ${GEN_FRONTEND})
add_dependencies(${EXECUTABLE_NAME} frontend_files)


target_include_directories(${EXECUTABLE_NAME} PRIVATE ${INCLUDE_DIRS})

# GUI files: start argument --www=live (default: APIFrontendFiles/ from disk, edit + F5), --www=embedded (as on the
# device) or --www=<dir>. The absolute path here lets test.exe find the GUI from any working directory.
target_compile_definitions(${EXECUTABLE_NAME} PRIVATE DALHAL_PC_WWW_DIR="${REPO_ROOT}/APIFrontendFiles")
# the simulated LittleFS (hal/cfg.json, scripts/, api/): start argument --fs=<dir>, default this folder, so the exe
# (in build/, not in the FS) can be started from anywhere
target_compile_definitions(${EXECUTABLE_NAME} PRIVATE DALHAL_PC_FS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fs")

# ---------------------------------------
# Windows specific libs
# ---------------------------------------

set_target_properties(${EXECUTABLE_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

if (WIN32)
    target_link_libraries(${EXECUTABLE_NAME} PRIVATE winhttp iphlpapi ws2_32)
	target_link_libraries(test PRIVATE bcrypt ws2_32)
endif()