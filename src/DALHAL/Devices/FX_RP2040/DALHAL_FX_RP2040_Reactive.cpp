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

#include "DALHAL_FX_RP2040_Reactive.h"

#include <DALHAL/Core/Reactive/DALHAL_ReactiveEvent.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>

namespace DALHAL {

    FX_RP2040_Reactive::FX_RP2040_Reactive(const char* type) : Device(type) {}

    DALHAL_DEFINE_GET_REACTIVE_EVENT_FUNC(FX_RP2040_Reactive);

    DALHAL_DEFINE_REACTIVE_TABLE(FX_RP2040_Reactive) = {
#if HAS_REACTIVE_BEGIN(FX_RP2040)
        REACTIVE_ENTRY_BEGIN(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_CYCLE_COMPLETE(FX_RP2040)
        REACTIVE_ENTRY_CYCLE_COMPLETE(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_VALUE_CHANGE(FX_RP2040)
        REACTIVE_ENTRY_VALUE_CHANGE(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_STATE_CHANGE(FX_RP2040)
        REACTIVE_ENTRY_STATE_CHANGE(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_READ(FX_RP2040)
        REACTIVE_ENTRY_READ(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_WRITE(FX_RP2040)
        REACTIVE_ENTRY_WRITE(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_EXEC(FX_RP2040)
        REACTIVE_ENTRY_EXEC(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_BRACKET_READ(FX_RP2040)
        REACTIVE_ENTRY_BRACKET_READ(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_BRACKET_WRITE(FX_RP2040)
        REACTIVE_ENTRY_BRACKET_WRITE(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_TIMEOUT(FX_RP2040)
        REACTIVE_ENTRY_TIMEOUT(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_WRITE_ERROR(FX_RP2040)
        REACTIVE_ENTRY_WRITE_ERROR(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_READ_ERROR(FX_RP2040)
        REACTIVE_ENTRY_READ_ERROR(FX_RP2040_Reactive),
#endif
#if HAS_REACTIVE_EXEC_ERROR(FX_RP2040)
        REACTIVE_ENTRY_EXEC_ERROR(FX_RP2040_Reactive),
#endif
        REACTIVE_ENTRY__TERMINATOR_()
    };
}