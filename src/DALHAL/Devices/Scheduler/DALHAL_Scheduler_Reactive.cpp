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

#include "DALHAL_Scheduler_Reactive.h"

namespace DALHAL {

    SchedulerItem_Reactive::SchedulerItem_Reactive(const char* type) : Device(type) {}

    DALHAL_DEFINE_GET_REACTIVE_EVENT_FUNC(SchedulerItem_Reactive);

    DALHAL_DEFINE_REACTIVE_TABLE(SchedulerItem_Reactive) = {
#if HAS_REACTIVE_CUSTOM(SCHEDULER_ITEM)
        DALHAL_REACTIVE_ENTRY(SchedulerItem_Reactive, Trigger),
#endif
#if HAS_REACTIVE_STATE_CHANGE(SCHEDULER_ITEM)
        REACTIVE_ENTRY_STATE_CHANGE(SchedulerItem_Reactive),
#endif
        REACTIVE_ENTRY__TERMINATOR_()
    };

    SchedulerRoot_Reactive::SchedulerRoot_Reactive(const char* type) : Device(type) {}

    DALHAL_DEFINE_GET_REACTIVE_EVENT_FUNC(SchedulerRoot_Reactive);

    DALHAL_DEFINE_REACTIVE_TABLE(SchedulerRoot_Reactive) = {
#if HAS_REACTIVE_CUSTOM(SCHEDULER)
        DALHAL_REACTIVE_ENTRY(SchedulerRoot_Reactive, Trigger),
#endif
        REACTIVE_ENTRY__TERMINATOR_()
    };

}
