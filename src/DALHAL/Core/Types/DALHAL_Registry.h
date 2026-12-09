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

#include <cstdint>
#include "DALHAL_DeviceCreateContext.h"

//#include <DALHAL/API/DALHAL_CommandCallback.h> 

//#include <DALHAL/Core/Types/DALHAL_Device.h>
//#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveEventDescriptor.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

//#include <ArduinoJson.h> // this dependency can be removed when I begin to use the new config schema validator

//#include <string>

namespace DALHAL {

    // forward declarations
    class Device;
    struct DeviceFunctionTable;

    namespace Registry {
        
        typedef Device* (*HAL_DEVICE_CREATE_FUNC)(DeviceCreateContext& context);

        // forward declare
        struct DeviceRegistry;

        struct DefineBase {
            HAL_DEVICE_CREATE_FUNC Create_Function;
            const JsonSchema::JsonObjectSchema* jsonSchema;
            const EventDescriptor* reactiveTable;
            const DeviceFunctionTable* functionTable;
            const DeviceRegistry* subRegistry;
            
            constexpr DefineBase(
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(nullptr),
                functionTable(nullptr),
                subRegistry(nullptr)         
            {}

            constexpr DefineBase(
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema,
                const EventDescriptor* reactiveTable
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(reactiveTable),
                functionTable(nullptr),
                subRegistry(nullptr)
            {}

            constexpr DefineBase(
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema,
                const DeviceFunctionTable* functionTable
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(nullptr),
                functionTable(functionTable),
                subRegistry(nullptr)         
            {}

            constexpr DefineBase(
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema,
                const EventDescriptor* reactiveTable,
                const DeviceFunctionTable* functionTable
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(reactiveTable),
                functionTable(functionTable),
                subRegistry(nullptr)
            {}

            // with subregistry ref.
            constexpr DefineBase(
                const DeviceRegistry* subRegistry,
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(nullptr),
                functionTable(nullptr),
                subRegistry(subRegistry)         
            {}

            constexpr DefineBase(
                const DeviceRegistry* subRegistry,
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema,
                const EventDescriptor* reactiveTable
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(reactiveTable),
                functionTable(nullptr),
                subRegistry(subRegistry)
            {}

            constexpr DefineBase(
                const DeviceRegistry* subRegistry,
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema,
                const DeviceFunctionTable* functionTable
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(nullptr),
                functionTable(functionTable),
                subRegistry(subRegistry)         
            {}

            constexpr DefineBase(
                const DeviceRegistry* subRegistry,
                HAL_DEVICE_CREATE_FUNC Create_Function,
                const JsonSchema::JsonObjectSchema* jsonSchema,
                const EventDescriptor* reactiveTable,
                const DeviceFunctionTable* functionTable
            ) :
                Create_Function(Create_Function),
                jsonSchema(jsonSchema),
                reactiveTable(reactiveTable),
                functionTable(functionTable),
                subRegistry(subRegistry)
            {}
        };
        
        struct Item {
            const char* typeName;
            const Registry::DefineBase* def;
            /** how many enabled items of this type one array (e.g. the root of /sys/cfg.json) may have, 0 = any:
                what the hardware has (the SDMMC port, the SPI buses of the chip) or what the driver supports
                (one mounted SD card, one W5500 link) */
            uint8_t maxCount;
            /** types with the same group share maxCount (SD_SDMMC + SD_SPI: one card), nullptr = own count */
            const char* countGroup;

            constexpr Item(const char* typeName, const Registry::DefineBase* def)
                : typeName(typeName), def(def), maxCount(0), countGroup(nullptr) {}
            constexpr Item(const char* typeName, const Registry::DefineBase* def, uint8_t maxCount, const char* countGroup = nullptr)
                : typeName(typeName), def(def), maxCount(maxCount), countGroup(countGroup) {}
        };

        struct DeviceRegistry {
            const Registry::Item* items;
            const size_t count;
            const char* name;
            const char* path;
            constexpr DeviceRegistry(const Registry::Item* items, const size_t count, const char* name, const char* path) 
            : items(items), count(count), name(name), path(path) {}
        };

        constexpr Registry::Item TerminatorItem = {nullptr, nullptr};

        const Registry::Item& GetItem(const Registry::DeviceRegistry& reg, const char* type);

        enum class PrintMode {
            Types,
            Functions,
            Events
        };
        void PrintTo(const Registry::DeviceRegistry& reg, PrintMode mode, StringBuilderStreamer& sbs);
        /** help of one device type (help/type/<type>): its functions (with help text and value types) and events,
         * searched in reg and its sub registries (e.g. SSD1306 under I2C, the entity types under HOMEASSISTANT).
         * Writes one JSON object per match, separated by commas (a type name can exist in more than one registry),
         * first is false after the first written object. Returns the number of matches. */
        uint32_t PrintTypeHelpTo(const Registry::DeviceRegistry& reg, const char* type, StringBuilderStreamer& sbs, bool& first);
    }

}