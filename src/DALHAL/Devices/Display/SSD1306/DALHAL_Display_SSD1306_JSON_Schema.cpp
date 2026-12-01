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

#include "DALHAL_Display_SSD1306_JSON_Schema.h"

#include "DALHAL_Adafruit_SSD1306.h"
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Devices/I2C_Master/_DevicesRegistry/DALHAL_I2C_Master_DevicesRegistry.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfObjects.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringHexBytes.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringSizeConstrained.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Consumer.h>
#include <DALHAL/Devices/_Registry/DALHAL_DevicesRegistry.h>

#include "DALHAL_Display_SSD1306.h"
#include "DALHAL_Display_SSD1306_Element.h"

#include "DALHAL_Display_SSD1306_Element_JSON_Schema.h"

namespace DALHAL {

    namespace JsonSchema {

        namespace Display_SSD1306 {

            constexpr SchemaUInt widthField = {"width", FieldPolicy::Required, (uint32_t)8, (uint32_t)128, (uint32_t)128};
            constexpr SchemaUInt heightField = {"height", FieldPolicy::Required, (uint32_t)8, (uint32_t)64, (uint32_t)64};
            constexpr SchemaUInt textsizeField = {"textsize", FieldPolicy::Optional, (uint32_t)1, (uint32_t)64, (uint32_t)1};
            constexpr SchemaStringHexBytes addrField = {"addr", FieldPolicy::Required, "3C", 1};

            constexpr SchemaArrayOfObjects itemsField = {"items", FieldPolicy::Required, Gui::UseInline, &JsonSchema::Display_SSD1306_Element::Root, EmptyPolicy::Error };

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &widthField,
                &heightField,
                &textsizeField,
                &addrField,
                &itemsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "Display_SSD1306",
                fields,
                nullptr, // no modes
                nullptr,  // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

#if defined(DALHAL_SPI_MASTER_SUPPORT)
            // on a SPI node: the display's own pins instead of the address (sck/mosi are the node's)
            constexpr SchemaHardwarePin csField = {"cs", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};
            constexpr SchemaHardwarePin dcField = {"dc", FieldPolicy::Required, GPIO_manager::PinFunc::OUT};
            constexpr SchemaHardwarePin rstField = {"rst", FieldPolicy::Optional, GPIO_manager::PinFunc::OUT};
            constexpr SchemaUInt mhzField = {"mhz", FieldPolicy::Optional, (uint32_t)1, (uint32_t)10, (uint32_t)8}; // SSD1306: 10 MHz max

            constexpr const SchemaTypeBase* fields_SPI[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &widthField,
                &heightField,
                &textsizeField,
                &csField,
                &dcField,
                &rstField,
                &mhzField,
                &itemsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root_SPI = {
                "Display_SSD1306_SPI",
                fields_SPI,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };
#endif

            void Extractors::Apply(const DALHAL::I2C_Master_CreateFunctionContext& context, DALHAL::Display_SSD1306* out) {
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(*(context.jsonObjItem)));

                uint32_t width = JsonSchema::Display_SSD1306::widthField.ExtractFrom(*(context.jsonObjItem));
                uint32_t height = JsonSchema::Display_SSD1306::heightField.ExtractFrom(*(context.jsonObjItem));
                const char* addrStr = JsonSchema::Display_SSD1306::addrField.ExtractFrom(*(context.jsonObjItem));
                uint8_t addr = static_cast<uint8_t>(std::strtoul(addrStr, nullptr, 16));
                uint8_t textSize = JsonSchema::Display_SSD1306::textsizeField.ExtractFrom(*(context.jsonObjItem));

                // -1 = no reset pin; 400 kHz while the display is written (Adafruit's default), then back to the bus
                // clock (Adafruit's default is 100 kHz, which overwrote the I2C freq of the cfg and #speed)
                out->display = new Adafruit_SSD1306(width, height, context.bus.Wire(), -1, 400000UL, context.bus.Freq());
                out->display->setTextSize(textSize);
                Start(context, out, addr);
            }

#if defined(DALHAL_SPI_MASTER_SUPPORT)
            void Extractors::Apply_SPI(const DALHAL::SPI_Master_CreateFunctionContext& context, DALHAL::Display_SSD1306* out) {
                const JsonVariant& j = *(context.jsonObjItem);
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
                const uint32_t width = widthField.ExtractFrom(j);
                const uint32_t height = heightField.ExtractFrom(j);
                const int cs = csField.ExtractFrom(j);
                const int dc = dcField.ExtractFrom(j);
                const int rst = rstField.ExtractFrom(j); // -1 = none
                const uint32_t mhz = mhzField.ExtractFrom(j);
                out->display = new Adafruit_SSD1306(width, height, &context.spi, (int8_t)dc, (int8_t)rst, (int8_t)cs, mhz * 1000000UL);
                out->display->setTextSize((uint8_t)textsizeField.ExtractFrom(j));
                Start(context, out, 0);
            }
#endif

            void Extractors::Start(const DALHAL::DeviceCreateContext& context, DALHAL::Display_SSD1306* out, uint8_t addr) {
                // textsize was set before (begin keeps it)
                delay(200);
                // SPI: addr 0, reset with the rst pin when there is one, the bus was begun by the SPI node
                if (out->display->begin(SSD1306_SWITCHCAPVCC, addr, true, out->onSpi == false))
                {
                    out->display->clearDisplay();
                    out->display->setTextColor(SSD1306_WHITE);
                    out->display->setCursor(0,0);
                    out->display->display(); // <--- push buffer to screen
                }
                else if (out->onSpi)
                {
                    GlobalLogger.Error(F("SSD1306 (SPI) did not start (no memory for the frame buffer): "), decodeUID(out->uid).c_str());
                }
                else
                {
                    // no answer on the address, or the frame buffer could not be allocated (width * height / 8 bytes)
                    GlobalLogger.Error(F("SSD1306 did not start (no answer or no memory), address: "), std::to_string(addr).c_str());
                }

                const JsonArray& items = JsonSchema::Display_SSD1306::itemsField.GetValidatedJsonArray(*(context.jsonObjItem));

                int itemCount = items.size();
                // first pass count valid items
                out->elementCount = 0;
                for (int i=0;i<itemCount;i++) {
                    if (Device::DisabledOrCommentItem(items[i])) { continue; }
                    out->elementCount++;
                }
                // second pass actually create the devices
                out->elements = new Device*[out->elementCount]();
                int index = 0;
                DeviceCreateContext createContext;
                createContext.deviceType = "Display_SSD1306_Element";
                for (int i=0;i<itemCount;i++) {
                    JsonVariant item = items[i]; // by value, operator[] returns a temporary proxy
                    if (Device::DisabledOrCommentItem(item)) { continue; }
                    createContext.jsonObjItem = &item;
                    out->elements[index++] = new DALHAL::Display_SSD1306_Element(createContext);
                }
            }

        }

    }

}