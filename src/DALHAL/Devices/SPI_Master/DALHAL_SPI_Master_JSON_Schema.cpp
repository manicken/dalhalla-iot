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

#include "DALHAL_SPI_Master_JSON_Schema.h"
#include "DALHAL_SPI_Master.h"

#if defined(DALHAL_SPI_MASTER_SUPPORT)

#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfRegistryItems.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_ModeSelector.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Devices/System/DALHAL_SystemConfig.h> // FindSystemSpiBus (ESP-IDF)
#include <DALHAL/Devices/System/Sys_SPI/DALHAL_Sys_SPI.h>
#if defined(DALHAL_BACKEND_ESPIDF)
#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h>
#else
#include <sdkconfig.h>
#endif

namespace DALHAL {

    namespace JsonSchema {

        namespace SPI_Master {

            // mode "own pins": sck + mosi (+ miso, busindex); mode "system bus": "sys", the uid of a SPI item of
            // /sys/cfg.json (its pins are locked by the system, nothing is reserved here)
            constexpr SchemaHardwarePin sckField = {"sck", FieldPolicy::ModeDefine, GPIO_manager::PinFunc::OUT};
            constexpr SchemaHardwarePin mosiField = {"mosi", FieldPolicy::ModeDefine, GPIO_manager::PinFunc::OUT};
            constexpr SchemaHardwarePin misoField = {"miso", FieldPolicy::Optional, GPIO_manager::PinFunc::IN}; // not needed by a display
#if defined(DALHAL_BACKEND_ESPIDF) // the SPI items of the system config exist only there
            constexpr const Registry::DefineBase* sysTypes[] = { &DALHAL::Sys_SPI::RegistryDefine, nullptr };
            constexpr SchemaStringUID_Path sysField = {"sys", FieldPolicy::ModeDefine, Gui::Dropdown, sysTypes, "sys"};
#endif
            // ESP32 0 = VSPI, 1 = HSPI; ESP32-C3/C6 0 = FSPI (1 is reported when the bus is opened)
            constexpr SchemaUInt busindexField = {"busindex", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0};

            constexpr SchemaArrayOfRegistryItems itemsField = {"items", FieldPolicy::Required, EmptyPolicy::Error, &SPI_DeviceRegistry, "ROOT.SPI_Master"};

            constexpr ModeConjunctionDefine pinsModeConj[] = {
                { &sckField, true }, { &mosiField, true },
#if defined(DALHAL_BACKEND_ESPIDF)
                { &sysField, false },
#endif
                { nullptr, false }
            };
#if defined(DALHAL_BACKEND_ESPIDF)
            constexpr ModeConjunctionDefine sysModeConj[] = {
                { &sysField, true }, { &sckField, false }, { &mosiField, false },
                { &misoField, false }, { &busindexField, false }, // they belong to the system bus
                { nullptr, false }
            };
#endif
            constexpr const ModeSelector modes[] = {
                {"own pins", pinsModeConj, Extractors::Apply_PinsMode},
#if defined(DALHAL_BACKEND_ESPIDF)
                {"system bus", sysModeConj, Extractors::Apply_SysMode},
#endif
                {nullptr, nullptr, nullptr}
            };

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
#if defined(DALHAL_BACKEND_ESPIDF)
                &sysField,
#endif
                &sckField,
                &mosiField,
                &misoField,
                &busindexField,
                &itemsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "SPI_Master",
                fields,
                modes,
                nullptr,  // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply_PinsMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::SPI_Master*>(o);
                const JsonVariant& j = *(context.jsonObjItem);
                out->sck = sckField.ExtractFrom(j);
                out->mosi = mosiField.ExtractFrom(j);
                out->miso = misoField.ExtractFrom(j); // -1 when not given
                out->busIndex = (uint8_t)busindexField.ExtractFrom(j);
                out->systemBus = false;
#if defined(DALHAL_BACKEND_ESPIDF)
                const int host = Drivers::SPI_Bus::Open(out->busIndex, out->sck, out->miso, out->mosi);
                if (host < 0) { GlobalLogger.Error(F("SPI - the bus could not be opened, see the log")); return; }
                out->busOpened = true;
                out->spi = new SPIClass(host);
#else
#if CONFIG_IDF_TARGET_ESP32
                const uint8_t hw = (out->busIndex == 0) ? VSPI : HSPI;
#else
                if (out->busIndex != 0) { GlobalLogger.Error(F("SPI - this chip has one SPI bus for devices, busindex must be 0")); return; }
                const uint8_t hw = FSPI;
#endif
                out->spi = new SPIClass(hw);
                out->spi->begin((int8_t)out->sck, (int8_t)out->miso, (int8_t)out->mosi, -1); // CS: each device its own
#endif
            }

