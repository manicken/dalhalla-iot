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

#pragma once

#include <stdlib.h>
#include <ArduinoJson.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_ValidatorResult.h>
#include "DALHAL_JSON_Schema_StringAnyOfArrayConstrained.h" // ByArrayConstraints

#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Schema_TypesRegistry.h>

namespace DALHAL {

    namespace JsonSchema {

        /**
         * A set of values from a fixed list, written as one string or as an array of strings:
         *   "dow":"mon"   or   "dow":["mon","wed","fri"]
         * Every value must be in the list (no duplicates, at least one).
         * The value is a bit mask: bit i = allowedValues[i] (so at most 32 allowed values), no allocation.
         */
        struct SchemaStringListAnyOfArrayConstrained : SchemaTypeBase {

            static const FieldTypeRegistryDefine RegistryDefine;
        protected:
            static void ValidateSchema(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, bool& anyError);
            static ValidatorResult ValidateJson(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, const JsonVariant& jsonObj, bool& anyError);
            static HALValue GetValue(const SchemaTypeBase& fieldSchema, const JsonVariant& jsonObj);
            static void SchemaToJson(const SchemaTypeBase& fieldSchema, StringBuilderStreamer& sbs, SchemaEmitMode mode);
            static const char* GetJavaScriptValidator();

            /** the index of value in the allowed values, -1 when not there */
            int IndexOf(const char* value) const;

        public:
            const ByArrayConstraints* constraints;

            /** the bit mask of the values, 0 when the field is missing or not valid */
            uint32_t ExtractMaskFrom(const JsonVariant& jsonObj) const;

            constexpr SchemaStringListAnyOfArrayConstrained(const char* name, FieldPolicy policy, const ByArrayConstraints* constraints)
                : SchemaTypeBase(name, FieldType::StringListAnyOfArrayConstrained, policy), constraints(constraints) {}

            constexpr SchemaStringListAnyOfArrayConstrained(const char* name, FieldPolicy policy, FieldGuiFlagsType guiFlags, const ByArrayConstraints* constraints)
                : SchemaTypeBase(name, FieldType::StringListAnyOfArrayConstrained, policy, guiFlags), constraints(constraints) {}
        };

    }

}
