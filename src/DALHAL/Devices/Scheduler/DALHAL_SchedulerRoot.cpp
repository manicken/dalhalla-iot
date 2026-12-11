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

#include "DALHAL_SchedulerRoot.h"
#include "DALHAL_SchedulerRoot_JSON_Schema.h"
#include "DALHAL_SchedulerItemKinds.h"
#include <DALHAL/Core/Types/DALHAL_OperationResult.h>

namespace DALHAL {

    uint32_t SchedulerRoot::changeCounter = 0;

    /** the kinds of items (they have no type field, the kind follows from the fields): only so that
        hal/meta/reg/events and .../functions describe the items too (script editor autocomplete) */
    constexpr Registry::Item ItemKindRegItems[] = {
        {"timer", &SchedTimer::RegistryDefine},
        {"daily", &SchedDaily::RegistryDefine},
        {"weekly", &SchedWeekly::RegistryDefine},
        {"monthly", &SchedMonthly::RegistryDefine},
        {"yearly", &SchedYearly::RegistryDefine},
        {"explicit", &SchedExplicit::RegistryDefine},
    };

    constexpr Registry::DeviceRegistry ItemKindReg = {
        ItemKindRegItems, sizeof(ItemKindRegItems)/sizeof(ItemKindRegItems[0]), "SchedulerItem", "ROOT.SCHEDULER"
    };

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase SchedulerRoot::RegistryDefine = {
        &ItemKindReg,
        Create,
        &JsonSchema::SchedulerRoot::Root,
        DALHAL_REACTIVE_EVENT_TABLE(SCHEDULER),
        &SchedulerRoot::FunctionTable
    };

