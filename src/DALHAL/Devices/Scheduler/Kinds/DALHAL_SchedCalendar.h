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

/** the base of the calendar kinds (daily, weekly, monthly, yearly, explicit): the fields h m s dow D M Y,
    a kind uses some of them (Unused otherwise) and has its own Next() */

#pragma once

#include <DALHAL/Devices/Scheduler/DALHAL_SchedulerItem.h>

namespace DALHAL {

    /** the calendar kinds share the fields, they differ in Next() (and in the fields they use, Unused otherwise) */
    class SchedCalendar : public SchedulerItem {
        friend struct JsonSchema::SchedulerItem::Extractors;
    public:
        SchedCalendar(const char* type) : SchedulerItem(type, TimeBase::Clock) {}
    protected:
        uint8_t h = 0, m = 0, s = 0;
        uint8_t dow = Unused;   // bit mask of the days, bit 0 = sunday (1-127)
        uint8_t D = Unused;     // 1-31
        uint8_t M = Unused;     // 1-12
        uint8_t Y = Unused;     // year - 2000
    public:
        void PrintTo(StringBuilderStreamer& sbs) override;
    protected:
        /** fills t with the time of day of this item */
        void SetTimeOfDay(struct tm& t) const { t.tm_hour = h; t.tm_min = m; t.tm_sec = s; }
    protected:
        static HALOperationResult write_h(Device* device, const HALValue& val);
        static HALOperationResult write_m(Device* device, const HALValue& val);
        static HALOperationResult write_s(Device* device, const HALValue& val);
        static HALOperationResult write_dow(Device* device, const HALValue& val);
        static HALOperationResult write_D(Device* device, const HALValue& val);
        static HALOperationResult write_M(Device* device, const HALValue& val);
        static HALOperationResult write_Y(Device* device, const HALValue& val);
    };

    // the write entries of the calendar fields, for the writeValueFunctions[] of the kinds;
    // the function names are matched without case, so m/M and s are named in full
#define DALHAL_SCHED_W_HOUR   DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("hour", SchedCalendar::write_h, "0-23 (field h)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_MINUTE DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("minute", SchedCalendar::write_m, "0-59 (field m)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_SECOND DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("second", SchedCalendar::write_s, "0-59 (field s)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_DOW    DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("days", SchedCalendar::write_dow, "bit mask 1-127, bit 0 = sunday ... bit 6 = saturday (field dow)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_DAY    DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("day", SchedCalendar::write_D, "1-31 (field D)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_MONTH  DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("month", SchedCalendar::write_M, "1-12 (field M)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_YEAR   DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("year", SchedCalendar::write_Y, "2024-2105 (field Y)", FunctionValueType::_UInt_)

}
