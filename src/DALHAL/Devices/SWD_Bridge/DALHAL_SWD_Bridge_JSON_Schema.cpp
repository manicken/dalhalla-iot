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

#include "DALHAL_SWD_Bridge.h"
#if defined(DALHAL_DEVICE_SWD_BRIDGE)

#include <cstring>

#include "DALHAL_SWD_Bridge_JSON_Schema.h"

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace SWD_Bridge {

            namespace PinFunc = GPIO_manager::PinFunc;

            constexpr SchemaHardwarePin swclkPinField = {"swclk", FieldPolicy::Required, PinFunc::OUT};
            constexpr SchemaHardwarePin swdioPinField = {"swdio", FieldPolicy::Required, (PinFunc::IN | PinFunc::OUT)};
            // RUN/reset of the target: pulsed low after a flash update (else the watchdog of the target restarts it)
            constexpr SchemaHardwarePin runPinField = {"runpin", FieldPolicy::Optional, PinFunc::OUT};
            // the kind of target, only "rp2040" so far
            constexpr SchemaString targetField = {"target", FieldPolicy::Optional, "rp2040"};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &swclkPinField,
                &swdioPinField,
                &runPinField,
                &targetField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "SWD_BRIDGE",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::SWD_Bridge* out) {
                const JsonVariant& j = *(context.jsonObjItem);
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
                out->swclkPin = (uint8_t)swclkPinField.ExtractFrom(j);
                out->swdioPin = (uint8_t)swdioPinField.ExtractFrom(j);
                out->runPin = (int)runPinField.ExtractFrom(j); // -1 when absent
                const char* target = targetField.ExtractFrom(j);
                if (target != nullptr && strcmp(target, "rp2040") != 0)
                    GlobalLogger.Warn(F("SWD_BRIDGE - unknown target (only rp2040 so far): "), target);
            }

        }

    }

}

#endif
