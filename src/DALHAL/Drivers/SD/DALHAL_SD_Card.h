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
  The SD card, found at boot (autodetect) and mounted at /sd: the "sd" filesystem of FS_Json (Files tab, /fs?fs=sd)
  and for logs/data. Its pins are locked in the GPIO manager (ReserveSystemPin) before cfg.json is loaded, so no
  cfg device can use them; without a card they stay free.

  Detect() tries, in this order:
  1. SDMMC (ESP32 only, slot 1 with the fixed IOMUX pins CLK 14, CMD 15, D0 2, D1 4, D2 12, D3 13), only when D0
     reads high against the internal pull-down, i.e. the board has the pull-ups an SD slot needs (nothing is driven
     on a board without a slot). CMD must be pulled up too (a DHT on GPIO2 is not a slot). 4-bit first, then 1-bit (a slot wired for 1-bit only fails the 4-bit transfer).
  2. SPI, only when DALHAL_SD_SPI_CS is set: on the dedicated SPI pins of the chip (full speed through the IOMUX)
     unless DALHAL_SD_SPI_SCK/MISO/MOSI say otherwise.

  Board settings (build flags), all optional:
    DALHAL_SD_DISABLE             no detection at all
    DALHAL_SD_SDMMC_PULLUP_PIN    a GPIO that powers the pull-ups of the SDMMC lines, set high before the probe
                                  (keeps the strapping pin GPIO12 free at reset), locked with the card
    DALHAL_SD_SDMMC_MAX_WIDTH     4 (default) or 1: only 1-bit, GPIO 4, 12, 13 are never touched
    DALHAL_SD_SPI_CS              enables the SPI probe with this chip select
    DALHAL_SD_SPI_SCK/_MISO/_MOSI default ESP32 VSPI 18/19/23, ESP32-C3/C6 FSPI 6/2/7
    DALHAL_SD_SPI_KHZ             default 20000
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_ESP32)

#include <cstdint>
#include <Support/FS_Json.h> // FsType

namespace Drivers {
    namespace SD_Card {

        /** at boot, before the config is loaded: finds and mounts a card, locks its pins; false when there is none */
        bool Detect();
        /** the mounted card, nullptr when there is none */
        FS_Json::FsType* Fs();
        uint64_t TotalBytes();
        uint64_t UsedBytes();
        /** "sdmmc 4-bit", "sdmmc 1-bit", "spi", or "" when no card is mounted */
        const char* BusName();

        // the backend part (DALHAL_SD_Card_Arduino.cpp / _ESPIDF.cpp), used by Detect()
        namespace Backend {
            bool MountSdmmc(uint8_t width);
            bool MountSpi(int sck, int miso, int mosi, int cs, uint32_t khz);
            FS_Json::FsType* Fs();
            uint64_t TotalBytes();
            uint64_t UsedBytes();
            void PrintInfo();
        }
    }
}

#endif
