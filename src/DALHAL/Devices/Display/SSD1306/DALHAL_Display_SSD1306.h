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


#include <string>

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>

#include "DALHAL_Display_SSD1306_Element.h"

// Display
#include "DALHAL_Adafruit_SSD1306.h" // Adafruit_GFX + Adafruit_SSD1306 (ESP-IDF: see there)
#include <DALHAL/Devices/I2C_Master/_DevicesRegistry/DALHAL_I2C_Master_DevicesRegistry.h>
#include <DALHAL/Devices/SPI_Master/_DevicesRegistry/DALHAL_SPI_Master_DevicesRegistry.h> // DALHAL_SPI_MASTER_SUPPORT (ESP32)
#include <DALHAL/Core/Types/DALHAL_Registry.h>

#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>
#if USING_REACTIVE(_TEMPLATE_)
#include "DALHAL_Display_SSD1306_Reactive.h"
using Display_SSD1306_DeviceBase = DALHAL::Display_SSD1306_Reactive;
#else
using Display_SSD1306_DeviceBase = DALHAL::Device;
#endif

namespace DALHAL {

    namespace JsonSchema { namespace Display_SSD1306 { struct Extractors; } } // forward declaration

    class Display_SSD1306 : public Display_SSD1306_DeviceBase {
        friend struct JsonSchema::Display_SSD1306::Extractors; // allow access to private memebers of this class from the schema extractor
        
    public: // public static fields and exposed external structures
        static const I2C_RegistryDefine RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        static bool HasAddress(uint8_t addr);
#if defined(DALHAL_SPI_MASTER_SUPPORT)
        /** the same display on a SPI node: cs, dc, rst pins instead of the I2C address */
        static const Registry::DefineBase RegistryDefine_SPI;
        static Device* Create_SPI(DeviceCreateContext& context);
#endif

    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::Exec> execFunctions[];
        static const FunctionEntry<FunctionTypes::WriteString> writeStringFunctions[];

        static HALOperationResult display_update(Device* device);
        static HALOperationResult display_clear(Device* device);
        static HALOperationResult setCursor(Device* device, const ZeroCopyString& zcParams, StringBuilderStreamer& sbs);
        static HALOperationResult addText(Device* device, const ZeroCopyString& zcParams, StringBuilderStreamer& sbs);
        static HALOperationResult printText(Device* device, const ZeroCopyString& zcParams, StringBuilderStreamer& sbs);

    private:
        Adafruit_SSD1306* display = nullptr;

        Device** elements = nullptr;
        int elementCount = 0;
        bool onSpi = false; // created by a SPI node (RegistryDefine_SPI)

    public:        
        Display_SSD1306(I2C_Master_CreateFunctionContext& context);
#if defined(DALHAL_SPI_MASTER_SUPPORT)
        Display_SSD1306(SPI_Master_CreateFunctionContext& context);
#endif
        ~Display_SSD1306() override;

        const Registry::DefineBase* GetRegistryDefine() override;

        DeviceFindResult findDevice(UIDPath& path, Device*& outDevice) override;
        void loop() override;

        
        void PrintTo(StringBuilderStreamer& sbs) override;
        
    };
}