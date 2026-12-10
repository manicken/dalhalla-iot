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

namespace DALHAL {
    // forward declarations
    class SchedulerItem;
    struct DeviceCreateContext;

    namespace JsonSchema {
        // forward declaration
        struct JsonObjectSchema;

        namespace SchedulerItem {
            extern const JsonObjectSchema Root;
            /** "sun".."sat", the index is tm_wday */
            extern const char* const dowNames[];

            struct Extractors final {
                /** creates the item of the kind selected by the fields (the schema mode), nullptr when no mode matches */
                static DALHAL::SchedulerItem* Create(const DALHAL::DeviceCreateContext& context);
                /** the mode apply functions */
                static void ApplyTimer(const DALHAL::DeviceCreateContext& context, void* out);
                static void ApplyCalendar(const DALHAL::DeviceCreateContext& context, void* out);
            private:
                static void ApplyCommon(const DALHAL::DeviceCreateContext& context, DALHAL::SchedulerItem* out, bool explicitKind);
            };
        }
    }
}
