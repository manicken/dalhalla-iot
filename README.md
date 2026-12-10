# DALHAL (Dalhalla IoT)

**DALHAL** is a firmware for ESP32 microcontrollers in home automation. The hardware a device has, and what it does,
are described in a JSON file on the device and in small scripts, not in the firmware. So one firmware fits many
devices. A device is changed from the browser while it runs: no compiler, no reflashing, often no restart.

- **HAL** = Hardware Abstraction Layer (pins, buses, drivers)
- **DAL** = Device Abstraction Layer (named devices that scripts, the GUI and Home Assistant use)

```text
 /hal/cfg.json  ──►  device tree  ◄──  scripts (/scripts/*.txt)
 (what is there)     temps:a:b         (what happens: on temps:a:b@ValueChange then ... endon)
                         ▲
                         │  one command language: hal/read/value/temps:a:b
        ┌────────────────┼──────────────────┬──────────────────┐
     web GUI         serial port       Home Assistant       scheduler
   (WebSocket)     (USB / UART)          (MQTT)           (/schedule)
```

## Features

- **Runtime configuration.** `/hal/cfg.json` is a tree of devices: 1-Wire temperature groups, DHT, digital in/out,
  buttons, ADC, PWM servos, latching relays, WS2812 LEDs, I2C (SSD1306, PCF8574), 433 MHz transmitters, REGO600 heat
  pump interface, HAN port (electricity meter), UART bridge (TCP/WebSocket to serial), ThingSpeak, Home Assistant
  (MQTT discovery). The config is validated before it is used (pins, conflicts, fields) and reloaded without a
  restart.
- **Script engine.** Event driven rules (`on <device>@<event> then … endon`) with expressions, `if/elseif/else`, and
  device functions. Scripts are validated and pre-tokenised when they load, so a bad script never runs.
- **Web GUI** built into the firmware: console, file manager, form based config editor with schema validation and a
  GPIO/pinout view, script editor, system config, import/export, system info, Wi-Fi setup, and GUI extensions
  (e.g. a REGO600 panel), all over one WebSocket.
- **The same command API** over WebSocket, serial port, scheduler and scripts.
- **Safe updates.** A small recovery updater sits in its own flash partition. A new firmware that does not come up
  (crash or hang before its network is up) is not started again: the device boots the updater instead, which waits
  for a new upload. A crash loop later on starts a failsafe mode with an access point and OTA.
- **Ethernet** (W5500) as well as Wi-Fi, set in `/sys/cfg.json`.
- **PC simulation.** The whole runtime builds for Windows/Linux (`pc_sim`), for debugging with gdb.

## Supported hardware

| Board | Flash | Build env |
|---|---|---|
| ESP32 DevKit (ESP32-WROOM) | 4 MB | `esp32dev` |
| ESP32-WROVER-IE | 8 MB + PSRAM | `esp32wroverIE_F8R8` |
| Seeed XIAO ESP32-C3 | 4 MB | `seeed_xiao_esp32c3` |
| Waveshare ESP32-C3-Zero | 4 MB | `waveshare_esp32c3_zero` |
| Waveshare ESP32-C6-Zero | 4 MB or 8 MB | `waveshare_esp32c6_zero_4mb` / `_8mb` |

ESP32-C6-Zero boards are sold with either 4 MB or 8 MB flash. Read the marking on the chip: `FH4` = 4 MB,
`FH8` = 8 MB, and pick the env that matches.

ESP8266 (`esp01_1m`, `esp07`, `esp12e`) still builds, as a reduced feature set for existing small devices (smart
plugs). New features target the ESP32 family.

## Quick start

1. **Flash once over USB.** Build `full_<board>` in PlatformIO (root `platformio.ini`) and run *Upload*. It writes
   the bootloader, the recovery updater and DALHAL. A single file to give others is written to
   `dist/dalhal-full-<board>.bin`, with a `.txt` that shows the esptool command. Details:
   [targets/recovery/README.md](targets/recovery/README.md).
