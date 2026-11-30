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

// /sys/cfg.json item SD: the SD card (Drivers::SD_Card), mounted at boot (DALHAL_SystemDevices.h)

#include "DALHAL_SystemDevices.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <cstring>
#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

namespace DALHAL {

    namespace JsonSchema {
        namespace Sys_SD {
            // "auto" (the boot autodetect), "sdmmc", or the uid of a SPI item (ESP-IDF)
            constexpr SchemaString busField = {"bus", FieldPolicy::Optional, "auto"};
            constexpr SchemaHardwarePin csField = {"cs", FieldPolicy::Optional, GPIO_manager::PinFunc::OUT};
            constexpr SchemaUInt khzField = {"khz", FieldPolicy::Optional, (uint32_t)400, (uint32_t)40000, (uint32_t)20000};
            constexpr SchemaUInt widthField = {"width", FieldPolicy::Optional, (uint32_t)1, (uint32_t)4, (uint32_t)4};
            constexpr SchemaHardwarePin pullupField = {"pullup", FieldPolicy::Optional, GPIO_manager::PinFunc::OUT};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &busField, &csField, &khzField, &widthField, &pullupField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"SD", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
    }

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_SD::RegistryDefine = { Create, &JsonSchema::Sys_SD::Root };

    Device* Sys_SD::Create(DeviceCreateContext& context) { return new Sys_SD(context); }

    Sys_SD::Sys_SD(DeviceCreateContext& context) : Device(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));

        Drivers::SD_Card::Config c = Drivers::SD_Card::DefaultConfig();
        const char* bus = JsonSchema::Sys_SD::busField.ExtractFrom(j);
        c.maxWidth = (uint8_t)JsonSchema::Sys_SD::widthField.ExtractFrom(j);
        if (c.maxWidth != 1 && c.maxWidth != 4) {
            GlobalLogger.Error(F("sys cfg SD - width must be 1 or 4"));
            return;
        }
        c.pullupPin = JsonSchema::Sys_SD::pullupField.ExtractFrom(j);
        if (bus == nullptr || strcmp(bus, "auto") == 0) {
            c.mode = Drivers::SD_Card::Config::Mode::Auto;
            c.cs = -1; // no SPI probe in auto mode from the sys cfg: a SPI card is given with its bus
        } else if (strcmp(bus, "sdmmc") == 0) {
            c.mode = Drivers::SD_Card::Config::Mode::Sdmmc;
        } else {
#if defined(DALHAL_BACKEND_ESPIDF)
            Device* d = FindSystemSpiBus(bus);
            if (d == nullptr) {
                GlobalLogger.Error(F("sys cfg SD - no SPI item with this uid (define the bus first): "), bus);
                return;
            }
            const Sys_SPI* spi = static_cast<const Sys_SPI*>(d);
            if (!spi->open) { GlobalLogger.Error(F("sys cfg SD - its SPI bus is not open: "), bus); return; }
            c.mode = Drivers::SD_Card::Config::Mode::Spi;
            c.spiBus = spi->busIndex;
            c.sck = spi->sck; c.miso = spi->miso; c.mosi = spi->mosi;
            c.cs = JsonSchema::Sys_SD::csField.ExtractFrom(j);
            c.khz = JsonSchema::Sys_SD::khzField.ExtractFrom(j);
            if (c.cs < 0) { GlobalLogger.Error(F("sys cfg SD - a SPI card needs \"cs\"")); return; }
#else
            GlobalLogger.Error(F("sys cfg SD - SPI from the sys cfg needs the ESP-IDF backend, use \"auto\"/\"sdmmc\": "), bus);
            return;
#endif
        }
        mounted = Drivers::SD_Card::Begin(c);
    }

    void Sys_SD::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("bus"), Drivers::SD_Card::BusName());
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), mounted ? F("mounted") : F("no card"));
        if (mounted) {
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("totalMB"), (uint32_t)(Drivers::SD_Card::TotalBytes() / (1024 * 1024)));
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("usedMB"), (uint32_t)(Drivers::SD_Card::UsedBytes() / (1024 * 1024)));
        }
    }
}

#endif