    const Registry::DefineBase* SchedulerRoot::GetRegistryDefine() {
        return &RegistryDefine;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadToHALValue> SchedulerRoot::readValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(read_next, "the earliest next due time (epoch seconds) of the clock items, 0 = none"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> SchedulerRoot::writeValueFunctions[] = {
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("enable", write_enable, "1/0: enable/disable all items", FunctionValueType::_UInt_),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadString> SchedulerRoot::readStringFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(readString_status, "JSON list of the items: fields, state, next due time, remaining"),
    };

    __attribute__((used, externally_visible))
    constexpr DeviceFunctionTable SchedulerRoot::FunctionTable = {
        EmptyFunctionTable<FunctionTypes::Exec>,
        DALHAL_FUNCTION_TABLE_ENTRY(readValueFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(writeValueFunctions),
        EmptyFunctionTable<FunctionTypes::BracketOpRead>,
        EmptyFunctionTable<FunctionTypes::BracketOpWrite>,
        DALHAL_FUNCTION_TABLE_ENTRY(readStringFunctions),
        EmptyFunctionTable<FunctionTypes::WriteString>,
    };

    Device* SchedulerRoot::Create(DeviceCreateContext& context) {
        return new SchedulerRoot(context);
    }

    SchedulerRoot::SchedulerRoot(DeviceCreateContext& context) : SchedulerRoot_Reactive(context.deviceType) {
        fromBoot = (Time::BootConfigLoaded() == false);
        createdUptime = Time::Uptime();
        JsonSchema::SchedulerRoot::Extractors::Apply(context, this);
    }

    SchedulerRoot::~SchedulerRoot() {
        if (items != nullptr) {
            for (int i = 0; i < itemCount; i++) {
                delete items[i];
            }
            delete[] items;
            items = nullptr;
        }
        itemCount = 0;
    }

    void SchedulerRoot::begin() {
        // the targets are found now, when all devices exist
        uint32_t up = Time::Uptime();
        for (int i = 0; i < itemCount; i++) {
            SchedulerItem* item = items[i];
            item->BeginAction();
            if (item->timeBase == SchedulerItem::TimeBase::Uptime) item->StartAt(up); // timers run from boot
        }
        if (Time::IsValid()) StartClockItems();
        Recompute();
    }

    void SchedulerRoot::StartClockItems() {
        // the window of missed due times: after boot from the last run of the previous run (or the boot),
        // after a reload from when this root was created
        uint32_t start = Time::StartEpoch();
        uint32_t from = start;
        if (fromBoot == false) {
            uint32_t created = Time::BootEpoch() + createdUptime;
            if (created > from) from = created;
        }
        for (int i = 0; i < itemCount; i++) {
            SchedulerItem* item = items[i];
            if (item->timeBase == SchedulerItem::TimeBase::Clock) item->StartAt(from);
        }
        clockStarted = true;
        seenBackJumps = Time::BackJumpCount();
    }

    void SchedulerRoot::Recompute() {
        seenChangeCounter = changeCounter;
        nextUptime = Time::Never;
        nextClock = Time::Never;
        for (int i = 0; i < itemCount; i++) {
            SchedulerItem* item = items[i];
            if (item->IsEnabled() == false) continue;
            if (item->timeBase == SchedulerItem::TimeBase::Uptime) {
                if (item->nextTrigger < nextUptime) nextUptime = item->nextTrigger;
            } else {
                if (item->nextTrigger < nextClock) nextClock = item->nextTrigger;
            }
        }
    }

    void SchedulerRoot::loop() {
        if (itemCount == 0) return;

        if (clockStarted == false) {
            if (Time::IsValid()) StartClockItems();
        } else if (seenBackJumps != Time::BackJumpCount()) {
            // the clock was moved backwards: the next times from now (nothing fires twice)
            seenBackJumps = Time::BackJumpCount();
            for (int i = 0; i < itemCount; i++) {
                SchedulerItem* item = items[i];
                if (item->timeBase == SchedulerItem::TimeBase::Clock) item->Reschedule();
            }
        }
        if (seenChangeCounter != changeCounter) Recompute();

        uint32_t up = Time::Uptime();
        uint32_t clk = Time::Now(); // 0 while not valid, then nextClock is Never
        if (up < nextUptime && clk < nextClock) return; // the common case

        bool anyFired = false;
        for (int i = 0; i < itemCount; i++) {
            SchedulerItem* item = items[i];
            if (item->IsEnabled() == false || item->nextTrigger == Time::Never) continue;
            uint32_t now = (item->timeBase == SchedulerItem::TimeBase::Uptime) ? up : clk;
            if (now >= item->nextTrigger) {
                if (item->Fire(now)) anyFired = true;
            }
        }
#if HAS_REACTIVE_CUSTOM(SCHEDULER)
        if (anyFired) triggerTrigger();
#else
        (void)anyFired;
#endif
        Recompute();
    }

    HALOperationResult SchedulerRoot::read_next(Device* device, HALValue& val) {
        SchedulerRoot& self = *static_cast<SchedulerRoot*>(device);
        val.set((uint32_t)((self.nextClock == Time::Never) ? 0 : self.nextClock));
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerRoot::write_enable(Device* device, const HALValue& val) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        SchedulerRoot& self = *static_cast<SchedulerRoot*>(device);
        bool enable = val.toUInt() != 0;
        for (int i = 0; i < self.itemCount; i++) {
            self.items[i]->SetEnable(enable);
        }
        return HALOperationResult::Success;
    }

    HALOperationResult SchedulerRoot::readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        SchedulerRoot& self = *static_cast<SchedulerRoot*>(device);
        sbs.write_jsonMemberStart(F("items"));
        sbs.write_json_array_begin();
        for (int i = 0; i < self.itemCount; i++) {
            if (i > 0) sbs.write_json_value_separator();
            sbs.write_json_object_begin();
            self.items[i]->WriteStatus(sbs);
            sbs.write_json_object_end();
        }
        sbs.write_json_array_end();
        return HALOperationResult::Success;
    }

    void SchedulerRoot::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator();
        sbs.write_jsonMemberStart(F("items"));
        sbs.write_json_array_begin();
        for (int i = 0; i < itemCount; i++) {
            if (i > 0) sbs.write_json_value_separator();
            sbs.write_json_object_begin();
            items[i]->PrintTo(sbs);
            sbs.write_json_object_end();
        }
        sbs.write_json_array_end();
    }

    DeviceFindResult SchedulerRoot::findDevice(UIDPath& path, Device*& outDevice) {
        // SchedulerItem has Device as its only base, so the pointers are the same
        return Device::findInArray(reinterpret_cast<Device**>(items), itemCount, path, this, outDevice);
    }

}