            void Extractors::Apply_SysMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::SPI_Master*>(o);
                out->systemBus = true;
#if defined(DALHAL_BACKEND_ESPIDF)
                const char* sysUid = sysField.ExtractFrom(*(context.jsonObjItem));
                Device* d = FindSystemSpiBus(sysUid);
                if (d == nullptr) { GlobalLogger.Error(F("SPI - \"sys\" is not a SPI item of /sys/cfg.json: "), sysUid ? sysUid : ""); return; }
                const DALHAL::Sys_SPI* sys = static_cast<const DALHAL::Sys_SPI*>(d); // DALHAL::, JsonSchema::Sys_SPI is the namespace of its schema
                if (!sys->open) { GlobalLogger.Error(F("SPI - this SPI bus of /sys/cfg.json is not open: "), sysUid); return; }
                out->sck = sys->sck; out->miso = sys->miso; out->mosi = sys->mosi;
                out->busIndex = sys->busIndex;
                // the same pins: shares the open bus (counted, so it stays open when this node is deleted)
                const int host = Drivers::SPI_Bus::Open(out->busIndex, out->sck, out->miso, out->mosi);
                if (host < 0) { GlobalLogger.Error(F("SPI - the system bus could not be used, see the log: "), sysUid); return; }
                out->busOpened = true;
                out->spi = new SPIClass(host);
#else
                (void)context; // no "system bus" mode without the system config
#endif
            }

            void Extractors::Apply(DALHAL::DeviceCreateContext& context, DALHAL::SPI_Master* out) {
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(*(context.jsonObjItem)));

                JsonSchema::ModeSelector::Apply(JsonSchema::SPI_Master::Root.modes, context, out); // opens or shares the bus
                if (out->spi == nullptr) { out->deviceCount = 0; out->devices = nullptr; return; } // logged

                const JsonArray items = itemsField.GetValidatedJsonArray(*(context.jsonObjItem));
                const int itemCount = items.size();
                out->deviceCount = 0;
                for (int i = 0; i < itemCount; i++) {
                    JsonVariant item = items[i]; // by value, operator[] returns a temporary proxy
                    if (Device::DisabledOrCommentItem(item)) { continue; }
                    out->deviceCount++;
                }
                if (out->deviceCount == 0) {
                    out->devices = nullptr;
                    GlobalLogger.Error(F("SPI node: no valid items"));
                    return;
                }
                out->devices = new Device*[out->deviceCount]();
                int index = 0;
                SPI_Master_CreateFunctionContext createContext(*out->spi);
                for (int i = 0; i < itemCount; i++) {
                    JsonVariant item = items[i];
                    if (Device::DisabledOrCommentItem(item)) { continue; }
                    const char* type_cStr = JsonSchema::CommonBase::typeField.ExtractFrom(item);
                    const Registry::Item& regItem = Registry::GetItem(SPI_DeviceRegistry, type_cStr); // validated before
                    createContext.jsonObjItem = &item;
                    createContext.deviceType = regItem.typeName;
                    out->devices[index++] = regItem.def->Create_Function(createContext);
                }
            }

        }

    }

}

#endif
