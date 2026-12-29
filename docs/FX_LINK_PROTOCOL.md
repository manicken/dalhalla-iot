# FX link: ESP32 (DALHAL) to the RP2040 LED driver (version 1)

**Status:** built on both sides (RP2040 firmware `link.c`, DALHAL device [FX_RP2040](FX_RP2040.md)), except `POWER`
and `TEST`. `PING`, `SETTINGS`, the params and `STATUS` work on hardware. The effect transfer (`FX_*`) and `OPS_GET`
are tested in pc_sim against the same VM code.

The RP2040 LED driver (section 9.1 of [FX_VM_SPEC.md](FX_VM_SPEC.md)) gets its effects, params and settings from
an ESP32 that runs DALHAL. The two boards sit next to each other. The RP2040 has no USB connection in the field;
this link and SWD are its only connections.

```
GUI extension ─► compiler (JS) ─► .fxb in LittleFS (ESP32) ─► FX link (UART) ─► RP2040: check, load, run
                                                ESP32 ─► SWD ─► RP2040 flash (firmware update)
```

## 1. Wiring

| signal | ESP32 | RP2040 | notes |
|---|---|---|---|
| TX → RX | any UART TX | UART RX | the link |
| RX ← TX | any UART RX | UART TX | the link |
| SWDIO | GPIO | SWDIO | firmware update (section 7) |
| SWCLK | GPIO | SWCLK | firmware update |
| RUN | GPIO (open drain) | RUN | reset of the RP2040; a hung RP2040 can always be restarted |
| GND | GND | GND | |

## 2. Physical layer

- UART, 8N1, no hardware flow control.
- 2 Mbaud by default, 1 Mbaud as the fallback. The RP2040 UART allows up to clk_peri / 16 (7.8 Mbaud at 125
  MHz), the ESP32 UART up to 5 Mbaud, so both have margin.
- Both sides receive by DMA into a ring buffer. Flow control is not needed because the ESP32 only sends the next
  request when it has the answer to the last one (section 4).

## 3. Framing

Every message is one frame, COBS encoded and ended by a `0x00` byte. A receiver that starts in the middle of a
frame, or sees a broken one, drops bytes up to the next `0x00`, so it is in step again after at most one frame.

Before COBS encoding:

| off | size | field | notes |
|---|---|---|---|
| 0 | 1 | type | the message type (section 5); bit 7 set on an answer |
| 1 | 1 | seq | request number, copied into the answer |
| 2 | n | payload | little-endian, byte packed, at most 512 bytes |
| 2 + n | 2 | crc16 | CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over type, seq and payload |

The payload length is the frame length minus 4. A frame with a wrong CRC, a too long payload or an unknown type
gets no action: a bad CRC is counted and ignored (the ESP32 times out and sends again), an unknown type gets
`NAK unknown_type`.

## 4. Request and answer

- The ESP32 is the master: it sends one request and waits for its answer before the next one. The RP2040 never
  sends on its own.
- The answer has the type of the request with bit 7 set, or `NAK` (0xFF) with an error code.
- Timeout 50 ms (an `FX_END` with a large FXB: 200 ms), then the same frame is sent again with the same `seq`, at
  most 3 times. After that the link counts as down: the ESP32 reports it and tries `PING` once a second.
- **Repeats are safe:** the RP2040 keeps the `seq` and the answer of the last request. A request with the same `seq`
  gets the same answer again without being done a second time, so a lost answer never loads a chunk twice.
- The ESP32 sends `STATUS` once a second when nothing else is going on. It is the heartbeat in both directions:
  the RP2040 sees that the ESP32 is there, the ESP32 sees reboots (`bootId`, `effectLoaded`) and errors.

## 5. Messages

