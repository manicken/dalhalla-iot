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

/**
  DALHAL recovery updater (factory partition). It runs when
    - DALHAL asked for it (system/update: boot partition = factory, restart),
    - the app partition has no valid image (new device, interrupted update, rollback of a broken app),
  and does only one thing: receive a new firmware (HTTP or espota) and write it to the app partition.
  Without an update for cfg.idleS seconds it boots the app again, when the app is valid.
*/

#include <cstdio>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_system.h"

#include "rc_version.h"
#include "rc_config.h"
#include "rc_net.h"
#include "rc_update.h"
#include "rc_http.h"
#include "rc_espota.h"
#include "rc_migrate.h"
#include "rc_serial.h"

using namespace Recovery;

extern "C" void app_main(void) {
    Migrate::Run(); // old two-OTA table: rewrites it and restarts, else returns at once
    const bool appValid = Update::AppValid();
    printf("\r\nDALHAL recovery %s, app: %s\r\n", RECOVERY_VERSION, appValid ? "valid" : "none/invalid");
    LoadConfig();
    if (!TakeUpdateRequest() && appValid) {
        // not asked for and the app is fine: an empty otadata (serial flashing) starts factory too
        printf("recovery: no update requested, starting the app\r\n");
        Update::BootAppLater(0);
        Update::Loop((uint32_t)(esp_timer_get_time() / 1000) + 1);
    }
    Net::Begin();
    Http::Begin();
    EspOta::Begin();
    Update::Touch();

    bool hadIP = false;
    while (true) {
        Net::Loop((uint32_t)(esp_timer_get_time() / 1000));
        EspOta::Loop(); // an espota transfer runs here (blocking)
        SerialCmd::Loop(); // WiFi settings over the serial port (InitialCfgGui)
        // the time after the transfer, and signed: HTTP uploads (httpd task) touch the activity at any moment,
        // an activity newer than "now" must not look like a very old one
        const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        Update::Loop(now);
        if (Net::HasIP() && !hadIP) printf("recovery: ready, http://<ip>/ or espota port 3232\r\n");
        hadIP = Net::HasIP();
        const int32_t idleMs = (int32_t)(now - Update::LastActivityMs());
        if (cfg.idleS != 0 && idleMs > (int32_t)(cfg.idleS * 1000u) && Update::AppValid()) {
            printf("recovery: no update for %lu s, back to the app\r\n", (unsigned long)cfg.idleS);
            Update::BootAppLater(0);
            Update::Touch(); // once
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
