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

#include "DALHAL_Sys_Heartbeat.h"

#if defined(DALHAL_SYSTEM_CONFIG)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Drivers/HearbeatLed.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_Sys_Heartbeat_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_Heartbeat::RegistryDefine = { Create, &JsonSchema::Sys_Heartbeat::Root };

    Device* Sys_Heartbeat::Create(DeviceCreateContext& context) { return new Sys_Heartbeat(context); }

    Sys_Heartbeat::Sys_Heartbeat(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::Sys_Heartbeat::Extractors::Apply(context, this);

        if (!enabled) {
            HeartbeatLed::Configure(-1, activeHigh, onMs, offMs, false); // off, the board's pin is free
            return;
        }
        if (pin < 0) pin = HEARTBEATLED_PIN;
        static const char OWNER[] = "Heartbeat";
        locked = GPIO_manager::ReserveSystemPin((uint8_t)pin, OWNER);
        if (!locked && GPIO_manager::IsPinReserved((uint8_t)pin)) {
            GlobalLogger.Error(F("sys cfg Heartbeat - the pin is used by another system item, no heartbeat"));
            HeartbeatLed::Configure(-1, activeHigh, onMs, offMs, false);
            return;
        }
        // not locked and not reserved: the pin is not in the pin list of this board, it is used as it is
        HeartbeatLed::Configure(pin, activeHigh, onMs, offMs, locked);
    }

    void Sys_Heartbeat::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("pin"), (int32_t)HeartbeatLed::Pin());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("activeHigh"), activeHigh);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("onMs"), (uint32_t)HeartbeatLed::HEARTBEATLED_ON_INTERVAL);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("offMs"), (uint32_t)HeartbeatLed::HEARTBEATLED_OFF_INTERVAL);
        sbs.write_json_value_separator();
        sbs.write_jsonString(F("state"), HeartbeatLed::Pin() < 0 ? F("off") : (HeartbeatLed::Driving() ? F("blinking") : F("waiting for the pin")));
    }

}

#endif