2. **Set up Wi-Fi over the cable.** Open [InitialCfgGui](InitialCfgGui/README.md) in Chrome or Edge, connect to the
   serial port, scan, and send the network name and password. No access point needed.
   Without a cable: the device opens the access point `DALHAL-App-Failsafe-<MAC>` when it has no network.
3. **Open the device in the browser:** `http://<device-ip>/`.
4. **Add devices** in the *Config* tab, save, and they run. Write rules in the *Scripts* tab.

Later updates go over the network: PlatformIO upload of `idf_<board>` with the device IP as upload port (espota), or
the update button in the *System Info* tab, which restarts into the recovery updater and its upload page at
`http://<device-ip>/`.

## Documentation

| Document | Content |
|---|---|
| [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) | first flash, Wi-Fi, the GUI tab by tab, first device and script |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | how DALHAL works as a whole: boot, device tree, events, script engine, API, network, recovery |
| [docs/CONFIGURATION.md](docs/CONFIGURATION.md) | `/hal/cfg.json` format, device types, UIDs, Home Assistant, scheduler |
| [docs/SCRIPTING.md](docs/SCRIPTING.md) | script language reference |
| [docs/API.md](docs/API.md) | the command tree, WebSocket and serial protocol, BlockStreamer frames |
| [docs/COMPARISON.md](docs/COMPARISON.md) | DALHAL compared with Tasmota, ESPEasy and ESPHome |
| [docs/SYSTEM_CONFIG.md](docs/SYSTEM_CONFIG.md) | `/sys/cfg.json`: SD card, buses, W5500, boot display |
| [docs/EXTENSIONS.md](docs/EXTENSIONS.md) | writing GUI extensions |
| [docs/PLATFORM_CONTRACT.md](docs/PLATFORM_CONTRACT.md) | what a platform port must provide |
| [targets/esp-idf/README.md](targets/esp-idf/README.md) | building on ESP-IDF, core dumps |
| [targets/recovery/README.md](targets/recovery/README.md) | recovery updater, full images, OTA migration |
| [InitialCfgGui/README.md](InitialCfgGui/README.md) | Wi-Fi setup over USB serial |
| [docs/PORTING_CHANGELOG.md](docs/PORTING_CHANGELOG.md) | change log ([svenska](docs/PORTING_CHANGELOG.sv.md)) |

## Repository layout

| Path | Content |
|---|---|
| `src/DALHAL/` | the framework: core, devices, drivers, script engine, API, web frontend (`API/WebSocket/FrontendFiles/www`) |
| `src/System/` | network (Wi-Fi, W5500), HTTP server, OTA, recovery link, platform layer |
| `src/App/` | the application: boot order, network events, scheduler functions |
| `src/Scheduler/` | time based jobs (`/schedule/list.json`) |
| `ports/esp-idf/` | Arduino-like API on plain ESP-IDF (the ESP32 backend) |
| `targets/esp-idf/`, `targets/recovery/` | ESP-IDF projects for DALHAL and the recovery updater |
| `pc_simulation/` | PC build, example `hal/cfg.json` and scripts |
| `extensions/` | GUI extensions (REGO600, script, …) |
| `InitialCfgGui/` | browser tool for Wi-Fi setup over serial |
| `tools/` | build scripts (full images, ELF archive, target checks) |

## Building

All builds are PlatformIO envs in the root `platformio.ini`:

- `idf_<board>`: DALHAL on ESP-IDF
- `recovery_<board>`: the recovery updater
- `full_<board>`: both, plus the bootloader and partition table, as one image
- `pc_sim`, `pc_sim_debug`: the PC simulation

## License

GPLv3, see [LICENSE](LICENSE). The device registries (root and I2C) are MIT licensed, so third party devices can be
added without the GPL applying to them.

Uses a modified [TimeAlarms](https://github.com/manicken/TimeAlarms) (any number of alarms, parameters to the
handlers), installed by PlatformIO.
