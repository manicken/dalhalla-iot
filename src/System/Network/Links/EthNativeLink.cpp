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

#include "EthNativeLink.h"
#include <System/Network/Network.h> // Hostname

#if defined(DALHAL_PLATFORM_TEENSY4)

#include <QNEthernet.h>

using qindesign::network::Ethernet;

namespace Network {
namespace EthNativeLink {

    static bool started = false;

    void Begin() {
        if (started) return;
        // the DHCP host name (router list, DNS of some routers), Network::Hostname (the default of QNEthernet is
        // "qnethernet-lwip" for every board)
        Ethernet.setHostname(Network::Hostname());
        started = Ethernet.begin(); // DHCP, returns at once
    }

    void Loop() {
        // QNEthernet runs lwIP itself from yield() (every loop() return), nothing to do here
    }

    bool IsUp() {
        return started && Ethernet.linkState() && (uint32_t)Ethernet.localIP() != 0;
    }

    IPAddress LocalIP() {
        return Ethernet.localIP();
    }

    bool HostByName(const char* host, IPAddress& out) {
        return Ethernet.hostByName(host, out);
    }

}
}

#endif
