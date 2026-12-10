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

#include "DALHAL_SchedulerItem_JSON_Schema.h"

#include <string.h>
#include <stdlib.h>

#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Number.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringAnyOfArrayConstrained.h> // also ByArrayConstraints
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_ModeSelector.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/Groups/DALHAL_JSON_Schema_OneOfFieldsGroup.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

#include "DALHAL_SchedulerItem.h"

namespace DALHAL {

    namespace JsonSchema {

        namespace SchedulerItem {

            constexpr const char* const dowNames[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat", nullptr};
            constexpr ByArrayConstraints dowConstraints = {dowNames, ByArrayConstraints::Policy::IgnoreCase};

            // the fields that select the kind have FieldPolicy::ModeDefine (the mode decides if they must exist)
            // the timer interval in one unit of choice, no upper limit (72 hours is fine), stored as seconds
            constexpr SchemaUInt everySecField = {"everysec", FieldPolicy::OneOfGroup, (uint32_t)1, (uint32_t)0, (uint32_t)1}; // (min, no max, default)
            constexpr SchemaUInt everyMinField = {"everymin", FieldPolicy::OneOfGroup, (uint32_t)1, (uint32_t)0, (uint32_t)1};
            constexpr SchemaUInt everyHourField = {"everyhour", FieldPolicy::OneOfGroup, (uint32_t)1, (uint32_t)0, (uint32_t)1};
            constexpr const SchemaTypeBase* everyGroupItems[] = {&everySecField, &everyMinField, &everyHourField, nullptr};
            constexpr SchemaOneOfFieldsGroup everyField = {"every", FieldPolicy::ModeDefine, Gui::UseInline, everyGroupItems};
            constexpr SchemaUInt hField = {"h", FieldPolicy::ModeDefine, (uint32_t)0, (uint32_t)23, (uint32_t)0};
            constexpr SchemaUInt mField = {"m", FieldPolicy::Optional, (uint32_t)0, (uint32_t)59, (uint32_t)0};
            constexpr SchemaUInt sField = {"s", FieldPolicy::Optional, (uint32_t)0, (uint32_t)59, (uint32_t)0};
            constexpr SchemaStringAnyOfArrayConstrained dowField = {"dow", FieldPolicy::ModeDefine, nullptr, &dowConstraints};
            constexpr SchemaUInt DField = {"D", FieldPolicy::ModeDefine, (uint32_t)1, (uint32_t)31, (uint32_t)1};
            constexpr SchemaUInt MField = {"M", FieldPolicy::ModeDefine, (uint32_t)1, (uint32_t)12, (uint32_t)1};
            constexpr SchemaUInt YField = {"Y", FieldPolicy::ModeDefine, (uint32_t)2024, (uint32_t)2105, (uint32_t)2024};

            constexpr SchemaBool onceField = {"once", FieldPolicy::Optional, false};
            constexpr SchemaStringUID_Path targetField = {"target", FieldPolicy::Optional};
            constexpr SchemaNumber valueField = {"value", FieldPolicy::Optional};
            constexpr SchemaUInt maxLateField = {"maxLate", FieldPolicy::Optional, (uint32_t)0, (uint32_t)0, (uint32_t)0}; // seconds, 0 = no limit

            constexpr ModeConjunctionDefine conjunctions_timer[] = {
                { &everyField, true },
                { &hField, false }, { &mField, false }, { &sField, false },
                { &dowField, false }, { &DField, false }, { &MField, false }, { &YField, false },
                { nullptr, false }
            };
            constexpr ModeConjunctionDefine conjunctions_daily[] = {
                { &hField, true },
                { &everyField, false }, { &dowField, false }, { &DField, false }, { &MField, false }, { &YField, false },
                { nullptr, false }
            };
            constexpr ModeConjunctionDefine conjunctions_weekly[] = {
                { &dowField, true }, { &hField, true },
                { &everyField, false }, { &DField, false }, { &MField, false }, { &YField, false },
                { nullptr, false }
            };
            constexpr ModeConjunctionDefine conjunctions_monthly[] = {
                { &DField, true }, { &hField, true },
                { &everyField, false }, { &dowField, false }, { &MField, false }, { &YField, false },
                { nullptr, false }
            };
            constexpr ModeConjunctionDefine conjunctions_yearly[] = {
                { &MField, true }, { &DField, true }, { &hField, true },
                { &everyField, false }, { &dowField, false }, { &YField, false },
                { nullptr, false }
            };
            constexpr ModeConjunctionDefine conjunctions_explicit[] = {
                { &YField, true }, { &MField, true }, { &DField, true }, { &hField, true },
                { &everyField, false }, { &dowField, false },
                { &onceField, false }, // once by nature
                { nullptr, false }
            };

            // the mode index selects the class in Extractors::Create, the name is the type of the item
            constexpr const ModeSelector modes[] = {
                {"timer", conjunctions_timer, Extractors::ApplyTimer},
                {"daily", conjunctions_daily, Extractors::ApplyCalendar},
                {"weekly", conjunctions_weekly, Extractors::ApplyCalendar},
                {"monthly", conjunctions_monthly, Extractors::ApplyCalendar},
                {"yearly", conjunctions_yearly, Extractors::ApplyCalendar},
                {"explicit", conjunctions_explicit, Extractors::ApplyCalendar},
                {nullptr, nullptr, nullptr}
            };
            enum ModeIndex { Timer, Daily, Weekly, Monthly, Yearly, Explicit };

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_uidreq_note_group, // no type: the kind follows from the fields
                &everyField,
                &hField, &mField, &sField,
                &dowField, &DField, &MField, &YField,
                &onceField,
                &targetField,
                &valueField,
                &maxLateField,
                nullptr,
            };

