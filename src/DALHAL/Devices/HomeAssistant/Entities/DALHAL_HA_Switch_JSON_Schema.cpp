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

#include "DALHAL_HA_Switch_JSON_Schema.h"

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_Object.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

#include <DALHAL/Devices/HomeAssistant/DALHAL_HA_CreateFunctionContext.h>

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceDiscovery.h>
#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_PubSubClient_JsonWriter.h>

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_JsonSchema_Common.h>

#include "DALHAL_HA_Switch.h"

namespace DALHAL {

    namespace JsonSchema {

        namespace HA_Switch {

            constexpr SchemaBool momentaryField = {"momentary", FieldPolicy::Optional, false};
            /** the last state (retained at the broker) is written to the target after an MQTT connect; not for momentary */
            constexpr SchemaBool restoreField = {"restore", FieldPolicy::Optional, true};
            constexpr SchemaObject discoveryField = {"discovery", FieldPolicy::Optional, nullptr}; // nullptr here makes it completely ignore whats inside for now
            constexpr SchemaStringUID_Path targetField = {"target", FieldPolicy::Required};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &HomeAssistant::common_fields,
                &targetField,
                &momentaryField,
                &restoreField,
                &discoveryField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "HA_Switch",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(DALHAL::HA_CreateFunctionContext& context, DALHAL::HA_Switch* out) {

                const char* uid_cStr = JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(*(context.jsonObjItem));
                out->uid = encodeUID(uid_cStr);

                const char* target_cStr = JsonSchema::HA_Switch::targetField.ExtractFrom(*(context.jsonObjItem));
                
                ZeroCopyString zcSrcDeviceUidStr = target_cStr; // target_cStr cannot be nullptr as that is a required field
                out->momentary = JsonSchema::HA_Switch::momentaryField.ExtractFrom(*context.jsonObjItem);
                if (out->momentary) {
                    out->cde = new CachedDeviceExec();
                    if (out->cde->Set(zcSrcDeviceUidStr) == false) {
                        delete out->cde;
                        out->cde = nullptr;
                    }
                } else {
                    out->restoreEnabled = JsonSchema::HA_Switch::restoreField.ExtractFrom(*context.jsonObjItem);
                    out->cda = new CachedDeviceAccess();
                    if (out->cda->Set(zcSrcDeviceUidStr) == false) {
                        delete out->cda;
                        out->cda = nullptr;
                    }
                }

                const char* deviceName_cStr = JsonSchema::HomeAssistant::nameField.ExtractFrom(*context.jsonObjItem);
                const char* hass_uid_cStr = JsonSchema::HomeAssistant::hass_uidField.ExtractFrom(*context.jsonObjItem);
                out->hass_uid = hass_uid_cStr;
                const char* hass_prev_uid_cStr = JsonSchema::HomeAssistant::hass_prev_uidField.ExtractFrom(*context.jsonObjItem);
                const JsonObject& jsonObj_discovery = JsonSchema::HA_Switch::discoveryField.GetValidatedJsonObject(*context.jsonObjItem);
                HA_DD_Context ha_dd_ctx = {hass_uid_cStr, hass_prev_uid_cStr, context.deviceType, deviceName_cStr, context.groupID_cStr, context.groupName_cStr, jsonObj_discovery};  
                DALHAL::HA_DeviceDiscovery::SendDiscovery(context.mqttClient, ha_dd_ctx, DALHAL::HA_Switch::SendDeviceDiscovery);
                DALHAL::HA_DeviceDiscovery::SendFeedbackDiscovery(context.mqttClient, ha_dd_ctx);
                out->hasFeedbackEntity = true;

            }

        }

    }

}