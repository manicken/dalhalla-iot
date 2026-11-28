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

#include "DALHAL_OneWire_Bus.h"

namespace Drivers {

    /**
     * The Dallas/Maxim 1-Wire temperature sensors on a OneWire_Bus, all backends (replaces DallasTemperature):
     * DS18B20 (0x28), DS18S20/DS1820 (0x10), DS1822 (0x22), DS1825 (0x3B), MAX31850 (0x3B), DS28EA00 (0x42).
     * External power only (no parasite power, as before: DallasTemperature::begin was never called).
     */
    namespace DS18B20 {

        /** the value of a sensor that did not answer or gave a bad CRC (as DallasTemperature) */
        constexpr float DISCONNECTED_C = -127.0f;
        constexpr float DISCONNECTED_F = -196.6f;

        /**
         * starts a conversion on all sensors of the bus (SKIP ROM + CONVERT T); false = no device on the bus.
         * wait: blocks until all are done (the bus reads 1), max 1 s; else read the values after >= 750 ms (12 bit)
         */
        bool RequestTemperatures(OneWire_Bus& bus, bool wait);

        /** reads the last conversion of one sensor, DISCONNECTED_C when it did not answer or the CRC is bad */
        float GetTempC(OneWire_Bus& bus, const uint8_t rom[8]);

        inline float CtoF(float c) { return (c == DISCONNECTED_C) ? DISCONNECTED_F : c * 1.8f + 32.0f; }

        inline float GetTempF(OneWire_Bus& bus, const uint8_t rom[8]) { return CtoF(GetTempC(bus, rom)); }
    }

}
