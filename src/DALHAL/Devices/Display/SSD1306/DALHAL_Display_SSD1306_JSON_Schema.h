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

#include <cstdint>

namespace DALHAL {

    // forward declarations
    class Display_SSD1306; 
    struct I2C_Master_CreateFunctionContext;
    struct SPI_Master_CreateFunctionContext;
    struct DeviceCreateContext;

    namespace JsonSchema {

        // forward declaration
        struct JsonObjectSchema;

        namespace Display_SSD1306 {

            extern const JsonObjectSchema Root;
            extern const JsonObjectSchema Root_SPI; // on a SPI node (ESP32)

            struct Extractors final {
                /** used by the device class */
                static void Apply(const DALHAL::I2C_Master_CreateFunctionContext& context, DALHAL::Display_SSD1306* out);
                static void Apply_SPI(const DALHAL::SPI_Master_CreateFunctionContext& context, DALHAL::Display_SSD1306* out);
                /** after the display is created: begin, then the elements */
                static void Start(const DALHAL::DeviceCreateContext& context, DALHAL::Display_SSD1306* out, uint8_t addr);
            };

        }

    }

}