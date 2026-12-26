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

// /sys/cfg.json item Heartbeat: the heartbeat LED (Drivers/HeartbeatLed) on another pin, level or timing, or off.
// Without the item the board's pin (HEARTBEATLED_PIN) is used and gives way to a device of /hal/cfg.json that
// uses it; with the item the pin is locked as a system pin ("enabled": false: no heartbeat, the pin is free).

#pragma once

#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // DALHAL_SYSTEM_CONFIG

#if defined(DALHAL_SYSTEM_CONFIG)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

namespace DALHAL {

    namespace JsonSchema { namespace Sys_Heartbeat { struct Extractors; } } // forward declaration

    class Sys_Heartbeat : public Device {
        friend struct JsonSchema::Sys_Heartbeat::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        explicit Sys_Heartbeat(DeviceCreateContext& context);

        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

    private:
        bool enabled = true;
        int pin = -1;            // -1 in the cfg: the board's pin
        bool activeHigh = true;
        uint32_t onMs = 0;
        uint32_t offMs = 0;
        bool locked = false;     // the pin is reserved as a system pin
    };

}

#endif
