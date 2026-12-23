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

#include <stdlib.h>

#include <cstdint>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

namespace DALHAL {

    namespace JsonSchema {
        
        using FieldGuiFlagsType = uint8_t;
        
        struct Gui {
            

            static const FieldGuiFlagsType None                   = 0;
            static const FieldGuiFlagsType UseInline              = 1 << 0;
            static const FieldGuiFlagsType RenderAllAllowedValues = 1 << 1;
            static const FieldGuiFlagsType DisableByDefault       = 1 << 2;
            static const FieldGuiFlagsType ReadOnly               = 1 << 3;
            static const FieldGuiFlagsType HideLabel              = 1 << 4;
            static const FieldGuiFlagsType Secret                 = 1 << 5;
            static const FieldGuiFlagsType NoExport               = 1 << 6;
            /** a reference (StringUID_Path) is chosen from a list of the matching items (refTypes) instead of typed */
            static const FieldGuiFlagsType Dropdown               = 1 << 7;

            static bool HaveAny(FieldGuiFlagsType flags);
            static bool HaveAnyNotIncludingInline(FieldGuiFlagsType flags);

            static bool hasFlag(FieldGuiFlagsType flags, FieldGuiFlagsType flag);

            static void ToJson(FieldGuiFlagsType flags, StringBuilderStreamer& sbs);

            static bool HaveUseInline(FieldGuiFlagsType flags);
        };

    }

}