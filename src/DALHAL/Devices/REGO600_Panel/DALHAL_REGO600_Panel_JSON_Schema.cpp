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

#include "DALHAL_REGO600_Panel.h"
#if defined(DALHAL_DEVICE_REGO600_PANEL)

#include "DALHAL_REGO600_Panel_JSON_Schema.h"

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace REGO600_Panel {

            namespace PinFunc = GPIO_manager::PinFunc;

            // the REGO600 side: this device is the slave 0x08
            constexpr SchemaHardwarePin regoSdaField = {"regosdapin", FieldPolicy::Required, (PinFunc::I2C | PinFunc::OUT | PinFunc::IN)};
            constexpr SchemaHardwarePin regoSckField = {"regosckpin", FieldPolicy::Required, (PinFunc::I2C | PinFunc::OUT | PinFunc::IN)};
            constexpr SchemaUInt regoBusField = {"regobus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0}; // the I2C port (min, max, default)
            // the panel side: this device is the master
            constexpr SchemaHardwarePin panelSdaField = {"panelsdapin", FieldPolicy::Required, (PinFunc::I2C | PinFunc::OUT | PinFunc::IN)};
            constexpr SchemaHardwarePin panelSckField = {"panelsckpin", FieldPolicy::Required, (PinFunc::I2C | PinFunc::OUT | PinFunc::IN)};
            constexpr SchemaUInt panelBusField = {"panelbus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)1};
            constexpr SchemaUInt panelFreqField = {"panelfreq", FieldPolicy::Optional, (uint32_t)10000, (uint32_t)400000, (uint32_t)100000};
            // the keep-alive of the bypass switch (toggles while the man in the middle runs)
            constexpr SchemaHardwarePin pulsePinField = {"pulsepin", FieldPolicy::Optional, PinFunc::OUT};
            constexpr SchemaUInt pulseHzField = {"pulsehz", FieldPolicy::Optional, (uint32_t)10, (uint32_t)500, (uint32_t)100};
            constexpr SchemaUInt pollMsField = {"pollms", FieldPolicy::Optional, (uint32_t)5, (uint32_t)1000, (uint32_t)20}; // ms between the reads of the panel
            constexpr SchemaUInt pressTimeField = {"presstime", FieldPolicy::Optional, (uint32_t)20, (uint32_t)10000, (uint32_t)200}; // ms a virtual button is held
            constexpr SchemaBool mitmField = {"mitm", FieldPolicy::Optional, true}; // false: start in the bypass (no pulses)

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &regoSdaField,
                &regoSckField,
                &regoBusField,
                &panelSdaField,
                &panelSckField,
                &panelBusField,
                &panelFreqField,
                &pulsePinField,
                &pulseHzField,
                &pollMsField,
                &pressTimeField,
                &mitmField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "REGO600_PANEL",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::REGO600_Panel* out) {
                const JsonVariant& j = *(context.jsonObjItem);
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
                out->regoSdaPin = (uint8_t)regoSdaField.ExtractFrom(j);
                out->regoSckPin = (uint8_t)regoSckField.ExtractFrom(j);
                out->regoBus = (uint8_t)regoBusField.ExtractFrom(j);
                out->panelSdaPin = (uint8_t)panelSdaField.ExtractFrom(j);
                out->panelSckPin = (uint8_t)panelSckField.ExtractFrom(j);
                out->panelBus = (uint8_t)panelBusField.ExtractFrom(j);
                out->panelFreq = panelFreqField.ExtractFrom(j);
                out->pulsePin = (int)pulsePinField.ExtractFrom(j); // -1 when absent
                out->pulseHz = pulseHzField.ExtractFrom(j);
                out->pollMs = pollMsField.ExtractFrom(j);
                out->pressMs = pressTimeField.ExtractFrom(j);
                out->enabled = mitmField.ExtractFrom(j);
            }

        }

    }

}

#endif
