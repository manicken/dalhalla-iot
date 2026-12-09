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

#include "DALHAL_UART_Bridge_JSON_Schema.h"
#include "DALHAL_UART_Bridge.h"

#if defined(DALHAL_DEVICE_UART_BRIDGE)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace UART_Bridge {

            constexpr SchemaHardwarePin rxpinField = {"rxpin", FieldPolicy::Required, (GPIO_manager::PinFunc::UART | GPIO_manager::PinFunc::IN)};
            constexpr SchemaHardwarePin txpinField = {"txpin", FieldPolicy::Required, (GPIO_manager::PinFunc::UART | GPIO_manager::PinFunc::OUT)};
            constexpr SchemaUInt uartField = {"uart", FieldPolicy::Optional, (uint32_t)0, (uint32_t)(DALHAL_UART_PORT_COUNT - 1), (uint32_t)DALHAL_UART_DEFAULT_PORT}; // the UART port (min, max, default)
            constexpr SchemaUInt baudField = {"baud", FieldPolicy::Optional, (uint32_t)300, (uint32_t)5000000, (uint32_t)115200};
            constexpr SchemaUInt tcpPortField = {"tcpPort", FieldPolicy::Optional, (uint32_t)0, (uint32_t)65535, (uint32_t)0}; // 0 = no raw TCP
            constexpr SchemaBool wsField = {"ws", FieldPolicy::Optional, true}; // ws://<ip>/uart/<uid>
            constexpr SchemaUInt maxClientsField = {"maxClients", FieldPolicy::Optional, (uint32_t)1, (uint32_t)DALHAL_UART_BRIDGE_MAX_CLIENTS, (uint32_t)4}; // TCP + WebSocket together

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &uartField,
                &rxpinField,
                &txpinField,
                &baudField,
                &tcpPortField,
                &wsField,
                &maxClientsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "UART_BRIDGE",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::UART_Bridge* out) {
                const JsonVariant& j = *(context.jsonObjItem);
                const char* uid_cStr = JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j);
                out->uid = encodeUID(uid_cStr);
                out->uartPort = (uint8_t)uartField.ExtractFrom(j);
                out->rxPin = (uint8_t)rxpinField.ExtractFrom(j);
                out->txPin = (uint8_t)txpinField.ExtractFrom(j);
                out->cfgBaud = baudField.ExtractFrom(j);
                out->tcpPort = (uint16_t)tcpPortField.ExtractFrom(j);
                out->wsEnabled = wsField.ExtractFrom(j);
                out->maxClients = (uint8_t)maxClientsField.ExtractFrom(j);
            }

        }

    }

}

#endif
