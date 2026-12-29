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
| logic: what happens when | `/scripts/*.txt`, `SCHEDULER` devices in `/hal/cfg.json` | GUI *Scripts* / *Files* tab, reload without restart |

So the same firmware runs on a henhouse controller, a heat pump interface and a test board. Only the files differ.

## Layers in the source

```text
src/App            boot order, network event handling
src/DALHAL         the framework
  Core             Device base class, DeviceManager, UID, HALValue, JSON schema/validation, GPIO manager, reactive events
  Devices          one folder per device family, each type registered in Devices/_Registry
  Drivers          low level drivers (1-Wire, DHT, SSD1306, SD, ...)
  ScriptEngine     tokenizer, parser, validator, runtime
  API              CommandExecutor (command tree), BlockStreamer, SerialAPI, WebSocket API + web frontend
src/System         network (WiFiLink, EthW5500Link), HTTP server, OTA, recovery updater link, platform layer
ports/esp-idf      Arduino-like API (Serial, WiFi, LittleFS, ...) written on plain ESP-IDF
targets/           one PlatformIO project per target: esp-idf (DALHAL), recovery (the updater), teensy,
                   teensy-recovery, esp8266, pc (the same runtime on Windows/Linux); the root platformio.ini
                   has one env per target that builds it there
```

DALHAL's own code uses a small Arduino-like API. On ESP32 that API is provided by `ports/esp-idf`, a thin layer on
ESP-IDF (no Arduino core). On the PC it is provided by `ports/pc` (the target is `targets/pc`). What a port must provide is listed in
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
            spiffs     LittleFS: /hal, /sys, /scripts, /api/ext (GUI extensions)
```

- **Recovery updater** (`targets/recovery`): a small ESP-IDF app with Wi-Fi/W5500, an upload web page, espota
  support and Wi-Fi setup over serial. DALHAL restarts into it for an update (`system/update`, or the espota
  invitation). It writes the new DALHAL into `ota_0` and boots it.
- **No rollback, a fallback to the updater**: there is only one app partition, so there is no older DALHAL to go
  back to. A new DALHAL image is "pending" until its network is up, then it confirms itself
  (`RecoveryUpdater::ConfirmApp`). If it crashes or hangs before that, the bootloader marks it invalid and starts the
  recovery updater, which stays reachable on the network (and over serial for Wi-Fi setup) until a working image is
  uploaded. The device is never left without a way to update it.
- **Failsafe mode** (in DALHAL itself, not in the updater): after a crash (panic or watchdog reset) the next boot
  does not start DALHAL's devices and scripts, as they may be what crashed. It saves the core dump to
  `/last_core.dump` and starts only the ways in: the network (access point `DALHAL-App-Crashed-<MAC>` plus the known
  Wi-Fi), OTA, the HTTP server with the built in GUI and the WebSocket API in failsafe mode, and the file routes. After
  10 minutes it restarts normally. So whatever made the device crash (a config, a script, a file) can always be fixed
  or removed over the network.
  The failsafe code has to be in DALHAL, as it uses parts of the API (WebSocket, file routes, GUI).

- One image per board (`full_<board>`) holds all of it for the first flash over USB.

The two protect against different things: the updater against a firmware that is broken from the start, failsafe
mode against a working firmware that crashed because of what it was given to run.

### How an OTA update runs

DALHAL never writes a new firmware itself (when the recovery updater is there): it hands the update over to the
updater by restarting into it. Despite its name, updating is what the updater does most of the time; recovering a
broken app is the exception. With only one app partition DALHAL can not overwrite itself, so the updater is also what
makes OTA possible at all: a device can only be updated over the network when this safety net is on it.

With PlatformIO / espota (`upload_port = <device-ip>`):

1. espota.py sends its UDP invitation to DALHAL, which runs as usual (also in failsafe mode).
2. DALHAL's ArduinoOTA calls `onInvitation` (`src/App/App.cpp`): `RecoveryUpdater::Request()` writes
   `recovery`/`req` = 1 to NVS, makes the factory partition the boot partition and restarts. DALHAL does not answer
   the invitation.
3. espota.py tries again every 10 s (up to 10 times); now the recovery updater answers and receives the image.
4. The updater checks it (flash size on the first block, then `esp_image_verify` with checksum, SHA-256 and chip id),
   writes `ota_0`, makes it the boot partition and restarts. About 37 s in all.
5. The new DALHAL is pending and confirms itself when its network is up (see above).

From the browser or curl:

1. The "start the updater" button in the System Info tab, or the command `system/update`, does the same restart.
2. Upload on the updater's page `http://<device-ip>/`, or `curl --data-binary @firmware.bin http://<device-ip>/update`
   (`?target=fs` for a LittleFS image).
3. Without an upload for 10 minutes the updater starts DALHAL again (when it is valid).

Without a recovery updater (the old layout with two app partitions, only while a device is migrated) DALHAL's own
ArduinoOTA writes the other app partition directly. Details: [targets/recovery/README.md](../targets/recovery/README.md).

### A firmware for the wrong board over OTA

Four checks stand between a wrong image and a device that can not be reached, and the last two are part of ESP-IDF
and the bootloader, not of DALHAL:

