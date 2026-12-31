# DALHAL on plain ESP-IDF

DALHAL without the Arduino core: the Arduino subset that DALHAL uses comes from
`ports/common` (platform independent) and `ports/esp-idf` (time, GPIO, Serial, LittleFS, Ticker on ESP-IDF APIs).

## Build

PlatformIO is only used to get ESP-IDF and the toolchain, the build is the normal ESP-IDF CMake build.

```
pio run -d targets/esp-idf              # build (esp32dev)
pio run -d targets/esp-idf -t upload    # flash
pio device monitor -b 115200
pio run -d targets/esp-idf -e waveshare_esp32c6_zero_4mb  # ESP32-C6-Zero, chip marking FH4... (4 MB)
pio run -d targets/esp-idf -e waveshare_esp32c6_zero_8mb  # ESP32-C6-Zero, chip marking FH8... (8 MB)
pio run -d targets/esp-idf -e seeed_xiao_esp32c3       # ESP32-C3
pio run -d targets/esp-idf -e waveshare_esp32c3_zero   # ESP32-C3 (upload over OTA, 192.168.50.26)
pio run -d targets/esp-idf -e esp32c3_wroom_02u        # ESP32-C3-WROOM-02U module, 4 MB (own board)

```

The builds use `-Os` (`sdkconfig.defaults`). `sdkconfig.<env>` is generated from `sdkconfig.defaults` the first time
and then keeps its values: delete it after changing `sdkconfig.defaults`.

The Waveshare ESP32-C6-Zero is sold under one name with two chips: ESP32-C6FH4 (4 MB flash) or ESP32-C6FH8 (8 MB).
Read the second line of the chip marking (`FH4...` or `FH8...`; system/info `flash_size` shows it too). The 4 MB env
also runs on an FH8 (4 MB unused). An app built for more flash than the chip has is refused at its first block by
the recovery updater and by espota, so a wrong env can not be uploaded.

With a standalone ESP-IDF (>= 5.1) the same folder builds with `idf.py build` from `targets/esp-idf`.

ArduinoJson is taken from `.pio/libdeps/esp32dev/ArduinoJson` (same as the PC build), so build the
`esp32dev` env of the root project once first. esp_littlefs comes from the ESP-IDF component manager
(`components/dalhal/idf_component.yml`).

## Core dump after a crash

The panic handler writes a core dump to the `coredump` partition; on the next boot (failsafe) it is copied to
`/last_core.dump` in LittleFS (download it in the Files tab) and erased in flash. Decode it with the ELF of the
firmware that crashed (keep `firmware.elf` of what is on the device):

```
pip install esp-coredump
esp-coredump --chip esp32 info_corefile --core last_core.dump --core-format raw \
    --gdb %USERPROFILE%/.platformio/packages/tool-xtensa-esp-elf-gdb/bin/xtensa-esp32-elf-gdb.exe \
    --rom-elf %USERPROFILE%/.platformio/packages/tool-esp-rom-elfs/esp32_rev0_rom.elf \
    .pio/build/esp32dev/firmware.elf
```

It shows the panic reason, the crashed task with its stack (function, file, line) and all tasks.
`system/EnterRecoveryMode` (WebSocket) is a deliberate crash (`abort()`), useful to check the chain.

## Layout

| Path | What |
|---|---|
| `main/app_main.cpp` | the entry point only: `App::Setup()`, then `App::Loop()` forever; the firmware itself (start order, network services, failsafe) is `src/App/` and the same for the Arduino target |
| `components/dalhal/` | DALHAL core as an ESP-IDF component, the source list is in its `CMakeLists.txt` |
| `sdkconfig.defaults` | 1000 Hz tick, 8 KB main task, 4 MB flash, `partitions_32mbit.csv` |

The filesystem is mounted at `/littlefs` on the partition `spiffs`, the same as arduino-esp32,
so the partition table and the LittleFS image of the Arduino builds work unchanged.

## Status

