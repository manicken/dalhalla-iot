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

// the backend independent part of OneWire_Bus: bytes, ROM commands, the ROM search and the CRC,
// all built on the three timed primitives of the backend
#include "DALHAL_OneWire_Bus.h"
#include <cstring>

namespace Drivers {

    static constexpr uint8_t CMD_SEARCH_ROM = 0xF0;
    static constexpr uint8_t CMD_MATCH_ROM = 0x55;
    static constexpr uint8_t CMD_SKIP_ROM = 0xCC;

    void OneWire_Bus::WriteByte(uint8_t v) {
        for (uint8_t mask = 0x01; mask; mask <<= 1) WriteBit(v & mask); // LSB first
    }

    uint8_t OneWire_Bus::ReadByte() {
        uint8_t v = 0;
        for (uint8_t mask = 0x01; mask; mask <<= 1) if (ReadBit()) v |= mask;
        return v;
    }

    void OneWire_Bus::Write(const uint8_t* data, size_t len) { for (size_t i = 0; i < len; i++) WriteByte(data[i]); }

    void OneWire_Bus::Read(uint8_t* buf, size_t len) { for (size_t i = 0; i < len; i++) buf[i] = ReadByte(); }

    void OneWire_Bus::Select(const uint8_t rom[8]) {
        WriteByte(CMD_MATCH_ROM);
        Write(rom, 8);
    }

    void OneWire_Bus::Skip() { WriteByte(CMD_SKIP_ROM); }

    void OneWire_Bus::ResetSearch() {
        lastDiscrepancy = 0;
        lastDeviceFlag = false;
        memset(searchRom, 0, sizeof(searchRom));
    }

    // the ROM search of Maxim application note 187 (as the OneWire library): every round walks the 64 ROM bits,
    // at each bit all remaining devices answer the bit and its complement; at a discrepancy (devices with 0 and 1)
    // the path is chosen so that each round finds the next device
    bool OneWire_Bus::Search(uint8_t rom[8]) {
        if (lastDeviceFlag) return false;
        if (!Reset()) { ResetSearch(); return false; }

        uint8_t idBitNumber = 1;
        uint8_t lastZero = 0;
        uint8_t romByte = 0;
        uint8_t romMask = 1;

        WriteByte(CMD_SEARCH_ROM);
        do {
            bool idBit = ReadBit();
            bool cmpIdBit = ReadBit();
            if (idBit && cmpIdBit) break; // no device answered

            bool direction;
            if (idBit != cmpIdBit) {
                direction = idBit; // all remaining devices have the same bit
            } else { // discrepancy
                if (idBitNumber < lastDiscrepancy) direction = (searchRom[romByte] & romMask) != 0; // same path as last time
                else direction = (idBitNumber == lastDiscrepancy); // 1 at the last discrepancy, 0 at a new one
                if (!direction) lastZero = idBitNumber;
            }
            if (direction) searchRom[romByte] |= romMask;
            else searchRom[romByte] &= (uint8_t)~romMask;
            WriteBit(direction);

            idBitNumber++;
            romMask <<= 1;
            if (romMask == 0) { romByte++; romMask = 1; }
        } while (romByte < 8);

        if (idBitNumber < 65 || searchRom[0] == 0) { ResetSearch(); return false; } // not all 64 bits / no family code
        lastDiscrepancy = lastZero;
        if (lastDiscrepancy == 0) lastDeviceFlag = true;
        memcpy(rom, searchRom, 8);
        return true;
    }

    uint8_t OneWire_Bus::Crc8(const uint8_t* data, size_t len) {
        uint8_t crc = 0;
        while (len--) {
            uint8_t in = *data++;
            for (int i = 0; i < 8; i++) {
                uint8_t mix = (crc ^ in) & 0x01;
                crc >>= 1;
                if (mix) crc ^= 0x8C;
                in >>= 1;
            }
        }
        return crc;
    }

}
