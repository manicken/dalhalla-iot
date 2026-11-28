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

#include <DALHAL/Core/Types/DALHAL_Device.h>

#include <DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h>

#include <DALHAL/Core/Types/DALHAL_Registry.h>

#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

namespace DALHAL {

    typedef bool (*I2C_HAL_DEVICE_HAS_ADDR_FUNC)(uint8_t addr);
    namespace Registry {
        struct DeviceRegistry; //  forward declare
    }
    struct I2C_RegistryDefine : public Registry::DefineBase {
        I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function;

        constexpr I2C_RegistryDefine(
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(Create_Function, jsonSchema),
            HasAddress_Function(HasAddress_Function)
        {}

        constexpr I2C_RegistryDefine(
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            const EventDescriptor* reactiveTable,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(Create_Function, jsonSchema, reactiveTable),
            HasAddress_Function(HasAddress_Function)
        {}

        constexpr I2C_RegistryDefine(
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            const DeviceFunctionTable* functionTable,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(Create_Function, jsonSchema, functionTable),
            HasAddress_Function(HasAddress_Function)
        {}

        constexpr I2C_RegistryDefine(
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            const EventDescriptor* reactiveTable,
            const DeviceFunctionTable* functionTable,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(Create_Function, jsonSchema, reactiveTable, functionTable),
            HasAddress_Function(HasAddress_Function)
        {}

        //  with subitems

        constexpr I2C_RegistryDefine(
            const Registry::DeviceRegistry* subRegistry,
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(subRegistry, Create_Function, jsonSchema),
            HasAddress_Function(HasAddress_Function)
        {}

        constexpr I2C_RegistryDefine(
            const Registry::DeviceRegistry* subRegistry,
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            const EventDescriptor* reactiveTable,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(subRegistry, Create_Function, jsonSchema, reactiveTable),
            HasAddress_Function(HasAddress_Function)
        {}

        constexpr I2C_RegistryDefine(
            const Registry::DeviceRegistry* subRegistry,
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            const DeviceFunctionTable* functionTable,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(subRegistry, Create_Function, jsonSchema, functionTable),
            HasAddress_Function(HasAddress_Function)
        {}

        constexpr I2C_RegistryDefine(
            const Registry::DeviceRegistry* subRegistry,
            Registry::HAL_DEVICE_CREATE_FUNC Create_Function, 
            const JsonSchema::JsonObjectSchema* jsonSchema,
            const EventDescriptor* reactiveTable,
            const DeviceFunctionTable* functionTable,
            I2C_HAL_DEVICE_HAS_ADDR_FUNC HasAddress_Function
        ) : 
            Registry::DefineBase(subRegistry, Create_Function, jsonSchema, reactiveTable, functionTable),
            HasAddress_Function(HasAddress_Function)
        {}

    };

    extern const Registry::DeviceRegistry I2C_DeviceRegistry;
    
    // used by i2c scanner to describe which devices a adress belongs to
    void describeI2CAddress(uint8_t addr, StringBuilderStreamer& sbs);

    struct I2C_Master_CreateFunctionContext : DeviceCreateContext {
        Drivers::I2C_Bus& bus; // the bus of the I2C_Master the device is on
        I2C_Master_CreateFunctionContext(Drivers::I2C_Bus& bus) : DeviceCreateContext(), bus(bus) {}
    };

}