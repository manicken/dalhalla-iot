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

#include "DALHAL_ThingSpeak_JSON_Schema.h"

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_Object.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringSizeConstrained.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Time.h>

#include "DALHAL_ThingSpeak.h"

namespace DALHAL {

    namespace JsonSchema {

        namespace ThingSpeak {

            constexpr SchemaUInt firstUpdateAfterSecondsField = {"firstUpdateAfterSeconds", FieldPolicy::Optional, (uint32_t)0, (uint32_t)0, (uint32_t)0};
            constexpr SchemaString serverOverrideField = {"serverOverride", FieldPolicy::Optional};
            constexpr SchemaStringSizeConstrained keyField = {"key", FieldPolicy::Required, Gui::Secret | Gui::NoExport, "0123456789ABCDEF", (uint32_t)16, (uint32_t)16}; // exact 16 characters (min = max); the API key: masked in the editor, not in exports

            constexpr SchemaStringUID_Path itemsF1 = {"1", FieldPolicy::Optional};
            constexpr SchemaStringUID_Path itemsF2 = {"2", FieldPolicy::Optional};
            constexpr SchemaStringUID_Path itemsF3 = {"3", FieldPolicy::Optional};
            constexpr SchemaStringUID_Path itemsF4 = {"4", FieldPolicy::Optional};
            constexpr SchemaStringUID_Path itemsF5 = {"5", FieldPolicy::Optional};
            constexpr SchemaStringUID_Path itemsF6 = {"6", FieldPolicy::Optional};
            constexpr SchemaStringUID_Path itemsF7 = {"7", FieldPolicy::Optional};
            constexpr SchemaStringUID_Path itemsF8 = {"8", FieldPolicy::Optional};

            constexpr const SchemaTypeBase* itemsFields[] = {&itemsF1, &itemsF2, &itemsF3, &itemsF4, &itemsF5, &itemsF6, &itemsF7, &itemsF8, nullptr};

            constexpr JsonObjectSchema itemsFieldScheme = {
                "ThingSpeakField",
                itemsFields,
                nullptr, // no modes
                nullptr,  // no constraints
                EmptyPolicy::Error,
                UnknownFieldPolicy::Error,
            };

            constexpr SchemaObject itemsField = {"items", FieldPolicy::Required, &itemsFieldScheme};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &CommonTime::refreshTimeGroupFieldsRequired,
                &firstUpdateAfterSecondsField,
                &serverOverrideField,
                &keyField,
                &itemsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "ThingSpeak",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };


            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::ThingSpeak* out) {
                const JsonVariant& jsonObj = *(context.jsonObjItem);

                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(*(context.jsonObjItem)));

                HALValue refreshTimeMsTemp = JsonSchema::CommonTime::refreshTimeGroupFieldsRequired.ExtractFrom(*(context.jsonObjItem));
                if (refreshTimeMsTemp.isSet()) {
                    out->refreshTimeMs = refreshTimeMsTemp.toUInt();
                    out->useOwnTaskLoop = true;
                } else {
                    out->refreshTimeMs = 0;
                    out->useOwnTaskLoop = false;
                }
                const char* serverOverride = JsonSchema::ThingSpeak::serverOverrideField.ExtractFrom(*(context.jsonObjItem));

                if (serverOverride != nullptr && serverOverride[0] != '\0') {
                    
                    out->ts_root_url.SetCopy(serverOverride);
                    GlobalLogger.Info(F("TS using serverOverride: "), out->ts_root_url.c_str());
                } else {
                    out->ts_root_url = F("http://api.thingspeak.com/update?api_key="); // stays in flash (ESP8266), FlexibleString::appendTo reads it
                }

                const char* keyStr = JsonSchema::ThingSpeak::keyField.ExtractFrom(*(context.jsonObjItem));
                strncpy(out->api_key, keyStr, sizeof(out->api_key) - 1);
                out->api_key[sizeof(out->api_key) - 1] = '\0'; // ensure null-termination


                const JsonObject& items = JsonSchema::ThingSpeak::itemsField.GetValidatedJsonObject(jsonObj);
                out->fieldCount = items.size();
                out->fields = new ThingSpeakField[out->fieldCount];
                int index = 0;
                for (const JsonPair& kv : items) {
                    //int fieldIndex = atoi(kv.key().c_str());
                    uint8_t fieldIndex = kv.key().c_str()[0] - '0';
                    const char* uidPathAndFuncName_cStr = kv.value().as<const char*>();
                    out->fields[index++].Set(fieldIndex, uidPathAndFuncName_cStr);
                }

                out->urlApi.reserve(out->ts_root_url.length() + strlen(out->api_key) + out->fieldCount*(strlen("&fieldx=")+32));

                if (out->useOwnTaskLoop) {
                    uint32_t firstUpdateAfterSeconds = JsonSchema::ThingSpeak::firstUpdateAfterSecondsField.ExtractFrom(*(context.jsonObjItem));
                    if (firstUpdateAfterSeconds == 0) {
                        out->lastUpdateMs = millis() - out->refreshTimeMs; // force a first update directly
                    } else {
                        out->lastUpdateMs = millis() - firstUpdateAfterSeconds*1000; // force a first update after timeout
                    }
                }
            }

        }

    }

}