# DALHAL on the Raspberry Pi Pico (RP2040), plain pico-sdk

This target builds DALHAL for the Raspberry Pi Pico 1 (RP2040, 2 MB flash) with plain pico-sdk and CMake.
It uses no Arduino core. The Arduino-shaped APIs that DALHAL needs (`Serial`, `millis`, `LittleFS`, `String`,
the web server) come from `ports/common`, `ports/pico-sdk` and the polled ports in `ports/teensy`.

Network: wired Ethernet through a W5500 module. The W5500 runs in MACRAW mode with lwIP
(`ports/pico-sdk/PicoNet`), so the W5500 has no TCP/IP of its own here. The serial API (also Web Serial)
runs over USB.

## Status

| Step | What | Status |
|---|---|---|
| 1 | USB serial, LittleFS on flash, GPIO, drivers (UART, I2C, 1-Wire, DHT, SPI, PWM) | builds, not tested on hardware |
| 2 | W5500 MACRAW + lwIP: DHCP, static fallback, web server/WebSocket, mDNS, SNTP, MQTT, HTTP client | builds, not tested on hardware |
| 3 | OTA + recovery updater | not started (`POST /update` answers 501, update over USB) |
| 4 | Core1 task API + FX engine (WS2812 through PIO) | not started |
| 5 | Pico 2 (RP2350) | not started |

Not on this target yet: WS2812 (Adafruit/WS2812FX), SSD1306 (Adafruit), the REST client devices
(`Devices/API`), and the ESP-IDF-only devices (UART bridge, REGO600 panel, SPI master, FX_RP2040/SWD).

## Build

The toolchain comes from the Raspberry Pi Pico VS Code extension (`~/.pico-sdk`): SDK 2.2.0, toolchain
14_2_Rel1, CMake 3.31.5, Ninja 1.12.1.

In VS Code, choose the PlatformIO env `pico` of the root `platformio.ini`. That env is a proxy:
`tools/pio_cmake_pico.py` runs the CMake build, so PlatformIO builds nothing itself. The env supports:

- Build: configures before every build. That takes about 2 s and picks up new source files.
- Upload: `picotool load -f -x`. No port is needed.
- Size.
- Clean: `ninja clean`.
- Full Clean: deletes the build folder.

IntelliSense follows the env. The proxy makes PlatformIO's `idedata` from `build/compile_commands.json`, so with
env `pico` chosen, the Pico branches of the code are live.

From the root, `pio run -e pico` (`-t upload`, `-t size`) does the same.

From a shell:

```sh
CM=~/.pico-sdk/cmake/v3.31.5/bin/cmake.exe
"$CM" -S targets/pico -B targets/pico/build -G Ninja -DCMAKE_MAKE_PROGRAM=~/.pico-sdk/ninja/v1.12.1/ninja.exe
~/.pico-sdk/ninja/v1.12.1/ninja.exe -C targets/pico/build
```

The build collects the source files when CMake configures, and it does not use CONFIGURE_DEPENDS. After you
add or remove a source file, configure again with `"$CM" -S targets/pico -B targets/pico/build`.

ArduinoJson comes from `.pio/libdeps/esp32dev`, so run one esp32dev PlatformIO build first.

Output in `targets/pico/build`:

| File | Use |
|---|---|
| `dalhal_pico.uf2` | drag onto the RPI-RP2 drive (hold BOOTSEL while you plug in USB) |
| `dalhal_pico.elf` | picotool, or SWD (openocd / a debug probe) |
| `dalhal_pico.map` | the memory map |

A running DALHAL can also be flashed without BOOTSEL: the USB vendor reset interface is on, so
`picotool load -f -x targets/pico/build/dalhal_pico.uf2` resets it into the boot ROM.

## Flash layout (2 MB)

The layout is defined in `ports/pico-sdk/PicoFlash/PicoFlashLayout.h`.

| Area | Offset | Size |
|---|---|---|
| app (now) | 0x000000 | up to LittleFS, 1.75 MB |
| LittleFS (littlefs v2.11, disk version 2.1, block 4096) | 0x1C0000 | 256 KB |

When the recovery updater comes (step 3), it takes the first 256 KB (`DALHAL_PICO_RECOVERY_BYTES`). The app then
moves up behind the updater and can be at most 1.5 MB (`DALHAL_PICO_APP_MAX_BYTES`). LittleFS stays where it is.
The build does not check the app size yet.

LittleFS is at the top of the flash, so a firmware update over UF2 keeps `/hal/cfg.json` and the other files.
The first boot formats an empty area.

## W5500 wiring

`/sys/cfg.json` (system item `W5500` on an `SPI` bus) chooses the pins. The build flags in `CMakeLists.txt`
give the default, which is also used in failsafe mode. The default is the wiring of the WIZnet W5500-EVB-Pico:

| W5500 | Pico GPIO |
|---|---|
| SCK | 18 |
| MISO | 16 |
| MOSI | 19 |
| CS | 17 |
| RST | 20 |
| INT | 21 (not used yet, the driver polls) |
| 3V3 / GND | 3V3(OUT) / GND |

The SPI pins must be ones the RP2040 has for that bus. For GPIO n, the bus is (n/8)%2, and the signal is
given by n%4: 0 = MISO, 1 = CS, 2 = SCK, 3 = MOSI. Any free GPIO can be CS.

If there is no DHCP answer, the device falls back to the static address of the build flags.

The MAC is `02:xx:xx:xx:xx:xx`, made from the flash unique id. It is locally administered and the same on
every boot.

## Watchdog and crashes

The hardware watchdog runs at its maximum of about 8.3 s. A HardFault or an abort marks watchdog scratch
register 0 and reboots, and `system/info` then shows the reset reason as a crash.
