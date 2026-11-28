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
#include <System/Platform/Platform.h>

namespace Drivers { // global, as Drivers::REGO600

    /**
     * One DHT11 / DHT22 (AM2302, RHT03) on one pin (single wire, pull up), the only thing the DHT device uses
     * (no DHTesp.h in the device). The timing is the one of the DHTesp library.
     * The backend gives the pin setup and the timed frame read (start signal + 40 bits, interrupts off ~5 ms):
     *   DALHAL_DHT_Sensor_Arduino.cpp  Arduino (digitalRead/micros)
     *   DALHAL_DHT_Sensor_ESPIDF.cpp   ESP-IDF (GPIO driver, esp_timer)
     *   DALHAL_DHT_Sensor_PC.cpp       pc_sim, no sensor (always a timeout)
     * The checksum, the decoding and the minimum sampling period are the same on all backends.
     */
    class DHT_Sensor {
    public:
        enum class Model : uint8_t { DHT11, DHT22 }; // AM2302 and RHT03 are DHT22
        enum class Result : uint8_t { OK, TooSoon, Timeout, Checksum };

        /** takes the pin; nullptr when the backend could not set it up (logged) */
        static DHT_Sensor* Open(uint8_t pin, Model model);

        /** the pin becomes an input */
        ~DHT_Sensor();

        DHT_Sensor(const DHT_Sensor&) = delete;
        DHT_Sensor& operator=(const DHT_Sensor&) = delete;

        uint8_t Pin() const { return pin; }
        Model GetModel() const { return model; }

        /** the shortest time between two reads (DHT11 1 s, DHT22 2 s), a read before that answers TooSoon */
        uint32_t MinSamplingMs() const { return model == Model::DHT11 ? 1000 : 2000; }

        /**
         * reads the sensor, blocks for the start signal (DHT11 18 ms, DHT22 2 ms) and ~5 ms for the bits;
         * temperature (C) and humidity (%) are only set when OK
         */
        Result Read(float& temperature, float& humidity);

        static const char* ResultString(Result r);

    private:
        DHT_Sensor(uint8_t pin, Model model) : pin(pin), model(model) {}

        /** backend: start signal + 40 bits into data[5]; false = timeout */
        bool ReadFrame(uint8_t data[5]);

        uint8_t pin;
        Model model;
        bool haveRead = false;
        uint32_t lastReadMs = 0;
    };

}
