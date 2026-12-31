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

/**
  The Ethernet MAC of a Pico: the RP2040 has none of its own, so it is made from the 64 bit unique id of the flash
  chip (pico_unique_id), the same on every boot of the same board: 02:xx:xx:xx:xx:xx (locally administered,
  unicast), the 5 bytes a hash of the id. DeviceUID and the W5500 use it.
*/

#pragma once

#include <stdint.h>
#include <pico/unique_id.h>

namespace PicoMac {

    inline void Get(uint8_t mac[6]) {
        pico_unique_board_id_t id;
        pico_get_unique_board_id(&id);
        uint32_t h = 2166136261u; // FNV-1a over the 8 id bytes, 5 bytes of it spread with a second round
        uint8_t out[5];
        for (int round = 0; round < 5; round++) {
            for (int i = 0; i < PICO_UNIQUE_BOARD_ID_SIZE_BYTES; i++) { h ^= id.id[i]; h *= 16777619u; }
            h ^= (uint32_t)round;
            out[round] = (uint8_t)(h >> 24);
        }
        mac[0] = 0x02;
        for (int i = 0; i < 5; i++) mac[i + 1] = out[i];
    }

}
