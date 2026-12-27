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

// /sys/cfg.json item SPI: a SPI bus (ESP-IDF, Teensy 4), opened at boot; SD_SPI, W5500 and the SPI nodes of /hal/cfg.json
// ("sys": uid) use it by its uid

#pragma once

#include <System/Platform/Platform.h>

#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h> // DALHAL_SPI_BUS

#if defined(DALHAL_SPI_BUS)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

namespace DALHAL {

    namespace JsonSchema { namespace Sys_SPI { struct Extractors; } } // forward declaration

    class Sys_SPI : public Device {
        friend struct JsonSchema::Sys_SPI::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        explicit Sys_SPI(DeviceCreateContext& context);

        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        // read by the users of the bus (SD_SPI, W5500, SPI nodes of /hal/cfg.json)
        uint8_t busIndex = 0;
        int sck = -1, miso = -1, mosi = -1;
        bool open = false;
    };

}

#endif
