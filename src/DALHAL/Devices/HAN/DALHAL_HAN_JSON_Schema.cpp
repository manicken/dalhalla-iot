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

#include "DALHAL_HAN_JSON_Schema.h"
#include "DALHAL_HAN.h"

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace HAN {

            constexpr SchemaHardwarePin rxpinField = {"rxpin", FieldPolicy::Required, (GPIO_manager::PinFunc::UART | GPIO_manager::PinFunc::IN)};
            constexpr SchemaUInt uartField = {"uart", FieldPolicy::Optional, (uint32_t)0, (uint32_t)(DALHAL_UART_PORT_COUNT - 1), (uint32_t)DALHAL_UART_DEFAULT_PORT}; // the UART port (min, max, default)
            constexpr SchemaUInt baudField = {"baud", FieldPolicy::Optional, (uint32_t)300, (uint32_t)921600, (uint32_t)115200}; // the Swedish HAN port: 115200
            // true: the open collector optocoupler straight to the pin (with a pull-up), false: through an inverting stage (a transistor / 74HC14)
            constexpr SchemaBool invertField = {"invert", FieldPolicy::Optional, true};
            constexpr SchemaUInt timeoutField = {"timeout", FieldPolicy::Optional, (uint32_t)2, (uint32_t)3600, (uint32_t)60}; // s without a valid telegram: the values are not ready

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &uartField,
                &rxpinField,
                &baudField,
                &invertField,
                &timeoutField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "HAN",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::HAN* out) {
                const JsonVariant& j = *(context.jsonObjItem);
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
                out->uartPort = (uint8_t)uartField.ExtractFrom(j);
                out->rxPin = (uint8_t)rxpinField.ExtractFrom(j);
                out->baud = baudField.ExtractFrom(j);
                out->invert = invertField.ExtractFrom(j);
                out->timeoutMs = timeoutField.ExtractFrom(j) * 1000u;
            }

        }

    }

}
