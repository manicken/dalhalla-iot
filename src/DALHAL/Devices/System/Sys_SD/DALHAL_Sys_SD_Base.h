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

// the SD card part shared by the /sys/cfg.json items SD_SDMMC and SD_SPI (one card, mounted at /sd): the config
// the extractors fill, the mount and the state

#pragma once

#include <System/Platform/Platform.h>

#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h> // DALHAL_SD_CARD

#if defined(DALHAL_SD_CARD)

#include <DALHAL/Core/Types/DALHAL_Device.h>

namespace DALHAL {

    class Sys_SD_Base : public Device {
    public:
        explicit Sys_SD_Base(const char* type) : Device(type) {}
        void PrintTo(StringBuilderStreamer& sbs) override;

    protected:
        /** mounts the card as configured; nothing when the cfg had an error (it is logged) */
        void Mount();

        Drivers::SD_Card::Config config;
        bool configOk = false; // set by the extractors when the cfg is usable
        bool mounted = false;
    };

}

#endif
