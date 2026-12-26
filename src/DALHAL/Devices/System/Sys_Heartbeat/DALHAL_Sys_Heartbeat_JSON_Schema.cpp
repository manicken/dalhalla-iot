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

#include "DALHAL_Sys_Heartbeat_JSON_Schema.h"
#include "DALHAL_Sys_Heartbeat.h"

#if defined(DALHAL_SYSTEM_CONFIG)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Drivers/HearbeatLed.h> // the board defaults

namespace DALHAL {

    namespace JsonSchema {

        namespace Sys_Heartbeat {

            // {"type":"Heartbeat", "uid":"hb", "pin":2, "activeHigh":true, "onMs":100, "offMs":4000}  or  {"type":"Heartbeat", "uid":"hb", "enabled":false}
            constexpr SchemaBool enabledField = {"enabled", FieldPolicy::Optional, true}; // false: no heartbeat, the pin is free
            constexpr SchemaHardwarePin pinField = {"pin", FieldPolicy::Optional, GPIO_manager::PinFunc::OUT}; // missing: the board's pin
            constexpr SchemaBool activeHighField = {"activeHigh", FieldPolicy::Optional, (HEARTBEATLED_ACTIVESTATE == HIGH)}; // the LED is on at high
            constexpr SchemaUInt onMsField = {"onMs", FieldPolicy::Optional, (uint32_t)10, (uint32_t)0, (uint32_t)HEARTBEATLED_DEFAULT_ON_INTERVAL};   // min 10, max 0 = max of uint32
            constexpr SchemaUInt offMsField = {"offMs", FieldPolicy::Optional, (uint32_t)10, (uint32_t)0, (uint32_t)HEARTBEATLED_DEFAULT_OFF_INTERVAL};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &enabledField, &pinField, &activeHighField, &onMsField, &offMsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {"Heartbeat", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_Heartbeat* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                out->enabled = enabledField.ExtractFrom(j);
                out->pin = pinField.ExtractFrom(j);
                out->activeHigh = activeHighField.ExtractFrom(j);
                out->onMs = onMsField.ExtractFrom(j);
                out->offMs = offMsField.ExtractFrom(j);
            }

        }

    }

}

#endif
