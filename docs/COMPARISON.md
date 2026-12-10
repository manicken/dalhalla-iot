# DALHAL compared with Tasmota, ESPEasy and ESPHome

Tasmota, ESPEasy and ESPHome are mature and widely used, with far more supported hardware and users than DALHAL. This
page explains where DALHAL takes a different approach, and why, not that one is better in general. Details of the
other projects change over time; check their documentation for the current state.

## In short

| | Tasmota | ESPEasy | ESPHome | DALHAL |
|---|---|---|---|---|
| Device described by | firmware build + GPIO template (web UI) | firmware build + tasks set up in web forms | YAML file, compiled into the firmware | JSON device tree on the device |
| Change hardware or function | web UI / commands, often a restart; new sensor types need another build | web UI, per task | edit YAML, compile, flash (OTA) | edit config in GUI, reload without restart |
| Structure | flat: GPIO → function | flat: numbered tasks with up to 4 values each | components with ids | tree: buses → groups → sensors, addressed by path (`temps:a:b`) |
| Logic | Rules; Berry scripting on ESP32 | Rules (text, interpreted per event) | automations and C++ lambdas, compiled | scripts, validated and compiled when they load |
| Validation | at runtime, per command | at runtime, per form | at compile time, strong | when loading, against a schema; all-or-nothing |
| Home Assistant | MQTT (Tasmota integration) | MQTT / controllers | native API (and MQTT) | MQTT discovery |
| Main focus | ready made firmware for consumer devices | flexible sensor firmware without programming | HA integrated devices built from config | one firmware, many custom devices, changed at runtime |

## Where DALHAL differs

### 1. The device is data, not a build

ESPHome turns a YAML description into a firmware: everything is checked at compile time and the result is small and
fast, but every change means compile and flash. Tasmota and ESPEasy ship prebuilt firmwares in which drivers are
compiled in; the GPIO mapping and the tasks are set at runtime, but a sensor type that is not in the build needs
another build.

DALHAL keeps all supported device types in one firmware per board and describes the actual device in
`/hal/cfg.json`. Adding a sensor, moving it to another pin or adding a Home Assistant entity is a config change that
is loaded while the device runs, without a restart. Ten devices of different function can run the same binary, so an
update is the same for all of them.

The cost: the firmware contains drivers a given device does not use, so it needs ESP32 class flash and RAM.

### 2. A device tree instead of a flat list

ESPEasy has numbered tasks with a fixed number of values; Tasmota maps GPIOs to functions. DALHAL models what is
really there: an I2C bus holds a display and port expanders, a 1-Wire group holds buses that hold sensors, a heat
pump interface holds its registers, a Home Assistant item holds its entities. Each node has a short UID and is
addressed by its path (`temps:a:b`, `i2c:disp:red`), the same in scripts, commands and Home Assistant links. A
device can have any number of named functions (`hum#humidity`, `tx433:kok#on`), not a fixed set of values.

This allows for example a 1-Wire **group**: several buses start their conversion at the same time and are read
together, so all temperatures belong to the same moment.

### 3. Validate everything first, then switch

A new configuration is checked completely before it replaces the running one: schema (fields, types, ranges),
duplicate UIDs, and every pin against what this chip can do and what is already in use (including pins locked by the
system config). Only a fully valid config is loaded; otherwise the old one keeps running and the error names the item
and field. Scripts are checked against the loaded devices: a path, function or event that does not exist is an error
at load time.

ESPHome has the strongest validation of the four, but at compile time on the PC. DALHAL does it on the device,
without a toolchain.

### 4. The firmware describes itself; the GUI follows

Every device type carries a JSON schema in the firmware: fields, help, ranges, defaults, and which fields are pins
and what they are used for. The GUI reads this schema (`hal/meta/reg/cfgschema`) and the GPIO capabilities of the
chip (`hal/meta/gpio`), and builds the config forms, pin pickers and validation from them. A new device type in the
firmware gets its form in the GUI without any GUI change, and the GUI never offers what the running firmware cannot
do.

### 5. Scripts are compiled when they load

