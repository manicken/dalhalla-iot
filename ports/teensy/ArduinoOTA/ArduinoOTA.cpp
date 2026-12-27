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
#include <string.h>
#include <ESPAsyncWebServer.h>  // ports/teensy
#include <Ticker.h>             // ports/teensy
#include <LittleFS.h>           // DALHAL_TEENSY_FS_BYTES
#include <System/HttpServer.h>
#include "teensy_boot_layout.h" // targets/teensy-recovery/shared (include dir set by tools/pio_teensy.py)
#include "tb_flashwriter.h"

ArduinoOTAClass ArduinoOTA;

// in every DALHAL Teensy firmware: the updater only takes an image with it (one that can take the next update)
extern "C" __attribute__((used)) const char DALHAL_OTA_ID[] = TB_APP_ID;

#if defined(ARDUINO_TEENSY41)
static_assert(TB_APP_END == 0x7C0000u - DALHAL_TEENSY_FS_BYTES, "teensy_boot_layout.h: TB_APP_END must be the start of LittleFS");
#endif

namespace {

    enum class Mode { None, Updater, RecoveryImage };
    Mode mode = Mode::None;
    uint32_t restartAt = 0;      // millis() of the restart (after the answer was sent), 0 = none

    bool updaterValid() { return tb_image_entry(TB_UPDATER_OFF, TB_UPDATER_SIZE) != 0; }

    void onBody(AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
        if (index == 0) {
            const AsyncWebParameter* t = req->getParam("target");
            if (t != nullptr && t->value() == "recovery") {
                mode = Mode::RecoveryImage;
                Serial.printf("[OTA] recovery updater image: %u bytes HEX\r\n", (unsigned)total);
                TbFlashWriter::Begin(TB_UPDATER_OFF, TB_UPDATER_SIZE, TB_UPDATER_ID);
                if (ArduinoOTA._start) ArduinoOTA._start();
            } else {
                mode = Mode::Updater; // the firmware goes to the updater: the body here is not used
            }
        }
        if (mode == Mode::RecoveryImage) {
            TbFlashWriter::Feed(data, len);
            if (ArduinoOTA._progress && total > 0) ArduinoOTA._progress((unsigned)(index + len), (unsigned)total);
        }
    }

    void onRequest(AsyncWebServerRequest* req) {
        const AsyncWebParameter* t = req->getParam("target");
        const bool recoveryImage = (mode == Mode::RecoveryImage) || (t != nullptr && t->value() == "recovery");
        mode = Mode::None;
        if (recoveryImage) {
            if (!TbFlashWriter::Active() && !TbFlashWriter::Failed()) {
                req->send(400, "text/plain", "POST the recovery.hex of targets/teensy-recovery as the body\n");
                return;
            }
            if (!TbFlashWriter::End()) {
                Serial.printf("[OTA] recovery updater image failed: %s\r\n", TbFlashWriter::Error());
                if (ArduinoOTA._error) ArduinoOTA._error(OTA_RECEIVE_ERROR);
                req->send(400, "text/plain", String("recovery updater image failed: ") + TbFlashWriter::Error() +
                          " (the updater area is empty now: send a valid recovery.hex before the next firmware update)\n");
                return;
            }
            char text[160];
            snprintf(text, sizeof(text), "OK recovery updater written, %u bytes (flash erase+write %u ms), DALHAL keeps running\n",
                     (unsigned)TbFlashWriter::ImageBytes(), (unsigned)(TbFlashWriter::FlashMicros() / 1000));
            Serial.print(F("[OTA] ")); Serial.print(text);
            if (ArduinoOTA._end) ArduinoOTA._end();
            req->send(200, "text/plain", text);
            return;
        }
        // a firmware: the recovery updater receives it
        if (!updaterValid()) {
            req->send(500, "text/plain", "no valid recovery updater on this device: write it first (POST /update?target=recovery"
                      " with targets/teensy-recovery recovery.hex) or upload firmware_full.hex over USB\n");
            return;
        }
        tb_write(tb_make(TB_REQ, 0));
        Serial.println(F("[OTA] restarting into the recovery updater"));
        req->send(503, "text/plain", "DALHAL recovery: restarting into the recovery updater, POST the firmware to /update again"
                  " when GET /info answers {\"recovery\":...} (tools/teensy_http_upload.py does it)\n");
        restartAt = millis() + 300;
        if (restartAt == 0) restartAt = 1;
    }
}

void ArduinoOTAClass::begin() {
    if (_begun) return;
    _begun = true;
    HttpServer::Get().on("/update", HTTP_POST, onRequest, nullptr, onBody);
    HttpServer::Get().setExclusiveBody("/update"); // read in one go (minutes otherwise, see the web server)
    // DALHAL_OTA_ID is used here, so the linker keeps it in the image (the updater looks for it)
    Serial.printf("[OTA] %s: POST /update: restart into the recovery updater (%s), /update?target=recovery: write the updater\r\n",
                  DALHAL_OTA_ID, updaterValid() ? "present" : "MISSING");
}

void ArduinoOTAClass::handle() {
    AsyncWebServer::PollAll();
    Ticker::PollAll();
    if (restartAt != 0 && (int32_t)(millis() - restartAt) >= 0) {
        restartAt = 0;
        if (_end) _end();
        Serial.flush();
        delay(20);
        SCB_AIRCR = 0x05FA0004; // restart: the boot selector starts the updater (TB_REQ)
        while (true) {}
    }
}
