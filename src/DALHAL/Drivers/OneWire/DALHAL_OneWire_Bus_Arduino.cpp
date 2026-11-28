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

// OneWire_Bus timed slots on the Arduino OneWire library (its chip specific timing and fast GPIO access)
#include "DALHAL_OneWire_Bus.h"
#if defined(DALHAL_BACKEND_ARDUINO)

#include <Arduino.h>
#include <OneWire.h>

namespace Drivers {

    static ::OneWire* wireOf(void* handle) { return static_cast<::OneWire*>(handle); }

    OneWire_Bus* OneWire_Bus::Open(uint8_t pin) {
        OneWire_Bus* bus = new OneWire_Bus(pin);
        bus->handle = new ::OneWire(pin);
        return bus;
    }

    OneWire_Bus::~OneWire_Bus() {
        delete wireOf(handle);
        pinMode(pin, INPUT);
    }

    bool OneWire_Bus::Reset() { return wireOf(handle)->reset() == 1; }

    void OneWire_Bus::WriteBit(bool v) { wireOf(handle)->write_bit(v ? 1 : 0); }

    bool OneWire_Bus::ReadBit() { return wireOf(handle)->read_bit() != 0; }

}

#endif
