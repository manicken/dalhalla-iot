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

#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Devices/HomeAssistant/DALHAL_HA_CreateFunctionContext.h>


#include <string>
//#include <ArduinoJson.h>
#include <System/Network/Network.h> // Network::TcpClient
#include <PubSubClient.h>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceRead.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveEvent.h>
#include <DALHAL/Core/Types/DALHAL_Consumer.h>

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceEntity.h>

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceDiscovery.h>

#define DALHAL_HA_SENSOR_DEFAULT_REFRESH_MS 5000

namespace DALHAL {

    namespace JsonSchema { namespace HA_BinarySensor { struct Extractors; } } // forward declaration

    class HA_BinarySensor : public HA_DeviceEntity {
        friend struct JsonSchema::HA_BinarySensor::Extractors; // allow access to private memebers of this class from the schema extractor

    public: // public static fields and exposed external structures
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];
        static const FunctionEntry<FunctionTypes::WriteHALValue> writeValueFunctions[];

        static HALOperationResult HALValue_primary_write(Device* device, const HALValue& val);
        static HALOperationResult HALValue_primary_read(Device* device, HALValue& val);

    private:
        static void SendDeviceDiscovery(PubSubClient& mqtt, const HA_DD_Context& ctx);

        Consumer::Mode consumerMode = Consumer::Mode::Manual;
        CachedDeviceRead* cdr = nullptr;
        ReactiveEvent* eventSource = nullptr;
        uint32_t refreshMs;
        uint32_t lastMs;
        bool lastState = false;     // the last state sent (sent again by HassResend when there is no source)
        bool hasLastState = false;
        bool publishBool(bool state);
    
    private: // functions
        bool IsTimedRefresh_NOT_Due();
        //void SetAvailability(bool online);

    public:
        HA_BinarySensor(HA_CreateFunctionContext& context);
        ~HA_BinarySensor() override;

        const Registry::DefineBase* GetRegistryDefine() override;
        
        void begin() override;
        void loop() override;
        
        void PrintTo(StringBuilderStreamer& sbs) override;
    
    };
}