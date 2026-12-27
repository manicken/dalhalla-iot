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

// mDNS: <hostname>.local and the services _dalhal._tcp (TXT id/mcu/ver/env/ws) and _http._tcp (port 80, the web
// UI); started when the network is up the first time (Network.cpp), when the /sys/cfg.json item Network did not
// turn it off ("mdns": false, or "services": false for only the name). ESP32 (ESP-IDF mdns component,
// Arduino ESPmDNS) and Teensy 4 (QNEthernet MDNS); nothing on the other platforms

#pragma once

namespace Network {
namespace Mdns {

    /** starts the responder once (later calls do nothing) */
    void Start();
    bool Running();

}
}
