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

/*
  Which Ethernet hardware QNEthernet uses (qnethernet_external_driver.h): chosen once, before Ethernet.begin()
  (Network::EthNativeLink::Begin). Auto: the built-in PHY of the Teensy 4.1 when it answers, else a W5500 (a 4.1
  without the PHY chip, a Teensy 4.0: W5500 only). The W5500 is on SPI with the CS of Ethernet.init(cs) (default
  10), polled (no interrupt pin).
*/

#pragma once

#include <stdint.h>

namespace DalhalQnDriver {

    enum class Kind : uint8_t { Auto, Native, W5500 };

    /** before Ethernet.begin(); later calls do nothing. W5500 on a Teensy 4.1: the cable decides at boot (the one
        with a link, the W5500 when both or none have one), the built-in one when the W5500 does not answer */
    void Select(Kind kind);
    /** the INT pin of the W5500 (-1: polled, the default), before Ethernet.begin(); the patched QNEthernet driver
        uses it only for "received" (tools/pio_teensy.py) */
    void SetW5500Irq(int pin);
    /** "built-in" or "W5500" once chosen (Ethernet.begin), "" before */
    const char* Active();
    /** why the hardware was chosen when a W5500 is configured on a Teensy 4.1 (the cable decides at boot), else "" */
    const char* Why();
}
