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

// The network of the recovery: WiFi STA with the credentials esp_wifi stored, W5500 Ethernet when configured,
// and an access point "DALHAL-Recovery-xxxxxx" (WPA2, 12345678): at once without WiFi settings and Ethernet,
// else when no link has an address after 20 s.
#pragma once

#include <cstdint>
#include "esp_wifi_types.h"

namespace Recovery {
namespace Net {
    void Begin();
    /** every ~10 ms: static Ethernet address after the DHCP timeout, the access point fallback */
    void Loop(uint32_t nowMs);
    /** any link has an address */
    bool HasIP();
    /** saves new STA settings (in the NVS place DALHAL reads them from) and connects with them */
    bool SetWiFi(const char* ssid, const char* pass);
    /** scans for networks (blocking, a few seconds), at most max records into out; the count, -1 on an error */
    int Scan(wifi_ap_record_t* out, uint16_t max);
}
}
