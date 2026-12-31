# Porting changelog: breaking free from the Arduino framework

[Svenska](PORTING_CHANGELOG.sv.md)

DALHAL is being moved off its hard dependency on the Arduino framework and on PlatformIO forks (pioarduino).
The goal is that DALHAL runs on a thin Arduino-like port layer, the same way the PC simulation already does,
on top of the vendor SDKs (ESP-IDF, later Teensy 4.x, RP2040/RP2350, STM32).
The Arduino builds (ESP32, ESP8266) keep working the whole time.

**Where it stands:** work in progress. All real device builds in `platformio.ini` still use `framework = arduino`.
The only build without the Arduino framework is `targets/esp-idf`. It has WiFi, the web UI, OTA, failsafe and HomeAssistant,
but no external drivers, ThingSpeak/REST, mDNS or file listing yet, and on hardware so far boot, WiFi, LittleFS, NTP, WebSocket API, OTA and failsafe are verified (see its [README](../targets/esp-idf/README.md)). The DALHAL core still uses the Arduino
*API* (`millis`, `digitalWrite`, `Serial`, `F()` ...) on purpose: on non Arduino backends it comes from the thin ports in `ports/`.
ESP8266 will most likely stay on the Arduino core, the backend model supports both.

The layers and rules are described in [PLATFORM_CONTRACT.md](PLATFORM_CONTRACT.md).
This file lists what has been done, one chapter per day, newest first.

## Plan

| Step | What | Status |
|---|---|---|
| 1 | PC simulation builds again | done |
| 2 | Ports in `ports/common` + `ports/pc` | done |
| 3 | ESP-IDF target without Arduino (`targets/esp-idf`) | runs on esp32dev |
| 4 | Network, web server/WebSocket, OTA, failsafe, HomeAssistant on ESP-IDF | WiFi, WebSocket, OTA, failsafe verified on esp32dev, HomeAssistant not yet; mDNS, SD card, W5500, HTTP client left |
| 5 | Drivers one at a time (I2C, OneWire, DHT, WS2812, REGO600 ...) | I2C, UART, 1-Wire, DHT, WS2812, SSD1306 done, the full user cfg runs on ESP-IDF |

## Builds

| Build | Command |
|---|---|
| ESP32 (Arduino) | `pio run -e esp32dev` |
| ESP8266 (Arduino) | `pio run -e esp12e` |
| PC simulation | `pio run -e pc_sim`, for gdb `pio run -e pc_sim_debug`, or CMake in `pc_simulation/` |
| ESP32 on plain ESP-IDF | `pio run -d targets/esp-idf` |
| ESP32-C6 on plain ESP-IDF | `pio run -d targets/esp-idf -e waveshare_esp32c6_zero_4mb` (or `_8mb`) |
| ESP32-C3 on plain ESP-IDF | `pio run -d targets/esp-idf -e seeed_xiao_esp32c3` / `-e waveshare_esp32c3_zero` |
| Raspberry Pi Pico (RP2040) on plain pico-sdk | CMake + Ninja in `targets/pico`, see `targets/pico/README.md` |

---

## 2026-12-31

### Added

- New board: the ESP32-C3-WROOM-02U module (4 MB flash, U.FL antenna; the WROOM-02 with the PCB antenna is the
  same) on an own board, board define `esp32c3_wroom_02u`.
  - Envs `esp32c3_wroom_02u` in `targets/esp-idf` and `targets/recovery`, and `idf_` / `recovery_` / `full_` in the
    root.
  - GPIO list with all pads of the module: GPIO 0-10, the UART0 pins 20/21, and USB 18/19 kept for the USB
    Serial/JTAG.
  - The module has no LED, so the heartbeat is off until the `Heartbeat` item of `/sys/cfg.json` sets a pin.
  - Pinout in the GUI with the pad order of the module and the strapping pins noted.
  - Not built yet.
- FX example `fireworks` (`APIFrontendFiles/ext/fx/examples/fireworks.fxs`, in `APIextensions/fx.zip`). A
  rocket goes up a random strand from the ground and bursts near the pole top. The sparks then rain down over all
  strands, each strand with its own shade of the burst colour, and glitter as they fall.
  - The rocket trail has its own fast fade (`trail`), separate from the fade of the rain (`fade`). The head always
    shows at full brightness.
  - The burst height is a param: `height` in % of the strand from the ground (default 95), and `spread` for how
    much lower a rocket may burst at random (default 15).
  - The params set the pause between rockets, the climb, the spark density, the burst length, the fall speed, the
    fade, the trail fade and the colour spread.
  - 30 steps per LED, about 17 ms on 1600 LEDs, so the file sets `fps 25`.
  - fxtest: the JS VM and the C VM are bit exact over 400 frames. Not run on the tree yet.
- PlatformIO env `pico` in the root `platformio.ini`, a proxy for the CMake target `targets/pico`
  (`tools/pio_cmake_pico.py`).
  - Build runs CMake configure and then ninja. Upload runs `picotool load -f -x` over USB and needs no port.
    Size, Clean and Full Clean also work.
  - IntelliSense: PlatformIO's `idedata` is made from `build/compile_commands.json`, so the Pico code is live when
    env `pico` is chosen.
  - The tools come from the Raspberry Pi Pico VS Code extension (`~/.pico-sdk`). Other versions can be set with
    `custom_pico_cmake`, `custom_pico_ninja` and `custom_pico_picotool`.

### Changed

- Pico flash layout: LittleFS is now 256 KB instead of 768 KB, at offset 0x1C0000 at the top of the 2 MB. The app
  gets 1.5 MB once the recovery updater (256 KB) is in front of it, and 1.75 MB until then. Config files and
  scripts are small, so the room is given to the app instead (core1 tasks later). No Pico had been flashed yet, so
  no filesystem was moved.

---

## 2026-12-30

### Added

- New target: the Raspberry Pi Pico 1 (RP2040) on plain pico-sdk 2.2.0 with CMake, in `targets/pico`
  (`README.md` there). Steps 1 and 2 of the Pico port are done. Everything builds and links without warnings
  (app ~770 KB of 1 MB, static RAM ~70 KB of 264 KB). Nothing is tested on hardware yet.
  - New backend `DALHAL_BACKEND_PICOSDK` (`DALHAL_PICO_SDK=1`, platform `DALHAL_PLATFORM_RP2040`). New
    capabilities in `Platform.h`: `DALHAL_HAS_ASYNC_WEBSERVER` (Arduino or pico-sdk), `DALHAL_HAS_WS2812FX` and
    `DALHAL_HAS_ADAFRUIT_SSD1306` (not pico-sdk). The web server, `FS_Http`, `App_Arduino.cpp` and the WebSocket
    API now use `DALHAL_HAS_ASYNC_WEBSERVER` instead of `DALHAL_BACKEND_ARDUINO`.
  - `ports/pico-sdk/Arduino`: time, GPIO, ADC (26-29), `random`, and `Serial` on raw USB stdio (no CRLF
    changes, so the framed serial API / Web Serial works). `delay()`/`yield()` poll the network and feed the
    watchdog.
  - `ports/pico-sdk/LittleFS`: littlefs v2.11 (vendored in `ports/pico-sdk/littlefs`, the same version and disk
    format as ESP-IDF), straight on the flash. 768 KB at the top of the 2 MB, so a firmware update keeps the
    files. `fs/format` and the raw image backup work (`PicoFS::RawSize/RawRead`, XIP).
  - `ports/pico-sdk/PicoNet`: the W5500 in MACRAW mode (socket 0, all 32 KB of buffer) under lwIP 2.2.1
    (NO_SYS, raw API, polled). It provides DHCP with a static fallback, DNS, mDNS, SNTP, and `PicoTcpClient`/`PicoTcpServer`
    (= `TcpClient`, used by MQTT, the HTTP client and the web server).
  - `ports/teensy/ESPAsyncWebServer` no longer depends on QNEthernet: the network types are `WebNetClient`/
    `WebNetServer`/`WebNetFS` per platform, so Teensy and Pico share it.
  - Drivers in `src/DALHAL/Drivers/*/..._PicoSDK.cpp`: UART (uart0/1, RX ring buffer from the interrupt, RX
    invert), I2C (i2c0/1, `Wire()` is nullptr), 1-Wire and DHT (the ESP-IDF timing), SPI bus (spi0/1), W5500
    link. PWM in `Platform/Pwm.cpp`. The pins are checked against the fixed RP2040 pin functions.
  - The GPIO manager has the RP2040 pin table: 0-22 and 26-28 I/O, 24 VBUS sense, 25 LED, 29 VSYS/3 ADC.
  - `system/info` on Pico: `mac` (made from the flash unique id, used to confirm a format), app area,
    `cpu_mhz`, `littlefs`. The heartbeat LED is on GPIO 25.
  - Watchdog: the hardware maximum (~8.3 s). A HardFault or an abort is marked in watchdog scratch 0, so the
    reset reason shows it as a crash.
- `String` (`ports/common/WString`): `startsWith`, `endsWith`, `charAt`.

### Not yet on Pico

- OTA and the recovery updater (`POST /update` answers 501), the core1 task API with the FX engine, WS2812,
  SSD1306, the REST client devices, and the ESP-IDF-only devices (UART bridge, REGO600 panel, SPI master,
  FX_RP2040).

---

## 2026-12-29


### Added

