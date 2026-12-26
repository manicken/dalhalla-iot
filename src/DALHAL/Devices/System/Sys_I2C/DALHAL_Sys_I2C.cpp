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

#include "DALHAL_Sys_I2C.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_Sys_I2C_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_I2C::RegistryDefine = { Create, &JsonSchema::Sys_I2C::Root };

    Device* Sys_I2C::Create(DeviceCreateContext& context) { return new Sys_I2C(context); }

    Sys_I2C::Sys_I2C(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::Sys_I2C::Extractors::Apply(context, this);

        bus = Drivers::I2C_Bus::Open(port, (uint8_t)sda, (uint8_t)scl, freq);
        if (bus == nullptr) { GlobalLogger.Error(F("sys cfg I2C - the bus could not be opened, see the log")); return; }
        static const char OWNER[] = "I2C bus";
        GPIO_manager::ReserveSystemPin((uint8_t)sda, OWNER);
        GPIO_manager::ReserveSystemPin((uint8_t)scl, OWNER);
    }

    void Sys_I2C::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("bus"), (uint32_t)(bus ? bus->Port() : 0));
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sda"), (int32_t)sda);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("scl"), (int32_t)scl);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("freq"), bus ? bus->Freq() : (uint32_t)0);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), bus ? F("open") : F("error"));
    }

}

#endif
