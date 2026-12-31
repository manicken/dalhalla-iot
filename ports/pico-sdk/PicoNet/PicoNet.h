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
  The network of the pico-sdk backend: lwIP (NO_SYS) on the W5500 (W5500Raw, MACRAW). Everything runs from Poll(),
  which the main loop calls (Network::Loop, the web server, yield() and the waits of PicoTcp): received frames into
  lwIP, the lwIP timers (TCP, DHCP, ARP, DNS, mDNS, SNTP), the link state of the PHY.
  Used by System/Network/Links/EthW5500Link_PicoSDK.cpp (Network::EthW5500Link), PicoTcp (Network::TcpClient and
  the web server), System/Network/Mdns.cpp and Support/NTP.cpp.
*/

#pragma once

#include <stdint.h>

struct netif;
typedef struct spi_inst spi_inst_t;

namespace PicoNet {

    struct Config {
        spi_inst_t* spi = nullptr; // an open bus (Drivers::SPI_Bus)
        int cs = -1, rst = -1, irq = -1;
        uint32_t hz = 20000000;
        const char* hostname = nullptr; // kept (DHCP option 12)
        // static fallback when DHCP gives nothing within dhcpTimeoutMs after the link came up, 0: none
        uint32_t fallbackIp = 0, fallbackGateway = 0, fallbackMask = 0, fallbackDns = 0; // lwIP order (ip4_addr.addr)
        uint32_t dhcpTimeoutMs = 10000;
    };

    /** starts lwIP (once) and the W5500 with DHCP; false when the W5500 does not answer (Poll retries every 10 s) */
    bool Begin(const Config& config);
    /** the W5500 answered */
    bool Started();
    /** call as often as possible (main loop) */
    void Poll();
    /** link up and an IP address */
    bool IsUp();
    /** the IP address in lwIP order (ip4_addr.addr: the first byte is the lowest), 0 without */
    uint32_t LocalIP();
    /** resolves host (or parses an IP literal) with lwIP DNS, waits at most timeoutMs (polling); lwIP order */
    bool HostByName(const char* host, uint32_t& ip, uint32_t timeoutMs = 5000);
    /** the lwIP netif (mDNS), nullptr before Begin */
    struct netif* Netif();
    /** the MAC (PicoMac) */
    const uint8_t* Mac();

}
