# DALHAL recovery updater

A minimal ESP-IDF app in the `factory` partition. It only receives a new DALHAL firmware and writes it to the
single app partition (`ota_0`). DALHAL itself has no second app copy any more: the space of the old `app1` goes to
the app (4 MB flash: 2.125 MB instead of 1.44 MB).

Despite the name, updating is its everyday job: every OTA update of DALHAL goes through it (DALHAL restarts into
it), and recovering a broken app is the exception. As DALHAL can not overwrite the partition it runs from, the updater
is also what makes OTA possible at all: a device can only be updated over the network when this safety net is on it.

Layouts (every ESP32 env of `targets/esp-idf`):

| Partition | 4 MB `partitions_recovery_32mbit.csv` | 8 MB `partitions_recovery_64mbit.csv` |
|---|---|---|
| recovery (factory) | 0x010000, 768 KB | 0x010000, 768 KB |
| app (ota_0) | 0x0D0000, 2.125 MB | 0x0D0000, 5.06 MB |
| coredump | 0x2F0000, 128 KB | 0x5E0000, 128 KB |
| spiffs (LittleFS) | 0x310000, 960 KB | 0x600000, 2 MB |

4 MB: nvs, otadata, coredump and spiffs keep the places of the old two app layout, so the WiFi settings and the
LittleFS data survive the change. 8 MB: the filesystem moved, back up its data before the change.

Sizes of the updater (ESP-IDF 5.5, `-Os`): ESP32 595 KB, ESP32-C3 613 KB, ESP32-C6 695 KB. Most of it is the
WiFi stack (net80211, pp, phy, wpa: about 300 KB on the ESP32), lwIP and mbedcrypto.

## First flash: one image (full_<board>)

A new device gets the recovery and DALHAL in one go: the root env `full_<board>` (e.g. `full_esp32dev`,
`full_waveshare_esp32c6_zero_8mb`) builds both (`tools/pio_full_image.py`) and merges bootloader, partition table,
an empty otadata, the recovery and DALHAL into `dist/dalhal-full-<board>.bin`, with a `.txt` next to it (contents,
flash size, git commit, how to flash it). Build makes the file, Upload writes it at 0x0 over serial (COM port of the
status bar, of the env, or of the targets/esp-idf env; an IP is refused, OTA stays with idf_/recovery_). Upload
writes the parts one by one, so NVS (the WiFi settings, 0x9000 between the partition table and otadata) and LittleFS
stay.

Without PlatformIO: `esptool.py --chip <chip> --port <port> write_flash 0x0 dalhal-full-<board>.bin`, or a web
flasher at address 0x0. That one file covers the gaps between the parts with 0xFF, so it also erases NVS (the WiFi
settings): fine for a new device, then set the WiFi with InitialCfgGui. LittleFS (cfg) stays; `esptool.py
erase_flash` first for a completely clean device. The empty otadata starts the recovery, which sees a valid app and starts DALHAL at once.
The upload saves both ELFs in `secrets/flashed/<port>/` as the other uploads (`tools/dalhal_save_elf.py`).

## When it runs

- DALHAL asked for it (`src/System/RecoveryUpdater.cpp`): NVS `recovery`/`req` = 1 and boot partition = factory,
  then restart. From `system/update` (also the button "start the updater" in the System Info tab) and from an
  espota invitation to the app (the app does not answer and restarts, the updater answers the next try of
  espota.py, which tries 10 times every 10 s: `pio run -t upload` with the IP works as before, ~37 s in all).
