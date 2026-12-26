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

#include "DALHAL_I2C_Master_JSON_Schema.h"

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfRegistryItems.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_ModeSelector.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#if defined(DALHAL_PLATFORM_ESP32)
#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // FindSystemI2CBus
#include <DALHAL/Devices/System/Sys_I2C/DALHAL_Sys_I2C.h>
#endif

#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

#include "_DevicesRegistry/DALHAL_I2C_Master_DevicesRegistry.h"

#include "DALHAL_I2C_Master.h"

namespace DALHAL {

    namespace JsonSchema {

        namespace I2C_Master {

            // mode "own pins": sckpin + sdapin (+ freq, busindex); mode "system bus": "sys", the uid of an I2C item of
            // /sys/cfg.json (its pins and port are locked by the system, nothing is reserved here)
            constexpr SchemaHardwarePin sckpinField = {"sckpin", FieldPolicy::ModeDefine, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)}; // open drain, the clock is read back (clock stretching)
            constexpr SchemaHardwarePin sdapinField = {"sdapin", FieldPolicy::ModeDefine, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)};
#if defined(DALHAL_PLATFORM_ESP32) // the system config (and its I2C items) exists only there
            constexpr const Registry::DefineBase* sysTypes[] = { &DALHAL::Sys_I2C::RegistryDefine, nullptr };
            constexpr SchemaStringUID_Path sysField = {"sys", FieldPolicy::ModeDefine, Gui::Dropdown, sysTypes, "sys"};
#endif

            constexpr SchemaUInt freqField = {"freq", FieldPolicy::Optional, (uint32_t)(10*1000), (uint32_t)(1000*1000), (uint32_t)(100*1000)}; // Hz (min, max, default): 100k standard, 400k fast, 1M fast plus
            // the hardware I2C port (ESP32: 0 or 1, C3/C6/ESP8266: 0); two buses can not use the same port
            constexpr SchemaUInt busindexField = {"busindex", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0}; // (min, max, default)

            constexpr SchemaArrayOfRegistryItems itemsField = {"items", FieldPolicy::Required, EmptyPolicy::Error, &I2C_DeviceRegistry, "ROOT.I2C_Master"};

            constexpr ModeConjunctionDefine pinsModeConj[] = {
                { &sckpinField, true }, { &sdapinField, true },
#if defined(DALHAL_PLATFORM_ESP32)
                { &sysField, false },
#endif
                { nullptr, false }
            };
#if defined(DALHAL_PLATFORM_ESP32)
            constexpr ModeConjunctionDefine sysModeConj[] = {
                { &sysField, true }, { &sckpinField, false }, { &sdapinField, false },
                { &freqField, false }, { &busindexField, false }, // they belong to the system bus
                { nullptr, false }
            };
#endif
            constexpr const ModeSelector modes[] = {
                {"own pins", pinsModeConj, Extractors::Apply_PinsMode},
#if defined(DALHAL_PLATFORM_ESP32)
                {"system bus", sysModeConj, Extractors::Apply_SysMode},
#endif
                {nullptr, nullptr, nullptr}
            };

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
#if defined(DALHAL_PLATFORM_ESP32)
                &sysField,
#endif
                &sckpinField,
                &sdapinField,
                &freqField,
                &busindexField,
                &itemsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "I2C_Master",
                fields,
                modes,
                nullptr,  // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply_PinsMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::I2C_Master*>(o);
                out->sckpin = JsonSchema::I2C_Master::sckpinField.ExtractFrom(*(context.jsonObjItem));
                out->sdapin = JsonSchema::I2C_Master::sdapinField.ExtractFrom(*(context.jsonObjItem));
                out->freq = JsonSchema::I2C_Master::freqField.ExtractFrom(*(context.jsonObjItem));
                if (out->freq == 0) out->freq = 100000; // defaults to 100khz
                out->port = JsonSchema::I2C_Master::busindexField.ExtractFrom(*(context.jsonObjItem));
                out->bus = Drivers::I2C_Bus::Open(out->port, out->sdapin, out->sckpin, out->freq);
                out->ownsBus = true;
            }

            void Extractors::Apply_SysMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::I2C_Master*>(o);
                out->ownsBus = false;
                out->bus = nullptr;
#if defined(DALHAL_PLATFORM_ESP32)
                const char* sysUid = JsonSchema::I2C_Master::sysField.ExtractFrom(*(context.jsonObjItem));
                DALHAL::Sys_I2C* sys = FindSystemI2CBus(sysUid); // DALHAL::, JsonSchema::Sys_I2C is the namespace of its schema
                if (sys == nullptr) { GlobalLogger.Error(F("I2C - \"sys\" is not an I2C item of /sys/cfg.json: "), sysUid ? sysUid : ""); return; }
                if (sys->bus == nullptr) { GlobalLogger.Error(F("I2C - this I2C bus of /sys/cfg.json is not open: "), sysUid); return; }
                out->bus = sys->bus;
                out->sckpin = (uint8_t)sys->scl;
                out->sdapin = (uint8_t)sys->sda;
                out->port = (uint8_t)sys->bus->Port();
                out->freq = sys->bus->Freq();
#else
                (void)context; // no "system bus" mode without the system config
#endif
            }

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::I2C_Master* out) {
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(*(context.jsonObjItem)));

                JsonSchema::ModeSelector::Apply(JsonSchema::I2C_Master::Root.modes, context, out); // opens or borrows the bus
                if (out->bus == nullptr) {
                    // port missing/in use or the driver failed (the driver logged why): no devices on this bus
                    out->deviceCount = 0;
                    out->devices = nullptr;
                    return;
                }

                const JsonArray items = JsonSchema::I2C_Master::itemsField.GetValidatedJsonArray(*(context.jsonObjItem));

                int itemCount = items.size();
                // first pass count valid items
                out->deviceCount = 0;
                for (int i=0;i<itemCount;i++) {
                    JsonVariant item = items[i]; // by value, operator[] returns a temporary proxy
                    if (Device::DisabledOrCommentItem(item)) { continue; }
                    out->deviceCount++;
                }
                if (out->deviceCount == 0) {
                    out->devices = nullptr;
                    GlobalLogger.Error(F("I2C MASTER JSON cfg does not contain any valid items!\n" 
                                        "Hint: Check that all entries have 'type' and 'uid' fields, and match known types."));
                    return;
                }
                // second pass actually create the devices
                out->devices = new Device*[out->deviceCount]();
                int index = 0;
                I2C_Master_CreateFunctionContext createContext(*out->bus);
                for (int i=0;i<itemCount;i++) {
                    JsonVariant item = items[i]; // by value, operator[] returns a temporary proxy
                    if (Device::DisabledOrCommentItem(item)) { continue; }
                    
                    const char* type_cStr = JsonSchema::CommonBase::typeField.ExtractFrom(item);
                    const Registry::Item& regItem = Registry::GetItem(I2C_DeviceRegistry, type_cStr);
                    // no nullcheck is needed as ValidateJSON ensures that all types are correct
                    createContext.jsonObjItem = &item;
                    createContext.deviceType = regItem.typeName; // use static/flash string
                    
                    out->devices[index++] = regItem.def->Create_Function(createContext); // regItem.typeName is a flash const so it's safe to use
                }
            }

        }

    }

}