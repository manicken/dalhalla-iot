# Getting started

From a new board to a running device with a sensor and a script.

## 1. Flash the board once over USB

You need [PlatformIO](https://platformio.org/) (VS Code extension or CLI) and the board on a USB cable.

1. Pick the env for your board in the root `platformio.ini`: `full_esp32dev`, `full_esp32wroverIE_F8R8`,
   `full_seeed_xiao_esp32c3`, `full_waveshare_esp32c3_zero`, `full_esp32c3_wroom_02u`, `full_waveshare_esp32c6_zero_4mb`
   or `_8mb`.

   For the ESP32-C6-Zero read the chip marking: `FH4` = 4 MB, `FH8` = 8 MB.
2. Run *Upload* for that env (`pio run -e full_<board> -t upload`). It builds the recovery updater and DALHAL and
   writes the bootloader, the partition table and both apps. Wi-Fi settings already on the board are kept.

The same build writes `dist/dalhal-full-<board>.bin`, one file from address 0, for people without PlatformIO:

```text
esptool.py --chip <chip> write_flash 0x0 dalhal-full-<board>.bin
```

That file also overwrites the Wi-Fi settings. The `.txt` next to it shows the exact command. Web flashers that take a
single bin at 0x0 work as well.

If a board does not answer: ESP32-C3/C6 boards enter download mode with BOOT held while pressing RESET (or while
plugging in).

## 2. Set up Wi-Fi

**With the cable (recommended):** open [InitialCfgGui](../InitialCfgGui/README.md) in Chrome or Edge
(Web Serial), choose the serial port, *Scan*, pick the network, type the password, *Send Wi-Fi config*. The device
answers with OK and connects. This works in DALHAL and in the recovery updater.

**Without a cable:** when the device has no network it opens the access point `DALHAL-App-Failsafe-<MAC>` (no password;
`<MAC>` = the last 6 hex digits of the MAC). Connect to it, open `http://192.168.4.1/` and use the WiFi button.

The IP address is printed on the serial port and shown by your router.

## 3. The web GUI

Open `http://<device-ip>/`. The GUI is built into the firmware; it works the same against a device and the PC
simulation.

| Tab | |
|---|---|
| **Console** | the device log and messages, a command line with autocomplete, and a button for every command of the command tree |
| **Files** | the file systems (LittleFS, SD card): folder tree, editor, upload, download a folder as zip, unpack a zip |
| **Config** | `/hal/cfg.json` as a device tree with a form for each item, made from the schema of the running firmware: field help, ranges, pin pickers that only offer suitable pins, live validation. *Save* writes the file and loads it without a restart |
| **System** | `/sys/cfg.json` (SD card, SPI buses, W5500, boot display) with the same editor; applied by save + restart |
| **Scripts** | the script files and `list.txt`, an editor that checks a script on the device before it is saved |
| **Extensions** | the GUI extensions in `/api/ext`: install from a zip, turn off/on, download, remove ([EXTENSIONS.md](EXTENSIONS.md)) |
| **Import/Export** | the whole setup (`cfg.json` and the scripts) as one zip. Passwords and API keys are left out of an export; an import keeps the ones already on the device |
| **System Info** | build, chip, partitions, heap, uptime, LittleFS; the update button |
| extensions | tabs that GUI extensions add, e.g. a REGO600 heat pump panel ([EXTENSIONS.md](EXTENSIONS.md)) |

Toolbar on every tab:

- **WiFi**: scan and change the network.
- **GPIO**: every pin of the chip, what it can do, and who uses it.
- **Pinout**: the board with the live state of every pin.
- **dark**: dark/light theme.

## 4. A first device

In the *Config* tab add an item, or paste into the JSON panel:

```json
[
  {"uid":"led",   "type":"DOUT", "pin":2},
  {"uid":"temps", "type":"1WTG", "refreshtimesec":10, "items":[
    {"uid":"a", "pin":4, "items":[
      {"uid":"in", "romid":"28:61:64:35:1B:71:C1:40"}
    ]}
  ]}
]
```

Save. Then in the *Console*:

```text
hal/write/value/led/1
hal/read/value/temps:a:in
```

To find the `romid` of the sensors on a bus: `hal/read/string/temps#getAllNewDevicesWithTemp` lists the sensors
that are connected but not yet in the config, with their temperature.

## 5. A first script

*Scripts* tab, new file `script.txt`, add it to `list.txt`:

```text
on temps:a:in@ValueChange then
    if temps:a:in > 25 then
        led = 1
    else
        led = 0
    endif
endon
```

Save; it is checked and loaded. See [SCRIPTING.md](SCRIPTING.md).

## 6. Home Assistant

Add a `HOMEASSISTANT` item with the MQTT broker and the entities; they show up in Home Assistant by MQTT discovery.
See [CONFIGURATION.md](CONFIGURATION.md#home-assistant).

## Updating the firmware

- PlatformIO: upload the `idf_<board>` env with the device IP as upload port (`upload_port = 192.168.1.50`).
- GUI: the update button in *System Info* restarts into the recovery updater; upload the new `firmware.bin` on its
  page `http://<device-ip>/`.

A new firmware that crashes or hangs before its network is up is not started again: the device starts the recovery
updater instead, so upload a working firmware there (there is only one app partition, so no older version to go back
to).

After a crash (panic or watchdog), DALHAL starts in failsafe mode for 10 minutes: no devices and no scripts, only
the network (also the access point `DALHAL-App-Crashed-<MAC>`, password `12345678`), the GUI, OTA and the Files
tab, so a config or script that makes the device crash can be fixed or removed. The core dump of the crash is saved
as `/last_core.dump`. See [targets/recovery/README.md](../targets/recovery/README.md).

## Trying it on the PC

`pio run -e pc_sim` builds DALHAL for Windows/Linux (`targets/pc`, also with CMake there). Its LittleFS is `targets/pc/fs`
(`hal/cfg.json`, `scripts/`; `--fs=<dir>` for another folder); open `http://127.0.0.1:82/`. GPIO is simulated.
