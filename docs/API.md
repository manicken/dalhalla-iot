# Command API

DALHAL has one command language for control from outside the device. The same command does the same thing whether
it comes from the web GUI (WebSocket) or the serial port. The scheduler also sends commands for now (`halcmd`).
Scripts and services inside the device (Home Assistant, ThingSpeak, displays) do not use it: they reach devices
directly, see "Direct device access" in [ARCHITECTURE.md](ARCHITECTURE.md). `help` returns the whole tree with a help text
for every command; the GUI console turns it into buttons and autocomplete.

## Transports

| Transport | Address | Request | Answer |
|---|---|---|---|
| WebSocket | `ws://<device-ip>/ws` (port 80) | one text message per command | text messages (control) and binary messages (data), see below |
| Serial | USB-UART, or USB-Serial/JTAG on ESP32-C3/C6, 115200 baud | one line per command | lines, each ending with `\r\n` |
| Scheduler | `/schedule/list.json`, `"func":"halcmd"` | `params` | to the log |

The serial port also carries the log output; a client finds the answers by their frames.

### Answer frames (BlockStreamer)

An answer is streamed in pieces, so no answer needs a buffer of its full size on the device:

```text
{"type":"start_chunked"}
...data...
{"type":"end_chunked","tag":"hal/read/value","dataType":"json"}
```

- `tag` says which command the answer belongs to (`help`, `hal/read/value`, `info`, `wifi/scan`, ...).
- `dataType` is `json` or `text`; join the data pieces and parse them after `end_chunked`.
- On the WebSocket the frame lines are text messages and the data pieces are binary messages.
- On the serial port everything is text lines; the frame lines can appear after a log line on the same line, so look
  for `{"type":"start_chunked"}` anywhere in a line.

Errors without an answer block come as one JSON object, e.g. `{"error":"...","cmd":"..."}`.

### Pushed messages (WebSocket)

The device sends log messages to all WebSocket clients as they happen:

```json
{"type":"log","level":"E","source":"...","msg":"..."}
```

The GUI shows them in the console and its status bar.

## Addressing devices

Commands that work on a device take a path:

| Form | Meaning |
|---|---|
| `temps:a:b` | the device `b` inside `a` inside `temps` |
| `hum#humidity` | the function `humidity` of `hum` |
| `arr[3]`, `dev#fn[3]` | indexed (bracket) access |
| `?hum` | help: the functions of `hum` that fit the command |

## Command tree

### `hal`: devices, configuration, scripts

| Command | |
|---|---|
| `hal/read/value/<path>` (`hal/rd/val/...`) | read a number: `{"value":21.5}`, unsigned values also as `"hex"` |
| `hal/read/string/<path>` | read a text function (e.g. `endstops` of an actuator) |
| `hal/write/value/<path>/<value>` (`hal/wr/val/...`) | write a number, e.g. `hal/write/value/led/1`, `hal/write/value/neo#color/0xFF0000` |
| `hal/write/string/<path>/<text>` | write a text function |
| `hal/exec/<path>` | run an exec function, e.g. `hal/exec/door#open` |
| `hal/config/reload` | validate `/hal/cfg.json`; if valid, replace the running devices and reload the scripts (an invalid cfg changes nothing) |
| `hal/config/unload` | remove all devices and scripts |
| `hal/config/list` | the loaded devices |
| `hal/scripts/reload` | validate and load all scripts; if any is invalid the loaded scripts keep running |
| `hal/scripts/validate/<file>` | validate one script file |
| `hal/scripts/check/<name>/<text>` | validate a script text sent in the command |
| `hal/scripts/stop`, `start`, `unload` | pause, resume, remove scripts |
| `hal/meta/gpio` | the GPIOs of this chip and what each can do |
| `hal/meta/reg/types` | device types in this firmware |
| `hal/meta/reg/functions` | device types with their functions |
| `hal/meta/reg/events` | device types with their events |
| `hal/meta/reg/cfgschema` | JSON schema of `/hal/cfg.json` (used by the Config tab) |
| `hal/meta/reg/syscfgschema` | JSON schema of `/sys/cfg.json` |

### `system`

| Command | |
|---|---|
| `system/info` | chip, flash, partitions, heap, uptime, build |
| `system/heap` | heap details |
| `system/ver` | build version |
| `system/syscfg` | items of `/sys/cfg.json` and their state |
| `system/restart`, `system/reset` | restart |
| `system/update` | restart into the recovery updater for a firmware update (ESP32) |
| `system/HeartbeatLed` | heartbeat LED timing |

### `wifi`

| Command | |
|---|---|
| `wifi/scan` | networks in range (JSON, tag `wifi/scan`) |
| `wifi/set_b64/<ssid>:<password>` | set the network; both parts base64url encoded. Answers `wifi/set_b64/OK` or an error |
| `wifi/set_json/{"ssid":"...","pass":"..."}` | the same as JSON |

`wifi/scan` and `wifi/set_b64` also work in the recovery updater over serial, so a device can always get its Wi-Fi
settings over the cable ([InitialCfgGui](../InitialCfgGui/README.md) uses them).

### Others

| Command | |
|---|---|
| `help`, `help/all` | the whole command tree as JSON |
| `help/type/<TYPE>` | functions (with help text and value types), events and item types of one device type, e.g. `help/type/DHT`, also sub types (`help/type/SSD1306`, `help/type/switch`); `help/type` alone lists the types |
| `printLog`, `clearLog` | the log buffer |
| `api/vFiles` | files built into the firmware (the GUI) |

## HTTP

Port 80 serves:

- `/` and the GUI files (built into the firmware; a file in `/api/` on LittleFS overrides a built in one)
- `/ws`, the WebSocket
- `/fs`, file access for the Files tab, on every mounted filesystem (`fs=littlefs` or `sd`):
  `GET /fs?op=mounts`, `GET /fs?op=list&fs=&path=`, `GET`/`PUT`/`DELETE /fs?fs=&path=` (PUT body = file content),
  `POST /fs?op=mkdir&fs=&path=`, `POST /fs?op=rename&fs=&from=&to=`
- other LittleFS files by their path

OTA: espota on its usual port (PlatformIO upload with the device IP), handled by the recovery updater.
