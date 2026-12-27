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

#include "DALHAL_Sys_SPI_JSON_Schema.h"
#include "DALHAL_Sys_SPI.h"

#if defined(DALHAL_SPI_BUS)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace Sys_SPI {

#if defined(DALHAL_PLATFORM_TEENSY4)
            constexpr SchemaUInt busField = {"bus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)2, (uint32_t)0}; // SPI, SPI1, SPI2
#else
            constexpr SchemaUInt busField = {"bus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0}; // Drivers::SPI_Bus index
#endif
            constexpr SchemaHardwarePin sckField = {"sck", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};
            constexpr SchemaHardwarePin misoField = {"miso", FieldPolicy::Required, GPIO_manager::PinFunc::IN};
            constexpr SchemaHardwarePin mosiField = {"mosi", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &busField, &sckField, &misoField, &mosiField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {"SPI", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_SPI* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                out->busIndex = (uint8_t)busField.ExtractFrom(j);
                out->sck = sckField.ExtractFrom(j);
                out->miso = misoField.ExtractFrom(j);
                out->mosi = mosiField.ExtractFrom(j);
            }

        }

    }

}

#endif
