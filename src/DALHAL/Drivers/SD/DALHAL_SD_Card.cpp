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

// the backend independent part of the SD card: the probe order and the pin locking (DALHAL_SD_Card.h)

#include "DALHAL_SD_Card.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <Arduino.h> // delay, Serial
#include <sdkconfig.h> // CONFIG_IDF_TARGET_*
#include <driver/gpio.h>
#include <soc/soc_caps.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#if !defined(DALHAL_SD_SDMMC_MAX_WIDTH)
#define DALHAL_SD_SDMMC_MAX_WIDTH 4
#endif
#if !defined(DALHAL_SD_SPI_KHZ)
#define DALHAL_SD_SPI_KHZ 20000
#endif
#if CONFIG_IDF_TARGET_ESP32
#define DALHAL_SD_SPI_DEFAULT_SCK  18 // VSPI
#define DALHAL_SD_SPI_DEFAULT_MISO 19
#define DALHAL_SD_SPI_DEFAULT_MOSI 23
#else
#define DALHAL_SD_SPI_DEFAULT_SCK  6  // FSPI of the ESP32-C3/C6
#define DALHAL_SD_SPI_DEFAULT_MISO 2
#define DALHAL_SD_SPI_DEFAULT_MOSI 7
#endif
#if !defined(DALHAL_SD_SPI_SCK)
#define DALHAL_SD_SPI_SCK DALHAL_SD_SPI_DEFAULT_SCK
#endif
#if !defined(DALHAL_SD_SPI_MISO)
#define DALHAL_SD_SPI_MISO DALHAL_SD_SPI_DEFAULT_MISO
#endif
#if !defined(DALHAL_SD_SPI_MOSI)
#define DALHAL_SD_SPI_MOSI DALHAL_SD_SPI_DEFAULT_MOSI
#endif

namespace Drivers {
    namespace SD_Card {

        static const char OWNER[] = "SD card";
        static const char* busName = "";

        static void LockPins(const int* pins, int count) {
            for (int i = 0; i < count; i++) {
                if (pins[i] >= 0) DALHAL::GPIO_manager::ReserveSystemPin((uint8_t)pins[i], OWNER);
            }
        }

#if SOC_SDMMC_HOST_SUPPORTED && CONFIG_IDF_TARGET_ESP32
        static constexpr int SDMMC_D0 = 2;
        static constexpr int SDMMC_CMD = 15;

        /** true when the pin has an external pull-up, nothing is driven: discharged with the internal pull-down,
            then read floating, a pull-up of any size has charged it again by then (the internal pull-down alone,
            ~45 k, can win against a weak external pull-up) */
        static bool HasPullUp(int pin) {
            gpio_reset_pin((gpio_num_t)pin);
            gpio_set_direction((gpio_num_t)pin, GPIO_MODE_INPUT);
            gpio_set_pull_mode((gpio_num_t)pin, GPIO_PULLDOWN_ONLY);
            delay(2);
            gpio_set_pull_mode((gpio_num_t)pin, GPIO_FLOATING);
            delay(2);
            return gpio_get_level((gpio_num_t)pin) == 1;
        }

        /** true when an SD slot is wired: an SD bus has pull-ups on CMD and the data lines. Both D0 and CMD are
            checked, a single pulled up pin is often something else (e.g. a DHT sensor on GPIO2), and the mount
            attempt would drive CLK/CMD (GPIO14/15) */
        static bool SdmmcSlotPresent() {
#if defined(DALHAL_SD_SDMMC_PULLUP_PIN)
            gpio_reset_pin((gpio_num_t)DALHAL_SD_SDMMC_PULLUP_PIN);
            gpio_set_direction((gpio_num_t)DALHAL_SD_SDMMC_PULLUP_PIN, GPIO_MODE_OUTPUT);
            gpio_set_level((gpio_num_t)DALHAL_SD_SDMMC_PULLUP_PIN, 1);
            delay(10);
#endif
            return HasPullUp(SDMMC_D0) && HasPullUp(SDMMC_CMD);
        }

        static void SdmmcSlotRelease() {
#if defined(DALHAL_SD_SDMMC_PULLUP_PIN)
            gpio_set_direction((gpio_num_t)DALHAL_SD_SDMMC_PULLUP_PIN, GPIO_MODE_INPUT); // tri-state as the other free pins
#endif
        }

        static bool DetectSdmmc() {
            if (!SdmmcSlotPresent()) {
                Serial.println(F("SD: no SDMMC slot (no pull-ups on D0 and CMD)"));
                SdmmcSlotRelease();
                return false;
            }
            uint8_t width = 0;
            if (DALHAL_SD_SDMMC_MAX_WIDTH >= 4 && Backend::MountSdmmc(4)) width = 4;
            else if (Backend::MountSdmmc(1)) width = 1;
            if (width == 0) {
                Serial.println(F("SD: slot found (D0 and CMD pulled up) but no card could be mounted"));
                SdmmcSlotRelease();
                return false;
            }
#if defined(DALHAL_SD_SDMMC_PULLUP_PIN)
            const int pullup = DALHAL_SD_SDMMC_PULLUP_PIN;
#else
            const int pullup = -1;
#endif
            const int pins1[] = { 14, 15, SDMMC_D0, pullup }; // CLK, CMD, D0
            const int pins4[] = { 4, 12, 13 };                // D1, D2, D3
            LockPins(pins1, 4);
            if (width == 4) LockPins(pins4, 3);
            busName = (width == 4) ? "sdmmc 4-bit" : "sdmmc 1-bit";
            return true;
        }
#endif

#if defined(DALHAL_SD_SPI_CS)
        static bool DetectSpi() {
            if (!Backend::MountSpi(DALHAL_SD_SPI_SCK, DALHAL_SD_SPI_MISO, DALHAL_SD_SPI_MOSI, DALHAL_SD_SPI_CS, DALHAL_SD_SPI_KHZ)) return false;
            const int pins[] = { DALHAL_SD_SPI_SCK, DALHAL_SD_SPI_MISO, DALHAL_SD_SPI_MOSI, DALHAL_SD_SPI_CS };
            LockPins(pins, 4);
            busName = "spi";
            return true;
        }
#endif

        bool Detect() {
#if defined(DALHAL_SD_DISABLE)
            return false;
#else
            bool found = false;
#if SOC_SDMMC_HOST_SUPPORTED && CONFIG_IDF_TARGET_ESP32
            found = DetectSdmmc();
#endif
#if defined(DALHAL_SD_SPI_CS)
            if (!found) found = DetectSpi();
#endif
            if (found) {
                Serial.print(F("SD: card mounted at /sd (")); Serial.print(busName); Serial.println(')');
                Backend::PrintInfo();
            }
            return found;
#endif
        }

        FS_Json::FsType* Fs() { return busName[0] ? Backend::Fs() : nullptr; }
        uint64_t TotalBytes() { return busName[0] ? Backend::TotalBytes() : 0; }
        uint64_t UsedBytes() { return busName[0] ? Backend::UsedBytes() : 0; }
        const char* BusName() { return busName; }
    }
}

#endif
