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

#include "DALHAL_Sys_NTP.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <Support/NTP.h>

#include "DALHAL_Sys_NTP_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_NTP::RegistryDefine = { Create, &JsonSchema::Sys_NTP::Root };

    Device* Sys_NTP::Create(DeviceCreateContext& context) { return new Sys_NTP(context); }

    Sys_NTP::Sys_NTP(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::Sys_NTP::Extractors::Apply(context, this);
    }

    void Sys_NTP::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("tz"), NTP::TimeZone());
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("servers"));
        sbs.write_json_array_begin();
        sbs.write_jsonQuoted(NTP::Server(0));
        sbs.write_json_value_separator();
        sbs.write_jsonQuoted(NTP::Server(1));
        sbs.write_json_array_end();
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("refreshtimesec"), NTP::RefreshSec());
    }

}

#endif
