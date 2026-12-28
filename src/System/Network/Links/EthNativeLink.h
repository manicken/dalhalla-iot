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
  The Ethernet of a Teensy 4.x with QNEthernet (lwIP, so no socket limit) on one of two kinds of hardware, both
  drivers are in the firmware (ports/teensy/QNEthernetDriver, chosen at Begin):
  - the built-in MAC of the i.MX RT1062 + the PHY of the Teensy 4.1 (the MagJack kit)
  - a W5500 in MACRAW mode on SPI (bus 0, SPI: the QNEthernet W5500 driver uses that bus only), for a Teensy 4.0
    or a 4.1 without the PHY chip. INT optional (else polled): only "received", as the ESP-IDF driver; the driver
    is patched for it and for bounded waits (tools/pio_teensy.py)
  Which one:
  - the W5500 item of /sys/cfg.json (UseW5500): the W5500, also on a 4.1 with the PHY
  - else (also failsafe mode, which does not read /sys/cfg.json): the built-in one when its PHY answers, else a
    W5500 with CS on pin 10 (no reset pin)
  DHCP for now; a static IP from /sys/cfg.json later.
*/

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_TEENSY4)

#include <Arduino.h>
#include <IPAddress.h>

namespace Network {
namespace EthNativeLink {

    struct W5500Config {
        int cs = -1;  // chip select
        int rst = -1; // reset (low pulse at Begin), -1: not connected
        int irq = -1; // INT, -1: polled
        int sck = -1, miso = -1, mosi = -1; // of SPI bus 0 (the SPI item opened it with them), for the updater
    };

    /** the W5500 item of /sys/cfg.json: once at boot, before Begin; locks the pins. false when already set */
    bool UseW5500(const W5500Config& config);
    /** the W5500 of the cfg, nullptr: none (automatic); RecoveryUpdater::SyncSettings copies it for the updater */
    const W5500Config* GetW5500Config();
    /** "built-in" or "W5500" when started, "" before */
    const char* Hardware();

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