| type | name | request payload | answer payload |
|---|---|---|---|
| 0x01 | `PING` | — | `protoVersion u8, fxbVersion u8, nChannels u8, ledsPerCh u16, opCount u16, opHash u32, fwVersion u32, fwName str` |
| 0x02 | `OPS_GET` | `first u16` | `opCount u16, rows u8, rows × (index u8, flags u8, fp u16, name str, sig str)`: the ops from `first` on, reserved ones left out, as many as fit; the next request starts after the last row |
| 0x10 | `FX_BEGIN` | `size u32, crc32 u32` | `maxSize u32` |
| 0x11 | `FX_DATA` | `offset u32, bytes` | `next u32` |
| 0x12 | `FX_END` | — | `nParam u8, name str` |
| 0x13 | `FX_DEFAULT` | — | — |
| 0x20 | `PARAM_SET` | `index u8, value i32` | `value i32` (after clamping to its range) |
| 0x21 | `PARAM_GET` | `index u8` | `value i32, min i32, max i32, name str` |
| 0x22 | `SETTINGS` | `brightness u8, maxBrightness u8, fps u8, flags u8` [`, skip u16` [`, order u8` × k]] | the same, as applied |
| 0x23 | `POWER` | later, section 5.5.2 | |
| 0x24 | `TEST` | later, section 5.5.2 | |
| 0x30 | `STATUS` | — | section 5.3 |
| 0x31 | `STATS_RESET` | — | — |
| 0xFF | `NAK` | (answer only) | `code u8, section u8, record u16` |

`str` is `len u8, bytes` without a terminating zero. `opHash` is defined in [FX_VM_SPEC.md](FX_VM_SPEC.md) 2.3; a
compiler that has a cached op table with the same `opCount` and `opHash` needs no `OPS_GET`.

### 5.1 Loading an effect

1. `FX_BEGIN` with the size and the CRC-32 of the whole `.fxb`. The RP2040 answers with the largest FXB it
   accepts, or `NAK too_big`. A transfer that was going on is dropped.
