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
#include <DalhalQnDriver.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h> // ReserveSystemPin

using qindesign::network::Ethernet;

namespace Network {
namespace EthNativeLink {

    static bool started = false;
    static bool useW5500 = false;
    static W5500Config w5500;

    bool UseW5500(const W5500Config& config) {
        if (useW5500 || started || config.cs < 0) return false;
        static const char OWNER[] = "W5500";
        DALHAL::GPIO_manager::ReserveSystemPin((uint8_t)config.cs, OWNER);
        if (config.rst >= 0) DALHAL::GPIO_manager::ReserveSystemPin((uint8_t)config.rst, OWNER);
        if (config.irq >= 0) DALHAL::GPIO_manager::ReserveSystemPin((uint8_t)config.irq, OWNER);
        w5500 = config;
        useW5500 = true;
        return true;
    }

    const W5500Config* GetW5500Config() { return useW5500 ? &w5500 : nullptr; }

    const char* Hardware() { return DalhalQnDriver::Active(); }

    void Begin() {
        if (started) return;
        if (useW5500) {
            DalhalQnDriver::Select(DalhalQnDriver::Kind::W5500);
            if (w5500.rst >= 0) { // the reset pulse (min 500 us), then the chip needs about 1 ms (PLL)
                pinMode(w5500.rst, OUTPUT);
                digitalWrite(w5500.rst, LOW);
                delay(1);
                digitalWrite(w5500.rst, HIGH);
                delay(2);
            }
            Ethernet.init(w5500.cs);
            DalhalQnDriver::SetW5500Irq(w5500.irq);
        } // else Auto: the built-in one when its PHY answers, else a W5500 on CS 10 (the driver default)
        // the DHCP host name (router list, DNS of some routers), Network::Hostname (the default of QNEthernet is
        // "qnethernet-lwip" for every board)
        Ethernet.setHostname(Network::Hostname());
        started = Ethernet.begin(); // DHCP, returns at once
        const bool onW5500 = strcmp(DalhalQnDriver::Active(), "W5500") == 0;
        const char* why = DalhalQnDriver::Why(); // Teensy 4.1 with a W5500 item: the cable decided at boot
        if (started && useW5500 && !onW5500 && strstr(why, "does not answer") != nullptr)
            printf("Ethernet: ERROR: the W5500 (CS %d) does not answer, started the %s Ethernet instead, DHCP\r\n",
                   w5500.cs, DalhalQnDriver::Active());
        else if (started && useW5500 && !onW5500) printf("Ethernet: started (%s: %s), DHCP\r\n", DalhalQnDriver::Active(), why);
        else if (started && useW5500) printf("Ethernet: started (W5500, %s%s%s), DHCP\r\n", w5500.irq >= 0 ? "INT" : "polled",
                                             why[0] ? ", " : "", why);
        else if (started) printf("Ethernet: started (%s), DHCP\r\n", DalhalQnDriver::Active());
        else if (useW5500) printf("Ethernet: ERROR: the W5500 (CS %d) does not answer (errno %d)\r\n", w5500.cs, errno);
        else printf("Ethernet: ERROR: no Ethernet hardware answers (built-in PHY, W5500 on CS 10) (errno %d)\r\n", errno);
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
