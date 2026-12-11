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

/** schedule item kind yearly: M D h (m s): every year that has the day (Feb 29) */

#pragma once

#include "DALHAL_SchedCalendar.h"

namespace DALHAL {

    class SchedYearly : public SchedCalendar {
    public:
        static const Registry::DefineBase RegistryDefine;
        const Registry::DefineBase* GetRegistryDefine() override;
        SchedYearly(const char* type) : SchedCalendar(type) {}
        uint32_t Next(uint32_t now) override;
    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::WriteHALValue> writeValueFunctions[];
    };

}
