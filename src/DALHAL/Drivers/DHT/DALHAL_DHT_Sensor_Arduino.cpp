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

// DHT_Sensor frame read on the Arduino core (the readSensor timing of DHTesp)
#include "DALHAL_DHT_Sensor.h"
#if defined(DALHAL_BACKEND_ARDUINO)

#include <Arduino.h>

namespace Drivers {

#if defined(ESP32)
    static portMUX_TYPE dhtMux = portMUX_INITIALIZER_UNLOCKED;
#define DHT_IRQ_OFF() portENTER_CRITICAL(&dhtMux)
#define DHT_IRQ_ON()  portEXIT_CRITICAL(&dhtMux)
#else
#define DHT_IRQ_OFF() noInterrupts()
#define DHT_IRQ_ON()  interrupts()
#endif

    DHT_Sensor* DHT_Sensor::Open(uint8_t pin, Model model) {
        pinMode(pin, INPUT_PULLUP); // idle high
        return new DHT_Sensor(pin, model);
    }

    DHT_Sensor::~DHT_Sensor() { pinMode(pin, INPUT); }

    bool DHT_Sensor::ReadFrame(uint8_t data[5]) {
        // start signal: low for 18 ms (DHT11) / 2 ms (DHT22), then release and listen
        digitalWrite(pin, LOW);
        pinMode(pin, OUTPUT);
        if (model == Model::DHT11) delay(18); else delay(2);
        pinMode(pin, INPUT_PULLUP);

        // 83 levels: the answer (low, high, low before the first bit), then per bit a low (50 us) and a high
        // (~27 us = 0, ~70 us = 1); every level is max 90 us
        DHT_IRQ_OFF();
        for (int i = -3; i < 2 * 40; i++) {
            uint32_t start = micros();
            uint32_t age;
            int waitWhile = (i & 1) ? HIGH : LOW;
            do {
                age = micros() - start;
                if (age > 90) { DHT_IRQ_ON(); return false; }
            } while (digitalRead(pin) == waitWhile);
            if (i >= 0 && (i & 1)) {
                int bit = i >> 1;
                data[bit >> 3] = (uint8_t)((data[bit >> 3] << 1) | (age > 30 ? 1 : 0));
            }
        }
        DHT_IRQ_ON();
        return true;
    }

}

#endif
