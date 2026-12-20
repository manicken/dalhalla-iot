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
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>

#include <DALHAL/Devices/HomeAssistant/DALHAL_HA_CreateFunctionContext.h>

namespace DALHAL {

    class HA_DeviceEntity; // forward declaration

    class HA_Device : public Device {
    public:
        virtual HA_DeviceEntity* findHassDevice(const ZeroCopyString& zcHassUid);
        /** HASS (re)started (its birth message) or the MQTT connection is new: the entities send their availability
            and state again on their next loop (a container forwards it to its items) */
        virtual void HassResend() {}
        /** the restore window after an MQTT connect (begin = true) and its end (false): the entities that restore
            (switch, number) wait for their retained state at the broker and apply it to the target before they send
            their own state (a container forwards it to its items) */
        virtual void HassRestore(bool begin) {}

        HA_Device(HA_CreateFunctionContext& context);
    };

}