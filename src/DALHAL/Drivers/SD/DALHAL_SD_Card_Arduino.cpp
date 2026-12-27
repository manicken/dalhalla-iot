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

// SD card on the Arduino core: SD_MMC (SDMMC) and SD (SPI), both a fs::FS (DALHAL_SD_Card.h)

#include "DALHAL_SD_Card.h"

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ARDUINO)

#include <Arduino.h>
#include <soc/soc_caps.h>
#if SOC_SDMMC_HOST_SUPPORTED
#include <SD_MMC.h>
#endif
#if defined(DALHAL_SD_SPI_CS)
#include <SPI.h>
#include <SD.h>
#endif

namespace Drivers {
    namespace SD_Card {
        namespace Backend {

            static fs::FS* mounted = nullptr;
#if defined(DALHAL_SD_SPI_CS)
            static SPIClass* spi = nullptr;
#endif

            bool MountSdmmc(uint8_t width) {
#if SOC_SDMMC_HOST_SUPPORTED
                // mountpoint, mode1bit, format_if_mount_failed (never: the card may hold data), frequency
                if (!SD_MMC.begin("/sd", width == 1, false, SDMMC_FREQ_DEFAULT)) { SD_MMC.end(); return false; }
                mounted = &SD_MMC;
                return true;
#else
                (void)width;
                return false;
#endif
            }

            bool MountSpi(uint8_t spiBus, int sck, int miso, int mosi, int cs, uint32_t khz) {
#if defined(DALHAL_SD_SPI_CS) // the SD library (lib_ignore in platformio.ini otherwise)
#if CONFIG_IDF_TARGET_ESP32
                spi = new SPIClass(spiBus == 1 ? HSPI : VSPI);
#else
                spi = new SPIClass(FSPI);
#endif
                spi->begin(sck, miso, mosi, cs);
                if (!SD.begin(cs, *spi, khz * 1000, "/sd", 5, false)) {
                    SD.end();
                    spi->end();
                    delete spi;
                    spi = nullptr;
                    return false;
                }
                mounted = &SD;
                return true;
#else
                (void)spiBus; (void)sck; (void)miso; (void)mosi; (void)cs; (void)khz;
                return false;
#endif
            }

            FS_Json::FsType* Fs() { return mounted; }

            uint64_t TotalBytes() {
#if SOC_SDMMC_HOST_SUPPORTED
                if (mounted == &SD_MMC) return SD_MMC.totalBytes();
#endif
#if defined(DALHAL_SD_SPI_CS)
                if (mounted == &SD) return SD.totalBytes();
#endif
                return 0;
            }

            uint64_t UsedBytes() {
#if SOC_SDMMC_HOST_SUPPORTED
                if (mounted == &SD_MMC) return SD_MMC.usedBytes();
#endif
#if defined(DALHAL_SD_SPI_CS)
                if (mounted == &SD) return SD.usedBytes();
#endif
                return 0;
            }

            void Unmount() {
#if SOC_SDMMC_HOST_SUPPORTED
                if (mounted == &SD_MMC) SD_MMC.end();
#endif
#if defined(DALHAL_SD_SPI_CS)
                if (mounted == &SD) {
                    SD.end();
                    if (spi) { spi->end(); delete spi; spi = nullptr; }
                }
#endif
                mounted = nullptr;
            }

            // the Arduino core gives no CID and no format: system/sd/format is ESP-IDF and Teensy only
            bool ReadCid(uint8_t&, uint32_t&) { return false; }
            bool CardAnswers() { return false; }
            bool Format() { return false; }

            void PrintInfo() {
                Serial.print(F("SD: size ")); Serial.print((uint32_t)(TotalBytes() / (1024 * 1024))); Serial.print(F(" MB, used "));
                Serial.print((uint32_t)(UsedBytes() / (1024 * 1024))); Serial.println(F(" MB"));
            }
        }
    }
}

#endif
