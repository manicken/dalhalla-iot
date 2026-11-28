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
#include <cstddef>
#include <System/Platform/Platform.h>

namespace Drivers { // global, as Drivers::REGO600

    /**
     * One 1-Wire bus on one pin (open drain, external pull up 4.7k), the only thing the 1-Wire devices use
     * (no OneWire.h / DallasTemperature.h in the devices).
     * The backend gives only the three timed primitives (Reset, WriteBit, ReadBit):
     *   DALHAL_OneWire_Bus_Arduino.cpp  Arduino, the OneWire library (its timing on every chip)
     *   DALHAL_OneWire_Bus_ESPIDF.cpp   ESP-IDF, the same timing on the GPIO driver, interrupts off per bit
     *                                   (the ESP chips have no 1-Wire peripheral)
     *   DALHAL_OneWire_Bus_PC.cpp       pc_sim, an empty bus (no presence)
     * Bytes, ROM select/skip, the ROM search and the CRC are the same on all backends (DALHAL_OneWire_Bus.cpp).
     * There is no instance limit: a bus is only its pin, the pin is reserved by the GPIO manager.
     */
    class OneWire_Bus {
    public:
        /** takes the pin as a 1-Wire bus; nullptr when the backend could not set it up (logged) */
        static OneWire_Bus* Open(uint8_t pin);

        /** the pin becomes an input */
        ~OneWire_Bus();

        OneWire_Bus(const OneWire_Bus&) = delete;
        OneWire_Bus& operator=(const OneWire_Bus&) = delete;

        uint8_t Pin() const { return pin; }

        // ---- backend: the timed slots ----
        /** reset pulse; true when a device answered with a presence pulse */
        bool Reset();
        void WriteBit(bool v);
        bool ReadBit();

        // ---- common ----
        void WriteByte(uint8_t v);
        uint8_t ReadByte();
        void Write(const uint8_t* data, size_t len);
        void Read(uint8_t* buf, size_t len);
        /** MATCH ROM: the next command is for this device only */
        void Select(const uint8_t rom[8]);
        /** SKIP ROM: the next command is for all devices */
        void Skip();

        /** starts a new ROM search */
        void ResetSearch();
        /** the next device of the search (64 bit ROM, family code first); false when there are no more */
        bool Search(uint8_t rom[8]);

        /** Dallas/Maxim CRC-8 (x^8 + x^5 + x^4 + 1) */
        static uint8_t Crc8(const uint8_t* data, size_t len);

    private:
        explicit OneWire_Bus(uint8_t pin) : pin(pin) {}

        uint8_t pin;
        void* handle = nullptr; // Arduino: the OneWire object

        // ROM search state
        uint8_t searchRom[8] = {};
        uint8_t lastDiscrepancy = 0;
        bool lastDeviceFlag = false;
    };

}
