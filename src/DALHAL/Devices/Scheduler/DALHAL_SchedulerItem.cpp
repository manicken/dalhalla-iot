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
        if (action != nullptr && action->ok == false) { // the target was not found at begin (the log says why)
            sbs.write_json_value_separator();
            sbs.write_jsonBool(F("targetError"), true);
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

}
