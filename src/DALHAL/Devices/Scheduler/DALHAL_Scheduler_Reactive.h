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

    /** the events of a schedule item: Trigger (it fired) and StateChange (enable changed, or a once item finished) */
    class SchedulerItem_Reactive : public Device {
    protected:
#if HAS_REACTIVE_CUSTOM(SCHEDULER_ITEM)
        DALHAL_DECLARE_REACTIVE_FEATURE(SchedulerItem_Reactive, Trigger);
#endif
#if HAS_REACTIVE_STATE_CHANGE(SCHEDULER_ITEM)
        REACTIVE_DECLARE_FEATURE_STATE_CHANGE(SchedulerItem_Reactive);
#endif
    public:
        DALHAL_DECLARE_REACTIVE_TABLE(SchedulerItem_Reactive);
        SchedulerItem_Reactive(const char* type);
        HALOperationResult Get_ReactiveEvent(ZeroCopyString& zcFuncName, ReactiveEvent** reactiveEventOut) override;
    };

    /** the events of a SCHEDULER root: Trigger (any of its items fired) */
    class SchedulerRoot_Reactive : public Device {
    protected:
#if HAS_REACTIVE_CUSTOM(SCHEDULER)
        DALHAL_DECLARE_REACTIVE_FEATURE(SchedulerRoot_Reactive, Trigger);
#endif
    public:
        DALHAL_DECLARE_REACTIVE_TABLE(SchedulerRoot_Reactive);
        SchedulerRoot_Reactive(const char* type);
        HALOperationResult Get_ReactiveEvent(ZeroCopyString& zcFuncName, ReactiveEvent** reactiveEventOut) override;
    };

}
