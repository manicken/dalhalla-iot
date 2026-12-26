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

// /sys/cfg.json item BootDisplay: an SSD1306 on I2C that shows the boot (the API: DALHAL_BootDisplay.h), temporary:
// its own pins are reserved DYNAMIC while /sys/cfg.json is validated and are free for /hal/cfg.json

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h>

namespace DALHAL {

    namespace JsonSchema { namespace Sys_BootDisplay { struct Extractors; } } // forward declaration

    class Sys_BootDisplay : public Device {
        friend struct JsonSchema::Sys_BootDisplay::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        explicit Sys_BootDisplay(DeviceCreateContext& context);

        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        enum class OnBootEnd : uint8_t { Keep, Clear, Off };

        // set by the extractors (the two bus modes too), used by the boot display code (DALHAL_Sys_BootDisplay.cpp)
        OnBootEnd onBootEnd = OnBootEnd::Keep;
        Drivers::I2C_Bus* bus = nullptr;  // the bus it draws on (own or the system's)
        bool ownsBus = false;             // own pins: opened here, closed when the boot ends, the pins become inputs
        uint8_t busPort = 0;              // own pins: the I2C port and its clock
        uint32_t busFreq = 400000;
        int sda = -1, scl = -1;
        uint8_t addr = 0x3C;
        uint8_t height = 64;
        void* panel = nullptr;            // Adafruit_SSD1306*, nullptr = not started / released
        bool released = false;
    };

}

#endif
