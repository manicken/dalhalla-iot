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

// The device types of the SPI node of /hal/cfg.json (DALHAL_SPI_Master.h). ESP32 family only (Arduino and ESP-IDF).
#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_ESP32)
#define DALHAL_SPI_MASTER_SUPPORT

#include <SPI.h> // Arduino core, ESP-IDF: ports/esp-idf/SPI (SPIClass on Drivers::SPI_Bus)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

namespace DALHAL {

    extern const Registry::DeviceRegistry SPI_DeviceRegistry;

    struct SPI_Master_CreateFunctionContext : DeviceCreateContext {
        SPIClass& spi; // the SPI node's bus; a device drives its own CS (and DC etc.) pins
        SPI_Master_CreateFunctionContext(SPIClass& spi) : DeviceCreateContext(), spi(spi) {}
    };

}

#endif
