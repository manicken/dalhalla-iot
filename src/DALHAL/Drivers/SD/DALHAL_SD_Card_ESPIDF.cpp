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
#if defined(DALHAL_SD_SPI_CS)
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#endif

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

            bool MountSpi(int sck, int miso, int mosi, int cs, uint32_t khz) {
#if defined(DALHAL_SD_SPI_CS)
#if CONFIG_IDF_TARGET_ESP32
                const spi_host_device_t spiHost = SPI3_HOST; // VSPI, its IOMUX pins are 18/19/23/5
#else
                const spi_host_device_t spiHost = SPI2_HOST; // FSPI, the only general purpose SPI of the C3/C6
#endif
                spi_bus_config_t bus = {};
                bus.mosi_io_num = mosi;
                bus.miso_io_num = miso;
                bus.sclk_io_num = sck;
                bus.quadwp_io_num = -1;
                bus.quadhd_io_num = -1;
                bus.max_transfer_sz = 4000;
                if (spi_bus_initialize(spiHost, &bus, SDSPI_DEFAULT_DMA) != ESP_OK) return false;

                sdmmc_host_t host = SDSPI_HOST_DEFAULT();
                host.slot = spiHost;
                host.max_freq_khz = (int)khz;
                sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
                dev.gpio_cs = (gpio_num_t)cs;
                dev.host_id = spiHost;
                const esp_vfs_fat_sdmmc_mount_config_t cfg = MountConfig();
                if (esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &dev, &cfg, &card) != ESP_OK) {
                    card = nullptr;
                    spi_bus_free(spiHost);
                    return false;
                }
                sdFs.SetMounted(true);
                return true;
#else
                (void)sck; (void)miso; (void)mosi; (void)cs; (void)khz;
                return false;
#endif
            }

            FS_Json::FsType* Fs() { return sdFs.isMounted() ? &sdFs : nullptr; }
            uint64_t TotalBytes() { return sdFs.isMounted() ? sdFs.totalBytes() : 0; }
            uint64_t UsedBytes() { return sdFs.isMounted() ? sdFs.usedBytes() : 0; }

            void PrintInfo() {
                if (card) sdmmc_card_print_info(stdout, card); // name, type, speed, size
            }
        }
    }
}

#endif
