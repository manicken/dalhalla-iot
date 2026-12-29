# System configuration (`/sys/cfg.json`)

Status (2026-11-30): **step 1 implemented** on ESP-IDF (ESP32 family): item types `SPI`, `SD`, `W5500`, loaded at boot by `DALHAL::SystemConfig` (`src/DALHAL/Devices/System`). The System tab edits it with the same editor as the Config tab (`/hal/cfg.json`); both files keep their state, also unsaved changes, when the other tab is shown, and are checked against each other (pins). "save + restart" shows the state of the items afterwards (`system/syscfg`); saving `/hal/cfg.json` while `/sys/cfg.json` is unsaved asks to save both. Not yet: boot display, shared buses for `/hal/cfg.json` devices.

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

Implemented (2026-12-08, `src/DALHAL/Devices/System/Sys_BootDisplay/`):

```json
{ "type": "BootDisplay", "uid": "oled", "sda": 21, "scl": 22 }          // own pins (temporary)
{ "type": "BootDisplay", "uid": "oled", "sys": "i2c0", "height": 32 }    // on an I2C item of /sys/cfg.json
```

- What it shows, one line each (21 characters, long text wraps, old lines scroll out): "DALHAL booting", what
  the SD/W5500 items log, "network connecting", the IP (the network Up event, which comes inside `Network::Begin`, as
  it waits up to 8 s for the first IP) or "no network yet, keeps trying", "loading hal cfg", every warning (`W`) and
  error (`E`) logged meanwhile (`GlobalLogger.onEntry`), and "hal cfg ok, N devices".
- It lets go in `DeviceManager::ParseJSON` when `/hal/cfg.json` is valid, right before its devices are created
  (`DeviceManager::BeforeCreateDevices`): the Adafruit object is deleted (it sends nothing), the own port is closed.
- When `/hal/cfg.json` is missing or invalid no devices are created: the display stays and keeps showing the errors,
  also the later ones, until a valid cfg is loaded (a reload lets it go the same way).
