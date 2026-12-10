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
  A schedule item, held by a SCHEDULER root (docs/SCHEDULER.md). Items have no type field: the kind follows from
  the fields that exist (the modes of the item schema), and the class is the kind:
    timer    everysec|min|hour     uptime seconds
    daily    h (m s)               system clock, local time
    weekly   dow h (m s)
    monthly  D h (m s)
    yearly   M D h (m s)
    explicit Y M D h (m s)         once by nature
  The only virtual function added is Next(), called only when an item fired, was enabled or got a new time.
*/

#pragma once

#include <Arduino.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Value.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceWrite.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceExec.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Support/DALHAL_Time.h>
#include "DALHAL_Scheduler_Reactive.h"

namespace DALHAL {

    namespace JsonSchema { namespace SchedulerItem { struct Extractors; } } // forward declaration
    class SchedulerRoot;

    /** the run state and the once property in one byte, so once survives off/on */
    enum class SchedState : uint8_t {
        Disabled,       // repeating, turned off
        DisabledOnce,   // once: already fired, or turned off
        Enabled,        // repeating: Next() after each trigger
        EnabledOnce     // fires one time, then -> DisabledOnce
    };

    /** the optional action of an item: write value to target, or exec target when there is no value */
    struct SchedAction {
        CachedDeviceWrite write;    // with value
        CachedDeviceExec exec;      // without value
        HALValue value;
        bool hasValue = false;
        bool ok = false;        // the target was found (at begin)
        char* path = nullptr;   // the target path, kept until begin() (the targets may be created after the item)
        ~SchedAction() { if (path != nullptr) { free(path); path = nullptr; } }
    };

    class SchedulerItem : public SchedulerItem_Reactive {
        friend struct JsonSchema::SchedulerItem::Extractors;
        friend class SchedulerRoot;
    public:
        enum class TimeBase : uint8_t { Uptime, Clock };
        /** a calendar field that is not used by the kind */
        static constexpr uint8_t Unused = 0xFF;

    protected:
        uint32_t nextTrigger = Time::Never;   // in the item's time base
        uint32_t maxLate = 0;                 // 0 = no limit
        SchedAction* action = nullptr;        // nullptr without target
        SchedState state = SchedState::Enabled;
        TimeBase timeBase;

    public:
        SchedulerItem(const char* type, TimeBase timeBase);
        ~SchedulerItem() override;

        /** the next due time after now, in the item's time base; Time::Never when there is none */
        virtual uint32_t Next(uint32_t now) = 0;

        bool IsEnabled() const { return state >= SchedState::Enabled; }
        bool IsOnce() const { return state == SchedState::EnabledOnce || state == SchedState::DisabledOnce; }
        uint32_t NowInBase() const { return (timeBase == TimeBase::Uptime) ? Time::Uptime() : Time::Now(); }
        /** can the item compute its next time now (a clock item needs a valid time) */
        bool BaseReady() const { return (timeBase == TimeBase::Uptime) || Time::IsValid(); }

        /** called by the root when now >= nextTrigger: event + action (unless later than maxLate), then the next time.
            returns true when it fired (not skipped) */
        bool Fire(uint32_t now);
        /** the event + the action, without touching the schedule */
        void FireNow();
        /** the first due time after from (the start of the window) */
        void StartAt(uint32_t from);
        /** after a change: the next time from now (Never for a clock item while the time is not valid) */
        void Reschedule();
        void SetEnable(bool enable);
        /** resolves the target (called by the root at begin, when all devices exist) */
        void BeginAction();

        /** JSON status members (no object braces): the cfg fields (PrintTo) + state, next due time, remaining */
        void WriteStatus(StringBuilderStreamer& sbs);
        const char* StateName() const;

    protected:
        void SetNext(uint32_t next);
        /** uid, type, once, maxLate, target (the kinds add their fields in PrintTo) */
        void PrintCommon(StringBuilderStreamer& sbs);

    // the functions all kinds share
    protected:
        static const FunctionEntry<FunctionTypes::Exec> execFunctions[];
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];
        static const FunctionEntry<FunctionTypes::ReadString> readStringFunctions[];
        static HALOperationResult exec_trigger(Device* device);
        static HALOperationResult read_next(Device* device, HALValue& val);
        static HALOperationResult read_remaining(Device* device, HALValue& val);
        static HALOperationResult read_enable(Device* device, HALValue& val);
        static HALOperationResult read_once(Device* device, HALValue& val);
        static HALOperationResult write_enable(Device* device, const HALValue& val);
        static HALOperationResult readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);
    };

    /** every N seconds of uptime */
    class SchedTimer : public SchedulerItem {
        friend struct JsonSchema::SchedulerItem::Extractors;
    public:
        static const Registry::DefineBase RegistryDefine;
        const Registry::DefineBase* GetRegistryDefine() override;
        SchedTimer(const char* type) : SchedulerItem(type, TimeBase::Uptime) {}
        uint32_t Next(uint32_t now) override;
    protected:
        uint32_t every = 1;
    public:
        void PrintTo(StringBuilderStreamer& sbs) override;
    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::WriteHALValue> writeValueFunctions[];
        static HALOperationResult write_every(Device* device, const HALValue& val);
    };

    /** the calendar kinds share the fields, they differ in Next() (and in the fields they use, Unused otherwise) */
    class SchedCalendar : public SchedulerItem {
        friend struct JsonSchema::SchedulerItem::Extractors;
    public:
        SchedCalendar(const char* type) : SchedulerItem(type, TimeBase::Clock) {}
    protected:
        uint8_t h = 0, m = 0, s = 0;
        uint8_t dow = Unused;   // 0 = sunday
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

#define DALHAL_SCHED_CALENDAR_KIND(CLASS) \
    class CLASS : public SchedCalendar { \
    public: \
        static const Registry::DefineBase RegistryDefine; \
        const Registry::DefineBase* GetRegistryDefine() override; \
        CLASS(const char* type) : SchedCalendar(type) {} \
        uint32_t Next(uint32_t now) override; \
    private: \
        static const DeviceFunctionTable FunctionTable; \
        static const FunctionEntry<FunctionTypes::WriteHALValue> writeValueFunctions[]; \
    };

    DALHAL_SCHED_CALENDAR_KIND(SchedDaily)
    DALHAL_SCHED_CALENDAR_KIND(SchedWeekly)
    DALHAL_SCHED_CALENDAR_KIND(SchedMonthly)
    DALHAL_SCHED_CALENDAR_KIND(SchedYearly)
    DALHAL_SCHED_CALENDAR_KIND(SchedExplicit)

#undef DALHAL_SCHED_CALENDAR_KIND

}
