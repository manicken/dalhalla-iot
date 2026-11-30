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

// /sys/cfg.json item SPI: a SPI bus, opened at boot, SD and W5500 refer to it by its uid (DALHAL_SystemDevices.h)

#include "DALHAL_SystemDevices.h"

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)

#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

namespace DALHAL {

    namespace JsonSchema {
        namespace Sys_SPI {
            constexpr SchemaUInt busField = {"bus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0}; // Drivers::SPI_Bus index
            constexpr SchemaHardwarePin sckField = {"sck", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};
            constexpr SchemaHardwarePin misoField = {"miso", FieldPolicy::Required, GPIO_manager::PinFunc::IN};
            constexpr SchemaHardwarePin mosiField = {"mosi", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &busField, &sckField, &misoField, &mosiField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"SPI", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
    }

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_SPI::RegistryDefine = { Create, &JsonSchema::Sys_SPI::Root };

    Device* Sys_SPI::Create(DeviceCreateContext& context) { return new Sys_SPI(context); }

    Sys_SPI::Sys_SPI(DeviceCreateContext& context) : Device(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
        busIndex = (uint8_t)JsonSchema::Sys_SPI::busField.ExtractFrom(j);
        sck = JsonSchema::Sys_SPI::sckField.ExtractFrom(j);
        miso = JsonSchema::Sys_SPI::misoField.ExtractFrom(j);
        mosi = JsonSchema::Sys_SPI::mosiField.ExtractFrom(j);
        open = Drivers::SPI_Bus::Open(busIndex, sck, miso, mosi) >= 0;
        if (!open) { GlobalLogger.Error(F("sys cfg SPI - the bus could not be opened, see the log")); return; }
        static const char OWNER[] = "SPI bus";
        const int pins[] = { sck, miso, mosi };
        for (int pin : pins) if (pin >= 0) GPIO_manager::ReserveSystemPin((uint8_t)pin, OWNER);
    }

    void Sys_SPI::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("bus"), (uint32_t)busIndex);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sck"), (int32_t)sck);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("miso"), (int32_t)miso);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("mosi"), (int32_t)mosi);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), open ? F("open") : F("error"));
    }
}

#endif
