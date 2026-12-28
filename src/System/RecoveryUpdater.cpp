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

#include "RecoveryUpdater.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <cstdio>
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <System/Network/Links/EthW5500Link.h>

namespace RecoveryUpdater {

    static const char NS[] = "recovery"; // the namespace the updater reads (targets/recovery/main/rc_config.h)

    static const esp_partition_t* Factory() {
        return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    }

    bool Available() {
        const esp_partition_t* f = Factory();
        return f != nullptr && esp_ota_get_running_partition() != f;
    }

    void SyncSettings() {
        if (!Available()) return;
        nvs_handle_t h;
        if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) { printf("recovery updater: NVS can not be opened\r\n"); return; }
#if defined(DALHAL_BACKEND_ESPIDF) && DALHAL_NET_W5500_SUPPORT
        const Network::EthW5500Link::Config* c = Network::EthW5500Link::GetConfig();
        nvs_set_u8(h, "eth", c ? 1 : 0);
        if (c) {
            nvs_set_u8(h, "eth_bus", c->spiBus);
            nvs_set_i8(h, "eth_sck", (int8_t)c->sck);
            nvs_set_i8(h, "eth_miso", (int8_t)c->miso);
            nvs_set_i8(h, "eth_mosi", (int8_t)c->mosi);
            nvs_set_i8(h, "eth_cs", (int8_t)c->cs);
            nvs_set_i8(h, "eth_irq", (int8_t)c->irq);
            nvs_set_i8(h, "eth_rst", (int8_t)c->rst);
            nvs_set_u8(h, "eth_mhz", (uint8_t)c->mhz);
            nvs_set_str(h, "ip", c->fallbackIp.c_str());
            nvs_set_str(h, "gw", c->fallbackGateway.c_str());
            nvs_set_str(h, "mask", c->fallbackSubnet.c_str());
            nvs_set_str(h, "dns", c->fallbackDns.c_str());
        }
#else
        nvs_set_u8(h, "eth", 0);
#endif
        nvs_commit(h);
        nvs_close(h);
    }

    bool Request() {
        if (!Available()) { printf("recovery updater: not on this device (no factory partition)\r\n"); return false; }
        SyncSettings();
        nvs_handle_t h;
        if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) { printf("recovery updater: NVS can not be opened\r\n"); return false; }
        const bool ok = nvs_set_u8(h, "req", 1) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
        if (!ok) { printf("recovery updater: the request could not be written\r\n"); return false; }
        if (esp_ota_set_boot_partition(Factory()) != ESP_OK) { printf("recovery updater: factory can not be booted\r\n"); return false; }
        printf("recovery updater: requested, restart into it\r\n");
        return true;
    }

    void ConfirmApp() {
        esp_ota_img_states_t state;
        const esp_partition_t* run = esp_ota_get_running_partition();
        if (run == nullptr || esp_ota_get_state_partition(run, &state) != ESP_OK) return;
        if (state == ESP_OTA_IMG_PENDING_VERIFY) {
            esp_ota_mark_app_valid_cancel_rollback();
            printf("recovery updater: the new firmware is confirmed (reachable), no rollback\r\n");
        }
    }
}

#elif defined(DALHAL_PLATFORM_TEENSY4)

#include <Arduino.h>
#include <string.h>
#include "teensy_boot_layout.h" // targets/teensy-recovery/shared (include dir set by tools/pio_teensy.py)
#include "tb_netcfg.h"
#include <System/Network/Links/EthNativeLink.h> // the W5500 wiring

namespace RecoveryUpdater {

    bool Available() { return tb_image_entry(TB_UPDATER_OFF, TB_UPDATER_SIZE) != 0; }

    void SyncSettings() {
        if (!Available()) return;
        // the updater uses DHCP and the default name, it needs only the Ethernet hardware (shared/tb_netcfg.h)
        tb_netcfg_t c;
        memset(&c, 0, sizeof(c));
        c.kind = TB_NET_AUTO;
        c.cs = c.rst = c.irq = c.sck = c.miso = c.mosi = -1;
        const Network::EthNativeLink::W5500Config* w = Network::EthNativeLink::GetW5500Config();
        if (w != nullptr) {
            c.kind = TB_NET_W5500;
            c.cs = (int8_t)w->cs; c.rst = (int8_t)w->rst; c.irq = (int8_t)w->irq;
            c.sck = (int8_t)w->sck; c.miso = (int8_t)w->miso; c.mosi = (int8_t)w->mosi;
        }
        tb_netcfg_write(&c); // writes only a change
    }

    bool Request() {
        if (!Available()) { Serial.println(F("recovery updater: none on this device")); return false; }
        SyncSettings();
        tb_write(tb_make(TB_REQ, 0));
        Serial.println(F("recovery updater: requested, restart into it"));
        return true;
    }

    void ConfirmApp() {
        if (tb_state(tb_read()) == TB_TRIAL) {
            tb_write(tb_make(TB_NONE, 0));
            Serial.println(F("recovery updater: the new firmware is confirmed (reachable), no rollback"));
        }
    }

    const char* Description() {
        if (!Available()) return nullptr;
        // the updater area is mapped: a search for the tag (~1 ms for the 512 KB)
        static const char tag[] = TB_UPDATER_DESC;
        const char* p = (const char*)(TB_FLASH_BASE + TB_UPDATER_OFF);
        const char* end = p + TB_UPDATER_SIZE - sizeof(tag) - 40;
        for (; p < end; p++) {
            if (*p == tag[0] && memcmp(p, tag, sizeof(tag) - 1) == 0) return p + sizeof(tag) - 1;
        }
        return nullptr;
    }
}

#endif
