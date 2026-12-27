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

#include "DALHAL_Sys_SD_SDMMC_JSON_Schema.h"
#include "DALHAL_Sys_SD_SDMMC.h"

#if defined(DALHAL_PLATFORM_ESP32) || defined(ARDUINO_TEENSY41)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace Sys_SD_SDMMC {

#if defined(DALHAL_PLATFORM_ESP32)
            constexpr SchemaUInt widthField = {"width", FieldPolicy::Optional, (uint32_t)1, (uint32_t)4, (uint32_t)4};
            constexpr SchemaHardwarePin pullupField = {"pullup", FieldPolicy::Optional, GPIO_manager::PinFunc::OUT}; // a GPIO that powers the pull-ups

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &widthField, &pullupField,
                nullptr,
            };
#else
            // Teensy 4.1: the built-in slot, its pins are not GPIOs of the board (nothing to set)
            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                nullptr,
            };
#endif

            constexpr JsonObjectSchema Root = {"SD_SDMMC", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_SD_SDMMC* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                out->config = Drivers::SD_Card::DefaultConfig();
                out->config.mode = Drivers::SD_Card::Config::Mode::Sdmmc;
#if defined(DALHAL_PLATFORM_ESP32)
                out->config.maxWidth = (uint8_t)widthField.ExtractFrom(j);
                if (out->config.maxWidth != 1 && out->config.maxWidth != 4) { GlobalLogger.Error(F("sys cfg SD_SDMMC - width must be 1 or 4")); return; }
                out->config.pullupPin = pullupField.ExtractFrom(j);
#endif
                out->configOk = true;
            }

        }

    }

}

#endif
