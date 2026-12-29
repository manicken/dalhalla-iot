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

#include "DALHAL_FX_RP2040.h"
#if defined(DALHAL_DEVICE_FX_RP2040)

#include <cstring>

#include "DALHAL_FX_RP2040_JSON_Schema.h"

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_String.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringAnyOfArrayConstrained.h> // also ByArrayConstraints
#include <DALHAL/Devices/SWD_Bridge/DALHAL_SWD_Bridge.h> // defines DALHAL_DEVICE_SWD_BRIDGE when the SWD driver exists
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace FX_RP2040 {

            namespace PinFunc = GPIO_manager::PinFunc;

            // the FX link (UART 8N1)
            constexpr SchemaHardwarePin rxPinField = {"rxpin", FieldPolicy::Required, (PinFunc::UART | PinFunc::IN)};
            constexpr SchemaHardwarePin txPinField = {"txpin", FieldPolicy::Required, (PinFunc::UART | PinFunc::OUT)};
            constexpr SchemaUInt uartField = {"uart", FieldPolicy::Optional, (uint32_t)0, (uint32_t)(DALHAL_UART_PORT_COUNT - 1), (uint32_t)DALHAL_UART_DEFAULT_PORT}; // the UART port (min, max, default)
            constexpr SchemaUInt baudField = {"baud", FieldPolicy::Optional, (uint32_t)9600, (uint32_t)5000000, (uint32_t)2000000};
            // RUN of the RP2040: pulled low for a hard reset (else an input, the RP2040 board has the pull-up)
            constexpr SchemaHardwarePin runPinField = {"runpin", FieldPolicy::Optional, PinFunc::OUT};
            // the uid of an SWD_BRIDGE on the same RP2040: the link waits while it flashes
#if defined(DALHAL_DEVICE_SWD_BRIDGE)
            constexpr const Registry::DefineBase* swdTypes[] = { &DALHAL::SWD_Bridge::RegistryDefine, nullptr };
            constexpr SchemaStringUID_Path swdField = {"swd", FieldPolicy::Optional, Gui::Dropdown, swdTypes};
#endif
            // an FX VM effect (.fxb in LittleFS) sent to the RP2040, absent = its built-in effect
            constexpr SchemaString fxField = {"fx", FieldPolicy::Optional};
            // the settings sent to the RP2040 (FX_LINK_PROTOCOL.md 5.2); the RP2040 caps maxbrightness itself too
            constexpr SchemaUInt brightnessField = {"brightness", FieldPolicy::Optional, (uint32_t)0, (uint32_t)255, (uint32_t)255};
            constexpr SchemaUInt maxBrightnessField = {"maxbrightness", FieldPolicy::Optional, (uint32_t)0, (uint32_t)255, (uint32_t)32};
            constexpr SchemaUInt fpsField = {"fps", FieldPolicy::Optional, (uint32_t)1, (uint32_t)100, (uint32_t)50};
            constexpr SchemaBool onField = {"on", FieldPolicy::Optional, true};
            // the wiring: the first LEDs of every strand kept dark (e.g. lying on the ground to the pole), reverse =
            // the strands are fed from the far end (the effect's i = 0 stays the top of the tree)
            constexpr SchemaUInt skipField = {"skip", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1000, (uint32_t)0};
            constexpr SchemaBool reverseField = {"reverse", FieldPolicy::Optional, false};
            // the LED type: the byte order of every strand, "GRB" (WS2812) for all, or a list from strand 0
            // ("GRB,RBG,RBG", the strands after it GRB); GRB RGB RBG GBR BRG BGR (FX_RP2040::ParseColorOrder)
            constexpr SchemaString colorOrderField = {"colorOrder", FieldPolicy::Optional, "GRB"};
            // the bit timing of all 16 strands (one PIO program on the RP2040): ws2812 (800 kHz) or apa106 (APA106 /
            // PT9823, T1H 1.36 us); FX_RP2040::TIMING_NAMES
            constexpr ByArrayConstraints timingConstraints = {DALHAL::FX_RP2040::TIMING_NAMES, ByArrayConstraints::Policy::IgnoreCase};
            constexpr SchemaStringAnyOfArrayConstrained timingField = {"timing", FieldPolicy::Optional, "ws2812", &timingConstraints};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &rxPinField,
                &txPinField,
                &uartField,
                &baudField,
                &runPinField,
#if defined(DALHAL_DEVICE_SWD_BRIDGE)
                &swdField,
#endif
                &fxField,
                &brightnessField,
                &maxBrightnessField,
                &fpsField,
                &onField,
                &skipField,
                &reverseField,
                &colorOrderField,
                &timingField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "FX_RP2040",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::FX_RP2040* out) {
                const JsonVariant& j = *(context.jsonObjItem);
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
                out->rxPin = (uint8_t)rxPinField.ExtractFrom(j);
                out->txPin = (uint8_t)txPinField.ExtractFrom(j);
                out->uartPort = (uint8_t)uartField.ExtractFrom(j);
                out->baud = baudField.ExtractFrom(j);
                out->runPin = (int)runPinField.ExtractFrom(j); // -1 when absent
#if defined(DALHAL_DEVICE_SWD_BRIDGE)
                const char* swd = swdField.ExtractFrom(j);
                if (swd != nullptr) { strncpy(out->swdUid, swd, sizeof(out->swdUid) - 1); out->swdUid[sizeof(out->swdUid) - 1] = '\0'; }
#endif
                const char* fx = fxField.ExtractFrom(j);
                if (fx != nullptr) { strncpy(out->fxPath, fx, sizeof(out->fxPath) - 1); out->fxPath[sizeof(out->fxPath) - 1] = '\0'; }
                out->brightness = (uint8_t)brightnessField.ExtractFrom(j);
                out->maxBrightness = (uint8_t)maxBrightnessField.ExtractFrom(j);
                out->fps = (uint8_t)fpsField.ExtractFrom(j);
                out->on = onField.ExtractFrom(j);
                out->skip = (uint16_t)skipField.ExtractFrom(j);
                out->reverse = reverseField.ExtractFrom(j);
                const int timing = DALHAL::FX_RP2040::ParseTiming(timingField.ExtractFrom(j)); // validated: a known name
                out->timing = timing > 0 ? (uint8_t)timing : 0;
                const char* order = colorOrderField.ExtractFrom(j);
                if (!DALHAL::FX_RP2040::ParseColorOrder(order, out->colorOrder, out->colorOrderCount)) {
                    GlobalLogger.Warn(F("FX_RP2040 - colorOrder not valid (GRB RGB RBG GBR BRG BGR, comma separated, at most 16), all GRB: "), order);
                    DALHAL::FX_RP2040::ParseColorOrder(nullptr, out->colorOrder, out->colorOrderCount);
                }
            }

        }

    }

}

#endif
