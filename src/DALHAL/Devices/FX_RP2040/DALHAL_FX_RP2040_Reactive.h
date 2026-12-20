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
#include <DALHAL/Core/Reactive/DALHAL_Reactive.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveEvent.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>

namespace DALHAL {

    class FX_RP2040_Reactive : public Device {
    protected:
#if HAS_REACTIVE_BEGIN(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_BEGIN(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_CYCLE_COMPLETE(FX_RP2040)
        REACTIVE_DECLARE_CYCLE_COMPLETE(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_VALUE_CHANGE(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_VALUE_CHANGE(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_STATE_CHANGE(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_STATE_CHANGE(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_READ(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_READ(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_WRITE(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_WRITE(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_EXEC(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_EXEC(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_BRACKET_READ(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_BRACKET_READ(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_BRACKET_WRITE(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_BRACKET_WRITE(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_TIMEOUT(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_TIMEOUT(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_WRITE_ERROR(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_WRITE_ERROR(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_READ_ERROR(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_READ_ERROR(FX_RP2040_Reactive);
#endif
#if HAS_REACTIVE_EXEC_ERROR(FX_RP2040)
        REACTIVE_DECLARE_FEATURE_EXEC_ERROR(FX_RP2040_Reactive);
#endif
    public:
        DALHAL_DECLARE_REACTIVE_TABLE(FX_RP2040_Reactive);

        FX_RP2040_Reactive(const char* type);

        HALOperationResult Get_ReactiveEvent(ZeroCopyString& zcFuncName, ReactiveEvent** reactiveEventOut) override;

    };
    
}