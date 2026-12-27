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

#include "DALHAL_SystemConfig.h"

#if defined(DALHAL_SYSTEM_CONFIG)

#include <cstring>
#include <string>
#include <ArduinoJson.h>
#include <LittleFS.h>
#if defined(ESP32)
#include <Support/LittleFS_ext.h>
#else
#include <LittleFS_ext.h>
#endif
#include "_Registry/DALHAL_SystemRegistry.h"
#if defined(DALHAL_PLATFORM_ESP32)
#include "Sys_I2C/DALHAL_Sys_I2C.h"
#endif
#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h> // DALHAL_SD_CARD
#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Config_Strings.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfRegistryItems.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#define DALHAL_SYSTEM_CFG_PATH "/sys/cfg.json"

namespace DALHAL {

    static Device** items = nullptr;
    static int itemCount = 0;

    Device* FindSystemSpiBus(const char* uid) {
        if (uid == nullptr) return nullptr;
        const HAL_UID wanted = encodeUID(uid);
        for (int i = 0; i < itemCount; i++) {
            if (items[i] != nullptr && strcmp(items[i]->Type, "SPI") == 0 && items[i]->uid == wanted) return items[i];
        }
        return nullptr;
    }

#if defined(DALHAL_PLATFORM_ESP32)
    Sys_I2C* FindSystemI2CBus(const char* uid) {
        if (uid == nullptr) return nullptr;
        const HAL_UID wanted = encodeUID(uid);
        for (int i = 0; i < itemCount; i++) {
            if (items[i] != nullptr && strcmp(items[i]->Type, "I2C") == 0 && items[i]->uid == wanted) return static_cast<Sys_I2C*>(items[i]);
        }
        return nullptr;
    }
#endif

    namespace SystemConfig {

        /** without a usable /sys/cfg.json: the SD autodetect (the W5500 build flags are used by Network::Begin) */
        static void BoardDefaults() {
#if defined(DALHAL_SD_CARD)
            Drivers::SD_Card::Detect();
#endif
        }

        void Load() {
            if (!LittleFS.exists(DALHAL_SYSTEM_CFG_PATH)) {
                Serial.println(F("sys cfg: no " DALHAL_SYSTEM_CFG_PATH ", board defaults"));
                BoardDefaults();
                return;
            }
            char* buffer = nullptr;
            size_t size = 0;
            if (LittleFS_ext::load_text_file(DALHAL_SYSTEM_CFG_PATH, &buffer, &size) != LittleFS_ext::FileResult::Success) {
                GlobalLogger.Error(F("sys cfg - " DALHAL_SYSTEM_CFG_PATH " could not be read, board defaults used"));
                BoardDefaults();
                return;
            }
            bool sdCreated = false;
            {
                DynamicJsonDocument doc(size * 2 + 256);
                const DeserializationError err = deserializeJson(doc, buffer);
                if (err) {
                    GlobalLogger.Error(F("sys cfg - " DALHAL_SYSTEM_CFG_PATH " is not valid JSON, board defaults used: "), err.c_str());
                    delete[] buffer;
                    BoardDefaults();
                    return;
                }
                JsonVariant root = doc.as<JsonVariant>();
                if (!root.is<JsonArray>()) {
                    GlobalLogger.Error(F("sys cfg - the root of " DALHAL_SYSTEM_CFG_PATH " must be an array, board defaults used"));
                    delete[] buffer;
                    BoardDefaults();
                    return;
                }
                JsonArray arr = root.as<JsonArray>();

                // the pins are reserved (DYNAMIC) while validating, so conflicts inside the sys cfg are found
                GPIO_manager::ClearAllReservations();
                bool anyError = false;
                JsonSchema::SchemaArrayOfRegistryItems::ValidateArrayOfRegistryItems(SystemRegistry, arr, "sys", anyError);
                if (anyError) {
                    GlobalLogger.Error(F("sys cfg - " DALHAL_SYSTEM_CFG_PATH " contains errors, board defaults used"));
                    GPIO_manager::ClearAllReservations();
                    delete[] buffer;
                    BoardDefaults();
                    return;
                }

                int enabled = 0;
                for (JsonVariant item : arr) {
                    if (!Device::DisabledOrCommentItem(item)) enabled++;
                }
                items = new Device*[enabled > 0 ? enabled : 1]();
                itemCount = 0;
                // the buses (SPI, I2C) first, the other items refer to them by uid; then the boot display, so it
                // shows what the other items log (SD, W5500)
                for (int pass = 0; pass < 3; pass++) {
                    for (JsonVariant item : arr) {
                        if (Device::DisabledOrCommentItem(item)) continue;
                        const char* type = item[DALHAL_KEYNAME_TYPE].as<const char*>();
                        const bool isBus = strcmp(type, "SPI") == 0 || strcmp(type, "I2C") == 0;
                        const int itemPass = isBus ? 0 : (strcmp(type, "BootDisplay") == 0 ? 1 : 2);
                        if (pass != itemPass) continue;
                        const Registry::Item& regItem = Registry::GetItem(SystemRegistry, type);
                        if (regItem.typeName == nullptr || regItem.def->Create_Function == nullptr) continue; // validated, should not happen
                        DeviceCreateContext ctx;
                        ctx.jsonObjItem = &item;
                        ctx.deviceType = regItem.typeName;
                        items[itemCount++] = regItem.def->Create_Function(ctx); // permanent items lock their pins here
                        if (strncmp(type, "SD_", 3) == 0) sdCreated = true;
                    }
                }
                // what is left DYNAMIC belongs to temporary items (boot only): free for /hal/cfg.json
                GPIO_manager::ClearAllReservations();
                Serial.print(F("sys cfg: " DALHAL_SYSTEM_CFG_PATH " loaded, items: ")); Serial.println(itemCount);
            }
            delete[] buffer;
#if defined(DALHAL_SD_CARD)
            if (!sdCreated) Drivers::SD_Card::Detect(); // not mentioned: the autodetect (skips pins the sys cfg uses)
#else
            (void)sdCreated;
#endif
        }

        void PrintTo(StringBuilderStreamer& sbs) {
            sbs.write_json_array_begin();
            for (int i = 0; i < itemCount; i++) {
                if (i > 0) sbs.write_json_value_separator();
                sbs.write_json_object_begin();
                if (items[i] != nullptr) items[i]->PrintTo(sbs);
                sbs.write_json_object_end();
            }
            sbs.write_json_array_end();
        }
    }
}

#endif
