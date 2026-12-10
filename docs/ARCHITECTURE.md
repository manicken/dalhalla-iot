# How DALHAL works

This document describes DALHAL as a whole: what runs on the device, in which order, and how the parts talk to each
other. For the file formats see [CONFIGURATION.md](CONFIGURATION.md), for the commands [API.md](API.md), for the
script language [SCRIPTING.md](SCRIPTING.md).

## The idea

Most ESP firmwares describe the device in the firmware: features are compiled in (Tasmota, ESPHome) or plugins are
compiled in and set up in forms (ESPEasy). DALHAL moves the description into data on the device:

| Layer | Where | Changed by |
|---|---|---|
| firmware: drivers, device types, script engine, API, GUI | flash, app partition | OTA, rarely |
| system config: SD card, buses, W5500, boot display | `/sys/cfg.json` | GUI *System* tab, needs a restart |
| device config: which devices exist, pins, names, services | `/hal/cfg.json` | GUI *Config* tab, reload without restart |
| logic: what happens when | `/scripts/*.txt`, `/schedule/list.json` | GUI *Scripts* / *Files* tab, reload without restart |

So the same firmware runs on a henhouse controller, a heat pump interface and a test board. Only the files differ.

## Layers in the source

```text
src/App            boot order, network event handling, scheduler functions
src/DALHAL         the framework
  Core             Device base class, DeviceManager, UID, HALValue, JSON schema/validation, GPIO manager, reactive events
  Devices          one folder per device family, each type registered in Devices/_Registry
  Drivers          low level drivers (1-Wire, DHT, SSD1306, SD, ...)
  ScriptEngine     tokenizer, parser, validator, runtime
  API              CommandExecutor (command tree), BlockStreamer, SerialAPI, WebSocket API + web frontend
src/System         network (WiFiLink, EthW5500Link), HTTP server, OTA, recovery updater link, platform layer
src/Scheduler      time based jobs (TimeAlarms)
ports/esp-idf      Arduino-like API (Serial, WiFi, LittleFS, ...) written on plain ESP-IDF
targets/           ESP-IDF projects: esp-idf (DALHAL), recovery (the updater)
pc_simulation      the same runtime on Windows/Linux
```

DALHAL's own code uses a small Arduino-like API. On ESP32 that API is provided by `ports/esp-idf`, a thin layer on
ESP-IDF (no Arduino core). On the PC it is provided by `pc_simulation`. What a port must provide is listed in
[PLATFORM_CONTRACT.md](PLATFORM_CONTRACT.md).

## Flash layout and updates

```text
0x1000/0x0  bootloader
0x8000      partition table
0x9000      nvs        Wi-Fi settings, survives updates
            otadata    which app boots
0x10000     factory    recovery updater (~700 KB)
0xD0000     ota_0      DALHAL
            coredump   last crash
            spiffs     LittleFS: /hal, /sys, /scripts, /schedule, /api/ext (GUI extensions)
```

- **Recovery updater** (`targets/recovery`): a small ESP-IDF app with Wi-Fi/W5500, an upload web page, espota
  support and Wi-Fi setup over serial. DALHAL restarts into it for an update (`system/update`, or the espota
  invitation). It writes the new DALHAL into `ota_0` and boots it.
- **No rollback, a fallback to the updater**: there is only one app partition, so there is no older DALHAL to go
  back to. A new DALHAL image is "pending" until its network is up, then it confirms itself
  (`RecoveryUpdater::ConfirmApp`). If it crashes or hangs before that, the bootloader marks it invalid and starts the
  recovery updater, which stays reachable on the network (and over serial for Wi-Fi setup) until a working image is
  uploaded. The device is never left without a way to update it.
- **Failsafe mode**: if DALHAL crashes repeatedly, the next boot skips the configuration and starts only the network
  (access point `DALHAL-App-Crashed-<MAC>` plus the known Wi-Fi), OTA, HTTP and the file routes, for 10 minutes. So a
  bad `/hal/cfg.json` or script can always be fixed or removed over the network.
- One image per board (`full_<board>`) holds all of it for the first flash over USB.

See [targets/recovery/README.md](../targets/recovery/README.md).

## Boot sequence

`App::Setup` (`src/App/App.cpp`):

1. `Network::PreInit`; all usable GPIOs are set to inputs (tri-state), so nothing drives a pin before its device
   owns it.
2. Crash check. After repeated crashes: failsafe mode (see above) and stop here.
3. Mount LittleFS. Load `/sys/cfg.json` (`SystemConfig`): SPI buses, SD card, W5500, boot display. Their pins are
   reserved for the rest of the run. A missing or broken system config is logged and the board defaults are used.
4. `Network::Begin`: Wi-Fi and/or W5500. Every time the network comes up (`onNetworkEvent(Up)`): WebSocket API, NTP,
   ArduinoOTA, `ConfirmApp`, scheduler, HTTP file routes.
5. Heartbeat LED, web routes.
6. `DALHAL::begin()`: `DeviceManager::init` reads and validates `/hal/cfg.json` and creates the device tree, then
   the script engine validates and loads the active scripts.
7. Main loop: OTA, heartbeat LED, scheduler, `DALHAL::loop` (command queue, every device's `loop`, script engine,
   serial API), network.

Nothing in DALHAL blocks: devices are state machines that do a small step in `loop()` (e.g. a 1-Wire group starts a
conversion, then reads the result some hundred milliseconds later).

## The device tree

Everything that scripts, the GUI and services can address is a `Device` (`src/DALHAL/Core/Types/DALHAL_Device.h`):

