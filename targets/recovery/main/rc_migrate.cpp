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

#include "rc_migrate.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sdkconfig.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_flash.h"
#include "esp_flash_partitions.h"
#include "esp_app_format.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"

#if !CONFIG_SPI_FLASH_DANGEROUS_WRITE_ALLOWED
#error "the migration writes the partition table: CONFIG_SPI_FLASH_DANGEROUS_WRITE_ALLOWED=y (sdkconfig.<env>)"
#endif

// main/CMakeLists.txt: gen_esp32part output of this build's partition CSV (RC_PTABLE)
#include "rc_ptable.h"
static const uint8_t* const ptStart = RC_PTABLE;
static const uint8_t* const ptEnd = RC_PTABLE + sizeof(RC_PTABLE);

namespace Recovery {
namespace Migrate {

    static const uint32_t PT_ADDR = CONFIG_PARTITION_TABLE_OFFSET;
    static const uint32_t SECTOR = 0x1000;
    static const uint32_t ENTRY = sizeof(esp_partition_info_t);

    struct Layout {
        uint32_t entriesLen = 0;  // bytes of the partition entries (without the MD5 entry and the padding)
        uint32_t end = 0;         // highest partition end = the flash size the table needs
        esp_partition_pos_t factory = {}, otadata = {};
        bool hasFactory = false, hasOtadata = false;
    };

    static bool Parse(Layout& l) {
        const uint32_t len = (uint32_t)(ptEnd - ptStart);
        if (len == 0 || len > ESP_PARTITION_TABLE_MAX_LEN) return false;
        for (uint32_t off = 0; off + ENTRY <= len; off += ENTRY) {
            esp_partition_info_t e;
            memcpy(&e, ptStart + off, ENTRY);
            if (e.magic != ESP_PARTITION_MAGIC) break;
            l.entriesLen = off + ENTRY;
            if (e.pos.offset + e.pos.size > l.end) l.end = e.pos.offset + e.pos.size;
            if (e.type == PART_TYPE_APP && e.subtype == PART_SUBTYPE_FACTORY) { l.factory = e.pos; l.hasFactory = true; }
            if (e.type == PART_TYPE_DATA && e.subtype == PART_SUBTYPE_DATA_OTA) { l.otadata = e.pos; l.hasOtadata = true; }
        }
        return l.entriesLen > 0 && l.hasFactory && l.hasOtadata;
    }

    /** the entries on flash are the embedded ones and no more (MD5 entry and padding are not compared) */
    static bool TableIsNew(const Layout& l) {
        static uint8_t buf[ESP_PARTITION_TABLE_MAX_LEN];
        const uint32_t n = (l.entriesLen + ENTRY <= sizeof(buf)) ? l.entriesLen + ENTRY : l.entriesLen;
        if (esp_flash_read(nullptr, buf, PT_ADDR, n) != ESP_OK) return false;
        if (memcmp(buf, ptStart, l.entriesLen) != 0) return false;
        if (n > l.entriesLen) {
            uint16_t magic;
            memcpy(&magic, buf + l.entriesLen, sizeof(magic));
            if (magic == ESP_PARTITION_MAGIC) return false; // one more partition on flash
        }
        return true;
    }

