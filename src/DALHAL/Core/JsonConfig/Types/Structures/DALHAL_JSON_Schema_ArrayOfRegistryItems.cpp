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

#include "DALHAL_JSON_Schema_ArrayOfRegistryItems.h"

#include <stdlib.h>
#include <cstring>
#include <string>
#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Config_Strings.h> // DALHAL_KEYNAME_TYPE
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h> // SetReserveOwner: which item reserves a pin

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_ValidatorResult.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayBase.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Schema_TypesRegistry.h>

#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Schema_ToJsonString.h>

namespace DALHAL {

    namespace JsonSchema {

        __attribute__((used, externally_visible))
        constexpr FieldTypeRegistryDefine SchemaArrayOfRegistryItems::RegistryDefine = {
              &ValidateSchema,
              &ValidateJson,
              &SchemaToJson,
              &GetJavaScriptValidator
        };
        //volatile const void* keep_SchemaArrayOfRegistryItems = &DALHAL::JsonSchema::SchemaArrayOfRegistryItems::RegistryDefine;
        
        void SchemaArrayOfRegistryItems::ValidateSchema(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, bool& anyError) {

        }

        ValidatorResult SchemaArrayOfRegistryItems::ValidateArrayOfRegistryItems(const Registry::DeviceRegistry& reg, const JsonArray& items, const char* sourceObjTypeName, bool& anyError) {
            uint32_t itemCount = items.size();

            for (uint32_t i = 0; i < itemCount; ++i) {
                JsonVariant jsonItem = items[i]; // by value, operator[] returns a temporary proxy
                if (jsonItem.is<const char*>()) { continue; } // comment item
                if (!jsonItem.is<JsonObject>()) {
                    GlobalLogger.Error(F("Field is not an object:"), sourceObjTypeName);
                    anyError = true;
                    return ValidatorResult::FieldTypeMismatch;
                }
                // TODO make this optional so that we can validate disabled items as well
                if (DALHAL::Device::DisabledInJson(jsonItem)) { continue; } // disabled

                // first we need to validate the type field
                bool anyErrorTemp = false;
                JsonSchema::ValidateJson(JsonSchema::CommonBase::typeField, sourceObjTypeName, jsonItem, anyErrorTemp);
                //SchemaString::ValidateJson(JsonSchema::CommonBase::typeField, sourceObjTypeName, jsonItem, anyErrorTemp);
                if (anyErrorTemp == true) {
                    anyError = true;
                    continue; // skip the current json device
                }
                
                const char* type_cStr = GetValue(JsonSchema::CommonBase::typeField, jsonItem).toConstChar(); // this only return the "value" if the type is const char otherwise it returns a empty string ""
                
                const Registry::Item& regItem = Registry::GetItem(reg, type_cStr);
                if (regItem.typeName == nullptr) {
                    GlobalLogger.Error(F("could not find type:"),type_cStr);
                    anyError = true;
                    continue; // skip the current json device
                }

                if (regItem.def == nullptr) {
                    GlobalLogger.Error(F("FATAL regitem.def == nullptr"));
                    anyError = true;
                    continue; // skip the current json device
                }
                
                if (regItem.def->jsonSchema == nullptr) {
                    GlobalLogger.Error(F("FATAL regItem.def->jsonSchema == nullptr"));

                    anyError = true;
                    continue; // skip the current json device
                }
                {
                    // the pins this item reserves belong to it (hal/meta/gpio "used"): its uid path, e.g. "i2c:oled"
                    const std::string parentOwner = GPIO_manager::GetReserveOwner();
                    std::string owner = parentOwner.empty() ? std::string() : parentOwner + ":";
                    const char* uid = jsonItem["uid"].is<const char*>() ? jsonItem["uid"].as<const char*>() : regItem.typeName;
                    for (const char* c = uid; c && *c; ++c) {
                        const char ch = *c;
                        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') owner += ch;
                    }
                    GPIO_manager::SetReserveOwner(owner);
                    JsonObjectSchema::ValidateJson(regItem.def->jsonSchema, regItem.typeName, jsonItem, anyError);
                    GPIO_manager::SetReserveOwner(parentOwner);
                }
            }

            // the instance limits of the registry (Registry::Item maxCount/countGroup), enabled items only
            for (size_t r = 0; r < reg.count; ++r) {
                const Registry::Item& limited = reg.items[r];
                if (limited.typeName == nullptr || limited.maxCount == 0) continue;
                // a group is checked once, at its first type
                bool seenGroup = false;
                for (size_t q = 0; q < r && limited.countGroup != nullptr; ++q) {
                    if (reg.items[q].countGroup != nullptr && strcmp(reg.items[q].countGroup, limited.countGroup) == 0) { seenGroup = true; break; }
                }
                if (seenGroup) continue;
                uint32_t count = 0;
                for (uint32_t i = 0; i < itemCount; ++i) {
                    JsonVariant jsonItem = items[i];
                    if (!jsonItem.is<JsonObject>() || DALHAL::Device::DisabledInJson(jsonItem)) continue;
                    const char* t = jsonItem[DALHAL_KEYNAME_TYPE].as<const char*>();
                    if (t == nullptr) continue;
                    const Registry::Item& it = Registry::GetItem(reg, t);
                    if (it.typeName == nullptr) continue;
                    const bool same = (limited.countGroup != nullptr)
                        ? (it.countGroup != nullptr && strcmp(it.countGroup, limited.countGroup) == 0)
                        : (it.typeName == limited.typeName);
                    if (same) count++;
                }
                if (count > limited.maxCount) {
                    // "2 SD items (SD_SDMMC/SD_SPI), this firmware supports at most 1 @ sys"
                    std::string msg = std::to_string(count) + " " + (limited.countGroup ? limited.countGroup : limited.typeName) + " items";
                    if (limited.countGroup != nullptr) {
                        msg += " (";
                        bool first = true;
                        for (size_t q = 0; q < reg.count; ++q) {
                            if (reg.items[q].countGroup == nullptr || strcmp(reg.items[q].countGroup, limited.countGroup) != 0) continue;
                            if (!first) msg += "/";
                            first = false;
                            msg += reg.items[q].typeName;
                        }
                        msg += ")";
                    }
                    msg += ", this firmware supports at most " + std::to_string(limited.maxCount) + " @ " + sourceObjTypeName;
                    GlobalLogger.Error(F("too many items: "), msg.c_str());
                    anyError = true;
                }
            }

            return ValidatorResult::Success;
        }

