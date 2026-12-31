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

// DHT_Sensor frame read on the pico-sdk GPIO: open drain is made with the direction (out = low, in = released,
// the pull up on), the timing is the one of DHTesp as the ESP-IDF backend, time_us_32 for the microseconds
#include "DALHAL_DHT_Sensor.h"
#if defined(DALHAL_BACKEND_PICOSDK)

#include <hardware/gpio.h>
#include <hardware/sync.h>
#include <pico/time.h>

namespace Drivers {

    DHT_Sensor* DHT_Sensor::Open(uint8_t pin, Model model) {
        gpio_init(pin);        // SIO, input: released, idle high
        gpio_put(pin, 0);      // the value when driven: always low
        gpio_pull_up(pin);
        return new DHT_Sensor(pin, model);
    }

    DHT_Sensor::~DHT_Sensor() {
        gpio_set_dir(pin, GPIO_IN);
        gpio_disable_pulls(pin);
    }

    bool DHT_Sensor::ReadFrame(uint8_t data[5]) {
        // start signal: low for 18 ms (DHT11) / 2 ms (DHT22), then release and listen
        // (sleep_ms, not delay(): delay polls the network, which could make the low far too long)
        gpio_set_dir(pin, GPIO_OUT);
        sleep_ms(model == Model::DHT11 ? 18 : 2);
        gpio_set_dir(pin, GPIO_IN);

        // 83 levels: the answer (low, high, low before the first bit), then per bit a low (50 us) and a high
        // (~27 us = 0, ~70 us = 1); every level is max 90 us
        uint32_t irq = save_and_disable_interrupts();
        for (int i = -3; i < 2 * 40; i++) {
            uint32_t start = time_us_32();
            uint32_t age;
            bool waitWhile = (i & 1) != 0;
            do {
                age = time_us_32() - start;
                if (age > 90) { restore_interrupts(irq); return false; }
            } while (gpio_get(pin) == waitWhile);
            if (i >= 0 && (i & 1)) {
                int bit = i >> 1;
                data[bit >> 3] = (uint8_t)((data[bit >> 3] << 1) | (age > 30 ? 1 : 0));
            }
        }
        restore_interrupts(irq);
        return true;
    }

}

#endif
