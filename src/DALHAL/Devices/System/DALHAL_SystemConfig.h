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
  The system configuration /sys/cfg.json (docs/SYSTEM_CONFIG.md): read once at boot, after LittleFS and before
  the network and /hal/cfg.json. A JSON array of items as /hal/cfg.json, validated against SystemRegistry
  (_Registry/DALHAL_SystemRegistry.cpp, one folder per item type), e.g.
    [ { "type": "SPI", "uid": "spi0", "sck": 18, "miso": 19, "mosi": 23 },
      { "type": "W5500", "uid": "eth", "bus": "spi0", "cs": 5, "irq": 4 },
      { "type": "SD_SPI", "uid": "sd", "spi": "spi0", "cs": 13 } ]
  A missing or broken file never stops the boot: it is logged and the board defaults are used (SD autodetect,
  W5500 from the build flags). Failsafe mode does not read it.
*/

#pragma once

#include <System/Platform/Platform.h>

// the platforms with a system config (the item types each one has: _Registry/DALHAL_SystemRegistry.cpp)
#if defined(DALHAL_PLATFORM_ESP32) || defined(DALHAL_PLATFORM_TEENSY4) || defined(DALHAL_BACKEND_PICOSDK)
#define DALHAL_SYSTEM_CONFIG

#endif

#if defined(DALHAL_SYSTEM_CONFIG)

namespace DALHAL {
    class StringBuilderStreamer;
    class Device;
    /** the SPI item with this uid (created before its users), nullptr when there is none (ESP-IDF, Teensy) */
    Device* FindSystemSpiBus(const char* uid);
#if defined(DALHAL_PLATFORM_ESP32)
    class Sys_I2C;

    /** the I2C item with this uid, nullptr when there is none (used by I2C nodes of /hal/cfg.json, "sys") */
    Sys_I2C* FindSystemI2CBus(const char* uid);
#endif

    namespace SystemConfig {
        /** at boot, before Network::Begin and /hal/cfg.json */
        void Load();
        /** the created items as a JSON array (PrintTo of each) */
        void PrintTo(StringBuilderStreamer& sbs);
    }
}

#endif
