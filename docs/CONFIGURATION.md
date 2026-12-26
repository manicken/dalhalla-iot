# Configuration

A DALHAL device is configured by files in its LittleFS. All of them can be edited in the web GUI; the *Config* and
*System* tabs have form editors with validation, the *Files* tab edits any file as text.

| File | Content | Applied |
|---|---|---|
| `/hal/cfg.json` | devices: sensors, outputs, buses, services | at boot, and by *save* in the Config tab (`hal/config/reload`), no restart |
| `/sys/cfg.json` | SD card, SPI/I2C buses, W5500 Ethernet, boot display | at boot only, see [SYSTEM_CONFIG.md](SYSTEM_CONFIG.md) |
| `/scripts/list.txt`, `/scripts/*.txt` | scripts, see [SCRIPTING.md](SCRIPTING.md) | at boot and on `hal/scripts/reload` |
| NVS (not a file) | Wi-Fi network and password | set over serial, the GUI WiFi button or the access point |

## `/hal/cfg.json`

A JSON array. Every object is one device:

```json
[
  {"uid":"led",  "type":"DOUT", "pin":25},
  {"uid":"door", "type":"DIN",  "pin":4, "note":"henhouse door switch"},
  "a string in an array is a comment",
  {"uid":"old",  "type":"DOUT", "pin":26, "disabled":true}
]
```

Fields that every device has:

| Field | |
|---|---|
| `uid` | name, up to 8 characters, unique among its siblings |
| `type` | the device type, see below |
| `note` | free text, shown in the GUI |
| `disabled` | `true` skips the item (and everything inside it) |

Other fields depend on the type. The Config tab shows the fields of every type with their help text and ranges, and
offers only the pins that fit (e.g. no input-only pin for an output). The same information comes from
`hal/meta/reg/cfgschema`.

### Child devices and paths

Some types hold other devices in `items` (or `units` for TX433). The path to a child joins the UIDs with `:`:

```json
{"uid":"temps","type":"1WTG","refreshtimesec":1,"items":[
  {"uid":"a","pin":27,"items":[
    {"uid":"up",  "romid":"28:61:64:35:1B:71:C1:40"},
    {"uid":"down","romid":"28:61:64:35:1B:75:6B:AA"}
  ]}
]}
```

`temps:a:up` is the upper sensor. Scripts, commands and Home Assistant use these paths.

### Validation

Before a configuration is used, all of it is checked: required fields, value types and ranges, unknown fields
(warning), duplicate UIDs, and every pin (exists on this chip, can do what the device needs, not used twice, not taken
by `/sys/cfg.json`). If anything is wrong the old configuration keeps running and the errors name the item and field.
The GUI runs the same checks while you edit.

## Device types

| Type | What it is | Typical fields |
|---|---|---|
| **Script variables** | | |
| `VAR` | a variable for scripts | `value` |
| `CONSTVAR` | a read-only value (e.g. `true`, `false`, limits) | `value` |
| `ARRAY` | an array of values, `arr[i]` | `items`, `readonly` |
| **General I/O** | | |
| `DIN` | digital input | `pin` |
| `DOUT` | digital output | `pin` |
| `DPOUT` | output that gives a pulse of set length | `pin`, `plength` |
| `BUTTON` | button with debounce and press events | `pin`, `debounceMs`, `activeLevel` |
| `ADC` | analog input, 0..4095 (ESP32, Teensy 4) | `pin` |
| **Sensors** | | |
| `1WTG` | group of 1-Wire buses with DS18B20 sensors, measured at the same time | `refreshtimesec`, `items` (buses with `pin`, sensors with `romid`) |
| `1WTB` | one 1-Wire bus | `pin`, `refreshtimesec`, `items` |
| `1WTD` | one 1-Wire sensor on its own pin | `pin`, `romid` |
| `DHT` | DHT11/DHT22 temperature and humidity (`#temp`, `#humidity`) | `model`, `pin`, `refreshtimesec` |
| **Buses** | | |
| `I2C` | I2C bus with devices in `items`: `SSD1306` display, `PCF8574x` port expander | `sckpin`, `sdapin`, `items` |
| `SPI` | SPI bus | `sck`, `mosi`, `miso`, `busindex`, `items` |
| **Actuators** | | |
| `RELAY_LATCHING` | bistable relay with set/reset coils | `pinA`, `pinB` |
| `PWM_SERVO` | RC servo (ESP32, Teensy 4) | `pin`, `ch`, pulse lengths, `minVal`/`maxVal`, `autoOffAfterMs` |
| `ACTUATOR` | motor/valve with H-bridge or dir/enable pins, end stops and timeout | `pinA`/`pinB` or `pinOpen`/`pinClose` or `pinDir`/`pinEnable`, `MinEndStop`, `MaxEndStop`, `timeoutMs` |
| **Light** | | |
| `WS2812` | addressable LED strip with built in effects | `pin`, `ledcount`, `format`, `brightness`, `mode` |
| **Radio** | | |
| `TX433` | 433 MHz transmitter for remote switches; `units` of type `lc`, `sfc`, `afc` (protocol families) | `pin`, `units` |
| **Special interfaces** | | |
| `REGO600` | heat pump controller (Rego 600 series), registers as `items` | `rxpin`, `txpin`, `refreshtimesec`, `items` with `regname` |
| `HAN` | electricity meter HAN/P1 port | `rxpin`, `uart`, `baud`, `invert` |
| `REGO600_PANEL` | man in the middle on the REGO600 front panel I2C: virtual screen and buttons, ESP-IDF only ([REGO600_PANEL.md](REGO600_PANEL.md)) | `regosdapin`, `regosckpin`, `panelsdapin`, `panelsckpin`, `pulsepin` |
| `FX_RP2040` | an RP2040 driving 16 LED strands (flagpole tree) over a UART link: brightness cap, effect params, status, ESP-IDF and Teensy 4 ([FX_RP2040.md](FX_RP2040.md)) | `rxpin`, `txpin`, `runpin`, `fx`, `maxbrightness`, `fps`, `swd` |
| `SWD_BRIDGE` | SWD port to a microcontroller (RP2040): probe and firmware update over the network, ESP-IDF and Teensy 4 ([SWD_BRIDGE.md](SWD_BRIDGE.md)) | `swclk`, `swdio`, `runpin`, `target` |
| `UART_BRIDGE` | serial port reachable over TCP and WebSocket, ESP-IDF only | `rxpin`, `txpin`, `uart`, `baud`, `tcpPort`, `ws`, `maxClients` |
| **Services** | | |
| `HOMEASSISTANT` | MQTT connection with Home Assistant discovery, see below | `host`, `port`, `user`, `pass`, `group`, `items` |
| `THINGSPEAK` | sends values to ThingSpeak channels | `key`, `refreshtimesec`, `items` (field number → path) |
| **Structure** | | |
| `CONTAINER` | groups devices under one UID | `items` |
| `TEMPLATE` | starting point for writing a new device type | |

