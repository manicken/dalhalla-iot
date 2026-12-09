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

#include "DALHAL_Registry.h"

#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>

#include <DALHAL/API/DALHAL_BlockStreamer.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

namespace DALHAL {

    namespace Registry {
        
        const Registry::Item& GetItem(const Registry::DeviceRegistry& reg, const char* type) {
            
            const Registry::Item* items = reg.items;
            size_t itemCount = reg.count;
            for (size_t i=0;i<itemCount;i++) {
                const Registry::Item& regItem = items[i];
                if (regItem.typeName == nullptr) continue;
                if (strcasecmp(regItem.typeName, type) == 0) return regItem;
            }
            return Registry::TerminatorItem;
        }

        void PrintTo(const Registry::DeviceRegistry& reg, PrintMode mode, StringBuilderStreamer& sbs) {
            const Registry::Item* items = reg.items;
            size_t itemCount = reg.count;

            sbs.write(F("{\"regitems\":["));

            for (size_t i=0; i<itemCount; i++)
            {
                const Registry::Item& regItem = items[i];

                if (i > 0) { sbs.write_json_value_separator(); } 
                sbs.write_json_object_begin();
                sbs.write_jsonString(F("name"), regItem.typeName);
                if (mode == PrintMode::Events) {
                    sbs.write(F(",\"events\":["));
                    if (regItem.def->reactiveTable != nullptr) {
                        
                        bool first = true;
                        for (const EventDescriptor* entry = regItem.def->reactiveTable; entry->name; entry++) {
                        
                            if (first == false) { sbs.write_json_value_separator(); }
                            else { first = false; }
                            sbs.write_doublequote(); sbs.write_P(entry->name); sbs.write_doublequote();
                        }
                        
                    }
                    sbs.write_json_array_end();
                }

                if (mode == PrintMode::Functions) {
                    sbs.write(F(",\"functions\":{"));
                    if (regItem.def->functionTable != nullptr) {
                        regItem.def->functionTable->PrintTo(sbs);
                    }
                    sbs.write_json_object_end();
                }

                if (regItem.def->subRegistry != nullptr) {
                    sbs.write_json_value_separator();
                    sbs.write_jsonMemberStart(F("subitems"));
                    PrintTo(*(regItem.def->subRegistry), mode, sbs);
                }
                
                sbs.write_json_object_end();

            }
            sbs.write_json_array_end();
            sbs.write_json_object_end();
        }

        uint32_t PrintTypeHelpTo(const Registry::DeviceRegistry& reg, const char* type, StringBuilderStreamer& sbs, bool& first) {
            uint32_t matches = 0;
            for (size_t i=0; i<reg.count; i++) {
                const Registry::Item& regItem = reg.items[i];
                if (regItem.typeName == nullptr || regItem.def == nullptr) continue;

                if (strcasecmp(regItem.typeName, type) == 0) {
                    matches++;
                    if (first == false) { sbs.write_json_value_separator(); }
                    first = false;
                    sbs.write_json_object_begin();
                    sbs.write_jsonString(F("type"), regItem.typeName);
                    sbs.write_json_value_separator();
                    sbs.write_jsonString(F("registry"), reg.path); // where it can be used: ROOT, ROOT.I2C_MASTER, ...

                    sbs.write(F(",\"functions\":{"));
                    if (regItem.def->functionTable != nullptr) {
                        regItem.def->functionTable->PrintTo(sbs);
                    }
                    sbs.write_json_object_end();

                    sbs.write(F(",\"events\":["));
                    if (regItem.def->reactiveTable != nullptr) {
                        bool firstEvent = true;
                        for (const EventDescriptor* entry = regItem.def->reactiveTable; entry->name; entry++) {
                            if (firstEvent == false) { sbs.write_json_value_separator(); }
                            firstEvent = false;
                            sbs.write_doublequote(); sbs.write_P(entry->name); sbs.write_doublequote();
                        }
                    }
                    sbs.write_json_array_end();

                    if (regItem.def->subRegistry != nullptr) { // the types it can hold in its items
                        sbs.write(F(",\"itemTypes\":["));
                        const Registry::DeviceRegistry& sub = *(regItem.def->subRegistry);
                        bool firstSub = true;
                        for (size_t s=0; s<sub.count; s++) {
                            if (sub.items[s].typeName == nullptr) continue;
                            if (firstSub == false) { sbs.write_json_value_separator(); }
                            firstSub = false;
                            sbs.write_jsonQuoted(sub.items[s].typeName);
                        }
                        sbs.write_json_array_end();
                    }
                    sbs.write_json_object_end();
                }
                if (regItem.def->subRegistry != nullptr) {
                    matches += PrintTypeHelpTo(*(regItem.def->subRegistry), type, sbs, first);
                }
            }
            return matches;
        }

    }

}