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

#include "DALHAL_SPI_Master_DevicesRegistry.h"

#if defined(DALHAL_SPI_MASTER_SUPPORT)

// Available SPI device types here
#include <DALHAL/Devices/Display/SSD1306/DALHAL_Display_SSD1306.h>

namespace DALHAL {

    constexpr Registry::Item items[] = {
        {"SSD1306", &Display_SSD1306::RegistryDefine_SPI},
    };

    constexpr Registry::DeviceRegistry SPI_DeviceRegistry = {items, sizeof(items)/sizeof(items[0]), "SPI Master", "ROOT.SPI_MASTER"};
}

#endif
