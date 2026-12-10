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

namespace DALHAL {

    /**
     * Write only direct access to a device value (the write side of CachedDeviceRead):
     * set once from a path (uid:path, uid#func, uid[index]), then one call per write, no parsing, no search.
     * The write goes to the write function (the primary one for a plain path), else to the device's HALValue.
     */
    class CachedDeviceWrite {
    public:
        using WriteHandler = HALOperationResult(*)(void* context, const HALValue& val);

    private:
        void* context;                  // context for handler (FuncContext, HALValue*, or BracketContext)
        WriteHandler handler;           // function to call for writing
        void (*deleter)(void* context); // deleter for an owned context, nullptr for HALValue*
        bool SetBracketAccess(const char* bracketPos, ZeroCopyString zcStrUidPathAndFuncName, bool reportErrors);
        void Clear();
    public:
        CachedDeviceWrite();
        ~CachedDeviceWrite();
        CachedDeviceWrite(const CachedDeviceWrite&) = delete;
        CachedDeviceWrite& operator=(const CachedDeviceWrite&) = delete;

        /** logs what is wrong */
        bool Set(ZeroCopyString zcStrUidPathAndFuncName);
        bool Set(const char* uidPathAndFuncName) { return Set(ZeroCopyString(uidPathAndFuncName)); }
        /** reportErrors false: no log entries (CachedDeviceAccess tries read and write, one of them may not exist) */
        bool Set(ZeroCopyString zcStrUidPathAndFuncName, bool reportErrors);
        /** a write is set up */
        bool IsValid() const { return handler != &CachedDeviceWrite::Handler_Invalid; }

        HALOperationResult WriteSimple(const HALValue& val) { return handler(context, val); }

    private:
        static HALOperationResult Handler_Invalid(void* ctx, const HALValue& val);
        static HALOperationResult Handler_Direct(void* ctx, const HALValue& val);
        static HALOperationResult Handler_Func(void* ctx, const HALValue& val);
        static HALOperationResult Handler_Bracket(void* ctx, const HALValue& val);
    };

}
