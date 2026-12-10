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

#pragma once

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTypes.h>

namespace DALHAL {

    /**
     * Direct access to an exec function of a device (uid#func, or the primary exec of uid):
     * the device and the function pointer, set once, no allocation, one call per exec.
     */
    class CachedDeviceExec {
    private:
        Device* device = nullptr;
        FunctionTypes::Exec func = nullptr;
    public:
        CachedDeviceExec() = default;
        /** logs what is wrong */
        bool Set(ZeroCopyString zcStrUidPathAndFuncName);
        bool Set(const char* uidPathAndFuncName) { return Set(ZeroCopyString(uidPathAndFuncName)); }
        bool Set(ZeroCopyString zcStrUidPathAndFuncName, bool reportErrors);
        bool IsValid() const { return func != nullptr; }

        HALOperationResult Exec();
        /** the device found by Set (nullptr = not found), e.g. to subscribe to its events or read its reports */
        Device* GetDevice() const { return device; }
    };

}
