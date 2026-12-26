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

#include "Mdns.h"
#include "Network.h" // Hostname
#include <System/Platform/Platform.h>
#include <DALHAL/Support/DALHAL_Logger.h>

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)
#include <mdns.h> // the espressif/mdns component (targets/esp-idf/components/dalhal/idf_component.yml)
#elif defined(DALHAL_PLATFORM_ESP32)
#include <ESPmDNS.h>
#elif defined(DALHAL_PLATFORM_TEENSY4)
#include <QNEthernet.h>
#endif

namespace Network {
namespace Mdns {

    static bool running = false;

    bool Running() { return running; }

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)

    // the WiFi STA and the W5500 netif (ESP_NETIF_DEFAULT_ETH) are predefined netifs of the component: it follows
    // their up/down events itself
    void Start() {
        if (running) return;
        if (mdns_init() != ESP_OK) { GlobalLogger.Error(F("mDNS - could not be started")); return; }
        mdns_hostname_set(Hostname());
        mdns_instance_name_set(Hostname());
        mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
        running = true;
    }

#elif defined(DALHAL_PLATFORM_ESP32)

    void Start() {
        if (running) return;
        if (!MDNS.begin(Hostname())) { GlobalLogger.Error(F("mDNS - could not be started")); return; }
        MDNS.addService("http", "tcp", 80);
        running = true;
    }

#elif defined(DALHAL_PLATFORM_TEENSY4)

    void Start() {
        if (running) return;
        if (!qindesign::network::MDNS.begin(Hostname())) { GlobalLogger.Error(F("mDNS - could not be started")); return; }
        qindesign::network::MDNS.addService("_http", "_tcp", 80);
        running = true;
    }

#else

    void Start() {}

#endif

}
}
