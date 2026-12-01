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

#include "rc_config.h"

#include <cstdio>
#include "nvs_flash.h"
#include "nvs.h"

namespace Recovery {

    Config cfg;

    static void Str(nvs_handle_t h, const char* key, char* out, size_t size) {
        size_t len = size;
        if (nvs_get_str(h, key, out, &len) != ESP_OK) return; // keeps the default
    }
    static void I8(nvs_handle_t h, const char* key, int8_t& out) { int8_t v; if (nvs_get_i8(h, key, &v) == ESP_OK) out = v; }
    static void U8(nvs_handle_t h, const char* key, uint8_t& out) { uint8_t v; if (nvs_get_u8(h, key, &v) == ESP_OK) out = v; }

    void LoadConfig() {
        esp_err_t err = nvs_flash_init();
        if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
            // never erased here: the WiFi credentials are in it, an NVS the recovery can not read stays for DALHAL
            printf("recovery: NVS can not be read (%d), defaults used\r\n", (int)err);
            return;
        }
        nvs_handle_t h;
        if (nvs_open("recovery", NVS_READONLY, &h) != ESP_OK) {
            printf("recovery: no settings (NVS \"recovery\"), defaults used: WiFi only, no password\r\n");
            return;
        }
        Str(h, "host", cfg.host, sizeof(cfg.host));
        Str(h, "otapw", cfg.otaPw, sizeof(cfg.otaPw));
        uint32_t idle; if (nvs_get_u32(h, "idle", &idle) == ESP_OK) cfg.idleS = idle;
        uint8_t eth = 0; U8(h, "eth", eth); cfg.eth = (eth == 1);
        U8(h, "eth_bus", cfg.ethBus);
        I8(h, "eth_sck", cfg.sck); I8(h, "eth_miso", cfg.miso); I8(h, "eth_mosi", cfg.mosi);
        I8(h, "eth_cs", cfg.cs); I8(h, "eth_irq", cfg.irq); I8(h, "eth_rst", cfg.rst);
        U8(h, "eth_mhz", cfg.mhz);
        Str(h, "ip", cfg.ip, sizeof(cfg.ip));
        Str(h, "gw", cfg.gw, sizeof(cfg.gw));
        Str(h, "mask", cfg.mask, sizeof(cfg.mask));
        Str(h, "dns", cfg.dns, sizeof(cfg.dns));
        nvs_close(h);
        if (cfg.eth && (cfg.sck < 0 || cfg.mosi < 0 || cfg.miso < 0 || cfg.cs < 0)) {
            printf("recovery: W5500 settings incomplete, Ethernet off\r\n");
            cfg.eth = false;
        }
    }

    bool TakeUpdateRequest() {
        nvs_handle_t h;
        if (nvs_open("recovery", NVS_READWRITE, &h) != ESP_OK) return false;
        uint8_t req = 0;
        const bool requested = nvs_get_u8(h, "req", &req) == ESP_OK && req == 1;
        if (requested) { nvs_erase_key(h, "req"); nvs_commit(h); }
        nvs_close(h);
        return requested;
    }
}
