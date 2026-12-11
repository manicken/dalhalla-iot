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
  Only for the .cpp files of the schedule item kinds (Kinds/): the function table and the registry define of a kind,
  and the write entry all kinds have. A kind declares writeValueFunctions[], then DALHAL_SCHED_FUNCTION_TABLE(Class).
*/

#pragma once

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include "DALHAL_SchedulerItem.h"
#include "DALHAL_SchedulerItem_JSON_Schema.h"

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