1. **Before the upload**: the build compares its env with the device (`tools/dalhal_target_check.py`, it asks the
   device by `system/info` when the upload port is an IP) and stops on a mismatch.
2. **Flash size**: the recovery updater (and DALHAL's own OTA) refuses an image whose header asks for more flash than
   the chip has (`ImageFitsChip`), on the first block.
3. **Chip**: before the new image is made the boot partition, `esp_image_verify` checks it, also its chip id against
   the chip it runs on. An ESP32 image on an ESP32-C3/C6 (or the other way) is "not valid", is never booted, and
   the DALHAL already there keeps running. The bootloader checks the chip id again before it starts an app.
4. **Pending until the network is up**: should a wrong image get through anyway, it crashes long before its network
   is up (an image for another CPU architecture, Xtensa vs RISC-V, at its first instruction). It is still pending, so
   at the next boot the bootloader marks it invalid and starts the recovery updater, where the right image can be
   uploaded. It is not started again, so there is no crash loop.

The only repeated cycle left is a firmware that confirms itself (its network came up) and crashes later: crash,
failsafe mode for 10 minutes, normal start, crash. That is intended: the device is reachable most of the time, and
failsafe mode takes an OTA update.

See [targets/recovery/README.md](../targets/recovery/README.md).

## Boot sequence

`App::Setup` (`src/App/App.cpp`):

1. `Network::PreInit`; all usable GPIOs are set to inputs (tri-state), so nothing drives a pin before its device
   owns it.
2. Crash check: was the last reset a panic or a watchdog? Then failsafe mode (see above) and stop here.
3. Mount LittleFS. Load `/sys/cfg.json` (`SystemConfig`): SPI buses, SD card, W5500, boot display. Their pins are
   reserved for the rest of the run. A missing or broken system config is logged and the board defaults are used.
4. `Network::Begin`: Wi-Fi and/or W5500. Every time the network comes up (`onNetworkEvent(Up)`): WebSocket API, NTP,
   ArduinoOTA, `ConfirmApp`, HTTP file routes.
5. Heartbeat LED, web routes.
6. `DALHAL::begin()`: `DeviceManager::init` reads and validates `/hal/cfg.json` and creates the device tree, then
   the script engine validates and loads the active scripts.
7. Main loop: OTA, heartbeat LED, `DALHAL::loop` (command queue, the time service, every device's `loop` (the
   `SCHEDULER` devices among them), script engine,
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

Control from outside the device goes through one command tree (`src/DALHAL/API/DALHAL_CommandExecutor.cpp`):

```text
hal/read/value/temps:a:b          system/info          wifi/scan
hal/write/value/led/1             hal/config/reload    help
```

It is used by:

- the WebSocket at `ws://<ip>/ws` (the GUI)
- the serial port (USB-UART or USB-Serial/JTAG)

The command tree parses text on every call. It is for people and outside programs, not for the device's own parts.

Answers that are larger than one line are sent as **BlockStreamer** frames (`start_chunked` … `end_chunked`, with a
tag and a data type), written straight from the device to the output in small pieces, so a large JSON answer needs no
large buffer. On the WebSocket every frame carries the request id of its command, so a command can also answer
later (asynchronously) without mixing with others. See [API.md](API.md).

## Direct device access inside the device (CDR / CDW / CDE / CDA)

Everything inside the device that uses another device holds one of these (`src/DALHAL/Core/Types`), the smallest
that does the job:

| Class | Does | Holds |
|---|---|---|
| `CachedDeviceRead` (CDR) | read | a handler + its context: the device's `HALValue`, or the device + read function, or a bracket read with a CDR for the index |
| `CachedDeviceWrite` (CDW) | write | the same for writing (write function, `HALValue`, bracket write) |
| `CachedDeviceExec` (CDE) | exec | the device + the exec function (no allocation) |
| `CachedDeviceAccess` (CDA) | read and write | a CDR + a CDW from the same path, and the device |

It is set once from a path (`temps:a:b`, `hum#humidity`, `arr[3]`) when the config or the script is loaded. A read,
write or exec then costs one call through a function pointer, with no parsing, no search and no checks of which way
to go. An unknown path or function is an error at load time.

Used by:

- scripts: CDR for every device reference in an expression, CDW for `x = ...`, CDA for `x += ...` (and the other
  compound assignments), CDE for `x#func()`
- Home Assistant entities: CDR for `source` (sensor, binary sensor), CDA for switch/number, CDE for button and
  momentary switch
- ThingSpeak fields and SSD1306 display fields (`source`): CDR; buttons (`on_press` toggle): CDA
- `SCHEDULER` items (`target`): CDW with `value`, CDE without

Because the objects hold pointers to devices, they are rebuilt whenever the devices are: a config reload recreates
the devices together with the services that use them, and removes the loaded scripts before they are loaded again.

## Web GUI

The frontend (`APIFrontendFiles/` in the repo root, without its `ext/` folder) is plain JavaScript without a framework or build step.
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

`targets/pc` builds the same `src/DALHAL` for Windows (MinGW) or Linux, with simulated GPIO, a WebSocket server
and `targets/pc/fs` as its LittleFS (`hal/`, `scripts/`; start argument `--fs=<dir>` for another one). The GUI works against it as against a device. It is
used to debug the script engine and the config loader with gdb.
