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

// /sys/cfg.json item W5500: configures the Ethernet link on a SPI item, Network::Begin starts it.
// ESP32 (ESP-IDF): Network::EthW5500Link. Teensy 4.x: Network::EthNativeLink with the W5500 instead of the
// built-in Ethernet (SPI bus 0 only; mhz and the static fallback are not used there yet)

#pragma once

#include <System/Platform/Platform.h>
#include <System/Network/Links/EthW5500Link.h> // DALHAL_NET_W5500_SUPPORT, the link config
#include <System/Network/Links/EthNativeLink.h> // Teensy 4: the link config

#if (defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF) && DALHAL_NET_W5500_SUPPORT) || \
    defined(DALHAL_PLATFORM_TEENSY4) || defined(DALHAL_BACKEND_PICOSDK)

#define DALHAL_SYS_W5500 1
#endif

#if defined(DALHAL_SYS_W5500)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

namespace DALHAL {

    namespace JsonSchema { namespace Sys_W5500 { struct Extractors; } } // forward declaration

    class Sys_W5500 : public Device {
        friend struct JsonSchema::Sys_W5500::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

        explicit Sys_W5500(DeviceCreateContext& context);

        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

    private:
#if defined(DALHAL_PLATFORM_TEENSY4)
        Network::EthNativeLink::W5500Config config;
#else
        Network::EthW5500Link::Config config;
#endif
        bool configOk = false;   // set by the extractors when the cfg is usable
        bool configured = false; // the link took the config
    };

}

#endif
