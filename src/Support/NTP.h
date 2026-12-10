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
    this is a NTP helper
*/


#include <time.h>
#include <Arduino.h>

#if defined(ESP8266)
    #define DEBUG_UART Serial1
#elif defined(ESP32)
    #define DEBUG_UART Serial
#endif

namespace NTP {
    /** the time zone when /sys/cfg.json has no NTP item (or no tz in it): a POSIX TZ string, a build flag can
        replace it (-D NTP_DEFAULT_TZ=\"UTC0\"). The default is central Europe with summer time. */
#ifndef NTP_DEFAULT_TZ
    #define NTP_DEFAULT_TZ "CET-1CEST,M3.5.0,M10.5.0/3"
#endif

    extern time_t now;

    /** the settings of the NTP item of /sys/cfg.json (the strings are copied); without it the defaults are used:
        NTP_DEFAULT_TZ, pool.ntp.org + time.nist.gov, a sync per day.
        tz: a POSIX TZ string, applied at once (local time is right also before the first sync)
        refreshSec: how often the clock is synced again while running (min 15) */
    void Configure(const char* tz, const char* server1, const char* server2, uint32_t refreshSec);
    /** the settings in use (for the sys cfg list) */
    const char* TimeZone();
    const char* Server(int index);
    uint32_t RefreshSec();

    void NTPConnect(void);
}
