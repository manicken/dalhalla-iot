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

#include "DALHAL_SchedulerItem.h"
#include "DALHAL_SchedulerItem_JSON_Schema.h"
#include "DALHAL_SchedulerRoot.h"
#include <DALHAL/Core/Types/DALHAL_OperationResult.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Support/ConvertHelper.h>

namespace DALHAL {

    // ---------------------------------------------------------------- base

    SchedulerItem::SchedulerItem(const char* type, TimeBase timeBase) : SchedulerItem_Reactive(type), timeBase(timeBase) {}

    SchedulerItem::~SchedulerItem() {
        if (action != nullptr) {
            delete action;
            action = nullptr;
        }
    }

    void SchedulerItem::SetNext(uint32_t next) {
        nextTrigger = next;
        if (next == Time::Never && state == SchedState::EnabledOnce) {
            state = SchedState::DisabledOnce; // a once item without a next time is done (an explicit time that passed)
#if HAS_REACTIVE_STATE_CHANGE(SCHEDULER_ITEM)
            triggerStateChange();
#endif
        }
        SchedulerRoot::MarkChanged();
    }

    void SchedulerItem::FireNow() {
#if HAS_REACTIVE_CUSTOM(SCHEDULER_ITEM)
        triggerTrigger();
#endif
        if (action == nullptr || action->ok == false) return;
        HALOperationResult res = action->hasValue ? action->write.WriteSimple(action->value) : action->exec.Exec();
        if (res != HALOperationResult::Success) {
            std::string msg = decodeUID(uid);
            char code[12];
            snprintf(code, sizeof(code), "%d", (int)res);
            msg += ": the action on "; msg += action->path; msg += " failed, HALOperationResult ";
            msg += code;
            GlobalLogger.Error(F("Scheduler "), msg.c_str());
        }
    }

    bool SchedulerItem::Fire(uint32_t now) {
        // a due time found later than maxLate after it passed is skipped (late is wrong for some jobs)
        bool fire = (maxLate == 0) || ((now - nextTrigger) <= maxLate);
        if (fire) FireNow();
        if (fire && state == SchedState::EnabledOnce) {
            state = SchedState::DisabledOnce;
            nextTrigger = Time::Never;
            SchedulerRoot::MarkChanged();
#if HAS_REACTIVE_STATE_CHANGE(SCHEDULER_ITEM)
            triggerStateChange();
#endif
            return true;
        }
        SetNext(Next(now)); // also several missed due times fire only once: the next one is after now
        return fire;
    }

    void SchedulerItem::StartAt(uint32_t from) {
        if (IsEnabled() == false) return;
        SetNext(Next(from));
    }

    void SchedulerItem::Reschedule() {
        if (IsEnabled() == false || BaseReady() == false) {
            // a clock item computes its next time when the time becomes valid (the root starts it)
            nextTrigger = Time::Never;
            SchedulerRoot::MarkChanged();
            return;
        }
        SetNext(Next(NowInBase()));
    }

    void SchedulerItem::SetEnable(bool enable) {
        if (enable) {
            if (state == SchedState::Disabled) state = SchedState::Enabled;
            else if (state == SchedState::DisabledOnce) state = SchedState::EnabledOnce;
            else return;
            Reschedule();
        } else {
            if (state == SchedState::Enabled) state = SchedState::Disabled;
            else if (state == SchedState::EnabledOnce) state = SchedState::DisabledOnce;
            else return;
            nextTrigger = Time::Never;
            SchedulerRoot::MarkChanged();
        }
#if HAS_REACTIVE_STATE_CHANGE(SCHEDULER_ITEM)
        triggerStateChange();
#endif
    }

    void SchedulerItem::BeginAction() {
        if (action == nullptr || action->path == nullptr) return;
        // a value is written, without one the target is executed
        action->ok = action->hasValue ? action->write.Set(action->path) : action->exec.Set(action->path);
        if (action->ok == false) {
            std::string msg = decodeUID(uid);
            msg += ": the target "; msg += action->path;
            msg += action->hasValue ? " can not be written (see above)" : " has no exec function (see above)";
            GlobalLogger.Error(F("Scheduler "), msg.c_str());
        }
    }

    const char* SchedulerItem::StateName() const {
        switch (state) {
            case SchedState::Disabled: return "disabled";
            case SchedState::DisabledOnce: return "disabledOnce";
            case SchedState::Enabled: return "enabled";
            case SchedState::EnabledOnce: return "enabledOnce";
        }
        return "?";
    }

