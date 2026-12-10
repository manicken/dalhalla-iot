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
  SCHEDULER: a root device that holds schedule items (docs/SCHEDULER.md)
    {"uid":"hh", "type":"SCHEDULER", "items":[
      {"uid":"open",  "h":6, "m":30, "target":"door#open"},
      {"uid":"check", "everymin":10, "target":"temps#refresh"}
    ]}
  Any number of roots can exist (groups that are switched on/off together).
  The root drives its items: they have no loop of their own. The loop is two compares while nothing is due.
  (The class is not named Scheduler: the old ::Scheduler namespace still exists until it is removed.)
*/

#pragma once

#include <Arduino.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include "DALHAL_Scheduler_Reactive.h"
#include "DALHAL_SchedulerItem.h"

namespace DALHAL {

    namespace JsonSchema { namespace SchedulerRoot { struct Extractors; } } // forward declaration

    class SchedulerRoot : public SchedulerRoot_Reactive {
        friend struct JsonSchema::SchedulerRoot::Extractors;
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        /** an item changed its next time: the roots recompute their earliest ones */
        static void MarkChanged() { changeCounter++; }

    private:
        static uint32_t changeCounter;

        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];
        static const FunctionEntry<FunctionTypes::WriteHALValue> writeValueFunctions[];
        static const FunctionEntry<FunctionTypes::ReadString> readStringFunctions[];
        static HALOperationResult read_next(Device* device, HALValue& val);
        static HALOperationResult write_enable(Device* device, const HALValue& val);
        static HALOperationResult readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);

    private:
        SchedulerItem** items = nullptr;
        int itemCount = 0;
        uint32_t nextUptime = Time::Never;  // the earliest due time of the timers
        uint32_t nextClock = Time::Never;   // the earliest due time of the clock items
        uint32_t seenChangeCounter = 0;
        uint32_t seenBackJumps = 0;
        uint32_t createdUptime = 0;         // when the root was created (the window of a reload starts there)
        bool fromBoot = false;              // created by the first config load after boot
        bool clockStarted = false;          // the clock items have computed their first due time

        void StartClockItems();
        void Recompute();

    public:
        SchedulerRoot(DeviceCreateContext& context);
        ~SchedulerRoot() override;
        const Registry::DefineBase* GetRegistryDefine() override;
        void begin() override;
        void loop() override;
        void PrintTo(StringBuilderStreamer& sbs) override;
        DeviceFindResult findDevice(UIDPath& path, Device*& outDevice) override;
    };

}
