# System configuration (`/sys/cfg.json`)

Status (2026-11-30): **step 1 implemented** on ESP-IDF (ESP32 family): item types `SPI`, `SD`, `W5500`, loaded at boot by `DALHAL::SystemConfig` (`src/DALHAL/Devices/System`). The Config tab edits it (file selector `/sys/cfg.json (system)`, "save + restart" shows the state of the items afterwards, `system/syscfg`). Not yet: boot display, shared buses for `/hal/cfg.json` devices.

The system configuration sets up the hardware and system parts that must exist before the normal DALHAL runtime starts. It sits next to the DALHAL configuration and does not replace it:

| File | Describes | Loaded |
|---|---|---|
| `/sys/cfg.json` | the hardware and the platform: storage (SD card), buses (SPI, I2C), network links that need pins (W5500), a boot display, platform specific settings | first, at boot only |
| `/hal/cfg.json` | DALHAL's function: device types, sensors, actuators, scripts, services | after the system config, and on every cfg reload |

`/hal/cfg.json` keeps its path and format, so devices that already run need no migration.

Both files are in the internal filesystem (LittleFS), which is there without any external storage. `/sys/` is its own folder, so the Files tab can treat it with extra care (e.g. a warning before deleting it).

## Why

- The SD card, and next the W5500, are configured with build flags today (`DALHAL_SD_*`, `DALHAL_ETH_W5500_*`, see `src/DALHAL/Drivers/SD/DALHAL_SD_Card.h`). With a system config one firmware fits boards with and without them.
- Platform setup stays out of `/hal/cfg.json`, which keeps that file smaller and about the application only.
- A boot display can show the start progress and errors before DALHAL runs.

## What goes into the system config

- **Storage:** SD card over SDMMC or SPI, its bus, pins, speed and mount point. `"auto"` keeps the boot autodetect of today.
- **Buses:** SPI and I2C buses that system devices use, each with a `uid`. A bus is **exclusive by default**: only the system devices on it use it, nothing in `/hal/cfg.json` can, so the SD card or the W5500 can not be disturbed by other traffic (stability). With `"shared": true` it is opened once and `/hal/cfg.json` devices may use it too (e.g. `"bus": "sys.spi0"`) instead of opening it again.
- **Network links that need pins:** W5500 Ethernet (CS, IRQ, RST, SPI bus), the first user of the system config.
- **Boot display:** e.g. an SSD1306 on an I2C bus, used during boot only.
- **Platform settings** that hardware initialisation needs.

The build flags stay as the board defaults: they apply when `/sys/cfg.json` is missing or does not mention a part.

## Resource lifetimes

| Kind | Examples | Pins reserved as | Lifetime |
|---|---|---|---|
| Permanent | SD card, W5500, the buses they use | `SYSTEM_RESERVED` (`GPIO_manager::ReserveSystemPin`) | until reboot; a cfg reload keeps them, a `/hal/cfg.json` device that uses one gets "pin locked at boot by: …". A `"shared": true` bus keeps its pins locked as well: `/hal/cfg.json` devices use it by its `uid`, not by its pins |
| Temporary | boot display (and its bus, when nothing permanent uses it) | `DYNAMIC`, as cfg devices | boot only; the pins are free for `/hal/cfg.json` |

Whether a device is temporary comes from its type or a field such as `"temp": true`.

### Pin handling

No new reservation type is needed. The GPIO manager already has what is required:

1. `/sys/cfg.json` is validated in one pass. Permanent devices reserve `SYSTEM_RESERVED`, temporary ones `DYNAMIC`. Both check against the same table, so conflicts inside the system config are found (e.g. a boot display on an SD pin).
2. `/hal/cfg.json` validation starts with `GPIO_manager::ClearAllReservations()` (`DeviceManager`, as today). It frees only `DYNAMIC` reservations, which are the temporary system pins. The permanent ones stay.
3. So the DALHAL config may use the boot display's pins without a "pin in use" error. Within the system config they are still checked.

## Boot sequence

1. Mount LittleFS.
2. Read and validate `/sys/cfg.json`. When it is missing or invalid: log it, use the board defaults (build flags, SD autodetect) and continue. A broken system config must never stop the device.
3. Initialise the system hardware: buses, SD card, W5500, boot display. Each with a short timeout. Permanent pins are now locked.
4. The boot display shows the progress (network, cfg load, errors).
5. Read and validate `/hal/cfg.json`. Its reservations start from `ClearAllReservations()`, so the temporary pins are free. The boot display is still running and can show validation errors.
6. Shut down the temporary devices: remove the driver and tri-state the pins (see "Boot display").
7. Create the DALHAL objects and start the runtime.

When the validation in step 5 fails, no DALHAL objects are created. The boot display may then stay on and show the error, since nothing else needs its pins.

A cfg reload at runtime only repeats steps 5 to 7 for `/hal/cfg.json`. The system config is read at boot only.

Failsafe mode does not read `/sys/cfg.json`, so a bad system config can always be fixed over the network.

## Boot display

