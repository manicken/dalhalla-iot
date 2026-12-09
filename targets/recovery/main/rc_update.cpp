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
#include <cstring>
#include "esp_app_desc.h"
#include "esp_flash.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_app_format.h"
#include "esp_image_format.h"

namespace Recovery {
namespace Update {

    // The app is written with esp_partition_write, erased 64 KB ahead (one block erase instead of 16 sector
    // erases, esp_ota_write with OTA_WITH_SEQUENTIAL_WRITES erases 4 KB sectors). espota waits for an answer
    // after every 1 KB, so every erase is in the transfer time; erasing the whole image first would take longer
    // than espota.py waits (10 s) for big images. End() verifies the image (esp_image_verify) before it is booted.
    static constexpr uint32_t ERASE_AHEAD = 64 * 1024;

    static std::atomic<bool> busy{false};
    static Target target = Target::App;
    static const esp_partition_t* part = nullptr;
    static uint32_t erasedTo = 0;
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
        erasedTo = 0;
        if (t == Target::App) {
            part = AppPartition();
            if (part == nullptr) { busy = false; return Fail("no app partition (ota_0)"); }
            if (size == 0 || size > part->size) { busy = false; return Fail("image size (empty or larger than the app partition)"); }
        } else {
            part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spiffs");
            if (part == nullptr) { busy = false; return Fail("no filesystem partition (spiffs)"); }
            if (size == 0 || size > part->size) { busy = false; return Fail("filesystem image size"); }
            if (esp_partition_erase_range(part, 0, (size + 4095) & ~4095u) != ESP_OK) { busy = false; return Fail("erase"); }
        }
        printf("recovery: update %s, %lu bytes\r\n", t == Target::App ? "app" : "filesystem", (unsigned long)size);
        return true;
    }

    /** an app image built for more flash than the chip has (e.g. an 8 MB env on a 4 MB ESP32-C6FH4) would not
     *  boot: refused at its first block. The size is the high nibble of byte 3 of the image header. */
    static bool ImageFitsChip(const uint8_t* data, size_t len) {
        if (len < sizeof(esp_image_header_t) || data[0] != ESP_IMAGE_HEADER_MAGIC) return true; // End() checks the image
        const uint32_t spiSize = data[3] >> 4;
        if (spiSize >= ESP_IMAGE_FLASH_SIZE_MAX) return true;
        const uint32_t imageFlash = (1024u * 1024u) << spiSize;
        uint32_t chipFlash = 0;
        if (esp_flash_get_physical_size(nullptr, &chipFlash) != ESP_OK || chipFlash < 1024u * 1024u) return true; // unknown
        if (imageFlash <= chipFlash) return true;
        printf("recovery: the image is built for %lu MB flash, this chip has %lu MB (wrong env?)\r\n",
               (unsigned long)(imageFlash >> 20), (unsigned long)(chipFlash >> 20));
        return false;
    }

    bool Write(const uint8_t* data, size_t len) {
        if (!busy) return Fail("not started");
        Touch();
        if (target == Target::App && written == 0 && !ImageFitsChip(data, len)) {
            Abort();
            return Fail("the image is built for more flash than this chip has (wrong env, check the chip marking)");
        }
        if (written + len > part->size) { Abort(); return Fail("image larger than the partition"); }
        // the filesystem target is erased in Begin, the app 64 KB ahead (block erase, the partition is 64 KB aligned)
        while (target == Target::App && written + len > erasedTo) {
            const uint32_t n = (part->size - erasedTo < ERASE_AHEAD) ? part->size - erasedTo : ERASE_AHEAD;
            if (esp_partition_erase_range(part, erasedTo, n) != ESP_OK) { Abort(); return Fail("erase"); }
            erasedTo += n;
        }
        esp_err_t err = esp_partition_write(part, written, data, len);
        if (err != ESP_OK) { Abort(); return Fail("write"); }
        written += (uint32_t)len;
        return true;
    }

    bool End() {
        if (!busy) return Fail("not started");
        bool ok = true;
        if (target == Target::App) {
            // the image check of esp_ota_end (header, checksum, SHA-256), only then it may be booted
            const esp_partition_pos_t pos = { part->address, part->size };
            esp_image_metadata_t md = {};
            if (esp_image_verify(ESP_IMAGE_VERIFY, &pos, &md) != ESP_OK || md.image_len > written) ok = Fail("the image is not valid");
            else if (esp_ota_set_boot_partition(part) != ESP_OK) ok = Fail("set boot partition");
        }
        busy = false;
        if (ok) printf("recovery: update done, %lu bytes\r\n", (unsigned long)written);
        return ok;
    }

    void Abort() {
        if (!busy) return;
        busy = false; // a half written app is never booted: End() verifies it, AppValid() reads its description
    }

    const char* LastError() { return lastError; }

    bool AppValid() {
        const esp_partition_t* p = AppPartition();
        if (p == nullptr) return false;
        esp_ota_img_states_t state;
        if (esp_ota_get_state_partition(p, &state) == ESP_OK &&
            (state == ESP_OTA_IMG_INVALID || state == ESP_OTA_IMG_ABORTED)) return false; // rolled back
        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(p, &desc) != ESP_OK) return false; // no app image there
        // a recovery image in the app slot (recovery.bin uploaded as a firmware) is no app: booting it would loop
        const esp_app_desc_t* self = esp_app_get_description();
        return strncmp(desc.project_name, self->project_name, sizeof(desc.project_name)) != 0;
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
