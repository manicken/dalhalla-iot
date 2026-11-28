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

// DHT_Sensor on pc_sim: no sensor, every read is a timeout
#include "DALHAL_DHT_Sensor.h"
#if defined(DALHAL_BACKEND_PC)

namespace Drivers {

    DHT_Sensor* DHT_Sensor::Open(uint8_t pin, Model model) { return new DHT_Sensor(pin, model); }

    DHT_Sensor::~DHT_Sensor() {}

    bool DHT_Sensor::ReadFrame(uint8_t[5]) { return false; }

}

#endif
