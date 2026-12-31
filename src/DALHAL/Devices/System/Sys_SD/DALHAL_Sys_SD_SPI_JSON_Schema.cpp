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

#include "DALHAL_Sys_SD_SPI_JSON_Schema.h"
#include "DALHAL_Sys_SD_SPI.h"

#if defined(DALHAL_SPI_BUS) && defined(DALHAL_SD_CARD) // a SPI bus and the SD card driver (not on the Pico yet)


#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // FindSystemSpiBus
#include <DALHAL/Devices/System/Sys_SPI/DALHAL_Sys_SPI.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace Sys_SD_SPI {

            constexpr const Registry::DefineBase* spiTypes[] = { &DALHAL::Sys_SPI::RegistryDefine, nullptr };
            constexpr SchemaStringUID_Path spiField = {"spi", FieldPolicy::Required, Gui::Dropdown, spiTypes}; // the uid of a SPI item
            constexpr SchemaHardwarePin csField = {"cs", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};
            constexpr SchemaUInt khzField = {"khz", FieldPolicy::Optional, (uint32_t)400, (uint32_t)40000, (uint32_t)20000};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &spiField, &csField, &khzField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {"SD_SPI", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_SD_SPI* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                const char* spiUid = spiField.ExtractFrom(j);
                Device* d = FindSystemSpiBus(spiUid); // the buses are created first (SystemConfig::Load)
                if (d == nullptr) {
                    GlobalLogger.Error(F("sys cfg SD_SPI - \"spi\" must be the uid of a SPI item: "), spiUid ? spiUid : "");
                    return;
                }
                const DALHAL::Sys_SPI* spi = static_cast<const DALHAL::Sys_SPI*>(d);
                if (!spi->open) { GlobalLogger.Error(F("sys cfg SD_SPI - its SPI bus is not open: "), spiUid); return; }
                out->config = Drivers::SD_Card::DefaultConfig();
                out->config.mode = Drivers::SD_Card::Config::Mode::Spi;
                out->config.spiBus = spi->busIndex;
                out->config.sck = spi->sck; out->config.miso = spi->miso; out->config.mosi = spi->mosi;
                out->config.cs = csField.ExtractFrom(j);
                out->config.khz = khzField.ExtractFrom(j);
                out->configOk = true;
            }

        }

    }

}

#endif
