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

#include "rc_update.h"

#include <atomic>
#include <cstdio>
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_app_format.h"

namespace Recovery {
namespace Update {

    static std::atomic<bool> busy{false};
    static Target target = Target::App;
    static const esp_partition_t* part = nullptr;
    static esp_ota_handle_t ota = 0;
    static uint32_t written = 0;
    static const char* lastError = "";
    static std::atomic<uint32_t> lastActivity{0};
    static uint32_t restartAtMs = 0;
    static bool bootAppOnRestart = false;

    static uint32_t NowMs() { return (uint32_t)(esp_timer_get_time() / 1000); }
    static bool Fail(const char* e) { lastError = e; printf("recovery: update failed: %s\r\n", e); return false; }

    static const esp_partition_t* AppPartition() {
        return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
    }

    bool Begin(Target t, uint32_t size) {
        bool expected = false;
        if (!busy.compare_exchange_strong(expected, true)) return Fail("another update is running");
        Touch();
        target = t;
        written = 0;
        if (t == Target::App) {
            part = AppPartition();
            if (part == nullptr) { busy = false; return Fail("no app partition (ota_0)"); }
            if (size > part->size) { busy = false; return Fail("image larger than the app partition"); }
            if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) { busy = false; return Fail("esp_ota_begin"); }
        } else {
            part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spiffs");
            if (part == nullptr) { busy = false; return Fail("no filesystem partition (spiffs)"); }
            if (size == 0 || size > part->size) { busy = false; return Fail("filesystem image size"); }
            if (esp_partition_erase_range(part, 0, (size + 4095) & ~4095u) != ESP_OK) { busy = false; return Fail("erase"); }
        }
        printf("recovery: update %s, %lu bytes\r\n", t == Target::App ? "app" : "filesystem", (unsigned long)size);
        return true;
    }

    bool Write(const uint8_t* data, size_t len) {
        if (!busy) return Fail("not started");
        Touch();
        esp_err_t err = (target == Target::App) ? esp_ota_write(ota, data, len) : esp_partition_write(part, written, data, len);
        if (err != ESP_OK) { Abort(); return Fail("write"); }
        written += (uint32_t)len;
        return true;
    }

    bool End() {
        if (!busy) return Fail("not started");
        bool ok = true;
        if (target == Target::App) {
            // esp_ota_end checks the image (header, checksum, SHA-256), only then it may be booted
            if (esp_ota_end(ota) != ESP_OK) ok = Fail("the image is not valid");
            else if (esp_ota_set_boot_partition(part) != ESP_OK) ok = Fail("set boot partition");
        }
        busy = false;
        if (ok) printf("recovery: update done, %lu bytes\r\n", (unsigned long)written);
        return ok;
    }

    void Abort() {
        if (!busy) return;
        if (target == Target::App) esp_ota_abort(ota);
        busy = false;
    }

    const char* LastError() { return lastError; }

    bool AppValid() {
        const esp_partition_t* p = AppPartition();
        if (p == nullptr) return false;
        esp_ota_img_states_t state;
        if (esp_ota_get_state_partition(p, &state) == ESP_OK &&
            (state == ESP_OTA_IMG_INVALID || state == ESP_OTA_IMG_ABORTED)) return false; // rolled back
        esp_app_desc_t desc;
        return esp_ota_get_partition_description(p, &desc) == ESP_OK; // an app image is there
    }

    void BootAppLater(uint32_t delayMs) { bootAppOnRestart = true; restartAtMs = NowMs() + delayMs; }
    void RestartLater(uint32_t delayMs) { bootAppOnRestart = false; restartAtMs = NowMs() + delayMs; }

    void Loop(uint32_t nowMs) {
        if (restartAtMs == 0 || (int32_t)(nowMs - restartAtMs) < 0 || busy) return;
        if (bootAppOnRestart) {
            const esp_partition_t* p = AppPartition();
            if (p == nullptr || esp_ota_set_boot_partition(p) != ESP_OK) { printf("recovery: the app can not be booted\r\n"); restartAtMs = 0; return; }
        }
        printf("recovery: restart\r\n");
        esp_restart();
    }

    void Touch() { lastActivity = NowMs(); }
    uint32_t LastActivityMs() { return lastActivity; }
}
}
