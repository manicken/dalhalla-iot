# DALHAL recovery updater

A minimal ESP-IDF app in the `factory` partition. It only receives a new DALHAL firmware and writes it to the
single app partition (`ota_0`). DALHAL itself has no second app copy any more: the space of the old `app1` goes to
the app (4 MB flash: 2.125 MB instead of 1.44 MB).

Layout: `partitions_recovery_32mbit.csv` (nvs, otadata, coredump and spiffs keep their places, so the WiFi
settings and the LittleFS data survive the change).

| Partition | Offset | Size |
|---|---|---|
| recovery (factory) | 0x010000 | 768 KB |
| app (ota_0) | 0x0D0000 | 2.125 MB |

Sizes of the updater (ESP-IDF 5.5, `-Os`): ESP32 595 KB, ESP32-C3 613 KB, ESP32-C6 695 KB. Most of it is the
WiFi stack (net80211, pp, phy, wpa: about 300 KB on the ESP32), lwIP and mbedcrypto.

## When it runs

- DALHAL asked for it (`src/System/RecoveryUpdater.cpp`): NVS `recovery`/`req` = 1 and boot partition = factory,
  then restart. From `system/update` (also the button "start the updater" in the System Info tab) and from an
  espota invitation to the app (the app does not answer and restarts, the updater answers the next try of
  espota.py, which tries 10 times every 10 s: `pio run -t upload` with the IP works as before, ~37 s in all).
- The app is not valid: no image, an interrupted update, or a rollback: a new app is confirmed
  (`esp_ota_mark_app_valid_cancel_rollback`) when its network is up; restarted before that (crash, hang + watchdog,
  power loss) the bootloader marks it invalid and starts the updater (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` in
  both projects).
- Otherwise (e.g. after serial flashing, which writes an empty otadata, so the bootloader starts factory) it boots
  the app at once, before the network is started.

Without an update for `idle` seconds (default 600) it boots the app again, when the app is valid.

## Network

- WiFi STA with the credentials esp_wifi stored for DALHAL (NVS `nvs.net80211`), nothing is written back.
- W5500 Ethernet when NVS `recovery`/`eth` = 1 (pins and static fallback address there, see `main/rc_config.h`).
- No address after 60 s: access point `DALHAL-Recovery-xxxxxx`, password `12345678`, http://192.168.4.1

## Updating

- Browser: `http://<ip>/` (upload page, also a LittleFS image).
- curl: `curl --data-binary @firmware.bin http://<ip>/update` (`?target=fs` for a LittleFS image, header
  `X-OTA-Password` when a password is set).
- espota (UDP 3232, as ArduinoOTA): `pio run -t upload --upload-port <ip>` with `upload_protocol = espota`.
- `POST /boot` boots the app, `GET /info` shows the app state and version.

## Build and flash

```
pio run -d targets/recovery                 # esp32dev, also -e seeed_xiao_esp32c3 / waveshare_esp32c6_zero
pio run -d targets/recovery -t upload       # bootloader + partition table + recovery (factory)
```

The DALHAL build must use the same partition table and upload its app to the app partition: env
`esp32dev_recovery` in `targets/esp-idf` (`board_build.app_partition_name = app`, `custom_app_offset = 0xD0000` with
the post-script `tools/pio_app_offset.py`). The espidf builder ignores `board_upload.offset_address` and uploads to
the default boot partition, which is factory: without the post-script a serial upload overwrites the updater
(happened once on .29, the updater had to be flashed again). The post-script prints what a serial upload writes.

## Not done yet

- An OTA password (NVS `otapw`): DALHAL has none today, nothing writes it yet.
- Removing the app's own OTA receiver (ArduinoOTA port, OTA.cpp): still needed by the envs with the old two app
  layout; with the recovery layout only the invitation hook of it is used.
- The Arduino envs (arduino-esp32 ArduinoOTA has no invitation hook), a factory reset GPIO (bootloader), RMII
  Ethernet, the 8/16 MB layouts, faster transfers (lwIP TCP window).

## Notes

- PlatformIO does not rebuild the bootloader when `sdkconfig.defaults` changes a bootloader option: delete
  `.pio/build/<env>/bootloader*` (rollback was missing in the first flashed bootloader because of that).
