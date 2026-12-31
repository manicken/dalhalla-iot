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

// OneWire_Bus timed slots on the pico-sdk GPIO: open drain is made with the direction (output value is always 0,
// out = low, in = released, the external pull up makes the 1), the timing is the one of the Arduino OneWire
// library (standard speed, Maxim AN126), as the ESP-IDF backend. Only the time critical part of a slot runs
// with interrupts off (max ~80 us), the 480 us reset low and the slot recovery run with them on.
#include "DALHAL_OneWire_Bus.h"
#if defined(DALHAL_BACKEND_PICOSDK)

#include <hardware/gpio.h>
#include <hardware/sync.h>
#include <pico/time.h>

namespace Drivers {

    static inline void lineLow(uint8_t p) { gpio_set_dir(p, GPIO_OUT); }
    static inline void lineRelease(uint8_t p) { gpio_set_dir(p, GPIO_IN); }
    static inline bool lineRead(uint8_t p) { return gpio_get(p); }

    OneWire_Bus* OneWire_Bus::Open(uint8_t pin) {
        gpio_init(pin);           // SIO, input
        gpio_put(pin, 0);         // the value when driven: always low
        gpio_pull_up(pin);        // weak (~50k), the bus needs the external 4.7k
        lineRelease(pin);
        return new OneWire_Bus(pin);
    }

    OneWire_Bus::~OneWire_Bus() {
        lineRelease(pin);
        gpio_disable_pulls(pin);
    }

    bool OneWire_Bus::Reset() {
        lineRelease(pin);
        // wait until the line is high (a device may still hold it), max ~250 us
        int retries = 125;
        while (!lineRead(pin)) {
            if (--retries == 0) return false; // stuck low: short circuit or no pull up
            busy_wait_us_32(2);
        }
        lineLow(pin);
        busy_wait_us_32(480);
        uint32_t irq = save_and_disable_interrupts();
        lineRelease(pin);
        busy_wait_us_32(70);
        bool presence = !lineRead(pin); // a device pulls the line low
        restore_interrupts(irq);
        busy_wait_us_32(410);
        return presence;
    }

    void OneWire_Bus::WriteBit(bool v) {
        uint32_t irq = save_and_disable_interrupts();
        lineLow(pin);
        busy_wait_us_32(v ? 10 : 65);
        lineRelease(pin);
        restore_interrupts(irq);
        busy_wait_us_32(v ? 55 : 5);
    }

    bool OneWire_Bus::ReadBit() {
        uint32_t irq = save_and_disable_interrupts();
        lineLow(pin);
        busy_wait_us_32(3);
        lineRelease(pin);
        busy_wait_us_32(10);
        bool r = lineRead(pin);
        restore_interrupts(irq);
        busy_wait_us_32(53);
        return r;
    }

}

#endif