    void SchedulerItem::PrintCommon(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        if (IsOnce()) {
            sbs.write_json_value_separator();
            sbs.write_jsonBool(F("once"), true);
        }
        if (maxLate != 0) {
            sbs.write_json_value_separator();
            sbs.write_jsonNumber(F("maxLate"), maxLate);
        }
        if (action != nullptr && action->path != nullptr) {
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("target"), action->path);
            if (action->hasValue) {
                sbs.write_json_value_separator();
                sbs.write_jsonNumber(F("value"), action->value);
            }
        }
    }

    void SchedulerItem::WriteStatus(StringBuilderStreamer& sbs) {
        PrintTo(sbs);
        sbs.write_json_value_separator();
        sbs.write_jsonString(F("state"), StateName());
        sbs.write_json_value_separator();
        uint32_t next = (nextTrigger == Time::Never) ? 0 : nextTrigger;
        sbs.write_jsonNumber(F("next"), next);
        if (timeBase == TimeBase::Clock && next != 0) {
            char buf[20];
            Time::FormatLocal(next, buf);
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("nextTime"), buf);
        }
        HALValue rem;
        read_remaining(this, rem);
        sbs.write_json_value_separator();
        sbs.write_jsonNumber(F("remaining"), rem.toUInt());
#if HAS_REACTIVE_CUSTOM(SCHEDULER_ITEM)
        sbs.write_json_value_separator();
        sbs.write_jsonNumber(F("triggers"), reactiveEventCounterTrigger);
