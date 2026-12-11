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

#include "DALHAL_SchedWeekly.h"
#include <DALHAL/Devices/Scheduler/DALHAL_SchedulerItem_FunctionTable.h>

namespace DALHAL {

    uint32_t SchedWeekly::Next(uint32_t now) {
        struct tm base;
        Time::ToLocal(now, base);
        for (int add = 0; add < 15; add++) { // the first day of the mask that is not passed (today, up to two weeks for DST)
            int wday = (base.tm_wday + add) % 7;
            if ((dow & (1u << wday)) == 0) continue;
            struct tm t = base;
            t.tm_mday += add;
            SetTimeOfDay(t);
            uint32_t e = Time::FromLocal(t);
            if (e != Time::Never && e > now) return e;
        }
        return Time::Never;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> SchedWeekly::writeValueFunctions[] = {
        DALHAL_SCHED_WRITE_ENABLE, DALHAL_SCHED_W_DOW, DALHAL_SCHED_W_HOUR, DALHAL_SCHED_W_MINUTE, DALHAL_SCHED_W_SECOND,
    };
    DALHAL_SCHED_FUNCTION_TABLE(SchedWeekly)

}
