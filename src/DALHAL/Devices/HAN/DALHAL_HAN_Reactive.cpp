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

#include "DALHAL_HAN_Reactive.h"

#include <DALHAL/Core/Reactive/DALHAL_ReactiveEvent.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>

namespace DALHAL {

    HAN_Reactive::HAN_Reactive(const char* type) : Device(type) {}

    DALHAL_DEFINE_GET_REACTIVE_EVENT_FUNC(HAN_Reactive);

    DALHAL_DEFINE_REACTIVE_TABLE(HAN_Reactive) = {
#if HAS_REACTIVE_BEGIN(HAN)
        REACTIVE_ENTRY_BEGIN(HAN_Reactive),
#endif
#if HAS_REACTIVE_CYCLE_COMPLETE(HAN)
        REACTIVE_ENTRY_CYCLE_COMPLETE(HAN_Reactive),
#endif
#if HAS_REACTIVE_VALUE_CHANGE(HAN)
        REACTIVE_ENTRY_VALUE_CHANGE(HAN_Reactive),
#endif
#if HAS_REACTIVE_STATE_CHANGE(HAN)
        REACTIVE_ENTRY_STATE_CHANGE(HAN_Reactive),
#endif
#if HAS_REACTIVE_READ(HAN)
        REACTIVE_ENTRY_READ(HAN_Reactive),
#endif
#if HAS_REACTIVE_WRITE(HAN)
        REACTIVE_ENTRY_WRITE(HAN_Reactive),
#endif
#if HAS_REACTIVE_EXEC(HAN)
        REACTIVE_ENTRY_EXEC(HAN_Reactive),
#endif
#if HAS_REACTIVE_BRACKET_READ(HAN)
        REACTIVE_ENTRY_BRACKET_READ(HAN_Reactive),
#endif
#if HAS_REACTIVE_BRACKET_WRITE(HAN)
        REACTIVE_ENTRY_BRACKET_WRITE(HAN_Reactive),
#endif
#if HAS_REACTIVE_TIMEOUT(HAN)
        REACTIVE_ENTRY_TIMEOUT(HAN_Reactive),
#endif
#if HAS_REACTIVE_WRITE_ERROR(HAN)
        REACTIVE_ENTRY_WRITE_ERROR(HAN_Reactive),
#endif
#if HAS_REACTIVE_READ_ERROR(HAN)
        REACTIVE_ENTRY_READ_ERROR(HAN_Reactive),
#endif
#if HAS_REACTIVE_EXEC_ERROR(HAN)
        REACTIVE_ENTRY_EXEC_ERROR(HAN_Reactive),
#endif
        REACTIVE_ENTRY__TERMINATOR_()
    };
}