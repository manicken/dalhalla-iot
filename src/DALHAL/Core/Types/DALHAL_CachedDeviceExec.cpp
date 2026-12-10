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

#include "DALHAL_CachedDeviceExec.h"
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/Types/DALHAL_UID_Path.h>
#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Core/Types/DALHAL_OperationResult.h>

namespace DALHAL {

    bool CachedDeviceExec::Set(ZeroCopyString zcStrUidPathAndFuncName) {
        return Set(zcStrUidPathAndFuncName, true);
    }

    bool CachedDeviceExec::Set(ZeroCopyString zcStrUidPathAndFuncName, bool reportErrors) {
        device = nullptr;
        func = nullptr;
        ZeroCopyString operandName = zcStrUidPathAndFuncName.SplitOffHead('#');
        ZeroCopyString& funcName = zcStrUidPathAndFuncName;
        UIDPath uid(operandName);
        Device* outDevice = nullptr;
        DeviceFindResult res = DeviceManager::findDevice(uid, outDevice);
        if (res != DeviceFindResult::Success) {
            if (reportErrors) {
                GlobalLogger.Error(F("CachedDeviceExec - could not find target device: "), operandName.ToString().c_str());
                GlobalLogger.setLastEntrySource(DeviceFindResultToString(res));
            }
            return false;
        }
        device = outDevice; // also without the function: the caller may want the device (events, reports)
        auto execFunc = GetDeviceFunction<FunctionTypes::Exec>(outDevice, funcName);
        if (execFunc.result != HALOperationResult::Success || execFunc.fn == nullptr) {
            if (reportErrors) GlobalLogger.Error(F("CachedDeviceExec - the target has no such exec function: "), operandName.ToString().c_str());
            return false;
        }
        func = execFunc.fn;
        return true;
    }

    HALOperationResult CachedDeviceExec::Exec() {
        if (func == nullptr) return HALOperationResult::UnsupportedOperation;
        return func(device);
    }

}
