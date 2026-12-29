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

// /sys/cfg.json item Network: the settings of all network links together: the host name (DHCP/DNS, mDNS) and
// mDNS (<hostname>.local) with its services (_dalhal._tcp, _http._tcp). Read before Network::Begin. Without the
// item: dalhal-<last 6 hex digits of the MAC>, mDNS and the services on. (A link that needs pins, as the W5500, is its own item.)

#pragma once

#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // DALHAL_SYSTEM_CONFIG

#if defined(DALHAL_SYSTEM_CONFIG)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

namespace DALHAL {

    namespace JsonSchema { namespace Sys_Network { struct Extractors; } } // forward declaration

    class Sys_Network : public Device {
        friend struct JsonSchema::Sys_Network::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        explicit Sys_Network(DeviceCreateContext& context);

        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

    private:
        const char* hostname = nullptr; // only valid while the JSON document exists (the constructor)
        bool mdns = true;
        bool services = true;
        bool fsHttp = true;
    };

}

#endif
