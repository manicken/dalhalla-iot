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

// OneWire_Bus timed slots on the ESP-IDF GPIO driver: the pin is open drain (the external pull up makes the 1),
// the timing is the one of the Arduino OneWire library (standard speed, Maxim AN126). Only the time critical
// part of a slot runs with interrupts off (max ~80 us), the 480 us reset low and the slot recovery run with them on.
#include "DALHAL_OneWire_Bus.h"
#if defined(DALHAL_BACKEND_ESPIDF)

#include <driver/gpio.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace Drivers {

    static portMUX_TYPE owMux = portMUX_INITIALIZER_UNLOCKED; // one for all buses, a slot is never interrupted

    static inline void lineLow(gpio_num_t p) { gpio_set_level(p, 0); }
    static inline void lineRelease(gpio_num_t p) { gpio_set_level(p, 1); } // open drain: released, the pull up makes it high
    static inline bool lineRead(gpio_num_t p) { return gpio_get_level(p) != 0; }

    OneWire_Bus* OneWire_Bus::Open(uint8_t pin) {
        gpio_num_t p = (gpio_num_t)pin;
        gpio_config_t cfg = {};
        cfg.pin_bit_mask = 1ULL << pin;
        cfg.mode = GPIO_MODE_INPUT_OUTPUT_OD;
        cfg.pull_up_en = GPIO_PULLUP_ENABLE; // weak (~45k), the bus needs the external 4.7k
        cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
        cfg.intr_type = GPIO_INTR_DISABLE;
        esp_err_t err = gpio_config(&cfg);
        if (err != ESP_OK) {
            GlobalLogger.Error(F("1-Wire pin could not be set up: "), std::to_string(pin).c_str());
            return nullptr;
        }
        lineRelease(p);
        return new OneWire_Bus(pin);
    }

    OneWire_Bus::~OneWire_Bus() {
        gpio_reset_pin((gpio_num_t)pin);
    }

    bool OneWire_Bus::Reset() {
        gpio_num_t p = (gpio_num_t)pin;
        lineRelease(p);
        // wait until the line is high (a device may still hold it), max ~250 us
        int retries = 125;
        while (!lineRead(p)) {
            if (--retries == 0) return false; // stuck low: short circuit or no pull up
            esp_rom_delay_us(2);
        }
        lineLow(p);
        esp_rom_delay_us(480);
        portENTER_CRITICAL(&owMux);
        lineRelease(p);
        esp_rom_delay_us(70);
        bool presence = !lineRead(p); // a device pulls the line low
        portEXIT_CRITICAL(&owMux);
        esp_rom_delay_us(410);
        return presence;
    }

    void OneWire_Bus::WriteBit(bool v) {
        gpio_num_t p = (gpio_num_t)pin;
        if (v) {
            portENTER_CRITICAL(&owMux);
            lineLow(p);
            esp_rom_delay_us(10);
            lineRelease(p);
            portEXIT_CRITICAL(&owMux);
            esp_rom_delay_us(55);
        } else {
            portENTER_CRITICAL(&owMux);
            lineLow(p);
            esp_rom_delay_us(65);
            lineRelease(p);
            portEXIT_CRITICAL(&owMux);
            esp_rom_delay_us(5);
        }
    }

    bool OneWire_Bus::ReadBit() {
        gpio_num_t p = (gpio_num_t)pin;
        portENTER_CRITICAL(&owMux);
        lineLow(p);
        esp_rom_delay_us(3);
        lineRelease(p);
        esp_rom_delay_us(10);
        bool r = lineRead(p);
        portEXIT_CRITICAL(&owMux);
        esp_rom_delay_us(53);
        return r;
    }

}

#endif