2. `FX_DATA` chunks in order, each at most 504 bytes. `offset` must be the `next` of the last answer; any other
   offset gets `NAK bad_offset` with `next` as the record, and the ESP32 goes on from there. The RP2040 feeds each
   chunk to the push loader at once (section 4 of FX_VM_SPEC.md), so the checks of section 6 run while the data
   arrives, and a bad FXB is rejected at the first wrong record (`NAK` with the loader's section and record).
3. `FX_END`: the CRC is checked, then core1 swaps the new program in between two frames. The answer has the effect
   name and its param count. The old effect runs until then, and goes on running if the load fails.

A 4 KB FXB takes about 30 ms at 2 Mbaud, the answers included.

### 5.2 Params and settings

- `PARAM_SET` writes the param slot (FX_VM_SPEC.md 5.6), used from the next frame. The ESP32 knows the param names
  from the FXB it sent, so the link only uses the index.
- `SETTINGS`:
  - `brightness` 0..255, applied in the bit rotation, after the effect.
  - `maxBrightness`: the hard cap (5.5.1); `brightness` is clamped to it.
  - `fps` 1..100 (default 50).
  - `flags` bit 0: output on (0 = all LEDs dark, the effect keeps running); bit 1: reverse (the wiring: the
    effect's i = 0 is the far end of the strand); bit 2: APA106 timing for all 16 strands (APA106 / PT9823: '1' high
    1.4 µs, '0' high 0.4 µs, PIO program `ws28xx_16ch_apa106`), else WS2812 (800 kHz). The RP2040 changes the PIO
    program at the next latch. An RP2040 firmware without it answers the bit as 0.
  - `skip` (optional, then 6 bytes, the answer has it too): the first LEDs of every strand kept dark (the wiring),
    the effect renders N = LEDs per strand − skip. The ESP32 sends the 4 byte form when skip = 0 and no reverse,
    so older RP2040 firmware (4 bytes only) still works.
  - `order` × k (optional, k = 0..16 after `skip`, so 6 + k bytes): the colour byte order of strands 0..k−1 (the LED
    type): 0 = GRB (WS2812, the default), 1 = RGB, 2 = RBG, 3 = GBR, 4 = BRG, 5 = BGR; the strands after them are
    GRB, an unknown code is GRB. Applied where the bit planes are built (`fx_bitplanes16`), so the effects always
    work in r, g, b. The answer has the orders as applied, one per sent order. The ESP32 sends no orders when all
    are GRB (an RP2040 firmware without orders takes 4 or 6 bytes only).
- The settings are not stored on the RP2040. The ESP32 sends `SETTINGS` and the FXB after every reboot of the
  RP2040 (`bootId` changed in `STATUS`).

### 5.3 STATUS

| field | type | notes |
|---|---|---|
| bootId | u16 | a random number made at every boot, so a change means a reboot |
| resetReason | u8 | power-on, watchdog, RUN pin, SWD |
| state | u8 | 0 default effect, 1 effect running, 2 stopped by the run guard (default effect at low brightness) |
| effectLoaded | u8 | 0 = no FXB since the boot, the ESP32 sends it |
| effectCrc | u32 | the CRC-32 of the running FXB, so the ESP32 sees that it is the right one |
| frameUsAvg | u16 | `frame` + `pixel` + bit rotation, µs |
| frameUsMax | u16 | since the last `STATS_RESET` |
| fps | u8 | frames shown in the last second |
| limited | u8 | percent of the frames scaled down by the current limit (later, 5.5.2; 0 until then) |
| settingsSet | u8 | 0 = no `SETTINGS` since the boot, the built-in cap of 5.5.1 applies |
| crcErrors | u16 | frames dropped for a bad CRC |
| lastError | u8, u8, u16 | the last `NAK` code, section and record |
| uptimeS | u32 | |
| pioStalls | u32 | (newer firmware, the ESP32 reads it when it is there) frames where the PIO ran out of data before the DMA was done (`FDEBUG.TXSTALL`): the output stopped mid-frame, the LEDs may latch there (a glitch). Since the boot / `STATS_RESET` |
| framesOut | u32 | (newer firmware) frames sent out, repeats of the same buffer too |

### 5.4 NAK codes

| code | name | |
|---|---|---|
| 1 | `unknown_type` | |
| 2 | `bad_length` | the payload does not match the type |
| 3 | `too_big` | `FX_BEGIN`: the FXB does not fit |
| 4 | `bad_offset` | `FX_DATA`: record = the expected offset (low 16 bits; the full value is in `STATUS`) |
| 5 | `no_transfer` | `FX_DATA` / `FX_END` without `FX_BEGIN` |
| 6 | `fxb_rejected` | a check of FX_VM_SPEC.md section 6 failed: section = the check number, record = the record index |
| 7 | `crc` | `FX_END`: the CRC-32 does not match |
| 8 | `bad_index` | `PARAM_SET` / `PARAM_GET` / `OPS_GET`: the index is out of range |

### 5.5 Power limit

The strands are not run at full brightness: the wiring and the power supplies would not take it (one strand of
100 LEDs at full white is ~6 A). The tree has 16 × 100 LEDs on three 5 V 6.5 A supplies (and perhaps a 1–2 A one
for a single strand), so each supply feeds 5–6 strands, about 1.1–1.3 A per strand on average.

#### 5.5.1 First version: a fixed brightness cap

As the original controller does: the brightness is capped in software, nothing is measured or estimated. The
brightness the original runs at is enough, so this is all the first version has.

- `maxBrightness` caps every color channel after the effect: `out = value × min(brightness, maxBrightness) / 255`.
- A built-in default cap in the RP2040 firmware applies from the boot until the first `SETTINGS`, and the RP2040
  never takes a `maxBrightness` above a compile-time maximum. A new or reset RP2040 can never overload anything,
  also before the ESP32 is up.
- To pick the cap: compare with the original controller by eye or with a meter, or count the worst case: all LEDs of
  a supply at full white. With 5 strands on a 6.5 A supply that is a cap of about 255 × 6.5 A / (5 × 6 A) ≈ 55
  (the dark current of the LEDs not counted). Effects are rarely full white, so the cap of the original is likely
  higher than that.
- The software cap does not replace the fuses of the supplies and the strands.

#### 5.5.2 Later: estimated current per supply, current sensors

Not in the first version; kept here for when a dynamic limit is wanted (more brightness for effects that light
few LEDs). It needs the messages `POWER` and `TEST`.

Every frame, after the effect and the brightness, core1 estimates
the current of every power group and scales the frame down when a limit would be passed:

```
I(channel) = N × idleMa + Σ over its LEDs (R × maR + G × maG + B × maB) / 255
I(group)   = Σ I(channel) of the channels in the group
scale      = min( 1, (limitMa(group) - idle) / (I(group) - idle) for every group,
                     (chLimitMa - idle)       / (I(channel) - idle) for every channel )
```

- **One scale for the whole tree** (default): every strand is dimmed the same, so strands on different supplies
  never look different. `flags` bit 0 = per group instead.
- **The channel limit** (`chLimitMa`) is for the wiring of one strand. A group limit alone would let one bright
  strand take the whole supply.
- **Only one strand lit** needs no override: the estimate of the group is then low, so that strand may get brighter,
  up to `chLimitMa`. The limit follows what is really shown.
- **No flicker:** the scale goes down at once (the same frame) and up slowly (about 1 s from limited to free).

`POWER` payload:

| field | type | notes |
|---|---|---|
| idleMa | u16 | current of one dark LED, in 1/100 mA (WS2812B: about 0.6–1 mA) |
| maR, maG, maB | u16 | current of one LED with that color at 255, in 1/100 mA (about 12–20 mA each) |
| chLimitMa | u16 | the limit of one strand |
| flags | u8 | bit 0: scale per group instead of one scale for the tree |
| nGroups | u8 | 1..8 |
| groups | n × (channelMask u16, limitMa u16, sensor u8) | `sensor` = index of a current sensor, 0xFF = none |

The estimate needs no sensor. A channel that is in no group is never lit.

**Current sensors (optional):** one INA219/INA226 per supply on the I2C of the RP2040, read by core0 about 10 times
a second. They are used two ways:

1. **Calibration:** the ESP32 runs `TEST` steps (all dark, then red, green and blue at 255 on one strand at a time)
   and reads `measMa` from `STATUS`. The differences give `idleMa`, `maR`, `maG` and `maB` for these strands; the
   ESP32 stores them in its cfg and sends them with `POWER`.
2. **In operation:** when a measured group current is above its estimate, core1 scales by the ratio (measured /
   estimated, smoothed), so a wrong calibration or warm LEDs cannot push a supply over its limit. Above
   `limitMa` + 10 % the output goes to the default effect at low brightness and the reason is in `lastError`.

## 6. DALHAL side

The DALHAL device `FX_RP2040` on the ESP32 ([FX_RP2040.md](FX_RP2040.md); the first version has the link, the
settings, the params and the status, not the items marked later):

- cfg: the UART pins and baud rate, the SWD and RUN pins, `fx` (the path of the `.fxb`), `params`, `brightness`,
  `maxbrightness`, `fps` (later the power groups and a calibration command, 5.5.2);
- keeps the link up, sends the FXB and the settings when the RP2040 has rebooted, and resets the RP2040 with RUN
  when the link stays down;
- the same commands as a WS2812 strip with an FXB (`#fx/<path>`, `#param/<name>/<value>`, `#status`), and
  `#ops` for the GUI extension (the RP2040's own op table, streamed from `OPS_GET`);
- the firmware update of the RP2040 (section 7).

## 7. Firmware update over SWD

The ESP32 flashes the RP2040 as a debugger does: it halts the cores over SWD, loads a small flash routine into
RP2040 RAM (or calls the boot ROM flash functions), writes the new firmware image, verifies it and lets the
RP2040 run. The image is uploaded to the ESP32 over WiFi first (LittleFS or SD).

- It needs no code on the RP2040 and works even when the RP2040 firmware is broken, so the RP2040 can never lock
  itself out in the field.
- Both RP2040 cores sit on one SWD bus (multidrop, SWD v2); the ESP32 must select a target before it talks to it.
- It is built with bit-banged SWD, a rescue reset and the boot ROM flash functions, in the
  [SWD_BRIDGE](SWD_BRIDGE.md) device.

## 8. Open questions

- One effect at a time, or several FXB loaded and switched by an index (no new transfer for a switch)?
- Should the RP2040 keep the last FXB in its own flash after all, so the tree shows the right effect at once after
  a power cut, also when the ESP32 has not started yet? Writing the flash pauses XIP, but core1 runs from RAM, so
  the LEDs would not stop.
- SWD flashing from the ESP32: own implementation, or a port of an existing one?
