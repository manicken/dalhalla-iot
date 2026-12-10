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

#if defined(DALHAL_PLATFORM_ESP32)

#include <cstring>
#include <string>
#include <sdkconfig.h>   // CONFIG_IDF_TARGET_*
#include <soc/soc_caps.h> // SOC_SDMMC_HOST_SUPPORTED
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Support/LittleFS_ext.h>
#include <System/Network/Links/EthW5500Link.h> // DALHAL_NET_W5500_SUPPORT
#include "DALHAL_SystemDevices.h"
#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h>
#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Config_Strings.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfRegistryItems.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#define DALHAL_SYSTEM_CFG_PATH "/sys/cfg.json"

namespace DALHAL {

    // the instance limits (maxCount, countGroup) are what the hardware/drivers have: the SPI buses of the chip
    // (Drivers::SPI_Bus), one SDMMC port and one mounted card (/sd) for both SD types, one W5500 link
#if CONFIG_IDF_TARGET_ESP32
    constexpr uint8_t SPI_BUS_COUNT = 2; // VSPI, HSPI
    constexpr uint8_t I2C_PORT_COUNT = 2;
#else
    constexpr uint8_t SPI_BUS_COUNT = 1; // FSPI
    constexpr uint8_t I2C_PORT_COUNT = 1;
#endif
    constexpr Registry::Item systemItems[] = {
#if defined(DALHAL_BACKEND_ESPIDF)
        {"SPI", &Sys_SPI::RegistryDefine, SPI_BUS_COUNT},
#endif
        {"I2C", &Sys_I2C::RegistryDefine, I2C_PORT_COUNT},
        {"BootDisplay", &Sys_BootDisplay::RegistryDefine, 1},
        {"NTP", &Sys_NTP::RegistryDefine, 1},
#if SOC_SDMMC_HOST_SUPPORTED && CONFIG_IDF_TARGET_ESP32
        {"SD_SDMMC", &Sys_SD_SDMMC::RegistryDefine, 1, "SD"},
#endif
#if defined(DALHAL_BACKEND_ESPIDF)
        {"SD_SPI", &Sys_SD_SPI::RegistryDefine, 1, "SD"},
#endif
#if defined(DALHAL_BACKEND_ESPIDF) && DALHAL_NET_W5500_SUPPORT
        {"W5500", &Sys_W5500::RegistryDefine, 1},
#endif
        Registry::TerminatorItem, // never empty (Arduino ESP32-C3 has none of the above), not counted
    };
    constexpr Registry::DeviceRegistry SystemRegistry = {systemItems, sizeof(systemItems) / sizeof(systemItems[0]) - 1, "SYSTEM", "SYSTEM"};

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

    Sys_I2C* FindSystemI2CBus(const char* uid) {
        if (uid == nullptr) return nullptr;
        const HAL_UID wanted = encodeUID(uid);
        for (int i = 0; i < itemCount; i++) {
            if (items[i] != nullptr && strcmp(items[i]->Type, "I2C") == 0 && items[i]->uid == wanted) return static_cast<Sys_I2C*>(items[i]);
        }
        return nullptr;
    }

    namespace SystemConfig {

        /** without a usable /sys/cfg.json: the SD autodetect (the W5500 build flags are used by Network::Begin) */
        static void BoardDefaults() {
            Drivers::SD_Card::Detect();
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
            if (!sdCreated) Drivers::SD_Card::Detect(); // not mentioned: the autodetect (skips pins the sys cfg uses)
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
