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
  The SD card, mounted at /sd at boot: the "sd" filesystem of FS_Json (Files tab, /fs?fs=sd) and for logs/data.
  Its pins are locked in the GPIO manager (ReserveSystemPin) before /hal/cfg.json is loaded, so no cfg device can
  use them; without a card they stay free.

  The configuration comes from the SD item of /sys/cfg.json (docs/SYSTEM_CONFIG.md), else from the build flags
  below (DefaultConfig()). Modes:
  - Auto: the boot autodetect, tried in this order:
    1. SDMMC (ESP32 only, slot 1 with the fixed IOMUX pins CLK 14, CMD 15, D0 2, D1 4, D2 12, D3 13), only when D0
       and CMD read high against the internal pull-down, i.e. the board has the pull-ups an SD slot needs (nothing
       is driven on a board without a slot, a DHT on GPIO2 alone is not a slot), and only when /sys/cfg.json has
       not given those pins to something else. 4-bit first, then 1-bit (a slot wired for 1-bit only fails the
       4-bit transfer).
    2. SPI, only when a CS pin is set (DALHAL_SD_SPI_CS).
  - Sdmmc: the slot is known, no pull-up probe.
  - Spi: on an SPI bus (Drivers::SPI_Bus on ESP-IDF and Teensy, shared with e.g. the W5500), own CS.
  Teensy 4 (DALHAL_SD_Card_Teensy.cpp, the SD library of Teensyduino): Sdmmc = the built-in slot of the 4.1 (SDIO
  4-bit, Auto tries it first), Spi as above on SPI/SPI1/SPI2; the default SPI pins are those of SPI (13/12/11).

  Board settings (build flags), all optional:
    DALHAL_SD_DISABLE             no detection at all
    DALHAL_SD_SDMMC_PULLUP_PIN    a GPIO that powers the pull-ups of the SDMMC lines, set high before the probe
                                  (keeps the strapping pin GPIO12 free at reset), locked with the card
    DALHAL_SD_SDMMC_MAX_WIDTH     4 (default) or 1: only 1-bit, GPIO 4, 12, 13 are never touched
    DALHAL_SD_SPI_CS              enables the SPI probe with this chip select
    DALHAL_SD_SPI_SCK/_MISO/_MOSI default ESP32 VSPI 18/19/23, ESP32-C3/C6 FSPI 6/2/7, Teensy SPI 13/12/11
    DALHAL_SD_SPI_KHZ             default 20000
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_ESP32) || defined(DALHAL_PLATFORM_TEENSY4)
#define DALHAL_SD_CARD
#endif

#if defined(DALHAL_SD_CARD)

#include <cstdint>
#include <Support/FS_Json.h> // FsType

namespace Drivers {
    namespace SD_Card {

        struct Config {
            enum class Mode : uint8_t { Off, Auto, Sdmmc, Spi };
            Mode mode = Mode::Auto;
            // SDMMC
            uint8_t maxWidth = 4;   // 4: 4-bit first, then 1-bit; 1: only 1-bit (GPIO 4, 12, 13 untouched)
            int pullupPin = -1;     // a GPIO that powers the pull-ups, set high first
            // SPI
            uint8_t spiBus = 0;     // Drivers::SPI_Bus index
            int sck = -1, miso = -1, mosi = -1, cs = -1;
            uint32_t khz = 20000;
        };

        /** the configuration from the build flags (used when /sys/cfg.json has no SD item) */
        Config DefaultConfig();
        /** at boot, before /hal/cfg.json is loaded: mounts a card as configured, locks its pins;
            false when there is none (only one card, a second call while mounted returns true) */
        bool Begin(const Config& cfg);
        /** Begin(DefaultConfig()) */
        bool Detect();
        /** the mounted card, nullptr when there is none */
        FS_Json::FsType* Fs();
        uint64_t TotalBytes();
        uint64_t UsedBytes();
        /** "sdmmc 4-bit", "sdmmc 1-bit", "sdio 4-bit" (Teensy 4.1), "spi", or "" when no card is mounted */
        const char* BusName();

        // ---- while running (commands system/sd/..., the System Info tab) ----
        /** mounts again with the configuration of the boot (DefaultConfig when Begin was never called); true when
            mounted (also when it already was) */
        bool Mount();
        /** unmounts the card (it can be taken out); its pins stay locked for a later Mount */
        void Unmount();
        /** the id of the card: "<manufacturer>-<serial number>" of its CID register in hex, e.g. "03-5A1B2C3D";
            false when no card answers or the backend cannot read it (Arduino ESP32). Format needs it: a caller
            asks for it first and shows it, so a format reaches only the card that was seen */
        bool CardId(char (&out)[16]);
        /** formats the card (FAT32, exFAT above 32 GB on Teensy; everything on it is lost) when id is its CardId,
            mounted afterwards; nullptr: done, else the reason. Teensy also formats a card without a usable
            filesystem (it answered at the last mount), ESP-IDF only a mounted one */
        const char* Format(const char* id);

        // the backend part (DALHAL_SD_Card_Arduino.cpp / _ESPIDF.cpp), used by Detect()
        namespace Backend {
            bool MountSdmmc(uint8_t width);
            /** ESP-IDF, Teensy: the bus is opened with Drivers::SPI_Bus (shared); Arduino ESP32: only with
                DALHAL_SD_SPI_CS (SD library) */
            bool MountSpi(uint8_t spiBus, int sck, int miso, int mosi, int cs, uint32_t khz);
            FS_Json::FsType* Fs();
            uint64_t TotalBytes();
            uint64_t UsedBytes();
            void PrintInfo();
            void Unmount();
            /** a card answered at the last mount attempt, also when it has no usable filesystem (Teensy; the
                other backends: false) */
            bool CardAnswers();
            /** the CID of the card that answered last (mounted, or without a filesystem on Teensy) */
            bool ReadCid(uint8_t& manufacturer, uint32_t& serial);
            /** formats the card that answered last; true: formatted, and Fs() is the new filesystem when the backend
                mounted it itself (Teensy: SD.format restarts the volume; a second card init right after it fails
                on old SD v1 cards) */
            bool Format();
        }
    }
}

#endif
