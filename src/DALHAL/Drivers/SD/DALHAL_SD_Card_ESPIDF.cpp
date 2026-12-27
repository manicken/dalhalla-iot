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

// SD card on ESP-IDF: FAT (fatfs) on the VFS at /sd over SDMMC or SDSPI, with the same File API as LittleFS
// (VfsFS of ports/esp-idf/LittleFS) (DALHAL_SD_Card.h)

#include "DALHAL_SD_Card.h"

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)

#include <cstdio>
#include <soc/soc_caps.h>
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#if SOC_SDMMC_HOST_SUPPORTED
#include "driver/sdmmc_host.h"
#endif
#include "driver/sdspi_host.h"
#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h>

namespace Drivers {
    namespace SD_Card {
        namespace Backend {

            static constexpr const char* MOUNT_POINT = "/sd";

            class SdVfs : public VfsFS {
            public:
                SdVfs() : VfsFS(MOUNT_POINT) {}
                void SetMounted(bool m) { mounted = m; }
                uint64_t totalBytes() override {
                    uint64_t total = 0, free = 0;
                    esp_vfs_fat_info(MOUNT_POINT, &total, &free);
                    return total;
                }
                uint64_t usedBytes() override {
                    uint64_t total = 0, free = 0;
                    esp_vfs_fat_info(MOUNT_POINT, &total, &free);
                    return total - free;
                }
            };

            static SdVfs sdFs;
            static sdmmc_card_t* card = nullptr;
            static int spiBusOpen = -1; // the SPI bus of a mounted SDSPI card (Close at Unmount)

            static esp_vfs_fat_sdmmc_mount_config_t MountConfig() {
                esp_vfs_fat_sdmmc_mount_config_t cfg = {};
                cfg.format_if_mount_failed = false; // never: the card may hold data
                cfg.max_files = 5;
                cfg.allocation_unit_size = 16 * 1024;
                return cfg;
            }

            bool MountSdmmc(uint8_t width) {
#if SOC_SDMMC_HOST_SUPPORTED
                sdmmc_host_t host = SDMMC_HOST_DEFAULT(); // slot 1, 20 MHz
                sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
                slot.width = width;
                slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP; // in addition to the external ones
                const esp_vfs_fat_sdmmc_mount_config_t cfg = MountConfig();
                if (esp_vfs_fat_sdmmc_mount(MOUNT_POINT, &host, &slot, &cfg, &card) != ESP_OK) { card = nullptr; return false; }
                sdFs.SetMounted(true);
                return true;
#else
                (void)width;
                return false;
#endif
            }

            bool MountSpi(uint8_t spiBus, int sck, int miso, int mosi, int cs, uint32_t khz) {
                // the bus may already be open (W5500 on the same pins): then it is shared, never freed here
                const int host = Drivers::SPI_Bus::Open(spiBus, sck, miso, mosi);
                if (host < 0) return false;

                sdmmc_host_t sdHost = SDSPI_HOST_DEFAULT();
                sdHost.slot = host;
                sdHost.max_freq_khz = (int)khz;
                sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
                dev.gpio_cs = (gpio_num_t)cs;
                dev.host_id = (spi_host_device_t)host;
                const esp_vfs_fat_sdmmc_mount_config_t cfg = MountConfig();
                if (esp_vfs_fat_sdspi_mount(MOUNT_POINT, &sdHost, &dev, &cfg, &card) != ESP_OK) {
                    card = nullptr;
                    Drivers::SPI_Bus::Close(spiBus); // this Open (a shared bus stays open)
                    return false;
                }
                spiBusOpen = spiBus;
                sdFs.SetMounted(true);
                return true;
            }

            FS_Json::FsType* Fs() { return sdFs.isMounted() ? &sdFs : nullptr; }
            uint64_t TotalBytes() { return sdFs.isMounted() ? sdFs.totalBytes() : 0; }
            uint64_t UsedBytes() { return sdFs.isMounted() ? sdFs.usedBytes() : 0; }

            void PrintInfo() {
                if (card) sdmmc_card_print_info(stdout, card); // name, type, speed, size
            }

            void Unmount() {
                if (card != nullptr) esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
                card = nullptr;
                sdFs.SetMounted(false);
                if (spiBusOpen >= 0) {
                    Drivers::SPI_Bus::Close((uint8_t)spiBusOpen);
                    spiBusOpen = -1;
                }
            }

            bool CardAnswers() { return false; } // the mount frees a card it cannot mount

            bool ReadCid(uint8_t& manufacturer, uint32_t& serial) {
                if (card == nullptr) return false; // only a mounted card (the mount frees a card it cannot mount)
                manufacturer = (uint8_t)card->cid.mfg_id;
                serial = (uint32_t)card->cid.serial;
                return true;
            }

            bool Format() {
                if (card == nullptr) return false;
                const esp_err_t err = esp_vfs_fat_sdcard_format(MOUNT_POINT, card); // FAT, mounted again afterwards
                if (err != ESP_OK) printf("SD: format failed: %s\r\n", esp_err_to_name(err));
                return err == ESP_OK;
            }
        }
    }
}

#endif
