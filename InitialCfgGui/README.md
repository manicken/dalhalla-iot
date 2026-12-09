# InitialCfgGui

The first setup of a device after it is flashed the very first time: WiFi settings over the USB cable, no access point.

Open `index.html` in a Chromium based browser (Edge, Chrome, Opera: Web Serial), **Connect** (choose the port of the
device), **Scan**, choose the network, type the password, **Send Wi-Fi config**. The device answers
`wifi/set_b64/OK` and connects. The log shows what the device prints, the field at the bottom sends any command.

- ESP32 / ESP8266: the USB-UART chip of the board (CP210x, CH340, FTDI).
- ESP32-C3 / C6: the built in USB-Serial/JTAG port too (DALHAL reads commands from it, ESP-IDF itself only from UART0).
- The recovery updater understands the same two commands: a device that is stuck in the recovery without WiFi
  gets its WiFi the same way.
- No cable to the device: its access point `DALHAL-App-Failsafe-<last 6 hex digits of the MAC>`, http://192.168.4.1.

`index.html.gz` is the same file gzipped.
