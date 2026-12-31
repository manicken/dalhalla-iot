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

// App::Backend on the Arduino cores (ESP32, ESP8266): LittleFS, failsafe and web routes are in src/System
#include "App.h"
#include <System/Platform/Platform.h>
#if defined(DALHAL_HAS_ASYNC_WEBSERVER) // the Arduino cores, and the pico-sdk backend with the same web stack


#include <Arduino.h>
#include <LittleFS.h>
#include <System/System.h>
#include <System/HttpServer.h>
#if defined(ESP32)
#include <esp_partition.h>
#include <esp_system.h>
#endif

namespace App {
    namespace Backend {

#if defined(ESP32)
        /** after a panic: the core dump partition is copied to /last_core.dump (the Files tab can download it) */
        static void saveCoreDumpToLittleFS() {
            if (esp_reset_reason() != ESP_RST_PANIC) return;

            const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, "coredump");
            if (!part) {
                Serial.println("No coredump partition found");
                return;
            }
            uint8_t* buffer = (uint8_t*)malloc(4096);
            if (!buffer) return;
            LittleFS.begin();
            File f = LittleFS.open("/last_core.dump", "w");
            if (!f) {
                free(buffer);
                return;
            }
            for (size_t offset = 0; offset < part->size; offset += 4096) {
                size_t chunk = (part->size - offset > 4096) ? 4096 : (part->size - offset);
                esp_partition_read(part, offset, buffer, chunk);
                f.write(buffer, chunk);
            }
            f.close();
            free(buffer);
            Serial.println("Core dump saved to LittleFS");
        }
#endif

        void OnCrash() {
#if defined(ESP32)
            saveCoreDumpToLittleFS();
#endif
            System::failsafeLoop();
        }

        void MountFS() { System::Setup(); }

        void RegisterWebRoutes() { System::initWebServerHandlers(HttpServer::Get()); }

        void OnNetworkUp() {
            HttpServer::Get().end();
            HttpServer::Get().begin();
        }

    }
}

#endif