- a **type** (`DIN`, `1WTG`, `I2C`, `HOMEASSISTANT`, ...)
- a **UID**: up to 8 ASCII characters, stored as one `uint64_t`, so lookups compare integers
- optional **child devices**: a 1-Wire group has buses, a bus has sensors; an I2C bus has a display and port
  expanders. A path joins UIDs with `:`, e.g. `temps:a:b`
- a **value** (`HALValue`: uint, int, float or bool), read with `#` omitted, e.g. `temps:a:b`
- **named functions**: `hum#humidity`, `neo#color`, `tx433:kok#on`. Each function says whether it can be read,
  written, executed, and used with a bracket index (`arr[3]`)
- **reactive events** (see below)
- `begin()` and `loop()`

### Registry and schema

Each type is registered in `src/DALHAL/Devices/_Registry` with:

- its name and a create function
- its **JSON schema**: the fields, their types, ranges and defaults, and which fields are pins (and what the pin is
  used for: input, output, ADC, ...)
- its functions and events

The schema is used twice: on the device to validate `/hal/cfg.json`, and by the GUI (`hal/meta/reg/cfgschema`) to
build the config forms, the pin pickers and the help. So a new device type gets its GUI form for free.

### Loading a configuration

`DeviceManager` (`src/DALHAL/Core/Manager`):

1. Reads `/hal/cfg.json`. Strings in arrays are comments, `"disabled": true` items are skipped.
2. Validates every item against its schema, and every pin against the GPIO manager (exists on this chip, allowed for
   that use, not used twice, not reserved by `/sys/cfg.json`). Errors name the item and the field.
3. Only if all of it is valid: the old tree is deleted, the new devices are created and `begin()` runs.

So a bad config never leaves a half-built device. `hal/config/reload` does this at runtime; scripts are reloaded
after it, because they hold references to devices.

## Reactive events

A device that supports events keeps a counter per event (`ValueChange`, `StateChange`, `Write`, `Exec`,
`CycleComplete`, `ReadError`, ...). Firing an event is one increment, also from an interrupt. A listener (a script
`on` block, a Home Assistant entity, ThingSpeak) keeps the last seen count and checks it in its own loop. So:

- no callbacks, no allocation and no queue when an event fires
- a listener never misses that something happened, even if it happened several times between two checks
- devices do not know their listeners

Which events a type supports is set per type at compile time (`DALHAL_REACTIVE_CFG_<TYPE>` in
`src/DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h`), so types without listeners cost nothing.
`hal/meta/reg/events` lists them.

## Script engine

`src/DALHAL/ScriptEngine`. Scripts are listed in `/scripts/list.txt` and loaded after the configuration:

1. **Tokenise**: comments are removed, line continuations joined.
2. **Validate**: syntax, every device path exists, every function exists and allows the use (read/write/exec),
   every event exists on that device. All scripts are validated before any runs.
3. **Compile**: expressions are converted to RPN, device references are resolved to direct pointers (or function
   pointers), so the runtime does not search names.
4. **Run**: in every main loop iteration each `on` block checks its event; if it fired, the block runs.

If one script is invalid, none of the new ones is loaded, the error names the file, line and column, and the scripts
loaded before keep running (unless a config reload replaced the devices they use). The GUI *Scripts* tab runs
the same validation (`hal/scripts/check`) before saving.

## Command API

All control goes through one command tree (`src/DALHAL/API/DALHAL_CommandExecutor.cpp`):

```text
hal/read/value/temps:a:b          system/info          wifi/scan
hal/write/value/led/1             hal/config/reload    help
```

It is used by:

- the WebSocket at `ws://<ip>/ws` (the GUI)
- the serial port (USB-UART or USB-Serial/JTAG)
- the scheduler (`halcmd`)
- Home Assistant entities (`target` of a switch/number/button)

Answers that are larger than one line are sent as **BlockStreamer** frames (`start_chunked` … `end_chunked`, with a
tag and a data type), written straight from the device to the output in small pieces, so a large JSON answer needs no
large buffer. See [API.md](API.md).

## Web GUI

The frontend (`src/DALHAL/API/WebSocket/FrontendFiles/www`) is plain JavaScript without a framework or build step.
It is gzipped into the firmware and served on port 80; the device needs no files on LittleFS for it. Everything goes
over the one WebSocket. Tabs: Console, Files, Config, System, Scripts, Import/Export, System Info, and extensions.
GUI extensions are folders on LittleFS (`/api/ext/<name>/`) that add tabs (see [EXTENSIONS.md](EXTENSIONS.md)).
Details: [GETTING_STARTED.md](GETTING_STARTED.md).

## Network

`src/System/Network`: a link layer with `WiFiLink` and `EthW5500Link`. The rest of the firmware only sees "network
up/down" and an IP. Wi-Fi credentials are in NVS, so they survive firmware updates and full image uploads. Ways to
set them:

1. over serial: `wifi/set_b64/...`, used by [InitialCfgGui](../InitialCfgGui/README.md); also in the recovery updater
2. the GUI *WiFi* button
3. the access point `DALHAL-App-Failsafe-<MAC>`, opened when there is no network

W5500 Ethernet is configured in `/sys/cfg.json`.

## Memory

DALHAL avoids `std::string`, `std::vector` and heap use in loops:

- `ZeroCopyString` (a string view with split and number parsing) is used for all command and config parsing
- the device tree and scripts are allocated once at load, as arrays of exactly the needed size, and freed as a whole
- answers are streamed (BlockStreamer, `StringBuilderStreamer`) instead of built in memory

## PC simulation

`pc_simulation` builds the same `src/DALHAL` for Windows (MinGW) or Linux, with simulated GPIO, a WebSocket server
and the files of `pc_simulation/hal` and `pc_simulation/scripts`. The GUI works against it as against a device. It is
used to debug the script engine and the config loader with gdb.
