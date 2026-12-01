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
// an I2C node of /hal/cfg.json uses it with "sys": uid (DALHAL_SystemDevices.h)

#include "DALHAL_SystemDevices.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

namespace DALHAL {

    namespace JsonSchema {
        namespace Sys_I2C {
            // the hardware I2C port (ESP32 0 or 1, C3/C6 0), the same rules as the I2C node of /hal/cfg.json
            constexpr SchemaUInt busField = {"bus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0};
            constexpr SchemaHardwarePin sdaField = {"sda", FieldPolicy::Required, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)};
            constexpr SchemaHardwarePin sclField = {"scl", FieldPolicy::Required, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)};
            constexpr SchemaUInt freqField = {"freq", FieldPolicy::Optional, (uint32_t)(10 * 1000), (uint32_t)(1000 * 1000), (uint32_t)(100 * 1000)};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &busField, &sdaField, &sclField, &freqField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"I2C", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
    }

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_I2C::RegistryDefine = { Create, &JsonSchema::Sys_I2C::Root };

    Device* Sys_I2C::Create(DeviceCreateContext& context) { return new Sys_I2C(context); }

    Sys_I2C::Sys_I2C(DeviceCreateContext& context) : Device(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
        const int port = (int)JsonSchema::Sys_I2C::busField.ExtractFrom(j);
        sda = JsonSchema::Sys_I2C::sdaField.ExtractFrom(j);
        scl = JsonSchema::Sys_I2C::sclField.ExtractFrom(j);
        bus = Drivers::I2C_Bus::Open(port, (uint8_t)sda, (uint8_t)scl, JsonSchema::Sys_I2C::freqField.ExtractFrom(j));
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