#endif
        if (timeBase == TimeBase::Clock && Time::IsValid() == false) {
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("info"), F("waiting for a valid time"));
        }
    }

    // ---------------------------------------------------------------- shared functions

    HALOperationResult SchedulerItem::exec_trigger(Device* device) {
        static_cast<SchedulerItem*>(device)->FireNow();
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerItem::read_next(Device* device, HALValue& val) {
        SchedulerItem& self = *static_cast<SchedulerItem*>(device);
        val.set((uint32_t)((self.nextTrigger == Time::Never) ? 0 : self.nextTrigger));
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerItem::read_remaining(Device* device, HALValue& val) {
        SchedulerItem& self = *static_cast<SchedulerItem*>(device);
        uint32_t rem = 0;
        if (self.nextTrigger != Time::Never) {
            uint32_t now = self.NowInBase();
            if (self.nextTrigger > now) rem = self.nextTrigger - now;
        }
        val.set(rem);
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerItem::read_enable(Device* device, HALValue& val) {
        val.set((uint32_t)(static_cast<SchedulerItem*>(device)->IsEnabled() ? 1 : 0));
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerItem::read_once(Device* device, HALValue& val) {
        val.set((uint32_t)(static_cast<SchedulerItem*>(device)->IsOnce() ? 1 : 0));
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerItem::write_enable(Device* device, const HALValue& val) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        static_cast<SchedulerItem*>(device)->SetEnable(val.toUInt() != 0);
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerItem::readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        static_cast<SchedulerItem*>(device)->WriteStatus(sbs);
        return HALOperationResult::Success;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::Exec> SchedulerItem::execFunctions[] = {
        DALHAL_FUNCTION_ENTRY("trigger", exec_trigger, "fire now (event + action) without changing the schedule"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadToHALValue> SchedulerItem::readValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(read_next, "the next due time (epoch seconds, uptime seconds for a timer), 0 = not scheduled"),
        DALHAL_FUNCTION_ENTRY("remaining", read_remaining, "seconds until the next due time, 0 = not scheduled"),
        DALHAL_FUNCTION_ENTRY("enable", read_enable, "1 = enabled"),
        DALHAL_FUNCTION_ENTRY("once", read_once, "1 = fires one time"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadString> SchedulerItem::readStringFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(readString_status, "JSON: fields, state, next due time, remaining"),
    };

#define DALHAL_SCHED_WRITE_ENABLE DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("enable", SchedulerItem::write_enable, "1/0: enable/disable (a once item is armed again)", FunctionValueType::_UInt_)

#define DALHAL_SCHED_FUNCTION_TABLE(CLASS) \
    __attribute__((used, externally_visible)) \
    constexpr DeviceFunctionTable CLASS::FunctionTable = { \
        DALHAL_FUNCTION_TABLE_ENTRY(SchedulerItem::execFunctions), \
        DALHAL_FUNCTION_TABLE_ENTRY(SchedulerItem::readValueFunctions), \
        DALHAL_FUNCTION_TABLE_ENTRY(writeValueFunctions), \
        EmptyFunctionTable<FunctionTypes::BracketOpRead>, \
        EmptyFunctionTable<FunctionTypes::BracketOpWrite>, \
        DALHAL_FUNCTION_TABLE_ENTRY(SchedulerItem::readStringFunctions), \
        EmptyFunctionTable<FunctionTypes::WriteString>, \
    }; \
    __attribute__((used, externally_visible)) \
    constexpr Registry::DefineBase CLASS::RegistryDefine = { \
        nullptr, /* created by the SCHEDULER root */ \
        &JsonSchema::SchedulerItem::Root, \
        DALHAL_REACTIVE_EVENT_TABLE(SCHEDULER_ITEM), \
        &CLASS::FunctionTable \
    }; \
    const Registry::DefineBase* CLASS::GetRegistryDefine() { return &RegistryDefine; }

    // ---------------------------------------------------------------- timer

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

    // ---------------------------------------------------------------- calendar fields

    void SchedCalendar::PrintTo(StringBuilderStreamer& sbs) {
        PrintCommon(sbs);
        if (Y != Unused) { sbs.write_json_value_separator(); sbs.write_jsonNumber(F("Y"), (uint32_t)(Y + 2000)); }
        if (M != Unused) { sbs.write_json_value_separator(); sbs.write_jsonNumber(F("M"), (uint32_t)M); }
        if (D != Unused) { sbs.write_json_value_separator(); sbs.write_jsonNumber(F("D"), (uint32_t)D); }
        if (dow != Unused) { sbs.write_json_value_separator(); sbs.write_jsonString(F("dow"), JsonSchema::SchedulerItem::dowNames[dow]); }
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
    HALOperationResult SchedCalendar::write_dow(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->dow, 0, 6, 0); }
    HALOperationResult SchedCalendar::write_D(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->D, 1, 31, 0); }
    HALOperationResult SchedCalendar::write_M(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->M, 1, 12, 0); }
    HALOperationResult SchedCalendar::write_Y(Device* device, const HALValue& val) { return WriteCalendarField(device, val, static_cast<SchedCalendar*>(device)->Y, 2024, 2105, 2000); }

    // the function names are matched without case, so m/M and s are named in full
#define DALHAL_SCHED_W_HOUR   DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("hour", SchedCalendar::write_h, "0-23 (field h)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_MINUTE DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("minute", SchedCalendar::write_m, "0-59 (field m)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_SECOND DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("second", SchedCalendar::write_s, "0-59 (field s)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_DOW    DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("dow", SchedCalendar::write_dow, "0-6, 0 = sunday (field dow)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_DAY    DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("day", SchedCalendar::write_D, "1-31 (field D)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_MONTH  DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("month", SchedCalendar::write_M, "1-12 (field M)", FunctionValueType::_UInt_)
#define DALHAL_SCHED_W_YEAR   DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("year", SchedCalendar::write_Y, "2024-2105 (field Y)", FunctionValueType::_UInt_)

    // ---------------------------------------------------------------- daily

    uint32_t SchedDaily::Next(uint32_t now) {
        for (int add = 0; add < 3; add++) { // today, or tomorrow (2: a DST day can move the time)
            struct tm t;
            Time::ToLocal(now, t);
            t.tm_mday += add;
            SetTimeOfDay(t);
            uint32_t e = Time::FromLocal(t);
            if (e != Time::Never && e > now) return e;
        }
        return Time::Never;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> SchedDaily::writeValueFunctions[] = {
        DALHAL_SCHED_WRITE_ENABLE, DALHAL_SCHED_W_HOUR, DALHAL_SCHED_W_MINUTE, DALHAL_SCHED_W_SECOND,
    };
    DALHAL_SCHED_FUNCTION_TABLE(SchedDaily)

    // ---------------------------------------------------------------- weekly

    uint32_t SchedWeekly::Next(uint32_t now) {
        struct tm t;
        Time::ToLocal(now, t);
        int add = ((int)dow - t.tm_wday + 7) % 7;
        for (int week = 0; week < 2; week++) { // this week (today if not passed), or the next
            Time::ToLocal(now, t);
            t.tm_mday += add + week * 7;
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

    // ---------------------------------------------------------------- monthly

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

    // ---------------------------------------------------------------- yearly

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

    // ---------------------------------------------------------------- explicit

    uint32_t SchedExplicit::Next(uint32_t now) {
        struct tm t = {};
        t.tm_year = Y + 100; t.tm_mon = M - 1; t.tm_mday = D;
        SetTimeOfDay(t);
        uint32_t e = Time::FromLocal(t); // computed each time, so the TZ in effect is used
        return (e != Time::Never && e > now) ? e : Time::Never;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> SchedExplicit::writeValueFunctions[] = {
        DALHAL_SCHED_WRITE_ENABLE, DALHAL_SCHED_W_YEAR, DALHAL_SCHED_W_MONTH, DALHAL_SCHED_W_DAY, DALHAL_SCHED_W_HOUR, DALHAL_SCHED_W_MINUTE, DALHAL_SCHED_W_SECOND,
    };
    DALHAL_SCHED_FUNCTION_TABLE(SchedExplicit)

}