- At boot end the driver is removed and the pins are tri-stated **without** clearing the screen or turning it off. An SSD1306 keeps its content while it has power, and the idle bus (SDA/SCL high through the pull-ups) sends it nothing. So the panel keeps showing the last boot message.
- A setting decides otherwise: `"onBootEnd": "keep" | "clear" | "off"`, default `"keep"`.
- A `/hal/cfg.json` device that uses the same panel initialises it as usual and takes over the content. There is no handover between the two: the panel only shows the last boot message until the device draws.

## Schema and editor

`/sys/cfg.json` uses the same JsonSchema system as `/hal/cfg.json` (`JsonObjectSchema`, the field types, `HardwarePin`), with its own registry of system types (SD, SPI, I2C, W5500, boot display). That gives:

- the same validation and error messages
- the same Config tab editor (tree view, pin selector, export without secrets), with a selector for which file and schema to edit

`HardwarePin` gets the reservation type as a parameter (`DYNAMIC` or `SYSTEM_RESERVED`).

## Format (implemented)

A JSON array of items, as `/hal/cfg.json`, validated against `SystemRegistry` with the same JsonSchema system (`disabled`, `note` and comment items work the same way):

```json
[
  { "type": "SPI",   "uid": "spi0", "sck": 18, "miso": 19, "mosi": 23 },
  { "type": "W5500", "uid": "eth",  "bus": "spi0", "cs": 5, "irq": 4 },
  { "type": "SD",    "uid": "sd",   "bus": "spi0", "cs": 13, "khz": 20000 }
]
```

| Type | Fields | Notes |
|---|---|---|
| `SPI` | `bus` (index, default 0), `sck`, `miso`, `mosi` | ESP-IDF. Index 0 = VSPI (SPI3) on the ESP32, FSPI (SPI2) on the C3/C6; 1 = HSPI (SPI2) on the ESP32. Opened at boot, the items below use it by `uid` and share it (own CS each). Created before the other items. |
| `SD` | `bus`: `"auto"` (default) \| `"sdmmc"` \| uid of a `SPI` item; SPI: `cs`, `khz` (default 20000); SDMMC: `width` 4 \| 1, `pullup` | `auto` is the boot autodetect (SDMMC, only when D0 and CMD have pull-ups and the pins are free). Without an `SD` item the autodetect runs as well. 4-bit falls back to 1-bit when D1..D3 are used by another item. |
| `W5500` | `bus` (uid of a `SPI` item), `cs`, `irq` (optional, else polled), `rst` (optional), `mhz` (default 20), static fallback `ip`, `gateway`, `subnet`, `dns` | Needs `DALHAL_NET_W5500_SUPPORT` (on by default on ESP-IDF, `=0` leaves ~45 KB out). The boot waits for the first link with an IP (WiFi or Ethernet, at most 8 s). |

Errors (invalid JSON, unknown type, a pin conflict inside the file) are logged and the board defaults are used. The `hal/meta/gpio` command lists the locked pins with their owner (`"locked": {"5": "W5500", ...}`).

## Relation to what exists

- SD card: `Drivers::SD_Card` (`src/DALHAL/Drivers/SD`) does the boot autodetect and locks the pins today. The system config feeds it the wiring instead of build flags.
- GPIO manager: `ReserveSystemPin` / `ReleaseSystemPin` and the `"locked"` list in `GPIO_manager::GetList` exist since 2026-11-29.
- Boot order: `App::Setup` (`src/App/App.cpp`) calls `Drivers::SD_Card::Detect()` after LittleFS and before `DALHAL::begin()`. The system config step goes in that place.

## Open points

- How a `/hal/cfg.json` device refers to a shared system bus (`"sys.spi0"` or similar).

## Shared SPI bus

Devices on one SPI bus share SCK/MISO/MOSI and each has its own CS. Access must be serialised:

- **ESP-IDF** (`spi_master`) does it: the bus is opened once with `spi_bus_initialize()`, every device is added with `spi_bus_add_device()` (own CS, clock and mode), and the driver queues and serialises transactions between devices and tasks. A sequence of transactions that must not be interrupted uses `spi_device_acquire_bus()` / `spi_device_release_bus()`. The W5500 Ethernet driver (`esp_eth_mac_new_w5500`) and SD over SPI (`sdspi_host_init_device`) both add themselves as devices on a host, so they share a bus without extra code. The system config bus object owns `spi_bus_initialize()` and hands the host id to its devices.
- **Arduino:** W5500 in `ETH` exists only in arduino-esp32 3.x (`ETH.begin(ETH_PHY_W5500, …, SPI, …)`, used by `EthW5500Link`); 2.0.17 has none, so W5500 comes with the ESP-IDF build. In 3.x `ETH` and `SD` use the same `spi_master` underneath.
- **Hardware:** many cheap microSD modules do not release MISO when CS is high (their level shifter, e.g. a 74LVC125, is always enabled), which breaks a shared bus. Use a module without a level shifter (3.3 V direct) or one whose MISO buffer follows CS. The W5500 releases MISO correctly.
- **Latency:** a large SD transfer holds the bus for the whole transaction (up to `max_transfer_sz`), the W5500 waits meanwhile. A network link that must stay responsive is best on its own bus, which is why buses are exclusive by default.
- How the Files tab protects `/sys/`.
