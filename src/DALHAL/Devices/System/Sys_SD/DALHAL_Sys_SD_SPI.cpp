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

#include "DALHAL_Sys_SD_SPI.h"

#if defined(DALHAL_SPI_BUS) && defined(DALHAL_SD_CARD) // a SPI bus and the SD card driver (not on the Pico yet)


#include "DALHAL_Sys_SD_SPI_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_SD_SPI::RegistryDefine = { Create, &JsonSchema::Sys_SD_SPI::Root };

    Device* Sys_SD_SPI::Create(DeviceCreateContext& context) { return new Sys_SD_SPI(context); }

    Sys_SD_SPI::Sys_SD_SPI(DeviceCreateContext& context) : Sys_SD_Base(context.deviceType) {
        JsonSchema::Sys_SD_SPI::Extractors::Apply(context, this);
        Mount();
    }

}

#endif
