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

// the SPI buses of the Teensy 4 (DALHAL_SPI_Bus.h): SPI, SPI1, SPI2 of Teensyduino, shared by their users (SD card,
// W5500) with their own CS; the SPI library serialises nothing itself, every user takes beginTransaction

#include "DALHAL_SPI_Bus.h"

#if defined(DALHAL_PLATFORM_TEENSY4)

#include <Arduino.h>
#include <SPI.h>

namespace Drivers {
    namespace SPI_Bus {

        static SPIClass* const ports[] = { &SPI, &SPI1, &SPI2 };
        static constexpr uint8_t COUNT = sizeof(ports) / sizeof(ports[0]);

        struct State { bool open; int sck, miso, mosi; uint8_t users; };
        static State state[COUNT] = {};

        uint8_t Count() { return COUNT; }

        int Open(uint8_t busIndex, int sck, int miso, int mosi) {
            if (busIndex >= COUNT) {
                Serial.printf("SPI: bus %u does not exist (0 = SPI, 1 = SPI1, 2 = SPI2)\r\n", busIndex);
                return -1;
            }
            State& s = state[busIndex];
            if (s.open) {
                if (s.sck == sck && s.miso == miso && s.mosi == mosi) { s.users++; return busIndex; } // shared
                Serial.printf("SPI: bus %u is already open with other pins (sck %d miso %d mosi %d)\r\n", busIndex, s.sck, s.miso, s.mosi);
                return -1;
            }
            SPIClass& p = *ports[busIndex];
            // a bus has fixed pins (some with one alternative): the given ones must be pins of this bus
            if (sck < 0 || miso < 0 || mosi < 0 || !p.pinIsSCK((uint8_t)sck) || !p.pinIsMISO((uint8_t)miso) || !p.pinIsMOSI((uint8_t)mosi)) {
                Serial.printf("SPI: sck %d miso %d mosi %d are not pins of bus %u (SPI%s)\r\n", sck, miso, mosi, busIndex,
                              busIndex == 0 ? "" : busIndex == 1 ? "1" : "2");
                return -1;
            }
            p.setSCK((uint8_t)sck);
            p.setMISO((uint8_t)miso);
            p.setMOSI((uint8_t)mosi);
            p.begin();
            s = { true, sck, miso, mosi, 1 };
            return busIndex;
        }

        void Close(uint8_t busIndex) {
            if (busIndex >= COUNT) return;
            State& s = state[busIndex];
            if (!s.open || s.users == 0) return;
            if (--s.users == 0) {
                ports[busIndex]->end();
                s.open = false;
            }
        }

        SPIClass* Port(uint8_t busIndex) {
            return (busIndex < COUNT && state[busIndex].open) ? ports[busIndex] : nullptr;
        }
    }
}

#endif
