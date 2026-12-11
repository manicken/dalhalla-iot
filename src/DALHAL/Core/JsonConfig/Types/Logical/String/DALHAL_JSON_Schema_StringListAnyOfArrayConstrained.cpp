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

#include "DALHAL_JSON_Schema_StringListAnyOfArrayConstrained.h"

#include <string.h>
#include <strings.h>

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/JsonConfig/DALHAL_ArduinoJSON_ext.h>

namespace DALHAL {

    namespace JsonSchema {

        __attribute__((used, externally_visible))
        constexpr FieldTypeRegistryDefine SchemaStringListAnyOfArrayConstrained::RegistryDefine = {
            &ValidateSchema,
            &ValidateJson,
            &GetValue,
            &SchemaToJson,
            &GetJavaScriptValidator
        };

        int SchemaStringListAnyOfArrayConstrained::IndexOf(const char* value) const {
            if (value == nullptr) return -1;
            for (int i = 0; constraints->allowedValues[i] != nullptr; ++i) {
                bool same = (constraints->allowedValuesPolicy == ByArrayConstraints::Policy::IgnoreCase)
                    ? (strcasecmp(constraints->allowedValues[i], value) == 0)
                    : (strcmp(constraints->allowedValues[i], value) == 0);
                if (same) return i;
            }
            return -1;
        }

        void SchemaStringListAnyOfArrayConstrained::ValidateSchema(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, bool& anyError) {
            if (SchemaTypeBase::ValidateSchemaNameNotNull(fieldSchema, sourceObjTypeName) == false) anyError = true;
            const auto& self = static_cast<const SchemaStringListAnyOfArrayConstrained&>(fieldSchema);
            if (self.constraints == nullptr || self.constraints->allowedValues == nullptr) {
                GlobalLogger.Error(F("schema error - SchemaStringListAnyOfArrayConstrained has no allowed values @ "), sourceObjTypeName);
                anyError = true;
                return;
            }
            int count = 0;
            while (self.constraints->allowedValues[count] != nullptr) count++;
            if (count == 0 || count > 32) {
                GlobalLogger.Error(F("schema error - SchemaStringListAnyOfArrayConstrained needs 1-32 allowed values @ "), sourceObjTypeName);
                anyError = true;
            }
        }

        ValidatorResult SchemaStringListAnyOfArrayConstrained::ValidateJson(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, const JsonVariant& jsonObj, bool& anyError) {
            ValidatorResult res = SchemaTypeBase::ValidateFieldPresenceAndPolicy(fieldSchema, sourceObjTypeName, jsonObj, anyError);
            if (res != ValidatorResult::Success) return res; // missing (allowed or not)

            const auto& self = static_cast<const SchemaStringListAnyOfArrayConstrained&>(fieldSchema);
            JsonVariant v = jsonObj[fieldSchema.name];
            const char* problem = nullptr;
            ValidatorResult problemRes = ValidatorResult::FieldInvalidValue;
            if (v.is<const char*>()) {
                if (self.IndexOf(v.as<const char*>()) < 0) problem = "value not allowed";
            } else if (v.is<JsonArrayConst>()) {
                JsonArrayConst arr = v.as<JsonArrayConst>();
                if (arr.size() == 0) problem = "empty list";
                uint32_t seen = 0;
                for (JsonVariantConst item : arr) {
                    if (problem != nullptr) break;
                    if (item.is<const char*>() == false) { problem = "every value must be a string"; problemRes = ValidatorResult::FieldTypeMismatch; break; }
                    int idx = self.IndexOf(item.as<const char*>());
                    if (idx < 0) { problem = "value not allowed"; break; }
                    if (seen & (1u << idx)) { problem = "value given twice"; break; }
                    seen |= (1u << idx);
                }
            } else {
                problem = "must be a string or an array of strings";
                problemRes = ValidatorResult::FieldTypeMismatch;
            }
            if (problem != nullptr) {
                std::string errMsg = fieldSchema.name;
                errMsg += " ("; errMsg += problem; errMsg += ") @ ["; errMsg += sourceObjTypeName; errMsg += "] ";
                serializeCollapsed(jsonObj, errMsg);
                GlobalLogger.Error(F("Invalid value for field: "), errMsg.c_str());
                anyError = true;
                return problemRes;
            }
            return ValidatorResult::Success;
        }

        uint32_t SchemaStringListAnyOfArrayConstrained::ExtractMaskFrom(const JsonVariant& jsonObj) const {
            JsonVariant v = jsonObj[name];
            uint32_t mask = 0;
            if (v.is<const char*>()) {
                int idx = IndexOf(v.as<const char*>());
                if (idx >= 0 && idx < 32) mask = (1u << idx);
            } else if (v.is<JsonArrayConst>()) {
                for (JsonVariantConst item : v.as<JsonArrayConst>()) {
                    int idx = IndexOf(item.as<const char*>());
                    if (idx >= 0 && idx < 32) mask |= (1u << idx);
                }
            }
            return mask;
        }

        HALValue SchemaStringListAnyOfArrayConstrained::GetValue(const SchemaTypeBase& fieldSchema, const JsonVariant& jsonObj) {
            return HALValue(static_cast<const SchemaStringListAnyOfArrayConstrained&>(fieldSchema).ExtractMaskFrom(jsonObj));
        }

        void SchemaStringListAnyOfArrayConstrained::SchemaToJson(const SchemaTypeBase& fieldSchema, StringBuilderStreamer& sbs, SchemaEmitMode mode) {
            SchemaTypeBase::SchemaToJson(fieldSchema, sbs, mode);
            const auto& self = static_cast<const SchemaStringListAnyOfArrayConstrained&>(fieldSchema);
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("allowedValues"));
            sbs.write_json_array_begin();
            if (self.constraints != nullptr && self.constraints->allowedValues != nullptr) {
                for (int i = 0; self.constraints->allowedValues[i] != nullptr; ++i) {
                    if (i > 0) sbs.write_json_value_separator();
                    sbs.write_jsonQuoted(self.constraints->allowedValues[i]);
                }
            }
            sbs.write_json_array_end();
            sbs.write_json_object_end(); // this is the final type
        }

        const char* SchemaStringListAnyOfArrayConstrained::GetJavaScriptValidator() {
            return R"rawliteral(
            )rawliteral";
        }

    }

}
