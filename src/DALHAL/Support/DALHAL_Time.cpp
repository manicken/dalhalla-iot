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

#include "DALHAL_Time.h"
#include <Arduino.h> // millis()
#include <stdio.h>

#if defined(ESP32)
#include <esp_attr.h> // RTC_NOINIT_ATTR
#endif

namespace DALHAL {

    namespace Time {

        // the last run, kept over a soft reset (crash, watchdog, OTA, restart) on ESP32, not over a power loss
        constexpr uint32_t RTC_MAGIC = 0x5C4ED001;
#if defined(ESP32)
        RTC_NOINIT_ATTR static uint32_t rtcMagic;
        RTC_NOINIT_ATTR static uint32_t rtcLastRun;
#else
        static uint32_t rtcMagic = 0;
        static uint32_t rtcLastRun = 0;
#endif

        static uint32_t lastMs = 0;
        static uint64_t uptimeMs = 0;

        static bool valid = false;
        static uint32_t bootEpoch = 0;
        static uint32_t startEpoch = 0;
        static uint32_t lastNow = 0;
        static uint32_t backJumps = 0;
        static bool bootConfigLoaded = false;

        uint32_t Uptime() {
            uint32_t ms = millis();
            uptimeMs += (uint32_t)(ms - lastMs); // wrap safe
            lastMs = ms;
            return (uint32_t)(uptimeMs / 1000);
        }

        bool IsValid() { return valid; }

        uint32_t Now() {
            if (!valid) return 0;
            return (uint32_t)time(nullptr);
        }

        uint32_t BootEpoch() { return valid ? bootEpoch : 0; }
        uint32_t StartEpoch() { return valid ? startEpoch : 0; }
        uint32_t BackJumpCount() { return backJumps; }

        void MarkBootConfigLoaded() { bootConfigLoaded = true; }
        bool BootConfigLoaded() { return bootConfigLoaded; }

        void loop() {
            uint32_t up = Uptime();
            uint32_t now = (uint32_t)time(nullptr);
            if (now < ValidEpochMin) return; // not set (yet), or set back to before 2023 (ignored)

            if (!valid) {
                valid = true;
                bootEpoch = now - up;
                // the window starts at the last run of the previous run when it is known (a soft reset),
                // else at the boot (after a power loss, due times while the device was off do not fire)
                if (rtcMagic == RTC_MAGIC && rtcLastRun >= ValidEpochMin && rtcLastRun < bootEpoch) {
                    startEpoch = rtcLastRun;
                } else {
                    startEpoch = bootEpoch;
                }
                lastNow = now;
            } else if (now + 2 < lastNow) {
                backJumps++; // the scheduler computes its next times again
                bootEpoch = now - up;
            }
            lastNow = now;
            rtcLastRun = now;
            rtcMagic = RTC_MAGIC;
        }

        void ToLocal(uint32_t epoch, struct tm& out) {
            time_t t = (time_t)epoch;
#if defined(_WIN32)
            struct tm* p = localtime(&t); // MinGW has no localtime_r
            if (p != nullptr) out = *p;
#else
            localtime_r(&t, &out);
#endif
        }

        uint32_t FromLocal(struct tm& local) {
            local.tm_isdst = -1;
            time_t t = mktime(&local);
            if (t < 0) return Never;
            return (uint32_t)t;
        }

        uint8_t DaysInMonth(int year, int month0) {
            static const uint8_t days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
            if (month0 == 1) {
                bool leap = ((year % 4) == 0 && (year % 100) != 0) || ((year % 400) == 0);
                return leap ? 29 : 28;
            }
            return days[month0 % 12];
        }

        void FormatLocal(uint32_t epoch, char* buf) {
            struct tm t;
            ToLocal(epoch, t);
            // unsigned + modulo so the compiler can prove the result fits in 20 bytes (-Werror=format-truncation)
            snprintf(buf, 20, "%04u-%02u-%02u %02u:%02u:%02u",
                (unsigned)(t.tm_year + 1900) % 10000u, (unsigned)(t.tm_mon + 1) % 100u, (unsigned)t.tm_mday % 100u,
                (unsigned)t.tm_hour % 100u, (unsigned)t.tm_min % 100u, (unsigned)t.tm_sec % 100u);
        }
    }

}
