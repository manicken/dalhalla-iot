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

// The recovery updater of the Teensy 4.1 (README.md): network (DHCP, mDNS <name>.local), the HTTP server
// (tr_http.cpp) and the LED (pin 13 blinks fast: the updater runs).

#include <Arduino.h>
#include <QNEthernet.h>
#include "teensy_boot_layout.h"
#include "tr_recovery.h"
#include "tr_http.h"

using namespace qindesign::network;

// an updater must contain it (TbFlashWriter checks it when DALHAL writes the updater area)
extern "C" __attribute__((used)) const char DALHAL_RECOVERY_ID[] = TB_UPDATER_ID;
// version + build date/time, read by DALHAL out of the updater area (its system info)
extern "C" __attribute__((used)) const char DALHAL_RECOVERY_DESC[] = TB_UPDATER_DESC TR_VERSION "|" __DATE__ "|" __TIME__;

namespace Recovery {

    static Reason reason = Reason::Manual;
    static char hostname[24];
    static uint32_t lastActivityMs = 0;
    static uint32_t rebootAtMs = 0;

    // back to the app when it asked for the updater and no upload came (a valid app, nothing to do here)
    constexpr uint32_t IDLE_BACK_TO_APP_MS = 10u * 60u * 1000u;

    Reason Why() { return reason; }
    const char* Hostname() { return hostname; }
    bool AppValid() { return tb_image_entry(TB_APP_OFF, TB_APP_SIZE) != 0; }
    void Activity() { lastActivityMs = millis(); }

    void RebootLater(uint32_t ms) { rebootAtMs = millis() + ms; if (rebootAtMs == 0) rebootAtMs = 1; }

    const char* ReasonText() {
        switch (reason) {
            case Reason::Requested: return "requested by the app (update)";
            case Reason::AppFailed: return "the new app did not confirm itself (restarted without network)";
            case Reason::NoApp: return "no valid app";
            default: return "started without a request";
        }
    }

    static void setupReason() {
        const uint32_t v = tb_read();
        const uint32_t state = tb_state(v);
        if (!AppValid()) reason = Reason::NoApp;
        else if (state == TB_FAILED) reason = Reason::AppFailed;   // stays FAILED: a restart comes back here
        else if (state == TB_REQ) reason = Reason::Requested;
        else reason = Reason::Manual;
        // a request is used once: a restart without an upload goes back to the app
        if (state == TB_REQ) tb_write(tb_make(TB_NONE, 0));
    }

    static void restart() {
        Serial.println(F("[recovery] restart"));
        Serial.flush();
        delay(20);
        SCB_AIRCR = 0x05FA0004;
        while (true) {}
    }
}

void setup() {
    Serial.begin(115200);
    pinMode(LED_BUILTIN, OUTPUT);
    Recovery::setupReason();

    uint8_t mac[6];
    Ethernet.macAddress(mac);
    snprintf(Recovery::hostname, sizeof(Recovery::hostname), "dalhal-%02x%02x%02x", mac[3], mac[4], mac[5]);
    Ethernet.setHostname(Recovery::hostname);
    Ethernet.begin(); // DHCP
    if (MDNS.begin(Recovery::hostname)) MDNS.addService("_http", "_tcp", 80);
    Http::Begin();
    Recovery::Activity();

    delay(200);
    Serial.printf("[recovery] DALHAL recovery updater (%s), %s, app: %s\r\n", TB_BOARD, Recovery::ReasonText(),
                  Recovery::AppValid() ? "valid" : "none");
}

void loop() {
    Http::Poll();

    // pin 13: short flash every 500 ms
    digitalWriteFast(LED_BUILTIN, (millis() % 500) < 60 ? HIGH : LOW);

    if (Recovery::rebootAtMs != 0 && (int32_t)(millis() - Recovery::rebootAtMs) >= 0) Recovery::restart();
    if (Recovery::Why() == Recovery::Reason::Requested && Recovery::AppValid() &&
        millis() - Recovery::lastActivityMs > Recovery::IDLE_BACK_TO_APP_MS) {
        Serial.println(F("[recovery] no upload came, back to the app"));
        Recovery::restart();
    }
    static bool ipShown = false;
    if (!ipShown && Ethernet.localIP() != INADDR_NONE) {
        ipShown = true;
        Serial.print(F("[recovery] http://"));
        Serial.print(Ethernet.localIP());
        Serial.printf("/  (%s.local)\r\n", Recovery::hostname);
    }
}
