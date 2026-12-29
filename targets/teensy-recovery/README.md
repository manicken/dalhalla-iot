# Teensy 4 recovery (boot selector + updater)

The Teensy 4.1 counterpart of the ESP32 recovery updater (`targets/recovery`): a firmware update over the network
never leaves the board without a way back, and a new firmware that does not come up is replaced by the updater.

## Flash layout (Teensy 4.1, 8 MB at 0x60000000)

| Area | Offset | Size | Written by |
|---|---|---|---|
| Boot selector | 0x000000 | 64 KB | USB only (never over the network) |
| Updater | 0x010000 | 512 KB | USB, or DALHAL: `POST /update?target=recovery` |
| App (DALHAL) | 0x090000 | up to 0x5C0000 | USB, or the updater: `POST /update` |
| LittleFS | 0x5C0000 | 2 MB | DALHAL |
| EEPROM emulation | 0x7C0000 | 256 KB | Teensyduino |

All numbers are in [shared/teensy_boot_layout.h](shared/teensy_boot_layout.h). The C code and the Python build
scripts (`tools/teensy_layout.py`) both read that file. The app linker script gets its FLASH origin from it
(`tools/pio_teensy.py` in the root), and the updater's from `tools/pio_recovery.py`.

## Boot state

There is a small state block in OCRAM at 0x2027FF60, just below Teensyduino's CrashReport block:

- It holds a magic value, the state, and the inverted state.
- It survives a soft restart and is lost at power off.
- The SNVS LPGPR registers were tried first, but on the Teensy 4.1 they do not keep their writes.

The selector ([boot/boot.c](boot/boot.c)) runs from the ROM's entry point at every start and picks an image:

| Condition | Starts |
|---|---|
| no valid updater | app |
| state `REQ` (DALHAL asked for an update), `FAILED`, or no valid app | updater |
| state `TRIAL` (a new app) | app, and the start is counted. After 3 starts without a confirm: `FAILED`, then the updater |
| anything else | app |

DALHAL clears `TRIAL` once its network is up (`RecoveryUpdater::ConfirmApp`).

The counting only helps when the new app restarts by itself, for example after a crash (Teensyduino's fault
handler restarts the board). A new app that hangs without restarting stays hung until power off or a reset.

## Updater ([src/](src/))

The updater is a minimal Teensyduino + QNEthernet firmware:

- It gets its address by DHCP, uses the hostname `dalhal-<last 3 MAC bytes>`, and announces mDNS `_http._tcp`.
- It flashes LED 13 briefly, except when pin 13 is the SCK of a W5500.
- It uses the same Ethernet hardware as DALHAL (see below).
- It starts the hardware watchdog WDOG1 (16 s, [shared/tb_wdog.h](shared/tb_wdog.h)) and feeds it in its loop, the HTTP
  read loops and the flash erase. A hung updater resets and comes back (the boot state is kept). DALHAL starts the
  same watchdog; it can not be stopped once started.

### Ethernet hardware

The updater has both Ethernet drivers of DALHAL ([ports/teensy/QNEthernetDriver](../../ports/teensy/QNEthernetDriver)):
the built-in MAC + PHY of the Teensy 4.1, and a W5500 on SPI bus 0. It does not read `/sys/cfg.json`. DALHAL copies
the choice at every boot into the EEPROM emulation ([shared/tb_netcfg.h](shared/tb_netcfg.h), the last 16 bytes):

- the `W5500` item of `/sys/cfg.json`: kind W5500 with its `cs`, `rst` and the pins of its SPI item
- no item: automatic

Nothing is written when the record did not change. Without a valid record (a board that never ran this DALHAL) the
updater is automatic, as DALHAL without the item: the built-in Ethernet when its PHY answers, else a W5500 on CS 10.

With a W5500 record on a 4.1 the cable decides, as in DALHAL: the one that gets a link first (the W5500 when both
or neither have one within 4 s); a W5500 that does not answer: the built-in Ethernet. `[recovery] Ethernet
hardware:` in the log says why. Only at boot: a cable moved to the other port is used from the next restart.

