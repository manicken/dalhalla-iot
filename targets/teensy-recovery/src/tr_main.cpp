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
#include <SPI.h>            // the W5500 (the library finder sees the SPI library here)
#include <DalhalQnDriver.h> // ports/teensy/QNEthernetDriver: built-in Ethernet or W5500
#include "teensy_boot_layout.h"
#include "tb_wdog.h"
#include "tb_netcfg.h"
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
    static bool ledFree = true; // false: pin 13 is the SCK of the W5500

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

    /** the Ethernet hardware DALHAL copied (shared/tb_netcfg.h), as DALHAL's Network::EthNativeLink */
    static void beginEthernet() {
        tb_netcfg_t c;
        const bool fromApp = tb_netcfg_read(&c);
        if (c.kind == TB_NET_W5500) {
            if (c.sck >= 0) SPI.setSCK(c.sck);
            if (c.miso >= 0) SPI.setMISO(c.miso);
            if (c.mosi >= 0) SPI.setMOSI(c.mosi);
            DalhalQnDriver::Select(DalhalQnDriver::Kind::W5500);
            // polled, also when DALHAL uses the INT pin: with INT the updater lost the first TCP window of an
            // upload (2026-12-28, the cause not found; DALHAL's own receive with INT works), polled is ~2.8 s
            DalhalQnDriver::SetW5500Irq(-1);
            if (c.rst >= 0) {
                pinMode(c.rst, OUTPUT);
                digitalWrite(c.rst, LOW);
                delay(1);
                digitalWrite(c.rst, HIGH);
                delay(2);
            }
            Ethernet.init(c.cs);
        } // else automatic: the built-in one when its PHY answers, else a W5500 on CS 10
        const bool started = Ethernet.begin(); // DHCP
        const bool isW5500 = strcmp(DalhalQnDriver::Active(), "W5500") == 0;
        if (isW5500 && (c.sck < 0 ? 13 : c.sck) == LED_BUILTIN) ledFree = false;
        Serial.printf("[recovery] Ethernet: %s%s (%s)\r\n", started ? "" : "ERROR: none answers, tried ",
                      c.kind == TB_NET_W5500 ? "W5500 of the app" : "automatic", fromApp ? "setting of the app" : "no setting of the app");
        if (started) Serial.printf("[recovery] Ethernet hardware: %s%s%s\r\n", DalhalQnDriver::Active(),
                                   DalhalQnDriver::Why()[0] ? ", " : "", DalhalQnDriver::Why());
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
    tb_wdog_start(16); // a hung updater resets (and comes back here), fed in loop and the upload
    Recovery::setupReason();

    uint8_t mac[6];
    Ethernet.macAddress(mac);
    snprintf(Recovery::hostname, sizeof(Recovery::hostname), "dalhal-%02x%02x%02x", mac[3], mac[4], mac[5]);
    Ethernet.setHostname(Recovery::hostname);
    Recovery::beginEthernet();
    if (!Recovery::ledFree) Serial.println(F("[recovery] LED off: pin 13 is the SCK of the W5500"));
    if (Recovery::ledFree) pinMode(LED_BUILTIN, OUTPUT); // after the Ethernet: pin 13 may be the SCK of the W5500
    if (MDNS.begin(Recovery::hostname)) MDNS.addService("_http", "_tcp", 80);
    Http::Begin();
    Recovery::Activity();

    delay(200);
    Serial.printf("[recovery] DALHAL recovery updater (%s), %s, app: %s\r\n", TB_BOARD, Recovery::ReasonText(),
                  Recovery::AppValid() ? "valid" : "none");
}

void loop() {
    tb_wdog_feed();
    Http::Poll();

    // pin 13: short flash every 500 ms (not when it is the SCK of the W5500)
    if (Recovery::ledFree) digitalWriteFast(LED_BUILTIN, (millis() % 500) < 60 ? HIGH : LOW);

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
