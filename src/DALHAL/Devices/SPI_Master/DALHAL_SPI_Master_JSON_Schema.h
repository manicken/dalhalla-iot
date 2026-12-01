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

#pragma once

namespace DALHAL {

    // forward declarations
    class SPI_Master;
    struct DeviceCreateContext;

    namespace JsonSchema {

        struct JsonObjectSchema; // forward declaration

        namespace SPI_Master {

            extern const JsonObjectSchema Root;

            struct Extractors final {
                /** used by the device class */
                static void Apply(DALHAL::DeviceCreateContext& context, DALHAL::SPI_Master* out);
                /** the modes: own pins (opens a bus), or a SPI bus of /sys/cfg.json ("sys") */
                static void Apply_PinsMode(const DALHAL::DeviceCreateContext& context, void* out);
                static void Apply_SysMode(const DALHAL::DeviceCreateContext& context, void* out);
            };

        }

    }

}
