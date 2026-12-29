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

// the host name of all links (DHCP/DNS) and of mDNS, and whether mDNS and its services run (Network.h); set by the /sys/cfg.json
// item Network before Network::Begin, else the default dalhal-<last 6 hex digits of the MAC>

#include "Network.h"

#include <cstdio>
#include <cctype>
#include <System/DeviceUID.h>

namespace Network {

    static char hostname[DALHAL_NET_HOSTNAME_MAX + 1] = "";
    static bool mdnsEnabled = true;
    static bool mdnsServices = true;

    bool ValidHostname(const char* name) {
        if (name == nullptr) return false;
        size_t len = 0;
        for (const char* c = name; *c != '\0'; c++, len++) {
            if (len >= DALHAL_NET_HOSTNAME_MAX) return false;
            if (!isalnum((unsigned char)*c) && *c != '-') return false;
        }
        return len > 0 && name[0] != '-' && name[len - 1] != '-';
    }

    bool SetHostname(const char* name) {
        if (!ValidHostname(name)) return false;
        size_t i = 0;
        for (; name[i] != '\0'; i++) hostname[i] = (char)tolower((unsigned char)name[i]); // DNS names are case insensitive
        hostname[i] = '\0';
        return true;
    }

    const char* Hostname() {
        if (hostname[0] == '\0') {
            const uint64_t mac = getDeviceUID(); // the MAC (ESP: WiFi STA, Teensy: Ethernet), as the Files tab code
            snprintf(hostname, sizeof(hostname), "dalhal-%02x%02x%02x",
                     (unsigned)((mac >> 16) & 0xFF), (unsigned)((mac >> 8) & 0xFF), (unsigned)(mac & 0xFF));
        }
        return hostname;
    }

    void SetMdns(bool enabled) { mdnsEnabled = enabled; }
    bool MdnsEnabled() { return mdnsEnabled; }
    void SetMdnsServices(bool enabled) { mdnsServices = enabled; }
    bool MdnsServicesEnabled() { return mdnsServices; }
    static bool fsHttp = true;
    void SetFsHttp(bool enabled) { fsHttp = enabled; }
    bool FsHttpEnabled() { return fsHttp; }

}
