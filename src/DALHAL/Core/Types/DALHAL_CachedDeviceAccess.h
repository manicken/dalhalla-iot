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
#include <DALHAL/Core/Types/DALHAL_Value.h>
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceRead.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceWrite.h>

namespace DALHAL {

    /**
     * Read and write direct access to a device value: a CachedDeviceRead and a CachedDeviceWrite set from the same
     * path (each with direct function pointers, one call per access). For read only use CachedDeviceRead, for
     * write only CachedDeviceWrite, for exec functions CachedDeviceExec.
     * Set succeeds when the path can be read or written (or both); the other side then returns an error.
     */
    class CachedDeviceAccess {
    private:
        CachedDeviceRead read;
        CachedDeviceWrite write;
        Device* device = nullptr;
    public:
        CachedDeviceAccess() = default;
        CachedDeviceAccess(const CachedDeviceAccess&) = delete;
        CachedDeviceAccess& operator=(const CachedDeviceAccess&) = delete;

        bool Set(const char* uidPathAndFuncName) { return Set(ZeroCopyString(uidPathAndFuncName)); }
        bool Set(ZeroCopyString zcStrUidPathAndFuncName);

        HALOperationResult WriteSimple(const HALValue& val) { return write.WriteSimple(val); }
        HALOperationResult ReadSimple(HALValue& val) { return read.ReadSimple(val); }
        bool CanRead() const { return read.IsValid(); }
        bool CanWrite() const { return write.IsValid(); }
        /** the device found by Set (nullptr = not found), e.g. to subscribe to its events or read its reports */
        Device* GetDevice() const { return device; }
    };

}