    /** copies the running image (its real length) to the factory address and verifies it there */
    static bool CopySelf(const esp_partition_t* run, const esp_partition_pos_t& dst) {
        esp_partition_pos_t src = { run->address, run->size };
        esp_image_metadata_t md = {};
        if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &src, &md) != ESP_OK) { printf("recovery: migrate, own image not readable\r\n"); return false; }
        if (md.image_len > dst.size) { printf("recovery: migrate, image %lu bytes, factory only %lu\r\n", (unsigned long)md.image_len, (unsigned long)dst.size); return false; }
        const uint32_t eraseLen = (md.image_len + SECTOR - 1) & ~(SECTOR - 1);
        printf("recovery: migrate, copying %lu bytes 0x%lx -> 0x%lx\r\n", (unsigned long)md.image_len, (unsigned long)src.offset, (unsigned long)dst.offset);
        if (esp_flash_erase_region(nullptr, dst.offset, eraseLen) != ESP_OK) { printf("recovery: migrate, erase failed\r\n"); return false; }
        static uint8_t buf[SECTOR];
        for (uint32_t off = 0; off < md.image_len; off += SECTOR) {
            const uint32_t n = (md.image_len - off < SECTOR) ? md.image_len - off : SECTOR;
            if (esp_flash_read(nullptr, buf, src.offset + off, n) != ESP_OK ||
                esp_flash_write(nullptr, buf, dst.offset + off, n) != ESP_OK) { printf("recovery: migrate, copy failed\r\n"); return false; }
        }
        esp_image_metadata_t check = {};
        if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &dst, &check) != ESP_OK) { printf("recovery: migrate, copy does not verify\r\n"); return false; }
        return true;
    }

    /** the app partition of the old table at the address (old app0 = the factory address of the new one) */
    static const esp_partition_t* OldAppAt(uint32_t address) {
        const esp_partition_t* found = nullptr;
        esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, nullptr);
        while (it != nullptr) {
            const esp_partition_t* p = esp_partition_get(it);
            if (p->address == address) { found = p; break; }
            it = esp_partition_next(it); // returns nullptr (and frees) at the end
        }
        if (it != nullptr) esp_partition_iterator_release(it);
        return found;
    }

    /** the flash size in the bootloader's image header, 0 when unreadable. The bootloader refuses a partition
     *  table with a partition past this size (and loops in SW_RESET): an old Arduino bootloader built for 4 MB on
     *  an 8 MB chip (WROVER .30, 2026-12-02). OTA never updates the bootloader, so this is the size that counts. */
    static uint32_t BootloaderFlashSize() {
        esp_image_header_t h;
        if (esp_flash_read(nullptr, &h, CONFIG_BOOTLOADER_OFFSET_IN_FLASH, sizeof(h)) != ESP_OK) return 0;
        if (h.magic != ESP_IMAGE_HEADER_MAGIC || h.spi_size >= ESP_IMAGE_FLASH_SIZE_MAX) return 0;
        return (1024u * 1024u) << h.spi_size;
    }

    static bool WriteTable() {
        static uint8_t ram[ESP_PARTITION_TABLE_MAX_LEN]; // the source in RAM, RC_PTABLE is in flash (rodata)
        const uint32_t len = (uint32_t)(ptEnd - ptStart);
        memcpy(ram, ptStart, len);
        if (esp_flash_erase_region(nullptr, PT_ADDR, SECTOR) != ESP_OK) return false;
        return esp_flash_write(nullptr, ram, PT_ADDR, len) == ESP_OK;
    }

    void Run() {
        Layout l;
        if (!Parse(l)) { printf("recovery: migrate, embedded partition table invalid\r\n"); return; }
        if (TableIsNew(l)) {
            const esp_partition_t* run = esp_ota_get_running_partition();
            if (run == nullptr || run->address == l.factory.offset) return; // normal: the recovery in factory
            // recovery.bin was uploaded as a firmware into the app slot: this is a recovery update. Copy it to
            // factory and boot factory (no otadata). The app slot keeps a recovery image, Update::AppValid
            // says no to it, so the recovery waits for a DALHAL upload. Power loss: the app slot copy runs again.
            printf("recovery: running from the app slot, updating the recovery in factory\r\n");
            if (!CopySelf(run, l.factory)) return;
            if (esp_flash_erase_region(nullptr, l.otadata.offset, l.otadata.size) != ESP_OK) { printf("recovery: otadata erase failed\r\n"); return; }
            printf("recovery: recovery updated, restarting into factory\r\n");
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }

        printf("recovery: the partition table is not the recovery layout, migrating\r\n");
        uint32_t flashSize = 0;
        if (esp_flash_get_physical_size(nullptr, &flashSize) != ESP_OK || flashSize < l.end) {
            printf("recovery: migrate, flash %lu bytes, the table needs %lu, nothing changed\r\n", (unsigned long)flashSize, (unsigned long)l.end);
            return;
        }
        const uint32_t blSize = BootloaderFlashSize();
        if (blSize < l.end) {
            printf("recovery: migrate, the bootloader is built for %lu bytes of flash, the table needs %lu, nothing changed"
                   " (use the recovery of the smaller layout, or flash the bootloader over serial)\r\n",
                   (unsigned long)blSize, (unsigned long)l.end);
            // started by an OTA of the old table (pending verify): back to the DALHAL that uploaded us
            printf("recovery: migrate, rolling back to the previous app\r\n");
            esp_ota_mark_app_invalid_rollback_and_reboot(); // returns only when there is nothing to roll back to
            return;
        }
        const esp_partition_t* run = esp_ota_get_running_partition();
        if (run == nullptr) return;
        // started from an OTA slot of the old table (pending verify with rollback): no rollback to DALHAL in between
        esp_ota_mark_app_valid_cancel_rollback();

        if (run->address != l.factory.offset) {
            if (run->address < l.factory.offset + l.factory.size && l.factory.offset < run->address + run->size) {
                printf("recovery: migrate, running inside the factory area, nothing changed\r\n");
                return;
            }
            const esp_partition_t* target = OldAppAt(l.factory.offset);
            if (target == nullptr) { printf("recovery: migrate, the old table has no app at 0x%lx, nothing changed\r\n", (unsigned long)l.factory.offset); return; }
            if (!CopySelf(run, l.factory)) return;
            if (esp_ota_set_boot_partition(target) != ESP_OK) { printf("recovery: migrate, otadata not set\r\n"); return; }
            printf("recovery: migrate, copied, restarting from 0x%lx\r\n", (unsigned long)l.factory.offset);
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }

        // at the factory address: without otadata the old table starts its first app (here) and the new one factory (here)
        if (esp_flash_erase_region(nullptr, l.otadata.offset, l.otadata.size) != ESP_OK) { printf("recovery: migrate, otadata erase failed\r\n"); return; }
        for (int attempt = 1; attempt <= 5; attempt++) {
            if (WriteTable() && TableIsNew(l)) {
                printf("recovery: migrate, new partition table written, restarting\r\n");
                vTaskDelay(pdMS_TO_TICKS(100));
                esp_restart();
            }
            printf("recovery: migrate, table write attempt %d failed\r\n", attempt);
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        // stay running (do not restart without a valid table): serial flashing is needed
        printf("recovery: migrate, the partition table could not be written, DO NOT RESTART, flash over serial\r\n");
        while (true) vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
}
