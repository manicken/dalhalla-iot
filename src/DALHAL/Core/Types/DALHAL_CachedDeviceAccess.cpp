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

#include "DALHAL_CachedDeviceAccess.h"

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/Types/DALHAL_UID_Path.h>
#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>

namespace DALHAL {

    bool CachedDeviceAccess::Set(ZeroCopyString zcStrUidPathAndFuncName) {
        // the device itself (for GetDevice): the path before # and [
        device = nullptr;
        ZeroCopyString zcPath = zcStrUidPathAndFuncName;
        const char* bracketPos = zcPath.FindChar('[');
        if (bracketPos) zcPath.end = bracketPos;
        ZeroCopyString zcUid = zcPath.SplitOffHead('#');
        UIDPath uidPath(zcUid);
        DeviceFindResult res = DeviceManager::findDevice(uidPath, device);
        if (res != DeviceFindResult::Success) {
            device = nullptr;
            GlobalLogger.Error(F("CachedDeviceAccess - could not find device: "), zcUid.ToString().c_str());
            GlobalLogger.setLastEntrySource(DeviceFindResultToString(res));
            read.Set(ZeroCopyString(), false); // both invalid
            write.Set(ZeroCopyString(), false);
            return false;
        }
        // a device can be read only or write only: no errors from the single sides
        bool canRead = read.Set(zcStrUidPathAndFuncName, false);
        bool canWrite = write.Set(zcStrUidPathAndFuncName, false);
        if (!canRead && !canWrite) {
            GlobalLogger.Error(F("CachedDeviceAccess - can neither be read nor written: "), zcStrUidPathAndFuncName);
            return false;
        }
        return true;
    }

}
