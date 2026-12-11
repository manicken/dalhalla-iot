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

#include "DALHAL_SchedMonthly.h"
#include <DALHAL/Devices/Scheduler/DALHAL_SchedulerItem_FunctionTable.h>

namespace DALHAL {

    uint32_t SchedMonthly::Next(uint32_t now) {
        struct tm base;
        Time::ToLocal(now, base);
        for (int k = 0; k < 13; k++) { // the first month that has day D and is not passed (<= 2 steps for D 31)
            int monthIndex = base.tm_mon + k;
            int year = base.tm_year + monthIndex / 12;
            int month0 = monthIndex % 12;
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
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> SchedMonthly::writeValueFunctions[] = {
        DALHAL_SCHED_WRITE_ENABLE, DALHAL_SCHED_W_DAY, DALHAL_SCHED_W_HOUR, DALHAL_SCHED_W_MINUTE, DALHAL_SCHED_W_SECOND,
    };
    DALHAL_SCHED_FUNCTION_TABLE(SchedMonthly)

}
