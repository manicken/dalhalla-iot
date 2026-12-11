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

#include "DALHAL_SchedTimer.h"
#include <DALHAL/Devices/Scheduler/DALHAL_SchedulerItem_FunctionTable.h>
#include <DALHAL/Core/Types/DALHAL_OperationResult.h>

namespace DALHAL {

    uint32_t SchedTimer::Next(uint32_t now) {
        // saturate to Never instead of wrapping into the past (uptime seconds last about 136 years)
        if (every >= Time::Never - now) return Time::Never;
        return now + every;
    }

    void SchedTimer::PrintTo(StringBuilderStreamer& sbs) {
        PrintCommon(sbs);
        sbs.write_json_value_separator();
        sbs.write_jsonNumber(F("every"), every);
    }

    HALOperationResult SchedTimer::write_every(Device* device, const HALValue& val) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        uint32_t v = val.toUInt();
        if (v == 0) return HALOperationResult::WriteValueOutOfRange;
        SchedTimer& self = *static_cast<SchedTimer*>(device);
        self.every = v;
        self.Reschedule();
        return HALOperationResult::Success;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> SchedTimer::writeValueFunctions[] = {
        DALHAL_SCHED_WRITE_ENABLE,
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("every", write_every, "seconds, the next due time is then from now", FunctionValueType::_UInt_),
    };

    DALHAL_SCHED_FUNCTION_TABLE(SchedTimer)

}
