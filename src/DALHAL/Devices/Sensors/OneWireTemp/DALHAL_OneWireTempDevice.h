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

#include "DALHAL_OneWireTempAutoRefresh.h"


#include <DALHAL/Drivers/OneWire/DALHAL_OneWire_Bus.h>
#include <DALHAL/Drivers/OneWire/DALHAL_DS18B20.h>

#include <ArduinoJson.h>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>

#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>
#if USING_REACTIVE(ONE_WIRE_TEMP_DEVICE)
#include "DALHAL_OneWireTempDevice_Reactive.h"
using OneWireTempDevice_DeviceBase = DALHAL::OneWireTempDevice_Reactive;
#else
using OneWireTempDevice_DeviceBase = DALHAL::Device;
#endif

#if HAS_REACTIVE_VALUE_CHANGE(ONE_WIRE_TEMP_DEVICE)
#include <DALHAL/Core/Types/DALHAL_ValueReactive.h>
using OneWireTempDevice_ValueBase = DALHAL::ReactiveHALValue;
#else
using OneWireTempDevice_ValueBase = DALHAL::HALValue;
#endif

namespace DALHAL {

    

    enum class OneWireTempDeviceTempFormat {
        Celsius,
        Fahrenheit
    };

    typedef struct {
        union {
            uint8_t bytes[8];
            uint64_t id;
        };
    } OneWireAddress;

    namespace JsonSchema { namespace OneWireTempDevice { struct Extractors; } } // forward declaration

    class OneWireTempDevice : public OneWireTempDevice_DeviceBase {
        friend struct JsonSchema::OneWireTempDevice::Extractors; // allow access to private memebers of this class from the schema extractor

    public: // public static fields and exposed external structures
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];

        static HALOperationResult HALValue_primary_read(Device* device, HALValue &val);
    
    private:
        bool dataValid = false;

    public:
        OneWireAddress romid;
        OneWireTempDeviceTempFormat format = OneWireTempDeviceTempFormat::Celsius;
        OneWireTempDevice_ValueBase value = 0.0f;
    
    public:
        OneWireTempDevice(DeviceCreateContext& context);
        ~OneWireTempDevice() override;

        const Registry::DefineBase* GetRegistryDefine() override;

        void read(Drivers::OneWire_Bus& bus);

        
        void PrintTo(StringBuilderStreamer& sbs) override;

    };

    namespace JsonSchema { namespace OneWireTempDeviceAtRoot { struct Extractors; } } // forward declaration

    class OneWireTempDeviceAtRoot : public OneWireTempDevice {
        friend struct JsonSchema::OneWireTempDeviceAtRoot::Extractors; // allow access to private memebers of this class from the schema extractor

    public: // public static fields and exposed external structures
        static const Registry::DefineBase RegistryDefine;

    private:
        static Device* Create(DeviceCreateContext& context);

    private:
        OneWireTempAutoRefresh autoRefresh;
        uint8_t pin;
        Drivers::OneWire_Bus* owBus = nullptr; // nullptr when the pin could not be set up (logged)
        
        void requestTemperatures();
        void readAll();

    public:
        OneWireTempDeviceAtRoot(DeviceCreateContext& context);
        ~OneWireTempDeviceAtRoot() override;

        const Registry::DefineBase* GetRegistryDefine() override;
        
        void loop() override;

        
        void PrintTo(StringBuilderStreamer& sbs) override;
        
    };
}