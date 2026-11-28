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

// DHT_Sensor frame read on the ESP-IDF GPIO driver: the pin is open drain with the pull up on (the sensor
// modules have their own), the timing is the one of DHTesp, esp_timer for the microseconds
#include "DALHAL_DHT_Sensor.h"
#if defined(DALHAL_BACKEND_ESPIDF)

#include <driver/gpio.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace Drivers {

    static portMUX_TYPE dhtMux = portMUX_INITIALIZER_UNLOCKED;

    DHT_Sensor* DHT_Sensor::Open(uint8_t pin, Model model) {
        gpio_config_t cfg = {};
        cfg.pin_bit_mask = 1ULL << pin;
        cfg.mode = GPIO_MODE_INPUT_OUTPUT_OD;
        cfg.pull_up_en = GPIO_PULLUP_ENABLE;
        cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
        cfg.intr_type = GPIO_INTR_DISABLE;
        if (gpio_config(&cfg) != ESP_OK) {
            GlobalLogger.Error(F("DHT pin could not be set up: "), std::to_string(pin).c_str());
            return nullptr;
        }
        gpio_set_level((gpio_num_t)pin, 1); // released: idle high
        return new DHT_Sensor(pin, model);
    }

    DHT_Sensor::~DHT_Sensor() { gpio_reset_pin((gpio_num_t)pin); }

    bool DHT_Sensor::ReadFrame(uint8_t data[5]) {
        gpio_num_t p = (gpio_num_t)pin;
        // start signal: low for 18 ms (DHT11) / 2 ms (DHT22), then release and listen
        gpio_set_level(p, 0);
        vTaskDelay(pdMS_TO_TICKS(model == Model::DHT11 ? 18 : 2) + 1); // at least the time (tick rounding)
        gpio_set_level(p, 1);

        // 83 levels: the answer (low, high, low before the first bit), then per bit a low (50 us) and a high
        // (~27 us = 0, ~70 us = 1); every level is max 90 us
        portENTER_CRITICAL(&dhtMux);
        for (int i = -3; i < 2 * 40; i++) {
            int64_t start = esp_timer_get_time();
            int64_t age;
            int waitWhile = (i & 1) ? 1 : 0;
            do {
                age = esp_timer_get_time() - start;
                if (age > 90) { portEXIT_CRITICAL(&dhtMux); return false; }
            } while (gpio_get_level(p) == waitWhile);
            if (i >= 0 && (i & 1)) {
                int bit = i >> 1;
                data[bit >> 3] = (uint8_t)((data[bit >> 3] << 1) | (age > 30 ? 1 : 0));
            }
        }
        portEXIT_CRITICAL(&dhtMux);
        return true;
    }

}

#endif
