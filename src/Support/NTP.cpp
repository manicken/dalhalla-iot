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