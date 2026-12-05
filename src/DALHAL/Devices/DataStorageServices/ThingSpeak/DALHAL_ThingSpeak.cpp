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

#include "DALHAL_ThingSpeak.h"
#include <Arduino.h> // delay, millis

#if __has_include(<thingspeak_test_server.h>)
#include <thingspeak_test_server.h>
#endif

#include <DALHAL/Support/DALHAL_Logger.h>

#include "DALHAL_ThingSpeak_JSON_Schema.h"

#include <DALHAL/API/WebSocket/DALHAL_WebSocketAPI_Backend.h> // the WebSocketAPI of the current backend
#include <DALHAL/API/WebSocket/DALHAL_WebSocketEvent.h> // typed messages to the WebSocket clients


namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase ThingSpeak::RegistryDefine = {
        Create,
        &JsonSchema::ThingSpeak::Root,
        DALHAL_REACTIVE_EVENT_TABLE(THINGSPEAK),
        &ThingSpeak::FunctionTable
    };

    /* override */
    const Registry::DefineBase* ThingSpeak::GetRegistryDefine() {
        return &RegistryDefine;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::Exec> ThingSpeak::execFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(ThingSpeak::exec, "execute event")
    };
    
    constexpr FunctionEntry<FunctionTypes::ReadString> ThingSpeak::readStringFunctions[] = {
        DALHAL_FUNCTION_ENTRY("getLastUrlApi", getLastUrlApi, "get the last url api string"),
        DALHAL_FUNCTION_ENTRY("simulateSend", simulateSend, "simulate a send by generating the url api post string")
    };

    __attribute__((used, externally_visible))
    constexpr DeviceFunctionTable ThingSpeak::FunctionTable = {
        DALHAL_FUNCTION_TABLE_ENTRY(execFunctions),
        EmptyFunctionTable<FunctionTypes::ReadToHALValue>, 
        EmptyFunctionTable<FunctionTypes::WriteHALValue>,
        EmptyFunctionTable<FunctionTypes::BracketOpRead>,
        EmptyFunctionTable<FunctionTypes::BracketOpWrite>,
        DALHAL_FUNCTION_TABLE_ENTRY(readStringFunctions),
        EmptyFunctionTable<FunctionTypes::WriteString>,
    };

    Device* ThingSpeak::Create(DeviceCreateContext& context) {
        return new ThingSpeak(context);
    }
    
    ThingSpeak::ThingSpeak(DeviceCreateContext& context) : ThingSpeak_DeviceBase(context.deviceType) {
        JsonSchema::ThingSpeak::Extractors::Apply(context, this);        
    }

    ThingSpeak::~ThingSpeak() {
        delete[] fields;
    }

    void ThingSpeak::loop() {
        if (useOwnTaskLoop == false) return;
        if (Network::IsUp() == false) { return; } // need some timer to print this otherwise it will just flood the Serial port Serial.println("network not up, skipping ThingSpeak task"); }
        uint32_t now = millis();
        if ((now - lastUpdateMs) > refreshTimeMs) {
            lastUpdateMs = now;
            HALOperationResult res = ThingSpeak::exec(this);
            if (res != HALOperationResult::Success) {
                GlobalLogger.Error(F("ThingSpeak::exec"), DALHAL::ToStdString(HALOperationResultToString(res)).c_str());
            }
        }
    }

    /* static */
    HALOperationResult ThingSpeak::exec(Device* device) {
        ThingSpeak& self = static_cast<ThingSpeak&>(*device);
        std::string& ref_urlApi = self.urlApi;
        ref_urlApi.clear();

        self.ts_root_url.appendTo(ref_urlApi);
        ref_urlApi += self.api_key;

        bool hasUpdates = false;
        for (int i=0;i<self.fieldCount;i++) {
            ThingSpeakField& field = self.fields[i];
            
            if (field.DataReady() == false) continue; // skip values that have not currently been changed
            HALValue val;
            HALOperationResult hres = field.cdr->ReadSimple(val);
            if (hres != HALOperationResult::Success) continue;
            if (val.isNaN()) continue; // allows devices that have not been read currently to signal not set values
            
            ref_urlApi += "&field";
            ref_urlApi += (char)(field.index + 0x30); // safe as field.index never exceed 8
            ref_urlApi += '=';
            val.appendToString(ref_urlApi);
            hasUpdates = true;
            delay(0);
        }
        if (hasUpdates == false) {
            return HALOperationResult::ExecutionFailed;
        }
        //Serial1.println(urlApi.c_str());

        self.http.begin(self.tcpClient, ref_urlApi.c_str());
        self.http.setTimeout(2000); // set to 2 seconds so WDT would not trigger
                
        int httpCode = self.http.GET();
        if (httpCode <= 0) {
            GlobalLogger.Error(F("ThingSpeak post"));
            // the code only, never the URL (it has the api key)
            std::string text = decodeUID(self.uid) + ": post failed, http code " + std::to_string(httpCode);
            WebSocketEvent::Error("ThingSpeak", text.c_str());
        }
        /*else {
            GlobalLogger.Info(F("ThingSpeak post [OK]"));
        }*/

        self.http.end();
        delay(0);
#if HAS_REACTIVE_EXEC(THINGSPEAK)
        self.triggerExec();
#endif
        return HALOperationResult::Success;
    }

    void ThingSpeak::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
    }

    HALOperationResult ThingSpeak::getLastUrlApi(Device* device, ZeroCopyString zcParams, StringBuilderStreamer& sbs) {
        ThingSpeak& self = *static_cast<ThingSpeak*>(device);
        sbs.write(self.urlApi.c_str(), self.urlApi.length());
        return HALOperationResult::Success;
    }

    HALOperationResult ThingSpeak::simulateSend(Device* device, ZeroCopyString zcParams, StringBuilderStreamer& sbs) {
        ThingSpeak& self = *static_cast<ThingSpeak*>(device);
        self.urlApi.clear();
        self.ts_root_url.appendTo(self.urlApi);
        //urlApi += ts_root_url;
        self.urlApi += self.api_key;
        for (int i=0;i<self.fieldCount;i++) {
            ThingSpeakField& field = self.fields[i];
            
            if (field.DataReady() == false) continue; // skip values that have not currently been changed
            HALValue val;
            HALOperationResult hres = field.cdr->ReadSimple(val);
            if (hres != HALOperationResult::Success) continue;
            if (val.isNaN()) continue; // allows devices that have not been read currently to signal not set values
            
            self.urlApi += "&field";
            self.urlApi += (char)(field.index + 0x30); // safe as field.index never exceed 8
            self.urlApi += '=';
            val.appendToString(self.urlApi);
        }

        sbs.write(self.urlApi.c_str(), self.urlApi.length());
        return HALOperationResult::Success;

    }

}