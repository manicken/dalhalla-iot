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

#include "DALHAL_SchedCalendar.h"
#include <DALHAL/Devices/Scheduler/DALHAL_SchedulerItem_JSON_Schema.h>
#include <DALHAL/Core/Types/DALHAL_OperationResult.h>

namespace DALHAL {

    void SchedCalendar::PrintTo(StringBuilderStreamer& sbs) {
        PrintCommon(sbs);
        if (Y != Unused) { sbs.write_json_value_separator(); sbs.write_jsonNumber(F("Y"), (uint32_t)(Y + 2000)); }
        if (M != Unused) { sbs.write_json_value_separator(); sbs.write_jsonNumber(F("M"), (uint32_t)M); }
        if (D != Unused) { sbs.write_json_value_separator(); sbs.write_jsonNumber(F("D"), (uint32_t)D); }
        if (dow != Unused) {
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("dow"));
            sbs.write_json_array_begin();
            bool first = true;
            for (uint8_t i = 0; i < 7; i++) {
                if ((dow & (1u << i)) == 0) continue;
                if (!first) sbs.write_json_value_separator();
                first = false;
                sbs.write_jsonQuoted(JsonSchema::SchedulerItem::dowNames[i]);
            }
            sbs.write_json_array_end();
        }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("h"), (uint32_t)h);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("m"), (uint32_t)m);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("s"), (uint32_t)s);
    }

    /** writes one calendar field (range checked), then the next due time from now */
    static HALOperationResult WriteCalendarField(Device* device, const HALValue& val, uint8_t& field, uint32_t min, uint32_t max, uint32_t offset) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        uint32_t v = val.toUInt();
        if (v < min || v > max) return HALOperationResult::WriteValueOutOfRange;
        field = (uint8_t)(v - offset);
        static_cast<SchedulerItem*>(device)->Reschedule();
        return HALOperationResult::Success;
    }

    HALOperationResult SchedCalendar::write_h(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->h, 0, 23, 0); }
    HALOperationResult SchedCalendar::write_m(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->m, 0, 59, 0); }
    HALOperationResult SchedCalendar::write_s(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->s, 0, 59, 0); }
    HALOperationResult SchedCalendar::write_dow(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->dow, 1, 127, 0); }
    HALOperationResult SchedCalendar::write_D(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->D, 1, 31, 0); }
    HALOperationResult SchedCalendar::write_M(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->M, 1, 12, 0); }
    HALOperationResult SchedCalendar::write_Y(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->Y, 2024, 2105, 2000); }

}