        ValidatorResult SchemaArrayOfRegistryItems::ValidateJson(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, const JsonVariant& jsonObj, bool& anyError) {
            ValidatorResult vRes = SchemaTypeBase::ValidateFieldPresenceAndPolicy(fieldSchema, sourceObjTypeName, jsonObj, anyError);
            if (vRes != ValidatorResult::Success) {
                return vRes; 
            }
            vRes = SchemaArrayBase::ValidateJson(fieldSchema, sourceObjTypeName, jsonObj, anyError);
            if (vRes != ValidatorResult::Success) {
                return vRes; 
            }

            return ValidateArrayOfRegistryItems(
                *(static_cast<const SchemaArrayOfRegistryItems&>(fieldSchema).subtypes), 
                jsonObj[fieldSchema.name].as<JsonArray>(), 
                sourceObjTypeName, anyError);
        }

        void SchemaArrayOfRegistryItems::SchemaToJson(const SchemaTypeBase& fieldSchema, StringBuilderStreamer& sbs, SchemaEmitMode mode) {
            SchemaArrayBase::SchemaToJson(fieldSchema, sbs, mode);

            auto fs = static_cast<const SchemaArrayOfRegistryItems&>(fieldSchema);
            if (ToJsonString::registerContains(fs.regPath) == false) {
                ToJsonString::addToRegistries(fs.regPath, *fs.subtypes);
            }
            sbs.write_json_value_separator(); sbs.write_jsonString(F("regPath"), fs.regPath);

            
            if (fieldSchema.type == FieldType::ArrayOfRegistryItems) { 
                sbs.write_json_object_end(); // add the object finalizer if this is the actual object
            }
        }

        const char* SchemaArrayOfRegistryItems::GetJavaScriptValidator() {
            return R"rawliteral(

            )rawliteral";
        }

        const JsonArray SchemaArrayOfRegistryItems::GetValidatedJsonArray(const JsonVariant& jsonObj) const {
            return jsonObj[this->name].as<JsonArray>();
        }

    }

}