            constexpr JsonObjectSchema Root = {
                "SchedulerItem",
                fields,
                modes,
                nullptr, // no constraints
                EmptyPolicy::Warn,
                UnknownFieldPolicy::Warn,
            };

            DALHAL::SchedulerItem* Extractors::Create(const DALHAL::DeviceCreateContext& context) {
                int mode = ModeSelector::evaluate(modes, *context.jsonObjItem);
                if (mode < 0) return nullptr; // not possible after the validation
                const char* kind = modes[mode].name;
                DALHAL::SchedulerItem* item = nullptr;
                switch (mode) {
                    case Timer:    item = new DALHAL::SchedTimer(kind); break;
                    case Daily:    item = new DALHAL::SchedDaily(kind); break;
                    case Weekly:   item = new DALHAL::SchedWeekly(kind); break;
                    case Monthly:  item = new DALHAL::SchedMonthly(kind); break;
                    case Yearly:   item = new DALHAL::SchedYearly(kind); break;
                    case Explicit: item = new DALHAL::SchedExplicit(kind); break;
                    default: return nullptr;
                }
                ApplyCommon(context, item, mode == Explicit);
                modes[mode].apply(context, item);
                return item;
            }

            void Extractors::ApplyCommon(const DALHAL::DeviceCreateContext& context, DALHAL::SchedulerItem* out, bool explicitKind) {
                const JsonVariant& j = *context.jsonObjItem;
                out->uid = encodeUID(CommonBase::uidFieldRequired.ExtractFrom(j));
                bool once = explicitKind || onceField.ExtractFrom(j);
                out->state = once ? SchedState::EnabledOnce : SchedState::Enabled;
                out->maxLate = maxLateField.ExtractFrom(j);
                const char* target = targetField.ExtractFrom(j);
                if (target != nullptr && target[0] != '\0') {
                    out->action = new SchedAction();
                    out->action->path = strdup(target); // the target is found at begin, when all devices exist
                    if (j.containsKey(valueField.name)) {
                        out->action->hasValue = true;
                        out->action->value = valueField.ExtractFrom(j);
                    }
                }
            }

            void Extractors::ApplyTimer(const DALHAL::DeviceCreateContext& context, void* out) {
                auto* self = static_cast<DALHAL::SchedTimer*>(out);
                const JsonVariant& j = *context.jsonObjItem;
                uint64_t sec = 1;
                if (j.containsKey(everySecField.name)) sec = everySecField.ExtractFrom(j);
                else if (j.containsKey(everyMinField.name)) sec = (uint64_t)everyMinField.ExtractFrom(j) * 60u;
                else if (j.containsKey(everyHourField.name)) sec = (uint64_t)everyHourField.ExtractFrom(j) * 3600u;
                if (sec == 0) sec = 1;
                if (sec > 0xFFFFFFFFull) sec = 0xFFFFFFFFull; // saturate, about 136 years
                self->every = (uint32_t)sec;
            }

            void Extractors::ApplyCalendar(const DALHAL::DeviceCreateContext& context, void* out) {
                auto* self = static_cast<DALHAL::SchedCalendar*>(out);
                const JsonVariant& j = *context.jsonObjItem;
                self->h = (uint8_t)hField.ExtractFrom(j);
                self->m = (uint8_t)mField.ExtractFrom(j);
                self->s = (uint8_t)sField.ExtractFrom(j);
                // the date fields that are not given do not take part
                if (j.containsKey(dowField.name)) {
                    const char* dow = dowField.ExtractFrom(j);
                    for (uint8_t i = 0; dowNames[i] != nullptr; i++) {
                        if (dow != nullptr && strcasecmp(dowNames[i], dow) == 0) { self->dow = i; break; }
                    }
                }
                if (j.containsKey(DField.name)) self->D = (uint8_t)DField.ExtractFrom(j);
                if (j.containsKey(MField.name)) self->M = (uint8_t)MField.ExtractFrom(j);
                if (j.containsKey(YField.name)) self->Y = (uint8_t)(YField.ExtractFrom(j) - 2000);
            }

        }

    }

}