- `hal/meta/gpio` does not lock its own pins (they are temporary); `syscfg` shows its state.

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
  { "type": "SD_SPI", "uid": "sd",  "spi": "spi0", "cs": 13, "khz": 20000 }
]
```

| Type | Fields | Notes |
|---|---|---|
| `SPI` | `bus` (index, default 0), `sck`, `miso`, `mosi` | ESP-IDF and Teensy 4. Index 0 = VSPI (SPI3) on the ESP32, FSPI (SPI2) on the C3/C6; 1 = HSPI (SPI2) on the ESP32. Teensy: 0 = SPI (13/12/11), 1 = SPI1, 2 = SPI2; the pins must be pins of that bus (the alternatives of Teensyduino are accepted), others are an error. Opened at boot, the items below use it by `uid` and share it (own CS each), a SPI node of `/hal/cfg.json` too (`"sys"`). Created before the other items. |
| `I2C` | `bus` (port, default 0), `sda`, `scl`, `freq` (default 100000) | An I2C bus opened at boot and owned by the system for the whole run. The I2C node of `/hal/cfg.json` may use it (`"sys"`). Created before the other items. |
| `SD_SDMMC` | `width` 4 \| 1 (default 4), `pullup` | ESP32 (the chip with the SDMMC port, fixed pins) and Teensy 4.1 (the built-in slot, SDIO 4-bit, no fields). ESP32: 4-bit falls back to 1-bit when D1..D3 are used by another item. Without an SD item the boot autodetect looks for this slot (ESP32: only when D0 and CMD have pull-ups and the pins are free; Teensy 4.1: always, no card costs no boot time). |
| `SD_SPI` | `spi` (uid of a `SPI` item), `cs`, `khz` (default 20000) | ESP-IDF and Teensy 4 (the SD library of Teensyduino). On a SPI bus, shared with e.g. the W5500, own CS. |
| `W5500` | `bus` (uid of a `SPI` item), `cs`, `irq` (optional, else polled), `rst` (optional), `mhz` (default 20), static fallback `ip`, `gateway`, `subnet`, `dns` | ESP-IDF: needs `DALHAL_NET_W5500_SUPPORT` (on by default, `=0` leaves ~45 KB out). The boot waits for the first link with an IP (WiFi or Ethernet, at most 8 s). Teensy 4: the W5500 instead of the built-in Ethernet (QNEthernet, MACRAW + lwIP), only on SPI bus 0; `irq` optional (else polled; the INT signals only "received", the send is polled, as the ESP-IDF driver), `mhz` and the static fallback are not used yet (a warning). A W5500 that stops answering (loose wire) drops frames and logs `W5500: ERROR: no answer`, the firmware does not hang. The recovery updater uses the same W5500 (DALHAL copies the wiring into the EEPROM emulation at boot, polled there). On a 4.1 with the PHY the cable decides at boot: the one that gets a link first (the W5500 when both or neither have one within 4 s); a W5500 that does not answer: the built-in Ethernet (logged, the item shows "not started"). The same choice in failsafe mode and the recovery updater. Only at boot: the cable out/in on the same port works any time, a cable moved to the other port is used from the next restart (no automatic restart, DALHAL controls things; a switch while running is not supported by QNEthernet). Without this item a Teensy uses the built-in Ethernet when its PHY answers, else a W5500 on CS 10. |
| `BootDisplay` | own pins: `sda`, `scl`, `bus` (port, default 0), `freq` (default 400000); or `sys` (uid of an `I2C` item); `addr` (hex, default `3C`), `height` 32 \| 64 (default 64, 128 wide), `onBootEnd` `keep` \| `clear` \| `off` (default `keep`) | An SSD1306 that shows the boot (see "Boot display"). Created right after the buses. Own pins are temporary: reserved `DYNAMIC` while the file is validated, the port is closed and the pins tri-stated when the boot ends. |
| `Network` | `hostname` (1-32 letters, digits, `-`; default `dalhal-` + the last 6 hex digits of the MAC), `mdns` (default true), `services` (default true), `fs_http` (default true) | ESP32 and Teensy 4. `"fs_http": false` turns off the HTTP file access `/fs` (it answers 403; the GUI and extensions use the `fs/...` WebSocket commands and keep working, only tools such as `tools/dalhal_flash.py` need it; the build flag `-DDALHAL_FS_HTTP=0` removes it from the firmware; the failsafe mode does not read this file, so `/fs` stays on there). The settings of all network links together (a link that needs pins, as the W5500, is its own item). The host name is sent by DHCP on every link (router list / DNS) and used by mDNS: `<hostname>.local`. With `services` the device also announces `_dalhal._tcp` port 80 (TXT `id` = device UID, `mcu`, `ver` = firmware version, `env` = build env, `ws` = WebSocket path; for a server or HA extension that searches the DALHAL devices) and the web UI as `_http._tcp` (TXT `path=/`); `"services": false` keeps only the name. mDNS sends only when the network comes up (probe + a few announcements) and when it is asked, nothing periodic. A name that is not valid is logged and the default is used. Failsafe uses the default name, without mDNS. ESP-IDF uses the `espressif/mdns` component, Arduino ESP32 `ESPmDNS`, Teensy the mDNS of QNEthernet. |
| `Heartbeat` | `enabled` (default true), `pin` (default: the board's pin), `activeHigh` (default: the board's), `onMs` (default 100), `offMs` (default 4000) | ESP32 and Teensy 4. Every board has a heartbeat pin (`HEARTBEATLED_PIN`, Drivers/HearbeatLed.h; ESP32 dev 2, Teensy 13). Without this item that pin blinks but gives way: while a device of `/hal/cfg.json` (or another system item) uses it, the heartbeat leaves it alone. With the item the pin is locked (`SYSTEM_RESERVED`), a cfg device on it gets "pin locked at boot by: Heartbeat"; `"enabled": false` turns the heartbeat off and leaves the board's pin free. Crash and failsafe blink on the board's pin (the file is not read there). |

Instance limits (registry, `Registry::Item` maxCount/countGroup): `SPI` at most as many as the chip has buses (2 on the ESP32, 1 on the C3/C6, 3 on the Teensy 4), `SD_SDMMC` + `SD_SPI` together 1 (group "SD": one card on /sd), `W5500` 1, `BootDisplay` 1. The firmware refuses a file with more (board defaults), the Config tab reports it and does not add or duplicate beyond the limit.

A reference to a SPI item (`bus` of W5500, `spi` of SD_SPI) is a `StringUID_Path` with `refTypes` ["SPI"] and the gui flag `Dropdown`: the Config tab offers the SPI items of the file in a list and reports a uid that is missing or of another type.

Errors (invalid JSON, unknown type, a pin conflict inside the file) are logged and the board defaults are used. The `hal/meta/gpio` command lists the locked pins with their owner (`"locked": {"5": "W5500", ...}`).

## Using a system bus in /hal/cfg.json

A bus node of `/hal/cfg.json` (the `I2C` node, and the `SPI` node on the ESP32 family) has two modes, chosen by its
fields (the schema modes select by the fields that are there):

```json
{ "type": "I2C", "uid": "i2c", "sckpin": 22, "sdapin": 21, "items": [ ... ] }   // own pins: it opens a port
{ "type": "I2C", "uid": "i2c", "sys": "i2c0", "items": [ ... ] }                // a bus of /sys/cfg.json
{ "type": "SPI", "uid": "spi", "sck": 18, "mosi": 23, "miso": 19, "busindex": 0, "items": [ ... ] } // own pins
{ "type": "SPI", "uid": "spi", "sys": "spi0", "items": [ ... ] }               // a SPI bus of /sys/cfg.json
```

A device on a SPI node has its own CS (and e.g. DC, RST) pins, the bus pins are the node's:

```json
{ "type": "SSD1306", "uid": "oled", "width": 128, "height": 64, "cs": 5, "dc": 17, "rst": 16, "mhz": 8, "items": [ ... ] }
```

- `sys` is a `StringUID_Path` with `refTypes` ["I2C"] and `refFile` "sys": the Config tab offers the I2C items of the
  System tab (also unsaved ones) in a list and reports a missing or wrong bus. Choosing a system bus is the opt-in to
  share it: a bus that no node of `/hal/cfg.json` uses stays the system's alone (e.g. the SPI bus of a W5500).
- In the system mode `freq` and `busindex` must not be there (they belong to the system bus), and no pins are reserved
  (the system locked them). The node borrows the bus: a cfg reload deletes the node, not the bus.
- The I2C and SPI devices stay under their bus node, never in the root.
- SPI on ESP-IDF: the node gets the bus from `Drivers::SPI_Bus::Open` (a system bus with the same pins is shared,
  counted, `Close` frees a bus only when its last user closes it) and a `SPIClass` (ports/esp-idf/SPI) attached to it.
  The `SPIClass` adds one `spi_master` device without hardware CS (the library drives CS), `beginTransaction` takes the
  bus (`spi_device_acquire_bus`) so the W5500/SD card on it wait until `endTransaction`. On Arduino (ESP32) only the
  own pins mode exists (`SPIClass(VSPI/HSPI/FSPI)`), the system mode is an error there.

## Relation to what exists

- SD card: `Drivers::SD_Card` (`src/DALHAL/Drivers/SD`) does the boot autodetect and locks the pins today. The system config feeds it the wiring instead of build flags.
- GPIO manager: `ReserveSystemPin` / `ReleaseSystemPin` and the `"locked"` list in `GPIO_manager::GetList` exist since 2026-11-29.
- Boot order: `App::Setup` (`src/App/App.cpp`) calls `Drivers::SD_Card::Detect()` after LittleFS and before `DALHAL::begin()`. The system config step goes in that place.

## Open points


## Shared SPI bus

Devices on one SPI bus share SCK/MISO/MOSI and each has its own CS. Access must be serialised:

- **ESP-IDF** (`spi_master`) does it: the bus is opened once with `spi_bus_initialize()`, every device is added with `spi_bus_add_device()` (own CS, clock and mode), and the driver queues and serialises transactions between devices and tasks. A sequence of transactions that must not be interrupted uses `spi_device_acquire_bus()` / `spi_device_release_bus()`. The W5500 Ethernet driver (`esp_eth_mac_new_w5500`) and SD over SPI (`sdspi_host_init_device`) both add themselves as devices on a host, so they share a bus without extra code. The system config bus object owns `spi_bus_initialize()` and hands the host id to its devices.
- **Arduino:** W5500 in `ETH` exists only in arduino-esp32 3.x (`ETH.begin(ETH_PHY_W5500, …, SPI, …)`, used by `EthW5500Link`); 2.0.17 has none, so W5500 comes with the ESP-IDF build. In 3.x `ETH` and `SD` use the same `spi_master` underneath.
- **Hardware:** many cheap microSD modules do not release MISO when CS is high (their level shifter, e.g. a 74LVC125, is always enabled), which breaks a shared bus. Use a module without a level shifter (3.3 V direct) or one whose MISO buffer follows CS. The W5500 releases MISO correctly.
- **Latency:** a large SD transfer holds the bus for the whole transaction (up to `max_transfer_sz`), the W5500 waits meanwhile. A network link that must stay responsive is best on its own bus, which is why buses are exclusive by default.
- How the Files tab protects `/sys/`.