- The app is not valid: no image, an interrupted update, or a new app that was never confirmed (there is only one
  app partition, so this is not a rollback to an older DALHAL, the updater takes its place): a new app is confirmed
  (`esp_ota_mark_app_valid_cancel_rollback`) when its network is up; restarted before that (crash, hang + watchdog,
  power loss) the bootloader marks it invalid and starts the updater (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` in
  both projects).
- Otherwise (e.g. after serial flashing, which writes an empty otadata, so the bootloader starts factory) it boots
  the app at once, before the network is started.

Without an update for `idle` seconds (default 600) it boots the app again, when the app is valid.

A crash of a confirmed DALHAL does not start the updater: DALHAL itself then starts its failsafe mode for 10 minutes
(network, GUI, files, OTA, no devices or scripts, see [docs/ARCHITECTURE.md](../../docs/ARCHITECTURE.md)). The
updater is for a firmware that is broken from the start, failsafe mode for a working firmware that crashed because of
what it was given to run.

## Network

- WiFi STA with the credentials esp_wifi stored for DALHAL (NVS `nvs.net80211`), nothing is written back.
- W5500 Ethernet when NVS `recovery`/`eth` = 1 (pins and static fallback address there, see `main/rc_config.h`).
- WiFi settings over the serial port, as DALHAL: `wifi/scan` and `wifi/set_b64/<ssid>:<password>` (base64url),
  the same answers, so InitialCfgGui works with the recovery too (UART0, and the USB-Serial/JTAG port on the
  C3/C6; `rc_serial.cpp`). Saved where DALHAL reads them.
- No WiFi settings and no Ethernet (a new device): at once, else no address after 20 s: access point `DALHAL-Recovery-xxxxxx` (xxxxxx = the last 6 hex digits of the MAC, as DALHAL's
  `DALHAL-App-Failsafe-xxxxxx` and the format/delete confirm token), password `12345678`, http://192.168.4.1

## Updating

- Browser: `http://<ip>/` (upload page, also a LittleFS image).
- curl: `curl --data-binary @firmware.bin http://<ip>/update` (`?target=fs` for a LittleFS image, header
  `X-OTA-Password` when a password is set).
- espota (UDP 3232, as ArduinoOTA): `pio run -t upload --upload-port <ip>` with `upload_protocol = espota`.
- `POST /boot` boots the app, `GET /info` shows the app state and version.
- `POST /wifi` (also "Save WiFi" on the page) saves new WiFi settings and connects. The body is
  `<ssid b64url>:<pass b64url>` (as DALHAL's `wifi/set_b64`), header `X-OTA-Password` when a password is set.
  They are written to the NVS place DALHAL reads them from. This is the only time the recovery writes WiFi settings.

## A firmware for the wrong board

Four checks stand between a wrong image and a device that can not be reached. The last two are part of ESP-IDF and
the bootloader, so they hold even if the first ones fail:

1. **Before the upload**: the build compares its env with the device (`tools/dalhal_target_check.py`, it asks the
   device by `system/info` when the upload port is an IP) and stops on a mismatch.
2. **Flash size**: the updater (`ImageFitsChip` in `main/rc_update.cpp`, and DALHAL's own OTA in
   `ports/esp-idf/ArduinoOTA`) refuses an image whose header asks for more flash than the chip has, on the first block.
3. **Chip**: before the new image is made the boot partition, `esp_image_verify` checks it (header, checksum,
   SHA-256, and the chip id against the chip it runs on). An ESP32 image on an ESP32-C3/C6, or the other way, is
   "not valid": it is never booted, and the app already there stays the boot partition. The bootloader checks the
   chip id again before it starts an app.
4. **Pending until the network is up**: should a wrong image get through anyway, it crashes long before its network
   is up (an image for another CPU architecture, Xtensa vs RISC-V, at its first instruction). It is still pending,
   so at the next boot the bootloader marks it invalid and starts the updater, where the right image can be uploaded.
   It is not started again, so there is no crash loop.

The only repeated cycle left is a firmware that confirms itself (its network came up) and crashes later: crash,
failsafe mode for 10 minutes, normal start, crash. That is intended: the device is reachable most of the time, and
failsafe mode takes an OTA update (it hands it to the updater, as the normal app does).

## Build and flash

```
pio run -d targets/recovery -e <env>              # the env names of targets/esp-idf
pio run -d targets/recovery -e <env> -t upload    # bootloader + partition table + recovery (factory)
```

From the root project: the envs `recovery_<env>` (and `idf_<env>` for DALHAL), `tools/pio_subproject.py`.

The DALHAL build must use the same partition table and upload its app to the app partition: all envs of
`targets/esp-idf` do (`[env]`: `board_build.app_partition_name = app`, `custom_app_offset = 0xD0000` with
the post-script `tools/pio_app_offset.py`). The espidf builder ignores `board_upload.offset_address` and uploads to
the default boot partition, which is factory: without the post-script a serial upload overwrites the updater
(happened once on .29, the updater had to be flashed again). The post-script prints what a serial upload writes.

## Migrating a device over OTA (no serial)

A device with the old two-OTA layout (`partitions_32mbit.csv` / `partitions_64mbit.csv`) is moved to the
recovery layout by OTA-uploading `recovery.bin` (`.pio/build/<env>/firmware.bin` of this project) to it
with DALHAL's normal OTA. On every start `main/rc_migrate.cpp` does the following:

- If the table at 0x8000 has the same entries as the one embedded in the build (made from the build's CSV
  by `gen_esp32part.py`, see `main/CMakeLists.txt`), nothing happens.
- If the flash is smaller than the new table needs, nothing is changed and there is an error on the console.
- If it runs from old app1, it copies its own image to the factory address (old app0), verifies it, points
  otadata there and restarts.
- If it runs at the factory address, it erases otadata, writes the new table, reads it back and restarts. The
  bootloader then starts factory, which is the recovery. Upload DALHAL to it as usual.

If `recovery.bin` is uploaded to a device that already has the recovery layout, DALHAL hands the upload to the
recovery, which writes it to the app slot. The new recovery then starts from there, copies itself to factory,
erases otadata and restarts. This updates the recovery over the network. A recovery image in the app slot is
never booted as an app (`Update::AppValid` compares the project names), so the recovery then waits for a DALHAL
upload. Before this change, such an upload would loop the device: the app slot recovery booted itself again and again.

The migration also checks the flash size in the bootloader header. OTA never updates the bootloader, and an IDF
bootloader refuses a table with a partition past its own flash size, so the device loops in `SW_RESET`. This
happened on 2026-12-02 on a WROVER (8 MB chip) whose Arduino bootloader was built for 4 MB, migrated with the 8 MB
recovery. When the bootloader is too small, nothing is changed and the recovery rolls back to the DALHAL that
uploaded it. Since 2026-12-03 the recovery first patches the header instead, when the chip is big enough (what
`esptool --flash_size` does: the size field and the appended SHA256, only the two changed sectors, read back and
the original written back on a write error). A power loss in those ~100 ms needs a serial flash of the
bootloader. With secure boot or flash encryption it is not patched and the rollback stays.

The chip size comes from the JEDEC id. If the chip does not report it, the size of the recovery build is used.
A read test then checks it: a chip ignores the address bits above its size, so a smaller chip mirrors (0x401000
reads the same as 0x1000 on 4 MB). The bootloader and partition table sectors are compared at plus half the
needed size. If the chip is too small or unknown, the recovery rolls back to the previous DALHAL.

Every step can lose power safely except the ~50 ms while the table sector is erased and written. nvs (WiFi)
keeps its place. LittleFS keeps its place in the 4 MB layout but moves in the 8 MB layout, so back it up first.
This needs `CONFIG_SPI_FLASH_DANGEROUS_WRITE_ALLOWED=y`, which is set in all `sdkconfig.<env>`.

## Not done yet

- An OTA password (NVS `otapw`): DALHAL has none today, nothing writes it yet.
- Removing the app's own OTA receiver (ArduinoOTA port, OTA.cpp): still needed by the envs with the old two app
  layout; with the recovery layout only the invitation hook of it is used.
- The Arduino envs (arduino-esp32 ArduinoOTA has no invitation hook), a factory reset GPIO (bootloader), RMII
  Ethernet, the 8/16 MB layouts, faster transfers (lwIP TCP window).

## Notes

- PlatformIO does not rebuild the bootloader when `sdkconfig.defaults` changes a bootloader option: delete
  `.pio/build/<env>/bootloader*` (rollback was missing in the first flashed bootloader because of that).
