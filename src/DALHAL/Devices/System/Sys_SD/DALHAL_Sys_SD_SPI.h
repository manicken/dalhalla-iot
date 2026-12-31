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

// /sys/cfg.json item SD_SPI: the SD card on a SPI item of /sys/cfg.json (ESP-IDF), mounted at boot

#pragma once

#include "DALHAL_Sys_SD_Base.h"

#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h> // DALHAL_SPI_BUS

#if defined(DALHAL_SPI_BUS) && defined(DALHAL_SD_CARD) // a SPI bus and the SD card driver (not on the Pico yet)


#include <DALHAL/Core/Types/DALHAL_Registry.h>

namespace DALHAL {

    namespace JsonSchema { namespace Sys_SD_SPI { struct Extractors; } } // forward declaration

    class Sys_SD_SPI : public Sys_SD_Base {
        friend struct JsonSchema::Sys_SD_SPI::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        explicit Sys_SD_SPI(DeviceCreateContext& context);

        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
    };

}

#endif
