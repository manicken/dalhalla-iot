# REGO600_PANEL: man in the middle on the REGO600 front panel

The REGO600 talks to its front panel (display, LEDs, three buttons, the power button, the wheel) over I2C. The
panel is one PIC16 at address 0x08 and the REGO600 is the master. A `REGO600_PANEL` device sits on that cable,
between the two:

```
REGO600 (master) ──I2C── [ESP32 port 0: slave 0x08]   [ESP32 port 1: master] ──I2C── front panel (PIC 0x08)
            └──────────────── analog switch (bypass), closed when the pulses on pulsepin stop ──────┘
```

- Every write of the REGO600 goes into a copy of the screen and is forwarded to the panel as it is.
- The device reads the panel every `pollms`. The answer to the reads of the REGO600 is built from the panel's
  buttons and wheel plus the virtual ones (from the GUI, scripts or HA), with the same latch rules as the PIC.
- The screen, the LEDs and the buttons are reachable through the API. The extension `APIFrontendFiles/ext/rego600panel`
  shows them as a panel in the GUI.

Only ESP-IDF (classic ESP32, two I2C ports) and pc_sim. ESP32-C3 has one I2C port. The second port of the C6 is
LP_I2C, which can not be a slave.

## Hardware notes

- If the slave holds SCL, the REGO600 firmware waits in a loop without feeding its watchdog and restarts. Pulling
  the display cable does the same. The classic ESP32 can not stretch the clock as a slave, so it never holds the
  bus. The answer is prepared in the TX FIFO ahead of time instead.
- The FIFO holds the answer of the next read followed by 14 "idle" answers (no button). If the loop is late, the
  REGO600 reads "no button", never garbage. The REGO600 reads the panel every 500-575 ms (measured on real
  hardware with a logic analyser), so the FIFO covers about 7 s.
- `pulsepin` toggles at `pulsehz` while the man in the middle runs: enabled, and both I2C ports started. The
  bypass hardware (an analog switch held by the pulses, e.g. a charge pump or a retriggerable monostable) must
  connect the REGO600 straight to the panel when the pulses stop: a crash, a restart, an OTA, or `mitm` = 0.
  Keep its hold time short: below 2 s still leaves a wide margin to the FIFO.
- The pulses toggle only from the device loop, so a stuck loop stops them as well.
- In the bypass the device does not touch the panel bus: no polls, no forwarded writes. Virtual buttons are refused.
- When the man in the middle starts again, every screen cell is "unknown" until the REGO600 writes it again.
  The REGO600 redraws parts of the screen at a time, so the screen fills in over a few seconds to a menu change.

## cfg

```json
{ "type": "REGO600_PANEL", "uid": "panel",
  "regosdapin": 21, "regosckpin": 22,
  "panelsdapin": 25, "panelsckpin": 26,
  "pulsepin": 27 }
```

| field | default | what |
|---|---|---|
| `regosdapin`, `regosckpin` | required | the REGO600 side; this device is the slave 0x08 |
| `regobus` | 0 | the I2C port of the REGO600 side |
| `panelsdapin`, `panelsckpin` | required | the panel side; this device is the master |
| `panelbus` | 1 | the I2C port of the panel side |
| `panelfreq` | 100000 | Hz on the panel side (10 k - 400 k) |
| `pulsepin` | none | the keep-alive of the bypass switch |
| `pulsehz` | 100 | the pulse frequency (10-500) |
| `pollms` | 20 | ms between the reads of the panel (5-1000) |
| `presstime` | 200 | ms a virtual button is held (20-10000) |
| `mitm` | true | false: start in the bypass |

The I2C slave needs `CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y`, which is in `targets/esp-idf/sdkconfig.defaults`.
Delete the generated `targets/esp-idf/sdkconfig.<env>` once so it is taken in, because the generated file keeps
its old values.

## Functions

| kind | name | what |
|---|---|---|
| read value | (primary), `mitm` | 1 = the man in the middle runs |
| read value | `panel` | 1 = the panel answered within 1 s |
| read value | `leds` | the LED bits: 0x02 pump, 0x04 power, 0x08 warm water, 0x10 alarm, 0x20 add heat |
| read value | `backlight` | 1 = the backlight is on |
| write value | `mitm` | 1/0: the man in the middle or the bypass (the pulses stop) |
| write value | `presstime` | ms a virtual button is held |
| exec | `left`, `middle`, `right`, `power` | press a button for `presstime` ms |
| exec | `wheelleft`, `wheelright` | one step of the wheel (up to 16 steps are queued, one per read of the REGO600, ~0.5 s each) |
| read string | (primary) | JSON with the members below |
| read string | `simread` | pc_sim only: one read as the REGO600 does it, `{"a":..,"b":..}` |
| write string | `simwrite` | pc_sim only: one write as the REGO600 does it, hex bytes `row col char byte4 byte5` |

Members of the screen JSON:

- `mode`: `mitm`, `bypass` or `error`.
- `panel`: whether the panel answers.
- `complete`: every cell is known.
- `raw`: 4 rows, each 20 LCD codes as hex.
- `known`: one bit per cell, 10 bytes in hex, cell 0 is bit 0 of the first byte.
- `lines`: the text, with codes outside ASCII given as `\u00XX`.
- `leds` and `blink`: objects with `power`, `pump`, `addheat`, `warmwater` and `alarm`.
- `backlight`.
- `cgramAlt`: the bar characters for codes 1-8 are in use (byte4 bit 0x80).
- Counters: `regoReads`, `regoWrites`, `dropped` (the receive queue of the slave was full) and `panelErrors`.

Events: `ValueChange` when the screen or the LEDs change, `StateChange` when the mode changes.

## The protocol (from the reverse engineering)

- **Write, 5 bytes:** row 1-4, column 1-20, the character, byte4, byte5. Each transaction writes one character.
  - byte4: 0x02 pump, 0x04 power, 0x08 warm water, 0x10 alarm, 0x20 add heat (the LEDs), 0x40 backlight off,
    0x80 the bar table for the characters 1-8.
  - byte5: the same LED bits, meaning blink.
- **Read, 2 bytes A and B.**
  - Buttons: bit 2 right, bit 3 middle, bit 4 left, bit 5 power.
  - A wheel step: A = 0x01, and B = 0x01 (right) or 0x81 (left).
  - A is a latch: a press stays in A until it is read while the button is released. A wheel step is read once.

The model is `src/DALHAL/Drivers/REGO600/REGO600_FrontPanel.h`. The I2C slave driver is
`src/DALHAL/Drivers/I2C/DALHAL_I2C_Slave*.cpp`.

## pc_sim

There is no bus in pc_sim. `simwrite` and `simread` act as the REGO600:

```
hal/write/string/panel#simwrite/0101410000     'A' at row 1, column 1, no LEDs
hal/read/string/panel#simread                  {"a":0,"b":0}
hal/exec/panel#left                            the next simread gives a = 0x10
```

The simulated panel bus has no device, so `panel` is 0 and `panelErrors` keeps counting.
