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

// /sys/cfg.json items SD_SDMMC and SD_SPI: the SD card (Drivers::SD_Card), mounted at boot (DALHAL_SystemDevices.h)

#include "DALHAL_SystemDevices.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

namespace DALHAL {

    namespace JsonSchema {
        namespace Sys_SD_SDMMC {
            constexpr SchemaUInt widthField = {"width", FieldPolicy::Optional, (uint32_t)1, (uint32_t)4, (uint32_t)4};
            constexpr SchemaHardwarePin pullupField = {"pullup", FieldPolicy::Optional, GPIO_manager::PinFunc::OUT};
            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &widthField, &pullupField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"SD_SDMMC", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
        namespace Sys_SD_SPI {
#if defined(DALHAL_BACKEND_ESPIDF)
            constexpr const Registry::DefineBase* spiTypes[] = { &DALHAL::Sys_SPI::RegistryDefine, nullptr };
#else
            constexpr const Registry::DefineBase* const* spiTypes = nullptr; // SD_SPI is registered with ESP-IDF only
#endif
            constexpr SchemaStringUID_Path spiField = {"spi", FieldPolicy::Required, Gui::Dropdown, spiTypes};
            constexpr SchemaHardwarePin csField = {"cs", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};
            constexpr SchemaUInt khzField = {"khz", FieldPolicy::Optional, (uint32_t)400, (uint32_t)40000, (uint32_t)20000};
            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &spiField, &csField, &khzField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"SD_SPI", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
    }

    void Sys_SD_Base::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("bus"), Drivers::SD_Card::BusName());
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), mounted ? F("mounted") : F("no card"));
        if (mounted) {
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("totalMB"), (uint32_t)(Drivers::SD_Card::TotalBytes() / (1024 * 1024)));
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("usedMB"), (uint32_t)(Drivers::SD_Card::UsedBytes() / (1024 * 1024)));
        }
    }

    // ---------------- SD_SDMMC ----------------

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_SD_SDMMC::RegistryDefine = { Create, &JsonSchema::Sys_SD_SDMMC::Root };

    Device* Sys_SD_SDMMC::Create(DeviceCreateContext& context) { return new Sys_SD_SDMMC(context); }

    Sys_SD_SDMMC::Sys_SD_SDMMC(DeviceCreateContext& context) : Sys_SD_Base(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
        Drivers::SD_Card::Config c = Drivers::SD_Card::DefaultConfig();
        c.mode = Drivers::SD_Card::Config::Mode::Sdmmc;
        c.maxWidth = (uint8_t)JsonSchema::Sys_SD_SDMMC::widthField.ExtractFrom(j);
        if (c.maxWidth != 1 && c.maxWidth != 4) { GlobalLogger.Error(F("sys cfg SD_SDMMC - width must be 1 or 4")); return; }
        c.pullupPin = JsonSchema::Sys_SD_SDMMC::pullupField.ExtractFrom(j);
        mounted = Drivers::SD_Card::Begin(c);
    }

    // ---------------- SD_SPI ----------------

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_SD_SPI::RegistryDefine = { Create, &JsonSchema::Sys_SD_SPI::Root };

    Device* Sys_SD_SPI::Create(DeviceCreateContext& context) { return new Sys_SD_SPI(context); }

    Sys_SD_SPI::Sys_SD_SPI(DeviceCreateContext& context) : Sys_SD_Base(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
#if defined(DALHAL_BACKEND_ESPIDF)
        const char* spiUid = JsonSchema::Sys_SD_SPI::spiField.ExtractFrom(j);
        Device* d = FindSystemSpiBus(spiUid);
        if (d == nullptr) {
            GlobalLogger.Error(F("sys cfg SD_SPI - \"spi\" must be the uid of a SPI item: "), spiUid ? spiUid : "");
            return;
        }
        const Sys_SPI* spi = static_cast<const Sys_SPI*>(d);
        if (!spi->open) { GlobalLogger.Error(F("sys cfg SD_SPI - its SPI bus is not open: "), spiUid); return; }
        Drivers::SD_Card::Config c = Drivers::SD_Card::DefaultConfig();
        c.mode = Drivers::SD_Card::Config::Mode::Spi;
        c.spiBus = spi->busIndex;
        c.sck = spi->sck; c.miso = spi->miso; c.mosi = spi->mosi;
        c.cs = JsonSchema::Sys_SD_SPI::csField.ExtractFrom(j);
        c.khz = JsonSchema::Sys_SD_SPI::khzField.ExtractFrom(j);
        mounted = Drivers::SD_Card::Begin(c);
#else
        GlobalLogger.Error(F("sys cfg SD_SPI - needs the ESP-IDF backend"));
#endif
    }
}

#endif
