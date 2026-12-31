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
  W5500 over SPI in raw MAC mode (ESP-IDF esp_eth driver) under the ESP32 lwIP stack,
  the WIZnet on-chip TCP/IP stack is not used. Backends: EthW5500Link_ESPIDF.cpp (ESP-IDF: esp_eth on a
  Drivers::SPI_Bus, shared with e.g. an SD card) and EthW5500Link.cpp (Arduino, needs arduino-esp32 3.x,
  2.0.x has no W5500 in ETH).

  Support is compiled in with DALHAL_NET_W5500_SUPPORT, on by default on ESP-IDF (ESP32 family), off on the
  Arduino core unless DALHAL_NET_LINK_W5500 is set; -D DALHAL_NET_W5500_SUPPORT=0 leaves it out (~45 KB).

  The link only runs when it is configured:
  - from the W5500 item of /sys/cfg.json (docs/SYSTEM_CONFIG.md), Configure() at boot, or
  - from build flags (also used in failsafe mode, which does not read /sys/cfg.json):
      -D DALHAL_NET_LINK_W5500
      -D DALHAL_ETH_W5500_CS=<pin> -D DALHAL_ETH_W5500_IRQ=<pin or -1> -D DALHAL_ETH_W5500_RST=<pin or -1>
      -D DALHAL_ETH_W5500_SCK=<pin> -D DALHAL_ETH_W5500_MISO=<pin> -D DALHAL_ETH_W5500_MOSI=<pin>
    Optional: -D DALHAL_ETH_W5500_SPI_MHZ=20, -D DALHAL_ETH_W5500_SPI_BUS=0 (Drivers::SPI_Bus index)
    Optional static fallback, used when DHCP gives no address within DALHAL_ETH_DHCP_TIMEOUT_MS:
      -D DALHAL_ETH_FALLBACK_IP=\"192.168.1.250\" -D DALHAL_ETH_FALLBACK_GATEWAY=\"192.168.1.1\"
      -D DALHAL_ETH_FALLBACK_SUBNET=\"255.255.255.0\" -D DALHAL_ETH_FALLBACK_DNS=\"192.168.1.1\"
  IRQ -1: the RX status is polled instead of an interrupt.
  Pico (pico-sdk backend, EthW5500Link_PicoSDK.cpp): the same API on lwIP (NO_SYS, polled from the main loop)
  with the own MACRAW driver of ports/pico-sdk/PicoNet; the only network of the Pico. Without a W5500 item it
  uses the build flags of targets/pico/CMakeLists.txt (the WIZnet W5500-EVB-Pico wiring).
*/

#include <System/Platform/Platform.h>

#if defined(ESP32) || defined(DALHAL_BACKEND_PICOSDK)

#ifndef DALHAL_NET_W5500_SUPPORT
#if defined(DALHAL_BACKEND_ESPIDF) || defined(DALHAL_NET_LINK_W5500) || defined(DALHAL_BACKEND_PICOSDK)

#define DALHAL_NET_W5500_SUPPORT 1
#else
#define DALHAL_NET_W5500_SUPPORT 0
#endif
#endif

#if DALHAL_NET_W5500_SUPPORT

#include <Arduino.h>
#include <IPAddress.h>
#include <string>

#if defined(DALHAL_NET_LINK_W5500) && \
    (!defined(DALHAL_ETH_W5500_CS) || !defined(DALHAL_ETH_W5500_IRQ) || !defined(DALHAL_ETH_W5500_RST) || \
     !defined(DALHAL_ETH_W5500_SCK) || !defined(DALHAL_ETH_W5500_MISO) || !defined(DALHAL_ETH_W5500_MOSI))
#error "DALHAL_NET_LINK_W5500 requires DALHAL_ETH_W5500_CS/IRQ/RST/SCK/MISO/MOSI build flags"
#endif

#ifndef DALHAL_ETH_W5500_PHY_ADDR
#define DALHAL_ETH_W5500_PHY_ADDR 1
#endif
#ifndef DALHAL_ETH_W5500_SPI_MHZ
#define DALHAL_ETH_W5500_SPI_MHZ 20
#endif
#ifndef DALHAL_ETH_W5500_SPI_BUS
#define DALHAL_ETH_W5500_SPI_BUS 0
#endif
#ifndef DALHAL_ETH_DHCP_TIMEOUT_MS
#define DALHAL_ETH_DHCP_TIMEOUT_MS 10000 // after link up, then the static fallback IP (when set), in the background
#endif

namespace Network {
namespace EthW5500Link {

    struct Config {
        uint8_t spiBus = 0; // Drivers::SPI_Bus index
        int sck = -1, miso = -1, mosi = -1, cs = -1;
        int irq = -1;       // -1: poll
        int rst = -1;       // -1: not connected
        uint32_t mhz = DALHAL_ETH_W5500_SPI_MHZ;
        uint8_t phyAddr = DALHAL_ETH_W5500_PHY_ADDR;
        // static fallback when DHCP gives no address, empty: none
        std::string fallbackIp, fallbackGateway, fallbackSubnet, fallbackDns;
    };

    /** sets the link up (once, at boot) and locks its pins; Begin() starts it. false when already configured */
    bool Configure(const Config& config);
    /** Configure() from the build flags when DALHAL_NET_LINK_W5500 is set and nothing configured it yet */
    void ConfigureFromBuildFlags();
    bool IsConfigured();
    /** the configuration, nullptr when not configured (ESP-IDF; the recovery updater gets a copy in NVS) */
    const Config* GetConfig();

    /** normal mode, starts the W5500 when configured; ESP-IDF: does not wait, link and DHCP come in the
        background and Network::Loop emits Up when the IP is there (also after the cable was away), a module that
        does not answer is retried every 10 s (Loop). Network::Begin waits for the first link with an IP.
        (Arduino 3.x version: waits for DHCP or the fallback IP until DALHAL_ETH_DHCP_TIMEOUT_MS + 3 s) */
    void Begin();
    void Loop();

    /** failsafe mode, same as normal mode as Ethernet has no extra failsafe access path */
    void BeginFailsafe();
    void LoopFailsafe();

    bool IsUp();
    IPAddress LocalIP();

}
}

#endif // DALHAL_NET_W5500_SUPPORT
#endif // ESP32
