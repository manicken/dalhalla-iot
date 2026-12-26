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

#include "DALHAL_Sys_BootDisplay_JSON_Schema.h"
#include "DALHAL_Sys_BootDisplay.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <cstdlib>
#include <strings.h> // strcasecmp
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_DeviceCreateContext.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringHexBytes.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringAnyOfArrayConstrained.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_ModeSelector.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // FindSystemI2CBus
#include <DALHAL/Devices/System/Sys_I2C/DALHAL_Sys_I2C.h>

namespace DALHAL {

    namespace JsonSchema {

        namespace Sys_BootDisplay {

            void Apply_PinsMode(const DALHAL::DeviceCreateContext& context, void* out);
            void Apply_SysMode(const DALHAL::DeviceCreateContext& context, void* out);

            // mode "own pins": the display opens its own I2C port, closed again when the boot ends (temporary pins);
            // mode "system bus": "sys", the uid of an I2C item of this file (it stays open, the system's)
            constexpr SchemaHardwarePin sdaField = {"sda", FieldPolicy::ModeDefine, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)};
            constexpr SchemaHardwarePin sclField = {"scl", FieldPolicy::ModeDefine, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)};
            constexpr const Registry::DefineBase* sysTypes[] = { &DALHAL::Sys_I2C::RegistryDefine, nullptr };
            constexpr SchemaStringUID_Path sysField = {"sys", FieldPolicy::ModeDefine, Gui::Dropdown, sysTypes};
            constexpr SchemaUInt busField = {"bus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0};
            constexpr SchemaUInt freqField = {"freq", FieldPolicy::Optional, (uint32_t)(10 * 1000), (uint32_t)(1000 * 1000), (uint32_t)(400 * 1000)};

            constexpr SchemaStringHexBytes addrField = {"addr", FieldPolicy::Optional, "3C", 1};
            constexpr SchemaUInt heightField = {"height", FieldPolicy::Optional, (uint32_t)32, (uint32_t)64, (uint32_t)64}; // 32 or 64 (128 wide)

            constexpr const char* ON_BOOT_END_KEEP = "keep";
            constexpr const char* ON_BOOT_END_CLEAR = "clear";
            constexpr const char* ON_BOOT_END_OFF = "off";
            constexpr const char* onBootEndValues[] = {ON_BOOT_END_KEEP, ON_BOOT_END_CLEAR, ON_BOOT_END_OFF, nullptr};
            constexpr ByArrayConstraints onBootEndConstraints = {onBootEndValues, ByArrayConstraints::Policy::IgnoreCase};
            constexpr SchemaStringAnyOfArrayConstrained onBootEndField = {"onBootEnd", FieldPolicy::Optional, ON_BOOT_END_KEEP, &onBootEndConstraints};

            constexpr ModeConjunctionDefine pinsModeConj[] = {
                { &sdaField, true }, { &sclField, true }, { &sysField, false },
                { nullptr, false }
            };
            constexpr ModeConjunctionDefine sysModeConj[] = {
                { &sysField, true }, { &sdaField, false }, { &sclField, false },
                { &busField, false }, { &freqField, false }, // they belong to the system bus
                { nullptr, false }
            };
            constexpr const ModeSelector modes[] = {
                {"own pins", pinsModeConj, Apply_PinsMode},
                {"system bus", sysModeConj, Apply_SysMode},
                {nullptr, nullptr, nullptr}
            };

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &sysField, &sdaField, &sclField, &busField, &freqField,
                &addrField, &heightField, &onBootEndField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {"BootDisplay", fields, modes, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};

            void Apply_PinsMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::Sys_BootDisplay*>(o);
                const JsonVariant& j = *context.jsonObjItem;
                // the pins stay DYNAMIC (not ReserveSystemPin): free for /hal/cfg.json, the display lets go first
                out->sda = sdaField.ExtractFrom(j);
                out->scl = sclField.ExtractFrom(j);
                out->busPort = (uint8_t)busField.ExtractFrom(j);
                out->busFreq = freqField.ExtractFrom(j);
                out->ownsBus = true; // the device opens it
            }

            void Apply_SysMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::Sys_BootDisplay*>(o);
                const char* sysUid = sysField.ExtractFrom(*context.jsonObjItem);
                DALHAL::Sys_I2C* sys = FindSystemI2CBus(sysUid); // the buses are created first (SystemConfig::Load)
                if (sys == nullptr) { GlobalLogger.Error(F("BootDisplay - \"sys\" is not an I2C item of /sys/cfg.json: "), sysUid ? sysUid : ""); return; }
                out->bus = sys->bus; // borrowed, stays open
                out->sda = sys->sda;
                out->scl = sys->scl;
                out->ownsBus = false;
            }

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::Sys_BootDisplay* out) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                const char* addrStr = addrField.ExtractFrom(j);
                out->addr = (uint8_t)strtoul(addrStr ? addrStr : "3C", nullptr, 16);
                out->height = (heightField.ExtractFrom(j) <= 32) ? 32 : 64;
                const char* end = onBootEndField.ExtractFrom(j);
                if (end != nullptr && strcasecmp(end, ON_BOOT_END_CLEAR) == 0) out->onBootEnd = DALHAL::Sys_BootDisplay::OnBootEnd::Clear;
                else if (end != nullptr && strcasecmp(end, ON_BOOT_END_OFF) == 0) out->onBootEnd = DALHAL::Sys_BootDisplay::OnBootEnd::Off;
                ModeSelector::Apply(Root.modes, context, out); // own pins or the system bus
            }

        }

    }

}

#endif