Not every type is in every build: ESP8266 builds (`DALHAL_MINIMAL`) leave many out. `hal/meta/reg/types` lists what
the running firmware has.

### Functions of a device

Besides its value, a device has named functions, written `path#function`:

```text
hum#humidity        read the humidity of a DHT
neo#color = 0xFF0000   set the WS2812 colour
tx433:kok#on        send "on" to a remote switch
```

`help/type/<TYPE>` (e.g. `help/type/DHT`) lists the functions and events of a type, with their help text and
whether each can be read, written or executed; `hal/meta/reg/functions` does it for all types, and
`hal/read/value/?<path>` for one configured device.

## Home Assistant

A `HOMEASSISTANT` item connects to an MQTT broker and announces its entities with MQTT discovery, so they appear in
Home Assistant without any YAML.

```json
{"uid":"ha","type":"HOMEASSISTANT","host":"192.168.1.10","port":1883,"user":"...","pass":"...",
 "group":{"uid":"ha_dev1","name":"Henhouse"},
 "items":[
   {"uid":"room1", "type":"sensor", "name":"Temp room1", "hass_uid":"hh_temp1", "refreshtimesec":10,
    "source":"temps:a:up", "discovery":{"unit_of_measurement":"°C","device_class":"temperature"}},
   {"uid":"lamp",  "type":"switch", "name":"Lamp", "hass_uid":"hh_lamp", "target":"led"},
   {"uid":"tilt",  "type":"number", "name":"Hatch", "hass_uid":"hh_hatch", "target":"servo",
    "discovery":{"min":-45,"max":45,"step":15,"mode":"slider"}}
 ]}
```

| Entity type | Direction | Points at |
|---|---|---|
| `sensor` | device → HA | `source`: a path |
| `binary_sensor` | device → HA | `source` |
| `switch` | HA → device, and state back | `target` |
| `number` | HA → device | `target` |
| `button` | HA → device | `target` |

`discovery` is passed on to Home Assistant as is, so any discovery option (device class, unit, icon, slider limits)
can be used. Entities can be grouped with `CONTAINER`.

A `switch` with `"momentary": true` runs the exec function of its target (a pulse output) and always reports OFF.

**Restore:** the state of a `switch` and a `number` is sent retained, so the broker keeps the last one. After every
connect to the broker (start, reconnect) DALHAL reads these states back and writes them to the targets, before
the entities send their own state. A relay or a 433 MHz remote switch is therefore set to what it was before a
restart; a target that is already there (a latching relay with feedback) does nothing. `"restore": false` turns
this off for one entity; a `momentary` switch never restores. The state sits at the broker, so it survives a restart
of Home Assistant too, and a restart of the broker when it keeps retained messages (`persistence true` in
mosquitto, the default of the Home Assistant add-on).

## Scheduler: `SCHEDULER` devices

Time based jobs are devices in `/hal/cfg.json`: a `SCHEDULER` root with items whose kind follows from their fields
(timer, daily, weekly, monthly, yearly, explicit). An item fires its `Trigger` event and, with `target`, writes a value
or runs an exec function of another device:

```json
{"uid":"hh", "type":"SCHEDULER", "items":[
  {"uid":"open",  "h":6, "m":30,       "target":"door", "value":1},
  {"uid":"close", "h":21,              "target":"door", "value":0},
  {"uid":"check", "everymin":10,       "target":"temps#refresh"}
]}
```

The time zone (with summer time) and the NTP servers are set by the `NTP` item of `/sys/cfg.json`. Everything else
(fields, missed due times, functions, events): [SCHEDULER.md](SCHEDULER.md).

## Examples

`pc_simulation/hal/cfg.json` is a larger example (1-Wire groups, I2C display, TX433, servo, Home Assistant). Its
credentials are placeholders.
