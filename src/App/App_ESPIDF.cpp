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

// App::Backend on plain ESP-IDF: LittleFS, the port 80 server (ports/esp-idf/HttpServer) with /fs (FS_Http), and
// the failsafe mode (was targets/esp-idf/main/failsafe.cpp).
#include "App.h"
#include <System/Platform/Platform.h>
#if defined(DALHAL_BACKEND_ESPIDF)

#include <Arduino.h>
#include <LittleFS.h>
#include <ArduinoOTA.h>
#include <FS_Http.h>
#include <HttpServer.h>
#include <DALHAL/Drivers/HearbeatLed.h>
#include <DALHAL/API/DALHAL_CommandExecutor.h>
#include <DALHAL/API/WebSocket/DALHAL_WebSocketAPI_Backend.h>
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <System/Network/Network.h>
#include <System/RecoveryUpdater.h>
#include <esp_core_dump.h>
#include <esp_partition.h>

#define FAILSAFE_TIMEOUT_MS (10UL * 60UL * 1000UL)

namespace App {
    namespace Backend {

        /** failsafe: only the command queue, no devices or scripts */
        static void execPendingCommands() {
            while (true) {
                CommandExecutor_LOCK_QUEUE();
                if (DALHAL::CommandExecutor::g_pending.empty()) {
                    CommandExecutor_UNLOCK_QUEUE();
                    break;
                }
                DALHAL::PendingRequest pr = std::move(DALHAL::CommandExecutor::g_pending.front());
                DALHAL::CommandExecutor::g_pending.pop();
                CommandExecutor_UNLOCK_QUEUE();
                DALHAL::ZeroCopyString zcCmd(pr.command.c_str());
                DALHAL::CommandExecutor::execute(zcCmd, pr.cb);
            }
        }

        /**
         * after a crash: the core dump that the panic handler wrote to the coredump partition
         * (CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH) is copied to /last_core.dump and then erased in flash, so the
         * same crash is not copied again. Only a valid image is copied, with its real size (not the whole partition).
         * Decode on the PC: esp-coredump info_corefile --core last_core.dump --core-format raw firmware.elf
         */
        static void saveCoreDumpToLittleFS() {
            if (esp_core_dump_image_check() != ESP_OK) return; // no core dump, or a broken one
            size_t addr = 0, size = 0;
            if (esp_core_dump_image_get(&addr, &size) != ESP_OK || size == 0) return;
            const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
            if (part == nullptr || addr < part->address || addr + size > part->address + part->size) return;

            if (!LittleFS.begin(false)) { printf("core dump: LittleFS mount failed, kept in flash\r\n"); return; }
            File f = LittleFS.open("/last_core.dump", "w");
            if (!f) { printf("core dump: could not create /last_core.dump, kept in flash\r\n"); return; }
            uint8_t* buffer = (uint8_t*)malloc(4096);
            if (buffer == nullptr) { f.close(); return; }
            bool ok = true;
            for (size_t offset = 0; offset < size && ok; offset += 4096) {
                size_t chunk = (size - offset > 4096) ? 4096 : (size - offset);
                ok = esp_partition_read(part, addr - part->address + offset, buffer, chunk) == ESP_OK && f.write(buffer, chunk) == chunk;
            }
            free(buffer);
            f.close();
            if (!ok) { printf("core dump: copy failed, kept in flash\r\n"); return; }
            esp_core_dump_image_erase();
            printf("core dump: %u bytes saved to /last_core.dump\r\n", (unsigned)size);
        }

        // Failsafe mode after a crash, the same as System::failsafeLoop() of the Arduino target (src/System/System.cpp):
        // DALHAL itself is not started (it is what crashed), only the ways in: network (failsafe AP + STA), OTA, the
        // HttpServer on port 80 with the WebSocket API in failsafe mode, the built in frontend, /fs/... file transfer
        // (to fix a broken cfg.json) and /reset. Restarts after 10 minutes.
        void OnCrash() {
            saveCoreDumpToLittleFS();
            HeartbeatLed::setup(500, 500); // fast blink on crash

            printf("\r\n\n======================================\r\n");
            printf("      FAILSAFE MODE ACTIVATED\r\n");
            printf("======================================\r\n\r\n");

            Network::BeginFailsafe(); // WiFi: failsafe AP + STA with the stored credentials

            ArduinoOTA.onError([](ota_error_t err) { printf("OTA Error %d\r\n", (int)err); });
            if (RecoveryUpdater::Available()) { // the update goes through the recovery updater (see App::Setup)
                ArduinoOTA.onInvitation([]() {
                    if (!RecoveryUpdater::Request()) return false;
                    Platform::Restart();
                });
            }
            ArduinoOTA.begin();

            if (!LittleFS.begin(false)) printf("LittleFS mount failed\r\n"); // for /fs/..., DALHAL does not read it here

            DALHAL::WebSocketAPI::setup(/*failsafeMode*/ true); // starts the HttpServer (port 80, /reset)
            FS_Http::setup();
            printf("\r\nFailsafe HTTP server started\r\n");

            const unsigned long start = millis();
            while (true) {
                Network::LoopFailsafe();
                ArduinoOTA.handle();
                HeartbeatLed::task();
                execPendingCommands();

                if (millis() - start >= FAILSAFE_TIMEOUT_MS) {
                    printf("\r\n======================================\r\n");
                    printf("  FAILSAFE TIMEOUT REACHED (10 MIN)\r\n");
                    printf("  Restarting device...\r\n");
                    printf("======================================\r\n\r\n");
                    Platform::Restart();
                }
                vTaskDelay(1);
            }
        }

        void MountFS() {
            if (!LittleFS.begin(false)) {
                printf("LittleFS mount failed, upload the filesystem image (data/ folder)\r\n");
            }
        }

        void RegisterWebRoutes() {
            HttpServer::Start(); // HttpServer::On() needs a running server; Start() keeps a running one
            FS_Http::setup();
        }

        void OnNetworkUp() {
            FS_Http::setup(); // the server keeps running over network down/up, adding the routes again is a no-op
        }

    }
}

#endif
