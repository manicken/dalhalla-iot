# SWD_BRIDGE: SWD from the ESP32

`SWD_BRIDGE` turns two GPIOs of the ESP32 into an SWD port to a microcontroller. The ESP32 then works as the debug
probe. It reads the IDs of the target and writes a new firmware into it, and nothing has to run on the target for
this. A target in the field can thus always be updated over WiFi, even when its firmware is broken.

**Target:** RP2040 only so far.

**Status:** works on hardware (ESP32 + RP2040 B2): probe and flashing. Also tested in pc_sim against a bit-level
model of the RP2040.

## Wiring

Connect SWCLK, SWDIO and GND. RUN is optional.

Keep the wires short: the boards sit side by side. Both pins are inputs whenever nothing runs, so the wires are
passive.

## Configuration

```json
{ "type": "SWD_BRIDGE", "uid": "swd", "swclk": 18, "swdio": 19 }
```

| field | | default | |
|---|---|---|---|
| `swclk` | required | | SWCLK of the target |
| `swdio` | required | | SWDIO of the target |
| `runpin` | | none | RUN/reset of the target. It is pulsed low after a flash. Without it, the target restarts through its own watchdog |
| `target` | | `rp2040` | the kind of target; only `rp2040` so far |

`runpin` can not be shared with another device. When an `FX_RP2040` already has the RUN pin, leave `runpin` out
here: the watchdog restart works just as well.

## Functions

| command | |
|---|---|
| `hal/read/string/swd#probe` | JSON with the DPIDR of both cores, CHIP_ID, CPUID, revision and whether core0 is halted. The target keeps running |
| `hal/write/string/swd#flash/<path>` | flashes a `.uf2` or `.bin` from the ESP32 file system, e.g. `#flash/fx/fw.uf2` |
| `hal/exec/swd#abort` | aborts a running flash |
| `hal/read/value/swd` | 1 while a flash runs (also `#busy`) |
| `hal/read/string/swd` | JSON with `target`, `busy`, `flashCount` and the `flash` object of the last flash: `state`, `path`, `size`, `done` (bytes), `ms`, `error` |

A probe is the first test after wiring. If both DPIDR values read `0x0BC12477`, SWD works.

## Flashing an RP2040

1. **Upload.** Put the image on the ESP32 in the Files tab, e.g. `/fx/fw.uf2`. A `.uf2` must start at `0x10000000`
   and be contiguous; a `.bin` is written from the start of flash.
2. **Start.** Run `hal/write/string/swd#flash/fx/fw.uf2`.
3. **Follow.** Watch progress in `hal/read/string/swd`. When the flash ends, the result is also sent to all
   WebSocket clients (the web GUI console shows it):

   ```json
   {"type":"swd_flash","uid":"swd","state":"done","path":"/fx/fw.uf2","size":18176,"done":18176,"ms":6027,"error":""}
   ```

   `state` is `done` or `failed`; `error` says why it failed.

How it is done:

- **Rescue reset.** The ESP32 wakes the SWD port (dormant → SWD), selects the rescue DP and asks for a reset. The
  boot ROM then halts core0 before any user code runs, so even a firmware that hangs or turns off SWD can be
  replaced.
- **Boot ROM functions.** The ESP32 calls the flash functions of the RP2040 boot ROM:
  - `connect_internal_flash`
  - `flash_exit_xip`
  - `flash_range_erase`
  - `flash_range_program`
  - `flash_flush_cache`
  - `flash_enter_cmd_xip`

  The data goes through a 64 KB buffer in RP2040 RAM.
- **Erase and write.** The used range is erased in 64 KB blocks, then written in 256-byte pages.
- **Verify.** Everything is read back through XIP and compared with the file.
- **Restart.** The ESP32 pulses RUN if `runpin` is set; otherwise it uses the watchdog.
- **On failure or abort,** the target is restarted anyway so it does not stay halted. A broken image can always be
  flashed again.
- **Cooperative.** The flash works up to 20 ms per loop, so the other devices keep running in between.
- **Speed.** SWD is bit-banged with direct GPIO register access, at about 1.5 MHz
  (`DALHAL_SWD_HALF_PERIOD_NS` 250, raise it for long wires). On hardware an 18 KB image takes 3 s (6 s before, at
  about 300 kHz), including the erase and the verify.

## Other devices on the same target

A device that talks to the target in another way can point at the bridge and wait while it flashes. So far this is
`FX_RP2040` with `"swd": "<uid>"`; see [FX_RP2040.md](FX_RP2040.md).

## pc_sim

In pc_sim the pins drive a bit-level model of the RP2040 (`Drivers/SWD/DALHAL_SWD_SimTarget.cpp`), covering:

- the SWD port: dormant state, multidrop, posted reads;
- the boot ROM;
- the flash.

The status JSON then has a `sim` object with:

- the counters: rescues, reboots, ROM calls, protocol errors;
- broken rules, if any;
- the CRC32 of the flash.

## Code

The driver lives in `src/DALHAL/Drivers/SWD`:

- `Port`: the bit-level SWD;
- `Dap`: DP/MEM-AP and Cortex-M halt/registers;
- `RP2040::Flasher`.

The device is in `src/DALHAL/Devices/SWD_Bridge`.

## Not yet

- debugging from a PC: CMSIS-DAP over TCP for OpenOCD/gdb, on the same port;
- other targets (e.g. STM32).
