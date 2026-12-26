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

#include "DALHAL_ButtonInput_JSON_Schema.h"

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringAnyOfArrayConstrained.h> // also ByArrayConstraints
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Pins.h>

#include "DALHAL_ButtonInput.h"

namespace DALHAL {

    namespace JsonSchema {

        namespace ButtonInput {

            constexpr SchemaHardwarePin pinField = { DALHAL_COMMON_CFG_NAME_PIN, FieldPolicy::Required, (GPIO_manager::PinFunc::IN) };
            constexpr SchemaUInt debounceMsField = { "debounceMs", FieldPolicy::Optional, (uint32_t)1, (uint32_t)0, (uint32_t)30};

            //constexpr ByArrayConstraints activeLevelConstraints = {CommonPins::activeLevelStrings, ByArrayConstraints::Policy::IgnoreCase};
            //constexpr SchemaStringAnyOfArrayConstrained activeLevelField = { "activeLevel", FieldPolicy::Optional, "high", &activeLevelConstraints};
            constexpr SchemaUInt activeLevelField = {"activeLevel", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0}; 
            
            constexpr SchemaString on_pressField = { "on_press", FieldPolicy::Optional};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &pinField,
                &debounceMsField,
                &activeLevelField,
                &on_pressField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "ButtonInput",
                fields,
                nullptr, // no modes
                nullptr,  // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::ButtonInput* out) {
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(*(context.jsonObjItem)));
                out->pin = JsonSchema::ButtonInput::pinField.ExtractFrom(*(context.jsonObjItem));
                out->debounceMs = JsonSchema::ButtonInput::debounceMsField.ExtractFrom(*(context.jsonObjItem));
                out->activeLevel = JsonSchema::ButtonInput::activeLevelField.ExtractFrom(*(context.jsonObjItem));

                // Optional external action target
                // todo can also use react events
                // but this allow direct actions
                const char* on_press_cStr = JsonSchema::ButtonInput::on_pressField.ExtractFrom(*(context.jsonObjItem));
                if (on_press_cStr != nullptr && on_press_cStr[0] != '\0') { // a missing optional string field gives ""
                    out->toggleTarget = new CachedDeviceAccess();
                    if (out->toggleTarget->Set(on_press_cStr) == false) {
                        delete out->toggleTarget;
                        out->toggleTarget = nullptr;
                    }
                }
            }

        }

    }

}