The updater always polls the W5500, also when DALHAL uses its INT pin. With INT the updater lost the first TCP
window of an upload and the sender gave up (the cause is not found yet; DALHAL's own receive with INT works).
Polled, an update over a W5500 takes about 2.5-3 s.

The build takes the W5500 driver patches of [tools/qn_patches.py](../../tools/qn_patches.py) (bounded waits, INT
handling), not DALHAL's TCP flow control patch.

It has these routes:

| Route | Does |
|---|---|
| `GET /` | Upload page |
| `GET /info` | JSON: `recovery`, `id`, `reason`, `app` state, `hostname`, `eth` (`built-in` or `W5500`) |
| `POST /update` | The body is the DALHAL `firmware.hex`. It is written into the app area while it arrives. Then the state becomes `TRIAL` and the board restarts. |
| `POST /boot` | Starts the app (if it is valid) |

If DALHAL asked for the update and nothing happens for 10 minutes, the updater starts the app again.

The flash writer is [shared/tb_flashwriter.cpp](shared/tb_flashwriter.cpp). Both the updater and DALHAL use it, and
it works like this:

1. At the start it erases the first two sectors of the target area, so the old image is invalid from then on.
2. It keeps the first 8 KB (FlexSPI config + IVT) in RAM and writes them last, after these checks:
   - the HEX checksums
   - the end record
   - the headers are linked for this area
   - the id string is present: `DALHAL-OTA-T4` for an app, `DALHAL-RECOVERY-T4` for the updater
3. It skips data for the other areas, so a full image (`firmware_full.hex`) can also be sent.

A power loss during an update leaves an invalid app. The selector then starts the updater, so the board does not
need USB.

### Upload speed

An update of 760 KB HEX is received and written in about 1.3 s. Two settings make that possible:

- The expected image area is erased before the body is read (`TbFlashWriter::EraseAhead`).
- The TCP receive window stays at the lwIP default of 4 segments. QNEthernet's Ethernet receive ring has only 5
  frames. A larger window overflows the ring while a flash page is written (interrupts are off), the sender loses
  frames, and the upload takes 8-24 s instead.

Over a W5500 (polled, SPI at 30 MHz) the same update takes about 2.5-3 s. The W5500 has its own 16 KB receive
buffer, so no frames are lost while a flash page is written.

## Building and uploading

The root env `teensy41_recovery` (`pio run -e teensy41_recovery`) builds this project. You can also build it
directly:

```
pio run -d targets/teensy-recovery -e teensy41
```

This produces:

- `boot.hex`, built by [tools/build_boot.py](tools/build_boot.py)
- the updater's `firmware.hex`
- `recovery.hex`, which is the boot selector + the updater

To upload it:

- **USB:** `pio run -d targets/teensy-recovery -e teensy41 -t upload` writes `recovery.hex`.
- **Network:** with `--upload-port <ip>`, DALHAL must be running on the board. The upload goes to DALHAL's
  `POST /update?target=recovery`, and DALHAL keeps running.

The DALHAL env `teensy41` links the app at 0x60090000 and also writes `firmware_full.hex`, which is `recovery.hex`
from this project + the app:

- **USB upload:** `pio run -e teensy41 -t upload --upload-port <any COM port>` (the root env; or
  `pio run -d targets/teensy -t upload` without a port) sends `firmware_full.hex`. Build this project first.
- **Network upload:** `python tools/teensy_http_upload.py <ip> targets/teensy/.pio/build/teensy41/firmware.hex`
  (or `pio run -e teensy41 -t upload --upload-port <ip>`) does the whole
  update:
  1. DALHAL gets an empty `POST /update`, answers 503, and restarts into the updater.
  2. The file goes to the updater.
  3. The script waits until DALHAL answers again.

A board that still runs the old layout (DALHAL at 0x60000000) needs one USB upload of `firmware_full.hex`.
