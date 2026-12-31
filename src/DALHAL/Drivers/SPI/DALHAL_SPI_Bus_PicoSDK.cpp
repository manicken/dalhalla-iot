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

// the SPI buses of the RP2040 (DALHAL_SPI_Bus.h): spi0 and spi1 of the pico-sdk, shared by their users (W5500,
// SD card) with their own CS; one main loop, so no locking: a user does its whole transfer at once

#include "DALHAL_SPI_Bus.h"

#if defined(DALHAL_BACKEND_PICOSDK)

#include <Arduino.h>
#include <cstdio>
#include <hardware/spi.h>
#include <hardware/gpio.h>

namespace Drivers {
    namespace SPI_Bus {

        static constexpr uint8_t COUNT = 2;

        struct State { bool open; int sck, miso, mosi; uint8_t users; };
        static State state[COUNT] = {};

        static spi_inst_t* Inst(uint8_t busIndex) { return busIndex == 0 ? spi0 : spi1; }

        /** GPIO n carries signal n % 4 of bus (n / 8) % 2: 0 = RX (MISO), 1 = CSn, 2 = SCK, 3 = TX (MOSI) */
        static bool PinIs(int pin, uint8_t busIndex, int signal) {
            return pin >= 0 && pin <= 29 && ((pin / 8) % 2) == busIndex && (pin % 4) == signal;
        }

        uint8_t Count() { return COUNT; }

        int Open(uint8_t busIndex, int sck, int miso, int mosi) {
            if (busIndex >= COUNT) {
                printf("SPI: bus %u does not exist (0 = spi0, 1 = spi1)\r\n", busIndex);
                return -1;
            }
            State& s = state[busIndex];
            if (s.open) {
                if (s.sck == sck && s.miso == miso && s.mosi == mosi) { s.users++; return busIndex; } // shared
                printf("SPI: bus %u is already open with other pins (sck %d miso %d mosi %d)\r\n", busIndex, s.sck, s.miso, s.mosi);
                return -1;
            }
            if (!PinIs(sck, busIndex, 2) || !PinIs(miso, busIndex, 0) || !PinIs(mosi, busIndex, 3)) {
                printf("SPI: sck %d miso %d mosi %d are not pins of spi%u\r\n", sck, miso, mosi, busIndex);
                return -1;
            }
            spi_init(Inst(busIndex), 1000000); // the users set their own speed
            gpio_set_function((uint)sck, GPIO_FUNC_SPI);
            gpio_set_function((uint)miso, GPIO_FUNC_SPI);
            gpio_set_function((uint)mosi, GPIO_FUNC_SPI);
            s = { true, sck, miso, mosi, 1 };
            return busIndex;
        }

        void Close(uint8_t busIndex) {
            if (busIndex >= COUNT) return;
            State& s = state[busIndex];
            if (!s.open || s.users == 0) return;
            if (--s.users == 0) {
                spi_deinit(Inst(busIndex));
                gpio_set_function((uint)s.sck, GPIO_FUNC_NULL);
                gpio_set_function((uint)s.miso, GPIO_FUNC_NULL);
                gpio_set_function((uint)s.mosi, GPIO_FUNC_NULL);
                s.open = false;
            }
        }

        spi_inst_t* Port(uint8_t busIndex) {
            return (busIndex < COUNT && state[busIndex].open) ? Inst(busIndex) : nullptr;
        }
    }
}

#endif