- Teensy 4.1 with a `W5500` item: the cable decides at boot (`ports/teensy/QNEthernetDriver/DalhalQnDriver.cpp`).
  When both chips answer, both PHYs are read every 50 ms (W5500 PHYCFGR, built-in BMSR over MDIO), the first with
  a link wins, the W5500 when both or neither have one within 4 s (`DALHAL_QN_LINK_WAIT_MS`). The built-in PHY is
  powered down again when the W5500 is chosen. Same in DALHAL, failsafe mode and the recovery updater (1.3); the
  log says why (`Ethernet: started (built-in: the W5500 has no link, the built-in has)`). Before, the built-in
  Ethernet was used only when the W5500 did not answer at all.
  - Tested on HW: cable on the W5500 -> W5500; cable on the built-in -> built-in in DALHAL and the updater (an
    update over the built-in Ethernet: 1.6 s, no segment dropped). No cable at all: not tested.
  - Only at boot, on purpose: the cable out/in on the same port works any time (back in 3-5 s: autonegotiation,
    DHCP again), a cable moved to the other port is used from the next restart. No automatic restart (DALHAL
    controls things) and no switch while running (QNEthernet is not made for it); maybe with the own W5500 driver.
  - A pulled SCK (the user's test): the network goes down, the firmware keeps running (the bounded waits).
- File operations over the WebSocket: `fs/mounts|list|get|put|delete|mkdir|rename` (`src/DALHAL/API/DALHAL_FsCommands.cpp`,
  [API.md](API.md#fs-files)), the same parameters, texts and status codes as HTTP `/fs`. `get` answers a binary
  block (new `dataType` `binary`) of at most 8192 bytes; `put` takes binary client messages `[1][data]`, each acked,
  written via `.tmp`. Binary messages from the client go through the command queue (`PendingRequest.binary`) on
  all three WebSocket backends (Arduino, ESP-IDF, PC). First step to the serial link: the GUI and the extensions
  then need only the one command channel.
  - The GUI uses it for all files (`devFetch` in `main.js`: Files, Config, Scripts, Extensions, Transfer, the
    extension loader); `?fshttp` in the URL makes it use HTTP again. Raw flash read and format stay on HTTP (ESP-IDF).
  - Extensions: `ctx.fs` (API 3: read, readBytes, write, list, mkdir, remove, rename); `fx` and `script` use it.
  - HTTP `/fs` stays for tools (`tools/dalhal_flash.py`) and can be turned off: build flag `DALHAL_FS_HTTP=0`, or
    `"fs_http": false` in the `Network` item of `/sys/cfg.json` (403). Not in the failsafe mode, which does not
    read `/sys/cfg.json`.
  - Tested: pc_sim (16 command checks, 14 GUI checks in headless Chrome, all tabs, 0 HTTP `/fs` requests) and the
    Teensy 4.1 (300 KB: put 3.0 s, get 1.85 s; the same GUI checks). Not tested: the ESP32/ESP-IDF builds,
    `"fs_http": false`, `DALHAL_FS_HTTP=0`.
- The GUI files moved from `src/DALHAL/API/WebSocket/FrontendFiles/www/` to `APIFrontendFiles/` in the repo root
  (easy to find), the extension sources from `extensions/<name>/` to `APIFrontendFiles/ext/<name>/`. The zips to
  install are in `APIextensions/<name>.zip` (was `extensions/`; `tools/pack_fs_zips.py`, which also removes a zip
  whose source folder is gone, and `APIextensions/README.md` says where the sources are). The generated
  `DALHAL_FrontendFiles.h` stays in `src/` (it is C++ source). `tools/gen_frontend.py` skips `ext/`, so the
  extensions are never built in (the failsafe page stays clean), and the ESP-IDF cmake glob ignores it too.
  pc_sim (live) serves the whole folder, also `/ext/<name>/...` straight from disk; the bridge of the serial link
  can do the same. Checked: the generated header has the same content as before, pc_sim serves `/`, `/main.js`,
  `/ext/fx/main.js`; `fx.zip` and `script.zip` packed again (they still had the API 2 code).
- The PC target moved from `pc_simulation/` to `targets/pc/` (next to the other targets): `CMakeLists.txt`,
  `main_pc.cpp`, `commandLoop.*`; its LittleFS is `targets/pc/fs/` (`hal/`, `scripts/`, `tests/` = the input files of
  the `expr`/`act` test commands). The exe is built to `targets/pc/build/` and goes to the FS itself (new start
  argument `--fs=<dir>`, default `targets/pc/fs` via `DALHAL_PC_FS_DIR` from CMake and `tools/pio_native.py`), so it
  starts from anywhere and the Files tab of the sim no longer shows the build, the exe and old files. Old files
  (makefile, `test_mqtt.*.old`, copies of cfg.json, an old `src/` copy, a `.o`, the checked in `CMakeFiles/`) are
  out of the repo, also `html/` and `attic/` (kept outside the repo in `dalhalla-iot-attic/`). Checked: CMake
  build, started from the repo root, the fs test over the WebSocket (0 fails). `pio run -e pc_sim` not built.
- Framed serial mode (`src/DALHAL/API/DALHAL_SerialFramed.cpp`, [API.md](API.md#framed-serial-mode)), step 2 of the
  serial link: after the text line `system/serial/framed` the serial port carries the WebSocket protocol, one SLIP
  frame per message (`T` text, `B` binary, `P` ping, `X` exit; CRC-16/CCITT; an `END` in front of every frame, so
  printed debug text between frames breaks nothing). The messages go through the same command queue as the
  WebSocket ones (request ids, asynchronous answers, `fs/...` with uploads), the pushed messages
  (`WebSocketAPI::Broadcast`) go to the serial client too. Back to text lines with `X` or after 60 s without a frame.
  Also in the failsafe loop (which had no serial commands at all before). `fs/put` takes `&chunk=M` (smaller parts
  for a link with a small buffer). Teensy 4.x and the other Arduino core targets except the ESP8266; ESP-IDF needs
  a binary path first (its console changes line endings, without the UART driver it has a 128 byte FIFO only).
  - Tested on the Teensy 4.1 over USB: start, ping, `system/info` (with ids), `fs/put` + `fs/get` + `fs/delete`
    (20 KB with 2 KB parts; 300 KB with 4 KB parts: put 52 KB/s, get 115 KB/s, equal), exit, text lines again, the
    60 s timeout. Not tested: the failsafe mode. 4 KB receive buffer (RAM1, 176 KB stay free).
  - `DALHAL_SerialAPI.h` had no `#pragma once` (included twice for the first time now).
- The framed serial mode on ESP-IDF: `ConsoleSerial` (`ports/esp-idf/Arduino`) got a binary path on the port the
  command came in on (the UART console, or the USB-Serial/JTAG of the C3/C6): its driver with 8 KB buffers while the
  mode is on (`uart_vfs_dev_use_driver` / `usb_serial_jtag_vfs_use_driver`, so printf and `ESP_LOG` of all tasks go
  through it with whole writes), no line ending changes; every frame is written at once. Before, the console of
  ESP-IDF changed `\n` to `\r\n` on output and CR to LF on input, and without the driver only the 128 byte FIFO of
  the UART received. `system/serial/framed/<baud>` switches a UART to that speed while the mode is on (921600: about
  90 KB/s instead of 11). The ESP-IDF failsafe loop reads the serial port too now. Tested on the Teensy again
  (also with a baud: answered, ignored by USB). ESP-IDF not built (the user builds it).
- The serial bridge `tools/dalhal_serial_bridge.py` ([API.md](API.md#the-serial-bridge-toolsdalhal_serial_bridgepy)),
  step 3 of the serial link: the web GUI at `http://127.0.0.1:8080/` with a device on a serial port, Python +
  pyserial only (the Python of PlatformIO). HTTP for the GUI files (live from `APIFrontendFiles/`), a WebSocket
  `/ws` whose messages go 1:1 into frames, the answers routed to the tab that asked (several tabs). Starts the framed
  mode itself, pings, connects again after a restart or an unplug, adds `chunk=4096` to `fs/put`, shows the debug
  text of the firmware. Extensions: the local sources of `APIFrontendFiles/ext/` (listed in `/ext/index.json`, which
  `ext-loader.js` now adds to the folders of the device; a device answers 404), else the files of the device.
  - Tested on the Teensy 4.1 (COM21): commands from two WebSocket clients at once (2 x 20, no answer at the wrong
    client), 100 KB put 49 KB/s / get 105 KB/s, the GUI in headless Edge (the file checks, all extension tabs loaded
    from the repo), `system/reset` (the bridge and the page connected again by themselves), the `X` at the end
    (text lines again). Not tested: an ESP32 UART with `--baud`.
  - `--device-ext`: only the extensions installed on the device. The Extensions tab shows for every extension where
    it was found (`repo`, `device`, `device (off)`) and which copy is used (`DalhalExt.sources()` of
    `ext-loader.js`), also the repo-only ones (no device buttons). Tested on the Teensy with three test folders
    (in both, off on the device, device only) in both modes; removed afterwards.
  - A second bridge on the same HTTP port: Python sets SO_REUSEADDR, which on Windows let it listen next to the
    first one without an error. Turned off; the bridge stops before it opens the serial port.
  - The bridge and `tools/serial_framed_test.py` open the port with DTR and RTS off: pyserial turns them on, and on
    ESP32/ESP8266 boards with a USB-UART chip they drive EN/IO0, so every open (also the reconnect) restarted the
    board. The framed mode itself never restarts anything (leaving it only turns a flag off and, on ESP-IDF, gives
    the UART driver back). Teensy checked again; esp32dev (the user): no restart any more when the bridge
    disconnects.
- LittleFS format and raw backup as commands: `fs/format/confirm=<mac suffix>`, `fs/rawinfo`, `fs/raw/offset=&len=`
  (`DALHAL_FsCommands.cpp`, [API.md](API.md#fs-files)). Before, only HTTP `/fs?op=format|raw` of ESP-IDF, so not
  over the serial bridge, and the Arduino ESP32 and Teensy builds had neither. Format: ESP32 (both backends), Teensy
  4, ESP8266, mounted again after it, also when the filesystem did not mount; not in pc_sim. Raw: ESP32
  (`esp_partition_read`) and Teensy 4 (the memory mapped top of the program flash, as `LittleFS_Program`). System
  Info uses the commands (the buttons on every platform now, the backup first as before). Teensy:
  `LittleFS.format()` works also when the mount had failed. The bridge waits 30 s without a frame (was 15) before
  it takes the device as gone: a format can block the loop for seconds.
  - Tested on the Teensy 4.1 over the bridge: `fs/rawinfo`, the whole 2 MB image with `fs/raw` (16 s, 128 KB/s, the
    LittleFS superblock in it), past the end, `fs/format` with a wrong confirm (403) and `fs=sd` (400). The format
    itself: not tested yet (it erases the files of the device). Not built: ESP32, ESP8266.
- The long tasks of the GUI can be cancelled: `busyDialog` (moved from `files.js` to `modal.js`, shared) got an
  optional cancel button; the task checks it between its steps. Raw backup: cancel (nothing saved). Format: the
  backup still starts first, its button is "skip the backup, format now" (the MAC digits are the decision), the
  format itself can not be stopped. Zip download (Files, Extensions): cancel at once. Unzip (Files), extension
  install and an upload of several files: cancel asks first, the file being written is finished, the rest skipped,
  the result says what is left incomplete.
  - Tested in pc_sim (headless Edge): the cancel button with and without the question, `buildZip` stopping after
    the current file, without cancel as before. Not tested: the raw backup / format / unzip / install dialogs on a
    device (the Teensy was in use).
- Every target is its own PlatformIO project in `targets/` now, also the ones built from the root before:
  `targets/pc` (pc_sim, pc_sim_debug), `targets/teensy` (teensy41), `targets/esp8266` (esp01_1m, esp01_1m_minimal,
  esp07, esp12e), next to esp-idf, recovery and teensy-recovery (`src_dir = ../../src`, `lib_dir = ../../lib`). The
  root `platformio.ini` has only proxy envs (`tools/pio_subproject.py`, which now also passes on `buildfs` /
  `uploadfs`), so all envs are still in one list in the IDE and the binaries of every target are in
  `targets/<project>/.pio/build/<env>/`. `pio debug` can not go through a proxy env: pc_sim is debugged with the
  VS Code launch configuration `pc_sim: gdb` (gdb of MSYS2, builds pc_sim_debug first). The CMake build of pc_sim
  takes ArduinoJson from `targets/pc/.pio/libdeps/pc_sim` (before: an old env of the root project). Checked:
  pc_sim, pc_sim_debug, CMake, teensy41 (the same sizes as before, the QNEthernet patches in the new library copy),
  an upload to the Teensy over the network through the root env. ESP8266 not built.
- FX_RP2040: the colour byte order per strand (the LED type), cfg `"colorOrder"`: one name for all strands
  (`"RGB"`) or a list from strand 0 (`"GRB,RBG,RBG"`), GRB RGB RBG GBR BRG BGR. Two PT9823 showed the fire effect in
  blue: they do not take GRB. The order belongs to the wiring, not to the effect, so the RP2040 applies it where the
  bit planes are built (`fx_bitplanes16`, a table index per strand, no extra pass) and every effect stays in r, g, b.
  `SETTINGS` takes the orders after `skip` (6 + k bytes, k ≤ 16, the answer echoes them); DALHAL sends them only
  when one is not GRB, so older RP2040 firmware keeps working. The status has `colorOrder` (asked) and
  `applied.colorOrder`. `hal/write/string/<uid>#order/<colorOrder>` sets it at once (until a reload). The FX tab
  has "LED order" below the device: one select for all strands and one per strand, sent at once, "keep in cfg"
  stores it as `colorOrder`; it warns when the RP2040 confirms another order (firmware without orders). New
  examples: colortest (white → red → green → blue → white …, so a wrong order shows at once) and rgbtest (r, g, b as
  params). Tested: the RP2040 host test (mixed orders against a reference, pure red RBG/GRB), the RP2040 build,
  pc_sim (list, one name, invalid name, 17 names; the status and the echo of the simulated RP2040), the FX tab in
  headless Edge (one strand, all strands, keep in cfg), both examples in the JS VM, teensy41 built. Not tested on
  the LEDs yet.
- FX_RP2040: the bit timing, cfg `"timing": "ws2812" | "apa106"`. With the order right (RGB) the PT9823 still showed
  fire and spiral wrong and flickering: the RP2040 VM gives the same bits as the preview (`tools/fxtest`, all 7
  examples bit exact), but APA106 / PT9823 want a 1-bit high for 1.36 µs and got the 0.75 µs of WS2812. The RP2040
  now has two PIO programs (`ws28xx_16ch`, `ws28xx_16ch_apa106` at 10 MHz: 0.4 / 1.4 µs), both loaded at boot, and
  switches at the latch while the output is idle; one timing for all 16 strands (one state machine). `SETTINGS` flags
  bit 2 (older RP2040 firmware answers it as 0, the status then warns). `#timing/<name>` sets it at once; the FX tab
  has it next to the LED order ("LED type"), "keep in cfg" stores both. The tab reads the status 0.4 s after a
  change, so no warning shows before the RP2040 has answered. Tested: RP2040 built (28 of 32 PIO instructions),
  pc_sim (cfg apa106 in capitals, the echo, invalid name rejected by the cfg check), FX tab in headless Edge,
  teensy41 built. Not tested on the LEDs yet.
- FX_RP2040: the output of the RP2040 can be checked for glitches from the firmware. Rainbow with rotate 37 /
  speed 59 sometimes glitches on the real strands: the PIO running out of data mid-frame (the LEDs latch there) or
  the hardware (crosstalk / ground bounce in the 74AHCT245, 16 edges at once). The RP2040 counts frames where the
  state machine stalled before the DMA was done (`FDEBUG.TXSTALL`, cleared once the DMA has filled the FIFO) and
  sends `pioStalls` / `framesOut` at the end of `STATUS` (older DALHAL ignores them, DALHAL reads them when they
  are there); the status and the FX tab show them, `#statsreset` resets them. More margin too: the TX FIFO joined
  to 8 words (~22 µs) and the DMA first on the bus. Tested: RP2040 built, pc_sim (the simulated RP2040 sends them),
  teensy41 built. Not tested on the RP2040 yet.
- Web Serial: the whole API over a serial port straight from the browser, no bridge (step 4 of the serial plan).
  Open `APIFrontendFiles/index.html` from disk in Chrome/Edge (or `?serial` on localhost, e.g. pc_sim). New
  `serial-link.js`: framed mode handshake (`X`, `system/serial/framed[/baud]`, ping), SLIP + CRC-16 as the firmware,
  a `SerialSocket` with the WebSocket interface (so main.js and all tabs are unchanged: T frame = text message, B =
  binary), ping 3 s / gone after 30 s / reconnect every 2 s, `&chunk=4096` for `fs/put`, DTR/RTS off (RTS first,
  ESP boards do not restart). Status bar: `🔌 serial port…` (asked once, then the same port by its USB ids),
  the framed speed (230400 … 921600 for a UART) and `⏏ disconnect` (`X`, the port is free). Firmware text between
  frames goes to the log. Extensions: only the device's, read over `fs/get` as `blob:` URLs (a page from disk can not
  fetch); new `ctx.fetch(file)` for files of an extension (the FX tab examples use it). Tested: the JS frames against
  the bridge's Python (300 random frames incl. C0/DB bytes, bit exact both ways), the GUI from `file://` in headless
  Edge with a mock `navigator.serial` whose "device" speaks the framed protocol to pc_sim: connect, device list, a
  10000 byte file put/get bit exact, the three extensions loaded from the device, FX tab (CSS/scripts as blobs, an
  example via `ctx.fetch`), Extensions tab, firmware text in the log, 921600, disconnect (`X`) and choose again,
  0 bad frames; teensy41 built (36 embedded files). Not tested with a real port yet.
- The WiFi button (top right) is greyed out with an explanation on devices without WiFi (Teensy, or a build
  without `DALHAL_HAS_WIFI`): the GUI looks for the `wifi` command group in the help tree it gets on connect, a
  click shows the explanation instead of the WiFi dialog. Tested: pc_sim (no WiFi) in headless Edge.

### Fixed

- The upload guard (`tools/dalhal_target_check.py`, before an OTA upload) did not understand the request ids of
  the WebSocket: the id byte of the binary frames was taken as data, so the answer never parsed and every check
  ended with "did not answer system/info (timed out)", a warning only, so an upload to the wrong device was not
  stopped. The id byte is removed now (0.1 s, a wrong env is refused again).
- Teensy `system/info` has `mac` (the Ethernet MAC from the fuses): the recursive delete of the Files tab and the
  SD format confirm need its last 6 digits and could not work on Teensy before.
- Teensy web server port (`ports/teensy/ESPAsyncWebServer`): a WebSocket was closed after a while during a long
  transfer ("no data for 90 s" while data came). `poll()` read the time before `readWs()` set `lastRx`, so
  `now - lastRx` wrapped round to a huge number. The time is now read after it.

## 2026-12-28

### Added

- W5500 on Teensy 4.x: the QNEthernet W5500 driver is patched (`tools/pio_teensy.py`, as the TCP flow control patch):
  - INT as in the ESP-IDF driver: the pin is set while running (`irq` of the item, else polled), the ISR does no
    SPI and only says "received"; the chip is read only then, while frames are buffered, or every 100 ms. As
    shipped, the ISR did SPI (so every pin interrupt was masked during each SPI transaction), a send waited for
    that ISR inside a transaction (back to back frames would hang), SIMR was never set, and the "received" flag
    was never read: INT gave no gain, only the risk.
  - Every wait for the chip (send done, TX space, socket command) is bounded to 20 ms: a chip that stops
    answering drops the frame and logs `W5500: ERROR: no answer` once, instead of hanging the firmware.
  - Tested on HW (the user's W5500 on the 4.1), polled and with INT on pin 14: DHCP, ping (also 1400 bytes), HTTP
    (50 requests in a row, 6 at once), WebSocket. With INT the ping time stays at 0-3 ms, so the chip is read on
    the interrupt and not on the 100 ms fallback.
- The Teensy recovery updater (1.1) also runs over a W5500 (`targets/teensy-recovery/README.md`):
  - It has both Ethernet drivers of DALHAL and the W5500 driver patches (now in `tools/qn_patches.py`, shared by
    both builds; the updater does not take the TCP flow control patch).
  - It does not read `/sys/cfg.json`: DALHAL copies the Ethernet hardware (W5500 `cs`, `rst`, SPI pins) at every
    boot into the EEPROM emulation (`shared/tb_netcfg.h`, last 16 bytes, written only when it changed), as the NVS
    copy of the ESP32 updater. No record: automatic.
  - LED 13 stays off when it is the SCK of the W5500. `/info` shows `eth` (`built-in` or `W5500`).
  - The upload answer also shows TCP/IP checksum errors and link errors.
  - The updater polls the W5500 also when DALHAL uses INT: with INT it lost the first TCP window of an upload
    (the sender gave up after 7 KB). Investigated on HW (lwIP state, segment log, SPI at 12 MHz): our ACKs did not
    reach the sender and a queued segment was overwritten; the cause is not found. DALHAL's own receive with INT
    works (the 180 KB updater upload, HTTP).
  - Tested on HW (the user's W5500 on the 4.1, the cable on the W5500): update over the network through the
    updater, 2.4-3.2 s, 2-10 of ~1590 segments retransmitted; the new DALHAL confirms itself.
- Hardware watchdog on Teensy 4.x (WDOG1, `targets/teensy-recovery/shared/tb_wdog.h`): `Platform::WatchdogStart`/
  `WatchdogFeed` (no-op on ESP32/ESP8266/PC). DALHAL starts it first in `setup()` with 16 s (`DALHAL_WATCHDOG_S`,
  0 = off) and feeds it every loop, in the network start wait, while the SD card is formatted (every progress
  output) and in the flash erase of the image writer. Once started it can not be stopped until the next reset.
  A hang resets the chip; DALHAL then starts in failsafe mode (a watchdog reset counts as a crash, as on ESP32).
  The recovery updater (1.2) starts the same watchdog and feeds it in its loop and the HTTP read loops.
  - Tested on HW: normal running (no false resets), an update over the network through updater 1.2, and a
    temporary hang in `loop()` (removed): reset after the timeout, then failsafe mode.
  - Failsafe mode feeds the watchdog in its own loop (the first test showed a reset every 16 s there).
- Failsafe mode on Teensy uses the W5500: it does not read `/sys/cfg.json`, so it takes the Ethernet hardware from
  the copy DALHAL keeps for the recovery updater (`shared/tb_netcfg.h`), W5500 polled. Before, it started only the
  built-in Ethernet and a unit with the cable on a W5500 was not reachable. Tested on HW: hang -> watchdog reset ->
  failsafe with `Ethernet: started (W5500, polled)`, HTTP + ping, update through failsafe -> updater.
- The WebSocket command `system/EnterRecoveryMode` (the "absolute failsafe" command, handled in the receive callback
  before the command queue) works on Teensy: it was inside `#if defined(DALHAL_SYSTEM_H_)` and System.h was
  included only for ESP, so on Teensy the command went to the queue (`UnsupportedCommand`). It now calls
  `Platform::Abort` directly, as the ESP-IDF backend. pc_sim does not build this file (own WebSocket server).
- Teensy: `/reset` out of failsafe mode started failsafe mode again. The CrashReport (RAM) and `SRC_GPR5` survive a
  software restart, so every restart looked like a new crash. `Platform` now evaluates a fault reset once and
  consumes the CrashReport (printed to Serial, which clears it). Tested on HW: command -> failsafe (W5500) ->
  `/reset` -> normal mode.

## 2026-12-27

### Added

- mDNS services (DNS-SD): `_dalhal._tcp` port 80 with TXT `id` (device UID), `mcu`, `ver`, `env`, `ws` (WebSocket
  path), for a server or HA extension that searches the DALHAL devices, and `_http._tcp` now with TXT `path=/`. New
  field `services` (default true) in the `/sys/cfg.json` item Network: false = only `<hostname>.local`. ESP-IDF
  (mdns component), Arduino ESP32 (ESPmDNS), Teensy (QNEthernet, 2 of its 3 service slots). Tested on the Teensy
  4.1: both services answer with their TXT, with `"services": false` only the name answers.
- Teensy 4.1 recovery (`targets/teensy-recovery`, see its README), like the ESP32 recovery updater:
  - A permanent boot selector at 0x60000000 starts either the updater (0x60010000) or DALHAL (now linked at
    0x60090000).
  - A network update goes app → updater: DALHAL's `POST /update` answers 503 and restarts into the updater, the
    updater writes the new firmware, and the board restarts as a trial.
  - The new firmware confirms itself when its network is up. After 3 starts without a confirm, the updater takes
    over.
  - DALHAL can update the updater with `POST /update?target=recovery`.
  - The boot state is a block in OCRAM: the SNVS LPGPR registers do not keep their writes on the 4.1.
  - The `teensy41` env now writes `firmware_full.hex` (boot selector + updater + app) for USB uploads.
  - `tools/teensy_http_upload.py` does the whole network update.
  - This replaces the FlasherX-style OTA (RAM copy over the running firmware, no way back).
  - Upload speed: 760 KB HEX in about 1.3 s, with the image area erased ahead and a 4 segment TCP window. The
    Ethernet receive ring of QNEthernet has 5 frames; a larger window lost frames during flash writes, which took
    8-24 s.
  - Tested on HW:
    - USB install
    - app → updater → app with confirm
    - rollback (TRIAL past the limit → FAILED → updater)
    - `/boot`
    - the updater written by DALHAL
  - A board with the old layout needs one USB upload.
- System Info tab and `system/info`:
  - The Teensy now shows its app area, the layout and the recovery updater (version + build date, read from the
    updater's flash area), and gets the "start the updater" button.
  - A new panel "System time" shows local time, boot time and epoch, or "not set" before NTP.
  - New command `system/runtime` returns only uptime, heap and time. Auto refresh reads only that, is off by
    default, and reads everything again when the device restarted. ↻ refresh still reads everything.
  - The updater got a version text (`TB_UPDATER_DESC`). An older updater shows as "installed".
  - Tested on the Teensy 4.1 (both commands over the WebSocket). The tab itself is not tested in a browser.
- SD card on the Teensy 4:
  - The built-in slot of the 4.1 (SDIO 4-bit) is found at boot like the ESP32 SDMMC slot. A card on SPI can be set
    with the `/sys/cfg.json` items `SPI` (SPI/SPI1/SPI2, pins checked against the bus) and `SD_SPI`.
  - It is mounted as `/sd`: Files tab, `/fs?fs=sd`, and `StartTimes.log` at network up.
  - The LittleFS shim (`ports/teensy/LittleFS`) is now a general `DalhalFS` over any Teensyduino FS, so the card
    uses the same API.
  - New `Drivers::SPI_Bus` for Teensy.
  - The SD/SdFat libraries are linked to flash, not RAM1.
  - Tested on the 4.1 without a card: "no card in the built-in slot", boot time unchanged. The user tested it with a
    card (128 MB, mounted as "sdio 4-bit").
- SD card while running (ESP32 ESP-IDF, Teensy 4; Arduino ESP32 only mount/unmount):
  - New commands `system/sd/info`, `system/sd/mount`, `system/sd/unmount` and `system/sd/format/<id>`.
  - The id is the manufacturer and serial number of the card's CID. The web UI asks for it first, shows it in the
    confirmation and sends it with the format, so only the card that was seen is formatted.
  - Teensy also formats a card that answers but has no filesystem. ESP-IDF formats only a mounted card
    (`esp_vfs_fat_sdcard_format`).
  - System Info tab: a new "SD card" panel with the state and the mount/unmount/format buttons; `system/info` has
    an `sd` object.
  - The `SD_SDMMC` / `SD_SPI` items show the current state.
  - A no-name card can have an empty CID (the 128 MB test card: manufacturer 0, serial 0, id `00-00000000`). The
    confirmation still works, but cannot tell two such cards apart.
  - On HW: info, unmount and format work (the 128 MB card was formatted, a new filesystem was mounted at the next
    boot).
  - Fixes found on HW:
    - After `SdFs::end()` the card still counted as present: an unmounted card now has no id and cannot be
      formatted (as documented).
    - The mount right after the format did a second card init, which this old card (SD v1, 2006, no-name) did not
      take; the card then did not answer until a restart. `SD.format` already restarts the volume, so it is now
      used as it is. The Teensy SdFat source notes the same kind of trouble with v1 cards on the 4.1.
    - A failed mount logs the SdFat error code (which command failed).
    - The mount/format answer is always sent: an error result dropped the text and left only "ExecutionFailed".
  - Tested by the user after the fixes: format and the mount after it work from the System Info tab.
- W5500 Ethernet on Teensy 4.x (for a Teensy 4.0, or a 4.1 without the PHY chip):
  - Both QNEthernet drivers are in the firmware and one is chosen while running (`ports/teensy/QNEthernetDriver`,
    an external driver of QNEthernet: the library drivers are compiled under their own namespaces and
    `DalhalQnDriver.cpp` forwards the driver calls to the chosen one).
  - Choice: with a `W5500` item in `/sys/cfg.json` the W5500 (`cs`, `rst`, SPI bus 0 only, as the QNEthernet
    driver uses `SPI`); without it (also failsafe) the built-in Ethernet when its PHY answers, else a W5500 on CS 10.
  - The boot log tells which one started (`Ethernet: started (built-in), DHCP`) or that none answers.
  - A configured W5500 that does not answer on a 4.1 with the PHY: the built-in Ethernet starts instead (logged),
    so a wrong W5500 item does not take the board off the network.
  - lwIP checksums per netif (`LWIP_CHECKSUM_CTRL_PER_NETIF`): the built-in MAC inserts and checks them in
    hardware (its TX descriptors always ask for it), the W5500 needs them from lwIP.
  - Found on HW: with lwIP making the checksums the built-in MAC sent wrong frames and got no DHCP address. And the
    QNEthernet objects were not rebuilt when the external driver header changed (the include dir was in CCFLAGS,
    which SCons does not scan); it is now in CPPPATH.
  - Tested on the 4.1 (built-in PHY): DHCP, HTTP, WebSocket, network update (1.7 s, no drops). Tested by the user
    with a W5500 module on the 4.1 (SPI bus 0, CS 10, polled, the module fed from VIN through its own 1117): works. The recovery updater still has only the built-in Ethernet.

## 2026-12-26

### Added

- Web UI, Pinout window: drawn boards for the Teensy 4.1 and Teensy 4.0 (pin cards of PJRC: USB at the top, both
  headers, the underside pads: 24-39 on the 4.0, the PSRAM/flash pads 48-54 on the 4.1), chosen by the build env
  (`teensy41` / `teensy40`). A board can name its pins (`pinPrefix`, "pin 13" instead of "GPIO13") and use another
  function table than its chip name (`funcs`).
- `pinfuncs.js`: the "all functions" tables `teensy40` / `teensy41` (key = hal/meta/gpio `variant`): the i.MX pad,
  A0-A17 with the ADC channel, Serial1-8, SPI/SPI1/SPI2, Wire/Wire1/Wire2, CAN1-3, I2S1/I2S2, S/PDIF, MQS (with the
  alternative pins) and the FlexPWM/QuadTimer unit of each pin. Generated by the new `tools/gen_pinfuncs_teensy.py`
  from the Teensyduino sources (core_pins.h, pwm.c, analog.c, HardwareSerial, SPI, Wire, FlexCAN_T4, Audio);
  `tools/gen_pinfuncs.py` includes it, so a new run keeps the Teensy tables (checked: the output is identical).
  New function colors: I2C, CAN, audio, PWM/timer, i.MX pad, PSRAM/flash pads.

## 2026-12-25

### Added

- Teensy 4.1 port, first steps (`env:teensy41`: Teensyduino core, `DALHAL_PLATFORM_TEENSY4`): the GPIO list of the
  4.1 (no GPIO matrix: I2C/UART/SPI only on their pins, PWM, A0-A17), fallbacks in the `#if` chains that only knew
  ESP32/ESP8266/PC (logger buffer, GPIO manager messages, CommandExecutor queue lock), UART ports 1-8 (Serial1-8,
  port 0 = USB console), I2C Wire/Wire1/Wire2, WiFiConnectionManager only where there is WiFi, and the built-in
  Ethernet as `System/Network/Links/EthNativeLink` with QNEthernet (lwIP, no socket limit; `Network::TcpClient` =
  its EthernetClient, DHCP). New `ports/teensy` (added by `tools/pio_teensy.py`): LittleFS the way DALHAL uses it
  (a global `LittleFS` with `open(path, "r"/"w"/"a")` on `LittleFS_Program`, 2 MB), a Ticker polled from the main
  loop (no RTOS, no interrupts), HTTPClient on QNEthernet (as `ports/esp-idf/HTTPClient`). The HA entities include
  `Network.h` instead of `WiFiClient.h`. Everything compiles except what is left on purpose: the web server and
  WebSocket (ESPAsyncWebServer) and the App entry (ArduinoOTA). Note: a broken platform in
  `~/.platformio/platforms` (here `raspberrypi` without `platform.py`) makes PlatformIO stop with UnknownPlatform
  when it resolves library dependencies (WS2812FX, Adafruit GFX) and in the boards list; removing it fixed it.
  pc_sim builds; not on HW.
- Teensy 4.1 web server and OTA, the firmware now builds and links: `ports/teensy/ESPAsyncWebServer` is the
  ESPAsyncWebServer subset DALHAL uses on QNEthernet, polled from the main loop (not async; HTTP/1.1 one request per
  connection, query parameters, bodies to the body handler in parts, WebSocket with fragments, ping/pong/close, a
  ping every 30 s and a dead client dropped after 90 s), so HttpServer, FS_Http (the Files tab), System (failsafe,
  /reset) and the WebSocket API compile unchanged. `ports/teensy/ArduinoOTA`: OTA over HTTP, `curl --data-binary
  @.pio/build/teensy41/firmware.hex http://<ip>/update`; the HEX is parsed while it arrives and written to the free
  flash above the running firmware, checked (checksums, end record, FCFB + IVT of a Teensy 4 image, the id
  `DALHAL-OTA-T4`), then copied over the old image from RAM with interrupts off and restarted (the FlasherX way; a
  power loss during the few seconds of copying needs the program button + USB). `ArduinoOTA.handle()` also polls
  the web server and Ticker. Also: `Platform` for Teensy (restart, CrashReport/reset reason, heap, flash size),
  FS_Json/mimetable/System for Teensy, `src/App/Main_Teensy.cpp` (setup/loop), `MEMP_NUM_TCP_PCB=16`, and a
  linker script made by `tools/pio_teensy.py` that runs src/ code and constants from flash (Teensyduino puts all
  code in ITCM: more than RAM1); RAM1 now has 218 KB free for the stack. pc_sim builds; not on HW.
- Teensy NTP (`Support/NTP.cpp`): a small SNTP client on QNEthernet UDP sets the RTC of the i.MX RT (`time()`
  reads it, with a coin cell on VBAT it keeps running while off). Polled once per second by a Ticker, never blocks;
  the two servers and `refreshtimesec` of the NTP item of `/sys/cfg.json` as on ESP. Builds; not on HW.
- Teensy: `PLATFORM_ISR_ATTR` (IRAM_ATTR on ESP) is `FASTRUN` (ITCM), as src/ code runs from flash; the build
  writes `.pio/build/teensy41/firmware.map` (what is in ITCM / flash).
- Teensy `Platform::FastGpio` (was a no-op): edge interrupts via Teensyduino `attachInterrupt` with one ITCM
  trampoline per pin (the core passes no argument), `IsrWrite` as one DR_SET/DR_CLEAR store, `IsrDisable`/
  `IsrEnable` on the GPIO IMR (pending edge cleared first). Actuator and LatchingRelay end stops work on Teensy now
  (ISR path all in ITCM). Builds; not on HW.
- Teensy upload over the network: `pio run -e teensy41 -t upload --upload-port <ip>` (or `upload_port` in
  platformio.ini) POSTs firmware.hex to `/update` with the new `tools/teensy_http_upload.py` (standard library,
  progress, the device's answer, waits until it answers again); without an IP/host name the normal USB upload.
  Tested against a local test server; not on HW.
- Teensy fixes after the first run on HW: LittleFS creates the missing parent folders when a file is opened for
  writing, as on ESP (a first cfg on an empty filesystem failed: no `/hal`); the web server reads a body as long as
  data is there (up to ~20 ms per loop pass, was 1 KB per pass: a network upload was very slow); the OTA buffer is
  erased in 64 KB blocks where possible. Builds; the speed-up is not measured on HW yet.
- Teensy network upload still took ~2 min on HW: lwIP's receive window is only ~4 segments and the read loop stopped
  when the buffer was empty for a moment, so one window per main loop pass came through. The body loop now waits
  briefly for the next segments (~30 ms per pass), and `/update` reads the whole firmware in one go
  (`AsyncWebServer::setExclusiveBody`, Teensy only). The OTA answer and `tools/teensy_http_upload.py` show the
  receive, flash and restart times. Builds; not measured on HW yet.
- The next HW measurement (72 s receive, 0.9 s flash) pointed at TCP: QNEthernet runs lwIP's timers only every
  125 ms and the delayed ACK timer was 250 ms, so a sender with Nagle (Python on Windows) waited for a timer for
  every held back partial segment. Now: `TCP_TMR_INTERVAL=50`, `sys_check_timeouts()` every web server pass and in
  the body loop, and the upload script uses TCP_NODELAY with 64 KB writes. Builds; not measured on HW yet.
- Then 45 s. The next cause found in QNEthernet: its client buffer is exactly one TCP window and the window opens
  again when data is copied into it (not when it is read), so a full buffer refuses a segment and lwIP drops the
  following ones until then (the sender retransmits). Now `TCP_WND=(8*TCP_MSS)` and the body loop moves frames out
  of the 5 slot receive ring after every read; `LWIP_STATS=1` and the OTA answer shows TCP segments in / dropped /
  out and link drops of the upload. Builds; not measured on HW yet.
- Then 19.6 s with 354 of 1839 segments dropped: confirmed. `tools/pio_teensy.py` now patches QNEthernet (marked
  "DALHAL patch", idempotent, also on a fresh install through a build middleware, a warning if the library changed):
  `altcp_recved` moves from its recv callback to `EthernetClient::read()`, so the TCP window is what is really free
  and the sender slows down instead of segments being dropped. Builds; not measured on HW yet.
  Measured on HW: the 2 MB HEX is received in 1.3 s (of it 1.0 s flash), 0 segments dropped (was 2 min at the start).

- Teensy 4.1, devices: `ADC` (12 bit, 0..4095 as on the ESP32), `PWM_SERVO` (`Platform::Pwm` Teensy backend:
  `analogWriteFrequency` per pin, the resolution stored per pin and set before every write), `FX_RP2040` and
  `SWD_BRIDGE` (SWD driver Teensy backend: fast GPIO set/clear/input registers, SWDIO direction via GDIR, waits on
  the DWT cycle counter). `UART_Port` on Teensy gives the ports more buffer when a device asks for it
  (`addMemoryForRead/Write`, the core has 64 bytes rx), needed by the FX link at 2 Mbaud.
  Tested on HW (no peripherals connected): all created, ADC reads, servo write/read and range check, SWD probe
  answers "no answer" without hanging, FX_RP2040 opens UART1 and counts timeouts; WS2812, DHT, 1-Wire bus, I2C
  with a PCF8574x, BUTTON and DPOUT are created and answer as expected without hardware (DataNotReady /
  ExecutionFailed). Not on Teensy yet: `UART_BRIDGE` (esp_http_server), `REGO600_PANEL` (I2C slave), `SPI`.
- Teensy 4.1: DHCP hostname `dalhal-xxxxxx` (last 3 MAC bytes), device UID from the MAC (was FFFFFFFFFFFF).
- Host name and mDNS on every target (`Network::Hostname`, `src/System/Network/Hostname.cpp`, `Mdns.cpp`): the
  links send `dalhal-<last 6 hex digits of the MAC>` by DHCP (ESP: WiFi and W5500, both backends; until now the
  ESP boards had the default name, "espressif" on ESP-IDF), mDNS answers `<hostname>.local` and announces the web
  server (`_http._tcp`, port 80). ESP-IDF: the `espressif/mdns` component (new dependency in
  `targets/esp-idf/components/dalhal/idf_component.yml`, downloaded at the first build). The system item
  `Network` (`System/Sys_Network`) sets `hostname` and `mdns` (on by default); all network settings go there.
  Tested on the Teensy: `dalhal-1cae0c.local` (ping + web page), `"hostname": "Teensytest"` -> `teensytest.local`,
  a bad name is logged and the default used, `"mdns": false`. ESP builds not tested on HW yet.
- System item `Heartbeat` (`System/Sys_Heartbeat`): every board keeps its heartbeat pin, the item changes pin,
  level and timing (the pin is then locked as a system pin) or turns it off (`"enabled": false`, the pin is free).
  Without the item the board's pin gives way to a device of `/hal/cfg.json` that uses it (it was driven anyway).
  The system config (`/sys/cfg.json`, `system/syscfg`, `hal/meta/reg/syscfgschema`) now also exists on Teensy,
  with `Heartbeat` as its only item there. Tested on the Teensy: no item (cfg DOUT on pin 13, the default pin,
  loads), item on pin 2 (blinks, locked, a cfg DOUT on 2 is refused naming Heartbeat), `"enabled": false` (off).

### Changed

- Config and Scripts tab: what is in the editors counts first. The Config tab checks the active scripts with the
  unsaved text of the script open in the Scripts tab, and save/apply then saves that script too (asked); the
  Scripts tab takes its devices from the config in the Config tab (unsaved changes included) and saves an active
  script that uses a device that is only there (e.g. renamed) after the local check, the device checks it when the
  config is applied. A device can now be renamed in both editors without commenting out the script first.
  Tested in pc_sim (both orders: config first, script first).
- The /sys/cfg.json items are split as the /hal/cfg.json devices: one folder per item (`Sys_SPI`, `Sys_I2C`,
  `Sys_NTP`, `Sys_SD` with its base and the two SD types, `Sys_W5500`, `Sys_BootDisplay` with the boot display
  API) with `.h`, `.cpp` and `_JSON_Schema.h/.cpp`, the registry in `System/_Registry/`; the merged
  `DALHAL_SystemDevices.h` is gone. The extractors only read the cfg, the items open their bus/card/link
  themselves. Same behaviour; builds in pc_sim, the ESP32 builds not yet.

### Fixed

- `mime::getContentType` returned the text `"kDefault"` instead of `application/octet-stream` when nothing
  matched (in practice the empty last table entry matches first, so it was never seen).

- Teensy: the heartbeat LED was on pin 2 (the default for unknown boards), now the board LED on pin 13.
- Teensy: log entries went to every WebSocket client one by one (the PC branch) and not to the serial port; now as
  on the ESP32. Config JSON buffer 2x the file size as on the ESP32 (was 1.5x), answer stream buffer 1024 bytes
  (was 256), `hal/config/reload/<file>` uses `/hal/...` with the leading slash.
- `BUTTON` without `on_press` logged "new UIDPath - input uidStr invalid" (a missing optional string field gives
  an empty string, not nullptr). All platforms.
- `PWM_SERVO`: the ratio was only clamped on ESP8266/ESP32 (`constrain`), now on every platform.

---

## 2026-12-23

### Added

- FX_RP2040 wiring settings `skip` and `reverse` (cfg): the first LEDs of every strand kept dark (e.g. lying on the
  ground from a controller at the pole foot) and strands fed from the ground; the effect's i = 0 stays the top, so
  effects need no change. The RP2040 maps it in the bit rotation (`fx_bitplanes16`, the effect renders n = LEDs
  per strand − skip); `SETTINGS` gets an optional `skip u16` and flags bit 1, the 4 byte form is kept when unused
  (older RP2040 firmware). Status: `skip`, `reverse`, `leds`, applied values; the FX tab previews with `leds`.
  Host test (pico repo) and pc_sim tested (also after an RP2040 reboot); not on HW yet.

---

## 2026-12-22

### Added

- `tools/dalhal_flash.py`: flash a target through a SWD_BRIDGE from a PC in one command (upload over HTTP, flash
  over the WebSocket API, wait for the result, show the device log). Settings in `dalhal.json` in the firmware
  project (`host`, `swd`; `swd` is found by itself when the device has only one). Standard library only. The RP2040
  FX firmware has a copy and the VS Code tasks *Flash via DALHAL* and *Probe via DALHAL*. Works on hardware (.29).
- SWD_BRIDGE: a `timing` object in the flash result (broadcast and status) with ms per phase (rescue, connect,
  prepare, erase, program, finish, verify, restart), the file reading time, the time and the real clock (kHz) of the
  data blocks over SWD, all SWD cycles and the WAIT answers. It shows where the 3 s of a flash on hardware go.
- FX VM (FX_VM_SPEC.md version 1): `src/DALHAL/FX/fxvm.c` (+ `fxvm.h`, `fxvm_tables.h`), plain C, the same files
  as in the RP2040 firmware (v0.2): push loader with all checks of section 6, one allocation, 62 ops (core, led
  math, color, random, arrays; exact definitions in section 7.1), runtime with the previous frame and a run guard.
  The FXB rainbow gives the same bits as the built-in one. pc_sim compiles `src/*.c` now (C enabled in its CMake).
  The IDF component builds all of `src/` now (`*.cpp` and `*.c`, a short exclude list), as the Arduino build did.
- FX_RP2040: effects. cfg `fx` (an `.fxb` in LittleFS), `#fx/<path>`, `#fxdefault`; the file is sent with
  `FX_BEGIN`/`FX_DATA`/`FX_END` when the link comes up and the RP2040 does not run it already (`effectCrc`), after
  every reboot of the RP2040 (params written here are kept), and on `#fx`. The status has an `fx` object (path,
  state, name, error) and `opCount`. A rejected FXB keeps the old effect and is not sent again until the next `#fx`.
  The pc_sim model of the RP2040 runs the real VM (`OPS_GET`, `FX_*`, renders at fps). Tested in pc_sim: load from
  cfg, switch, params by name, resend after a reboot, a rejected FXB (check 8), a missing file, `#fxdefault`.
  On hardware (.29, RP2040 v0.2, 16 x 100 LEDs at 50 fps): rainbow.fxb 6.0 ms per frame (built-in 4.5 ms),
  sparkle.fxb 10.2 ms (the VM about 7 ms of it, under the run guard limit), param by name, bad.fxb rejected with
  the old effect kept, `#fxdefault`: all OK.
- Extensions tab (`www/extensions.js`, `css/extensions.css`): the installed extensions in `/api/ext` with file count,
  size and load state, turn off/on (rename to/from `_<name>`), download as `<name>.zip`, remove. Install takes a zip in
  any layout: the folder (`<name>/main.js ...`), the files at the top (the name comes from the zip name) or the full
  path (`api/ext/<name>/...`); other files are left out, an installed extension (also one that is off) is replaced.
  pc_sim `/fs` got `op=rename` (the firmware already had it). Tested in pc_sim: all three layouts, off/on, download,
  replace while off, remove.
- `tools/pack_fs_zips.py`: reproducible zips (sorted, fixed time stamp). `extensions/<name>.zip` keeps the
  `<name>/...` layout of the repo (installed with the Extensions tab), new `fxExamples/fx-examples.zip` has the full
  path (`fx/rainbow.fxb`, `fx/sparkle.fxb`, `fx/bad.fxb`) and is unpacked in the root of LittleFS with the Files tab.
  EXTENSIONS.md and FX_RP2040.md describe the install.
- FX tab (`extensions/fx`, FX_EFFECTS.md): write LED effects as text (`.fxs`) and run them on an FX_RP2040.
  `fxc.js` compiles the language to FXB (params, consts, state arrays with `leds` lengths, `order reverse`, C
  operators, every op as a function, several results `r, g, b = hsv(...)`); constant expressions are folded and
  pixel expressions that are the same for every LED are moved to the end of `frame`. `fxvm.js` is the VM in
  JavaScript (loader checks, alloc size, all ops) for the live preview (tree from above or strands side by side),
  bit exact against `fxvm.c`. The tab shows the steps per LED and the estimated time per frame on the RP2040 (about
  0.35 µs per step per LED, measured), param sliders (live to the device), send to device, built-in, keep in cfg.
  Examples: rainbow and sparkle (give exactly the old hand-made `.fxb`), fire, spiral, twinkle. Tested in pc_sim
  with a headless browser.
- `tools/fxtest`: `fxtest.js` compiles `.fxs` files and compares the JS VM with `fxvm.c` (`fxrun.c`) frame by frame
  by CRC. All examples and `fxExamples/*.fxb` are bit exact (16 x 100 LEDs, 60 frames); `bad.fxb` is rejected by
  both with check 8.
- FX_RP2040: `opHash` in the status (the fingerprint of the op table), the FX tab warns when it differs.
- WebSocket API: request ids (API.md). Every queued command gets an id 1..255 (round robin, a 256-byte table):
  `{"type":"cmd","id":n}` first, then its text frames with `"id":n` and its binary frames with the prefix byte n,
  then `{"type":"done","id":n}`. Answers can now come later without mixing with other commands:
  `CommandExecutor::Detach`/`Release` (`AsyncReply`) for asynchronous answers. The prefix costs no copy (a spare byte
  in front of the StringBuilderStreamer buffer). All command loops (DALHAL, pc_sim, failsafe) use
  `CommandExecutor::ProcessPending()`. The GUI (`main.js`) keeps one data buffer per id and matches answers by id;
  a command that ends without the wanted answer is rejected at once (`done`) instead of after the timeout.
  `dalhal_flash.py` (both copies) understands the ids. The log blocks of the PC build use id 0.
- FX_RP2040 `#ops`: the op table of the RP2040, read with `OPS_GET` page by page and streamed to the client as the
  block `fx/ops` (asynchronous, nothing kept on the ESP32). The FX tab reads it when `opHash` differs and shows which
  ops differ. Tested in pc_sim: commands sent back to back (each answer under its own id, `#ops` arrives after the
  others under its first id), the table equal to the one of `fxvm.js` (62 ops), `#ops` twice (busy), the GUI with
  four parallel requests.
- FX tab: a 3D view of the flagpole tree (the default view): a cone of strands from the pole top to the ground,
  drag to turn, wheel to zoom, double click for the start view; settings width and top (% of the height), LED spacing
  (cm, with the pole height in m; 0 = spread over the whole strand) and rotate (off by default), kept in the browser. Canvas 2D, no library. Tested in pc_sim.
- FX effects with their own fps: `fps 30` in the `.fxs` (FXB header byte 32, was reserved; loaders ignore it, the
  RP2040 firmware needs no change). FX_RP2040 asks that fps when a new effect is chosen and runs (cfg `fx` at start,
  `#fx`), the cfg `fps` for effects without one and for `#fxdefault`; `#fps` (HASS) overrides it until the next
  effect, also over a reboot of the RP2040. Status: `cfgFps`, `fx.fps`. `StateChange` also fires when the RP2040 has
  applied the settings, so HASS shows the fps that runs. The FX tab previews and estimates at the fps of the
  effect; fire.fxs has `fps 30`. Tested in pc_sim: cfg start with fire (30), `#fx` fire (30), `#fps 40`, RP2040
  reboot (stays 40), `#fx` rainbow (50 from cfg), `#fxdefault` (50). HASS not tested.

### Changed

- Build: VS Code/PlatformIO "Clean" ran a build instead of cleaning in all root envs (`idf_*`, `recovery_*`,
  `full_*`, pc_sim). PlatformIO runs SCons with `--clean` and never passes `clean` as a target, so the scripts saw
  no clean. `pio_subproject.py`, `pio_full_image.py`, `pio_native.py` and `pio_target_check.py` ask
  `env.GetOption("clean")` now (Full Clean is passed on as `fullclean`). Confirmed in VS Code.
- Build: `tools/idf_srcwatch.py` also hashes `targets/esp-idf/components/*/CMakeLists.txt`, so a changed source rule
  is configured again (PlatformIO does not watch those files; `fxvm.c` was not linked).
- SWD flash of the RP2040: the verify runs on the RP2040. A 28-byte Thumb routine in RP2040 RAM compares the flash
  with the RAM buffer it was programmed from; only the result goes over SWD. Before, every word was read back through
  XIP over SWD, with about 17,000 WAIT answers (the flash is in slow serial mode after the boot ROM). Images larger
  than 64 KB are programmed and verified per buffer. On hardware (18 KB): verify 1702 → 358 ms, SWD cycles 1.03 M →
  0.42 M, WAITs 17,650 → 860, the whole flash 2.9 s → 1.5 s. The pc_sim model runs the routine too.
- `StringUID_Path` (references to other items): `refType` (one type name) is replaced by `refTypes`, a nullptr
  terminated list of the registry defines the path may point to (nullptr = any item; an empty list is a schema
  error, so the field and its list sit under the same `#if` as the target type). Exported as `"refTypes":[names]`;
  the Config tab offers and checks only those types. New `DeviceManager::FindRef(path, field, who)` resolves a path
  and checks the type, with a log line when the item is missing or of another type. Used by FX_RP2040 `swd` (only
  SWD_BRIDGE), I2C_Master/BootDisplay `sys` (I2C), SPI_Master `sys`, SD_SPI `spi` and W5500 `bus` (SPI). The `sys`
  mode of I2C_Master/SPI_Master now exists only in builds that have the system config.

### Fixed

- Extensions tab: the state of every extension was always "not loaded (reload the page)". It looked for
  `window.DalhalExt`, but a top level `const` is not a property of `window`; now `typeof DalhalExt`. Tested in pc_sim.

## 2026-12-21

### Changed

- SWD is now its own device, `SWD_BRIDGE`: a plain SWD port of the ESP32, so that other projects with a
  microcontroller can use it too ([SWD_BRIDGE.md](SWD_BRIDGE.md)).
  - cfg: `swclk`, `swdio`, optional `runpin` and `target` (`rp2040`).
  - functions: `#probe`, `#flash/<path>`, `#abort`; the value 1 while busy; a status JSON.
  - `FX_RP2040` has lost `swclk`/`swdio` and `#swd`/`#flash`/`#flashabort`. It gets `"swd": "<uid of the bridge>"`
    instead: while the bridge flashes, its link and the RUN reset wait, and afterwards the link starts over.
  - Tested in pc_sim: probe; uf2 and bin flashing with the CRC check; abort; missing file; the FX link waits and comes
    back (0 hard resets); 0 protocol errors.
  - On hardware (ESP32 + RP2040 B2): `#probe` works, both cores answer (DPIDR `0x0BC12477`). Flashing works on
    hardware too after the two fixes below: an 18 KB `.uf2` in 6 s.
  - Faster SWD: direct GPIO registers (`gpio_ll`) and a 250 ns half period instead of `gpio_set_level`,
    `gpio_config` at every turnaround and 1 µs delays (about 1.5 MHz instead of 300 kHz). The bridge also works up
    to 20 ms per loop instead of 1 KB. On hardware the 18 KB flash now takes 3 s instead of 6 s.
  - When a flash ends (done or failed), the result is broadcast to all WebSocket clients as
    `{"type":"swd_flash","uid","state","path","size","done","ms","error"}`.

### Fixed

- SWD rescue reset of the RP2040: CDBGPWRUPREQ on the rescue DP holds the chip in reset until it is cleared again (as
  OpenOCD does). It was only set, so core 0 never answered after it ("core 0 after the rescue reset: no response",
  seen on hardware). It is now set and cleared; a failure always clears it too. The pc_sim model holds the reset the
  same way now.
- SWD flash of the RP2040: the boot ROM function table is only 2-byte aligned, and word reads over the MEM-AP ignore
  the low address bits, so the entries were read shifted ("ROM table: a flash function is missing", seen on
  hardware). The table is now read as halves of aligned words. The pc_sim ROM has its table unaligned too now.

## 2026-12-20

### Added

- HomeAssistant restore: after every connect to the broker the retained states of the own `switch` and `number`
  entities are read back (subscribe `dalhal/<id>/+/state` for 2 s, counted from the last state received, as a
  433 MHz send blocks for a while) and written to their targets before the entities send their own state. 433 MHz
  remote switches (they can not be read) and plain relays are set again after a restart, the broker is the memory.
  `"restore": false` turns it off per entity; momentary switches never restore. The `number` state is now retained
  too and sent at start. `restored` in `hal/config/list` counts the restored states. Tested in pc_sim against
  mosquitto (relay ON/OFF, 433, number 42/17, a switch without restore on the same relay).

- SWD driver (`src/DALHAL/Drivers/SWD`, ESP-IDF and pc_sim): bit-banged SWD with dormant wake-up and multidrop
  (`Port`), DP/MEM-AP access and Cortex-M halt/register access (`Dap`), and an RP2040 flasher that does a rescue
  reset, calls the boot ROM flash functions, writes a `.uf2` or `.bin` from the file system, verifies over XIP and
  restarts the RP2040 (RUN or watchdog). It runs about 1 KB per loop so other devices keep running.
- `FX_RP2040`: optional `swclk`/`swdio` pins and the functions `#swd` (probe), `#flash/<path>` and `#flashabort`; the
  status JSON has a `flash` object. Tested in pc_sim against a new bit-level model of the RP2040 SWD port, boot ROM
  and flash (uf2/bin with CRC check, RUN and watchdog restart, abort, missing file, 0 protocol errors). Not tested
  on hardware.

### Fixed

- HomeAssistant `HA_SWITCH`: the state was only sent after a command, so after a start, an MQTT reconnect or a HASS
  restart HASS showed it as "unknown" (the flash / flash-off buttons instead of a toggle; a `momentary` switch always,
  as it never gets a state of its own). The state is now sent at start and on every resend (reconnect, HASS birth
  message), and retained. A `momentary` switch reports OFF.

## 2026-12-19

### Added

- [FX_LINK_PROTOCOL.md](FX_LINK_PROTOCOL.md) (draft, nothing built): the link from the ESP32 (DALHAL) to an RP2040
  that drives 16 LED strands in parallel (a flagpole Christmas tree). UART at 2 Mbaud, COBS frames with CRC-16,
  request/answer with safe repeats, FXB loading in chunks, params, settings (brightness, fps, current limit),
  status, and the RP2040 firmware update over SWD from the ESP32.
  Power limit (5.5): the first version is a fixed brightness cap in software (`maxBrightness`, a built-in cap from
  the boot), as the original controller has; an estimated current per supply with optional current sensors is
  described as a later step.
- The RP2040 firmware itself is started in its own repo (pico-pio-multichannel-addressable-led): the built-in
  rainbow with the fixed cap, the render loop on core1 and the link messages without the FX VM. It builds; the
  effect core, the bit rotation and the framing pass a PC test; not run on hardware yet.
- `FX_RP2040` device ([FX_RP2040.md](FX_RP2040.md)): the ESP32 side of the FX link. It sends the settings
  (brightness, `maxbrightness`, fps, on) and the effect params (by name `#param/<name>/<value>` or by index
  `#param[i]`), reads the status once a second, does a full sync after the link comes up or the RP2040 reboots, and
  resets the RP2040 through RUN when the link stays down. pc_sim has a model of the RP2040 firmware
  (`#simreboot`, `#simunplug`, `#simplug`); tested there: param discovery, the hard cap of 55 applied by the RP2040,
  the resend after a reboot, link down/up, the hard reset. Not built for the firmware yet. The framing is in
  `Drivers/FX_Link` (the same code as `link_frame.c` of the RP2040 firmware).

### Fixed

- API: `dev#fn[3]` (a bracket function of a device, e.g. `hal/write/value/tree#param[2]/100`) answered
  `UnsupportedCommand`: the bracket was only looked for in the device part, after `#fn[3]` had been split off. It is
  now looked for in the function when there is one. `arr[3]` is unchanged.

### Changed

- [FX_VM_SPEC.md](FX_VM_SPEC.md): channels. New runtime slots `C` and `NC` (the fixed slots are now 0..10, the
  outputs `R G B W` 7..10), the pixel pass runs per channel, arrays and `prev` are indexed `C × N + I`. A section on
  the RP2040 target (core1 renders and does the bit rotation, core0 runs the link, current limit, default effect)
  and a tree rainbow example.

---

## 2026-12-12

### Fixed

- HomeAssistant sensor / binary sensor "unavailable" after a restart of HASS, the MQTT integration or the broker:
  the availability (`dalhal/<device>/<hass_uid>/status`) was sent without retain, and only once (on the first read),
  so HASS never got "online" again. It is now retained, and every entity sends its availability and state again
  when HASS sends its birth message (`homeassistant/status` = `online`) and after a reconnect to the broker
  (`HA_Device::HassResend`, also for the items of a group). An entity without a source sends its last written value
  again. Switches, numbers and buttons have no availability and were not affected.
- HomeAssistant cleanup with an overridden device id (`DeviceUID::Set`, not used yet): the device id of the topic
  was parsed as empty, so every retained config counted as "old device id" and was removed under the current id.
  The device id is now taken from the topic, and `RemoveCfgTopic` removes the topic of that id. A removed entity
  also gets its retained status topic cleared.

### Added

- HomeAssistant diagnostics in `hal/config/list`:
  - The `HOMEASSISTANT` root: `deviceId`, `connected`, `mqttState`, `connects`, `hassBirths`, `discoveryFails`,
    `cleanupRemoved` and `lastCleanupRemoved`.
  - Sensor and binary sensor: `mode` (timed / event / manual), `source`, `eventSource`, `online`, `reads`,
    `readFails`, `lastReadError`, `sent`, `sendFails` and `lastSentAgoMs`.
- HomeAssistant log entries:
  - an entity going online or offline (offline with the read error of the source);
  - a failed state or availability send, with the hass_uid;
  - every config the cleanup removes, with the topic (an entity that "disappears" from HASS shows up here);
  - the resends after a HASS birth message or a reconnect.
- Tested with pc_sim against a local mosquitto:
  - the status is retained;
  - a published `homeassistant/status online` gives status and state again at once;
  - a planted ghost config is removed with its status topic, and the `_fb` sensor of a switch stays.

### Build

- ESP-IDF: `src/DALHAL/Devices` and `src/DALHAL/Drivers` are globbed as whole folders in
  `targets/esp-idf/components/dalhal/CMakeLists.txt` (folders not built go in `DALHAL_EXCLUDE_DIRS`, now
  `Devices/API`), so a new device folder no longer gives "undefined reference ... RegistryDefine". New or removed
  `.cpp` files are still handled by `tools/idf_srcwatch.py`. `CONFIGURE_DEPENDS` was tried and taken out again: it
  made "Clean" in VS Code run a build.

---

## 2026-12-11

### Added

- [SCHEDULER](SCHEDULER.md): spec for the scheduler as DALHAL devices (root `SCHEDULER`, items whose kind follows
  from their fields via schema modes: timer, daily, weekly, monthly, yearly, explicit; `once`, state enum, `target`
  via CachedDeviceAccess, `@Trigger`, one virtual `Next()` in `SchedulerItem`).
- Scheduler phase 1 implemented (`src/DALHAL/Devices/Scheduler`): `SCHEDULER` root + the six item kinds, the window
  of missed due times (`lastRun` in RTC memory on ESP32, the boot time after a power loss, from the creation after a
  reload), `maxLate`, `once`/enable state, `target` + `value`, events `Trigger`/`StateChange`, read/write/exec
  functions. Tested in pc_sim (timers, all calendar kinds, invalid field combinations, reload, script events).
  The old `src/Scheduler` and TimeAlarms are still there (phase 2).
- Time service `src/DALHAL/Support/DALHAL_Time` (uptime, valid clock, local time with TZ, backward jumps), called
  from `DeviceManager::loop`.
- `NTP` item in `/sys/cfg.json` (ESP32): `tz` (POSIX TZ with DST), `servers`, `refreshtimesec` (default 86400,
  the SNTP sync interval). Not yet built for the firmware.

- `CachedDeviceWrite` (CDW) and `CachedDeviceExec` (CDE) next to `CachedDeviceRead` (CDR): a handler with direct
  function pointers (CDW like CDR: `HALValue`, write function or bracket write with a CDR index; CDE: device + exec
  function, no allocation). `CachedDeviceAccess` (CDA) is now a CDR + a CDW (read and write, no `Exec`). Users take
  the smallest: scripts CDW for `=`, CDA for `+=` etc., CDE for `x#f()`; SSD1306 fields CDR; HA button and momentary
  switch CDE; `SCHEDULER` targets CDW/CDE. CDR/CDW/CDE `Set` can run without log entries (CDA tries both sides).
  A CDR read before or after a failed `Set` returns an error instead of calling a null handler.
- `SCHEDULER` timer interval in one unit of choice: `everysec`, `everymin` or `everyhour` (a OneOf group, no upper
  limit per unit, e.g. `"everyhour":72` for three days), stored as seconds. Replaces `every`; the runtime write
  function `every` stays in seconds. A huge interval saturates to "never" instead of wrapping.
- `SCHEDULER` weekly items take a list of days: `"dow":["mon","wed","fri"]` (one day as a text still works), stored
  as a bit mask; new schema type `StringListAnyOfArrayConstrained` (a text or a list of texts from a fixed list, a
  bit mask, check boxes in the Config tab). The write function `dow` is now `days` (bit mask 1-127). The item status
  has `targetError: true` when the target was not found.
- Extension `extensions/scheduler` (+ `scheduler.zip`): the schedules as a list with on/off switches and the next
  time, an edit sheet with a time picker, round day buttons, monthly/yearly/once/timer and the device + value, for
  the phone as well; Apply sends the whole cfg (checked by the firmware, saved only when it works); a cfg without a
  `SCHEDULER` gets one. Tested in pc_sim with headless Chrome (list, edit, add, on/off, apply, a new root, an unknown
  target, dark theme).
- Extension API 2: `ctx.config` (`read`, `apply`, `format`) for extensions that change `/hal/cfg.json`; an open
  Config tab without unsaved changes loads the new cfg.
- pc_sim: `/fs?path=` reads, writes and deletes files (GET, PUT, DELETE), `op=mkdir` and `op=mounts` (one
  littlefs), so the Config and Files tabs work in pc_sim too.
- Files tab: zip and unzip (both ways) run in a blocking dialog with the step, the file and a progress bar instead of
  only the status bar; the page can not be used until OK (that could disturb it), leaving the page asks first;
  failed files are listed in the dialog.
- GUI on the phone: `index.html` has a viewport meta (before, a phone showed the desktop page zoomed out). Below 700 px
  the toolbar is one row: the title, the name of the current tab and a menu button (☰) whose list has every tab
  (extensions too, with their state) and the WiFi/GPIO/Pinout/theme buttons in large rows (tabs.js `toggleMenu`,
  built from the tabs each time it opens; the page is no longer wider than the screen). The Console shows the
  terminal above the log. The desktop is unchanged. The scheduler edit sheet is fixed to the screen and closes on a tab change.
  Config, Files and Scripts show one pane at a time on a phone: the list first, the editor over the whole width
  when a file, script or device is chosen, and a back button (‹) in the editor bar takes you to the list again
  (tabs.js `mobileDetail`, the class `m-detail` on the tab page; the rules are in css/main.css). The bars wrap and
  the list rows are higher, so they are easier to tap.
- Script editor autocomplete after `on`: only devices whose type the registry describes had events, so the items of a
  SCHEDULER (`hh:open@Trigger`) and the busses/devices of a 1WTG/1WTB were missing. SCHEDULER now has a sub registry
  with its item kinds (timer, daily, weekly, monthly, yearly, explicit) and 1WTG/1WTB one with their bus/device, only
  for `hal/meta/reg/events` and `.../functions` (they create their items themselves as before). scripts.js: items
  without a type field whose parent has several kinds get what any of the kinds has (the `#names` are then not checked).
- Scheduler source: the item kinds are in their own files, `Devices/Scheduler/Kinds/` (SchedTimer, SchedCalendar, the
  base of the calendar kinds, and SchedDaily/Weekly/Monthly/Yearly/Explicit), like the other devices.
  `DALHAL_SchedulerItem.cpp` keeps the base, `DALHAL_SchedulerItem_FunctionTable.h` has the macros that build the
  function table and the registry define of a kind, and `DALHAL_SchedulerItemKinds.h` includes all kinds. The shared
  function lists of the base got their size in the header (the tables of the kinds are in other .cpp files now). No
  change in behaviour. Built with idf_esp32dev in PlatformIO without a clean build: the new files were found.
- `REGO600_PANEL` ([REGO600_PANEL.md](REGO600_PANEL.md)): man in the middle on the I2C cable between the REGO600 and
  its front panel (ESP-IDF classic ESP32 + pc_sim). The device is the slave 0x08 towards the REGO600 and the master
  towards the panel. It keeps a copy of the screen and forwards the writes. The answer to the reads of the REGO600
  is the panel's buttons plus virtual ones, with the latch rules of the PIC, prepared in the TX FIFO (the ESP32 can
  not stretch the clock, and a held SCL restarts the REGO600 by its watchdog). `pulsepin` is the keep-alive of a
  bypass switch. In the bypass the panel bus is left alone. pc_sim: `simwrite`/`simread`. Not yet built for the
  firmware.
- New driver `Drivers/I2C/DALHAL_I2C_Slave` (ESP-IDF I2C slave driver v2, an SPSC receive queue from the ISR, a read
  counter) and `I2C_Bus::ClaimPort/ReleasePort`. `targets/esp-idf/sdkconfig.defaults` has
  `CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y` (delete the generated `sdkconfig.<env>` once).
- Extension `extensions/rego600panel` (+ `rego600panel.zip`): the LCD with both CGRAM tables of the REGO600, the
  LEDs (blink), the buttons and the wheel, the man in the middle on/off, for the phone as well. Tested in pc_sim with
  headless Chrome.
- pc_sim: the Wire stub has `Wire1` (two I2C ports as the classic ESP32), and `requestFrom` returns 0 (no device
  answers) instead of 0xFF bytes.

### Removed

- The old scheduler (phase 2): `src/Scheduler`, `/schedule/list.json`, the `schedule` command, the `ntp_sync`/`halcmd`
  functions in `src/App`, the TimeAlarms and Time (TimeLib) libraries (`platformio.ini`, pc_sim and ESP-IDF CMake),
  `Support/Time_ext`. `NTP_TIME_ZONE` (fixed +1 h, no DST) is replaced by `NTP_DEFAULT_TZ` (POSIX TZ, default
  central Europe with summer time), used when `/sys/cfg.json` has no `NTP` item; also on ESP8266 (`configTime(tz, ...)`).

### Fixed

- Script events (`on x@Event`) could fire once at load: `ReactiveEvent::SimpleContext` did not initialize
  `lastSeen`. It now starts at the current count.
- Firmware build (`-Werror=format-truncation`): `Time::FormatLocal` formats with unsigned values so GCC can prove the
  20 byte buffer is enough; the error code buffer in the scheduler log is 12 bytes.

## 2026-12-10

### Added

- Documentation of DALHAL as a whole: [GETTING_STARTED](GETTING_STARTED.md) (first flash, Wi-Fi, the GUI tab by tab,
  first device and script), [ARCHITECTURE](ARCHITECTURE.md) (boot, device tree, registry and schema, reactive events,
  script engine, command API, network, recovery, memory), [CONFIGURATION](CONFIGURATION.md) (`/hal/cfg.json`, device
  types, Home Assistant, scheduler), [SCRIPTING](SCRIPTING.md), [API](API.md) (command tree, WebSocket/serial
  frames, HTTP routes) and [COMPARISON](COMPARISON.md) (Tasmota, ESPEasy, ESPHome).

### Changed

- Scripts: a failed `hal/scripts/reload` keeps the scripts loaded before running, in their running state (before,
  all scripts stopped until the error was fixed). A `hal/config/reload` that replaces the devices removes the old
  scripts first (they point to the old devices), so they are not kept then. An empty `list.txt` now removes the
  loaded scripts (before they kept running, also with replaced devices). Tested in pc_sim.
- `hal/scripts/unload` implemented (was TODO): stops and removes all scripts.
- `help/type/<TYPE>` implemented (was TODO): functions with help text, events and item types of one device type,
  also types in sub registries (I2C devices, Home Assistant entities); `help/type` alone lists the types. `help/@`
  removed: the help of a device is `?<path>` in the commands themselves (`hal/read/value/?hum`).
- Root README rewritten: it described the old Arduino/WiFiManager/FSBrowser setup and the WebSocket on port 82.
  Now an overview with features, boards, quick start (full image, InitialCfgGui, GUI) and a documentation index.
- Documentation corrected after review:
  - No "rollback": there is one app partition, so no older DALHAL to go back to. A new image that crashes or hangs
    before its network is up is marked invalid by the bootloader and the recovery updater starts in its place
    (README, ARCHITECTURE, COMPARISON, GETTING_STARTED, recovery README "When it runs").
  - Crash handling: failsafe mode starts after any crash (panic or watchdog reset), not after repeated crashes, and it
    is part of DALHAL (it uses the WebSocket API, the file routes and the GUI), not of the updater. It saves the core
    dump, runs 10 minutes, then restarts normally. The updater protects against a firmware broken from the start,
    failsafe mode against a working firmware that crashed on what it was given to run.
  - One command language only for the outside (web GUI, serial port, the scheduler for now with `halcmd`). Scripts,
    Home Assistant entities, ThingSpeak, display fields and buttons reach devices directly through
    `CachedDeviceAccess`/`CachedDeviceRead`, resolved once at load (a direct `HALValue` pointer when the device offers
    one); the scheduler moves to that later. README diagram redrawn, new ARCHITECTURE section "Direct device access".
- New documentation sections:
  - ARCHITECTURE "How an OTA update runs": espota invitation -> DALHAL restarts into the updater -> the updater
    answers the next try, checks, writes `ota_0`, boots it -> pending until network up; the browser/curl way; the old
    two app layout. The updater does mostly updates, and it is what makes OTA possible at all (DALHAL can not
    overwrite the partition it runs from); also in the recovery README introduction.
  - ARCHITECTURE and recovery README "A firmware for the wrong board": the four checks (build target check, flash
    size, `esp_image_verify` with the chip id, pending until network up) and why a wrong image ends in the updater,
    not in a crash loop.

## 2026-12-09

### Added
- `HAN` device: the HAN port (P1) of a Swedish electricity meter, receive only.
  `{"type":"HAN","uid":"han","uart":2,"rxpin":32,"invert":true,"baud":115200,"timeout":60}`. New driver
  `Drivers/HAN/DALHAL_HAN_P1Parser` (no heap, byte by byte, 64 char line buffer, CRC16/ARC over '/'..'!', the values
  become current only with a right CRC, a telegram broken off by a new '/' counts as an error). 20 values as read
  functions (primary `power`): `energy energyexp renergy renergyexp power powerexp rpower rpowerexp p1 p1exp p2
  p2exp p3 p3exp u1 u2 u3 i1 i2 i3` (1-0:1.8.0 ... 71.7.0); a value the meter does not send, or no valid telegram
  within `timeout` s, is `DataNotReady`. The read string function gives all sent values as JSON (`%.3f`, so the
  energy keeps its decimals) with `valid`, `telegrams`, `crcErrors`, `ageMs`. A valid telegram is a value change
  (reactive). `invert` true = the optocoupler straight to the pin (pull-up to 3.3 V), false = through an inverting
  stage (BC547 / 74HC14, protects the meter's optocoupler). `Drivers::UART_Port` got `NO_PIN` (receive only port,
  the TX pin is not routed or touched) and `SetRxInvert` (ESP-IDF `uart_set_line_inverse`; Arduino ESP32/ESP8266
  false, logged; pc_sim true). Parser tested on the host (CRC check value, garbage before, long lines, wrong CRC,
  broken telegram); pc_sim builds and creates the device. ESP-IDF build and test on a meter pending.

- GUI extensions (docs/EXTENSIONS.md): every folder in LittleFS `/api/ext/` is an extension, its `main.js` is
  loaded at start (`ext-loader.js`) and registers itself (`DalhalExt.register({id, title, api, requires, init})`),
  normally as a new tab after the built in ones (`#ext-<id>`). The extension gets `ctx` (send, request, onTag, onLog,
  onConnect/onDisconnect, devices, addTab, window, modal, loadCss/loadScript, notify) instead of the internal globals
  of the GUI. Folders starting with `_`/`.` are skipped, never loaded in `/failsafe/`, `?noext` turns them off, a
  throwing or too new extension is reported and skipped. `tabs.js` got `addTab`, `main.js` WebSocket hooks
  (connect, disconnect, log). First extension `extensions/rego600`: the REGO600 front panel of the heat pump unit
  (before a set of `/api/` override files), now as a tab, scaled to the tab width, the device chosen from the
  running cfg, the LCD drawn with CharLCDSim of the 80c552-sim project (the CDN char-lcd library is gone).
  pc_sim answers `/fs?op=list` and serves `/api/` overrides from its directory (extensions can be tested there).
  Tested in pc_sim with headless Edge (tabs, broken/too new/turned off extensions, the LCD with the special
  characters); not tested on the heat pump yet.
- WiFi button in the toolbar (left of GPIO), opens the WiFi window as before; the button row of the Console tab
  (only the WiFi button was there) and `registerToolbarButton` are gone.
- Script extension (`extensions/script`): runtime JavaScript in the GUI against the API (commands, values,
  device log, own WebSockets such as `/uart/<uid>`, files), scripts saved in `/api/ext/script/scripts/`, Stop
  closes the sockets, timers and listeners of the script. The ctx listeners of an extension now return an
  unsubscribe function, and `ext-loader.js` also starts when it is loaded after the page. Tested on esp32dev
  (example script, Stop, save, syntax error) with the extension uploaded only; the new `ext-loader.js` is in
  the firmware at the next build. UART_BRIDGE tested from a script against a USB serial adapter, the messages
  get through (tests the extension and the bridge at the same time).
- An extension whose `requires` is not met (e.g. rego600 without a REGO600 device) gets a greyed out tab with
  the reason at the top of its page, before it got no tab at all and it was not clear why. Tested on esp32dev.
- ESP32-C6-Zero 8 MB: the board is sold under one name with an ESP32-C6FH4 (4 MB) or an ESP32-C6FH8 (8 MB, a
  unit from Electrokit had it, the shop pictures show FH4). New env `waveshare_esp32c6_zero_8mb` (DALHAL and
  recovery, root `idf_`/`recovery_` envs, `sdkconfig.defaults.8mb`, the 8 MB recovery table); the 4 MB env is
  renamed `waveshare_esp32c6_zero_4mb` (no unit runs the old name). The recovery updater and espota refuse an app image built for more
  flash than the chip has (image header vs JEDEC size) at the first block. Pinout guesses the C6-Zero for both
  envs. The 4 MB env is renamed `waveshare_esp32c6_zero_4mb`, no unit ran the old name.
- Full image for the first flash: root envs `full_<board>` for all six boards (`tools/pio_full_image.py`). They
  build recovery and DALHAL and merge bootloader + partition table + empty otadata + recovery + DALHAL into
  `dist/dalhal-full-<board>.bin` (+ `.txt`: contents, flash size, git, the esptool line), offsets and flash settings
  from the builds (`flasher_args.json`, the partition table, both tables must be equal). Upload writes it at 0x0
  over serial (an IP is refused), no erase: WiFi and LittleFS stay; the empty otadata starts the recovery, which
  starts DALHAL at once. Also for flashing without PlatformIO (esptool or a web flasher). The ELF store of
  `pio_save_elf.py` moved to `tools/dalhal_save_elf.py` so the full upload saves both ELFs. `dist/` is in
  .gitignore. Built for all boards and the image checked byte by byte against the builds.
  The upload first stopped on `upload_speed` (PlatformIO type checks the default `""`): defaults are None now.
- New firmware rolled back on a new device: DALHAL confirmed a new image only on network up (STA/Ethernet IP).
  A device without WiFi settings runs its access point, never confirmed, and the next restart (power, saving the
  WiFi settings) went back to the recovery (otadata state ABORTED, seen on the ESP32-C6). The access point start
  (`WiFiConnectionManager`, both places) confirms too now. The recovery's access point: at once when it has no
  WiFi settings and no Ethernet, else after 20 s without an address (was 60 s in every case).
  The ESP32-C6-Zero in question: esptool says `ESP32-C6FH4` (eFuse) but the flash answers 8 MB (0x20/0x4017).
- Access point names with the device: `DALHAL-App-Failsafe-<MAC6>` (no WiFi connection, was `DALHAL-Failsafe`),
  `DALHAL-App-Crashed-<MAC6>` (failsafe mode after a crash, was `Failsafe-Device`), `DALHAL-Recovery-<MAC6>`.
  MAC6 = the last 6 hex digits of the STA MAC in all three (the recovery used the softAP MAC, one higher), the
  same as the format/delete confirm token. The defines are `..._AP_SSID_PREFIX` now.
- InitialCfgGui (WiFi over the USB cable, the primary way for a new device): the scan answer is a BlockStreamer
  block for a while (`start_chunked`, JSON, `end_chunked` tag `wifi/scan`), the page still waited for the old
  `wifi/scanstart`/`wifi/ssid/...` lines and showed no networks. It reads the blocks now (data over several lines,
  ESP-IDF log lines in between skipped), tested in Node with such a stream. ESP32-C3/C6: commands over the built in
  USB port did not reach DALHAL (ESP-IDF reads stdin only from the primary console UART0, USB-Serial/JTAG is the
  secondary one and output only): `Serial` of the ESP-IDF port also reads its receive FIFO (polled, no driver).
  The `.txt` of a full image names InitialCfgGui as the next step. Not built yet.
- Full image upload erased the WiFi settings: the merged file covers the gaps between the parts with 0xFF, and NVS
  (0x9000) lies between the partition table and otadata. The upload writes the parts one by one now (NVS is not
  touched); the one file in `dist/` still erases NVS (a new device), its `.txt` and the docs say so now.
- Recovery: WiFi settings over the serial port (`rc_serial.cpp`), the same commands and answers as DALHAL
  (`wifi/scan` as a BlockStreamer block, `wifi/set_b64/<ssid>:<pass>`), from UART0 and on the C3/C6 from the
  USB-Serial/JTAG port: InitialCfgGui works with both, there is always a way in to set the WiFi. The scan runs
  before the answer is printed (no WiFi log line inside it) and pauses the STA reconnect. base64url tested on the
  PC (the same encoding as DALHAL's scan). InitialCfgGui finds the block markers anywhere in a line (a log line
  cut by a restart came right before `start_chunked` on the C6). Not built yet.

- Files tab: a change updates only the folder it happened in (upload, unzip, new file/folder, rename/move,
  delete) instead of the whole tree; the expanded folders below a renamed/deleted folder follow. Refresh and a new
  visit of the tab still read the whole tree.
- Deleting a folder with its content: `/fs?op=delete&path=/dir&recursive=1&confirm=<last 6 hex digits of the MAC>`,
  POST/DELETE only (as op=format), both backends (`FS_Json::RemoveRecursive`, `MacSuffix`, `ConfirmOk`, the format
  of ESP-IDF uses the same check now). The Files tab deletes an empty folder as before and asks for the MAC digits
  (from system/info) for a folder with content. Built and tested on esp32dev (ESP-IDF); the Arduino variant is not built.

### Fixed
- `REGO600::PrintTo` ended its `items` array with `}`: `hal/config/list` was invalid JSON with a REGO600.

### Changed
- `UART_BRIDGE` without `std::string`/`std::vector`: the uid is `Device::uid` (no own copy, the WebSocket path is
  compared as a `HAL_UID`), the clients are fixed arrays (`DALHAL_UART_BRIDGE_MAX_CLIENTS` 8, also the schema limit of
  `maxClients`), the bridges a linked list, the text answers are written into a stack buffer with `snprintf`. A
  received WebSocket frame is one `malloc`/`free`. ESP-IDF build and hardware test still pending.

## 2026-12-08

### Added
- Boot display, step 2 of the system config (docs/SYSTEM_CONFIG.md "Boot display"): `/sys/cfg.json` item
  `BootDisplay`, an SSD1306 on I2C, own pins (`sda`, `scl`, `bus`, `freq`; temporary, reserved DYNAMIC only while the
  file is validated) or `sys` (an `I2C` item), `addr`, `height` 32|64, `onBootEnd` keep|clear|off (default keep).
  Created right after the buses so it also shows what SD/W5500 log. It shows "DALHAL booting", "network
  connecting", the IP (the Up event comes inside `Network::Begin`, which waits up to 8 s), "loading hal cfg", every
  warning/error logged meanwhile (new `GlobalLogger.onEntry` hook) and "hal cfg ok, N devices". Right before the
  devices of `/hal/cfg.json` are created (new `DeviceManager::BeforeCreateDevices` hook) it lets go: the Adafruit
  object is deleted without sending anything, its own port is closed and the pins tri-stated, the panel keeps the
  text. With a missing/invalid `/hal/cfg.json` it stays and shows the errors. `DALHAL::BootDisplay::Print` is a
  no-op without one (and on other platforms). Built and tested on hardware by the user: works.
- `UART_BRIDGE` (the TCP2UART and WEBSOCKET2UART of TODO.txt in one device, ESP-IDF): a UART port reachable
  from the network. `{"type":"UART_BRIDGE","uid":"ser","uart":2,"rxpin":32,"txpin":33,"baud":115200,
  "tcpPort":2323,"ws":true,"maxClients":4}`. Raw TCP on `tcpPort` (0 = off, as ser2net, TCP_NODELAY) and/or a
  WebSocket `ws://<ip>/uart/<uid>` (one route `/uart/*` on the port 80 server): binary frames are the raw data both
  ways, text frames are commands answered with JSON (`status`, `baud <n>` until restart/cfg reload, `discard`,
  `help`). Several clients (TCP + WebSocket, at most `maxClients`): the UART data goes to all, all may send; a TCP
  client that can not take the data at once loses it (counted, `dropped`). A closed WebSocket session is removed by
  its session context (`free_ctx`), a cfg reload closes the clients and the port. `Drivers::UART_Port` got
  `Open(..., rxBufferSize, txBufferSize)` (the bridge: 4 KB / 2 KB, a client write returns at once) and
  `SetBaud` (ESP-IDF; Arduino returns false). pc_sim builds (the device is ESP-IDF only); ESP-IDF build and
  hardware test pending.

### Build and tooling
- Upload guard against the wrong device (an esp32dev build was uploaded to the heat pump unit, a WROVER, by
  choosing the wrong IP): `tools/dalhal_target_check.py` asks the device for `system/info` over the WebSocket API
  (a minimal client, no package needed) before an OTA upload and refuses it when its build env is not the env being
  uploaded, before anything is built. The message names the device (env, chip, MAC, version). Called by
  `pio_subproject.py` (root envs `idf_*`, `recovery_*`) and by the pre-script `pio_target_check.py` of
  `targets/esp-idf` and `targets/recovery` (direct runs). Also a plain build is checked when the env has an IP as
  `upload_port` (the port chosen in the VS Code status bar is only given to the upload). The recovery updater
  answering (no env known) and a device that does not answer at all (offline, 3 s timeout) pass with a warning, so a
  build is never blocked by an unreachable device; an old firmware without a build env is refused. Serial ports are
  not checked. Skip with the
  environment variable `DALHAL_SKIP_TARGET_CHECK=1` (a board that moves to another env on purpose). Tested against
  .29: env esp32dev passes, esp32wroverIE_F8R8 is refused.

## 2026-12-06

### Added
- GPIO list / Pinout windows: function filter. With "all functions" the legend under the list / drawing has a
  checkbox per function kind (ADC, touch, UART, SPI, ... and "other"), all checked by default, plus "all" / "none";
  only the functions of the checked kinds are shown at the pins, a pin without one shows none (the drawing then shows
  only the user, not the hardware signal, which may be a filtered out function). One setting for both windows,
  remembered by the browser (`funcHide`: the hidden kinds, so kinds added later are shown). The legend lists every
  kind of the chip / board, also the hidden ones. Tested with headless Edge against pc_sim (live files).

### Fixed
- HASS feedback on a device (esp32dev .29, no relay connected): the latching relay reports "motion timeout, no set
  feedback within 1000 ms" for every command, and no "could not send the command answer" error is logged. The
  attributes are only visible in the entity dialog of HASS (Attributes), not on dashboards, hence the feedback
  entity below.
- HomeAssistant feedback entity: every switch / number / button also sends the discovery of a sensor
  "<name> feedback" (hass_uid `<hass_uid>_fb`, same HASS device, `HA_DeviceDiscovery::SendFeedbackDiscovery`) whose
  state is "<result>: <message>" of the last command (read from the attr topic of the command entity, max 255
  characters), the attributes too, `force_update` so the same answer again still updates. It can be put on a
  dashboard next to the control. The attr topic is now retained (the last answer is shown after a restart of HASS).
  The discovery extras of the command entity are not copied (device_class etc. do not fit a sensor); a renamed
  entity (`hass_prev_uid`) also moves its feedback sensor. The config cleanup keeps `<hass_uid>_fb` while its command
  entity exists (`HA_DeviceEntity::hasFeedbackEntity`), removes it with the entity. Tested with pc_sim against the
  local mosquitto: the four sensors are sent and stay after the cleanup, ON / PRESS / unknown payload answered
  ("ok: done (the target gives no feedback)", "warning: birel: already set ...", "error: unknown command ...").
- HomeAssistant switch / number / button: a command from HASS was answered with the commanded state at once
  (the write to the target only starts a latching relay or actuator), so HASS showed ON while the relay never moved
  (heat pump unit: hot water all day with wrong feedback configuration). Now the entity follows the target: it
  subscribes to the target's `StateChange` event (in `begin()`, `HA_DeviceEntity::FeedbackSetup`) and publishes the
  state read from the target when it changes; targets without `StateChange` work as before (commanded state).
  Every command gets an answer on a new `json_attributes_topic` (`dalhal/<device>/<hass_uid>/attr`, added to the
  discovery of switch, number, button): `{"result":"ok|info|warning|error","message":...,"command":...}`. The message
  is the report of the target ("set reached after 85 ms", "already at set, nothing driven ...", "motion timeout ..."),
  the result code of a refused write, or "no answer from the target" after `DALHAL_HA_FEEDBACK_TIMEOUT_MS` (15 s,
  longer than the target timeouts so their explanation comes first). A switch that bounces back in HASS therefore
  always has an explanation; none at all means the DALHAL device itself did not answer. Only the entity that sent
  the command answers (no cross-talk between entities on the same target). Unknown payloads and missing targets are
  answered too; a number without a value no longer publishes `null`.
- `DeviceReports` (`Core/Types/DALHAL_DeviceReport`): the last report (level + text) per device with a sequence
  number; `LatchingRelay` and `Actuator` post their `Report()` there (also log + WebSocket as before), cleared on cfg
  reload. `CachedDeviceAccess::GetDevice()`; its constructor now also clears `device` and `writeFromHalValueFunc`.
- Tested with pc_sim against a local mosquitto (test cfg without credentials, the user's cfg untouched): switch ON
  with the relay refusing ("already set"), unknown payload, button press, switch on a target without feedback, number
  refused by the target and not a number. The StateChange path (relay reaching its position) needs real GPIO (the
  simulator has no GPIO backend, its relay never drives): to test on a device.

## 2026-12-05

### Added
- GPIO / pinout window (`pinout.js`, `css/pinout.css`, button "📌 GPIO" in the toolbar, on every tab): a free
  floating `Modal` (modal.js, as the REGO600 panel) with the GPIOs of the chip from `hal/meta/gpio` (what each pin
  can do, the dedicated hardware signal, boot/UART0/JTAG notes, reserved pins struck through, pins locked by
  `/sys/cfg.json`, and the items of the file open in the Config/System tab that use it: `ConfigTab.pinUsage()`), an
  "only free" filter, and a pinout picture of the board chosen from a list (DevKitC V4, XIAO ESP32C3 front/back,
  Waveshare C3-Zero, C6-Zero: the vendors' pictures, loaded from the internet, the URLs checked) or any URL (also a
  file on the device). The choice is remembered by the browser, without one the board is guessed from the build env
  (`system/info`). Tested with headless Edge against .29 (not flashed yet: the device's index.html has no button).
- Pinout window: drawn boards. A board can be described by its header order (`"silk:gpio"` per side) and is then
  drawn as SVG with the live state of every pin (free, used in the cfg, locked by /sys/cfg.json, boot/UART0,
  reserved, power/GND), the hardware signal and the user next to it, all details on hover; generated from facts, so
  it is not a copy of a vendor picture and works offline. First drawn board: ESP32 DEVKIT V1, 30 pins (DOIT type,
  the user's esp32dev boards, e.g. the .29 unit; its pin order differs from the DevKitC picture), guessed for the
  `esp32dev` env. Tested with headless Edge against .29.
- Pinout window: drawn boards for all targets and the raw modules: ESP32-DevKitC V4 (38 pins, WROOM or WROVER),
  Seeed XIAO ESP32C3, Waveshare ESP32-C3-Zero, ESP32-C6-Zero (with its 7 pads on the underside), and the modules
  ESP32-WROOM-32E/32UE, ESP32-WROOM-32 (old, flash pins out) and ESP32-WROVER-E/IE (pins 1-14 left, 15-24 bottom,
  38-25 right; GPIO16/17 NC on WROVER) for own boards. The drawing got a bottom row and underside pads. Pin orders
  checked against the Espressif DevKitC V4 header tables and the WROOM-32/32E/WROVER-E datasheet pin tables,
  Seeed's and Waveshare's pinouts. Guess per env: esp32dev -> DEVKIT V1, esp32wroverIE_F8R8 -> WROVER-E module,
  the C3/C6 envs -> their boards; the vendor pictures stay in the list ("picture: ...").
- GPIO list and Pinout windows: checkbox "all functions" (remembered per window) shows every function of each pin
  for ESP32, ESP32-C3 and ESP32-C6: the IO MUX functions (F0, F1, ...: U0TXD, HSPIQ, SD_DATA2, EMAC_TXD3, FSPICLK,
  MTMS ...), ADC/DAC/touch channels, RTC_GPIO / LP_GPIO, XTAL_32K, SENSOR_VP/VN, USB_D-/D+ and the C6 LP UART/I2C.
  The list gets a column, the drawing the full list beside each pin (after the user in brackets) and gets wider; the
  tooltip always has it. The data (`www/pinfuncs.js`, `PIN_FUNCS` + `pinFunctions(variant, gpio)`) is generated by
  `tools/gen_pinfuncs.py` from the ESP-IDF 5.5.0 soc headers (`io_mux_reg.h`, `adc/dac/touch_sensor/rtc_io_channel.h`)
  plus the analog pins the headers do not list, checked against the Espressif chip datasheets; a new chip is one
  name in the script. The GPIO matrix routing (any signal on any pin) is not listed. Tested with headless Edge
  against .29 (DEVKIT V1 and WROOM-32E drawings, the list).
- GPIO list / Pinout "all functions": every function name in the color of its kind (ADC, DAC, touch, RTC/LP GPIO,
  LP UART/I2C, UART, SPI, SD/SDIO, EMAC, JTAG, USB, clock/32k crystal, analog sensor, flash supply) with a legend of
  the kinds shown; one table `FUNC_COLORS` (legend text, color, regex) at the top of `pinout.js`, next to the
  separators. Tested with headless Edge against pc_sim (live). Checkbox "colors as background" (both windows, one
  setting): the color as background with white text (labels in the list/legend, a rounded rect behind each name in
  the drawing, measured with getBBox, rotated with the bottom row).
- VS Code tasks for pc_sim (`.vscode/tasks.json`, Terminal > Run Task): "pc_sim: run (live)", "pc_sim: run
  (embedded)", "pc_sim: build + run (live)", "pc_sim: stop"; each run stops a running simulator first, working
  directory pc_simulation. A pio build of pc_sim/pc_sim_debug stops the running simulator when it starts (every
  build, also without a new link; not idedata/clean; `tools/pio_native.py`, only the process with the exe path of
  the env; Windows locks a running exe).
- pc_sim GUI live mode, chosen by start argument (pio `pc_sim` env and CMake build): `--www=live` (default) serves
  `FrontendFiles/www` straight from disk (`DALHAL_PC_WWW_DIR` in `pc_simulation/CMakeLists.txt`, else found by walking
  up from the working directory and from the exe's directory, e.g. .pio/build/pc_sim), `--www=embedded` only the embedded files as on the device,
  `--www=<dir>` another www directory; `--` options do not count as the one shot test argument; printed at start;
  `Cache-Control: no-store`, MIME type by extension, also new files), the embedded
  files only when a file is not there. GUI work: start `test.exe`, open `http://127.0.0.1:82/`, edit, F5; no rebuild
  and no flashing. The GPIO windows work against the sim (it uses the esp32dev pin table, `pinFunctions` maps the
  chip name "PC" to ESP32). Tested with headless Edge.

### Changed
- `RELAY_LATCHING`: a drive request that does nothing because the target counts as reached (feedback pin active,
  or the latched location from an earlier interrupt) logs a warning with the feedback pin level, its active level
  and the latched location (`LatchingRelay::logAlreadyThere`); a reached position logs how long the coil was
  driven (0-1 ms: the feedback interrupt came at once, not from the relay). Diagnosis for the heat pump unit,
  where the relay changes only once per cfg load without a timeout. `setup()` drives to reset only when it is not
  already reset (no warning on every cfg load). Built (esp32wroverIE_F8R8), not tested on the device.
- `ActiveHigh` of the input pins of `ACTUATOR` (MinEndStop/MaxEndStop) and `RELAY_LATCHING` (ResetState/SetState)
  defaults to true now (was false): "active" means high, a pin that is active when low sets `"ActiveHigh": false`.
  A cfg that relied on the old default without the field is inverted now. Also: the active levels were not
  initialised in the classes, and a not connected feedback/end stop pin (read as 0) counted as active with an active
  low level, so the relay/actuator saw its target as reached and did nothing; an NC pin is never active now.
- `ACTUATOR` and `RELAY_LATCHING` send their errors, warnings and the reached positions to the WebSocket clients as
  well (Console tab, "Actuator error: ...", "LatchingRelay warning: ..."), not only to the log: motion timeout
  (which direction, the timeout), "already ..., nothing driven" (pin level, active level, latched location), the
  interrupt that did not stop the drive, "... reached after N ms", a write that is not 0/1. `ACTUATOR` got the same
  "already at min/max" report as the relay.
- Typed WebSocket messages (`src/DALHAL/API/WebSocket/DALHAL_WebSocketEvent.h/.cpp`, every backend, on top of
  `WebSocketAPI::Broadcast`): `WebSocketEvent::Info/Warn/Error(source, msg)` sends
  `{"type":"log","level":...,"source":...,"msg":...}` (JSON escaped); the Console log shows it as one colored line
  "[warn] LatchingRelay: ..." (`logEvent` in log-helpers.js, styles in main.css). Used by `ACTUATOR`,
  `RELAY_LATCHING`, the REGO600 error report, `ThingSpeak` (post failed + http code, never the URL with its key) and
  `BUTTON` (was a chunked "log entry" text). Tested in the GUI with headless Edge (simulated events).

### Fixed
- pc_sim did not build: the `Adafruit_SSD1306` stub lacked the 4th `begin` parameter (`periphBegin`) that the SSD1306
  SPI mode uses; added as in the real library.
- `hal/write/value` closed its JSON object twice on success (`{"info":"Value written","value":1}}`): the Console
  showed "(chunk parse error)". `hal/read/value` wrote `"hex"` unquoted (`"hex":0000001A`), invalid JSON for every
  UINT value.
- `targets/esp-idf`: a new or removed source file no longer needs a clean. PlatformIO runs CMake again only when the
  project/main CMakeLists.txt, sdkconfig(.defaults), dependencies.lock or the framework changed, so the globbed
  source list of the dalhal component stayed old ("undefined reference" to a new .cpp). Pre-script
  `tools/idf_srcwatch.py` keeps a hash of the .cpp/.c/.S list under src/ and ports/ in the build folder and removes
  CMakeCache.txt when it changed: CMake configures again (seconds), only the new file is compiled.
- The GPIOs used by the loaded /hal/cfg.json were never shown as used in the pinout window (list and drawing) unless
  the Config tab had the file loaded: `DeviceManager::ParseJSON` clears the pin reservations of the validation
  before it creates the devices, so the device did not know them any more. `GPIO_manager` now records the item of
  each reservation (`SetReserveOwner`, set per item in `ValidateArrayOfRegistryItems`, uid paths such as "i2c:oled")
  and keeps a snapshot of the loaded cfg (`SnapshotCfgUse`, cleared with the devices); `hal/meta/gpio` sends it as
  `"used": {"pin": "uid path"}`. The window shows the running cfg from it, or the editor's file (also unsaved
  changes) when the Config/System tab has one loaded. Built (esp32wroverIE_F8R8), not tested on a device.
- Windows: `appwindow.js`, the author's AppWindow from WebScope (movable, resizable from every edge and corner,
  z-order on click, minimize), trimmed (no taskbar/factories) and extended with id/width/height/x/y and
  `persistKey` (size and place remembered by the browser). `Modal` (modal.js) is now a thin subclass with the same
  API, so the WiFi dialog and the Config tab's choice dialogs use it unchanged; the chrome (modal.css) uses the theme
  colors of main.css (dark mode too). The pinout window became two windows with their own toolbar buttons and
  sizes: "📋 GPIO" (the list) and "📌 Pinout" (drawing or picture); the drawing (SVG, viewBox) and the pictures scale
  with the window. Tested with headless Edge against .29 (the drawing grew with the window).
- Pinout drawing: the texts outside and inside the board were not level with their pins (different font sizes on
  one fixed baseline offset). Each pin is now a group placed at the pin (translate) with every text relative to it
  and vertically centered (dominant-baseline central), so they stay in line (measured: at most 0.5 px off); the
  outside texts are further from the board edge (~12 px).

## 2026-12-03

### Added
- `tools/pio_save_elf.py` (post: script of targets/esp-idf and targets/recovery). After every successful upload
  it saves the ELF, so a coredump of a device can be decoded with exactly the ELF that ran on it. The path is
  `secrets/flashed/<ip or COM port>/<project>_<env>_<time>_<sha8>.elf`, and `flashed.log` gets time, env,
  ELF sha256 and git commit. Each build is stored once in `secrets/flashed/_elf/` (~30 MB), and the device files
  are hard links to it. The 5 newest per project/env and device are kept, and unused builds are removed.
  The sha8 is the start of `app_elf_sha256`, which the coredump also has. secrets/ is in .gitignore.
- Recovery migration patches the flash size in the bootloader header when it is smaller than the chip and the
  new table (an Arduino bootloader built for 4 MB on an 8 MB WROVER). This is what `esptool --flash_size` does:
  the size nibble of header byte 3 is changed and the appended SHA256 is computed again (the checksum covers
  only the segment data). The hash of the old bootloader is checked first. Only the two changed sectors
  (0x1000 and the one with the hash) are written and read back. If a write fails, the original is written back.
  Before this, the migration only rolled back (2026-12-02), as on the greenhouse unit .28 (WROVER,
  `recovery_esp32wroverIE_F8R8`), which came back with its old DALHAL. A power loss in the ~100 ms between
  erase and write of those sectors leaves no bootloader, and then the bootloader must be flashed over serial.
  Not done with secure boot or flash encryption. The parse and hash logic was checked against an Arduino 2.0.17
  bootloader and the IDF bootloader (Python). Tested on .28: the recovery went in over OTA (from the old Arduino
  DALHAL) and then DALHAL, with no problems.
- Recovery migration, the chip size: if the chip does not report its size in the JEDEC id, the size of the
  recovery build is used (as a serial flash of that build would). In both cases a read test then checks the
  size the table needs. A chip ignores the address bits above its size, so a smaller chip mirrors: on a 4 MB chip
  0x401000 reads the same as 0x1000. The bootloader sector and the partition table sector are compared with the
  same offsets plus half that size, and if both match, the chip is smaller. The test only reads. The mirroring was
  checked on esp32dev (XMC, JEDEC 20 4016, 4 MB) with esptool: 0x401000/0x801000 = 0x1000, 0x408000/0xC08000 =
  0x8000, while 0x201000 (inside the chip) differs.
  Too small or unknown now rolls back to the previous DALHAL (before, the recovery stayed in the old app slot
  without migrating).
- System Info → Chip shows two flash sizes: `flash (chip)` is read from the chip itself (JEDEC id,
  `esp_flash_get_physical_size`), and `flash (header)` is the size in the firmware's image header (the size it is
  built for, `esp_flash_get_size`). They differ for a 4 MB build on an 8 MB chip. In system/info these are
  `flash_size` (now the chip; before, it was the header) and `flash_size_header`. `Platform::FlashSizeHeader()`
  was added (ESP8266: `ESP.getFlashChipSize()`).

### Fixed
- Cfg editor: pins with the UART0 (`UARTFLASH`) or `JTAG` flag could not be chosen, they were treated like
  `Reserved`. They are usable: on the C3/C6 the console and JTAG are on USB (xiao C3: GPIO 4-7, 20, 21; a manual
  cfg with them worked). They are now warnings (`⚠ UART0`, `⚠ JTAG` in the pin list), only `Reserved` blocks.
- HA switch/button: a command from Home Assistant crashed the device (null pointer, `CachedDeviceAccess::
  WriteSimple(this=0x0)` from `HA_Switch::ha_apply`, coredump of the henhouse xiao C3 on 2026-12-03) when the
  `target` of the entity was not found when the cfg was loaded: an unknown uid, or a device later in the cfg
  (a target is looked up when the entity is created, only devices earlier in the array exist then). It now logs an
  error and returns `DeviceNotFound`. HA_Number already checked this.
- Cfg editor, load order: the firmware creates the top level items in array order and looks a reference up when
  it creates the item that has it. So a used device must come earlier in the file (the firmware is unchanged).
  When saving and applying, the editor now moves used devices up, before the items that use them. The order is
  stable: else nothing moves. The status line says what moved, and before the save the problem list warns about
  each such reference. Errors are: a reference into its own top level item (for example a button in a CONTAINER
  whose `on_press` points to a sibling: that top level item is not in the device list while it is created), and
  circular references (no order works). The references are every `StringUID_Path` (not those into
  /sys/cfg.json), with `#function` and `[..]` operands, in inline objects as well, plus `on_press` of BUTTON
  (a plain string in the schema). The henhouse cfg had `btn` (on_press `omlet`) before `omlet`, so the button
  did nothing. The logic was tested in node with that cfg, a cycle, a self reference and a chain.
  A new top level item is now added in the same spirit. A device that others can use goes before the first item
  whose type can refer to devices (HOMEASSISTANT, BUTTON, a display, a CONTAINER, ...). An item whose type can
  refer goes to the end. So the file reads as devices first, then their users. Whether a type can refer is read
  from the schema, including its child types.

## 2026-12-02

### Added
- System Info → Firmware shows the recovery updater in factory: version, build date/time and ESP-IDF version from
  its app description (`"recovery"` in system/info). The recovery's app version is now `RECOVERY_VERSION` of
  `main/rc_version.h` (`PROJECT_VER` in its CMakeLists.txt), not `git describe`.
- Faster recovery updates. The app is written with `esp_partition_write` and erased 64 KB ahead (block erase)
  instead of `esp_ota_write` 4 KB sector erases. `End()` verifies it with `esp_image_verify` before it is booted. The
  espota receiver answers each chunk before it writes it (the next chunk travels during the flash write) and uses
  `TCP_NODELAY`. Not measured on hardware yet.
- LittleFS raw backup and format (ESP-IDF), in System Info → LittleFS. `/fs?op=raw` streams the whole partition
  as it is on flash, mounted or not, as `littlefs_<last 6 hex digits of the MAC>.bin`. A filesystem that does not
  mount can be unpacked on a PC (`mklittlefs -u`) and written back with the recovery or esptool.
  `POST /fs?op=format&confirm=<last 6 hex digits of the MAC>` formats it. The MAC suffix stops a link, a crawler or
  a request to the wrong device, and the user types it in the dialog. The format button downloads the raw backup
  first and formats only when it is complete (or after a second question when the backup fails). LittleFS is still
  never formatted automatically. The Files tab says where to go when littlefs is not mounted. Not tested on
  hardware yet.

### Fixed
- The build date/time of the app description (System Info → recovery, the recovery's /info) stayed at an old build.
  It is `__DATE__`/`__TIME__` of ESP-IDF's `esp_app_desc.c`, which is only compiled again when its component is
  rebuilt. `tools/pio_app_desc_time.py` (pre script in targets/recovery and targets/esp-idf) removes its object file,
  so it is compiled on every build.
- Switching to an `idf_*` / `recovery_*` env in VS Code took about 2 minutes. The IDE asks for IntelliSense data
  (`pio run -t __idedata`), and `tools/pio_subproject.py` answered it with a full build of the sub project. It now
  runs `__idedata` in the sub project (CMake configure only) and copies its `idedata.json`, so the root env also gets
  the real ESP-IDF include paths. Measured: 6 s for `recovery_esp32dev`, 166 of 169 includes from ESP-IDF.
- Slow OTA through the recovery. The recovery kept the ESP-IDF default WiFi modem sleep (DALHAL turns it off).
  espota waits for an answer after every 1 KB chunk, and with modem sleep each one could wait for a DTIM beacon. The
  recovery now sets `WIFI_PS_NONE`. Also, DALHAL hands the invitation to the recovery without answering it, so
  espota.py waited its full `--timeout` (10 s) before it tried again. `tools/pio_espota_timeout.py` (a post script in
  targets/esp-idf and targets/recovery) passes `--timeout 3`. Not measured on hardware yet.
- Recovery migration bricked a WROVER (.30, 8 MB chip). Its Arduino bootloader was built for 4 MB, and an IDF
  bootloader refuses a partition table with a partition past the flash size in its own header, so it looped in
  `SW_RESET`. The migration with the 8 MB recovery itself went through (new table, factory byte-equal to the build).
  The migration checked only the physical flash size. Now it also reads the bootloader header
  (`CONFIG_BOOTLOADER_OFFSET_IN_FLASH`), and when the table does not fit it changes nothing and rolls back to the
  DALHAL that uploaded it (`esp_ota_mark_app_invalid_rollback_and_reboot`). Not tested on hardware yet.
- Recovery: uploading `recovery.bin` to a device that already has the recovery layout would loop the device.
  DALHAL hands the upload to the recovery, which writes it to the app slot. The recovery there saw a valid app
  (itself), set it as the boot partition and restarted, again and again, before any network. Found while looking
  for the .30 fault, but it was not the cause there. Now
  `Update::AppValid` refuses an app slot image with the recovery's own project name. A recovery that runs from the
  app slot under the new table copies itself to factory, erases otadata and restarts, so this upload is now a
  recovery update over the network. Not tested on hardware yet.
- `tools/pio_subproject.py` passes the upload port chosen in the VS Code status bar on to the sub project
  (`$UPLOAD_PORT`, it read only `upload_port` of the ini). An upload without a port is refused, where before the sub
  project autodetected a serial port (it flashed the esp32dev on COM4 instead of the device at an IP).

## 2026-12-01

### Added
- Recovery: OTA migration from the old two-OTA layout, so no serial flashing is needed (`main/rc_migrate.cpp`). The
  partition table of the build is embedded (`gen_esp32part.py` on the build's CSV in `main/CMakeLists.txt`). When the
  table on flash has other entries, the recovery checks the flash size, copies itself from old app1 to the factory
  address (old app0) and restarts there if needed, then erases otadata, writes and verifies the table and restarts
  into factory. DALHAL uploads `recovery.bin` with its normal OTA. `CONFIG_SPI_FLASH_DANGEROUS_WRITE_ALLOWED=y` is set
  in all recovery sdkconfigs. The table is made while CMake configures, as a C header (`rc_ptable.h`): the PlatformIO
  espidf builder does not run custom commands, so `target_add_binary_data` of a generated file does not build there.
  - Tested on esp32dev on 2026-12-02 with the old 4 MB table written over serial. With recovery in old app0 and empty
    otadata, the table was rewritten, factory started and DALHAL came up with WiFi, Ethernet and `/sys/cfg.json`. With
    recovery in old app1 and otadata on ota_1, it copied itself to 0x10000, restarted, rewrote the table and started
    factory. The table on flash was then byte-equal to the built one.
  - The real field path was also tested on 2026-12-02. An Arduino 2.0.17 DALHAL (env esp32dev of dde3269, with the Arduino
    IDF 4.4 bootloader and the old table) was flashed over serial, and `recovery.bin` was uploaded with ArduinoOTA (espota).
    It landed in app1, migrated, and the recovery came up. ESP-IDF DALHAL uploaded to it started and confirmed itself
    (rollback works with the old bootloader).
- Recovery (`targets/recovery`): `POST /wifi` and a "Save WiFi" form on its page. The body is
  `<ssid b64url>:<pass b64url>`, the same format as DALHAL's `wifi/set_b64`, so every character works.
  The settings are written to the esp_wifi NVS place DALHAL reads them from (only here the recovery writes
  them) and it connects at once. Needs the OTA password when one is set. For a unit whose WiFi settings are
  gone: connect to the `DALHAL-Recovery-xxxxxx` access point, save the WiFi, then upload or boot DALHAL.
- Typed references in the cfg schema: `SchemaStringUID_Path` got an optional `refType` (the item type the path
  must point to, exported as `"refType"`) and the gui flag `Gui::Dropdown` (bit 7). The Config tab shows such a
  field as a list of the items of that type in the file (`Dropdown`), else as autocomplete with only those items,
  and reports a uid that is missing or of another type as an error ("\"eth\" is a W5500, it must be a SPI").
  Used in `/sys/cfg.json` for `bus` of W5500 and `spi` of SD_SPI.
- Instance limits in the registries: `Registry::Item` got `maxCount` (how many enabled items of the type one array
  may have, 0 = any) and `countGroup` (types that share the limit). `ValidateArrayOfRegistryItems` refuses more
  ("2 items of SD, at most 1"), the schema export has them in a new top level `"limits"`, the Config tab reports
  them and does not add or duplicate beyond them. System registry: `SPI` as many as the chip has buses (ESP32 2,
  C3/C6 1), `SD_SDMMC` + `SD_SPI` together 1 (group "SD"), `W5500` 1. The system registry ends with
  `Registry::TerminatorItem` (Arduino ESP32-C3 has none of these types, an empty array does not compile).
- The SD item of `/sys/cfg.json` is two types now: `SD_SDMMC` (`width`, `pullup`; ESP32 only) and `SD_SPI` (`spi`,
  `cs`, `khz`; ESP-IDF), so each form shows and requires only its own fields (the schema modes select by the
  fields that are there, not by a value). `auto` is gone: without an SD item the autodetect runs, as before.
  - Tested on esp32dev: a file with two W5500 and both SD types gives both limit errors and the board defaults;
    in the editor W5500 and SD_SDMMC (after SD_SPI) are not added, SPI duplicates once, a wrong reference is an
    error, the W5500 bus list offers `spi0`; nothing kept (the good file restored, the editor reloaded).

- Pop-up notifications in the frontend (`notify.js`, `css/notify.css`), as `RED.notify` of Node-RED:
  `notify(msg, type, { fixed, sticky, timeout, onClose })`, types info/success/warning/error, top centre;
  info/success/warning close themselves, an error stays until it or anything else on the page is clicked, a
  click closes one, at most 5 at a time; plain text only (never html). Every message is also written to the
  Console tab log with time and type (`[09:59:35 warning] ...`), so it can be read and copied later.
  The Config tab shows a refused action as a pop-up and in its status bar, e.g. an item that is not added or
  duplicated because of an instance limit, with a clearer text: "SD_SDMMC not added: this firmware supports at most 1 SD item (SD_SDMMC or SD_SPI) here. Already there:
  \"sd_spi1\"". The firmware log says the same ("too many items: 2 SD items (SD_SDMMC/SD_SPI), this firmware
  supports at most 1"): a limit is what the hardware has (SDMMC port, SPI buses) or what the driver supports
  (one mounted card, one W5500 link), not only hardware.
- Config tab: a required reference field (`StringUID_Path` with `refType`) that is empty is an error ("choose a
  SPI"), a new item gets the first item of that type (usually the only SPI bus).
  - Tested on esp32dev with headless Edge: the refusal in pop-up, status bar and Console log, the warning closed
    by itself, an error stayed until the next click on the page, the new SD_SPI has `spi0`, an emptied `spi` is an
    error; nothing saved.

- Config tab status bar: an error has a red round icon with a cross, a red bold text and a red line above the
  bar, a warning a yellow "!" and a yellow text (it was a 6 px dot and grey text, an error went unnoticed).

- System tab: `/sys/cfg.json` has its own main tab (instead of the file selector of the Config tab), the same
  editor page (`tabs.js`: a tab can show another tab's page, `config.js` is loaded once). Both files keep their
  state, also unsaved changes and the selected item, when the other tab is shown; a tab with unsaved changes gets
  a red dot. The files are checked against each other with the state in the editor: in `/hal/cfg.json` a pin of
  `/sys/cfg.json` is an error, also when it is not saved yet ("GPIO 32 is locked at boot by W5500 \"eth\", not
  saved yet"), in `/sys/cfg.json` a pin that `/hal/cfg.json` uses is a warning ("that device would not start");
  `/sys/cfg.json` is loaded in the background for that. Saving `/hal/cfg.json` while `/sys/cfg.json` has
  unsaved changes opens a dialog: "Save both" (apply: "Save both + restart", the device can only check the DALHAL
  config against the new system config after a restart) or Cancel. Deep links `#system=uid` as `#config=uid`.
  - Tested on esp32dev with headless Edge: both checks with unsaved values, the red dot, the dialog (Cancel),
    the System tab still had its change after the Config tab was shown; nothing saved (same md5 of both files).
    Not tested on the device: "Save both" itself (it would rewrite /hal/cfg.json).

- System buses for `/hal/cfg.json` (steps 1-3): `/sys/cfg.json` got the type `I2C` (`bus`, `sda`, `scl`, `freq`;
  one per port: ESP32 2, C3/C6 1). The `I2C` node of `/hal/cfg.json` has two modes now: "own pins"
  (`sckpin`/`sdapin`, as before) and "system bus" (`"sys": <uid of an I2C item of /sys/cfg.json>`, then no
  `freq`/`busindex`, no pins reserved, the bus is borrowed and never deleted by the node, `I2C_Master::ownsBus`).
  Choosing a system bus is the opt-in to share it (a first version had a `"shared"` flag on the system bus as well,
  removed again: it only added a step). `SchemaStringUID_Path` got `refFile` ("sys", exported as `"refFile"`): the
  Config tab lists the buses of the System tab (also unsaved) and reports an empty, missing or wrong bus. The firmware
  checks the same when the node is created (`FindSystemI2CBus`); on ESP8266 the system mode is an error (no system
  config).
  - Tested on esp32dev: the I2C node of /hal/cfg.json switched to the system bus `i2c1` (21/22) in the Config and
    System tabs with "Save both + restart" (by the user): the node reports `"bus":"system (/sys/cfg.json)"`, its
    SSD1306 and PCF8574 are created, 21/22 are locked by "I2C bus"; the own pins mode loads as before; the editor
    cases tested with headless Edge (nothing saved). Not built: Arduino envs.
- SPI node for `/hal/cfg.json` (step 4, ESP32 family): type `SPI` with the modes "own pins" (`sck`, `mosi`,
  `miso` optional, `busindex`) and "system bus" (`"sys": <uid of a SPI item of /sys/cfg.json>`, ESP-IDF), its
  devices in `items` (registry `ROOT.SPI_Master`). First device: `SSD1306` in SPI mode (`Display_SSD1306_SPI`: `cs`,
  `dc`, `rst` optional, `mhz` 1-10 default 8, the same elements as on I2C). ESP-IDF: `ports/esp-idf/SPI` is a real
  `SPIClass` now (one `spi_master` device without hardware CS on a bus of `Drivers::SPI_Bus`, transactions take the
  bus, `SPI_HAS_TRANSACTION`), `Drivers::SPI_Bus::Close` with a user count (a shared system bus stays open).
  - Tested on esp32dev: builds and boots, the schema of the device has the SPI node and its SSD1306. Not tested
    yet: a display on SPI (hardware). Not built: Arduino envs.
- Minimal ESP8266 build `esp01_1m_minimal` (1 MB smart plugs, `eagle.flash.1m64.ld`): build flag `DALHAL_MINIMAL`
  (only DIN, DOUT, BUTTON, HOMEASSISTANT in the registry, no script engine: `hal/scripts/...` commands and
  `ScriptEngine` calls are left out, `build_src_filter` does not compile `DALHAL/ScriptEngine/` and
  `DALHAL/Devices/Script/`; no boot display `USE_DISPLAY`, which ran `Wire.begin(4, 5)`, often relay/button pins on a
  plug) and `DALHAL_NO_EMBEDDED_FRONTEND` (no GUI files in the firmware, -65 KB). Size 532 844 bytes (esp12e with
  everything: 722 KB). Plain OTA on 1 MB needs <= ~470 KB, the Arduino ESP8266 platform alone (SDK, core, lwIP,
  AsyncWebServer) is ~340 KB: a 1 MB plug needs an updater slot as well (planned, after the ESP32 one).
- Recovery updater (`targets/recovery`, ESP32 family, first version, not flashed yet): a minimal ESP-IDF app in
  the `factory` partition that receives a new DALHAL firmware (HTTP `POST /update` with an upload page, espota on
  UDP 3232) and writes it to the single app partition. New layout `partitions_recovery_32mbit.csv`: factory 768 KB,
  app 2.125 MB (was 2 x 1.44 MB); nvs/otadata/coredump/spiffs keep their places. WiFi uses the credentials esp_wifi
  stored for DALHAL; W5500, static address, hostname, password and idle timeout come from NVS `recovery`. It stays
  only when DALHAL asked for it (`req` = 1) or the app is not valid, else it boots the app at once (serial flashing
  writes an empty otadata, which starts factory). Access point `DALHAL-Recovery-xxxxxx` after 60 s without a
  network, back to the app after 10 min without an update. Sizes: ESP32 595 KB, C3 613 KB, C6 695 KB (built).
  DALHAL's side (`system/update`, NVS settings, rollback) is not done yet, see `targets/recovery/README.md`.
  Envs: `targets/esp-idf` `esp32dev_recovery` (the new layout, app uploaded to 0xD0000), root `platformio.ini`
  `recovery_esp32dev`/`_esp32c3`/`_esp32c6` (build the updater via `tools/pio_recovery.py`).
  - Tested on esp32dev (.29): the updater flashed over serial (bootloader + table + factory), it started with the
    WiFi credentials DALHAL had stored (same IP), DALHAL uploaded through it with `curl --data-binary` (1.25 MB in
    20.9 s, ~60 KB/s), DALHAL booted from 0xD0000 with the LittleFS data intact (/sys/cfg.json, 25 devices, W5500
    and WiFi up).
- System Info tab in the web GUI (`sysinfo.js`, `css/sysinfo.css`): `system/info` as panels (Build, Chip,
  Firmware, Runtime, LittleFS), refreshed every 5 s while shown; the browser remembers the last build it saw and
  marks a new one. `system/info` got `build` (version, date, time, env, git commit, git_dirty), and on ESP32
  `sdk`, `chip_revision` ("v1.0"), `cores`, `mac`, `partition` (label, offset, size, recovery_layout), `cpu_mhz`;
  on ESP8266 `sdk`, `mac`, `sketch_size`, `free_sketch_space`. `tools/gen_buildinfo.py` (pre-script in both
  platformio.ini) writes `src/BUILD_INFO_Generated.h` (gitignored) before every build, only `Info.cpp` includes it
  (`__DATE__`/`__TIME__` without it). Tested on esp32dev (headless Edge, the tab only).
- Recovery updater, DALHAL's side (step 2, ESP-IDF, `src/System/RecoveryUpdater.cpp`): `system/update` (and a
  button in the System Info tab, only with the recovery layout) sets NVS `recovery`/`req`, makes factory the boot
  partition and restarts; an espota invitation to the app does the same (`ArduinoOTA::onInvitation` hook of the IDF
  port, the updater answers the next try of espota.py), also in the failsafe mode after a crash. At boot the W5500
  wiring and static address go to NVS `recovery` (`EthW5500Link::GetConfig`), so the updater has Ethernet too.
  Rollback on (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`, both projects): a new app confirms itself when its network
  is up (`RecoveryUpdater::ConfirmApp`), restarted before that the bootloader starts the updater.
  - Tested on esp32dev (.29): `system/update` -> updater with WiFi .29 and W5500 .195; `espota.py` against the app
    -> restart, the updater took the next invitation, 1.26 MB, new app up, 37 s in all; rollback: the new app reset
    0.3 s after it was loaded -> "invalid (rolled back)", the updater stays; uploaded again -> "confirmed
    (reachable)", a reset keeps the app.

### Fixed
- Recovery updater: the idle timeout ("no update for 600 s") fired right after an espota transfer (the loop took
  the time before the blocking transfer, the unsigned difference to the newer activity wrapped); with an HTTP upload
  (another task) it could have booted the old app after a failed upload. The time is taken after the transfer and
  compared signed.
- The first bootloader with rollback was not one: PlatformIO does not rebuild the bootloader when sdkconfig.defaults
  changes, the bootloader build has to be deleted.

### Removed
- The Arduino ESP32 envs of the root `platformio.ini` (esp32dev, esp32wroverIE_F8R8, seeed_xiao_esp32c3,
  waveshare_esp32c3_zero) and the disabled pioarduino W5500 env: the ESP32 family is built on ESP-IDF only now
  (`targets/esp-idf`), the root has `idf_<board>` and `recovery_<board>` envs that build the sub projects
  (`tools/pio_subproject.py`, replaces `tools/pio_recovery.py`), `default_envs = idf_esp32dev`. The root keeps
  ESP8266 and pc_sim. `targets/esp-idf`: every env has the recovery layout (`[env]`: table, app partition, upload
  offset 0xD0000), `esp32dev_recovery` became `esp32dev`, `esp32dev_w5500` is gone (W5500 by `/sys/cfg.json`; the
  build flags are a commented example line in each env). New env `esp32wroverIE_F8R8` (also in `targets/recovery`):
  `partitions_recovery_64mbit.csv` (app 5.06 MB at 0xD0000, LittleFS 2 MB at 0x600000, moved: back up the data),
  `sdkconfig.defaults.f8r8` (8 MB flash, PSRAM) via `-DSDKCONFIG_DEFAULTS`, built: 1.29 MB = 24.4 %.
  `targets/recovery` got a `.gitignore` (its generated sdkconfig.<env> were committed) and the envs
  `esp32wroverIE_F8R8`, `waveshare_esp32c3_zero`. No longer used by any env: `partitions_32mbit.csv`,
  `partitions_64mbit.csv` and the root `sdkconfig.defaults` (Arduino ESP32).
- Serial upload with the recovery layout wrote DALHAL to 0x10000 over the updater: the espidf builder takes the
  default boot partition (factory) as the app offset and ignores `board_upload.offset_address`. The post-script
  `tools/pio_app_offset.py` (`custom_app_offset = 0xD0000`) sets it and prints what is written.
- Config tab: "load" did not ask before discarding unsaved changes (the click event was taken as `force`), and the
  status bar kept an old error after an item was added.

## 2026-11-30

### Added
- Config tab edits `/sys/cfg.json` too: a file selector (`/hal/cfg.json` | `/sys/cfg.json (system)`), the same
  editor with the schema of `SystemRegistry` (new command `hal/meta/reg/syscfgschema`; `cfgSchema.js` is a
  factory now, `CfgSchema.create(cmd)`, the Import/Export tab keeps the DALHAL instance). The system config is
  read at boot only, so "apply" is "save + restart": after the restart the tab shows the state of every item
  (new command `system/syscfg`: SPI open, W5500 up + IP, SD mounted). In `/hal/cfg.json` a pin locked by the
  system config is an error ("GPIO 5 is locked at boot by W5500 (/sys/cfg.json)") and marked 🔒 in the pin list.
  Save/apply are refused when the schema or the file could not be loaded (no writing of an unchecked or empty
  config).
  - Tested on esp32dev with headless Edge: switch to the system file, form of the W5500 item, a CS on the SCK
    pin is shown as a conflict, save + restart shows `SPI spi0: open`, `W5500 eth: up 192.168.50.195`, the locked
    GPIO5 in the DALHAL config (changed in the browser only); `/hal/cfg.json` has the same md5.
- System configuration `/sys/cfg.json`, step 1 ([SYSTEM_CONFIG.md](SYSTEM_CONFIG.md)), `src/DALHAL/Devices/System`:
  read at boot after LittleFS and before the network and `/hal/cfg.json` (`DALHAL::SystemConfig::Load` in `App`).
  An array of items like `/hal/cfg.json`, validated with the same JsonSchema system against its own
  `SystemRegistry`; the items are `Device`s in their own list. Types: `SPI` (a bus, `Drivers::SPI_Bus`, ESP-IDF),
  `SD` (`auto`/`sdmmc`/on a SPI bus), `W5500` (on a SPI bus, shared with the SD card, own CS). A missing or broken
  file is logged and the board defaults are used (SD autodetect, W5500 build flags); failsafe does not read it.
  - Pins: reserved `DYNAMIC` while validating (conflicts inside the file are found), the item takes them over
    with `ReserveSystemPin` when it is created (owner "SPI bus", "W5500", "SD card"), what is left is cleared, so
    temporary items will not block `/hal/cfg.json`. `GPIO_manager::IsPinFree`: the SD autodetect leaves pins the
    system config uses alone, 4-bit SDMMC falls back to 1-bit when D1..D3 are used.
  - `Drivers::SD_Card::Config` / `Begin(cfg)` (build flags: `DefaultConfig()`), `Drivers::SPI_Bus` (ESP-IDF: opens
    a bus once, shares it on the same pins, other pins are an error), `EthW5500Link::Config` / `Configure()`
    (build flags: `ConfigureFromBuildFlags()`, used by `Network::Begin` and failsafe).
  - W5500 support is a build flag, `DALHAL_NET_W5500_SUPPORT`, on by default on ESP-IDF (ESP32 family), so one
    firmware runs with or without a W5500; `=0` leaves it out. ESP-IDF esp32dev 1341 KB (89.0 %, +61 KB).
  - Tested on esp32dev (plain `esp32dev` env, no W5500 flags): without the file WiFi only; with
    SPI + W5500 in `/sys/cfg.json` the W5500 starts and gets its address, `hal/meta/gpio` shows the locked pins
    (`{"4":"W5500","5":"W5500","18":"SPI bus","19":"SPI bus","23":"SPI bus"}`), `/hal/cfg.json` loads without
    errors (25 devices), /fs test 19/19 over Ethernet; a pin conflict in the file (W5500 CS on the SCK pin) is
    reported and the board defaults are used.
  - Builds: Arduino esp32dev 95.9 %, esp12e 68.4 %, ESP-IDF C3 (xiao) 94.1 %, C6 (zero) 96.1 % of the 1.44 MB app
    partition (C3/C6 get FAT/SDSPI and the W5500 driver for the first time). C6 has ~58 KB left:
    `DALHAL_NET_W5500_SUPPORT=0` per env saves ~45 KB, larger app partitions are the lasting fix.
- ESP-IDF size: the firmware had ~800 diagnostic strings of ESP-IDF itself (a message for every
  `ESP_RETURN_ON_*`/`ESP_GOTO_ON_*` check, expression + file path of every assert), each new driver (FAT, SD, SPI,
  Ethernet) brought more. `sdkconfig.defaults`: `CONFIG_COMPILER_OPTIMIZATION_CHECKS_SILENT`,
  `CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_SILENT` (the checks and asserts stay: error codes, abort with backtrace
  and core dump, only the texts go) and `CONFIG_ESP_WIFI_ENTERPRISE_SUPPORT=n` (EAP, not used). C6 96.1 % -> 87.9 %
  (-123 KB), esp32dev 89.0 % -> 82.1 % (-104 KB), now smaller than before SD and W5500. Tested on esp32dev:
  sys cfg, W5500, WiFi, 25 devices, /fs test 19/19.
- W5500 Ethernet on ESP-IDF (`src/System/Network/Links/EthW5500Link_ESPIDF.cpp`): the esp_eth W5500 driver (raw MAC)
  on spi_master with its own esp_netif, the same `EthW5500Link` API and build flags as the Arduino 3.x version
  (now `EthW5500Link.cpp` for the Arduino backend only). MAC from the eFuse Ethernet range, interrupt or polling
  (`DALHAL_ETH_W5500_IRQ=-1`), static fallback IP when DHCP gives none, the pins are locked in the GPIO manager
  (owner "W5500"), a SPI bus already opened by the SD card on the same host is shared. `CONFIG_ETH_SPI_ETHERNET_W5500=y`,
  `esp_eth` in the component. New env `esp32dev_w5500` in `targets/esp-idf` (W5500 + WiFi, VSPI pins as placeholders).
  Link up/down and got/lost IP are logged (`[ETH] link up`, `[ETH] got IP ...`). `EthW5500Link::Begin` does not wait
  (the Arduino 3.x version waits up to 13 s): `Network::Begin` starts all links and waits for the first one with an
  IP, at most the WiFi STA timeout (8 s) (`WiFiConnectionManager::WaitForConnectionUntilTimeout` got a stopEarly
  callback), so the cfg (HomeAssistant discovery) finds a working network at boot; the other link continues in
  the background. Link changes later emit Up/Down (`Network::Loop`), which (re)starts the network services, also
  after the cable was away. A module that does
  not answer at boot (not connected, no power) is retried every 10 s, its pins are locked at boot anyway.
  - Tested on esp32dev with a real W5500 module (VSPI 18/19/23, CS 5, INT 4, no RST): link up, DHCP address,
    WiFi connected in parallel, /fs test 19/19 over Ethernet, the cfg loads without errors (25 devices), cable
    pulled and put back at runtime: the Ethernet address works again. The retry of a missing module is not tested.
    Flash 1325 KB (87.9 %), the W5500 link costs ~45 KB.
- Design of the system configuration `/sys/cfg.json` ([SYSTEM_CONFIG.md](SYSTEM_CONFIG.md), not implemented yet):
  SD card, buses, W5500 and a boot display set up before DALHAL, `/hal/cfg.json` unchanged. Temporary boot
  devices reserve their pins as `DYNAMIC`, so the `/hal/cfg.json` validation frees them; permanent ones lock
  theirs with `ReserveSystemPin`. The boot display keeps its last content at boot end unless `onBootEnd` says
  otherwise. Same JsonSchema system and Config tab editor as `/hal/cfg.json`.
- `/failsafe/`: the built in frontend, which a LittleFS `/api/` override can not hide (both backends,
  `WebSocketAPI::GetAnyFile_Handler` / `FileHandler` of ports/esp-idf). When an own `/api/index.html` breaks the
  main page, `http://<ip>/failsafe/` still gives the Files tab to fix it. `/failsafe` redirects to `/failsafe/`
  (the page loads its files relative to its folder), only built in files are served there (else 404, no LittleFS
  fallback), `/failsafexyz` is not failsafe.
  - Tested on esp32dev with both firmwares with an own test `/api/index.html` (removed afterwards): `/` gives the
    override, `/failsafe/` with main.js and css the built in frontend, 404 for unknown files; same md5.

### Fixed
- SD card autodetect (`Drivers::SD_Card`): a DHT sensor on GPIO2 (its pull-up on SDMMC D0) was taken for an SD
  slot, the mount attempt then drove CLK/CMD (GPIO14/15, GPIO15 was a TX433 output) at boot. The probe now needs
  pull-ups on both D0 and CMD, as every SD slot has. Tested: "SD: no SDMMC slot" with the DHT on GPIO2.

## 2026-11-29

### Added
- ESP32-C6 on ESP-IDF: env `waveshare_esp32c6_zero` in `targets/esp-idf/platformio.ini` (board esp32-c6-devkitc-1,
  4 MB flash, the same partition table and the same pinned ESP-IDF 5.5 platform as esp32dev). Builds, not run on
  hardware yet. The CMake build already picks `DALHAL_BOARD=waveshare_esp32c6_zero` from `IDF_TARGET`.
  - The env of the same name in the root `platformio.ini` (`framework = espidf`) cannot build: `platform =
    espressif32` without a version resolves to an old platform with ESP-IDF 4.4.8, which has no ESP32-C6
    (`KeyError: 'toolchain-xtensa-esp32c6'`), and it builds the root (Arduino) project, not `targets/esp-idf`.
    Removed; a comment in its place points to `targets/esp-idf`. In VS Code, `targets/esp-idf` is a PlatformIO
    project of its own (add the folder to the workspace to get its envs in the env picker).
- ESP32-C3 on ESP-IDF: envs `seeed_xiao_esp32c3` (COM8) and `waveshare_esp32c3_zero` (board esp32-c3-devkitm-1,
  OTA to 192.168.50.26 as the Arduino env) in `targets/esp-idf/platformio.ini`, 4 MB flash, the same partition
  table. Both are `IDF_TARGET` esp32c3, so the board define (GPIO list, heartbeat LED) is passed per env with
  `board_build.cmake_extra_args = -DDALHAL_BOARD=...`. No code changes were needed: the drivers take the port and
  channel counts from the SOC caps (2 UART, 1 I2C, 2 RMT TX). Both build (1293 KB, 85.8 % of app0, RAM 12.3 %), not
  run on hardware yet.
- THINGSPEAK on ESP-IDF: `ports/esp-idf/HTTPClient`, the subset of the Arduino HTTPClient that DALHAL uses
  (`begin(client, url)`, `setTimeout`, `addHeader`, `GET`, `POST`, `getString`, `end`) on the `WiFiClient` port (a
  plain lwIP socket, so it also works over an Ethernet link). HTTP/1.0 requests: the server closes the connection
  after the response and never answers chunked; the body is capped at 4 KB. Only http://, as before (the Arduino
  envs use the non-TLS WiFiClient too). The device code is unchanged, it is registered on all backends now.
  - Not `esp_http_client`: it always goes through `transport_ssl`/esp-tls and links mbedtls, also for http:// and
    with `CONFIG_ESP_HTTP_CLIENT_ENABLE_HTTPS` off (tried: 1294 KB instead of 1224 KB). With the own client
    ThingSpeak costs 5 KB: esp32dev 1219 -> 1224 KB (81.2 %).
  - Builds; not tested on hardware: ts1 is disabled in the device cfg.
  - REST_VAR/REST_CMD are still not registered (obsolete, commented out in the registry); a later outgoing REST
    device can use the same HTTPClient.

- Core dump on ESP-IDF (it was off: `CONFIG_ESP_COREDUMP_ENABLE_TO_NONE`): `CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH`
  (ELF format) in `sdkconfig.defaults`, the `coredump` partition was already in `partitions_32mbit.csv`. After a
  crash `App_ESPIDF.cpp` copies the dump to `/last_core.dump` before failsafe: only a valid image
  (`esp_core_dump_image_check`), with its real size (16 KB here, not the 128 KB partition), then erases it in flash.
  How to decode: `targets/esp-idf/README.md`. +14.5 KB flash.
  - Tested on esp32dev with a deliberate crash (`system/EnterRecoveryMode` = `abort()`), ESP-IDF and Arduino
    firmware: the dump was saved, downloaded over `/fs` and decoded with `esp-coredump` + gdb: panic reason, crashed
    task (`httpd` / `async_tcp`), the stack down to `DALHAL::WsHandler` / `WebSocketAPI::onWsEvent` with file and
    line, all tasks. Arduino copies the whole 128 KB partition and does not erase it (unchanged). The test dumps
    were deleted afterwards, cfg.json and the scripts have the same md5.
- SD card, found at boot (`src/DALHAL/Drivers/SD`, Arduino ESP32 and ESP-IDF), mounted at `/sd`: the `sd`
  filesystem of the Files tab (`/fs?fs=sd`, also on ESP-IDF now) and `/StartTimes.log` on every network up (in
  App, so on both backends). No cfg.json item: the card is board hardware. `Drivers::SD_Card::Detect()` runs after
  LittleFS and before the cfg:
  - SDMMC (ESP32, fixed pins CLK 14, CMD 15, D0 2, D1 4, D2 12, D3 13): only when D0 has an external pull-up
    (discharged with the internal pull-down, then read floating), so nothing is driven on a board without a slot;
    4-bit first, then 1-bit.
  - SPI only with the build flag `DALHAL_SD_SPI_CS`, on the dedicated SPI pins of the chip (ESP32 VSPI 18/19/23,
    C3/C6 FSPI 6/2/7) for full speed, other pins with `DALHAL_SD_SPI_SCK/MISO/MOSI`.
  - Board flags: `DALHAL_SD_DISABLE`, `DALHAL_SD_SDMMC_PULLUP_PIN` (a GPIO that powers the pull-ups),
    `DALHAL_SD_SDMMC_MAX_WIDTH`, `DALHAL_SD_SPI_KHZ`. On ESP-IDF they go in with
    `board_build.cmake_extra_args = -DDALHAL_DEFINES=...` (new, `components/dalhal/CMakeLists.txt`).
  - Never formatted (the card may hold data). ESP-IDF: FAT with long file names (`CONFIG_FATFS_LFN_HEAP`).
- GPIO manager: pins locked at boot (`ReserveSystemPin`, `SYSTEM_RESERVED`), the SD card locks its pins with it.
  They stay over cfg reloads, are not tri-stated, a cfg.json device that uses one gets "pin locked at boot by: SD
  card, GPIO n", and the GPIO list (`GPIO_manager::GetList`) has them in `"locked": {"pin": "owner"}`.
- ESP-IDF LittleFS port: `VfsFS`, the POSIX/VFS part of `LittleFSFS` (File, open, mkdir, rename, ...), shared with
  the FAT of the SD card; `FS_Json::FsType` is `VfsFS` on ESP-IDF. FS_Json sizes are 64 bit (cards > 4 GB).
  - Replaces `InitSD_MMC()` (System.cpp, commented out in main.cpp, GPIO23 -> GPIO2 of one board) and the
    `SD_MMC` use in main.cpp. Flash: ESP-IDF esp32dev +55 KB (85.0 %), Arduino esp32dev +56 KB (95.6 %, SD_MMC was
    linked but never started before), C3/C6 without SDMMC unchanged unless SPI is enabled (C3 with SPI 91.5 %).
  - Tested on esp32dev (192.168.50.29), both firmwares: it has no SD slot on the SDMMC pins (GPIO15 = TX433,
    GPIO23 = DHT in its cfg), "SD: no SDMMC slot", nothing driven, `fs=sd` answers "not mounted", the cfg loads
    without errors, /fs test 19/19, same md5. Not tested with a card yet. Builds: ESP-IDF esp32dev, C3 (also with
    `DALHAL_SD_SPI_CS`), C6, Arduino esp32dev (also with SPI), esp12e.

### Fixed
- ESP-IDF could not mount LittleFS any more (`Invalid version v2.1 != v2.0`, serial log only; no data lost, ESP-IDF
  mounts with `begin(false)`): the official Arduino-ESP32 2.0.17 of the clean PlatformIO install writes LittleFS
  disk version 2.1, the unofficial core before wrote 2.0, which `sdkconfig.defaults` was pinned to. Now
  `CONFIG_LITTLEFS_DISK_VERSION_2_1` (with `MULTIVERSION`, so a 2.0 filesystem still mounts). The generated
  `sdkconfig.<env>` files were deleted to take it. Tested on esp32dev: ESP-IDF and then Arduino again on the same
  filesystem, 26 devices, no errors, same md5.
- WiFi went to the portal AP although the connection was about to succeed: the router refused the first
  association after quick restarts, the retry associated at ~8.3 s and DHCP gave the IP at ~9.4 s, after the
  8 s STA timeout. `WiFiConnectionManager` now waits up to one more timeout while the link is up and only the IP
  is missing (ESP-IDF: new `WiFi.isLinkUp()` from `WIFI_EVENT_STA_CONNECTED`; Arduino ESP32: `STA_CONNECTED_BIT`;
  ESP8266 unchanged). A network that is really gone still gives the AP after 8 s.
- Task watchdog "IDLE0 did not reset" while WiFi connects (ESP-IDF): `WaitForConnectionUntilTimeout()` spun with
  `yield()`, which never lets the idle task run (the ESP-IDF main task runs on core 0, where IDLE0 is watched;
  the Arduino loopTask is on core 1). Now `delay(1)`.
- ESP-IDF warned `handler /fs ... already registered` on every network up: `FS_Http::setup()` adds the route
  once per server now.
  - Tested on esp32dev (ESP-IDF) with the refused first association: STA_CONNECTED, no watchdog, /fs test
    19/19, same md5. Arduino esp32dev and esp12e build.

### Changed
- One route for the filesystems: `/fs?op=mounts|list|get|put|delete|mkdir|rename&fs=..&path=..` (rename
  `&from=..&to=..`) instead of the seven `/fs/mounts`, `/fs/list`, `/fs/file` (GET/PUT/DELETE), `/fs/mkdir`,
  `/fs/rename`, on both backends (`src/System/FS_Http.cpp`, `ports/esp-idf/FS_Http`). Every op but the upload
  works with a GET, so a file can be renamed or deleted from the address bar of a browser, e.g. a broken
  `/api/index.html` override that hides the frontend:
  `http://<ip>/fs?op=rename&from=/api/index.html&to=/api/index.html.bak`. Without `op` the method decides
  (GET = get, PUT/POST = put, DELETE = delete), GET on a folder gives its listing; `op=put` with a GET is
  refused (405, a link must never empty a file), an unknown op answers the usage. One handler instead of seven:
  less heap on Arduino, 1 instead of 7 of the 16 `max_uri_handlers` on ESP-IDF. ESPAsyncWebServer also hands
  `/fs/...` to the `/fs` handler, it answers 404 there as ESP-IDF does. The frontend (Files, Config, Scripts,
  Transfer) uses the new form.
  - Tested on esp32dev with both firmwares (19 checks: every op, GET/PUT/POST/DELETE, 405, 400, folder listing,
    old routes gone), only in an own `/fsoptest` folder; cfg.json and the scripts have the same md5.
- One firmware core for every target: `src/App/App.cpp` (`App::Setup()`, `App::Loop()`) has the start order, the
  network services (WebSocket, NTP, OTA, Scheduler with its function list, web server) and the main loop; the
  entry points are thin: `src/main.cpp` (Arduino: `setup()`/`loop()`) and `targets/esp-idf/main/app_main.cpp`
  (`App::Setup(); while (true) { App::Loop(); vTaskDelay(1); }`). Before, the two mains were separate copies that
  had to be kept in sync.
  - What differs per backend is `App::Backend` (`App_Arduino.cpp`, `App_ESPIDF.cpp`): failsafe after a crash, the
    LittleFS mount, the web routes, the web server on network up. The ESP-IDF failsafe moved there from
    `targets/esp-idf/main/failsafe.cpp`; the ESP32 Arduino core dump copy is in `App_Arduino.cpp`.
  - Target additions run from `App::Hooks` (`afterCrashCheck`, `onNetworkUp`), so a crash still goes to failsafe
    before anything else. The Arduino entry point keeps its additions unchanged: the debug console, the OTA log
    callbacks, the WiFi status on the boot display (`USE_DISPLAY`), the start time log on the SD card.
  - ESP-IDF gets what only the Arduino main had: the Scheduler function list (`ntp_sync`, `halcmd`) and
    `Info::startTime`. The web routes are now added before `DALHAL::begin()` on both (as Arduino did).
  - pc_sim keeps its own loop for now (`ports/pc` has no OTA / web server).
  - Tested on esp32dev, ESP-IDF and Arduino firmware with the user cfg: 26 devices, no errors, `/fs`, the frontend
    and the WebSocket commands, all device values, OTA in both directions.
- ESP-IDF builds use `-Os` (`CONFIG_COMPILER_OPTIMIZATION_SIZE=y` in `sdkconfig.defaults`), as the Arduino core;
  the ESP-IDF default is `-Og`. esp32dev 1312581 -> 1204627 bytes (80 % of the app partition), C6 1434211 ->
  1310265 bytes (95 % -> 87 %). The generated `sdkconfig.<env>` keep their values: delete them after a change of
  `sdkconfig.defaults` (only the optimization settings differed). Checked on esp32dev with the full cfg: 26 devices,
  no errors, 1-Wire 75 of 75, DHT, I2C (the bit timed drivers work the same with -Os).

## 2026-11-28

### Added
- Scripts tab (`scripts.js`, `css/scripts.css`): a script editor.
  - The script files in `/scripts` with an "active" check box that edits `list.txt` with care: its comments and
    order stay, a switched off script is commented out (`//script2.txt`), switching it on again removes the comment.
  - ACE with highlighting for the script language (on/then/do/endon, if/elseif/else/endif, and/or, eachloop,
    numbers, hex, comments, uid paths, `#name`, `@Event`) and indenting after then/do.
  - Autocomplete from the running device (cfg.json + `hal/meta/reg/functions` and `events`): uid paths (`temps:a:b`),
    `uid#` gives the named values and functions of its type (`neo#color`, `birel#set()`), `uid@` its events,
    after `on` the triggers (`eachloop`, `i2c:pcf2@Interrupt` ...), snippets for on/endon and if/endif.
  - Checks while typing (warnings): uids that are not in the config, unknown `#names` and `@events` (only where the
    registry describes the type; e.g. the devices of a 1-wire group are not described, so they are not checked).
  - Save (Ctrl+S) lets the device check the file (`hal/scripts/validate`), its errors with line numbers are marked in
    the editor and listed below it. "reload scripts" loads the active scripts (`hal/scripts/reload`).
- Firmware: `hal/scripts/validate/<file>` (`ScriptEngine::ValidateScriptFile`): only parses one script file of
  `/scripts`, the errors go to the log; the loaded scripts and their running state are not touched.
- Firmware: `hal/scripts/check/<name>/<script text>` (`ScriptEngine::ValidateScriptText`): checks a script that is
  sent with the command, in RAM, nothing is written to the flash (no wear, faster); the errors have the line/col of
  the text. The parser is split for it: `Parser::ParseScriptText(text, name, callback)` does the work,
  `ReadAndParseScriptFile` only loads the file and calls it (loading scripts works as before).
  The Scripts tab uses it for save (active scripts) and the check button, so the editor text is checked as it is.
  Both check commands answer success also when the script is not valid (the answer says it), as a failing command
  would echo the whole command, here the script, as an extra error.
- Arduino WebSocket API: a message that arrives in parts (bigger than one TCP packet, e.g. a script for
  hal/scripts/check) is put together per client (max 16 kB, as the ESP-IDF version); before, it was dropped with
  "WS EVT_DATA rx error". Tested with a 12 kB script: checked, error line 172 reported right.
- `codeEditor.js`: the ACE / textarea editor is shared by the Files and Scripts tabs (was inside files.js);
  `loadScript()` moved to `domHelpers.js`.

- Scripts and config stay consistent (the firmware loads the scripts again after every config load, and one
  script that uses a missing device stops all scripts):
  - Scripts tab: an active script is always valid. Saving it is refused when it uses a device that is missing or
    disabled in the config (checked at once), or when the device does not accept it (the text is checked in RAM
    first, see hal/scripts/check, the file is only written when it is valid). A script is only activated when it is valid.
    Inactive scripts are drafts: saved, with their errors shown. Missing/disabled devices are errors in the editor.
  - Config tab: reads the scripts and checks them against the config while editing (`scriptTools.js`, shared with
    the Scripts tab): "active script script1.txt line 3 uses "var1", which is disabled"; clicking it opens the script.
    Save and apply are refused while an active script uses a device that the config does not create.
    Inactive scripts give warnings. Renaming a device that a script uses: make the script inactive, change the
    config, fix the script, activate it again.
- Schema gui flags `Secret` and `NoExport` (`DALHAL_JSON_Schema_FieldGuiFlags`), set on the HOMEASSISTANT `host`
  (NoExport, default "example.com"), `user` (NoExport) and `pass` (Secret + NoExport) and the THINGSPEAK `key`
  (Secret + NoExport). The schema shows them
  as `"gui":["Secret","NoExport"]`.
  - Config tab: a `Secret` field is a password input (shown as dots) with an eye button to show/hide it; before,
    this was guessed from the field name. The Export button of the Config tab leaves the NoExport fields out,
    its Import keeps the current values of NoExport fields that the imported file does not have.
- Frontend: new tab Import/Export (`transfer.js`, `css/transfer.css`): the whole setup as one zip.
  - Export: `hal/cfg.json` without the values of the NoExport fields + every file of `/scripts` (list.txt too) +
    `export.json` (date, which fields: names only, never values). A required NoExport field gets its default value
    (so the shared cfg stays valid and is changed in the Config tab after the import), an optional one is left out.
    Checkbox "complete backup": cfg.json as it is, with the passwords and keys (a backup for yourself, or to copy the
    setup to an own device), shown with a warning; the zip is called dalhal-backup-<date>.zip.
    Made in the browser with `zip.js`, as the Files tab.
  - Import: a zip like that (or a Files tab zip with hal/ and scripts/ in it). Preview first: number of devices,
    the scripts (✓ = active in list.txt), which NoExport fields are kept from the config on the device (same uid path;
    also the ones with the default value, export.json lists them) and which are not on the device (default value or
    nothing, to be set afterwards). A complete backup is imported as it is. Then: backup of the current cfg.json (byte for byte) and scripts in the
    browser, scripts written, the cfg checked and loaded by the device (cfg.new.json + hal/config/reload), the
    scripts loaded again (hal/scripts/reload). When the device refuses the cfg or the scripts, everything is put
    back from the backup (the old cfg is loaded again), so a config and scripts that do not fit are never left running.
  - Tested on esp32dev: export contains no NoExport values (checked against the device cfg, without printing them),
    the scripts are byte equal; importing the scripts unchanged works; an invalid cfg and an invalid active script are
    both refused and put back; cfg.json and every script have the same md5 before and after the tests.
- Frontend: `cfgSchema.js` holds the schema helpers (expand byref groups, field/type lookup, walk over all items
  incl. object arrays and objects, `flagged`/`strip`/`fillFrom` by gui flag, the cfg.json formatting), used by the
  Config and the Import/Export tab; the schema is asked from the device once per page. config.js uses it instead of
  its own copy; checked: the same problem list as before on the device config.
  Embedded frontend now 24 files, 57987 bytes.
- GPIO manager: which peripherals a pin can carry (preparing the ESP-IDF drivers, where only real hardware support
  counts). `DALHAL_GPIO_MGR_PINFUNC_TYPE` is `uint32_t` now, the old bits stay as they were.
  - Protocol bits: `I2C`, `UART`, `SPI`, `PWM`, `PULSE` (exact timing: RMT on ESP32 for WS2812/1-Wire/DHT/RF433,
    bitbang on Arduino), `TOUCH`. A field asks for the protocol together with the direction of its signal:
    I2C sda/scl `I2C|IN|OUT`, REGO600 rx `UART|IN` and tx `UART|OUT`, servo `PWM|OUT`, WS2812/TX433 `PULSE|OUT`,
    1-Wire/DHT `PULSE|IN|OUT` (new common fields `PwmOutputPinField`, `PulseOutputPinField`, `PulseInputOutputPinField`).
    So an input only pin (ESP32 34-39) can be a UART RX, but never a TX or SDA.
  - Dedicated bits `DED_I2C`, `DED_UART`, `DED_SPI`, `DED_SDMMC`: the IO MUX pins of a peripheral (no GPIO matrix in
    between, the highest data rates) and the only hardware pins on ESP8266; each such pin has a hw name too
    (`gpio_pin::hw`, e.g. "VSPI_MOSI", "HSPI_CS0/SD_CMD", "U0TXD", C6 "FSPICLK/LP_I2C_SDA").
  - `DALHAL_GPIO_MATRIX`: every protocol the GPIO matrix of the ESP32 family can route, set on all usable ESP32,
    C3 and C6 pins. `DALHAL_GPIO_BITBANG` ("Arduino any gpio support"): I2C/UART/PULSE in software, set on the ESP8266
    pins; on with the Arduino backend, 0 on ESP-IDF, `DALHAL_GPIO_NO_BITBANG` turns it off on Arduino too.
  - `hal/meta/gpio` has the new names in "PinModes" and a "hw" object (pin -> hw name). A pin mode mismatch in the
    log now says what is missing ("GPIO 34 needs 0x1810, has 0xF860, missing: OUT").
  - Config tab: takes the bit names from the device (PinModes) instead of its own list, so new bits need no frontend
    change. The pin list shows the hw name, ★ when the pin is a dedicated pin of the protocol the field needs
    (the fast choice), and pins without the needed protocol/direction are disabled; the error names what is missing.
  - Checked on esp32dev: the config loads without errors, the same 16 problems in the editor as before; GPIO 34 can
    be chosen as REGO600 rx but not as tx, I2C sda or WS2812.
- I2C on all backends, the first driver of step 5: `src/DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h`, class `Drivers::I2C_Bus`
  (global `Drivers` namespace, as `Drivers::REGO600`): `Open(port, sda, scl, freq)`, `Probe`, `Write`, `Read`,
  `WriteRead` (repeated start), `SetFreq`; deleting the bus closes it.
  - `DALHAL_I2C_Bus_Arduino.cpp`: Wire/Wire1 (ESP32), Wire in software (ESP8266), the Wire stub (pc_sim);
    `Wire()` gives the TwoWire for Arduino libraries (Adafruit_SSD1306).
  - `DALHAL_I2C_Bus_ESPIDF.cpp`: `driver/i2c_master.h` (IDF 5.x) through the GPIO matrix, internal pull ups on,
    one device handle per address made when first used (the clock is per handle, SetFreq makes them again), 50 ms timeout.
  - The ports are handed out by the driver (the first part of the peripheral instance management): a port that does
    not exist on the chip or is already used by another bus is refused with a log entry, that bus then has no devices.
  - I2C_Master, PCF8574x and the I2C registry use only the driver (no Wire.h); SSD1306 takes `bus.Wire()` and stays
    Arduino only (Adafruit). On ESP-IDF the I2C device type is registered now (out of the Arduino only group),
    SSD1306 is not; `targets/esp-idf` builds `Devices/I2C_Master` and `Drivers/I2C`.
  - I2C_Master schema: `freq` (10k-1M Hz, default 100k) and `busindex` (the port, 0-1, default 0) are in the field
    list now (they were read but not declared, so the editor did not show them; busindex had min/max/default mixed up:
    default 1, max 0).
  - Tested on esp32dev with the real bus (PCF8574A 0x38/0x39, SSD1306 0x3C), Arduino and ESP-IDF firmware: scan,
    raw read, read of a missing address (error), 100/400 kHz, the PCF8574x device value (ESP-IDF, with a test cfg
    that only has the I2C item; cfg.json and the scripts have the same md5 before and after).
- UART on all backends: `src/DALHAL/Drivers/UART/DALHAL_UART_Port.h`, class `Drivers::UART_Port` (8N1):
  `Open(port, rx, tx, baud)`, `Available`, `Read` (one byte or a buffer, never waits), `Write`, `Flush`,
  `DiscardInput`; deleting the port closes it and releases the pins.
  - `DALHAL_UART_Port_Arduino.cpp`: Serial (Serial0 with USB CDC)/Serial1/Serial2 (ESP32), Serial (ESP8266, rx 3/tx 1
    or swapped rx 13/tx 15), the Serial stubs (pc_sim).
  - `DALHAL_UART_Port_ESPIDF.cpp`: `driver/uart.h` through the GPIO matrix, 256 byte RX ring buffer, no TX buffer.
  - The ports are handed out by the driver as the I2C ports: a missing port, a port used by another device and
    the console port (Arduino Serial = UART0, ESP-IDF `CONFIG_ESP_CONSOLE_UART_NUM`) are refused with a log entry.
    ESP8266 has no console reservation (UART0 is its only full port, as before).
  - `DALHAL_UART_DEFAULT_PORT` = the last port: ESP32 2 (Serial2 as before), C3/C6 1 (Serial1 as before).
    seeed_xiao_esp32c3 used `Serial` = the USB CDC, it is UART1 on the rx/tx pins now.
  - REGO600: the driver gets an opened `UART_Port` (no `REGO600_UART_TO_USE`/Serial macros), the schema has
    `uart` (the port, optional, default the last port). Without a port the device is created but not started
    (log entry, its functions answer an error). REGO600 is registered on ESP-IDF now (out of the Arduino only
    group); `targets/esp-idf` builds `Devices/REGO600`, `Drivers/REGO600` and `Drivers/UART`.
  - Tested on esp32dev, Arduino and ESP-IDF firmware, with a test cfg of three REGO600 (no heat pump connected):
    the first opens port 2 and sends (request timeouts every 2 s, as without a heat pump), the second (port 2 again)
    and the third (port 0 = console) are refused; a second reload opens port 2 again (the port was given back).
    cfg.json and the scripts have the same md5 before and after.
  - Tested against a REGO600 simulator that runs the original REGO program (rx 32/tx 33, port 2): Arduino and
    ESP-IDF firmware read all 14 registers (temperatures and states) and the whole LCD (4 rows, 42 byte answers),
    no timeouts, checksum or frame errors (ESP-IDF with a test cfg of only the REGO600 item, as the full cfg
    has types that are not ported yet).
- 1-Wire on all backends: `src/DALHAL/Drivers/OneWire/`, class `Drivers::OneWire_Bus` (one bus per pin) and
  `Drivers::DS18B20` (replaces DallasTemperature; DS18B20, DS18S20, DS1822, DS1825, DS28EA00, external power).
  - The backend gives only the timed slots (`Reset`, `WriteBit`, `ReadBit`); bytes, MATCH/SKIP ROM, the ROM search
    (Maxim AN187) and the CRC-8 are one implementation for all backends (`DALHAL_OneWire_Bus.cpp`).
  - Arduino: the slots of the OneWire library (its chip specific timing). ESP-IDF: the same timing on the GPIO driver,
    open drain, only the time critical part of a slot with interrupts off (max ~80 us). The ESP chips have no 1-Wire
    peripheral; RMT was not used (it needs a managed component or an own encoder), the RMT channel management comes
    with WS2812 where it is needed. pc_sim: an empty bus.
  - DS18B20: the scratchpad is checked (CRC, not all zero), the undefined low bits below 12 bit are masked,
    DS18S20 uses COUNT_REMAIN; -127 C / -196.6 F when a sensor does not answer, as before.
  - `getAllTemperatures`/`getAllNewDevicesWithTemp` wait until the conversion is done (the bus reads 1, max 1 s).
    Before, DallasTemperature waited at most 94 ms (it assumed 9 bit, `begin()` was never called), so the 12 bit
    sensors could give the previous value.
  - OneWireTempBus/Device/Group use only the driver (no OneWire.h/DallasTemperature.h); 1WTG, 1WTB and 1WTD are
    registered on ESP-IDF now; `targets/esp-idf` builds `Devices/Sensors/OneWireTemp` and `Drivers/OneWire`.
    Arduino esp32dev: -676 bytes flash.
  - Tested on esp32dev with the real bus (pin 27, 3 x DS18B20), Arduino and ESP-IDF firmware: scan, new devices,
    temperatures, the device values; ESP-IDF 75 of 75 reads OK (test cfg with only the 1WTG item).
    cfg.json and the scripts have the same md5 before and after.
- DHT on all backends: `src/DALHAL/Drivers/DHT/DALHAL_DHT_Sensor.h`, class `Drivers::DHT_Sensor` (replaces DHTesp):
  `Open(pin, model)` (DHT11, DHT22; AM2302 and RHT03 are DHT22), `Read(temperature, humidity)` ->
  OK / TooSoon / Timeout / Checksum.
  - The timing is the one of DHTesp: start signal 18 ms (DHT11) / 2 ms (DHT22), 83 levels of max 90 us, a bit is 1
    when its high level is > 30 us, interrupts off while the bits are read (~5 ms). The backend gives only the
    pin setup and this frame read (Arduino: digitalRead/micros, ESP-IDF: GPIO driver open drain + esp_timer,
    pc_sim: always a timeout); the checksum, the decoding and the minimum sampling period (1 s / 2 s) are common.
  - The DHT device frees the pin when it is deleted (the destructor was `default`). The model string was `RTH03`,
    it is `RHT03` now (a cfg with `RTH03` must be changed).
  - DHT is registered on ESP-IDF now; `targets/esp-idf` builds `Devices/Sensors/DHT` and `Drivers/DHT`.
    Arduino esp32dev: -244 bytes flash.
  - Tested on esp32dev with the real DHT11 (pin 23), Arduino and ESP-IDF firmware: the values follow (22.1-22.2 C,
    54 %), no errors. ESP-IDF with a test cfg of the DHT, 1WTG and REGO600 items together: all three work
    (1-Wire 75 of 75, REGO600 simulator values). Of the user cfg only SSD1306 and WS2812 are missing on ESP-IDF now.
    cfg.json and the scripts have the same md5 before and after.
- WS2812 on ESP-IDF, with all WS2812FX effects: the real WS2812FX and Adafruit_NeoPixel libraries are built on
  ESP-IDF (from `.pio/libdeps/esp32dev`), only their pixel output is new: `espInit`/`espShow` (which
  Adafruit_NeoPixel calls on ESP32) in `src/DALHAL/Drivers/WS2812/DALHAL_WS2812_RMT_ESPIDF.cpp` on the ESP-IDF RMT
  TX driver (`driver/rmt_tx.h`, bytes encoder, 10 MHz, the timing of the library's esp.c, 800 and 400 kHz).
  The library's esp.c (Arduino RMT HAL) is not built there; on Arduino nothing changes.
  - RMT channels (ESP32 8, C3/C6 2 TX): one per pin, opened at the first show (INFO log with the pin, speed and
    channels in use), given back when the strip is deleted (Adafruit_NeoPixel's destructor shows 0 bytes, it gets
    `ARDUINO_ARCH_ESP32` for that); no free channel = an error log once, that strip stays dark.
  - `DALHAL_NeoPixel_Prelude.h` is forced in (`-include`) before the library sources (Adafruit_NeoPixel.h includes
    Arduino.h only when ARDUINO is defined, and tests ESP_IDF_VERSION). ports: `map()` (common), `min`/`max`,
    `random(max)`, `random(min, max)`, `randomSeed` (esp_random, as the Arduino ESP32 core) in the ESP-IDF Arduino.h.
  - WS2812 is registered on ESP-IDF now; `targets/esp-idf` builds `Devices/Lights/WS2812`, `Drivers/WS2812` and the
    two libraries (+36 KB flash, about what WS2812FX takes on Arduino).
  - Tested on esp32dev, ESP-IDF firmware, test cfg with the WS2812, DHT, 1WTG and REGO600 items: 10 reloads, every
    time the channel is opened again with 1 channel in use (given back), the other devices keep their values.
    Arduino firmware: 10 reloads of the full cfg, no errors. Not checked here: the LED itself (no camera).
- SSD1306 on ESP-IDF: the real Adafruit_GFX (`Adafruit_GFX.cpp` only) and Adafruit_SSD1306 are built on ESP-IDF,
  the I2C goes through Drivers::I2C_Bus. With it every type of the user cfg exists on ESP-IDF.
  - `ports/esp-idf/Wire`: the TwoWire subset Adafruit_SSD1306 uses (begin, setClock, beginTransmission, write/send,
    endTransmission, requestFrom/read with repeated start) as an adapter on an opened I2C_Bus;
    `I2C_Bus::Wire()` now exists on every backend (ESP-IDF: an adapter owned by the bus, made when first asked for).
  - `ports/esp-idf/SPI`: only the API the SPI constructors of Adafruit_SSD1306 refer to; `begin()` logs that SPI
    is not ported yet, nothing is sent. `ports/esp-idf/AdafruitBusIO`: empty placeholders for the two BusIO headers
    that Adafruit_GFX.h includes (Adafruit_GFX.cpp and Adafruit_SSD1306 do not use them).
  - `src/DALHAL/Devices/Display/SSD1306/DALHAL_Adafruit_SSD1306.h`: the one way to include the two libraries.
    On ESP-IDF they need the Arduino >= 1.0 API (`#if ARDUINO >= 100`) and a `__FlashStringHelper` type of its own
    (the ports make it char, Adafruit_GFX has overloads for both): both are set while their headers are read
    (after Platform.h, so the backend stays ESP-IDF) and undone in DALHAL code; the two library sources get the
    header forced in and keep them (`DALHAL_ADAFRUIT_LIB_SOURCE`).
  - `I2C_Bus::SetFreq` on ESP-IDF does nothing when the clock is already set (Adafruit_SSD1306 sets it around
    every transfer).
  - ESP-IDF firmware +11 KB (GFX + SSD1306 + ports), 87 % of the app partition.
  - Tested on esp32dev, ESP-IDF firmware with the user's full cfg.json (the first time it loads there): 27 devices,
    no errors, the scripts validate, all values read (DHT, 1-Wire, REGO600, PCF8574x, I2C scan), the display starts
    (no error); 5 reloads without errors. Arduino firmware: the same, 27 devices, no errors.
    Not checked here: what the display shows (no camera). cfg.json and the scripts have the same md5 before and after.

### Changed
- Config tab: the device tree has collapsible nodes (▸/▾, double click also toggles), collapsed at start so only the
  root devices show; child count and problem dots stay visible on collapsed nodes. Selecting an item from elsewhere
  (form, link, problem list, a new item) expands the way to it. Expand all / collapse all buttons. The expanded nodes
  are remembered in the browser (by uid path), so a reload keeps the tree as it was.
- Frontend: all elements are built with `newEl()` from `domHelpers.js` (loaded first) instead of
  createElement/className/textContent/appendChild chains: `newEl('div', { cls, text, title, onclick, styles }, ...children)`,
  plus `downloadUrl()`. config.js lost its own copy (`h`), the command suggestions are built as elements
  (texts from the device are shown as text, no longer as HTML). Size, as embedded (gzip -9 per file): 52016 -> 51924 bytes
  (the code files shrink by about 660 bytes, domHelpers.js adds 181); mainly it is shorter and easier to read.
  Checked in a real browser on esp32dev: console buttons/suggestions/log, WiFi dialog, files tree/menu/editor, config tab.
- Config tab: the problem list shows errors before warnings.
- Config tab: cfg.json is written as a hand written one: a device is compact JSON on one line, but its arrays of
  child items (items, units ...) are expanded, one child per line, indented by depth, `]}` on its own line.
  Other values (objects, arrays of values) stay inline. About 6 % bigger than one root device per line.
- Frontend: `el(id)` (getElementById) is in `domHelpers.js` and used everywhere; config.js no longer uses `$`
  for it (it looked like jQuery, which is not used), files.js lost its own copy.
- `tools/gen_frontend.py` minifies JS, CSS and HTML before gzip: comments, indentation and trailing spaces out.
  Every line keeps its line number (a comment or empty line becomes an empty line), so an error at line N in the
  browser dev tools is at line N in the source file; that costs about 300 bytes after gzip.
  A small tokenizer copies strings, template literals (nested `${}`) and regex literals exactly, so `//` in a URL
  is not a comment. No new dependency. Embedded frontend: 51960 -> 41870 bytes (-19 %). Checked: every JS file has
  an identical syntax tree before/after (TypeScript parser) with every node on the same line, and the whole UI works on esp32dev.
  `DALHAL_FRONTEND_MINIFY=0` keeps the files as they are.

### Fixed
- SSD1306 (all backends): Adafruit_SSD1306 was made with its default `clkAfter` of 100 kHz, so after every display
  update the I2C bus was set back to 100 kHz, overwriting the bus `freq` of the cfg and `#speed`. Now it goes back
  to the bus clock (400 kHz while the display is written stays). A display that does not start (no answer, no memory
  for the frame buffer) is logged now (was silent).
- WS2812 (all backends): the device never deleted its WS2812FX (`~WS2812() = default`): every config reload kept the
  old object, its pixel buffer and its output (RMT channel). Now deleted (WS2812FX itself has no destructor, its
  small segment arrays stay a leak of the library).
- WS2812 (all backends): `ifspeed` was read inverted (`if (strcasecmp(...))` is true when the strings differ):
  `KHZ400` gave 800 kHz and `KHZ800` (the default) gave 400 kHz. A cfg that worked with the wrong value may need the
  other one now.
- REGO600 without valid items (or now without a UART port) crashed in begin/loop (`rego600` was nullptr).
- I2C_Master was registered without its function table: `list`, `raw` and `speed` answered FunctionTableNotFound.
  The scan (`#list`) answered `["0x38":"PCF8574x"]` (not valid JSON), now an object `{"0x38":"PCF8574x"}`.
  `DALHAL_I2C_Master_cmds.txt` shows the real syntax (`hal/read/string/<uid>#list`).
- Noticed, not changed: `hal/read/value` answers `"hex":00000000` without quotes (not valid JSON).
- `hal/meta/gpio/string` wrote every pin description with double quotes (`""OUT|IN""`, not valid JSON).
- pc_simulation CMake build: started from Git Bash, the compiler stops without a message on the first file
  (`Error 1` in make); from PowerShell/cmd it builds. Not a code problem.
- `hal/scripts/reload` answered `"info":"ok"` without `{}` (not valid JSON), now a JSON object.
- Noticed, not changed: a failing `hal/scripts/reload` leaves the scripts stopped (`ScriptBlocks::running = false`
  before the validation), the Scripts tab says so.

## 2026-11-27

### Added
- ESP-IDF: one HTTP server for everything, `ports/esp-idf/HttpServer` (esp_http_server on port 80).
  It only owns the server, the modules add their routes with `HttpServer::On()`; the GET fallback is kept last
  (esp_http_server matches in registration order). `/reset` is built in.
- The filesystems over HTTP, the same routes and answers on both backends (`ports/esp-idf/FS_Http`,
  Arduino `src/System/FS_Http`): `GET /fs/mounts`, `GET /fs/list`, `GET`/`PUT`/`DELETE /fs/file`,
  `POST /fs/mkdir`, `POST /fs/rename`, each with `fs=` (filesystem, `littlefs` when missing) and `path=`.
  An upload goes to `<path>.tmp` and replaces the file only when complete. Paths must be absolute, no `..`.
  HTTP and not WebSocket commands on purpose: a request gets its answer directly, simpler for the frontend.
  The filesystem selector, listing and the mounts come from the new portable `src/Support/FS_Json`
  (ESP32 Arduino, ESP8266, ESP-IDF), so every firmware gives the same JSON:
  `/fs/mounts` = `[{"fs":"littlefs","total":983040,"used":389120},{"fs":"sd",...}]` (only mounted ones),
  `/fs/list` = `[{"name":"cfg.json","dir":false,"size":2482}]`.
  `fs=sd` is the SD card (ESP32 with SDMMC on the Arduino core, when a card is mounted); SD on ESP-IDF is still to do.
- Arduino: `src/System/HttpServer` (`HttpServer::Get()`), the one `AsyncWebServer` on port 80, same idea as on ESP-IDF.
- Frontend with tabs (`tabs.js`, selected by the url hash `#console` / `#files`, the WebSocket is shared):
  - Console: the existing terminal, buttons and log.
  - Files (`files.js`, loaded when the tab is first shown, `css/files.css`), laid out as the old FSBrowser edit page:
    a fixed folder tree on the left with one root per mounted filesystem (flash, SD card), (expand/collapse, right click menu: upload here, new file/folder,
    rename/move, delete, download; drag and drop upload onto a folder), the ACE editor on the right
    (mode from the extension, Ctrl+S saves, JSON is checked before saving, `{ } format`), images are shown
    (small ones scaled up), other binary files as a hex dump. Filesystem usage in the header.
    ACE 1.36.2 is not in the firmware: it is loaded from cdnjs, else from LittleFS `/edit/ace.js` (as FSBrowser),
    else a plain textarea is used (failsafe AP without internet). `#files=/cfg.json` (or `#files=sd:/a.txt`)
    opens a file directly.
    Uses the `/fs/...` routes, so it is the same on the Arduino and the ESP-IDF firmware.
  - Unzip (`zip.js`, no library, ~2 kB gzip): a .zip from the computer (`⇪ unzip`, folder right click menu) or one
    on the device (click it: content preview, or right click `unzip into`) is unpacked in the browser into the
    current folder, folders are created, then the files are sent one by one with `PUT /fs/file`. One question when
    files already exist: overwrite them or keep them. `..`, `__MACOSX/` and `.DS_Store` are skipped.
    The zip table of content is parsed in JS, deflate is done by the browser (`DecompressionStream`), so it works
    offline too; stored and deflate entries, no ZIP64, no encryption. Tested against Python zipfile and Windows
    `Compress-Archive` zips, and on esp32dev (Arduino) through a real browser: byte identical files.
  - Download as zip (backup), the other way: `⬇ zip` in the toolbar (current folder) or `download as .zip` in the
    folder right click menu. The folder is read file by file and packed in the browser (`zip.js`: CRC32 in JS,
    deflate by `CompressionStream` when it makes a file smaller, UTF-8 names, empty folders kept); the root gives
    `dalhal-<fs>-<date>.zip`. Checked with Python `zipfile.testzip` and Windows `Expand-Archive`, and on esp32dev:
    a zip of the whole LittleFS made in the browser matched every file on the device.

- Config tab (`config.js`, `css/config.css`): a cfg.json editor in the "cfg::editor" layout of `html/cfgeditor/from claude ver3`
  (device tree left, form right, JSON panel, status bar), rewritten to follow the firmware exactly:
  - The schema comes from the running firmware (`hal/meta/reg/cfgschema`), the GPIO list from `hal/meta/gpio`,
    so the editor always matches the firmware it talks to; cfg is `/hal/cfg.json` via `/fs/...`.
  - Modes as in `ModeSelector::evaluate`: a conjunction with required must be there, one without must not,
    exactly one mode must match, an AllOfFieldsGroup counts only when complete. Choosing a mode adds/removes the fields.
  - Form per field type: GPIO select (only pins that can do the mode, boot strapping pins marked, users of a pin shown,
    a negative pin = disabled pin use as in the firmware), allowed values as select, one-of groups (e.g. refresh time
    unit + value), all-or-none groups, nested objects, child items (registry types and object arrays, e.g. 1-wire,
    TX433 units, HomeAssistant entities), REGO600 registers as toggle chips, uid path autocomplete, free JSON fields,
    unknown fields, comment items (strings) kept and editable. Optional fields can be removed (default used).
    Password/key fields are masked.
  - Live validation with the firmware rules (required, ranges with maxValue 0 = no limit, string lengths, hex bytes,
    uid max 8 and unique, GPIO capability and conflicts, constraints like minPulseLength < maxPulseLength, modes);
    errors under the fields, dots in the tree, a clickable problem list. Disabled devices give warnings only.
  - Add/duplicate/move/delete, import/export, `#config=uid:uid` links (the address follows the selection).
  - Save writes `/hal/cfg.json`. Apply writes `/hal/cfg.new.json`, lets the firmware validate and load it
    (`hal/config/reload/cfg.new.json`) and only then writes `/hal/cfg.json`; when the firmware refuses it, the
    running config stays and the new firmware log entries are shown. Files are written one root device per line
    (the firmware reserves about twice the file size in RAM to parse it).
  - Tested on esp32dev (Arduino) with the real 32 device config through a real browser: loads, validates (results
    match what the firmware reports), edits, mode changes, and a refused apply (device kept its config, showed why).
- `main.js`: `wsRequest(cmd, tag)` returns a Promise with the answer of a command (by its BlockStreamer tag);
  answers requested this way are not printed in the console log.
### Changed
- ESP-IDF: the WebSocket API (`/ws`) and the built in frontend moved from their own server on port 82 to the
  shared server on port 80. Files are looked up as: LittleFS `/api/...` override, built in frontend, any other
  LittleFS file (a folder gives its `index.htm`), else 404.
- ESP-IDF failsafe: no own server any more, it uses the same server (frontend, `/ws` in failsafe mode, `/fs/...`
  to fix a broken `cfg.json`, `/reset`) and mounts LittleFS for that.
- Arduino: everything on port 80 as well, no port to type any more. The WebSocket API (`/ws`, frontend fallback)
  is on the shared server instead of its own server on port 82; `main.h` has no own `webserver` any more.
  The file fallback is the same as on ESP-IDF (LittleFS `/api/...`, built in frontend, other LittleFS files, 404).
  Failsafe uses the same server.
- Arduino: the old FSBrowser (`FSBrowser.h`, `FSBrowserAsync.h`, moved to `attic/`) is gone, the Files tab replaces it.
  With it went its routes (`/edit`, `/list`, `/status`, `/upload`, `/mkdir`, `/sdcard_listfiles`) and the path
  prefixes `/LittleFS/...` and `/sdcard/...`: the filesystem is chosen with `fs=` instead.
  LittleFS is now mounted in `System::Setup()` and in failsafe (it was done by `FSBrowser::setup()`).
  `/` now shows the frontend (or LittleFS `/api/index.html`), an old LittleFS `/index.htm` is at `/index.htm`.
- The PC simulation keeps its own port (82 by default, `WebSocketAPI::setup(port)`), as port 80 is often taken on a PC.
- Frontend `main.js`: the WebSocket connects to the server the page came from (was always port 82).
- ESP-IDF build: the frontend is regenerated on every build (`extra_scripts = pre:../../tools/gen_frontend.py`
  in `targets/esp-idf/platformio.ini`, the generator finds the repo root from there), before it was only
  regenerated on a clean build. For plain `idf.py` builds cmake re-runs when a `www/` file changes.

### Tested on hardware (esp32dev, ESP-IDF firmware)
- USB flash, boot, WiFi STA with the credentials stored by the Arduino firmware, LittleFS with the existing files, NTP.
- GPIO list with the new board define: the tri-state and pin reservation errors are gone.
- WebSocket API on port 82: `system/info`, `system/heap`, "normal mode" greeting.
- OTA with espota (no password): image received, MD5 ok, booted from the other app partition.
- Failsafe: `system/EnterRecoveryMode` aborts, the next boot starts failsafe (WiFi, OTA, page on port 80,
  WebSocket with "failsafe/recovery mode is active", commands work), `/reset` returns to normal mode.
- Shared server on port 80 (OTA update): frontend, `/ws` commands, upload/download/delete with `/fs/file`,
  LittleFS files by path, 404, failsafe on port 80 including `/fs/file`, `/reset` back to normal mode.
- Not verified yet: HomeAssistant/MQTT and devices, because the test config uses device types that are not
  ported yet (1WTG, DHT, I2C, WS2812) and an invalid config is not loaded at all.

- Noticed, not changed: `DeviceManager::ParseJSON` clears all GPIO reservations before it validates, so a refused
  `hal/config/reload` leaves the running devices without their reservations (only the duplicate check of the next load is affected).
### Fixed
- **LittleFS lost on esp32dev** when going from the ESP-IDF firmware back to the Arduino firmware: esp_littlefs 1.23
  (ESP-IDF build) writes on-disk version 2.1 and upgrades the filesystem on the first write, the Arduino core 2.0.18
  is built with `CONFIG_LITTLEFS_DISK_VERSION_2_0` and can not mount 2.1, and `LittleFS.begin(formatOnFail = true)`
  then formatted it. The ESP-IDF build now uses the same on-disk version (`CONFIG_LITTLEFS_MULTIVERSION=y`,
  `CONFIG_LITTLEFS_DISK_VERSION_2_0=y`), so both firmwares can be flashed in turn without losing files.
- Arduino: `/` gave 404, the file fallback did not map `/` to the built in `index.html` (ESP-IDF did).
- ESP-IDF: the WebSocket of the frontend could not connect after the Files tab was used: lwIP had only
  10 sockets, httpd (7 connections + 2 internal) and OTA took them all, so accept() failed (ENFILE) before httpd
  could drop its oldest connection. Now `CONFIG_LWIP_MAX_SOCKETS=20` and httpd `max_open_sockets = 12`;
  tested with 14 keep-alive connections open: WebSocket, HTTP and OTA still work.
  (OTA needs a free socket too, so it also failed in that state.)
- Log entries on the serial port now end with a newline (they were printed on one long line, also on Arduino).

## 2026-11-26

### Added
- **Network on ESP-IDF** (step 4a): `ports/esp-idf/WiFi`, the part of the Arduino WiFi API that DALHAL uses, on esp_wifi/esp_netif,
  so `WiFiConnectionManager`, `WiFiLink`, the config portal AP, the failsafe AP and the `wifi/...` commands are built unchanged.
  Credentials live in esp_wifi's NVS storage, the same as arduino-esp32, so the Arduino and the ESP-IDF firmware share them.
  `ports/esp-idf/WiFiClient`: TCP client on lwIP sockets (`Network::TcpClient`).
- **Web server and WebSocket on `esp_http_server`** (step 4b): port 82, `/ws`, LittleFS `/api/...` before the built in frontend (gzip),
  commands through the `CommandExecutor` queue, `Broadcast` to all clients, safe from any task.
- **OTA on ESP-IDF** (step 4c): `ports/esp-idf/ArduinoOTA` speaks the espota protocol of arduino-esp32 (port 3232, optional password),
  firmware and filesystem images, the MD5 is checked before anything is activated. `pio run -t upload` with an IP works as before.
- **Failsafe on ESP-IDF** (step 4d): after a crash only the network failsafe, OTA, an HTTP page on port 80 (`/`, `/reset`) and the
  WebSocket API in failsafe mode are started, restart after 10 minutes, as on the Arduino target. `system/EnterRecoveryMode` over WebSocket.
- **HomeAssistant on ESP-IDF**: MQTT via the PubSubClient fork on `Network::TcpClient`.
- `Platform::ResetWasCrash()`, `ResetReasonStr()`, `FlashSize()`, `BackendName()`, `DALHAL_HAS_WIFI` capability macro.
- **Command API over the serial console on ESP-IDF** (step 3c): `CommandExecutor` and `SerialAPI` are built on ESP-IDF.
  `app_main` uses the same `DALHAL::begin()` / `DALHAL::loop()` (`src/DALHAL/DALHAL.cpp`) as the Arduino target,
  plus HeartbeatLed and Scheduler. Firmware: 507 KB flash.
- `system/info` on ESP-IDF returns chip, framework and heap.
- NTP on ESP-IDF via `esp_sntp`, same time zone and servers as on Arduino (needs the network, step 4).
- `[env:pc_sim_debug]`: PC simulation with `-O0 -ggdb` for gdb, its own build folder so switching does not rebuild everything.

### Changed
- `IPAddress` in `ports/common` behaves like Arduino's: `uint32_t` conversion, `fromString`, `==`, printable with `Serial.print`.
- WiFi commands are guarded by `DALHAL_HAS_WIFI` (Arduino core and ESP-IDF), not by the backend.
- `PubSubClient_ErrorStrings.h` (lib fork) includes `<WString.h>` instead of guessing what `__FlashStringHelper` is.
- **`SerialAPI` reads lines without blocking**: characters are collected until `\n`, then the command runs.
  Before, `Serial.readStringUntil` could block the main loop for up to one second.
  A command now needs a line ending (the PlatformIO monitor sends CR LF on Enter). Lines over 1024 chars are discarded.
- WiFi commands (`wifi/scan`, `wifi/set_b64`, `wifi/set_json`) only exist on the Arduino backend, as on PC.
- `DALHAL_WebSocketAPI.cpp` (ESPAsyncWebServer) is only built on the Arduino backend.

### Fixed
- First hardware run of the ESP-IDF firmware (esp32dev, USB flash): boots, WiFi STA, LittleFS with the existing
  files, NTP, WebSocket API and `system/info` work. Problems found and fixed:
  - OTA stopped with "Receive Failed": `WiFiClient::available()` uses `ioctl(FIONREAD)`, which lwIP only
    supports with `CONFIG_LWIP_SO_RCVBUF=y` (now in `sdkconfig.defaults`). This also affected MQTT.
  - OTA erased the whole image area in `esp_ota_begin` before receiving, now `OTA_WITH_SEQUENTIAL_WRITES`
    (erase per sector while writing, as Arduino `Update`).
  - No board define on ESP-IDF, so the GPIO list was wrong ("GPIO_PIN mask error", "Pin to reserve - not found").
    The component now defines `DALHAL_BOARD` from `IDF_TARGET` (esp32 = `ESP32DEV`), overridable.
- `system/info` answers again (it returned an empty string since the old `Info::getESP_info()` was commented out):
  now `Info::getInfo(sbs)` (was `getESP_info()`), streamed with `BlockStreamer` like the other commands, the same on every platform via `Platform::`
  (chip, framework, build version, uptime, reset reason, heap, flash size, LittleFS total/used).
- `DALHAL_HA_DeviceDiscovery`: `%.*s` got a `uint32_t` precision, it must be `int` (wrong on 32 bit ARM/RISC-V).
- `DeviceUID`: `%X` for `uint32_t`, now `PRIX32`. `esp_read_mac` needs `<esp_mac.h>` since ESP-IDF 5.
- Two more `JsonVariant` temporaries bound to references (HomeAssistant schema).

### Build and tooling
- **pioarduino removed from the PlatformIO installation.** The penv had both the `platformio` and the `pioarduino`
  package installed into the same module folder. pioarduino's IDE generator together with the original's
  `.gitignore` template overwrote the project `.gitignore` every time VS Code regenerated IntelliSense
  (this staged `secrets/` once, nothing was committed). Now only the original `platformio` 6.2.0 is installed,
  it never overwrites an existing `.gitignore`. Do not install pioarduino again, ESP-IDF comes from the official
  `platformio/platform-espressif32`.

---

## 2026-11-25

### Added
- **Platform contract** ([PLATFORM_CONTRACT.md](PLATFORM_CONTRACT.md)): layers A (pure software) to E (platform specific),
  what each backend must provide, port layout and platform macros.
- **Platform layer (layer E)** in `src/System/Platform/`:
  - `Platform.h`: `DALHAL_PLATFORM_*` (chip) and `DALHAL_BACKEND_ARDUINO / _ESPIDF / _PC` (what provides the Arduino subset),
    `Restart()`, `Abort()`, `FreeHeap()`, `LargestFreeBlock()`, `ChipName()`.
  - `Pwm`: PWM output for arduino-esp32 2.x and 3.x, ESP-IDF (LEDC driver), ESP8266 and PC.
  - `FastGpio`: fast GPIO with edge interrupts and ISR safe writes (was direct ESP-IDF `gpio_*` calls in the devices).
- **Port layout** (step 2):
  - `ports/common`: platform independent Arduino subset (`String`, `Print`, `IPAddress`, `pgmspace.h`, `ArduinoCommon.h`, `WProgram.h`).
  - `ports/pc`: PC implementations (time, sockets, files, `Serial`, `DALHAL_WebSocketAPI_PC`).
  - `ports/pc/stubs`: fake hardware drivers for the simulation.
  - `ports/esp-idf`: `Arduino.h` (esp_timer, FreeRTOS, gpio driver, console `Serial`), `LittleFS` (on esp_littlefs,
    same partition and mount point as arduino-esp32), `Ticker` (esp_timer), placeholder WebSocket API.
  - `attic/`: files nothing referenced any more, kept for review.
- **ESP-IDF target** `targets/esp-idf` (steps 3a/3b): own small PlatformIO project with `framework = espidf`
  (official espressif32 platform, ESP-IDF 5.5), also buildable with `idf.py`. Core, JSON config, script engine and the basic
  devices build and link. Devices without ported drivers or network are left out of the registry on ESP-IDF
  (`DALHAL_REGISTRY_ARDUINO_ONLY_DEVICES`).
- `[env:pc_sim]` in `platformio.ini` works (was broken), gives IntelliSense for the PC code. `tools/pio_native.py` adds the
  sources outside `src/`.
- `DALHAL_WebSocketAPI_Backend.h`: one header that picks the WebSocket API of the current backend.

### Changed
- **Arduino `String` removed from the DALHAL core**:
  - `ZeroCopyString` can point straight at flash strings (`F("...")`). On ESP8266 the sinks copy straight from flash,
    on all other targets this costs nothing.
  - ~190 `String(F(...)).c_str()` replaced by `F(...)` or `ToStdString(F(...))`.
  - Own helpers (`b64urlEncode`, `convertISO88591toUTF8`, `getSSID` ...) use `std::string`.
  - 40 headers had `#include <Arduino.h> // Needed for String class`, removed or moved to the .cpp with what is really used.
  - `String` is only left in Arduino platform code (web server, WiFi, HTTP client, OTA, FSBrowser).
- Guards that meant "there is a separate flash string type" test `DALHAL_FLASH_STRING_IS_CHAR` instead of "not PC".
- PC port renamed `DALHAL_WebSocketAPI_Windows` → `DALHAL_WebSocketAPI_PC`.
- `PWM_Servo`, `Actuator`, `LatchingRelay` use `Platform::Pwm` / `Platform::FastGpio` instead of ESP-IDF and ledc calls.
- `Info::getESPVariant()` (always returned "") replaced by `Platform::ChipName()`.
- The PC simulation serves the real frontend from `FrontendFiles/www` (gzip), so the web UI can be developed without flashing.

### Fixed
- Actuator: drive to max set the wrong direction. LatchingRelay: drive to set had the wrong data level.
- Actuator / LatchingRelay: the end stop ISR could disable the wrong interrupt.
- `GPIO_Manager`: a `std::string` was constructed from `nullptr` (undefined behaviour on every platform).
- `DALHAL_Value`: `%d` / `%u` for `int32_t` / `uint32_t`, which are `long` on Xtensa, RISC-V and ARM, now `PRId32` / `PRIu32`.
- REGO600: an error message printed 16 copies of a char on PC instead of a hex number.
- Six places bound a `JsonVariant` temporary to a reference, now by value.
- PC simulation build fixed (includes, `String` class, renamed script engine functions).

### Build and tooling
- `output.map` (linker map) is in `.gitignore`.
- The PC builds need the local patches of `Time` in `.pio/libdeps/esp32dev` for CMake; `pc_sim` in PlatformIO uses the
  original library with `-D __time_t_defined` and `WProgram.h` instead.

---

## 2026-11-24

### Added
- **Network abstraction** `src/System/Network`: `Network::IsUp()`, `LocalIP()`, `HostByName()`, `Network::TcpClient`,
  up/down events, failsafe start. Links: `WiFiLink` (wraps `WiFiConnectionManager`, config portal only with WiFi)
  and `EthW5500Link` (W5500 in MAC raw mode under lwIP, static fallback IP from build flags, not compiled yet).
  HomeAssistant, ThingSpeak, REST and OTA use it instead of WiFi directly.

### Fixed
- HomeAssistant: re-subscribes to the command topics after an MQTT reconnect (switches stopped reacting).
