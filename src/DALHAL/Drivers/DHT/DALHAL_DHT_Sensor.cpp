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

// the backend independent part of DHT_Sensor: sampling period, checksum and decoding (as DHTesp)
#include "DALHAL_DHT_Sensor.h"
#include <Arduino.h> // millis (the Arduino core or ports/)

namespace Drivers {

    DHT_Sensor::Result DHT_Sensor::Read(float& temperature, float& humidity) {
        uint32_t now = millis();
        if (haveRead && (now - lastReadMs) < MinSamplingMs()) return Result::TooSoon;
        haveRead = true;
        lastReadMs = now;

        uint8_t d[5] = {};
        if (!ReadFrame(d)) return Result::Timeout;
        if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4]) return Result::Checksum;

        if (model == Model::DHT11) {
            // integer and decimal bytes, the sign is bit 7 of the temperature decimal byte
            humidity = d[0] + d[1] * 0.1f;
            temperature = d[2] + (d[3] & 0x7F) * 0.1f;
            if (d[3] & 0x80) temperature = -temperature;
        } else {
            // 16 bit tenths, the temperature is sign + magnitude
            humidity = (uint16_t)((d[0] << 8) | d[1]) * 0.1f;
            int16_t t = (int16_t)(((d[2] & 0x7F) << 8) | d[3]);
            if (d[2] & 0x80) t = -t;
            temperature = t * 0.1f;
        }
        return Result::OK;
    }

    const char* DHT_Sensor::ResultString(Result r) {
        switch (r) {
            case Result::OK: return "OK";
            case Result::TooSoon: return "TOO_SOON";
            case Result::Timeout: return "TIMEOUT";
            case Result::Checksum: return "CHECKSUM";
        }
        return "?";
    }

}
