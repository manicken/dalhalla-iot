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

#include "NTP.h"
#include <string.h>
#include <stdlib.h>
#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_ESPIDF)
#include <cstdio>
#include <cstdlib>
#include "esp_sntp.h"
#elif defined(DALHAL_PLATFORM_TEENSY4)
#include <Arduino.h>
#include <QNEthernet.h>
#include <Ticker.h>     // ports/teensy: polled from the main loop (ArduinoOTA.handle)
#elif defined(DALHAL_BACKEND_PICOSDK)
#include <Arduino.h>
#include "lwip/apps/sntp.h" // the time is set by SNTP_SET_SYSTEM_TIME_US (ports/pico-sdk/PicoNet/lwipopts.h)
#endif

namespace NTP {

    time_t now;

    // static: esp_sntp keeps the server name pointers
    static char tzBuf[64] = NTP_DEFAULT_TZ;
    static char serverBuf[2][64] = {"pool.ntp.org", "time.nist.gov"};
    static uint32_t refreshSec = 86400;

    static void ApplyTZ() {
#if defined(_WIN32)
        _putenv_s("TZ", tzBuf); // MinGW has no setenv (pc_sim)
#else
        setenv("TZ", tzBuf, 1);
#endif
        tzset();
    }

    static void CopyStr(char* dst, size_t size, const char* src) {
        if (src == nullptr) return;
        strncpy(dst, src, size - 1);
        dst[size - 1] = '\0';
    }

    void Configure(const char* tz, const char* server1, const char* server2, uint32_t refresh) {
        if (tz != nullptr && tz[0] != '\0') {
            CopyStr(tzBuf, sizeof(tzBuf), tz);
        }
        ApplyTZ(); // at once: local time is right also before the first sync
        if (server1 != nullptr && server1[0] != '\0') CopyStr(serverBuf[0], sizeof(serverBuf[0]), server1);
        if (server2 != nullptr && server2[0] != '\0') CopyStr(serverBuf[1], sizeof(serverBuf[1]), server2);
        refreshSec = (refresh < 15) ? 15 : refresh; // the SNTP minimum
    }

    const char* TimeZone() { return tzBuf; }
    const char* Server(int index) { return serverBuf[index & 1]; }
    uint32_t RefreshSec() { return refreshSec; }

#if defined(DALHAL_BACKEND_ESPIDF)
    /** what arduino-esp32 configTzTime(tz, server1, server2) does, on plain ESP-IDF, plus the sync interval */
    static void ConfigTime() {
        ApplyTZ();

        if (esp_sntp_enabled()) esp_sntp_stop();
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, serverBuf[0]);
        esp_sntp_setservername(1, serverBuf[1]);
        esp_sntp_set_sync_interval(refreshSec * 1000UL); // synced again while running, so the clock does not drift
        esp_sntp_init();
    }
