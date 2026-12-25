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
#include <System/Network/Network.h> // Network::TcpClient
#include <PubSubClient.h>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceAccess.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceExec.h>

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceEntity.h>

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceDiscovery.h>

namespace DALHAL {

    namespace JsonSchema { namespace HA_Switch { struct Extractors; } } // forward declaration

    class HA_Switch : public HA_DeviceEntity {
        friend struct JsonSchema::HA_Switch::Extractors; // allow access to private memebers of this class from the schema extractor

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
        static const char* PAYLOAD_ON;
        static const char* PAYLOAD_OFF;
        static void SendDeviceDiscovery(PubSubClient& mqtt, const HA_DD_Context& ctx);

        CachedDeviceAccess* cda = nullptr;  // on/off: the state is read and written
        CachedDeviceExec* cde = nullptr;    // momentary: the target is executed
        bool momentary;

    public:
        HA_Switch(HA_CreateFunctionContext& context);
        ~HA_Switch() override;

        const Registry::DefineBase* GetRegistryDefine() override;

        HALOperationResult ha_apply(const ZeroCopyString& zcVal) override;
        void begin() override;
        void loop() override;
    protected:
        void PublishTargetState() override;
    public:

        void PrintTo(StringBuilderStreamer& sbs) override;
        
    };
}