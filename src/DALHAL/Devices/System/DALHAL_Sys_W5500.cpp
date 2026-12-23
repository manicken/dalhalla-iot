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

// /sys/cfg.json item W5500: configures the Ethernet link (Network::EthW5500Link), Network::Begin starts it
// (DALHAL_SystemDevices.h)

#include "DALHAL_SystemDevices.h"
#include <System/Network/Links/EthW5500Link.h>

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF) && DALHAL_NET_W5500_SUPPORT

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

namespace DALHAL {

    namespace JsonSchema {
        namespace Sys_W5500 {
            constexpr const Registry::DefineBase* busTypes[] = { &DALHAL::Sys_SPI::RegistryDefine, nullptr };
            constexpr SchemaStringUID_Path busField = {"bus", FieldPolicy::Required, Gui::Dropdown, busTypes}; // the uid of a SPI item
            constexpr SchemaHardwarePin csField = {"cs", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};
            constexpr SchemaHardwarePin irqField = {"irq", FieldPolicy::Optional, GPIO_manager::PinFunc::IN}; // else polled
            constexpr SchemaHardwarePin rstField = {"rst", FieldPolicy::Optional, GPIO_manager::PinFunc::OUT};
            constexpr SchemaUInt mhzField = {"mhz", FieldPolicy::Optional, (uint32_t)1, (uint32_t)80, (uint32_t)20};
            // static fallback when DHCP gives no address
            constexpr SchemaString ipField = {"ip", FieldPolicy::Optional};
            constexpr SchemaString gatewayField = {"gateway", FieldPolicy::Optional};
            constexpr SchemaString subnetField = {"subnet", FieldPolicy::Optional};
            constexpr SchemaString dnsField = {"dns", FieldPolicy::Optional};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &busField, &csField, &irqField, &rstField, &mhzField,
                &ipField, &gatewayField, &subnetField, &dnsField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"W5500", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
    }

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_W5500::RegistryDefine = { Create, &JsonSchema::Sys_W5500::Root };

    Device* Sys_W5500::Create(DeviceCreateContext& context) { return new Sys_W5500(context); }

    static std::string StringOrEmpty(const char* s) { return s ? std::string(s) : std::string(); }

    Sys_W5500::Sys_W5500(DeviceCreateContext& context) : Device(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));

        const char* bus = JsonSchema::Sys_W5500::busField.ExtractFrom(j);
        Device* d = (bus != nullptr) ? FindSystemSpiBus(bus) : nullptr;
        if (d == nullptr) {
            GlobalLogger.Error(F("sys cfg W5500 - no SPI item with this uid (define the bus first): "), bus ? bus : "");
            return;
        }
        const Sys_SPI* spi = static_cast<const Sys_SPI*>(d);
        if (!spi->open) { GlobalLogger.Error(F("sys cfg W5500 - its SPI bus is not open: "), bus); return; }

        Network::EthW5500Link::Config c;
        c.spiBus = spi->busIndex;
        c.sck = spi->sck; c.miso = spi->miso; c.mosi = spi->mosi;
        c.cs = JsonSchema::Sys_W5500::csField.ExtractFrom(j);
        c.irq = JsonSchema::Sys_W5500::irqField.ExtractFrom(j);
        c.rst = JsonSchema::Sys_W5500::rstField.ExtractFrom(j);
        c.mhz = JsonSchema::Sys_W5500::mhzField.ExtractFrom(j);
        c.fallbackIp = StringOrEmpty(JsonSchema::Sys_W5500::ipField.ExtractFrom(j));
        c.fallbackGateway = StringOrEmpty(JsonSchema::Sys_W5500::gatewayField.ExtractFrom(j));
        c.fallbackSubnet = StringOrEmpty(JsonSchema::Sys_W5500::subnetField.ExtractFrom(j));
        c.fallbackDns = StringOrEmpty(JsonSchema::Sys_W5500::dnsField.ExtractFrom(j));
        configured = Network::EthW5500Link::Configure(c); // locks the pins, Network::Begin starts the link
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
