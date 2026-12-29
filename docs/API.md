# Command API

DALHAL has one command language for control from outside the device. The same command does the same thing whether
it comes from the web GUI (WebSocket) or the serial port.
Scripts and services inside the device (Home Assistant, ThingSpeak, displays) do not use it: they reach devices
directly, see "Direct device access" in [ARCHITECTURE.md](ARCHITECTURE.md). `help` returns the whole tree with a help text
for every command; the GUI console turns it into buttons and autocomplete.

## Transports

| Transport | Address | Request | Answer |
|---|---|---|---|
| WebSocket | `ws://<device-ip>/ws` (port 80) | one text message per command | text messages (control) and binary messages (data), with request ids, see below |
| Serial | USB-UART, or USB-Serial/JTAG on ESP32-C3/C6, 115200 baud | one line per command | lines, each ending with `\r\n` |
| Serial, framed | the same port after `system/serial/framed` | the WebSocket messages in SLIP frames | the same as the WebSocket, see [Framed serial mode](#framed-serial-mode) |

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

### Request ids (WebSocket)

Every command that comes over the WebSocket gets a request id, 1..255, so answers that come later (asynchronous
ones) never mix with the answers of other commands:

```text
{"id":7,"type":"cmd"}                                  the oldest command this client sent got id 7
{"id":7,"type":"start_chunked"}
[7] ...data...                                         binary message: the first byte is the id
{"id":7,"type":"end_chunked","tag":"hal/read/value","dataType":"json"}
{"id":7,"type":"done"}                                 the command and all its answers are finished
```

- The device runs the commands of a client in the order they were sent, and `cmd` comes before any answer of a
  command. So the n-th `cmd` belongs to the n-th command sent; the client does not choose ids.
- Every text message of a command is a JSON object with `"id"`; every binary message starts with the id byte.
- A command may answer with more than one block, and an asynchronous one (e.g. `hal/read/string/<uid>#ops` of an
  FX_RP2040, which waits for another chip) answers at once, then streams more blocks with the same id while other
  commands run, and sends `done` at the end. Code on the device: `CommandExecutor::Detach` / `Release`
  (`AsyncReply`).
- The ids go round (1, 2, ... 255, 1, ...), skipping ids still in use, so a freed id is the last to be used again.
  When all 255 are in use, a command is refused: `{"type":"cmd","id":0,"error":"busy"}`.
- Id 0 marks blocks that are not the answer of a command (the log entries of the PC build).
- Plain text control messages (e.g. `wifi/set_b64/OK`) carry no id.
- The serial port has no ids: its commands run one at a time and cannot answer asynchronously.
- A binary message from the client is queued like a command and gets its own `cmd`/`done`. Only `fs/put` uses
  them (see [`fs`](#fs-files)); its first byte is the kind (`1` = data of the open upload).

### Framed serial mode

The text lines of the serial port have no request ids and no binary messages. The framed mode carries the
WebSocket protocol over the serial port instead, message for message, so a bridge or Web Serial gives the GUI the
same channel as the network: request ids, asynchronous answers, binary blocks, `fs/...` (uploads too), pushed log
messages. Teensy 4.x and ESP-IDF (the UART console, or the USB-Serial/JTAG of the C3/C6: the port the command came
in on), not the ESP8266. Also in the failsafe mode.

1. Send the text line `system/serial/framed` or `system/serial/framed/<baud>`. The answer line is
   `{"framed":1,"max":4200,"baud":921600}` (`max` = the largest frame payload the device takes, `baud` = the asked
   speed or 0); from then on everything is frames, both ways. A UART (ESP32 with a USB-UART chip) switches to that
   speed after the answer line and back to its normal speed when the mode ends: switch the host port too. USB ports
   (Teensy, the USB-Serial/JTAG) ignore it. 115200 baud is about 11 KB/s, 921600 about 90 KB/s.
2. A frame: `END SLIP(type payload crc_hi crc_lo) END`, `END` = `0xC0`, SLIP escapes `0xC0` as `0xDB 0xDC` and
   `0xDB` as `0xDB 0xDD`. The CRC is CRC-16/CCITT-FALSE (poly `0x1021`, init `0xFFFF`) over type + payload.

| Type | To the device | From the device |
|---|---|---|
| `T` | a text message (a command) | a text message (`cmd`, `done`, JSON answers, log messages) |
| `B` | a binary message (`[1][data]` of `fs/put`) | a binary message (`[id][data]` of a block) |
| `P` | ping; the payload is sent back in a `P` | |
| `X` | leave the framed mode | `X`, then text lines again |

- Text the firmware prints between frames (debug output) comes as bytes between two `END`: a frame with a wrong
  CRC; a host can show it as plain text. Every frame starts with an `END`, so such text never breaks a frame.
- Without a valid frame for 60 s the device goes back to text lines by itself (the host pings, e.g. every 20 s).
- Uploads: `fs/put/...&chunk=4096` keeps each binary message inside `max`. Teensy 4.1 over USB: 300 KB put 52
  KB/s, get 115 KB/s.
- ESP-IDF: while the mode is on, the console port runs with its driver (8 KB receive and send buffers), and
  printf / `ESP_LOG` of all tasks go through it with whole writes, so they never land inside a frame.

#### The serial bridge (`tools/dalhal_serial_bridge.py`)

The web GUI over the serial port, for a device without network (or a broken one):

```
~/.platformio/penv/Scripts/python.exe tools/dalhal_serial_bridge.py COM21              # Teensy, USB
~/.platformio/penv/Scripts/python.exe tools/dalhal_serial_bridge.py COM5 --baud 921600 # ESP32 with a USB-UART chip
```

then open `http://127.0.0.1:8080/` (`--http <port>`, `--host 0.0.0.0` for the LAN too). Only Python and pyserial,
both in the Python of PlatformIO. Close a serial monitor on the port first.

- It serves the GUI from `APIFrontendFiles/` of the repo (a GUI change: edit, F5; no firmware build) and `/ws`, a
  WebSocket with the same messages as the one of a device. Every message is one frame; the answers go back to the
  tab that sent the command (by the `cmd` order and the request ids), id 0 and log messages to all tabs.
- Extensions: `/ext/index.json` answers `{"source":"repo","folders":[...]}` with the folders of
  `APIFrontendFiles/ext/`, and the extension loader adds them to the ones installed on the device. `/ext/<name>/...`
  comes from the repo folder when it exists (develop an extension against a real device, no zip), else from
  `/api/ext/<name>/` of the device (read with `fs/get`). `--device-ext`: only the extensions of the device, as on
  the device itself (`{"source":"device","folders":[]}`). The Extensions tab shows for every extension where it was
  found (repo, device, device (off)) and which copy is used; its buttons act on the device copy.
- A second bridge on the same `--http` port stops at once with an error, before it opens the serial port.
- It switches the device into the framed mode itself, pings it every 3 s, and after a restart or an unplug (no
  frame for 30 s, or the port gone) connects again; the tabs are disconnected then and reconnect by themselves.
  `fs/put` without `chunk=` gets `&chunk=4096`. Text the firmware prints between frames is shown in the bridge
  window (`device: ...`). Ctrl+C sends `X` (text lines again).
- HTTP `/fs` answers 501: the GUI uses `fs/...` over the WebSocket for everything, also the raw backup and the
  format of LittleFS in System Info (`fs/raw`, `fs/format`).
- Teensy 4.1 over USB through the bridge: 100 KB put 49 KB/s, get 105 KB/s; two tabs at once.

#### Web Serial (no bridge)

The GUI talks to the serial port itself (Chrome or Edge: Web Serial). Open `APIFrontendFiles/index.html` of the repo
straight from disk (`file:///.../APIFrontendFiles/index.html`), or add `?serial` to a GUI URL on `localhost` (e.g.
pc_sim, `http://127.0.0.1:82/?serial`). Web Serial needs a secure page: from disk or `localhost` it works, the GUI on
`http://<device address>/` can not use it.

- The status bar has `🔌 serial port…` (the browser asks for the port once; the next time the same port, by its USB
  ids, is used without asking), the speed of the framed mode (`speed unchanged`, 230400, 460800, 921600: for a UART,
  USB ports ignore it) and `⏏ disconnect` (sends `X`, the device is in text lines again and the port is free, e.g.
  for flashing).
- `serial-link.js` does what the bridge does for its tabs: the framed mode (`X` first, then `system/serial/framed`),
  a ping every 3 s, no frame for 30 s = gone (then it connects again every 2 s), `&chunk=4096` for `fs/put`, DTR
  and RTS off (an ESP32/ESP8266 board with a USB-UART chip does not restart). Its `SerialSocket` has the interface of
  the WebSocket, so the rest of the GUI is the same. Text the firmware prints between frames goes to the log
  (`device: ...`).
- One page is one client: close the bridge or a serial monitor on the port first (a port opens only once).
- Extensions: only the ones installed on the device (a page from disk can not fetch files): `main.js` and the files
  loaded with `ctx.loadScript` / `ctx.loadCss` / `ctx.fetch` are read from `/api/ext/<name>/` over `fs/get`. The
  Extensions tab says "Over Web Serial".
- The recovery updater is reached over the network only.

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
| `system/sd/info` | the SD card: `mounted`, `bus`, `id` (manufacturer-serial of its CID, needed by format), `total_kb`, `used_kb` |
| `system/sd/mount` / `system/sd/unmount` | mount the card at `/sd` again (the settings of the boot) / unmount it so it can be taken out |
| `system/sd/format/<id>` | format the card (everything is lost) when `<id>` is its id from `system/sd/info`; ESP-IDF and Teensy (Teensy also a card without a filesystem) |
| `system/runtime` | only what changes: uptime, heap, system time (local, boot, epoch); the auto refresh of the System Info tab |
| `system/heap` | heap details |
| `system/ver` | build version |
| `system/syscfg` | items of `/sys/cfg.json` and their state |
| `system/restart`, `system/reset` | restart |
| `system/update` | restart into the recovery updater for a firmware update (ESP32) |
| `system/HeartbeatLed` | heartbeat LED timing |
| `system/serial/framed[/<baud>]` | only as a text line on the serial port: switch it to the [framed mode](#framed-serial-mode) (a UART at `<baud>` while it is on) |

### `fs`: files

The file operations of the GUI (Files, Config, Scripts, Extensions, Transfer) and of extensions (`ctx.fs`) go over
the WebSocket, so they need no second connection. The parameters are the ones of [HTTP `/fs`](#http), as a query
after the op, values `%XX` encoded; `fs` is `littlefs` (default) or `sd`.

| Command | |
|---|---|
| `fs/mounts/` | the mounted filesystems (JSON) |
| `fs/list/fs=&path=` | the entries of a folder (JSON) |
| `fs/get/fs=&path=&offset=&len=` | a binary block (`dataType` `binary`) of at most 8192 bytes from `offset`; the GUI reads big files in parts |
| `fs/put/fs=&path=&size=N[&chunk=M]` | start an upload (`chunk` = smaller parts, e.g. over the framed serial mode): answers `{"status":200,"info":"ready","chunk":8192}`, then send binary messages `[1][data]` (at most `chunk` bytes of data each); each is acked with `{"status":200,"got":N}`, the last one writes the file (via `.tmp`, renamed when complete) and answers `{"status":200,"info":"..."}`. One upload at a time; a new `fs/put` aborts an open one |
| `fs/delete/fs=&path=[&recursive=1&confirm=<mac suffix>]` | delete a file or empty folder; a folder with its content needs `recursive=1` and `confirm` = the last 6 hex digits of the MAC (`system/info`), else 403 |
| `fs/mkdir/fs=&path=` | create a folder (409 when it exists) |
| `fs/rename/fs=&from=&to=` | rename or move |
| `fs/format/confirm=<mac suffix>` | format LittleFS, **all files are lost**, mounted again after it; also when it does not mount. `confirm` = the last 6 hex digits of the MAC, else 403. Not in pc_sim (501); the SD card: `system/sd/format` |
| `fs/rawinfo/` | `{"status":200,"size":N,"name":"littlefs_<mac suffix>.bin"}`: the size of the raw image (501 where there is none) |
| `fs/raw/offset=&len=` | a binary block of at most 8192 bytes of the LittleFS partition as it is on flash, mounted or not: the backup before a format, unpacked on a PC with `mklittlefs -u`. ESP32 (both backends) and Teensy 4; past the end an empty block. Teensy 4.1 over USB: 2 MB in 16 s |

Answers that are not JSON lists are `{"status":N,"info":"..."}` or `{"status":N,"error":"..."}` with the same
status codes as HTTP (tag `fs`). The text lines of the serial port can send these commands too, but `fs/put` needs binary messages: over the
serial port it works in the [framed mode](#framed-serial-mode).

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
- `/fs`, file access for tools (`tools/dalhal_flash.py`, curl, scripts) that do not want to open a WebSocket, on
  every mounted filesystem (`fs=littlefs` or `sd`):
  `GET /fs?op=mounts`, `GET /fs?op=list&fs=&path=`, `GET`/`PUT`/`DELETE /fs?fs=&path=` (PUT body = file content),
  `POST /fs?op=mkdir&fs=&path=`, `POST /fs?op=rename&fs=&from=&to=`.
  The GUI does not need it (it uses [`fs/...`](#fs-files); `?fshttp` in the page URL makes it use HTTP again, for
  tests). It can be turned off without breaking anything else: at build time with `-DDALHAL_FS_HTTP=0`, or at
  runtime with `"fs_http": false` in the `Network` item of `/sys/cfg.json` (then it answers 403). The failsafe mode
  does not read `/sys/cfg.json`, so there `/fs` is on unless the build flag removed it (a way to repair the FS).
- other LittleFS files by their path

OTA: espota on its usual port (PlatformIO upload with the device IP), handled by the recovery updater.
