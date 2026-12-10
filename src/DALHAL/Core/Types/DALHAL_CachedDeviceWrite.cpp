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

#include "DALHAL_CachedDeviceWrite.h"
#include "DALHAL_CachedDeviceRead.h"
#include <DALHAL/Support/DALHAL_DeleterTemplate.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/Types/DALHAL_UID_Path.h>
#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>

namespace DALHAL {

    namespace {
        struct WriteFuncContext {
            Device* device;
            FunctionTypes::WriteHALValue func;
        };

        struct WriteBracketContext {
            Device* device;
            FunctionTypes::BracketOpWrite bracketFunc;
            CachedDeviceRead* subscriptOperand; // owned, the index is read
            ~WriteBracketContext() { delete subscriptOperand; }
        };
    }

    HALOperationResult CachedDeviceWrite::Handler_Invalid(void* ctx, const HALValue& val) {
        (void)ctx; (void)val;
        return HALOperationResult::ExecutionFailed;
    }

    HALOperationResult CachedDeviceWrite::Handler_Direct(void* ctx, const HALValue& val) {
        *static_cast<HALValue*>(ctx) = val;
        return HALOperationResult::Success;
    }

    HALOperationResult CachedDeviceWrite::Handler_Func(void* ctx, const HALValue& val) {
        WriteFuncContext* c = static_cast<WriteFuncContext*>(ctx);
        return c->func(c->device, val);
    }

    HALOperationResult CachedDeviceWrite::Handler_Bracket(void* ctx, const HALValue& val) {
        WriteBracketContext* c = static_cast<WriteBracketContext*>(ctx);
        HALValue subVal;
        HALOperationResult res = c->subscriptOperand->ReadSimple(subVal);
        if (res != HALOperationResult::Success) return res;
        return c->bracketFunc(c->device, subVal, val);
    }

    CachedDeviceWrite::CachedDeviceWrite() : context(nullptr), handler(&CachedDeviceWrite::Handler_Invalid), deleter(nullptr) {}

    CachedDeviceWrite::~CachedDeviceWrite() { Clear(); }

    void CachedDeviceWrite::Clear() {
        if (deleter) deleter(context);
        context = nullptr;
        handler = &CachedDeviceWrite::Handler_Invalid;
        deleter = nullptr;
    }

    bool CachedDeviceWrite::Set(ZeroCopyString zcStrUidPathAndFuncName) {
        return Set(zcStrUidPathAndFuncName, true);
    }

    bool CachedDeviceWrite::Set(ZeroCopyString zcStrUidPathAndFuncName, bool reportErrors) {
        Clear();

        const char* bracketPos = zcStrUidPathAndFuncName.FindChar('[');
        if (bracketPos) {
            return SetBracketAccess(bracketPos, zcStrUidPathAndFuncName, reportErrors);
        }

        ZeroCopyString operandName = zcStrUidPathAndFuncName.SplitOffHead('#');
        ZeroCopyString& funcName = zcStrUidPathAndFuncName;
        UIDPath uid(operandName);
        Device* outDevice = nullptr;
        DeviceFindResult res = DeviceManager::findDevice(uid, outDevice);
        if (res != DeviceFindResult::Success) {
            if (reportErrors) {
                GlobalLogger.Error(F("CachedDeviceWrite - could not find target device: "), operandName.ToString().c_str());
                GlobalLogger.setLastEntrySource(DeviceFindResultToString(res));
            }
            return false;
        }

        auto writeFunc = GetDeviceFunction<FunctionTypes::WriteHALValue>(outDevice, funcName);
        if (writeFunc.result == HALOperationResult::Success) {
            context = new WriteFuncContext{outDevice, writeFunc.fn};
            handler = &CachedDeviceWrite::Handler_Func;
            deleter = DeleteAs<WriteFuncContext>;
            return true;
        }
        if (funcName.NotEmpty()) {
            // a function was named that can not be written
            if (reportErrors) GlobalLogger.Error(F("CachedDeviceWrite - the target has no such write function: "), funcName);
            return false;
        }
        // no primary write function: the device value itself
        HALValue* valPtr = outDevice->GetValueDirectAccessPtr();
        if (valPtr) {
            context = valPtr; // not owned
            handler = &CachedDeviceWrite::Handler_Direct;
            return true;
        }
        if (reportErrors) GlobalLogger.Error(F("CachedDeviceWrite - the target can not be written: "), operandName.ToString().c_str());
        return false;
    }

    bool CachedDeviceWrite::SetBracketAccess(const char* bracketPos, ZeroCopyString zcStrUidPathAndFuncName, bool reportErrors) {
        ZeroCopyString inner(bracketPos + 1, zcStrUidPathAndFuncName.end - 1);
        zcStrUidPathAndFuncName.end = bracketPos;
        ZeroCopyString zcUid = zcStrUidPathAndFuncName.SplitOffHead('#');
        UIDPath uid(zcUid);
        Device* outDevice = nullptr;
        DeviceFindResult res = DeviceManager::findDevice(uid, outDevice);
        if (res != DeviceFindResult::Success) {
            if (reportErrors) {
                GlobalLogger.Error(F("CachedDeviceWrite - bracket could not find target device: "), zcUid);
                GlobalLogger.setLastEntrySource(DeviceFindResultToString(res));
            }
            return false;
        }
        auto bracketFunc = GetDeviceFunction<FunctionTypes::BracketOpWrite>(outDevice, zcStrUidPathAndFuncName);
        if (bracketFunc.result != HALOperationResult::Success) {
            if (reportErrors) GlobalLogger.Error(F("CachedDeviceWrite - the target has no bracket write: "), zcUid);
            return false;
        }
        CachedDeviceRead* subOperand = new CachedDeviceRead();
        if (subOperand->Set(inner, reportErrors) == false) {
            delete subOperand;
            return false;
        }
        context = new WriteBracketContext{outDevice, bracketFunc.fn, subOperand};
        handler = &CachedDeviceWrite::Handler_Bracket;
        deleter = DeleteAs<WriteBracketContext>;
        return true;
    }

}
