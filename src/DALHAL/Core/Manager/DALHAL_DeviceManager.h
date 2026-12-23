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

#define DALHAL_H_

#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#if defined(ESP32) || defined(ESP8266)
#include <Support/LittleFS_ext.h>
#else
#include <LittleFS_ext.h>
#endif
#include <string>
#include <DALHAL/Core/Types/DALHAL_Value.h>
#include <DALHAL/Core/Types/DALHAL_UID_Path.h>
#include <DALHAL/Core/Types/DALHAL_Device.h>

#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>


#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
// uses no leading / as the program usualy runs from in a folder where the hal is just a subfolder
#define DALHAL_ROOT_URL                    "hal"
#else
#define DALHAL_ROOT_URL                    "/hal"
#endif
#define DALHAL_FILES_PATH                  F(DALHAL_ROOT_URL)
//#define DALHAL_CONFIG_JSON_FILE            F(DALHAL_ROOT_URL "/cfg.json")

namespace DALHAL {
    namespace JsonSchema { struct SchemaStringUID_Path; } // forward declaration

    class DeviceManager {
    public:
        static void begin();
        static bool init();
    private:
        static Device** devices;
        static int deviceCount;

    public:
        static Device* CreateDeviceFromJSON(const JsonVariant& json);
        //static bool VerifyDeviceJson(const JsonVariant& jsonObj);

        // getters
        static int DeviceCount();
        // init
        /** calls the begin function on all loaded hal devices */
        
        // JSON I/O
        static bool ParseJSON(const JsonVariant& jsonArray);
        /** called when the cfg is valid, right before its devices are created (deviceCount = how many), nullptr =
            none; the boot display (DALHAL_BootDisplay.h) lets go of its pins here, they may be used by the cfg */
        static void (*BeforeCreateDevices)(uint32_t deviceCount);
        static bool ReadJSON(const char* path=nullptr); // nullptr resolve to default file
        static void CleanUp();

        // Device operations
        static DeviceFindResult findDevice(UIDPath& path, Device*& outDevice);
        /** resolve a UID_Path field value: the device, or nullptr (logged) when it is missing or of a type
            the field does not accept (field.refTypes); who = the type of the device that asks (for the log) */
        static Device* FindRef(const char* path, const JsonSchema::SchemaStringUID_Path& field, const char* who);
        /** get the device event struct if the source device supports events, otherwise it returns nullptr, 
         * a special note the consumer MUST delete the DeviceEvent when done with it i.e using delete eventDevice
         */
        static HALOperationResult GetDeviceEvent(ZeroCopyString zcUidPath, ZeroCopyString zcFuncName, ReactiveEvent** reactiveEventOut);
        static HALOperationResult GetDeviceEvent(ZeroCopyString zcStrUidPathAndFuncName, ReactiveEvent** reactiveEventOut);

        // Maintenance
        static void loop();
        
        static void PrintTo(StringBuilderStreamer& sbs);
        //static std::string ToString();

        // Debug / Testing
        //static void TEST();
    };
}