| Part | State |
|---|---|
| Core, JSON config, script engine | builds and links |
| Command API over the serial console (`SerialAPI`, `CommandExecutor`) | builds and links |
| `DALHAL::begin()` / `DALHAL::loop()`, HeartbeatLed, Scheduler | builds and links, shared with the Arduino target |
| WiFi (`ports/esp-idf/WiFi`, `WiFiConnectionManager`, `WiFiLink`, config portal AP, `wifi/...` commands) | builds and links, credentials shared with the Arduino firmware (same NVS) |
| TCP client (`ports/esp-idf/WiFiClient`, lwIP sockets) | builds and links, used by `Network::TcpClient` |
| One web server on `esp_http_server` (`ports/esp-idf/HttpServer`, port 80): WebSocket `/ws`, frontend with gzip, LittleFS files, `/reset` | works on esp32dev |
| Filesystems over HTTP (`ports/esp-idf/FS_Http`): one route `/fs?op=mounts\|list\|get\|put\|delete\|mkdir\|rename` with `fs=` and `path=` (`from=`/`to=`), op from the method when missing; all but put work from a browser address bar | works on esp32dev |
| LittleFS raw backup and format, in **System Info → LittleFS** (`⬇ raw backup`, `⚠ format`). `/fs?op=raw` downloads the whole partition as it is on flash, also when it does not mount, as `littlefs_<MAC suffix>.bin`. Unpack it with `mklittlefs -u`, write it back with the recovery (filesystem image) or esptool. `POST /fs?op=format&confirm=<last 6 hex digits of the MAC>` formats, and the button downloads the raw backup first. LittleFS is never formatted automatically, and the Files tab points to System Info when it is not mounted | not tested on hardware yet |
| SD card (`src/DALHAL/Drivers/SD`): found at boot, FAT on `/sd` over SDMMC (ESP32) or SPI (`DALHAL_SD_SPI_CS`), `fs=sd` in the Files tab, its pins locked in the GPIO manager; board flags with `board_build.cmake_extra_args = -DDALHAL_DEFINES=...` | builds on all envs, the no-card path works on esp32dev; not tested with a card yet |
| OTA (`ports/esp-idf/ArduinoOTA`, espota protocol, firmware and filesystem, MD5 checked) | firmware OTA works on esp32dev |
| Failsafe after a crash (network failsafe, OTA, the same server on port 80 with `/ws` in failsafe mode and `/fs`, 10 min timeout), `system/EnterRecoveryMode` | works on esp32dev |
| NTP (esp_sntp) | builds and links |
| HomeAssistant (MQTT via the own PubSubClient fork on `Network::TcpClient`) | builds and links |
| Devices: script variables, DIN/DOUT/DPOUT, ADC, button, container, actuators, latching relay, PWM servo, TX433 | builds and links |
| `analogRead` | returns 0, ADC oneshot driver todo |
| mDNS, W5500 Ethernet, Scheduler functions from main.cpp | not built yet |
| ThingSpeak, REST | not built yet (need an HTTP client port) |
| I2C, OneWire, DHT, WS2812, REGO600 | not built yet (step 5, `DALHAL_REGISTRY_ARDUINO_ONLY_DEVICES` in the device registry) |
| Running on hardware | esp32dev: boot, WiFi, LittleFS, NTP, WebSocket API, OTA and failsafe verified; HomeAssistant and devices not yet |

## First test on hardware

```
pio run -e esp32dev -t uploadfs          # from the repo root: the same LittleFS image as the Arduino build
pio run -d targets/esp-idf -t upload     # the ESP-IDF firmware
pio device monitor -b 115200
```

Then type a command and press Enter, e.g. `system/info`, `system/heap` or `help`.
With WiFi up: the web UI on `http://<ip>/`, OTA with `pio run -d targets/esp-idf -t upload --upload-port <ip>`.
The serial API executes a command when the line ends (`\n`), the PlatformIO monitor sends CR LF on Enter.
