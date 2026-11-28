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

// OneWire_Bus on pc_sim: an empty bus, the line stays high (no presence, every read bit is 1)
#include "DALHAL_OneWire_Bus.h"
#if defined(DALHAL_BACKEND_PC)

namespace Drivers {

    OneWire_Bus* OneWire_Bus::Open(uint8_t pin) { return new OneWire_Bus(pin); }

    OneWire_Bus::~OneWire_Bus() {}

    bool OneWire_Bus::Reset() { return false; }

    void OneWire_Bus::WriteBit(bool) {}

    bool OneWire_Bus::ReadBit() { return true; }

}

#endif
