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

#include "DALHAL_DHT_JSON_Schema.h"

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringAnyOfArrayConstrained.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Pins.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Time.h>

#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_DHT.h"

// DHT models
#define DALHAL_TYPE_DHT_MODEL_DHT11       "DHT11"
#define DALHAL_TYPE_DHT_MODEL_DHT22       "DHT22"
#define DALHAL_TYPE_DHT_MODEL_AM2302      "AM2302"
#define DALHAL_TYPE_DHT_MODEL_RHT03       "RHT03"

namespace DALHAL {

    namespace JsonSchema {

        namespace DHT {

            struct ModelItem {
                const char* name;
                Drivers::DHT_Sensor::Model model;
            };

            constexpr ModelItem notFoundItem = {nullptr, Drivers::DHT_Sensor::Model::DHT11}; // not used: the model is validated

            constexpr ModelItem modelsTable[] = {
                {DALHAL_TYPE_DHT_MODEL_DHT11, Drivers::DHT_Sensor::Model::DHT11},
                {DALHAL_TYPE_DHT_MODEL_DHT22, Drivers::DHT_Sensor::Model::DHT22},
                {DALHAL_TYPE_DHT_MODEL_AM2302, Drivers::DHT_Sensor::Model::DHT22}, // the same protocol
                {DALHAL_TYPE_DHT_MODEL_RHT03, Drivers::DHT_Sensor::Model::DHT22},
            };
            constexpr size_t modelsTable_size = sizeof(modelsTable)/sizeof(modelsTable[0]);

            const ModelItem& GetModel(const char* name) {
                for (int i=0; i<(int)modelsTable_size; ++i) {
                    if (strcasecmp(modelsTable[i].name, name) == 0) {
                        return modelsTable[i];
                    }
                }
                return notFoundItem;
            }

            bool CheckModelType(void* ctx, const char* type) { // here ctx is not used as we can access the table directly
                const ModelItem& def = GetModel(type);
                if (def.name != nullptr) {
                    return true;
                }
                return false;
            }

            void GetModelStrings(void* ctx, StringBuilderStreamer& sbs) { // here ctx is not used as we can access the table directly
  
                sbs.write_json_array_begin();
                for (int i=0; i<(int)modelsTable_size; ++i) {
                    if (i>0) {
                        sbs.write_json_value_separator();
                    }
                    sbs.write_jsonQuoted(modelsTable[i].name);
                }
                sbs.write_json_array_end();
            }

            constexpr SchemaStringAnyOfByFuncConstrained modelField = {"model", FieldPolicy::Required, DALHAL_TYPE_DHT_MODEL_DHT11, CheckModelType, GetModelStrings, nullptr};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &modelField,
                &CommonTime::refreshTimeGroupFieldsRequired,
                &CommonPins::PulseInputOutputPinField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "DHT",
                fields,
                nullptr, // no modes
                nullptr,  // no constraints
                EmptyPolicy::Error,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::DHT* out) {
                const JsonVariant& jsonObj = *(context.jsonObjItem);
                
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(jsonObj));
                out->pin = JsonSchema::CommonPins::PulseInputOutputPinField.ExtractFrom(jsonObj);
                out->refreshTimeMs = JsonSchema::CommonTime::refreshTimeGroupFieldsRequired.ExtractFrom(jsonObj).toUInt();
                
                const char* modelStr = JsonSchema::DHT::modelField.ExtractFrom(jsonObj);
                const ModelItem& def = GetModel(modelStr);
                out->sensor = Drivers::DHT_Sensor::Open(out->pin, def.model);
            }
            
        }

    }

}