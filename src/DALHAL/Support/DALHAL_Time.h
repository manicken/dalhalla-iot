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
  The time service (docs/SCHEDULER.md, "Time service"), used by the scheduler and anything else that needs time.
  - Uptime(): seconds since boot, always valid (from millis(), wrap safe as long as it is called at least
    once per 49 days, Time::loop() does it)
  - IsValid(): the system clock has been set (NTP or later an RTC), latched by Time::loop()
  - Now(): epoch seconds (UTC), meaningful only when valid. Local time only when broken down (ToLocal/FromLocal),
    using the TZ set by the NTP system item (POSIX TZ string, with DST)
  - StartEpoch(): where the window of missed due times starts after boot: the last run of the previous
    run (kept in RTC memory on ESP32, survives a soft reset but not a power loss) or else the boot time
*/

#pragma once

#include <stdint.h>
#include <time.h>

namespace DALHAL {

    namespace Time {

        /** a time that never comes */
        constexpr uint32_t Never = UINT32_MAX;
        /** a clock before this is not set (2023-11-14) */
        constexpr uint32_t ValidEpochMin = 1700000000UL;

        /** seconds since boot */
        uint32_t Uptime();
        /** the system clock is set */
        bool IsValid();
        /** epoch seconds UTC (0 when not valid) */
        uint32_t Now();
        /** the epoch of the boot (Now() - Uptime()), 0 when not valid */
        uint32_t BootEpoch();
        /** the start of the window for missed due times after boot (see the header) */
        uint32_t StartEpoch();
        /** counts the times the clock was moved backwards (more than 2 s) while valid */
        uint32_t BackJumpCount();

        /** called by DALHAL::begin when the first config load is done, a later load is a reload */
        void MarkBootConfigLoaded();
        bool BootConfigLoaded();

        /** call often (DALHAL::loop) */
        void loop();

        /** local time of an epoch (TZ applied) */
        void ToLocal(uint32_t epoch, struct tm& out);
        /** the epoch of a local time (tm_isdst is set to -1 so DST is found), out of range fields are normalized */
        uint32_t FromLocal(struct tm& local);
        /** days in a month, year as full year, month 0-11 */
        uint8_t DaysInMonth(int year, int month0);
        /** "YYYY-MM-DD hh:mm:ss" local time, buf at least 20 chars */
        void FormatLocal(uint32_t epoch, char* buf);
    }

}
