/*
  Dalhalla IoT — JSON-configured HAL/DAL + Script Engine
  HAL = Hardware Abstraction Layer
  DAL = Device Abstraction Layer

  Provides IoT firmware building blocks for home automation and smart sensors.

  Copyright (C) 2026 Jannik Svensson

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program. If not, see <https://www.gnu.org/licenses/>.
*/

/**
  The settings of the recovery updater, NVS namespace "recovery" (written by DALHAL when its network config
  changes, the recovery only reads them). The WiFi credentials are not here: they are the ones esp_wifi stored
  itself (WiFi.begin() of DALHAL, NVS "nvs.net80211"), the recovery uses them as they are.

    host     string  hostname (DHCP), default "dalhal-recovery"
    otapw    string  password for espota and HTTP (header X-OTA-Password), empty = none (as DALHAL today)
    idle     u32     seconds without an update before it boots the app again (when the app is valid), default 600
    eth      u8      1 = W5500 on SPI
    eth_bus  u8      SPI bus index (ESP32 0 = SPI3/VSPI, 1 = SPI2/HSPI; C3/C6 0 = SPI2)
    eth_sck, eth_miso, eth_mosi, eth_cs, eth_irq, eth_rst   i8 GPIOs, irq/rst -1 = not connected
    eth_mhz  u8      SPI clock, default 20
    ip, gw, mask, dns   strings, static Ethernet address used when DHCP gives none within 10 s
    req      u8      1 = DALHAL asked for an update (system/update), the recovery clears it. Without it and with a
                     valid app the recovery boots the app at once: an empty otadata (serial flashing writes one)
                     also starts the factory partition.
*/

#pragma once

#include <cstdint>

namespace Recovery {

    struct Config {
        char host[33] = "dalhal-recovery";
        char otaPw[65] = "";
        uint32_t idleS = 600;

        bool eth = false;
        uint8_t ethBus = 0;
        int8_t sck = -1, miso = -1, mosi = -1, cs = -1, irq = -1, rst = -1;
        uint8_t mhz = 20;
        char ip[16] = "", gw[16] = "", mask[16] = "", dns[16] = "";
    };

    extern Config cfg;

    /** nvs_flash_init + reads namespace "recovery" (missing keys keep their defaults) */
    void LoadConfig();

    /** true when DALHAL asked for the recovery (NVS "recovery"/"req" = 1), the flag is cleared */
    bool TakeUpdateRequest();
}
