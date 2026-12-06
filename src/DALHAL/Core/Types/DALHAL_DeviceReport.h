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

#include <cstdint>
#include <string>

namespace DALHAL {

    class Device; // forward declaration

    /**
     * The last report (info/warning/error text) of a device, for the clients that sent it a command and want to know
     * what happened asynchronously, e.g. a HomeAssistant entity explaining why a switch bounced back. A device posts
     * its reports here (LatchingRelay, Actuator: their Report()), a client remembers Seq() when it sends a command and
     * reads Last() when Seq() has changed. Only devices that have reported take memory. Cleared when the devices are
     * deleted (cfg reload).
     */
    class DeviceReports {
    public:
        enum class Level : uint8_t { Info, Warn, Error };

        static void Post(const Device* device, Level level, const char* text);
        /** increases with every report of the device, 0 = it never reported */
        static uint32_t Seq(const Device* device);
        /** the last report, false when the device never reported */
        static bool Last(const Device* device, Level& level, std::string& text);
        static const char* LevelToString(Level level);
        static void Clear();
    };

}
