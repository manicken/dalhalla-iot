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

#include "DALHAL_SchedulerRoot_JSON_Schema.h"

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Structures/DALHAL_JSON_Schema_ArrayOfObjects.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>
#include <DALHAL/Support/DALHAL_Logger.h>

#include "DALHAL_SchedulerItem_JSON_Schema.h"
#include "DALHAL_SchedulerRoot.h"
#include "DALHAL_SchedulerItem.h"

namespace DALHAL {

    namespace JsonSchema {

        namespace SchedulerRoot {

            constexpr SchemaArrayOfObjects itemsField = {
                "items",
                FieldPolicy::Required,
                &SchedulerItem::Root,
                EmptyPolicy::Warn
            };

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group, // DALHAL_CommonSchemas_Base
                &itemsField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "Scheduler",
                fields,
                nullptr, // no modes
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            void Extractors::Apply(const DALHAL::DeviceCreateContext& context, DALHAL::SchedulerRoot* out) {
                out->uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(*(context.jsonObjItem)));

                const JsonArray items = itemsField.GetValidatedJsonArray(*(context.jsonObjItem));
                int count = items.size();
                int valid = 0;
                for (int i = 0; i < count; i++) {
                    if (Device::DisabledOrCommentItem(items[i])) { continue; }
                    valid++;
                }
                out->itemCount = 0;
                if (valid == 0) {
                    out->items = nullptr;
                    GlobalLogger.Warn(F("SCHEDULER has no items: "), decodeUID(out->uid).c_str());
                    return;
                }
                out->items = new DALHAL::SchedulerItem*[valid]();
                DeviceCreateContext itemContext;
                for (int i = 0; i < count; i++) {
                    JsonVariant item = items[i]; // by value, operator[] returns a temporary proxy
                    if (Device::DisabledOrCommentItem(item)) { continue; }
                    itemContext.jsonObjItem = &item;
                    DALHAL::SchedulerItem* created = SchedulerItem::Extractors::Create(itemContext);
                    if (created == nullptr) continue; // no mode, not possible after the validation
                    out->items[out->itemCount++] = created;
                }
            }

        }

    }

}
