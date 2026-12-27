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

/*
  Teensy 4: ArduinoOTA the way DALHAL uses it (App.cpp, System.cpp failsafe loop), over HTTP instead of espota,
  with the recovery updater (targets/teensy-recovery/README.md): DALHAL does not write its own firmware.
    POST /update                  (any body, also empty): restarts into the recovery updater (answer 503), which
                                  takes the firmware.hex on its own POST /update (tools/teensy_http_upload.py
                                  does both steps: pio run -e teensy41 -t upload --upload-port <ip>)
    POST /update?target=recovery  the body is the recovery.hex of targets/teensy-recovery: written into the
                                  updater area (DALHAL runs from the app area and keeps running)
  handle() also runs the polled web server and Ticker (ports/teensy), the loops call it every pass.
*/

#include <Arduino.h>
#include <functional>

typedef enum {
    OTA_AUTH_ERROR,
    OTA_BEGIN_ERROR,
    OTA_CONNECT_ERROR,
    OTA_RECEIVE_ERROR,
    OTA_END_ERROR
} ota_error_t;

#define U_FLASH 0
#define U_FS    100

class ArduinoOTAClass {
public:
    typedef std::function<void(void)> THandlerFunction;
    typedef std::function<void(ota_error_t)> THandlerFunction_Error;
    typedef std::function<void(unsigned int, unsigned int)> THandlerFunction_Progress;

    ArduinoOTAClass& onStart(THandlerFunction fn) { _start = fn; return *this; }
    ArduinoOTAClass& onEnd(THandlerFunction fn) { _end = fn; return *this; }
    ArduinoOTAClass& onError(THandlerFunction_Error fn) { _error = fn; return *this; }
    ArduinoOTAClass& onProgress(THandlerFunction_Progress fn) { _progress = fn; return *this; }
    ArduinoOTAClass& setHostname(const char*) { return *this; }
    ArduinoOTAClass& setPassword(const char*) { return *this; }
    int getCommand() const { return U_FLASH; }

    /** registers POST /update on the port 80 server (once, later calls do nothing) */
    void begin();
    void end() {}
    /** polls the web server and the Ticker, and does the flash copy after a complete upload */
    void handle();

    // used by the /update route
    THandlerFunction _start, _end;
    THandlerFunction_Error _error;
    THandlerFunction_Progress _progress;
private:
    bool _begun = false;
};

extern ArduinoOTAClass ArduinoOTA;
