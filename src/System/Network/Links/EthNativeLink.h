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

/*
  The built-in Ethernet of the Teensy 4.1 (MAC in the i.MX RT1062, PHY on the board, the MagJack kit) with
  QNEthernet: lwIP on the MAC, so no socket limit (the MACRAW + lwIP idea of the Pico port too).
  DHCP for now; a static IP from /sys/cfg.json later.
*/

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_TEENSY4)

#include <Arduino.h>
#include <IPAddress.h>

namespace Network {
namespace EthNativeLink {

    /** starts the link with DHCP, does not wait */
    void Begin();
    /** call from the main loop */
    void Loop();
    /** link up and an IP address */
    bool IsUp();
    IPAddress LocalIP();
    bool HostByName(const char* host, IPAddress& out);

}
}

#endif
