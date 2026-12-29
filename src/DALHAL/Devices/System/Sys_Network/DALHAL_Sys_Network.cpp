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

#include "DALHAL_Sys_Network.h"

#if defined(DALHAL_SYSTEM_CONFIG)

#include <System/Network/Network.h>
#include <System/Network/Mdns.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_Sys_Network_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_Network::RegistryDefine = { Create, &JsonSchema::Sys_Network::Root };

    Device* Sys_Network::Create(DeviceCreateContext& context) { return new Sys_Network(context); }

    Sys_Network::Sys_Network(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::Sys_Network::Extractors::Apply(context, this);

        // the network starts after the system config, so the links and mDNS take these values
        if (hostname != nullptr && hostname[0] != '\0' && !Network::SetHostname(hostname)) {
            GlobalLogger.Error(F("sys cfg Network - hostname: only letters, digits and '-' (not first or last), the default is used: "), hostname);
        }
        hostname = nullptr; // points into the JSON document, Network::Hostname() has the copy
        Network::SetMdns(mdns);
        Network::SetMdnsServices(services);
        Network::SetFsHttp(fsHttp);
    }

    void Sys_Network::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("hostname"), Network::Hostname());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("mdns"), mdns);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("services"), services);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("fs_http"), fsHttp);
        sbs.write_json_value_separator();
        sbs.write_jsonString(F("state"), !mdns ? F("mDNS off") : (Network::Mdns::Running() ? F("mDNS running") : F("mDNS not started (no network yet)")));
    }

}

#endif