ESPEasy rules (which inspired DALHAL's syntax: `on … do … endon`) are text that is read and interpreted when an event
fires. Tasmota rules are short and limited; Berry on ESP32 is a full language with its own VM and memory needs.
ESPHome automations are compiled C++, fast but part of the build.

DALHAL scripts are validated and compiled when they load: expressions become RPN sequences, device references become
direct pointers. Running a block does no text parsing and no name lookups. A script can be changed in the browser and
is active seconds later, with the safety of a load-time check.

### 6. Events without callbacks

Devices fire events by incrementing a counter (`ValueChange`, `StateChange`, `CycleComplete`, `Press`, errors…).
Listeners (scripts, Home Assistant entities, ThingSpeak) compare it with the last count they saw. Firing is cheap
and safe from interrupts, nothing is allocated, no event is lost between two checks, and devices need no list of
listeners. Which events a type supports is chosen at compile time, so unused events cost nothing.

### 7. One command language outside, direct access inside

The web GUI and the serial port use the same command tree (`hal/write/value/led/1`, `system/info`, `wifi/scan`).
Inside the device, scripts and services (Home Assistant, ThingSpeak, displays) use the same device paths, but they are
resolved once at load time into direct pointers, so a read or write does no text parsing. Answers are streamed in frames, so a large answer (the schema
of all device types) needs no large buffer. The GUI console builds its buttons from `help`.

### 8. Built for devices that are hard to reach

DALHAL grew out of devices in a greenhouse, a henhouse and at a heat pump. So:

- a **recovery updater** in its own partition (similar to Tasmota's safeboot on ESP32): updates, a fallback to the updater
  when a new firmware does not get its network up (one app partition: there is no older version to go back to, but
  the device stays updatable), and Wi-Fi setup over serial even when DALHAL itself is broken
- a **failsafe mode** after any crash (similar to ESPHome's safe mode): for 10 minutes no config and no scripts are
  loaded, only network, the GUI, OTA and file access, so whatever made the device crash can be fixed remotely
- **Wi-Fi setup over the USB cable** from the browser ([InitialCfgGui](../InitialCfgGui/README.md)) as the normal
  path, the access point only as fallback
- Wi-Fi settings in NVS, untouched by updates and by the first-flash upload
- core dumps saved to flash and archived per build ELF for later decoding

### 9. Runs on the PC

The whole runtime (device manager, script engine, command API, WebSocket, GUI) builds for Windows and Linux
(`pc_sim`) with simulated GPIO. Config loading and scripts can be debugged with gdb, and the GUI is developed against
the simulation.

### 10. A GUI that is an editor, not only a status page

Besides status, the built in GUI has a file manager (LittleFS and SD card, zip up/download), a tree-and-form config
editor, a script editor with on-device checks, import/export of the whole setup without its secrets, a GPIO table and
a live pinout, and extensions (custom tabs loaded from the device's file system, e.g. a heat pump panel).

## Where the others are stronger

- **Hardware support.** Tasmota, ESPEasy and ESPHome support hundreds of sensors and ready made products; DALHAL
  supports the types listed in [CONFIGURATION.md](CONFIGURATION.md).
- **Ready made devices.** Tasmota's template database covers many commercial plugs and bulbs. DALHAL targets self
  built devices.
- **Home Assistant.** ESPHome's native API is tighter than MQTT discovery. DALHAL speaks MQTT only through its
  Home Assistant item; there is no general MQTT command interface.
- **Small chips.** Tasmota and ESPEasy run fully on ESP8266. DALHAL's ESP8266 builds are minimal; new features need
  the ESP32 family.
- **Community and maturity.** The others have large user bases, documentation and years of field use. DALHAL is
  developed by one person; parts (script engine, some device types) are still evolving.

## When to choose what

- A commercial plug or bulb, flash and forget: **Tasmota**.
- Everything in Home Assistant, devices defined in YAML next to it: **ESPHome**.
- Sensors with simple rules, set up in web forms: **ESPEasy**.
- Self built devices whose function changes over time, remote devices that must be fixable over the network, and
  one firmware for all of them: **DALHAL**.
