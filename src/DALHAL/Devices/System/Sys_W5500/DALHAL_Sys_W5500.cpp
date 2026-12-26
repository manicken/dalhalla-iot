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

#include "DALHAL_Sys_W5500.h"

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF) && DALHAL_NET_W5500_SUPPORT

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_Sys_W5500_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_W5500::RegistryDefine = { Create, &JsonSchema::Sys_W5500::Root };

    Device* Sys_W5500::Create(DeviceCreateContext& context) { return new Sys_W5500(context); }

    Sys_W5500::Sys_W5500(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::Sys_W5500::Extractors::Apply(context, this);
        if (!configOk) return; // logged
        configured = Network::EthW5500Link::Configure(config); // locks the pins, Network::Begin starts the link
        if (!configured) GlobalLogger.Error(F("sys cfg W5500 - only one W5500 is supported"));
    }

    void Sys_W5500::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator();
        sbs.write_jsonString(F("state"), !configured ? F("error") : (Network::EthW5500Link::IsUp() ? F("up") : F("down")));
        if (configured && Network::EthW5500Link::IsUp()) {
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("ip"), Network::EthW5500Link::LocalIP().toString().c_str());
        }
    }

}

#endif
