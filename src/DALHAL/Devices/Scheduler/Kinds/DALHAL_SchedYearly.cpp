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

#include "DALHAL_SchedYearly.h"
#include <DALHAL/Devices/Scheduler/DALHAL_SchedulerItem_FunctionTable.h>

namespace DALHAL {

    uint32_t SchedYearly::Next(uint32_t now) {
        struct tm base;
        Time::ToLocal(now, base);
        for (int k = 0; k < 9; k++) { // the first year that has the day and is not passed (<= 8 years for Feb 29)
            int year = base.tm_year + k;
            int month0 = M - 1;
            if (D > Time::DaysInMonth(year + 1900, month0)) continue;
            struct tm t = {};
            t.tm_year = year; t.tm_mon = month0; t.tm_mday = D;
            SetTimeOfDay(t);
            uint32_t e = Time::FromLocal(t);
            if (e != Time::Never && e > now) return e;
        }
        return Time::Never;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> SchedYearly::writeValueFunctions[] = {
        DALHAL_SCHED_WRITE_ENABLE, DALHAL_SCHED_W_MONTH, DALHAL_SCHED_W_DAY, DALHAL_SCHED_W_HOUR, DALHAL_SCHED_W_MINUTE, DALHAL_SCHED_W_SECOND,
    };
    DALHAL_SCHED_FUNCTION_TABLE(SchedYearly)

}