#elif defined(DALHAL_PLATFORM_TEENSY4)
    /*
      Teensy: no SNTP in the core, a small client here (RFC 4330, one request, the answer's transmit time). The
      time goes to the RTC of the i.MX RT (time() reads it; with a coin cell on VBAT it also runs while off).
      Polled once per second by a Ticker, never blocks: a request, up to 3 s for the answer, else the other server;
      synced again every refreshSec, after a failure in 60 s (at once while there is no valid time).
    */
    namespace Sntp {
        static qindesign::network::EthernetUDP udp;
        static Ticker ticker;
        static bool started = false;
        static bool pending = false;
        static uint8_t server = 0;          // index in serverBuf
        static uint32_t sentAt = 0;         // millis() of the request
        static uint32_t nextAt = 0;         // millis() of the next request
        static constexpr uint32_t NTP_UNIX_OFFSET = 2208988800UL; // 1900 -> 1970

        static void Send() {
            while (udp.parsePacket() > 0) {} // old answers
            uint8_t pkt[48] = {};
            pkt[0] = 0x23; // LI 0, version 4, mode 3 (client)
            if (udp.beginPacket(serverBuf[server], 123) && udp.write(pkt, sizeof(pkt)) == sizeof(pkt) && udp.endPacket()) {
                pending = true;
                sentAt = millis();
            } else {
                server ^= 1;               // e.g. DNS failed: the other server next time
                nextAt = millis() + 5000;
            }
        }

        static bool Receive() {
            if (udp.parsePacket() < 48) return false;
            uint8_t pkt[48];
            if (udp.read(pkt, sizeof(pkt)) != (int)sizeof(pkt)) return false;
            const uint8_t mode = pkt[0] & 0x07;
            const uint8_t stratum = pkt[1];
            if (mode != 4 || stratum == 0 || stratum > 15) return false; // not a server answer, or kiss-of-death
            const uint32_t secs = ((uint32_t)pkt[40] << 24) | ((uint32_t)pkt[41] << 16) | ((uint32_t)pkt[42] << 8) | pkt[43];
            if (secs < NTP_UNIX_OFFSET) return false;
            rtc_set(secs - NTP_UNIX_OFFSET);
            return true;
        }

        static void Poll() {
            if (!started) return;
            const uint32_t ms = millis();
            if (pending) {
                if (Receive()) {
                    pending = false;
                    nextAt = ms + refreshSec * 1000UL;
                } else if (ms - sentAt > 3000) {
                    pending = false;
                    server ^= 1;
                    // no valid time yet: the other server at once, else in a minute
                    nextAt = ms + (time(nullptr) < (time_t)1609459200 ? 0UL : 60000UL);
                }
                return;
            }
            if ((int32_t)(ms - nextAt) >= 0) Send();
        }

        static void Start() {
            if (!started) {
                udp.begin(0); // any local port
                ticker.attach_ms(1000, Poll);
                started = true;
            }
            pending = false;
            server = 0;
            nextAt = millis(); // a request at once (also after the network came back)
            Poll();
        }
    }
#endif

    void NTPConnect() {
#if defined(DEBUG_UART)
        DEBUG_UART.print(F("Setting time using SNTP  "));
#endif
#if defined(DALHAL_BACKEND_ESPIDF)
        ConfigTime();
#elif defined(ESP32)
        configTzTime(tzBuf, serverBuf[0], serverBuf[1]);
#elif defined(ESP8266)
        configTime(tzBuf, serverBuf[0], serverBuf[1]);
#elif defined(DALHAL_PLATFORM_TEENSY4)
        ApplyTZ();
        Sntp::Start();
#elif defined(DALHAL_BACKEND_PICOSDK)
        // lwIP's SNTP client (polled with the network, its sync interval is SNTP_UPDATE_DELAY of lwipopts.h, 24 h)
        ApplyTZ();
        if (sntp_enabled()) sntp_stop();
        sntp_setoperatingmode(SNTP_OPMODE_POLL);
        sntp_setservername(0, serverBuf[0]);
        sntp_setservername(1, serverBuf[1]);
        sntp_init();
#endif


        const unsigned long ntpTimeout = 30000; // 30 seconds max wait
        unsigned long start = millis();
        time_t now = time(nullptr);
        time_t nowish = 1609459200; // e.g., Jan 1 2021, safe threshold

        while (now < nowish) {
            if (millis() - start > ntpTimeout) {
#if defined(DEBUG_UART)
                DEBUG_UART.println(F("\nNTP timeout, continuing without valid time"));
#endif
                break;
            }
            delay(500);
#if defined(DALHAL_PLATFORM_TEENSY4)
            Sntp::Poll(); // the Ticker is not polled during this wait
#endif
#if defined(DEBUG_UART)
            DEBUG_UART.print('.');
#endif
            now = time(nullptr);
        }
#if defined(DEBUG_UART)
        if (now >= nowish) {
            DEBUG_UART.println(F("[OK]"));
            struct tm* timeinfo = localtime(&now);
            DEBUG_UART.print(F("Current time: "));
            DEBUG_UART.println(asctime(timeinfo));
        } else {
            DEBUG_UART.println(F("[NO VALID TIME]"));
        }
#endif
    }

}