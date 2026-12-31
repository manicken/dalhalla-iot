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


#include <string>
//#include <ArduinoJson.h>

#include <DALHAL/Core/Types/DALHAL_FlexibleString.h>

#include <DALHAL/Core/Types/DALHAL_CachedDeviceRead.h>
#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

#if defined(ESP8266)
#include <ESP8266HTTPClient.h>
#elif defined(ESP32) || defined(__IMXRT1062__) || defined(DALHAL_PICO_SDK) // Teensy 4 / Pico: ports/teensy/HTTPClient
#include <HTTPClient.h>

#elif defined(_WIN32) || defined(__linux__) || defined(__MAC__)
#include <HTTPClient.h>
#endif
#include <System/Network/Network.h>

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>

#include "DALHAL_ThingSpeakField.h"

#define DALHAL_THINGSPEAK_MAX_FIELDS 8
#define DALHAL_TYPE_THINGSPEAK_DEFAULT_REFRESHRATE_MS 60*1000

#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>
#if USING_REACTIVE(THINGSPEAK)
#include "DALHAL_ThingSpeak_Reactive.h"
using ThingSpeak_DeviceBase = DALHAL::ThingSpeak_Reactive;
#else
using ThingSpeak_DeviceBase = DALHAL::Device;
#endif

namespace DALHAL {

    namespace JsonSchema { namespace ThingSpeak { struct Extractors; } } // forward declaration

    class ThingSpeak : public ThingSpeak_DeviceBase {
        friend struct JsonSchema::ThingSpeak::Extractors; // allow access to private memebers of this class from the schema extractor

    public: // public static fields and exposed external structures
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::Exec> execFunctions[];
        static const FunctionEntry<FunctionTypes::ReadString> readStringFunctions[];

        static HALOperationResult getLastUrlApi(Device* device, ZeroCopyString zcParams, StringBuilderStreamer& sbs);
        static HALOperationResult simulateSend(Device* device, ZeroCopyString zcParams, StringBuilderStreamer& sbs);

        static HALOperationResult exec(Device* device);

    private:
        FlexibleString ts_root_url;

        HTTPClient http;
        Network::TcpClient tcpClient;
        
        char api_key[17];
        std::string urlApi;
        ThingSpeakField* fields;
        int fieldCount;
        bool useOwnTaskLoop = false;
        uint32_t refreshTimeMs = DALHAL_TYPE_THINGSPEAK_DEFAULT_REFRESHRATE_MS;
        uint32_t lastUpdateMs = 0;

    public:
        ThingSpeak(DeviceCreateContext& context);
        ~ThingSpeak() override;

        const Registry::DefineBase* GetRegistryDefine() override;
        
        

        void loop() override;

        
        void PrintTo(StringBuilderStreamer& sbs) override;
        
    };
}