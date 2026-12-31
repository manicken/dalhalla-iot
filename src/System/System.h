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

#define DALHAL_SYSTEM_H_

//#include <ESPAsyncWebServer.h>

#define MAIN_URLS_FORMAT_LITTLE_FS      "/formatLittleFs"



#if defined(ESP8266)
#define LITTLEFS_BEGIN_FUNC_CALL LittleFS.begin()
#elif defined(ESP32)
#define AUTOFORMAT_ON_FAIL true
#define LITTLEFS_BEGIN_FUNC_CALL LittleFS.begin(AUTOFORMAT_ON_FAIL, "/LittleFS", 10, "spiffs")
#elif defined(__IMXRT1062__)
#define LITTLEFS_BEGIN_FUNC_CALL LittleFS.begin() // ports/teensy/LittleFS (formats an empty area itself)
#elif defined(DALHAL_PICO_SDK)
#define LITTLEFS_BEGIN_FUNC_CALL LittleFS.begin(true) // ports/pico-sdk/LittleFS: an empty area is formatted
#endif


class AsyncWebServer;

namespace System {

    void Setup();

    void failsafeLoop();

    void EnterRecoveryMode();
    //void CheckIfRecoveryModeAndStart();

    void initWebServerHandlers(AsyncWebServer& webserver);

}