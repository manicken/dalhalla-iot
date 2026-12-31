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

// Network::EthW5500Link on the pico-sdk backend (EthW5500Link.h): the W5500 of the Pico with lwIP, through
// ports/pico-sdk/PicoNet (the MACRAW driver, polled from the main loop)

#include "EthW5500Link.h"

#if defined(DALHAL_BACKEND_PICOSDK) && DALHAL_NET_W5500_SUPPORT

#include <cstdio>
#include <PicoNet.h>
#include <System/Network/Network.h> // Hostname
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h>
#include "lwip/ip4_addr.h"

namespace Network {
namespace EthW5500Link {

    static Config cfg;
    static bool configured = false;
    static bool begun = false;

    static void LockPins() {
        static const char OWNER[] = "W5500";
        const int pins[] = { cfg.sck, cfg.miso, cfg.mosi, cfg.cs, cfg.irq, cfg.rst };
        for (int pin : pins) {
            // a pin already locked by another user of the same bus (SCK/MISO/MOSI) stays with it, that is fine
            if (pin >= 0) DALHAL::GPIO_manager::ReserveSystemPin((uint8_t)pin, OWNER);
        }
    }

    bool Configure(const Config& config) {
        if (configured) return false;
        cfg = config;
        configured = true;
        LockPins();
        return true;
    }

    void ConfigureFromBuildFlags() {
#if defined(DALHAL_NET_LINK_W5500)
        if (configured) return;
        Config c;
        c.spiBus = DALHAL_ETH_W5500_SPI_BUS;
        c.sck = DALHAL_ETH_W5500_SCK; c.miso = DALHAL_ETH_W5500_MISO; c.mosi = DALHAL_ETH_W5500_MOSI;
        c.cs = DALHAL_ETH_W5500_CS; c.irq = DALHAL_ETH_W5500_IRQ; c.rst = DALHAL_ETH_W5500_RST;
#if defined(DALHAL_ETH_FALLBACK_IP)
        c.fallbackIp = DALHAL_ETH_FALLBACK_IP;
#endif
#if defined(DALHAL_ETH_FALLBACK_GATEWAY)
        c.fallbackGateway = DALHAL_ETH_FALLBACK_GATEWAY;
#endif
#if defined(DALHAL_ETH_FALLBACK_SUBNET)
        c.fallbackSubnet = DALHAL_ETH_FALLBACK_SUBNET;
#endif
#if defined(DALHAL_ETH_FALLBACK_DNS)
        c.fallbackDns = DALHAL_ETH_FALLBACK_DNS;
#endif
        Configure(c);
#endif
    }

    bool IsConfigured() { return configured; }

    const Config* GetConfig() { return configured ? &cfg : nullptr; }

    static uint32_t ParseIp(const std::string& s) {
        ip4_addr_t a;
        return (!s.empty() && ip4addr_aton(s.c_str(), &a)) ? ip4_addr_get_u32(&a) : 0;
    }

    void Begin() {
        if (begun) return;
        ConfigureFromBuildFlags(); // nothing from /sys/cfg.json: the wiring of the build flags
        if (!configured) return;
        // the bus; already open when the SPI item of /sys/cfg.json opened it with the same pins: shared
        if (Drivers::SPI_Bus::Open(cfg.spiBus, cfg.sck, cfg.miso, cfg.mosi) < 0) return; // logged by SPI_Bus
        PicoNet::Config pc;
        pc.spi = Drivers::SPI_Bus::Port(cfg.spiBus);
        pc.cs = cfg.cs; pc.rst = cfg.rst; pc.irq = cfg.irq;
        pc.hz = cfg.mhz * 1000000u;
        pc.hostname = Network::Hostname();
        pc.fallbackIp = ParseIp(cfg.fallbackIp);
        pc.fallbackGateway = ParseIp(cfg.fallbackGateway);
        pc.fallbackMask = ParseIp(cfg.fallbackSubnet);
        pc.fallbackDns = ParseIp(cfg.fallbackDns);
        pc.dhcpTimeoutMs = DALHAL_ETH_DHCP_TIMEOUT_MS;
        if (!PicoNet::Begin(pc)) printf("[ETH] W5500 not found (cs %d), retried every 10 s\r\n", cfg.cs);
        begun = true;
    }

    void Loop() { PicoNet::Poll(); }

    void BeginFailsafe() { Begin(); }
    void LoopFailsafe() { Loop(); }

    bool IsUp() { return PicoNet::IsUp(); }

    IPAddress LocalIP() { return IPAddress(PicoNet::LocalIP()); }

}
}

#endif
