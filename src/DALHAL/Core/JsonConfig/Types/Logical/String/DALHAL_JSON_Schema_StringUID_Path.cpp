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

#include "DALHAL_JSON_Schema_StringUID_Path.h"

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_ValidatorResult.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

namespace DALHAL {

    namespace JsonSchema {
        
        __attribute__((used, externally_visible))
        constexpr FieldTypeRegistryDefine SchemaStringUID_Path::RegistryDefine = {
              &ValidateSchema,
              &ValidateJson,
              &SchemaString::GetValue,
              &SchemaToJson,
              &GetJavaScriptValidator
        };
        //volatile const void* keep_SchemaStringUID_Path = &DALHAL::JsonSchema::SchemaStringUID_Path::RegistryDefine;

        const char* SchemaStringUID_Path::TypeName(const Registry::DefineBase* define) {
            if (define == nullptr || define->jsonSchema == nullptr) return nullptr;
            return define->jsonSchema->typeName;
        }

        bool SchemaStringUID_Path::Accepts(const Registry::DefineBase* define) const {
            if (refTypes == nullptr) return true;
            for (const Registry::DefineBase* const* t = refTypes; *t != nullptr; t++) if (*t == define) return true;
            return false;
        }

        void SchemaStringUID_Path::ValidateSchema(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, bool& anyError) {
            SchemaString::ValidateSchema(fieldSchema, sourceObjTypeName, anyError);
            const SchemaStringUID_Path& self = static_cast<const SchemaStringUID_Path&>(fieldSchema);
            if (self.refTypes == nullptr) return; // any item
            if (self.refTypes[0] == nullptr) {
                // an empty filter can never be meant: the field must not exist when its target type is not in the build
                GlobalLogger.Error(F("schema error - SchemaStringUID_Path - refTypes is an empty list (put the field under the #if of its target type): "), sourceObjTypeName);
                anyError = true;
                return;
            }
            for (const Registry::DefineBase* const* t = self.refTypes; *t != nullptr; t++) {
                if (TypeName(*t) == nullptr) {
                    GlobalLogger.Error(F("schema error - SchemaStringUID_Path - a refTypes entry has no JSON schema (no type name): "), sourceObjTypeName);
                    anyError = true;
                }
            }
        }

        ValidatorResult SchemaStringUID_Path::ValidateJson(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, const JsonVariant& jsonObj, bool& anyError) {
            ValidatorResult res = SchemaString::ValidateJson(fieldSchema, sourceObjTypeName, jsonObj, anyError);

            if (res != ValidatorResult::Success) {
                return res; //  this mean either this field dont exist or that it's not a valid string 
                // so it can't continue 
            }

            const char* cStr = jsonObj[fieldSchema.name].as<const char*>(); // this is now safe
            ZeroCopyString zcStr = cStr; // wrap in ZeroCopyString for neat functions
            zcStr.Trim();
            
            // TODO do proper check of UID_Path
            // but now pass on all paths
            return ValidatorResult::Success;
        }

        void SchemaStringUID_Path::SchemaToJson(const SchemaTypeBase& fieldSchema, StringBuilderStreamer& sbs, SchemaEmitMode mode) {
            SchemaString::SchemaToJson(fieldSchema, sbs, mode);
            const SchemaStringUID_Path& self = static_cast<const SchemaStringUID_Path&>(fieldSchema);
            if (self.refTypes != nullptr) {
                sbs.write_json_value_separator();
                sbs.write_jsonMemberStart(F("refTypes"));
                sbs.write_json_array_begin();
                bool first = true;
                for (const Registry::DefineBase* const* t = self.refTypes; *t != nullptr; t++) {
                    const char* n = TypeName(*t);
                    if (n == nullptr) continue;
                    if (!first) sbs.write_json_value_separator();
                    first = false;
                    sbs.write_jsonQuoted(n);
                }
                sbs.write_json_array_end();
            }
            if (self.refFile != nullptr) {
                sbs.write_json_value_separator();
                sbs.write_jsonString(F("refFile"), self.refFile);
            }
            
            if (fieldSchema.type == FieldType::StringUID_Path) {
                sbs.write_json_object_end(); // this is complete object
            }
        }

        const char* SchemaStringUID_Path::GetJavaScriptValidator() {
            return R"rawliteral(

            )rawliteral";
        }
    }

}