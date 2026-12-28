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

#include "DALHAL_Sys_W5500_JSON_Schema.h"
#include "DALHAL_Sys_W5500.h"

#if defined(DALHAL_SYS_W5500)

#include <string>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // FindSystemSpiBus
#include <DALHAL/Devices/System/Sys_SPI/DALHAL_Sys_SPI.h>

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

#if !defined(DALHAL_PLATFORM_TEENSY4)
            static std::string StringOrEmpty(const char* s) { return s ? std::string(s) : std::string(); }
#endif

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_W5500* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));

                const char* bus = busField.ExtractFrom(j);
                Device* d = (bus != nullptr) ? FindSystemSpiBus(bus) : nullptr; // the buses are created first
                if (d == nullptr) {
                    GlobalLogger.Error(F("sys cfg W5500 - no SPI item with this uid (define the bus first): "), bus ? bus : "");
                    return;
                }
                const DALHAL::Sys_SPI* spi = static_cast<const DALHAL::Sys_SPI*>(d);
                if (!spi->open) { GlobalLogger.Error(F("sys cfg W5500 - its SPI bus is not open: "), bus); return; }

#if defined(DALHAL_PLATFORM_TEENSY4)
                // the QNEthernet W5500 driver uses SPI (bus 0) only, the SPI item opened it (pins) for it
                if (spi->busIndex != 0) {
                    GlobalLogger.Error(F("sys cfg W5500 - on Teensy only on SPI bus 0 (SPI): "), bus);
                    return;
                }
                if (!j["mhz"].isNull() || ipField.ExtractFrom(j) != nullptr)
                    GlobalLogger.Warn(F("sys cfg W5500 - mhz and the static fallback are not used on Teensy yet"));
                out->config.cs = csField.ExtractFrom(j);
                out->config.rst = rstField.ExtractFrom(j);
                out->config.irq = irqField.ExtractFrom(j);
                out->config.sck = spi->sck; out->config.miso = spi->miso; out->config.mosi = spi->mosi;
                out->configOk = true;
#else
                Network::EthW5500Link::Config& c = out->config;
                c.spiBus = spi->busIndex;
                c.sck = spi->sck; c.miso = spi->miso; c.mosi = spi->mosi;
                c.cs = csField.ExtractFrom(j);
                c.irq = irqField.ExtractFrom(j);
                c.rst = rstField.ExtractFrom(j);
                c.mhz = mhzField.ExtractFrom(j);
                c.fallbackIp = StringOrEmpty(ipField.ExtractFrom(j));
                c.fallbackGateway = StringOrEmpty(gatewayField.ExtractFrom(j));
                c.fallbackSubnet = StringOrEmpty(subnetField.ExtractFrom(j));
                c.fallbackDns = StringOrEmpty(dnsField.ExtractFrom(j));
                out->configOk = true;
#endif
            }

        }

    }

}

#endif
