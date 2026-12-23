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

#include <DALHAL/Core/Types/DALHAL_UID.h>
#include <DALHAL/Core/Types/DALHAL_UID_Path.h>

#include <DALHAL/Support/DALHAL_Logger.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_ValidatorResult.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>

#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Schema_TypesRegistry.h>

namespace DALHAL {

    namespace Registry { struct DefineBase; } // forward declaration (DALHAL_Registry.h)

    namespace JsonSchema {

        struct SchemaStringUID_Path : SchemaString {

            static const FieldTypeRegistryDefine RegistryDefine;
        protected:
            static void ValidateSchema(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, bool& anyError);
            static ValidatorResult ValidateJson(const SchemaTypeBase& fieldSchema, const char* sourceObjTypeName, const JsonVariant& jsonObj, bool& anyError);
            static void SchemaToJson(const SchemaTypeBase& fieldSchema, StringBuilderStreamer& sbs, SchemaEmitMode mode);
            static const char* GetJavaScriptValidator();

        public:
            /** the item types the path may point to: a nullptr terminated list of registry defines, e.g.
                  constexpr const Registry::DefineBase* spiTypes[] = { &Sys_SPI::RegistryDefine, nullptr };
                nullptr = any item. The list must have at least one type (an empty list is a schema error): put the
                field and its list under the same #if as the target type. The editor offers only those (autocomplete,
                or a list with Gui::Dropdown); exported as "refTypes" (the type names); the item that uses it checks
                it when it resolves the path (DeviceManager::FindRef) */
            const Registry::DefineBase* const* refTypes = nullptr;
            /** the file the referenced item is in: nullptr the same file, "sys" /sys/cfg.json (a shared bus of the
                system config used by a node of /hal/cfg.json); exported as "refFile" for the editor */
            const char* refFile = nullptr;

            constexpr SchemaStringUID_Path(const char* name, FieldPolicy policy)
                : SchemaString(name, FieldType::StringUID_Path, policy, nullptr) {}
            constexpr SchemaStringUID_Path(const char* name, FieldPolicy policy, FieldGuiFlagsType guiFlags, const Registry::DefineBase* const* refTypes)
                : SchemaString(name, FieldType::StringUID_Path, policy, guiFlags, nullptr), refTypes(refTypes) {}
            constexpr SchemaStringUID_Path(const char* name, FieldPolicy policy, FieldGuiFlagsType guiFlags, const Registry::DefineBase* const* refTypes, const char* refFile)
                : SchemaString(name, FieldType::StringUID_Path, policy, guiFlags, nullptr), refTypes(refTypes), refFile(refFile) {}

            /** the type name of a registry define (its JSON schema root), nullptr when it has none */
            static const char* TypeName(const Registry::DefineBase* define);
            /** true when an item of this registry define may be referenced (always when refTypes is nullptr) */
            bool Accepts(const Registry::DefineBase* define) const;
                
        };

    }

}