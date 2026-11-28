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

#include "DALHAL_DS18B20.h"
#include <Arduino.h> // millis, delay (the Arduino core or ports/)

namespace Drivers {
    namespace DS18B20 {

        static constexpr uint8_t CMD_CONVERT_T = 0x44;
        static constexpr uint8_t CMD_READ_SCRATCHPAD = 0xBE;
        static constexpr uint8_t FAMILY_DS18S20 = 0x10; // 9 bit, extended by COUNT_REMAIN / COUNT_PER_C
        static constexpr uint32_t MAX_CONVERSION_MS = 1000; // 12 bit is 750 ms

        bool RequestTemperatures(OneWire_Bus& bus, bool wait) {
            if (!bus.Reset()) return false;
            bus.Skip();
            bus.WriteByte(CMD_CONVERT_T);
            if (!wait) return true;
            uint32_t start = millis();
            while (!bus.ReadBit()) { // a converting sensor answers 0
                if (millis() - start >= MAX_CONVERSION_MS) break;
                delay(1);
            }
            return true;
        }

        float GetTempC(OneWire_Bus& bus, const uint8_t rom[8]) {
            uint8_t s[9];
            if (!bus.Reset()) return DISCONNECTED_C;
            bus.Select(rom);
            bus.WriteByte(CMD_READ_SCRATCHPAD);
            bus.Read(s, sizeof(s));

            bool allZero = true;
            for (uint8_t b : s) if (b != 0) { allZero = false; break; }
            if (allZero || OneWire_Bus::Crc8(s, 8) != s[8]) return DISCONNECTED_C; // no answer reads 0xFF: bad CRC

            int16_t raw = (int16_t)((s[1] << 8) | s[0]);
            if (rom[0] == FAMILY_DS18S20) {
                // 0.5 C resolution, refined with COUNT_REMAIN (s[6]) and COUNT_PER_C (s[7]) (datasheet)
                if (s[7] == 0) return DISCONNECTED_C;
                return (float)(raw >> 1) - 0.25f + (float)(s[7] - s[6]) / (float)s[7];
            }
            // DS18B20 and alike: 1/16 C, the low bits are undefined below 12 bit (config register s[4] bit 5-6)
            switch ((s[4] >> 5) & 0x03) {
                case 0: raw &= ~7; break; // 9 bit
                case 1: raw &= ~3; break; // 10 bit
                case 2: raw &= ~1; break; // 11 bit
                default: break;           // 12 bit
            }
            return (float)raw / 16.0f;
        }

    }
}
