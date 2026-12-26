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

// /sys/cfg.json item I2C: an I2C bus opened at boot (Drivers::I2C_Bus), owned by the system for the whole run;
// an I2C node of /hal/cfg.json and the boot display use it with "sys": uid

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h>

namespace DALHAL {

    namespace JsonSchema { namespace Sys_I2C { struct Extractors; } } // forward declaration

    class Sys_I2C : public Device {
        friend struct JsonSchema::Sys_I2C::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        explicit Sys_I2C(DeviceCreateContext& context);

        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        // the bus lives as long as the firmware runs (never deleted), /hal/cfg.json nodes borrow it ("sys")
        Drivers::I2C_Bus* bus = nullptr;
        int sda = -1, scl = -1;

    private:
        uint8_t port = 0;
        uint32_t freq = 100000;
    };

}

#endif
