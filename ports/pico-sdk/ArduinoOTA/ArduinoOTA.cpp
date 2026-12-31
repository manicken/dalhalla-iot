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

#include "ArduinoOTA.h"
#include <ESPAsyncWebServer.h>  // ports/teensy (polled, on PicoTcp)
#include <Ticker.h>             // ports/teensy
#include <PicoNet.h>
#include <System/HttpServer.h>

ArduinoOTAClass ArduinoOTA;

void ArduinoOTAClass::begin() {
    if (_begun) return;
    _begun = true;
    HttpServer::Get().on("/update", HTTP_POST, [](AsyncWebServerRequest* req) {
        req->send(501, "text/plain", "no network update on the Pico yet (comes with the recovery updater): write the"
                  " firmware over USB (hold BOOTSEL at power on and copy dalhal_pico.uf2, or picotool load -f)\n");
    });
}

void ArduinoOTAClass::handle() {
    PicoNet::Poll();
    AsyncWebServer::PollAll();
    Ticker::PollAll();
}
